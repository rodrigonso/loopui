fn quad_color(p: QuadFragment, adaptive: bool) -> vec4f {
    let kind = p.flags & ShadingTypeMask;
    var color: vec4f;
    if kind == ShadingTypeGlyphGrayscale {
        let mask = textureSample(glyphs, point_clamp, p.uv).r;
        var ink = p.color;
        if adaptive { ink = glyph_color(p); }
        color = glyph_grayscale(mask, ink, 1.0);
    } else if kind == ShadingTypeColorGlyph {
        color = shade_color_glyph(p);
    } else {
        color = shade(p);
    }
    return color * clip_coverage(p.position.xy, p.mask);
}

@fragment
fn loopui_quad_fragment(p: QuadFragment) -> @location(0) vec4f {
    return quad_color(p, false);
}

@fragment
fn loopui_quad_contrast(p: QuadFragment) -> @location(0) vec4f {
    return quad_color(p, true);
}
