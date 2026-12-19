@fragment
fn loopui_path_fragment(@builtin(position) position: vec4f, @location(0) color: vec4f,
                        @location(1) @interpolate(flat) mask: u32) -> @location(0) vec4f {
    return color * clip_coverage(position.xy, mask);
}
