struct Frost {
    tint: vec4f,
    opacity: f32,
    saturation: f32,
    radius: f32,
    wide: u32,
}

fn lum(c: vec3f) -> f32 {
    return dot(c, vec3f(0.3, 0.59, 0.11));
}

fn set_lum(rgb: vec3f, value: f32) -> vec3f {
    var c = rgb + (value - lum(rgb));
    let l = lum(c);
    let lo = min(min(c.r, c.g), c.b);
    let hi = max(max(c.r, c.g), c.b);
    if lo < 0.0 { c = l + (c - l) * l / max(l - lo, 1e-6); }
    if hi > 1.0 { c = l + (c - l) * (1.0 - l) / max(hi - l, 1e-6); }
    return c;
}

fn shade(ctx: ShaderContext, p: Frost, source: texture_2d<f32>) -> vec4f {
    var blurred: vec3f;
    if p.wide != 0u {
        blurred = wide_blur(ctx, source);
    } else if p.radius == 0.0 {
        blurred = textureSampleLevel(source, linear_clamp, ctx.uv, 0.0).rgb;
    } else {
        blurred = kawase(ctx, source, p.radius);
    }
    let boosted = saturate(mix(vec3f(lum(blurred)), blurred, p.saturation));
    let layer = mix(boosted, set_lum(boosted, lum(p.tint.rgb)), p.opacity);
    let color = mix(layer, set_lum(p.tint.rgb, lum(layer)), p.tint.a);
    return vec4f(saturate(color), 1.0);
}
