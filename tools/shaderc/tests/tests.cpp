#include "shaderc.h"
#include <iostream>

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

    void Reject(const std::string& input, const std::string& reason)
    {
        const shaderc::Source sources[] = {{"bad.wgsl", input}};
        const auto r = shaderc::CompileHlsl(sources);
        Check(r.code.empty() && r.error.starts_with("bad.wgsl:") && r.error.find(reason) != std::string::npos,
              "expected " + reason + ", got: " + r.error);
    }
}

int main()
{
    const shaderc::Source sources[] = {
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
    const auto result = shaderc::CompileHlsl(sources, {{{0, 4}, 1}});
    Check(result.error.empty(), result.error);
    Check(result.code.find("register(t3)") != std::string::npos && result.code.find("register(s1)") != std::string::npos &&
              result.code.find(".Sample(") != std::string::npos,
          "texture and sampler binding");
    Check(result.code.find("fn_apply") < result.code.find("float4 tint("), "forward call order");
    const shaderc::Source shared[] = {{"shared.wgsl", R"(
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
    for (auto compile : {shaderc::CompileHlsl, shaderc::CompileMsl})
    {
        const auto output = compile(shared, {});
        Check(output.error.empty(), output.error);
        for (const char* live : {"g_base", "g_factor", "struct T_Params", "g_params", "fn_scale"})
            Check(output.code.find(live) != std::string::npos, std::string("missing transitive dependency: ") + live);
        for (const char* dead : {"g_unused", "T_Spare", "g_spare", "fn_other", "make_Params"})
            Check(output.code.find(dead) == std::string::npos, std::string("unused declaration emitted: ") + dead);
    }
    const shaderc::Source shadow[] = {{"shadow.wgsl", R"(
        struct Value { x: f32, }
        fn select(v: Value) -> f32 { return v.x; }
        @fragment fn draw() -> @location(0) f32 {
            var v: Value;
            return select(v);
        }
    )"}};
    for (auto compile : {shaderc::CompileHlsl, shaderc::CompileMsl})
    {
        const auto output = compile(shadow, {});
        Check(output.error.empty(), output.error);
        Check(output.code.find("struct T_Value") != std::string::npos && output.code.find("fn_select(v_v)") != std::string::npos,
              "a user-defined function must take precedence over a builtin with the same name");
    }
    Reject("fn unused() -> u32 { return false; } @compute @workgroup_size(1) fn f() {}", "expected u32");
    const auto fragment = shaderc::CompileMsl(sources, {{{0, 4}, 1}});
    Check(fragment.error.empty(), fragment.error);
    Check(fragment.code.find("g_image [[texture(3)]]") != std::string::npos &&
              fragment.code.find("g_filter [[sampler(1)]]") != std::string::npos &&
              fragment.code.find("g_image.sample(g_filter, v_uv)") != std::string::npos &&
              fragment.code.find("[[user(loc0), center_perspective]]") != std::string::npos &&
              fragment.code.find("[[color(0)]]") != std::string::npos,
          "Metal fragment bindings and interpolation");
    const shaderc::Source sample[] = {{"sample.wgsl", R"(
        @group(0) @binding(0) var tex: texture_2d<f32>;
        @group(0) @binding(1) var point: sampler;
        @fragment fn repeat_uv(@location(0) uv: vec2f) -> @location(0) vec4f {
            let wrapped = uv % vec2f(1f);
            let coord = select(wrapped, -wrapped, wrapped < vec2f(0.0));
            return textureSampleLevel(tex, point, coord, 0.0);
        }
    )"}};
    const auto sampled = shaderc::CompileMsl(sample);
    Check(sampled.error.empty(), sampled.error);
    Check(sampled.code.find("fmod(v_uv, float2(1.0f))") != std::string::npos &&
              sampled.code.find("select(v_wrapped, (-v_wrapped),") != std::string::npos &&
              sampled.code.find("g_tex.sample(g_point, v_coord, level(0.0f))") != std::string::npos,
          "Metal floating-point remainder, vector select and explicit sample level");
    const shaderc::Source geometry[] = {{"geometry.wgsl", R"(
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
    Check(shaderc::CompileMsl(geometry).error.find("overlapping Metal buffer") != std::string::npos, "shared Metal buffer slots");
    const auto vertex = shaderc::CompileMsl(geometry, {{{1, 0}, 2}, {{2, 0}, 3}});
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
    const shaderc::Source compute[] = {{"filter.wgsl", R"(
        @group(0) @binding(0) var src: texture_2d<f32>;
        @group(0) @binding(1) var dst: texture_storage_2d<rgba16float, write>;
        @compute @workgroup_size(8, 4) fn copy(@builtin(global_invocation_id) id: vec3u) {
            textureStore(dst, id.xy, textureLoad(src, id.xy, 0));
        }
    )"}};
    const auto kernel = shaderc::CompileMsl(compute);
    Check(kernel.error.empty(), kernel.error);
    Check(kernel.code.find("[[max_total_threads_per_threadgroup(32)]] kernel void copy(") != std::string::npos &&
              kernel.code.find("[[thread_position_in_grid]]") != std::string::npos &&
              kernel.code.find("g_dst.write(g_src.read(uint2(v_id.xy), 0), uint2(v_id.xy))") != std::string::npos,
          "Metal compute dispatch and texture operations");
    Check(shaderc::CompileMsl(compute, {{{0, 1}, 0}}).error.find("overlapping Metal texture") != std::string::npos,
          "sampled and writable Metal textures share slots");
    const shaderc::Source layout[] = {{"params.wgsl", R"(
        struct Params { a: vec3f, b: f32, }
        @group(0) @binding(0) var<uniform> params: Params;
        @compute @workgroup_size(1) fn run() {}
    )"}};
    Check(shaderc::CompileMsl(layout).error.find("layout differs from Metal") != std::string::npos, "Metal vec3 size mismatch");
    const shaderc::Source invalid[] = {sources[0], {"common.wgsl", "\nfn apply(c: vec4f, a: f32) -> vec4f {\n return c.r;\n}"}};
    Check(shaderc::CompileHlsl(invalid).error.starts_with("common.wgsl:3:11:"), "wrong module or token in diagnostic");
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
    Reject("@compute @workgroup_size(32, 32, 2) fn f() {}", "SM5 limits");
    Reject("struct Params { a: f32, b: vec2f, } @group(0) @binding(0) var<uniform> params: Params;"
           "@compute @workgroup_size(1) fn f() {}",
           "explicit padding");
    Reject("@fragment fn f(@location(1) i: u32) -> @location(0) vec4f { return vec4f(f32(i)); }", "interpolate");
    Reject("fn helper() {}", "entry point");
    return failures ? 1 : 0;
}
