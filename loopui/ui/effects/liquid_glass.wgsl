struct LiquidGlass {
    refraction: f32,
    highlight: f32,
    tint: vec4f,
}

fn shade(ctx: ShaderContext, settings: LiquidGlass, source: texture_2d<f32>) -> vec4f {
    let size = ctx.resolution / ctx.scale;
    let extent = size * 0.5;
    let p = (ctx.uv - 0.5) * size;
    let radii = ctx.cornerRadii * (size.x / ctx.hostSize.x);
    let radius = quadrant_radius(p, radii);
    let lensWidth = min(min(extent.x, extent.y), max(32.0, 2.0 * abs(settings.refraction)));
    let lensRadius = max(radius, lensWidth);
    let radial = sign(p) * max(abs(p) - extent + lensRadius, vec2f(0.0));
    let distance = min(length(radial), lensRadius);
    let t = saturate(1.0 - (lensRadius - distance) / lensWidth);
    let bend = clamp(settings.refraction, -0.5 * lensWidth, 0.5 * lensWidth);
    let falloff = t * t * (2.0 - t);
    let offset = radial * (bend * falloff / max(distance, 1e-5)) / size;
    let uv = ctx.uv - offset;
    let red = sample_image(source, uv - offset * 0.08).r;
    let green = sample_image(source, uv).g;
    let blue = sample_image(source, uv + offset * 0.08).b;
    let d = corner_distance(abs(p) - extent + radius, radius);
    let gradient = vec2f(dpdx(d), dpdy(d));
    let normal = gradient / max(length(gradient), 1e-5);
    let edge = exp(-abs(d) * 0.075);
    let light = dot(normal, vec2f(0.45, 0.55));
    let glint = exp(-abs(d + 1.5) * 0.75) * (0.32 + light * light);
    let sheen = edge * (0.08 - 0.21 * light * edge) + glint;
    let glass = mix(vec3f(red, green, blue), settings.tint.rgb, settings.tint.a);
    let lit = saturate(glass + ((1.0 - glass) * 0.08 + sheen) * settings.highlight);
    return vec4f(lit, 1.0);
}
