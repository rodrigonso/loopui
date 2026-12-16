struct DownscaleParams {
    origin: vec2u,
    source_size: vec2u,
}

@group(0) @binding(0) var<uniform> params: DownscaleParams;
@group(2) @binding(0) var source: texture_2d<f32>;
@group(2) @binding(1) var destination: texture_storage_2d<rgba16float, write>;

// Keep the 4x4 taps independent for the texture unit, but sum in raster order.
fn add_row(sum: vec4f, p: vec2u, hi: vec2u) -> vec4f {
    let a = textureLoad(source, min(p, hi), 0);
    let b = textureLoad(source, min(p + vec2u(1, 0), hi), 0);
    let c = textureLoad(source, min(p + vec2u(2, 0), hi), 0);
    let d = textureLoad(source, min(p + vec2u(3, 0), hi), 0);
    return sum + a + b + c + d;
}

@compute @workgroup_size(16, 16)
fn loopui_downscale(@builtin(global_invocation_id) id: vec3u) {
    let offset = id.xy * 4u;
    if any(offset >= params.source_size) { return; }
    let base = params.origin + offset;
    let hi = params.origin + params.source_size - 1u;
    var sum = add_row(vec4f(0.0), base, hi);
    sum = add_row(sum, base + vec2u(0, 1), hi);
    sum = add_row(sum, base + vec2u(0, 2), hi);
    sum = add_row(sum, base + vec2u(0, 3), hi);
    textureStore(destination, id.xy, sum * (1.0 / 16.0));
}
