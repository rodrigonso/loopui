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
@group(2) @binding(1) var backdrop: texture_2d<f32>;
@group(2) @binding(2) var noise: texture_2d<f32>;
@group(2) @binding(3) var glyphs: texture_2d<f32>;
@group(3) @binding(0) var point_clamp: sampler;
@group(3) @binding(1) var linear_clamp: sampler;
@group(3) @binding(2) var point_repeat: sampler;
@group(3) @binding(3) var image_linear: sampler;

fn shade(p: QuadFragment) -> vec4f {
    return quad_shade(p.position.xy, p.uv, p.local, p.color, p.color2, p.radii,
                      p.extent, p.border, p.flags, p.extra, image, backdrop, noise,
                      point_clamp, linear_clamp, point_repeat, image_linear);
}

fn shade_color_glyph(p: QuadFragment) -> vec4f {
    return glyph_color(glyphs, point_clamp, p.uv, p.color.a);
}
