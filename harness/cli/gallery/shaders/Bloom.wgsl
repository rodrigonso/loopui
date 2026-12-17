fn petal(base: vec3f, p: vec2f, radius: f32, turn: f32) -> vec3f {
    let r = length(p);
    let a = atan2(p.x, -p.y) + turn + 0.55 * r;
    let pleat = 6.0 * a + 1.65 * sin(2.0 * a) + 0.4 * cos(8.0 * a);
    let depth = radius * (1.0 + 0.12 * sin(pleat) + 0.05 * cos(13.0 * a)) - r;
    let light = 0.5 + 0.5 * cos(pleat - 0.8);
    let blue = mix(vec3f(0.01, 0.10, 0.67), vec3f(0.08, 0.65, 1.0), light);
    let fold = mix(blue, vec3f(0.01, 0.035, 0.36), smoothstep(0.0, 0.26, depth));
    let edge = mix(fold, vec3f(0.65, 0.95, 1.0), exp(-abs(depth) * 50.0) * (0.28 + 0.6 * light));
    let shadow = base * (1.0 - vec3f(0.40, 0.28, 0.05) * exp(-abs(depth) * 24.0));
    return mix(shadow, edge, smoothstep(-0.003, 0.003, depth));
}

fn shade(ctx: ShaderContext) -> vec4f {
    let p = (ctx.uv - vec2f(0.5, 1.08)) * vec2f(2.65, 1.0);
    let sky = mix(vec3f(0.87, 0.96, 1.0), vec3f(0.48, 0.74, 1.0), ctx.uv.y);
    let outer = petal(sky, p, 0.94, 0.1);
    let fan = petal(outer, p + vec2f(0.12, 0.0), 0.86, 0.5);
    let curl = petal(fan, p - vec2f(0.15, 0.0), 0.73, 1.2);
    let heart = petal(curl, p + vec2f(0.14, 0.0), 0.61, 1.6);
    return vec4f(petal(heart, p, 0.44, 2.4), 1.0);
}
