struct QuadGeometry {
    screen: vec2f,
    position: vec4f,
    local: vec2f,
    uv: vec2f,
}

fn quad_vertex(unit: vec2f, origin: vec2f, size: vec2f, uv_origin: vec2f, uv_size: vec2f,
               flags: u32, viewport: vec2f) -> QuadGeometry {
    let pad = select(0.0, 1.0, (flags & DrawFlagExpandAA) != 0u);
    let local = unit * (size + 2.0 * pad) - pad;
    let screen = origin + local;
    return QuadGeometry(screen, project(screen, viewport), local, uv_origin + unit * uv_size);
}
