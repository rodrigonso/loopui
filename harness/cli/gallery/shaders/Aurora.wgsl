struct Sky {
    hue: f32,
    folds: f32,
    glow: f32,
}

fn stars(uv: vec2f) -> f32 {
    let cell = floor(uv);
    let seed = fract(cell.xyx * vec3f(0.1031, 0.1030, 0.0973));
    let h = seed + dot(seed, seed.yzx + 33.33);
    let noise = fract((h.xxy + h.yzz) * h.zyx);
    let d = length(fract(uv) - mix(vec2f(0.12), vec2f(0.88), noise.xy));
    return smoothstep(0.76, 1.0, noise.z) * (1.0 - smoothstep(0.0, 0.09, d));
}

fn shade(ctx: ShaderContext, p: Sky) -> vec4f {
    let uv = ctx.uv;
    let t = ctx.time * 0.36;
    let pointer = ctx.pointer / ctx.resolution;
    let dx = uv.x - pointer.x;
    let pull = ctx.hover * exp(-18.0 * dx * dx);
    let sky = mix(vec3f(0.012, 0.018, 0.085), vec3f(0.12, 0.16, 0.36), uv.y * uv.y);
    var color = sky + stars(ctx.position / (ctx.scale * 14.0)) * (1.0 - uv.y);

    for (var i = 0; i < 3; i++) {
        let layer = f32(i);
        let x = uv.x * 6.0 + layer * 1.7;
        let wave = sin(x + t + 0.6 * sin(x * 1.7 - t));
        let ripple = sin(2.6 * x - t * 1.2 + wave);
        let base = 0.42 + 0.14 * layer + p.folds * (0.105 * wave + 0.045 * ripple);
        let height = mix(base, pointer.y, 0.48 * pull) - uv.y;
        let phase = x + 0.18 * ripple + height * 0.55;
        let rays = 0.78 + 0.14 * sin(phase * 47.0 + t) + 0.08 * cos(phase * 103.0 - t);
        let light = exp(-abs(height) * 6.0) * smoothstep(-0.045, 0.025, height);
        let glow = 0.18 * exp(-abs(height) * 9.0);
        let hue = p.hue + 0.11 * layer + height * 0.84 + 0.04 * wave;
        let tint = 0.52 + 0.48 * cos(6.283 * (hue + vec3f(0.0, 0.667, 0.333)));
        color += tint * (light * rays + glow) * (0.76 + 0.33 * pull) * p.glow;
    }

    let x = uv.x * 13.0;
    let ridge = 0.89 + 0.033 * sin(x) + 0.016 * sin(x * 3.3) + 0.005 * cos(x * 12.0);
    let silhouette = smoothstep(ridge - 0.003, ridge + 0.003, uv.y);
    return vec4f(mix(color, vec3f(0.012, 0.018, 0.055), silhouette), 1.0);
}
