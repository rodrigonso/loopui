fn probe_host(ctx: ShaderContext) -> vec4f {
    let corners = dot(ctx.cornerRadii, vec4f(1, 2, 3, 4));
    return vec4f(vec3f(ctx.hostOrigin.x + ctx.hostOrigin.y, ctx.hostSize.x + ctx.hostSize.y, corners) / 255.0, 1);
}
