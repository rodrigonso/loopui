struct GlassSettings {
    center: vec2f,
    refraction: f32,
    highlight: f32,
}

fn shade(ctx: ShaderContext, settings: GlassSettings, blurred: texture_2d<f32>) -> vec4f {
    let size = ctx.resolution / ctx.scale;
    let extent = min(vec2f(158.0, 89.0), size * 0.44);
    let radius = min(44.0, extent.y);
    let p = (ctx.uv - settings.center) * size;
    let q = abs(p) - extent + radius;
    let d = length(max(q, vec2f(0.0))) + min(max(q.x, q.y), 0.0) - radius;
    let edge = exp(-abs(d) * 0.075);
    let normal = p / extent;
    let offset = normal * (0.18 + edge) * settings.refraction / size;
    let uv = ctx.uv - offset;
    let red = sample_image(blurred, uv - offset * 0.08).r;
    let green = sample_image(blurred, uv).g;
    let blue = sample_image(blurred, uv + offset * 0.08).b;
    let light = dot(normal, vec2f(0.45, 0.55));
    let glint = exp(-abs(d + 1.5) * 0.75) * (0.32 + abs(light));
    let sheen = edge * (0.08 - 0.21 * light) + glint;
    let glass = vec3f(red, green, blue) * 0.92 + 0.08 + sheen * settings.highlight;
    let shadow = vec4f(0.04, 0.02, 0.16, edge * (0.25 + 0.15 * normal.y));
    return mix(vec4f(glass, 1.0), shadow, smoothstep(-0.8, 0.5, d));
}
