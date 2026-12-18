struct Blur {
    offset: f32,
}

fn shade(ctx: ShaderContext, p: Blur, source: texture_2d<f32>) -> vec4f {
    // Four bilinear samples cover an aligned 4:1 reduction exactly. At
    // fractional strides above 2:1 they can skip thin lines as the glass moves.
    let size = vec2f(textureDimensions(source));
    var color: vec3f;
    if any(size > 2.0 * ctx.resolution) && any(size != 4.0 * ctx.resolution) {
        let radius = 0.125 / ctx.resolution;
        let diagonal = radius * 2.0;
        let opposite = vec2f(diagonal.x, -diagonal.y);
        let sum = sample_box(source, ctx.uv - diagonal, radius) + sample_box(source, ctx.uv + diagonal, radius)
                + sample_box(source, ctx.uv - opposite, radius) + sample_box(source, ctx.uv + opposite, radius);
        color = sum * 0.25;
    } else {
        color = kawase(ctx, source, p.offset);
    }
    return vec4f(color, 1.0);
}
