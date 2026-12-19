@group(2) @binding(0) var image: texture_2d<f32>;
@group(2) @binding(1) var glyphs: texture_2d<f32>;

const ShadowEdgeCutoff: f32 = 0.1353352832;

@fragment
fn loopui_quad_flat(p: QuadFragment) -> @location(0) vec4f {
    return p.color;
}

@fragment
fn loopui_quad_ring(f: QuadFragment) -> @location(0) vec4f {
    let p = (f.local - f.extent) * vec2f(1.0, f.extent.x / f.extent.y);
    // Fold across the arc bisector so both round caps use the same endpoint.
    let bisector = f.extra.xy;
    let folded = vec2f(dot(p, bisector), abs(dot(p, vec2f(-bisector.y, bisector.x))));
    let radius = f.extent.x - 0.5 * f.border;
    let r = length(p);
    let ring = abs(r - radius);
    let arc = select(length(folded - radius * f.extra.zw), ring, folded.x >= r * f.extra.z);
    let edge = 0.5 * f.border + 0.5;
    let accent = saturate(edge - arc);
    let color = f.color * accent + f.color2 * (saturate(edge - ring) - f.color.a * accent);
    return color * clip_coverage(f.position.xy, f.mask);
}

fn ellipse_distance(p: vec2f, axes: vec2f) -> f32 {
    let k1 = length(p / axes);
    let k2 = length(p / (axes * axes));
    if k2 < 1e-6 { return -min(axes.x, axes.y); }
    return (k1 - 1.0) * k1 / k2;
}

fn coverage(d: f32) -> f32 {
    return 1.0 - smoothstep(-0.5, 0.5, d);
}

fn glyph_color(p: QuadFragment) -> vec4f {
    if p.color2.a == 0.0 { return p.color; }
    let weight = light_ink_weight(image, p.radii.x);
    return vec4f(mix(p.color.rgb, p.color2.rgb, select(weight, 1.0 - weight, p.radii.y > 0.0)), p.color.a);
}

fn glyph_grayscale(mask: f32, color: vec4f, clip: f32) -> vec4f {
    let alpha = mask * color.a * clip;
    return vec4f(color.rgb * alpha, alpha);
}

// Color glyphs are already premultiplied. Only opacity applies, not the text tint.
fn shade_color_glyph(p: QuadFragment) -> vec4f {
    return textureSample(glyphs, point_clamp, p.uv) * p.color.a;
}

fn capture_backdrop(f: QuadFragment) -> vec4f {
    let bounds = f.radii;
    let stride = f.extra.zw;
    let center = f.extra.xy + f.position.xy * stride;
    var pixel: vec4f;
    if (f.flags & DrawFlagDownsample) != 0u {
        let a = clamp(center - 0.25 * stride, bounds.xy, bounds.zw);
        let b = clamp(center + 0.25 * stride, bounds.xy, bounds.zw);
        pixel = textureSampleLevel(image, linear_clamp, a, 0.0);
        pixel += textureSampleLevel(image, linear_clamp, vec2f(a.x, b.y), 0.0);
        pixel += textureSampleLevel(image, linear_clamp, vec2f(b.x, a.y), 0.0);
        pixel += textureSampleLevel(image, linear_clamp, b, 0.0);
        pixel *= 0.25;
    } else {
        pixel = textureSampleLevel(image, linear_clamp, clamp(center, bounds.xy, bounds.zw), 0.0);
    }
    return pixel;
}

fn shade(f: QuadFragment) -> vec4f {
    let local = f.local;
    let extent = f.extent;
    let radii = f.radii;
    let border = f.border;
    let flags = f.flags;
    let extra = f.extra;
    let color = f.color;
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
            pixel = textureSample(image, point_repeat, f.uv);
        } else if (flags & DrawFlagImageLinear) != 0u {
            pixel = textureSample(image, linear_clamp, f.uv);
        } else {
            pixel = textureSample(image, point_clamp, f.uv);
        }
        result = pixel * color;
    } else if kind == ShadingTypeBackdrop {
        result = capture_backdrop(f);
    } else if kind == ShadingTypeEllipse {
        result = color * (1.0 - smoothstep(-1.0, 1.0, ellipse_distance(local - extent, extent)));
    } else if kind == ShadingTypeStrokedEllipse {
        let d = ellipse_distance(local - extent, extent);
        let outer = 1.0 - smoothstep(-1.0, 1.0, d);
        let inner = 1.0 - smoothstep(-1.0, 1.0, d + border);
        result = color * (outer - inner);
    } else if kind == ShadingTypeShadow {
        let sigma = max(border, 0.5);
        var original = extent - sigma * ShadowSigmaWindow;
        var p = local - extent;
        if (flags & DrawFlagShadowGlobal) != 0u {
            original = extra.zw;
            p = f.position.xy - extra.xy;
        }
        let d = box_distance(p, original, radii);
        // Remap the Gaussian to zero exactly at the edge of the shadow quad.
        let gauss = exp(-0.5 * (d * d) / (sigma * sigma));
        var alpha = select(saturate((gauss - ShadowEdgeCutoff) / (1.0 - ShadowEdgeCutoff)), 1.0, d <= 0.0);
        if (flags & DrawFlagShadowCutout) != 0u {
            let caster = box_distance(f.position.xy - extra.xy, extra.zw, radii);
            alpha *= smoothstep(-0.5, 0.5, caster);
        }
        result = color * alpha;
    } else if kind == ShadingTypeLinearGradient {
        let center = local - extent;
        let dir = vec2f(cos(border), sin(border));
        let half_length = max(abs(extent.x * dir.x) + abs(extent.y * dir.y), 1e-6);
        let t = saturate(dot(center, dir) / (2.0 * half_length) + 0.5);
        result = mix(color, f.color2, t) * coverage(box_distance(center, extent, radii));
    } else {
        result = textureSample(image, point_clamp, f.uv);
    }
    return result;
}
