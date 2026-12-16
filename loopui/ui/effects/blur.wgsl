struct Blur {
    offset: f32,
}

fn shade(ctx: ShaderContext, p: Blur, source: texture_2d<f32>) -> vec4f {
    return vec4f(kawase(ctx, source, p.offset), 1.0);
}
