struct ShaderContext {
    uv: vec2f,
    position: vec2f,
    resolution: vec2f,
    pointer: vec2f,
    time: f32,
    delta: f32,
    scale: f32,
    hover: f32,
}

fn sample_image(input: texture_2d<f32>, uv: vec2f) -> vec4f {
    let pixel = textureSample(input, linear_clamp, uv);
    return vec4f(pixel.rgb / max(pixel.a, 1e-8), pixel.a);
}
