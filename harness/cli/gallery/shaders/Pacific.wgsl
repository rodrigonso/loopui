fn shade(ctx: ShaderContext) -> vec4f {
    let p = ctx.uv - 0.5;
    let sunset = mix(vec3f(1.0, 0.20, 0.37), vec3f(1.0, 0.78, 0.42), smoothstep(-0.4, 0.3, p.x - p.y));
    let ridge = p.y + 1.25 * p.x + 0.18 * cos(10.0 * p.x) + 0.12;
    let coral = mix(vec3f(1.0, 0.09, 0.19), vec3f(0.69, 0.01, 0.39), smoothstep(0.0, 0.48, ridge));
    let sky = mix(sunset, coral, smoothstep(-0.004, 0.004, ridge));
    let coast = p.y + 0.9 * p.x - 0.15 * sin(10.0 * p.x - 0.75);
    let lilac = mix(vec3f(1.0, 0.72, 0.86), vec3f(0.40, 0.18, 0.92), smoothstep(0.0, 0.34, coast));
    let cliffs = mix(sky, lilac, smoothstep(-0.003, 0.003, coast));
    let tide = p.y + 0.74 * p.x + 0.16 * sin(8.0 * p.x + 0.7) - 0.24;
    let blue = mix(vec3f(0.035, 0.06, 0.52), vec3f(0.03, 0.40, 1.0), smoothstep(0.0, 0.38, tide));
    let sea = mix(cliffs, blue, smoothstep(-0.004, 0.004, tide));
    let wave = p.y - 0.25 * cos(6.0 * p.x + 0.8) - 0.42;
    let surf = mix(vec3f(0.12, 0.90, 0.98), vec3f(0.02, 0.32, 0.96), smoothstep(0.0, 0.35, wave));
    return vec4f(mix(sea, surf, smoothstep(-0.004, 0.004, wave)), 1.0);
}
