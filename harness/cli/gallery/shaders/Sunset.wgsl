fn sunset_sky(p: vec2f, aa: f32) -> vec3f {
    let horizon = exp(-abs(p.y) * 4.0);
    let sky = mix(vec3f(0.04, 0.01, 0.18), vec3f(0.93, 0.12, 0.52), horizon);
    let d = length(p + vec2f(0, 0.23));
    let glow = vec3f(0.56, 0.12, 0.04) * exp(-abs(d - 0.251) * 10.0);
    let sun = mix(vec3f(1.0, 0.16, 0.40), vec3f(1.0, 0.94, 0.32), saturate(-p.y * 2.1));
    let band = fract(p.y * 24.0);
    let stripes = smoothstep(0.0, aa * 24.0, band - 0.52 * smoothstep(-0.31, 0.0, p.y));
    let disc = 1.0 - smoothstep(0.25 - aa, 0.25 + aa, d);
    return mix(sky + glow, sun, disc * max(stripes, 1.0 - smoothstep(-0.32, -0.25, p.y)));
}

fn neon_grid(p: vec2f) -> vec3f {
    let grid = vec2f(p.x, 0.6) / max(p.y + 0.055, 0.055);
    let distance_to_line = abs(fract(grid + 0.5) - 0.5) / max(fwidth(grid), vec2f(0.001));
    let line = min(distance_to_line.x, distance_to_line.y);
    let neon = vec3f(0.19, 0.68, 1.0) * (exp(-line * 1.4) + 0.24 * exp(-line * 0.28));
    return vec3f(0.055, 0.012, 0.16) + neon * smoothstep(0.0, 0.16, p.y);
}

fn shade(ctx: ShaderContext) -> vec4f {
    let p = (ctx.uv - vec2f(0.5, 0.65)) * ctx.resolution / ctx.resolution.y;
    let aa = 1.5 / ctx.resolution.y;
    let x = p.x * 10.0;
    let peaks = abs(sin(x + 0.6 * sin(x * 2.4))) + 0.27 * abs(sin(x * 3.7));
    let ridge = -0.025 - (0.04 + 0.12 * smoothstep(0.12, 0.68, abs(p.x))) * peaks;
    let mountains = mix(sunset_sky(p, aa), vec3f(0.095, 0.026, 0.21), smoothstep(ridge - aa, ridge + aa, p.y));
    let color = mix(mountains, neon_grid(p), smoothstep(-aa, aa, p.y));
    return vec4f(color + vec3f(0.94, 0.22, 0.67) * exp(-abs(p.y) * 160.0), 1.0);
}
