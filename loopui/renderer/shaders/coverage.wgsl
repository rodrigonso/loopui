fn clip_coverage(position: vec2f, first: u32) -> f32 {
    var mask = first;
    var alpha = 1.0;
    var depth = 0u;
    // Evaluate both cheap predicates to avoid a short-circuit branch per clip.
    while (mask != 0u) & (depth < MaxClipDepth) {
        let clip = clips[mask];
        let offset = position - clip.shape.xy;
        if clip.inv_fade.x + clip.inv_fade.y > 0.0 {
            let slope = select(clip.inv_fade.x, clip.inv_fade.y, offset.x > 0.0);
            alpha *= 1.0 - saturate((abs(offset.x) - clip.shape.z) * slope);
        } else {
            let d = box_distance(offset, clip.shape.zw, clip.radii);
            alpha *= saturate(0.5 - d);
        }
        mask = clip.links.y;
        depth++;
    }
    return alpha;
}
