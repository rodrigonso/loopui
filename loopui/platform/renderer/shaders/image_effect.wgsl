struct ImageParams {
    a: vec4f,
    b: vec4f,
    c: vec4f,
    d: vec4f,
}

@group(1) @binding(3) var<uniform> image_params: ImageParams;

@fragment
fn loopui_image_fragment(f: QuadFragment) -> @location(0) vec4f {
    let pixel = sample_image(f);
    let straight = vec4f(pixel.rgb / max(pixel.a, 1e-8), pixel.a);
    let result = saturate(image_effect(straight, f.uv, image_params));
    return vec4f(result.rgb * result.a, result.a) * f.color * clip_coverage(f.position.xy, f.mask);
}
