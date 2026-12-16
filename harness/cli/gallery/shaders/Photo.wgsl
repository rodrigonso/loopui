struct Adjustments {
    exposure: f32,
    contrast: f32,
    saturation: f32,
    warmth: f32,
    split: f32,
}

fn shade(ctx: ShaderContext, settings: Adjustments, source: texture_2d<f32>) -> vec4f {
    let original = sample_image(source, ctx.uv);
    // Approximate a stop in display space and keep the tint out of whites.
    let exposed = original.rgb * exp(settings.exposure * 0.346574);
    let midtones = saturate(exposed) * (1.0 - saturate(exposed));
    let balanced = exposed + midtones * vec3f(0.85, 0.12, -0.8) * settings.warmth;
    let toned = (balanced - 0.5) * settings.contrast + 0.5;
    let luma = dot(toned, vec3f(0.2126, 0.7152, 0.0722));
    let adjusted = mix(vec3f(luma), toned, settings.saturation);
    let color = select(original.rgb, adjusted, ctx.uv.x >= settings.split);
    if (settings.split <= 0.0 || settings.split >= 1.0) {
        return vec4f(color, original.a);
    }

    let p = abs((ctx.uv - vec2f(settings.split, 0.5)) * ctx.resolution / ctx.scale);
    let divider = 1.0 - smoothstep(0.65, 1.35, p.x);
    let handle = 1.0 - smoothstep(15.0, 16.0, length(p));
    let arrow = 1.0 - smoothstep(0.7, 1.8, abs(p.x + p.y - 9.0));
    let ink = arrow * (1.0 - smoothstep(3.5, 4.5, p.y));
    return mix(vec4f(color, original.a), vec4f(vec3f(1.0 - 0.86 * ink), 1.0), max(divider, handle));
}
