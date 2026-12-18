fn luma(rgb: vec3f) -> f32 {
    return dot(rgb, vec3f(0.3, 0.59, 0.11));
}

fn backdrop_luma(source: texture_2d<f32>) -> f32 {
    var sum = vec3f(0.0);
    for (var y = 0; y < 3; y++) {
        for (var x = 0; x < 3; x++) {
            let uv = (vec2f(f32(x), f32(y)) + 0.5) / 3.0;
            let sample = textureSampleLevel(source, linear_clamp, uv, 0.0);
            sum += sample.rgb / max(sample.a, 1e-8);
        }
    }
    return luma(sum / 9.0);
}
