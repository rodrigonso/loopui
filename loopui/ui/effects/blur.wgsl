struct Blur {
    radius: f32,
}

fn shade(ctx: ShaderContext, p: Blur, source: texture_2d<f32>) -> vec4f {
    return vec4f(kawase(ctx, source, p.radius), 1.0);
}
