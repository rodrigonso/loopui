alias ClipDistances = array<f32, 4>;

struct Viewport {
    size: vec2f,
    padding: vec2f,
}
@group(1) @binding(2) var<uniform> viewport: Viewport;

fn distances(p: vec2f, rect: vec4f) -> ClipDistances {
    return ClipDistances(p.x - rect.x, p.y - rect.y, rect.z - p.x, rect.w - p.y);
}

fn unpack_color(c: u32) -> vec4f {
    return vec4f(vec4u(c >> 24u, c >> 16u, c >> 8u, c) & vec4u(255u)) / 255.0;
}

fn project(screen: vec2f) -> vec4f {
    let position = screen / viewport.size * vec2f(2.0, -2.0) + vec2f(-1.0, 1.0);
    return vec4f(position, 0.0, 1.0);
}
