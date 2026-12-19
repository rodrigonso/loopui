fn shade(ctx: ShaderContext, source: texture_2d<f32>) -> vec4f {
    return vec4f(wide_blur(ctx, source), 1.0);
}
