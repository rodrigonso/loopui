fn quad_unpack(c: u32) -> vec4f {
    return vec4f(vec4u(c >> 24u, c >> 16u, c >> 8u, c) & vec4u(255u)) / 255.0;
}

fn project(screen: vec2f, viewport: vec2f) -> vec4f {
    let position = screen / viewport * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
    return vec4f(position, 0.0, 1.0);
}
