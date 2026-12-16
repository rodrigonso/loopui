fn shade(ctx: ShaderContext) -> vec4f {
    let p = (ctx.position - ctx.resolution * 0.5) / ctx.scale;
    let cell = abs(fract(p / 24.0 + 0.5) - 0.5) * 24.0;
    let line = 1.0 - smoothstep(0.25, 1.25, min(cell.x, cell.y));
    let dot = 1.0 - smoothstep(1.5, 2.5, length(cell));
    let base = mix(vec3f(0.05, 0.09, 0.21), vec3f(0.07, 0.31, 0.44), ctx.uv.x);
    return vec4f(mix(base, vec3f(0.68, 0.93, 1.0), 0.36 * line + 0.64 * dot), 1.0);
}
