fn ellipse_distance(p: vec2f, axes: vec2f) -> f32 {
    let k1 = length(p / axes);
    let k2 = length(p / (axes * axes));
    if k2 < 1e-6 { return -min(axes.x, axes.y); }
    return (k1 - 1.0) * k1 / k2;
}

fn coverage(d: f32) -> f32 {
    return 1.0 - smoothstep(-0.5, 0.5, d);
}

fn glyph_grayscale(mask: f32, color: vec4f, clip: f32) -> vec4f {
    let alpha = mask * color.a * clip;
    return vec4f(color.rgb * alpha, alpha);
}

// Color glyphs are already premultiplied. Only opacity applies, not the text tint.
fn glyph_color(atlas: texture_2d<f32>, point: sampler, uv: vec2f, opacity: f32) -> vec4f {
    return textureSample(atlas, point, uv) * opacity;
}

fn glyph_enhance(mask: vec3f, color: vec3f, enhanced: f32) -> vec3f {
    let contrast = enhanced * saturate(dot(color, vec3f(0.30, 0.59, 0.11) * -4.0) + 3.0);
    return mask * (contrast + 1.0) / (mask * contrast + 1.0);
}

fn glyph_correct(a: vec3f, foreground: vec3f, gamma: vec4f) -> vec3f {
    return a + a * (1.0 - a) * ((gamma.x * foreground + gamma.y) * a + (gamma.z * foreground + gamma.w));
}

fn glyph_gray_coverage(mask: f32, color: vec3f, enhanced: f32, gamma: vec4f) -> f32 {
    let coverage = glyph_enhance(vec3f(mask), color, enhanced);
    let intensity = dot(color, vec3f(0.25, 0.50, 0.25));
    return glyph_correct(coverage, vec3f(intensity), gamma).x;
}

// A dual-source blend attenuates the destination by a separate weight per subpixel.
struct GlyphBlend {
    color: vec4f,
    weights: vec4f,
}

fn glyph_cleartype(glyph: vec4f, color: vec4f, clip: f32, bgr: bool, gamma: vec4f,
                   enhanced: f32, gray_enhanced: f32, level: f32) -> GlyphBlend {
    let mask = select(glyph.rgb, glyph.bgr, bgr);
    let corrected = glyph_correct(glyph_enhance(mask, color.rgb, enhanced), color.rgb, gamma);
    let gray = glyph_gray_coverage(glyph.a, color.rgb, gray_enhanced, gamma);
    let weights = mix(vec3f(gray), corrected, saturate(level)) * (color.a * clip);
    let alpha = max(weights.r, max(weights.g, weights.b));
    return GlyphBlend(vec4f(color.rgb * weights, alpha), vec4f(weights, alpha));
}

fn quad_shade(position: vec2f, uv: vec2f, local: vec2f, color: vec4f, color2: vec4f,
              radii: vec4f, extent: vec2f, border: f32, flags: u32, extra: vec4f,
              image: texture_2d<f32>, backdrop: texture_2d<f32>, noise: texture_2d<f32>,
              point_clamp: sampler, linear_clamp: sampler, point_repeat: sampler, image_linear: sampler) -> vec4f {
    let kind = flags & ShadingTypeMask;
    // Keep distances branch-local: a shared center stays live even on the texture path.
    var result: vec4f;
    if (flags & (ShadingTypeMask | DrawFlagNoSDF)) == DrawFlagNoSDF {
        result = color;
    } else if kind == ShadingTypeSolidRect {
        result = color * coverage(box_distance(local - extent, extent, radii));
    } else if kind == ShadingTypeStrokedRect {
        let d = box_distance(local - extent, extent, radii);
        result = color * (coverage(d) - coverage(d + border));
    } else if kind == ShadingTypeAsymmetricBorder {
        let center = local - extent;
        let radius = quadrant_radius(center, radii);
        let q = abs(center) - extent + radius;
        // Extra is (left, top, right, bottom); only the two adjacent edges matter.
        let widths = select(extra.xy, extra.zw, center > vec2f(0.0));
        var inner: f32;
        if all(q > vec2f(0.0)) && all(widths < vec2f(radius)) {
            inner = ellipse_distance(q, vec2f(radius) - widths);
        } else {
            inner = corner_distance(abs(center) - (extent - widths), 0.0);
        }
        result = color * saturate(coverage(corner_distance(q, radius)) - coverage(inner));
    } else if kind == ShadingTypeTextured {
        var pixel: vec4f;
        if (flags & DrawFlagImageRepeat) != 0u {
            pixel = textureSample(image, point_repeat, uv);
        } else if (flags & DrawFlagImageLinear) != 0u {
            pixel = textureSample(image, image_linear, uv);
        } else {
            pixel = textureSample(image, point_clamp, uv);
        }
        result = pixel * color;
    } else if kind == ShadingTypeEllipse {
        result = color * (1.0 - smoothstep(-1.0, 1.0, ellipse_distance(local - extent, extent)));
    } else if kind == ShadingTypeStrokedEllipse {
        let d = ellipse_distance(local - extent, extent);
        let outer = 1.0 - smoothstep(-1.0, 1.0, d);
        let inner = 1.0 - smoothstep(-1.0, 1.0, d + border);
        result = color * (outer - inner);
    } else if kind == ShadingTypeCompositeBackdrop {
        let content = ceil(extra.xy + 2.0 * extent) * extra.zw;
        let texel = clamp((local + extra.xy) * extra.zw, vec2f(0.5), max(content - 0.5, vec2f(0.5)));
        let backdrop_uv = texel / vec2f(textureDimensions(backdrop));
        let base = textureSampleLevel(backdrop, linear_clamp, backdrop_uv, 0.0).rgb;
        let grain = textureSampleLevel(noise, point_repeat, position / 256.0, 0.0).r;
        let rgb = mix(base, vec3f(grain), border);
        let mask = coverage(box_distance(local - extent, extent, radii));
        result = vec4f(rgb * mask, mask) * color.a;
    } else if kind == ShadingTypeShadow {
        let sigma = max(border, 0.5);
        var original = extent - sigma * ShadowSigmaWindow;
        var p = local - extent;
        if (flags & DrawFlagShadowGlobal) != 0u {
            original = extra.zw;
            p = position - extra.xy;
        }
        let d = box_distance(p, original, radii);
        // Remap the Gaussian to zero exactly at the edge of the shadow quad.
        let gauss = exp(-0.5 * (d * d) / (sigma * sigma));
        var alpha = select(saturate((gauss - ShadowEdgeCutoff) / (1.0 - ShadowEdgeCutoff)), 1.0, d <= 0.0);
        if (flags & DrawFlagShadowCutout) != 0u {
            let caster = box_distance(position - extra.xy, extra.zw, radii);
            alpha *= smoothstep(-0.5, 0.5, caster);
        }
        result = color * alpha;
    } else if kind == ShadingTypeLinearGradient {
        let center = local - extent;
        let dir = vec2f(cos(border), sin(border));
        let half_length = max(abs(extent.x * dir.x) + abs(extent.y * dir.y), 1e-6);
        let t = saturate(dot(center, dir) / (2.0 * half_length) + 0.5);
        result = mix(color, color2, t) * coverage(box_distance(center, extent, radii));
    } else {
        result = textureSample(image, point_clamp, uv);
    }
    return result;
}
