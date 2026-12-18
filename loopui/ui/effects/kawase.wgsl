fn sample_box(source: texture_2d<f32>, uv: vec2f, d: vec2f) -> vec3f {
    var sum = textureSampleLevel(source, linear_clamp, uv - d, 0.0).rgb;
    sum += textureSampleLevel(source, linear_clamp, uv + vec2f(d.x, -d.y), 0.0).rgb;
    sum += textureSampleLevel(source, linear_clamp, uv + vec2f(-d.x, d.y), 0.0).rgb;
    sum += textureSampleLevel(source, linear_clamp, uv + d, 0.0).rgb;
    return sum * 0.25;
}

fn kawase(ctx: ShaderContext, source: texture_2d<f32>, offset: f32) -> vec3f {
    return sample_box(source, ctx.uv, (offset + 0.5) / ctx.resolution);
}
