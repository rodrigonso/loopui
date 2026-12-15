alias ClipDistances = array<f32, 4>;

struct Viewport {
    size: vec2f,
    padding: vec2f,
}
@group(1) @binding(0) var<uniform> viewport: Viewport;

fn distances(p: vec2f, rect: vec4f) -> ClipDistances {
    return ClipDistances(p.x - rect.x, p.y - rect.y, rect.z - p.x, rect.w - p.y);
}
