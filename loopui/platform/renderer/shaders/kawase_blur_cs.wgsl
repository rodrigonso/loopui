// LoopUIKawaseParams: the UV limit starts at byte 20, not a vec2's aligned byte 24.
struct KawaseParams {
    texel: vec2f,
    size: vec2u,
    offset: f32,
    max_u: f32,
    max_v: f32,
    padding: f32,
}

@group(0) @binding(0) var<uniform> params: KawaseParams;
@group(0) @binding(1) var source: texture_2d<f32>;
@group(0) @binding(2) var destination: texture_storage_2d<rgba16float, write>;
@group(0) @binding(3) var linear_clamp: sampler;

@compute @workgroup_size(16, 16)
fn loopui_kawase_blur(@builtin(global_invocation_id) id: vec3u) {
    if any(id.xy >= params.size) { return; }

    let uv = (vec2f(id.xy) + 0.5) * params.texel;
    let d = (params.offset + 0.5) * params.texel;
    // Clamp to live content, not the allocated surface left over from a larger frame.
    let lo = 0.5 * params.texel;
    let hi = vec2f(params.max_u, params.max_v);
    var sum = textureSampleLevel(source, linear_clamp, clamp(uv - d, lo, hi), 0.0);
    sum += textureSampleLevel(source, linear_clamp, clamp(uv + vec2f(d.x, -d.y), lo, hi), 0.0);
    sum += textureSampleLevel(source, linear_clamp, clamp(uv + vec2f(-d.x, d.y), lo, hi), 0.0);
    sum += textureSampleLevel(source, linear_clamp, clamp(uv + d, lo, hi), 0.0);
    textureStore(destination, id.xy, sum * 0.25);
}
