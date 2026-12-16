struct QuadFragment {
    @builtin(position) position: vec4f,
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
}

@group(2) @binding(0) var image: texture_2d<f32>;
@group(3) @binding(0) var point_clamp: sampler;
@group(3) @binding(1) var linear_clamp: sampler;
@group(3) @binding(2) var point_repeat: sampler;

fn sample_image(f: QuadFragment) -> vec4f {
    var pixel: vec4f;
    if (f.flags & DrawFlagImageRepeat) != 0u {
        pixel = textureSample(image, point_repeat, f.uv);
    } else if (f.flags & DrawFlagImageLinear) != 0u {
        pixel = textureSample(image, linear_clamp, f.uv);
    } else {
        pixel = textureSample(image, point_clamp, f.uv);
    }
    return pixel;
}
