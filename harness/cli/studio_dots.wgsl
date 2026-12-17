struct Dots {
    spacing: f32,
    tone: f32,
    opacity: f32,
}

fn shade(ctx: ShaderContext, dots: Dots) -> vec4f {
    let p = (ctx.position - ctx.resolution * 0.5) / (ctx.scale * dots.spacing);
    let d = length(fract(p + 0.5) - 0.5) * dots.spacing;
    return vec4f(vec3f(dots.tone), dots.opacity * (1.0 - smoothstep(0.35, 1.15, d)));
}
