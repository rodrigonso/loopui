@fragment
fn loopui_quad_fragment(p: QuadFragment) -> @location(0) vec4f {
    let kind = p.flags & ShadingTypeMask;
    var color: vec4f;
    if kind == ShadingTypeGlyphGrayscale {
        let mask = textureSample(glyphs, point_clamp, p.uv).r;
        color = glyph_grayscale(mask, p.color, 1.0);
    } else if kind == ShadingTypeColorGlyph {
        color = shade_color_glyph(p);
    } else {
        color = shade(p);
    }
    return color * clip_coverage(p.position.xy, p.mask);
}
