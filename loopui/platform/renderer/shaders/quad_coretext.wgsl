@fragment
fn loopui_quad_fragment(p: QuadFragment) -> @location(0) vec4f {
    let kind = p.flags & ShadingTypeMask;
    let clip = clip_coverage(p.position.xy, p.mask);
    if kind == ShadingTypeGlyphGrayscale {
        let mask = textureSample(glyphs, point_clamp, p.uv).r;
        return glyph_grayscale(mask, p.color, 1.0) * clip;
    }
    if kind == ShadingTypeColorGlyph {
        return shade_color_glyph(p) * clip;
    }
    return shade(p) * clip;
}
