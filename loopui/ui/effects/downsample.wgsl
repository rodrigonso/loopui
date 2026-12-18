fn shade(ctx: ShaderContext, source: texture_2d<f32>) -> vec4f {
    let size = vec2f(textureDimensions(source));
    let diagonal = 0.25 / ctx.resolution;
    var color: vec3f;
    if all(size <= 2.0 * ctx.resolution) || all(size == 4.0 * ctx.resolution) {
        color = sample_box(source, ctx.uv, diagonal);
    } else {
        let radius = diagonal * 0.5;
        let opposite = vec2f(diagonal.x, -diagonal.y);
        let sum = sample_box(source, ctx.uv - diagonal, radius) + sample_box(source, ctx.uv + diagonal, radius)
                + sample_box(source, ctx.uv - opposite, radius) + sample_box(source, ctx.uv + opposite, radius);
        color = sum * 0.25;
    }
    return vec4f(color, 1.0);
}
