struct ComposeParams {
    tint: vec4f,
    luminosity: f32,
    opacity: f32,
    saturation: f32,
    padding: f32,
    size: vec2u,
    padding2: vec2u,
}

@group(0) @binding(0) var<uniform> params: ComposeParams;
@group(0) @binding(1) var source: texture_2d<f32>;
@group(0) @binding(2) var destination: texture_storage_2d<rgba16float, write>;

fn lum(c: vec3f) -> f32 {
    return dot(c, vec3f(0.3, 0.59, 0.11));
}

// W3C SetLum/ClipColor keeps near-black backdrops neutral when applying the tint.
fn set_lum(rgb: vec3f, value: f32) -> vec3f {
    var c = rgb + (value - lum(rgb));
    let l = lum(c);
    let lo = min(min(c.r, c.g), c.b);
    let hi = max(max(c.r, c.g), c.b);
    if lo < 0.0 { c = l + (c - l) * l / max(l - lo, 1e-6); }
    if hi > 1.0 { c = l + (c - l) * (1.0 - l) / max(hi - l, 1e-6); }
    return c;
}

@compute @workgroup_size(16, 16)
fn loopui_compose(@builtin(global_invocation_id) id: vec3u) {
    if any(id.xy >= params.size) { return; }
    let blurred = textureLoad(source, id.xy, 0).rgb;
    let boosted = saturate(mix(vec3f(lum(blurred)), blurred, params.saturation));
    let layer = mix(boosted, set_lum(boosted, params.luminosity), params.opacity);
    let color = mix(layer, set_lum(params.tint.rgb, lum(layer)), params.tint.a);
    textureStore(destination, id.xy, vec4f(saturate(color), 1.0));
}
