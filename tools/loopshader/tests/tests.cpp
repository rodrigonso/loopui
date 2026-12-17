#include "loopshader.h"
#include <initializer_list>
#include <iostream>
#include <string_view>

namespace
{
    int failures = 0;
    const std::string kernel = "@compute @workgroup_size(1) fn run() { ";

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

    void CheckRejected(const LoopShader::Result& result, const std::string& reason, const std::string& location = "app.wgsl:")
    {
        Check(result.code.empty() && result.error.starts_with(location) && result.error.find(reason) != std::string::npos,
              "expected " + location + " " + reason + ", got: " + result.error);
    }

    void Reject(const std::string& input, const std::string& reason, bool hlslOnly = false)
    {
        const LoopShader::Source sources[] = {{"bad.wgsl", input}};
        CheckRejected(LoopShader::CompileHlsl(sources), reason, "bad.wgsl:");
        if (!hlslOnly) CheckRejected(LoopShader::CompileMsl(sources), reason, "bad.wgsl:");
    }

    void RejectExpression(const std::string& expression, const std::string& reason)
    {
        Reject(kernel + "let a = " + expression + "; }", reason);
    }

    void CheckValidation()
    {
        RejectExpression("4294967296u", "out of range for u32");
        RejectExpression("0x100000000u", "out of range for u32");
        RejectExpression("0xffffffffu + 1", "out of range for u32");
        RejectExpression("9223372036854775807 * 2", "integer overflow");
        RejectExpression("(-9223372036854775807 - 1) * -1", "integer overflow");
        RejectExpression("012", "leading zero");
        Reject(kernel + "let a: u32 = -1; }", "out of range for u32");
        RejectExpression("2147483648", "out of range for i32");
        RejectExpression("1e39f", "out of range for f32");
        RejectExpression("1.0 * 2i", "cannot combine f32 and i32");
        Reject(kernel + "var a = 1.0; a += vec2f(2); }", "cannot combine f32 and vec2f");
        Reject(kernel + "var a = 1.0; a++; }", "expected integer variable");
        RejectExpression("vec2f(1.0)[2]", "index 2 out of bounds");
        RejectExpression("vec4u(0)[-1]", "index -1 out of bounds");
        RejectExpression("vec2f(1.0)[min(2, 3)]", "index 2 out of bounds");
        RejectExpression("vec4u(0)[max(1u, 1u << 2)]", "index 4 out of bounds");
        RejectExpression("vec2f()[clamp(5, 0, 2)]", "index 2 out of bounds");
        RejectExpression("clamp(1, 2, 0)", "lower bound exceeds upper bound");
        RejectExpression("mat2x2f()[1u / u32()]", "integer division by zero");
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
        const auto compile = [](const std::string& body, bool metal = false, const std::string& helpers = "")
        {
            return LoopShader::CompileAppShader({{"app.wgsl", body}, {"helpers.wgsl", helpers}, {"shared.wgsl", R"(
                struct ShaderContext { uv: vec2f, position: vec2f, time: f32, delta: f32, cornerRadii: vec4f }
                struct QuadFragment { @builtin(position) position: vec4f, @location(0) uv: vec2f,
                                      @location(1) color: vec4f, @location(2) @interpolate(flat) mask: u32,
                                      @location(3) @interpolate(flat) shader_offset: u32 }
                fn loopui_shader_context(f: QuadFragment, g: vec4f, t: vec4f) -> ShaderContext {
                    return ShaderContext(f.uv, f.uv * g.xy, t.x, t.y, vec4f());
                }
                fn clip_coverage(pos: vec2f, mask: u32) -> f32 { return 1.0; }
            )"}}, "Effect", metal, 2);
        };
        for (bool metal : {false, true})
        {
            const auto result = compile(R"(
                struct Params { time: f32, tint: vec3<f32>, offset: vec2<i32>, mode: u32 }
                fn unused(ctx: ShaderContext) -> f32 { return ctx.time; }
                fn shade(ctx: ShaderContext, p: Params, image: texture_2d<f32>) -> vec4<f32> {
                    return vec4<f32>(p.tint, fwidth(ctx.position.x) * p.time);
                }
            )", metal);
            Check(result.error.empty() && !result.code.empty(), "app translation: " + result.error);
            Check(result.code.find(metal ? "as_type<float4>" : "asfloat(") != std::string::npos &&
                  result.code.find(metal ? "as_type<int4>" : "asint(") != std::string::npos &&
                  result.code.find("m_shader_offset") != std::string::npos, "typed per-instance parameter loads");
            const auto cast = compile("fn shade(c: ShaderContext) -> vec4f { return bitcast<vec4<f32>>(vec4u(8u >> 1u)); }", metal);
            Check(cast.error.empty() && cast.code.find("8u >> 1u") != std::string::npos, "nested bitcast and shift: " + cast.error);
            Check(InOrder(result.header, {"f32 time", "f32 tint[3]", "i32 offset[2]", "u32 mode", "Renderer::ShaderInput image",
                "uniforms + 16, &p.tint", "uniforms + 32, &p.offset", "uniforms + 48, &p.mode", "false }, uniforms, 64, inputs, 1"}),
                "app numeric slots, separate texture argument and static clock");
            const auto clock = compile("fn phase(c: ShaderContext) -> f32 { return c.delta; }"
                                       "fn shade(c: ShaderContext) -> vec4f { return vec4f(phase(c)); }", metal);
            Check(clock.header.find("true }, nullptr, 0") != std::string::npos, "clock access through helper: " + clock.error);
            const auto shared = compile("fn shade(c: ShaderContext, p: Settings) -> vec4f { return glow(c, p); }", metal,
                "struct Settings { amount: f32 } fn glow(c: ShaderContext, p: Settings) -> vec4f { return c.cornerRadii * p.amount * c.time; }");
            Check(InOrder(shared.header, {"f32 amount", "true }, uniforms, 16"}), "settings and clock from module: " + shared.error);
            const auto transforms = compile(R"(
                alias Transforms = array<Transform, 2>;
                struct Settings { transforms: Transforms, offsets: array<vec2<f32>, 2> }
                fn apply(m: array<Transform, 2>, uv: vec2f) -> vec2f { return m[1] * vec3f(uv, 1); }
                fn shade(c: ShaderContext, p: Settings) -> vec4f {
                    let uv = apply(p.transforms, c.uv) + p.offsets[0];
                    return vec4f(uv, 0, 1);
                }
            )", metal, "alias Transform = mat3x2f;");
            Check(InOrder(transforms.header, {"f32 transforms[2][3][2]", "f32 offsets[2][2]", "uniforms + 80, &p.transforms[1][2]",
                                              "uniforms + 96, &p.offsets[0]", "uniforms, 128,"}),
                  "matrix columns and array elements must occupy separate uniform slots: " + transforms.error);
        }
        const std::string shade = "fn shade(c: ShaderContext) -> vec4f { return vec4f(); }";
        const std::string withParams = "fn shade(c: ShaderContext, p: Params) -> vec4f { return vec4f(); }";
        CheckRejected(compile(shade, false, "@fragment fn other() -> @location(0) vec4f { return vec4f(); }"),
                      "stage entry points", "helpers.wgsl:");
        CheckRejected(compile("", false, shade), "main shader", "helpers.wgsl:");
        CheckRejected(LoopShader::CompileAppShader({{"app.wgsl", shade}}, "class", false), "C++");
        CheckRejected(compile(withParams, false, "struct Params { template: f32 }"), "C++", "helpers.wgsl:1:17:");
        CheckRejected(compile("fn shade(c: ShaderContext, new: texture_2d<f32>) -> vec4f { return vec4f(); }"), "C++");
        CheckRejected(compile("struct Params { weights: array<mat4x4f, 64> } " + withParams), "per-instance limit");
        CheckRejected(compile("fn shade(c: ShaderContext) -> vec4f { return bitcast<vec4f>(1u); }"), "equal width");
        CheckRejected(compile("fn shade(ctx: ShaderContext, n: f32) -> vec4f { return vec4f(n); }"), "parameter structure");
        CheckRejected(compile("fn shade(ctx: ShaderContext, a: texture_2d<f32>, b: texture_2d<f32>, c: texture_2d<f32>,"
                              "d: texture_2d<f32>, e: texture_2d<f32>) -> vec4f { return vec4f(1); }"), "four input");
    }

    void CheckAggregates()
    {
        const LoopShader::Source source[] = {{"aggregates.wgsl", R"(
            alias Palette = array<vec3<f32>, 2>;
            const colors = Palette(vec3f(1, 0, 0), vec3f(0, 1, 0));
            fn adjust(p: Palette, index: u32) -> vec3f { return p[index]; }
            @fragment fn transform(@location(0) uv: vec2f) -> @location(0) vec4f {
                let basis = mat2x3<f32>(1, 2, 3, 4, 5, 6);
                let product: mat2x2f = transpose(basis) * basis;
                var weights = array<f32, 5>(1, 2, 3, 4, 5);
                weights[1] += basis[1][0];
                let point: vec3f = basis * uv;
                let local: vec2f = point * basis;
                return vec4f(adjust(colors, 1u) * weights[1] + point, determinant(product) + local.y);
            }
        )"}};
        const auto hlsl = LoopShader::CompileHlsl(source);
        const auto msl = LoopShader::CompileMsl(source);
        Check(InOrder(hlsl.code, {"float2x3 v_basis", "mul(v_basis, transpose(v_basis))", "v_weights.items[1] +=",
                                  "mul(v_uv, v_basis)", "mul(v_basis, v_point)"}), "transposed HLSL matrix storage: " + hlsl.error);
        Check(InOrder(msl.code, {"float2x3(float3(", "transpose(v_basis) * v_basis", "v_weights.items[1] +=",
                                 "v_basis * v_uv", "v_point * v_basis"}), "column-major Metal matrix storage: " + msl.error);
        RejectExpression("mat2x3f() * vec3f()", "incompatible matrix operands");
        RejectExpression("mat2x3f() * mat2x3f()", "incompatible matrix operands");
        RejectExpression("mat3x2f()[3]", "out of bounds");
        RejectExpression("determinant(mat2x3f())", "square matrix");
        RejectExpression("mat2x2f(vec3f(1), vec3f(0))", "expected vec2f");
        Reject(kernel + "var v: array<f32, 0>; }", "length must be positive");
        Reject(kernel + "var v: array<Unknown, 2>; }", "array element");
        Reject("alias Pair = array<f32, 2>; " + kernel + "var v: array<Pair, 2>; }", "nested arrays");
        RejectExpression("array<vec2f, 2>(vec2f(), vec3f())", "expected vec2f");
        Reject(kernel + "var a: array<i32, 3>; a[3] = 1; }", "out of bounds");
    }

    void CheckSwitchAndDiscard()
    {
        const LoopShader::Source source[] = {{"control.wgsl", R"(
            fn mask(x: f32) -> bool { if x < 0.0 { discard; } return true; }
            @fragment fn choose(@location(0) x: f32) -> @location(0) vec4f {
                var v = 0.0;
                for (var i = 0; i < 4; i++) {
                    switch (i) {
                        case i32(), clamp(2, 0, 1): { continue; }
                        case 2 { v += x; break; }
                        default { v += 2; }
                    }
                }
                if x > 0.0 && mask(v) { v += 1; }
                switch i32(x) {
                    case 1: { return vec4f(v); }
                    default: { return vec4f(x); }
                }
            }
        )"}};
        for (auto compile : {LoopShader::CompileHlsl, LoopShader::CompileMsl})
        {
            const auto result = compile(source, {});
            const bool hlsl = compile == LoopShader::CompileHlsl;
            Check(InOrder(result.code, {hlsl ? "discard;" : "discard_fragment();", "case 0:", "case 1:",
                                        hlsl ? "wg_continue" : "continue;", "case 2:", "break;", "default:", "break;",
                                        hlsl ? "continue;" : "}", "if (wg_cond", "fn_mask(v_v)"}),
                  "switch exits, implicit breaks and short-circuited discard: " + result.error);
        }
        Reject(kernel + "switch 0 { case 0: {} } }", "requires a default");
        Reject(kernel + "switch 0 { case 1, 1: {} default: {} } }", "duplicate switch case");
        Reject(kernel + "switch 0u { case 2u, clamp(3u, 1u, 2u): {} default: {} } }", "duplicate switch case");
        Reject(kernel + "switch 0 { default {} default {} } }", "duplicate switch default");
        Reject(kernel + "var x = 0; switch x { case x {} default {} } }", "constant integer");
        Reject(kernel + "switch 0 { default { continue; } } }", "continue outside");
        Reject(kernel + "switch 0.5 { default {} } }", "switch expects an integer");
        Reject("fn drop() { discard; }" + kernel + "drop(); }", "discard requires a fragment");
        Reject("@vertex fn v() -> @builtin(position) vec4f { discard; return vec4f(); }", "discard requires a fragment");
    }

    void CheckFragmentMath()
    {
        const LoopShader::Source math[] = {{"math.wgsl", R"(
            fn gradient(p: vec2<f32>) -> vec2f {
                return dpdx(p) + dpdy(p) + fwidth(p);
            }
            @fragment fn light(@location(0) uv: vec2f) -> @location(0) vec4f {
                let p = fract(uv) - vec2f(0.5);
                let cell = floor(uv) + round(uv) - trunc(uv);
                let angle = atan2(p.y, p.x) + tan(asin(p.x)) - acos(p.y);
                let gain = pow(abs(angle), 2) + exp2(log(1 + abs(angle)));
                let n = normalize(vec3f(p, inverseSqrt(gain)));
                let ray = vec3f(0, 0, -1);
                let value = cross(n, ray) + reflect(ray, n) + refract(ray, n, 0.75);
                let mask = step(vec2f(0), gradient(p)) * sign(p);
                let side = sign(vec2<i32>(cell));
                return vec4f(value * sqrt(gain), distance(mask, vec2f(side)));
            }
        )"}};
        const auto hlsl = LoopShader::CompileHlsl(math);
        const auto msl = LoopShader::CompileMsl(math);
        Check(InOrder(hlsl.code, {"ddx(", "ddy(", "fwidth(", "frac(", "round(", "rsqrt(", "float2(sign("}),
              "HLSL math intrinsics: " + hlsl.error);
        Check(InOrder(msl.code, {"dfdx(", "dfdy(", "fwidth(", "fract(", "rint(", "rsqrt(", "clamp(int2("}),
              "Metal math intrinsics: " + msl.error);

        Reject("fn edge(x: f32) -> f32 { return fwidth(x); } fn helper() -> f32 { return edge(1); }"
               "@fragment fn a() -> @location(0) f32 { return helper(); }" + kernel + "let v = helper(); }",
               "fwidth requires a fragment");
        Reject("@vertex fn run() -> @builtin(position) vec4f { return dpdy(vec4f(1)); }", "dpdy requires a fragment");
        RejectExpression("floor(1i)", "floating-point");
        RejectExpression("sign(vec2u(1))", "signed arguments");
        RejectExpression("normalize(1.0)", "expects vectors");
        RejectExpression("cross(vec2f(0), vec2f(1))", "cross expects vec3f");
        RejectExpression("refract(vec3f(0), vec3f(1), vec3f(1))", "expected f32");
        RejectExpression("step(vec2f(0), vec3f(1))", "expected vec2f");
        RejectExpression("atan2(1.0)", "expects 2 arguments");
    }

    void CheckLoops()
    {
        const LoopShader::Source loops[] = {{"loops.wgsl", R"(
            @fragment fn accumulate(@location(0) uv: vec2f) -> @location(0) vec4f {
                var color: vec4<f32>=vec4<f32>();
                var count = vec2<u32>(0);
                var gains = array<f32, 2>(1, 2);
                for (var i = 0; i < 4; i++) {
                    if i == 1 { continue; }
                    gains[i & 1] += uv.x;
                    color[i] += gains[0];
                    count.y++;
                    while count.y > 0u { count.y--; if uv.y > 0.0 { break; } }
                }
                for (;;) { color.a = 1; break; }
                let i = vec2<bool>(uv > vec2f(0));
                if all(i) { color.r *= uv.y; }
                return color;
            }
        )"}};
        const LoopShader::Source effects[] = {{"effects.wgsl", R"(
            @group(0) @binding(0) var dst: texture_storage_2d<rgba16float, write>;
            fn mark(i: i32) -> i32 { textureStore(dst, vec2i(i, 0), vec4f(1)); return i; }
            @compute @workgroup_size(1) fn run() {
                for (var i = 0; i < 4 && mark(i) >= 0; i = mark(i) + 1) {
                    if i == 1 { continue; }
                    if i == 3 { break; }
                }
            }
        )"}};
        for (auto compile : {LoopShader::CompileHlsl, LoopShader::CompileMsl})
        {
            const auto loop = compile(loops, {});
            const bool hlsl = compile == LoopShader::CompileHlsl;
            const auto gain = hlsl ? "int2(0, 1) == (v_i & 1)) ? (v_gains + v_uv.x) : v_gains" : "v_gains[(v_i & 1)] += v_uv.x";
            const auto write = hlsl ? "int4(0, 1, 2, 3) == v_i) ? (v_color + v_gains[0]) : v_color" : "v_color[v_i] += v_gains[0]";
            Check(InOrder(loop.code, {"for (int v_i = 0;", "v_i++", "continue;", gain, write, "v_count.y++;", "while", "v_count.y--;",
                                      "break;", "v_color.a = 1.0", "break;", "v_color.r *="}),
                  "scoped loop and component writes: " + loop.error);
            if (hlsl)
                Check(InOrder(loop.code, {"v_count = ", "{", "[loop] for (int v_i", "v_count.y--;", "}", "}", "}", "[unroll]"}),
                      "FXC needs a block to end the lifetime of a for variable");
            const auto effect = compile(effects, {});
            Check(InOrder(effect.code, {"for (int v_i = 0;", "wg_first", " = false", "if (!wg_first", "fn_mark(v_i",
                                        "v_i = ", "}", "v_i < 4", "if (wg_cond", "fn_mark(v_i", "break;", "continue;"}),
                  "update must run after continue but not before the initial test: " + effect.error);
        }
        Reject(kernel + "break; }", "break outside a loop");
        Reject("fn skip() { continue; }" + kernel + "while true { skip(); } }", "continue outside a loop");
        Reject(kernel + "for (var i = 0; i < 3; i++) {} i++; }", "unknown identifier");
        Reject(kernel + "for (; 1; ) {} }", "expected bool");
        Reject(kernel + "for (;; i++) { var i = 0; } }", "unknown identifier");
        Reject(kernel + "for (;;) { while true { break; } continue; } }", "loop has no exit");
        Reject(kernel + "while true { continue; break; } }", "unreachable");
        Reject(kernel + "var v: vec3<f16>; }", "vector scalar type");
        Reject(kernel + "let v = vec2f(1); v.x = 0; }", "mutable local");
        Reject(kernel + "var v = vec2f(1); v.xy = vec2f(0); }", "multi-component swizzle");
        Reject(kernel + "var v = vec2f(1); v[2] = 0; }", "index 2 out of bounds");
        Reject(kernel + "var v = vec2f(1); v.y = true; }", "expected f32");
    }

    void CheckExpressions()
    {
        const LoopShader::Source numbers[] = {{"numbers.wgsl", R"(
            const scale = 1 + 1;
            fn positive(vec2: u32) -> bool { return vec2 < 4 && vec2 > 0; }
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
    CheckAggregates();
    CheckSwitchAndDiscard();
    CheckFragmentMath();
    CheckLoops();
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
    const auto copy = LoopShader::CompileMsl(compute);
    Check(copy.error.empty(), copy.error);
    Check(copy.code.find("[[max_total_threads_per_threadgroup(32)]] kernel void copy(") != std::string::npos &&
              copy.code.find("[[thread_position_in_grid]]") != std::string::npos &&
              copy.code.find("g_dst.write(g_src.read(uint2(v_id.xy), 0), uint2(v_id.xy))") != std::string::npos,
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
