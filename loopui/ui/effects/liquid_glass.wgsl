struct LiquidGlass {
    travel: f32,
    highlight: f32,
    blurSigma: f32,
    textContrast: f32,
    tint: vec4f,
}

const LumaWeights = vec3f(0.3, 0.59, 0.11);
const ViewRay = vec3f(0.0, 0.0, -1.0);
const GlassIndex: f32 = 1.5;
const FocusReach: f32 = 1.5;
const DomeReach: f32 = 3.0;

struct Surface {
    normal: vec3f,
    widthUV: vec2f,
    rimWidth: f32,
    depth: f32,
}

struct Lens {
    uv: vec2f,
    clarity: f32,
}

struct RimLight {
    incident: vec3f,
    contrast: f32,
    caustic: vec3f,
}

fn luma(rgb: vec3f) -> f32 {
    return dot(rgb, LumaWeights);
}

fn peak(rgb: vec3f) -> f32 {
    return max(rgb.r, max(rgb.g, rgb.b));
}

fn geometry(ctx: ShaderContext) -> Surface {
    let size = ctx.resolution / ctx.scale;
    let p = (ctx.uv - 0.5) * size;
    let radius = quadrant_radius(p, ctx.cornerRadii * (size.x / ctx.hostSize.x));
    let edge = abs(p) - size * 0.5;
    let span = min(16.0, min(size.x, size.y) * 0.125);
    let reach = DomeReach * span;
    let distance = -corner_distance(edge + radius, radius);
    // The bevel only narrows at corners. Beyond its maximum reach the lens is flat.
    if distance >= reach {
        return Surface(vec3f(0.0, 0.0, 1.0), vec2f(0.0), span, DomeReach);
    }

    // Smooth the distance field's diagonal crease only behind the corner arc.
    let sum = -edge.x - edge.y;
    let blend = clamp(min(sum - 2.0 * radius, reach - 0.5 * sum), 0.0, span);
    let seam = max(0.0, blend - abs(edge.x - edge.y));
    let inset = max(0.0, distance - 0.25 * seam * seam / max(blend, 1e-5));

    // Taper the bevel into tight turns, blending through the straight-to-arc join.
    let distanceToArc = length(max(-edge - radius, vec2f(0.0)));
    let corner = 1.0 - smoothstep(0.0, max(span, reach - radius), distanceToArc);
    let curvature = span / max(radius, span);
    let width = span * (1.0 - 0.30 * corner * saturate(2.0 * curvature * curvature));
    let depth = inset / width;

    // Roll from a grazing normal to a flat face with zero slope at the join.
    let radial = sign(p) * max(edge + max(radius, reach), vec2f(0.0));
    let t = saturate(1.0 - depth / DomeReach);
    let tilt = t * sqrt(t);
    let normal = vec3f(radial * (tilt / max(length(radial), 1e-5)), sqrt(1.0 - tilt * tilt));
    return Surface(normal, width / size, width, depth);
}

fn lens(uv: vec2f, surface: Surface, travel: f32) -> Lens {
    if travel == 0.0 || surface.depth >= DomeReach { return Lens(uv, 0.0); }
    let ray = refract(ViewRay, surface.normal, 1.0 / GlassIndex);
    // Ease the bend out behind the lip without folding the image at full travel.
    let height = surface.normal.z;
    let taper = 1.0 - 0.22 * smoothstep(0.15, 1.6, surface.depth);
    let thickness = 2.7 * height * (1.0 + height) * taper;
    let bend = ray.xy * (thickness / -ray.z);
    let clarity = 1.0 - smoothstep(0.0, FocusReach, surface.depth);
    return Lens(uv + surface.widthUV * bend * travel, clarity);
}

fn backdrop(source: texture_2d<f32>, uv: vec2f) -> vec3f {
    let pixel = textureSampleLevel(source, linear_clamp, uv, 0.0);
    return pixel.rgb / max(pixel.a, 1e-8);
}

fn transmission(ctx: ShaderContext, optics: Lens, normal: vec3f, footprint: vec2f, settings: LiquidGlass, base: vec3f,
                sharp: texture_2d<f32>, soft: texture_2d<f32>) -> vec3f {
    let t = optics.clarity;
    if t == 0.0 { return base; }
    let blur = settings.blurSigma > 0.0;
    var detail = base;
    if blur { detail = backdrop(sharp, optics.uv); }
    let grazing = 1.0 - smoothstep(0.08, 0.5, normal.z);
    if grazing > 0.0 {
        let dispersion = grazing * settings.travel * (1.0 + abs(normal.x * normal.y));
        let shift = normal.xy * (0.04 * dispersion) / ctx.resolution;
        let offset = select(shift, footprint / 3.0, blur);
        let inward = backdrop(sharp, optics.uv - offset);
        let outward = backdrop(sharp, optics.uv + offset);
        if !blur { return vec3f(outward.r, base.g, inward.b); }
        // Bias the same filter taps in opposite directions for red and blue.
        let split = vec3f(-0.035, 0.0, 0.035) * dispersion;
        detail = mix(detail, 0.5 * (inward + outward), 0.6 * grazing) + (inward - outward) * split;
    }
    if !blur { return base; }
    let middle = backdrop(soft, optics.uv);
    return mix(mix(base, middle, t), mix(middle, detail, t), t);
}

