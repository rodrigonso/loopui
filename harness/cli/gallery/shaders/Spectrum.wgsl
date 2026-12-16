fn shade(ctx: ShaderContext) -> vec4f {
    let p = ctx.uv;
    let crest = p.y + 0.38 * sin(5.4 * p.x + 0.7 * p.y) - 0.36 * p.x;
    let violet = vec3f(0.24, 0.08, 0.74);
    let blue = vec3f(0.02, 0.22, 0.93);
    let coral = vec3f(1.0, 0.25, 0.32);
    let upper = mix(blue, vec3f(0.22, 0.98, 0.91), smoothstep(-0.48, 0.04, crest));
    let middle = mix(violet, vec3f(0.82, 0.24, 1.0), smoothstep(0.03, 0.42, crest));
    let lower = mix(coral, vec3f(1.0, 0.79, 0.20), smoothstep(0.48, 1.1, crest));
    let waves = mix(upper, middle, smoothstep(0.0, 0.08, crest));
    let bands = mix(waves, lower, smoothstep(0.41, 0.45, crest));
    let threads = smoothstep(0.95, 1.0, cos(crest * 112.0));
    return vec4f(bands + 0.12 * threads, 1.0);
}
