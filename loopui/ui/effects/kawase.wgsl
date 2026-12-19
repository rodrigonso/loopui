fn sample_box(source: texture_2d<f32>, uv: vec2f, d: vec2f) -> vec3f {
    var sum = textureSampleLevel(source, linear_clamp, uv - d, 0.0).rgb;
    sum += textureSampleLevel(source, linear_clamp, uv + vec2f(d.x, -d.y), 0.0).rgb;
    sum += textureSampleLevel(source, linear_clamp, uv + vec2f(-d.x, d.y), 0.0).rgb;
    sum += textureSampleLevel(source, linear_clamp, uv + d, 0.0).rgb;
    return sum * 0.25;
}

fn kawase(ctx: ShaderContext, source: texture_2d<f32>, radius: f32) -> vec3f {
    return sample_box(source, ctx.uv, radius / ctx.resolution);
}

// Two Kawase passes at distances 0.625 and 1.125, combined with bilinear taps.
fn wide_blur(ctx: ShaderContext, source: texture_2d<f32>) -> vec3f {
    let nearWeight = 35.0 + 47.0;
    let outerWeight = 41.0 + 5.0;
    let farWeight = outerWeight / (nearWeight + outerWeight);
    let near = vec2f(47.0 / nearWeight) / ctx.resolution;
    let far = vec2f(2.0 + 5.0 / outerWeight) / ctx.resolution;
    let row = mix(sample_box(source, ctx.uv, near),
                  sample_box(source, ctx.uv, vec2f(far.x, near.y)), farWeight);
    let outer = mix(sample_box(source, ctx.uv, vec2f(near.x, far.y)),
                    sample_box(source, ctx.uv, far), farWeight);
    return mix(row, outer, farWeight);
}
