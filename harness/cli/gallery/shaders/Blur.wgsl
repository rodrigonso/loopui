struct BlurSettings {
    direction: vec2f,
}

// Run once along each axis.
fn shade(ctx: ShaderContext, settings: BlurSettings, source: texture_2d<f32>) -> vec4f {
    let extent = settings.direction * ctx.scale / ctx.resolution;
    let radius = max(1.0, length(extent * vec2f(textureDimensions(source))));
    let delta = extent / radius;
    var total = textureSampleLevel(source, linear_clamp, ctx.uv, 0.0).rgb;
    var weight = 1.0;
    // Each bilinear tap covers two source texels, even when the output is smaller.
    for (var i = 1.5; i <= radius + 0.5; i += 2.0) {
        let t = i / radius;
        let w = exp(-3.0 * t * t);
        let a = textureSampleLevel(source, linear_clamp, ctx.uv + i * delta, 0.0).rgb;
        let b = textureSampleLevel(source, linear_clamp, ctx.uv - i * delta, 0.0).rgb;
        total += (a + b) * (2.0 * w);
        weight += 4.0 * w;
    }
    return vec4f(total / weight, 1.0);
}
