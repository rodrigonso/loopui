fn shade(ctx: ShaderContext, source: texture_2d<f32>) -> vec4f {
    let nearWeight = 35.0 + 47.0;
    let outerWeight = 41.0 + 5.0;
    let farWeight = outerWeight / (nearWeight + outerWeight);
    let near = vec2f(47.0 / nearWeight) / ctx.resolution;
    let far = vec2f(2.0 + 5.0 / outerWeight) / ctx.resolution;
    let row = mix(sample_box(source, ctx.uv, near),
                  sample_box(source, ctx.uv, vec2f(far.x, near.y)), farWeight);
    let outer = mix(sample_box(source, ctx.uv, vec2f(near.x, far.y)),
                    sample_box(source, ctx.uv, far), farWeight);
    return vec4f(mix(row, outer, farWeight), 1.0);
}
