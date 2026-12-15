enable dual_source_blending;

struct TextParams {
    viewport: vec4f,
    gamma: vec4f,
    contrast: f32,
    gray_contrast: f32,
    level: f32,
    geometry: u32,
}
@group(1) @binding(0) var<uniform> text: TextParams;

struct DualSource {
    @location(0) @blend_src(0) color: vec4f,
    @location(0) @blend_src(1) weights: vec4f,
}

@fragment
fn loopui_quad_fragment(p: QuadFragment) -> DualSource {
    let kind = p.flags & ShadingTypeMask;
    let clip = clip_coverage(p.position.xy, p.mask);
    if kind == ShadingTypeGlyphGrayscale {
        let mask = textureSample(glyphs, point_clamp, p.uv).a;
        let gray = glyph_gray_coverage(mask, p.color.rgb, text.gray_contrast, text.gamma);
        let color = glyph_grayscale(gray, p.color, clip);
        return DualSource(color, color.aaaa);
    }
    if kind == ShadingTypeGlyphClearType {
        let glyph = textureSample(glyphs, point_clamp, p.uv);
        let blend = glyph_cleartype(glyph, p.color, clip, text.geometry == 2u, text.gamma,
                                    text.contrast, text.gray_contrast, text.level);
        return DualSource(blend.color, blend.weights);
    }
    var result: vec4f;
    if kind == ShadingTypeColorGlyph {
        result = shade_color_glyph(p);
    } else {
        result = shade(p);
    }
    let color = result * clip;
    return DualSource(color, color.aaaa);
}

@fragment
fn loopui_quad_alpha(p: QuadFragment) -> @location(0) vec4f {
    let clip = clip_coverage(p.position.xy, p.mask);
    return shade(p) * clip;
}

@fragment
fn loopui_quad_opaque(p: QuadFragment) -> @location(0) vec4f {
    return p.color;
}
