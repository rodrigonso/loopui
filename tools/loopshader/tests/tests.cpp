#include "loopshader.h"
#include <initializer_list>
#include <iostream>
#include <string_view>

namespace
{
    int failures = 0;

    void Check(bool ok, const std::string& message)
    {
        if (!ok)
        {
            std::cerr << message << '\n';
            ++failures;
        }
    }

    bool InOrder(std::string_view code, std::initializer_list<std::string_view> fragments)
    {
        for (auto fragment : fragments)
        {
            const auto pos = code.find(fragment);
            if (pos == code.npos) return false;
            code.remove_prefix(pos + fragment.size());
        }
        return true;
    }

    void Reject(const std::string& input, const std::string& reason, bool hlslOnly = false)
    {
        const LoopShader::Source sources[] = {{"bad.wgsl", input}};
        for (auto compile : {LoopShader::CompileHlsl, LoopShader::CompileMsl})
        {
            if (hlslOnly && compile == LoopShader::CompileMsl) continue;
            const auto r = compile(sources, {});
            Check(r.code.empty() && r.error.starts_with("bad.wgsl:") && r.error.find(reason) != std::string::npos,
                  "expected " + reason + ", got: " + r.error);
        }
    }

    void CheckValidation()
    {
        const std::string kernel = "@compute @workgroup_size(1) fn run() { ";
        Reject(kernel + "let a = 4294967296u; }", "out of range for u32");
        Reject(kernel + "let a = 0x100000000u; }", "out of range for u32");
        Reject(kernel + "let a = 0xffffffffu + 1; }", "out of range for u32");
        Reject(kernel + "let a = 9223372036854775807 * 2; }", "integer overflow");
        Reject(kernel + "let a = (-9223372036854775807 - 1) * -1; }", "integer overflow");
        Reject(kernel + "let a = 012; }", "leading zero");
        Reject(kernel + "let a: u32 = -1; }", "out of range for u32");
        Reject(kernel + "let a = 2147483648; }", "out of range for i32");
        Reject(kernel + "let a = 1e39f; }", "out of range for f32");
        Reject(kernel + "let a = 1.0 * 2i; }", "cannot combine f32 and i32");
        Reject(kernel + "var a = 1.0; a += vec2f(2); }", "cannot combine f32 and vec2f");
        Reject(kernel + "var a = 1.0; a++; }", "expected integer variable");
        Reject(kernel + "let a = vec2f(1.0)[2]; }", "index 2 out of bounds");
        Reject(kernel + "let a = vec4u(0)[-1]; }", "index -1 out of bounds");
        Reject(kernel + "let a = vec2f(1.0)[min(2, 3)]; }", "index 2 out of bounds");
        Reject(kernel + "let a = vec4u(0)[max(1u, 1u << 2)]; }", "index 4 out of bounds");
        Reject("alias Planes = array<f32, 4>; const last = 3u; " + kernel + "var p: Planes; let a = p[last + 1]; }",
               "index 4 out of bounds");
        const std::string helper = R"(
            @group(0) @binding(0) var tex: texture_2d<f32>;
            @group(0) @binding(1) var filt: sampler;
            fn read() -> vec4f { return textureSample(tex, filt, vec2f(0.0)); }
            fn color() -> vec4f { return read(); }
            @fragment fn a() -> @location(0) vec4f { return color(); }
        )";
        Reject(helper + "@vertex fn b() -> @builtin(position) vec4f { return color(); }", "textureSample requires a fragment");
        Reject(helper + kernel + "let value = color(); }", "textureSample requires a fragment");
        Reject("@group(0) @binding(0) var dst: texture_storage_2d<rgba16float, write>;"
               "@vertex fn v() -> @builtin(position) vec4f { textureStore(dst, vec2u(0), vec4f(1)); return vec4f(1); }",
               "textureStore is not allowed in vertex");
    }

    void CheckAppShaders()
    {
        const auto compile = [](const std::string& body, bool metal = false)
        {
            return LoopShader::CompileAppShader({{"app.wgsl", body}, {"shared.wgsl", R"(
                struct ShaderContext { uv: vec2f, position: vec2f, resolution: vec2f, pointer: vec2f,
                                       time: f32, delta: f32, scale: f32, hover: f32 }
                struct QuadFragment { @builtin(position) position: vec4f, @location(0) uv: vec2f,
                                      @location(1) color: vec4f, @location(2) @interpolate(flat) mask: u32 }
                fn clip_coverage(pos: vec2f, mask: u32) -> f32 { return 1.0; }
            )"}}, "Effect", metal);
        };
        for (bool metal : {false, true})
        {
            const auto result = compile(R"(
                struct Params { time: f32, tint: vec3f, offset: vec2i, mode: u32 }
                fn unused(ctx: ShaderContext) -> f32 { return ctx.time; }
                fn shade(ctx: ShaderContext, p: Params, image: texture_2d<f32>) -> vec4f {
                    return vec4f(p.tint, p.time);
                }
            )", metal);
            Check(result.error.empty() && !result.code.empty(), "app translation: " + result.error);
            Check(InOrder(result.header, {"f32 time", "f32 tint[3]", "i32 offset[2]", "u32 mode", "GPU::Input image",
                "uniforms + 16, &p.tint", "uniforms + 32, &p.offset", "uniforms + 48, &p.mode", "false }, uniforms, 64, inputs, 1"}),
                "app numeric slots, separate texture argument and static clock");
            const auto clock = compile("fn phase(c: ShaderContext) -> f32 { return c.delta; }"
                                       "fn shade(c: ShaderContext) -> vec4f { return vec4f(phase(c)); }", metal);
            Check(clock.header.find("true }, nullptr, 0") != std::string::npos, "clock access through helper: " + clock.error);
        }
        Check(compile("fn shade(ctx: ShaderContext, n: f32) -> vec4f { return vec4f(n); }").error.starts_with("app.wgsl:"),
              "expected diagnostic on invalid app parameter");
        Check(compile("fn shade(ctx: ShaderContext, a: texture_2d<f32>, b: texture_2d<f32>, c: texture_2d<f32>,"
                      "d: texture_2d<f32>, e: texture_2d<f32>) -> vec4f { return vec4f(1); }").error.find("four input") != std::string::npos,
              "expected texture limit diagnostic");
    }

    void CheckExpressions()
    {
        const LoopShader::Source numbers[] = {{"numbers.wgsl", R"(
            const scale = 1 + 1;
            fn positive(n: u32) -> bool { return n > 0; }
            @fragment fn run(@location(0) x: f32) -> @location(0) vec4f {
                let lo = -2147483648;
                let hi: u32 = 0xffffffff;
                var u = min(2, hi);
                u += 1;
                var v = 2 * vec2f(x);
                while positive(u) { v += scale; u--; }
                return vec4f(x * 2, scale * x, v[1], f32(u));
            }
        )"}};
        const LoopShader::Source writes[] = {{"writes.wgsl", R"(
            @group(0) @binding(0) var dst: texture_storage_2d<rgba16float, write>;
            fn mark(p: vec2u) -> bool { textureStore(dst, p, vec4f(1.0)); return true; }
            fn record(p: vec2u) -> bool { return mark(p); }
            @compute @workgroup_size(1) fn run(@builtin(global_invocation_id) id: vec3u) {
                let a = (id.x == 0u) && record(id.xy);
                var i = 0u;
                while (i < id.z) && (a || mark(vec2u(id.x, i))) { i++; }
                let b = select(mark(id.xy), record(id.yx), a);
            }
        )"}};
        const LoopShader::Source vertex[] = {{"vertex.wgsl", R"(
            @group(0) @binding(0) var tex: texture_2d<f32>;
            @group(0) @binding(1) var filt: sampler;
            @vertex fn run(@location(0) i: u32) -> @builtin(position) vec4f {
                let color = textureSampleLevel(tex, filt, vec2f(0), 0);
                return vec4f(color[i]);
            }
        )"}};
        for (auto compile : {LoopShader::CompileHlsl, LoopShader::CompileMsl})
        {
            const auto explicitLevel = compile(vertex, {});
            Check(explicitLevel.error.empty(), explicitLevel.error);
            const auto numeric = compile(numbers, {});
            Check(numeric.error.empty(), numeric.error);
            Check(numeric.code.find("v_x * 2.0") != std::string::npos && numeric.code.find("min(2u, v_hi)") != std::string::npos,
                  "unsuffixed integer operands must use the surrounding numeric type");
            Check(InOrder(numeric.code, {"while (fn_positive(v_u))", "v_v += 2.0", "v_u--;"}),
                  "a pure condition should stay in the loop header");
            const auto output = compile(writes, {});
            Check(output.error.empty(), output.error);
            Check(InOrder(output.code, {"if (wg_cond", "fn_record(v_id.xy", "}", "while (true)", "if (!wg_cond",
                                        "fn_mark(uint2(v_id.x, v_i)", "}", "break;"}),
                  "short-circuit calls must execute inside their guards on each iteration");
            Check(InOrder(output.code, {"break;", "fn_mark(v_id.xy", "fn_record(v_id.yx", "v_b ="}),
                  "select must evaluate both effectful inputs in order before choosing a value");
        }
    }
}

int main()
{
    CheckValidation();
    CheckAppShaders();
    CheckExpressions();
    const LoopShader::Source sources[] = {
        {"entry.wgsl", R"(
            @fragment fn tint(@location(0) uv: vec2f) -> @location(0) vec4f {
                return apply(textureSample(image, filter, uv), 0.5);
            }
            @group(0) @binding(3) var image: texture_2d<f32>;
            @group(0) @binding(4) var filter: sampler;
        )"},
        {"common.wgsl", R"(
            /* nested /* block */ comment */
            fn apply(c: vec4f, amount: f32) -> vec4f {
                let rgb = c.rgb * (1.0 - amount) + vec3f(1e-2);
                return vec4f(rgb, c.a);
            }
        )"},
    };
    const auto result = LoopShader::CompileHlsl(sources, {{{0, 4}, 1}});
    Check(result.error.empty(), result.error);
    Check(result.code.find("register(t3)") != std::string::npos && result.code.find("register(s1)") != std::string::npos &&
              result.code.find(".Sample(") != std::string::npos,
          "texture and sampler binding");
    Check(InOrder(result.code, {"fn_apply", "float4 tint("}), "forward call order");
    const LoopShader::Source shared[] = {{"shared.wgsl", R"(
        const base = 0.5;
        const factor = base * 2.0;
        const unused = 3.0;
        struct Params { value: f32, }
        struct Spare { value: f32, }
        @group(0) @binding(0) var<uniform> params: Params;
        @group(0) @binding(1) var<uniform> spare: Spare;
        fn other() -> f32 { return spare.value * unused; }
        fn scale() -> f32 { return params.value * factor; }
        @fragment fn draw() -> @location(0) vec4f { return vec4f(scale()); }
    )"}};
    for (auto compile : {LoopShader::CompileHlsl, LoopShader::CompileMsl})
    {
        const auto output = compile(shared, {});
        Check(output.error.empty(), output.error);
        for (const char* live : {"g_base", "g_factor", "struct T_Params", "g_params", "fn_scale"})
            Check(output.code.find(live) != std::string::npos, std::string("missing transitive dependency: ") + live);
        for (const char* dead : {"g_unused", "T_Spare", "g_spare", "fn_other", "make_Params"})
            Check(output.code.find(dead) == std::string::npos, std::string("unused declaration emitted: ") + dead);
    }
    const LoopShader::Source shadow[] = {{"shadow.wgsl", R"(
        struct Value { x: f32, }
        fn select(v: Value) -> f32 { return v.x; }
        @fragment fn draw() -> @location(0) f32 {
            var v: Value;
            return select(v);
        }
    )"}};
    for (auto compile : {LoopShader::CompileHlsl, LoopShader::CompileMsl})
    {
        const auto output = compile(shadow, {});
        Check(output.error.empty(), output.error);
        Check(output.code.find("struct T_Value") != std::string::npos && output.code.find("fn_select(v_v)") != std::string::npos,
              "a user-defined function must take precedence over a builtin with the same name");
    }
    Reject("fn unused() -> u32 { return false; } @compute @workgroup_size(1) fn f() {}", "expected u32");
    const auto fragment = LoopShader::CompileMsl(sources, {{{0, 4}, 1}});
    Check(fragment.error.empty(), fragment.error);
    Check(fragment.code.find("g_image [[texture(3)]]") != std::string::npos &&
              fragment.code.find("g_filter [[sampler(1)]]") != std::string::npos &&
              fragment.code.find("g_image.sample(g_filter, v_uv)") != std::string::npos &&
              fragment.code.find("[[user(loc0), center_perspective]]") != std::string::npos &&
              fragment.code.find("[[color(0)]]") != std::string::npos,
          "Metal fragment bindings and interpolation");
    const LoopShader::Source sample[] = {{"sample.wgsl", R"(
        @group(0) @binding(0) var tex: texture_2d<f32>;
        @group(0) @binding(1) var point: sampler;
        @fragment fn repeat_uv(@location(0) uv: vec2f) -> @location(0) vec4f {
            let wrapped = uv % vec2f(1f);
            let coord = select(wrapped, -wrapped, wrapped < vec2f(0.0));
            return textureSampleLevel(tex, point, coord, 0.0);
        }
    )"}};
    const auto sampled = LoopShader::CompileMsl(sample);
    Check(sampled.error.empty(), sampled.error);
    Check(sampled.code.find("fmod(v_uv, float2(1.0f))") != std::string::npos &&
              sampled.code.find("select(v_wrapped, (-v_wrapped),") != std::string::npos &&
              sampled.code.find("g_tex.sample(g_point, v_coord, level(0.0f))") != std::string::npos,
          "Metal floating-point remainder, vector select and explicit sample level");
    const LoopShader::Source geometry[] = {{"geometry.wgsl", R"(
        enable clip_distances;
        alias Planes = array<f32, 4>;
        struct Item { id: u32, }
        struct Output {
            @builtin(position) pos: vec4f,
            @builtin(clip_distances) planes: Planes,
            @location(0) @interpolate(flat) id: u32,
        }
        @group(1) @binding(0) var<uniform> first: Item;
        @group(2) @binding(0) var<storage, read> items: array<Item>;
        fn read_id() -> u32 { return items[first.id].id; }
        fn lookup() -> u32 { return read_id(); }
        @vertex fn draw(@location(2) p: vec4f) -> Output {
            return Output(p, Planes(p.x, p.y, p.z, p.w), lookup());
        }
        @vertex fn simple() -> @builtin(position) vec4f { return vec4f(1.0); }
    )"}};
    Check(LoopShader::CompileMsl(geometry).error.find("overlapping Metal buffer") != std::string::npos, "shared Metal buffer slots");
    const auto vertex = LoopShader::CompileMsl(geometry, {{{1, 0}, 2}, {{2, 0}, 3}});
    Check(vertex.error.empty(), vertex.error);
    Check(vertex.code.find("constant T_Item& g_first [[buffer(2)]]") != std::string::npos &&
              vertex.code.find("const device T_Item* g_items [[buffer(3)]]") != std::string::npos &&
              vertex.code.find("fn_read_id(g_first, g_items)") != std::string::npos &&
              vertex.code.find("fn_lookup(g_first, g_items)") != std::string::npos &&
              vertex.code.find("vertex Output_simple simple()") != std::string::npos,
          "Metal resources must follow transitive calls and stay local to their entry point");
    Check(vertex.code.find("[[attribute(2)]]") != std::string::npos && vertex.code.find("[[stage_in]]") != std::string::npos &&
              vertex.code.find("[[user(loc0), flat]]") != std::string::npos &&
              vertex.code.find("float m_planes [[clip_distance]] [4]") != std::string::npos &&
              vertex.code.find("{result.m_planes.x, result.m_planes.y, result.m_planes.z, result.m_planes.w}") != std::string::npos,
          "Metal vertex attributes, flat varyings and clip plane order");
    const LoopShader::Source compute[] = {{"filter.wgsl", R"(
        @group(0) @binding(0) var src: texture_2d<f32>;
        @group(0) @binding(1) var dst: texture_storage_2d<rgba16float, write>;
        @compute @workgroup_size(8, 4) fn copy(@builtin(global_invocation_id) id: vec3u) {
            textureStore(dst, id.xy, textureLoad(src, id.xy, 0));
        }
    )"}};
    const auto kernel = LoopShader::CompileMsl(compute);
    Check(kernel.error.empty(), kernel.error);
    Check(kernel.code.find("[[max_total_threads_per_threadgroup(32)]] kernel void copy(") != std::string::npos &&
              kernel.code.find("[[thread_position_in_grid]]") != std::string::npos &&
              kernel.code.find("g_dst.write(g_src.read(uint2(v_id.xy), 0), uint2(v_id.xy))") != std::string::npos,
          "Metal compute dispatch and texture operations");
    Check(LoopShader::CompileMsl(compute, {{{0, 1}, 0}}).error.find("overlapping Metal texture") != std::string::npos,
          "sampled and writable Metal textures share slots");
    const LoopShader::Source layout[] = {{"params.wgsl", R"(
        struct Params { a: vec3f, b: f32, }
        @group(0) @binding(0) var<uniform> params: Params;
        @compute @workgroup_size(1) fn run() {}
    )"}};
    Check(LoopShader::CompileMsl(layout).error.find("layout differs from Metal") != std::string::npos, "Metal vec3 size mismatch");
    const LoopShader::Source invalid[] = {sources[0], {"common.wgsl", "\nfn apply(c: vec4f, a: f32) -> vec4f {\n return c.r;\n}"}};
    Check(LoopShader::CompileHlsl(invalid).error.starts_with("common.wgsl:3:11:"), "wrong module or token in diagnostic");
    Reject("@fragment fn tint() -> @location(0) vec4f { return vec4f(1.0, 2.0); }", "component count");
    Reject("@compute @workgroup_size(1) fn f() { let x = 2u; x++; }", "mutable local");
    Reject("@compute @workgroup_size(1) fn f() { var a = 2u; a = 1.0; }", "expected u32");
    Reject("@compute @workgroup_size(1) fn f() { if true { let a = 1u; } let b = a; }", "unknown identifier");
    Reject("@compute @workgroup_size(1) fn f() { let a = vec2f(1.0).z; }", "invalid member");
    Reject("@compute @workgroup_size(1) fn f() { /*", "unterminated");
    Reject("fn recurse() { recurse(); } @compute @workgroup_size(1) fn f() { recurse(); }", "recursive");
    Reject("@vertex fn f() -> @builtin(position) vec4f { return vec4f(1.);", "expected");
    Reject("@group(1) @binding(0) var a: sampler; @group(2) @binding(0) var b: sampler; "
           "@compute @workgroup_size(1) fn f() {}",
           "overlapping");
    Reject("@compute @workgroup_size(0) fn f() {}", "positive");
    Reject("@compute @workgroup_size(32, 32, 2) fn f() {}", "SM5 limits", true);
    Reject("struct Params { a: f32, b: vec2f, } @group(0) @binding(0) var<uniform> params: Params;"
           "@compute @workgroup_size(1) fn f() {}",
           "explicit padding", true);
    Reject("@fragment fn f(@location(1) i: u32) -> @location(0) vec4f { return vec4f(f32(i)); }", "interpolate");
    Reject("fn helper() {}", "entry point");
    return failures ? 1 : 0;
}
