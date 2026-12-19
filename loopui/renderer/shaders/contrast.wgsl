fn luma(rgb: vec3f) -> f32 {
    return dot(rgb, vec3f(0.3, 0.59, 0.11));
}

fn backdrop(source: texture_2d<f32>, uv: vec2f) -> vec3f {
    let pixel = textureSampleLevel(source, linear_clamp, uv, 0.0);
    return pixel.rgb / max(pixel.a, 1e-8);
}

fn backdrop_luma(source: texture_2d<f32>) -> f32 {
    var sum = vec3f(0.0);
    for (var y = 0; y < 3; y++) {
        for (var x = 0; x < 3; x++) {
            let uv = (vec2f(f32(x), f32(y)) + 0.5) / 3.0;
            sum += backdrop(source, uv);
        }
    }
    return luma(sum / 9.0);
}

// A negative threshold selects the shared, already eased contrast texel.
fn light_ink_weight(source: texture_2d<f32>, threshold: f32) -> f32 {
    // Keep a single return for FXC (X4000).
    var weight: f32;
    if threshold < 0.0 {
        weight = textureLoad(source, vec2i(0), 0).r;
    } else {
        weight = select(0.0, 1.0, backdrop_luma(source) < threshold);
    }
    return weight;
}
