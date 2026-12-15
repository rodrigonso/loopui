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

fn glyph_enhance(mask: vec3f, color: vec3f, enhanced: f32) -> vec3f {
    let contrast = enhanced * saturate(dot(color, vec3f(0.30, 0.59, 0.11) * -4.0) + 3.0);
    return mask * (contrast + 1.0) / (mask * contrast + 1.0);
}

fn glyph_correct(a: vec3f, foreground: vec3f) -> vec3f {
    let gamma = text.gamma;
    return a + a * (1.0 - a) * ((gamma.x * foreground + gamma.y) * a + (gamma.z * foreground + gamma.w));
}

fn glyph_gray_coverage(mask: f32, color: vec3f) -> f32 {
    let coverage = glyph_enhance(vec3f(mask), color, text.gray_contrast);
    let intensity = dot(color, vec3f(0.25, 0.50, 0.25));
    return glyph_correct(coverage, vec3f(intensity)).x;
}

@fragment
fn loopui_quad_fragment(p: QuadFragment) -> DualSource {
    let kind = p.flags & ShadingTypeMask;
    let clip = clip_coverage(p.position.xy, p.mask);
    if kind == ShadingTypeGlyphGrayscale {
        let mask = textureSample(glyphs, point_clamp, p.uv).a;
        let gray = glyph_gray_coverage(mask, p.color.rgb);
        let color = glyph_grayscale(gray, p.color, clip);
        return DualSource(color, color.aaaa);
    }
    if kind == ShadingTypeGlyphClearType {
        let glyph = textureSample(glyphs, point_clamp, p.uv);
        let mask = select(glyph.rgb, glyph.bgr, text.geometry == 2u);
        let corrected = glyph_correct(glyph_enhance(mask, p.color.rgb, text.contrast), p.color.rgb);
        let gray = glyph_gray_coverage(glyph.a, p.color.rgb);
        // Attenuate the destination separately for each subpixel.
        let weights = mix(vec3f(gray), corrected, saturate(text.level)) * (p.color.a * clip);
        let alpha = max(weights.r, max(weights.g, weights.b));
        return DualSource(vec4f(p.color.rgb * weights, alpha), vec4f(weights, alpha));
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
