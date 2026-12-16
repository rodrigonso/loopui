fn kawase(ctx: ShaderContext, source: texture_2d<f32>, offset: f32) -> vec3f {
    let d = (offset + 0.5) / ctx.resolution;
    var sum = textureSampleLevel(source, linear_clamp, ctx.uv - d, 0.0).rgb;
    sum += textureSampleLevel(source, linear_clamp, ctx.uv + vec2f(d.x, -d.y), 0.0).rgb;
    sum += textureSampleLevel(source, linear_clamp, ctx.uv + vec2f(-d.x, d.y), 0.0).rgb;
    sum += textureSampleLevel(source, linear_clamp, ctx.uv + d, 0.0).rgb;
    return sum * 0.25;
}
