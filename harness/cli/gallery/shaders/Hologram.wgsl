struct Foil {
    iridescence: f32,
    shine: f32,
    density: f32,
}

fn engraved_seal(point: vec2f, density: f32) -> f32 {
    let radius = length(point);
    let angle = atan2(point.y, point.x);
    let petals = 0.055 * sin(9.0 * angle + 5.0 * radius);
    let distance_to_ring = radius - (0.235 + petals * cos(3.0 * angle));
    let engraving = distance_to_ring * density;
    let aa = max(0.5 * fwidth(engraving), 0.0001);
    let lines = 1.0 - smoothstep(0.18 - aa, 0.18 + aa, abs(fract(engraving) - 0.5));
    let seal = 1.0 - smoothstep(0.095, 0.099, abs(distance_to_ring));
    return seal * (0.24 + 0.56 * lines);
}

fn shade(ctx: ShaderContext, p: Foil) -> vec4f {
    let uv = ctx.uv;
    let light = mix(vec2f(0.32, 0.28), ctx.pointer / ctx.resolution, ctx.hover);
    let aspect = vec2f(ctx.resolution.x / ctx.resolution.y, 1.0);
    let delta = (uv - light) * aspect;
    let sweep = dot(delta, vec2f(0.82, 0.57));
    let wave = 0.12 * sin(uv.y * 6.0 + light.x * 4.0) + 0.09 * sin(uv.x * 9.0 - light.y * 5.0);
    let phase = sweep + wave;
    let spectrum = cos(6.283 * (phase + vec3f(0.0, 0.667, 0.333)));
    let silver = vec3f(0.76, 0.79, 0.86) + 0.08 * cos(phase * 12.0);
    let foil = silver + 0.24 * p.iridescence * spectrum;

    let seal_point = (uv - vec2f(0.73, 0.49)) * aspect / min(1.0, 0.6 * aspect.x);
    let threads = 0.5 + 0.5 * sin(132.0 * (uv.y + wave));
    let color = foil * (1.0 - 0.08 * threads - engraved_seal(seal_point, p.density));

    let highlight = 0.45 * exp(-abs(sweep) * 18.0) + 0.46 * exp(-dot(delta, delta) * 11.0);
    let rim = box_distance((uv - 0.5) * ctx.resolution, 0.5 * ctx.resolution, ctx.cornerRadii);
    let bevel = exp(-abs(rim + 1.5 * ctx.scale) / ctx.scale);
    return vec4f(mix(color, vec3f(1), saturate(highlight * p.shine + 0.7 * bevel)), 1.0);
}
