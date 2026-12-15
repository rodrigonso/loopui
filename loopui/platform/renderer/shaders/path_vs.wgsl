enable clip_distances;

struct PathOutput {
    @builtin(position) position: vec4f,
    @builtin(clip_distances) distances: ClipDistances,
    @location(0) color: vec4f,
    @location(1) @interpolate(flat) mask: u32,
}

@vertex
fn loopui_path_vertex(@location(0) p: vec2f, @location(1) color: u32, @location(2) index: u32) -> PathOutput {
    let clip = load_clip(index);
    return PathOutput(project(p, viewport.size), distances(p, clip.rect), quad_unpack(color), clip.links.x);
}
