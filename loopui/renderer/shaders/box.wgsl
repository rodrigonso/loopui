// Radii run clockwise from top left, in screen coordinates.
fn quadrant_radius(p: vec2f, radii: vec4f) -> f32 {
    let pair = select(radii.xw, radii.yz, p.x > 0.0);
    return select(pair.x, pair.y, p.y > 0.0);
}

fn corner_distance(q: vec2f, radius: f32) -> f32 {
    return min(max(q.x, q.y), 0.0) + length(max(q, vec2f(0.0))) - radius;
}

fn box_distance(p: vec2f, extent: vec2f, radii: vec4f) -> f32 {
    let radius = quadrant_radius(p, radii);
    return corner_distance(abs(p) - extent + radius, radius);
}
