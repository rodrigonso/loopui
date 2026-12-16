struct Grain {
    strength: f32,
}

fn shade(ctx: ShaderContext, p: Grain, source: texture_2d<f32>) -> vec4f {
    let base = textureSampleLevel(source, linear_clamp, ctx.uv, 0.0).rgb;
    // Average four uniform bytes for soft grain anchored to physical screen pixels.
    let pos = vec2u(floor(ctx.hostOrigin + ctx.position));
    var h = pos.x * 1664525u + pos.y * 1013904223u;
    h = (h ^ (h >> 16u)) * 2246822519u;
    h = (h ^ (h >> 13u)) * 3266489917u;
    let bytes = vec4u(h >> 24u, h >> 16u, h >> 8u, h) & vec4u(255u);
    let grain = dot(vec4f(bytes), vec4f(1.0 / 1020.0));
    return vec4f(mix(base, vec3f(grain), p.strength), 1.0);
}
