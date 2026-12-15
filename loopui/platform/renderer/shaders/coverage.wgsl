fn clip_coverage(position: vec2f, first: u32) -> f32 {
    var mask = first;
    var alpha = 1.0;
    var depth = 0u;
    // Evaluate both cheap predicates to avoid a short-circuit branch per clip.
    while (mask != 0u) & (depth < MaxClipDepth) {
        let clip = load_clip(mask);
        let d = box_distance(position - clip.shape.xy, clip.shape.zw, clip.radii);
        alpha *= saturate(0.5 - d);
        mask = clip.links.y;
        depth++;
    }
    return alpha;
}
