enable clip_distances;

struct QuadInput {
    @location(0) unit: vec2f,
    @location(1) origin: vec2f,
    @location(2) size: vec2f,
    @location(3) uv_origin: vec2f,
    @location(4) uv_size: vec2f,
    @location(5) color: u32,
    @location(6) color2: u32,
    @location(7) radii: vec4f,
    @location(8) border: f32,
    @location(9) flags: u32,
    @location(10) clip: u32,
}

struct QuadOutput {
    @builtin(position) position: vec4f,
    @builtin(clip_distances) distances: ClipDistances,
    @location(0) uv: vec2f,
    @location(1) local: vec2f,
    @location(2) @interpolate(flat) color: vec4f,
    @location(3) @interpolate(flat) color2: vec4f,
    @location(4) @interpolate(flat) radii: vec4f,
    @location(5) @interpolate(flat) extent: vec2f,
    @location(6) @interpolate(flat) border: f32,
    @location(7) @interpolate(flat) flags: u32,
    @location(8) @interpolate(flat) extra: vec4f,
    @location(9) @interpolate(flat) mask: u32,
    @location(10) @interpolate(flat) shader_offset: u32,
}

@vertex
fn loopui_quad_vertex(v: QuadInput) -> QuadOutput {
    let pad = select(0.0, 1.0, (v.flags & DrawFlagExpandAA) != 0u);
    let local = v.unit * (v.size + 2.0 * pad) - pad;
    let screen = v.origin + local;
    let uv = select(v.uv_origin + v.unit * v.uv_size, v.unit, (v.flags & DrawFlagUnitUV) != 0u);
    let clip = clips[v.clip];
    return QuadOutput(project(screen), distances(screen, clip.rect), uv, local,
                      unpack_color(v.color), unpack_color(v.color2), v.radii, v.size * 0.5,
                      v.border, v.flags, vec4f(v.uv_origin, v.uv_size), clip.links.x, v.color2);
}