fn material(color: vec3f, clarity: f32, settings: LiquidGlass) -> vec3f {
    let tint = settings.tint;
    let tintLuma = luma(tint.rgb);
    let brightness = luma(color);
    let delta = tintLuma - brightness;
    let chroma = color - brightness;
    let balance = tint.a * min(settings.blurSigma / 8.0, 1.0);
    let muted = color - chroma * (0.35 * balance);
    let balanced = muted + delta * (0.3 + 0.6 * abs(delta)) * balance;
    let glass = mix(saturate(balanced), tint.rgb, tint.a);
    let tintWeight = tint.a * (1.0 - tint.a);
    let textDirection = sign(settings.textContrast);
    let colorRetention = mix(0.28 * abs(textDirection), 1.0, clarity);
    let retainedChroma = chroma * colorRetention * tintWeight;

    // Pull only excess brightness or darkness back toward the theme surface.
    // Explicit tint colors have zero textContrast.
    let loss = (luma(glass) - tintLuma) * textDirection;
    let excess = max(0.0, loss - 0.4 * abs(settings.textContrast));
    let adaptation = tintWeight * (1.0 - clarity) * excess / max(loss, 1e-5);
    return saturate(mix(glass, tint.rgb, adaptation) + retainedChroma);
}

fn lighting(ctx: ShaderContext, surface: Surface, glass: vec3f, rim: RimLight, strength: f32) -> vec3f {
    let light = dot(surface.normal.xy, vec2f(-0.6, -0.8));
    let key = max(light, 0.0);
    let fill = max(-light, 0.0);

    // The crest follows the slope of the glass, with a subpixel width floor.
    let vertical = surface.normal.y * surface.normal.y;
    let facing = surface.normal.z * surface.normal.z;
    let band = clamp(surface.rimWidth, 8.0, 12.0);
    let spread = clamp(1.0 + rim.contrast, 0.55, 1.6);
    let width = max(0.65 / ctx.scale, (0.65 + 0.30 * key) * spread);
    let offset = (facing * band - 0.95) / width;
    let crest = exp2(-offset * offset);
    let shoulderDepth = surface.depth * band / 6.0;
    let shoulder = exp2(-4.0 * shoulderDepth * shoulderDepth);

    // Let the key fall off toward the right and the opposing fill toward the left.
    let rake = dot(surface.normal.xy, ctx.uv.yx - 0.5);
    let directional = 1.0 - 0.85 * max(-rake, 0.0);
    let specular = crest * (0.04 + 2.05 * vertical + 1.25 * key * key + 0.10 * fill * fill);
    let sheen = shoulder * (0.03 + 1.10 * key * key + 0.15 * fill * fill);
    let glow = 0.075 * (1.0 - smoothstep(0.0, DomeReach, surface.depth));

    let inner = shoulder * (1.0 - shoulder) * (0.35 + 0.20 * fill);
    let shade = (inner + shoulder * (0.28 - 0.16 * key)) * (1.0 - crest * vertical) / spread;
    let contour = 1.0 - smoothstep(0.0, 0.85, surface.depth * surface.rimWidth);
    let shaded = glass * (1.0 - (shade * luma(glass) + 0.18 * contour) * min(1.0, 2.0 * strength));
    let focused = shaded + (1.0 - shaded) * rim.caustic * min(strength, 1.0);

    let ambient = mix(0.24, 1.0, smoothstep(0.04, 0.38, luma(rim.incident)));
    let glint = clamp(0.65 + 2.5 * rim.contrast, 0.0, 2.0);
    let sheenLight = (specular * glint + sheen * spread) * directional + glow;
    let intensity = sheenLight * strength * ambient * (1.0 - 0.72 * contour);
    let highlight = vec3f(1.0) - (peak(rim.incident) - rim.incident);
    return mix(focused, highlight, intensity * inverseSqrt(1.0 + intensity * intensity));
}

fn shade(ctx: ShaderContext, settings: LiquidGlass,
         sharp: texture_2d<f32>, soft: texture_2d<f32>, diffuse: texture_2d<f32>) -> vec4f {
    let surface = geometry(ctx);
    let optics = lens(ctx.uv, surface, settings.travel);
    // Evaluate derivatives before the interior exits so edge quads stay coherent.
    let footprint = dpdx(optics.uv) * surface.normal.x + dpdy(optics.uv) * surface.normal.y;
    let base = backdrop(diffuse, optics.uv);
    if surface.depth >= DomeReach { return vec4f(material(base, 0.0, settings), 1.0); }
    var color = transmission(ctx, optics, surface.normal, footprint, settings, base, sharp, soft);
    var rim = RimLight(base, 0.0, vec3f(0.0));
    if settings.highlight > 0.0 && optics.clarity > 0.0 && surface.depth < 1.0 {
        let ray = reflect(ViewRay, surface.normal);
        let sweep = surface.widthUV * ray.xy;
        let nearby = backdrop(soft, ctx.uv - sweep * 2.05);
        let environment = backdrop(diffuse, ctx.uv - sweep * 3.1);
        let reflected = mix(nearby, environment, 0.24);
        let edge = 1.0 - surface.depth;
        let reflection = 0.55 * min(settings.highlight, 1.0) * optics.clarity;
        color = mix(color, reflected, reflection * edge * edge);

        let local = backdrop(sharp, ctx.uv);
        let delta = local - base;
        rim.incident = mix(base, mix(local, reflected, 0.35), edge);
        rim.contrast = mix(luma(delta), peak(delta), 0.6) * edge;
        // Reflected rays bunch up at the turning point of their lateral sweep.
        let focus = exp2(-16.0 * ray.z * ray.z) * edge;
        rim.caustic = max(nearby - base, vec3f(0.0)) * focus;
    }
    let glass = material(color, optics.clarity, settings);
    if settings.highlight == 0.0 { return vec4f(glass, 1.0); }
    return vec4f(lighting(ctx, surface, glass, rim, settings.highlight), 1.0);
}
