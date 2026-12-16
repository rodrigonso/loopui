struct Solid {
    color: vec3f,
}

fn shade(ctx: ShaderContext, p: Solid) -> vec4f {
    return vec4f(p.color, 1.0);
}
