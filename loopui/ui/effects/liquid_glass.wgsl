struct LiquidGlass {
    refraction: f32,
    highlight: f32,
    tint: vec4f,
}

fn shade(ctx: ShaderContext, settings: LiquidGlass, source: texture_2d<f32>) -> vec4f {
    let size = ctx.resolution / ctx.scale;
    let radii = ctx.cornerRadii * (size.x / ctx.hostSize.x);
    let d = box_distance((ctx.uv - 0.5) * size, size * 0.5, radii);
    let edge = exp(-abs(d) * 0.075);
    let normal = ctx.uv * 2.0 - 1.0;
    let bend = min(vec2f(settings.refraction) / size, vec2f(0.38));
    let offset = normal * (0.18 + edge) * bend;
    let uv = ctx.uv - offset;
    let red = sample_image(source, uv - offset * 0.08).r;
    let green = sample_image(source, uv).g;
    let blue = sample_image(source, uv + offset * 0.08).b;
    let light = dot(normal, vec2f(0.45, 0.55));
    let glint = exp(-abs(d + 1.5) * 0.75) * (0.32 + abs(light));
    let sheen = edge * (0.08 - 0.21 * light) + glint;
    let glass = vec3f(red, green, blue);
    let lit = saturate(glass + ((1.0 - glass) * 0.08 + sheen) * settings.highlight);
    return vec4f(mix(lit, settings.tint.rgb, settings.tint.a), 1.0);
}
