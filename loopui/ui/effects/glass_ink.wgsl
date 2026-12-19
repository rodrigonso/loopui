struct GlassInk {
    threshold: f32,
    advance: f32,
}

// One texel per control: current light-ink weight, target, remaining time.
fn shade(ctx: ShaderContext, params: GlassInk, source: texture_2d<f32>, previous: texture_2d<f32>) -> vec4f {
    let brightness = backdrop_luma(source);
    let initial = select(0.0, 1.0, brightness < params.threshold);
    var ink = vec4f(initial, initial, 0.0, 1.0);
    if params.advance >= 0.0 {
        let old = textureLoad(previous, vec2i(0), 0);
        let band = min(0.02, params.threshold * 0.5);
        let cutoff = params.threshold + select(-band, band, old.g > 0.5);
        let goal = select(0.0, 1.0, brightness < cutoff);
        // Quadratic ease-out, advancing the old curve before a possible reversal.
        let remaining = max(0.0, old.b - params.advance);
        let ratio = remaining / max(old.b, 0.00001);
        let weight = mix(old.g, old.r, ratio * ratio);
        ink = vec4f(weight, goal, select(remaining, 1.0, goal != old.g), 1.0);
    }
    return ink;
}
