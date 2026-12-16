struct ShaderContext {
    uv: vec2f,
    position: vec2f,
    resolution: vec2f,
    pointer: vec2f,
    time: f32,
    delta: f32,
    scale: f32,
    hover: f32,
    hostOrigin: vec2f,
    hostSize: vec2f,
    cornerRadii: vec4f,
}

fn loopui_shader_context(f: QuadFragment, geometry: vec4f, frame: vec4f) -> ShaderContext {
    let uv = f.local / (2.0 * f.extent);
    return ShaderContext(uv, uv * geometry.xy, geometry.xy, geometry.zw,
                         frame.x, frame.y, frame.z, frame.w, f.extra.xy, f.extra.zw, f.radii);
}

fn sample_image(input: texture_2d<f32>, uv: vec2f) -> vec4f {
    let pixel = textureSample(input, linear_clamp, uv);
    return vec4f(pixel.rgb / max(pixel.a, 1e-8), pixel.a);
}
