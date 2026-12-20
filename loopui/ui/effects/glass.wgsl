struct Glass {
    travel: f32,
    highlight: f32,
    blurSigma: f32,
    diffusion: f32,
    tint: vec4f,
    ambient: f32,
    clearGain: f32,
    darkTint: f32,
    darkThreshold: f32,
}

const ViewRay = vec3f(0.0, 0.0, -1.0);
const GlassIndex: f32 = 1.5;
const FocusReach: f32 = 1.5;
const DomeReach: f32 = 3.0;
const ClearReachFraction: f32 = 0.3;

struct Contour {
    size: vec2f,
    p: vec2f,
    edge: vec2f,
    radius: f32,
    inset: f32,
}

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

fn peak(rgb: vec3f) -> f32 {
    return max(rgb.r, max(rgb.g, rgb.b));
}

fn panelContour(ctx: ShaderContext) -> Contour {
    let size = ctx.resolution / ctx.scale;
    let p = (ctx.uv - 0.5) * size;
    let radius = quadrant_radius(p, ctx.cornerRadii * (size.x / ctx.hostSize.x));
    let edge = abs(p) - size * 0.5;
    return Contour(size, p, edge, radius, -corner_distance(edge + radius, radius));
}

fn geometry(shape: Contour, diffusion: f32) -> Surface {
    let size = shape.size;
    let edge = shape.edge;
    let radius = shape.radius;
    let span = min(16.0, min(size.x, size.y) * 0.125) * (1.0 - 0.75 * diffusion);
    let reach = DomeReach * span;
    let distance = shape.inset;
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
    let radial = sign(shape.p) * max(edge + max(radius, reach), vec2f(0.0));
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

fn transmission(ctx: ShaderContext, optics: Lens, normal: vec3f, footprint: vec2f, settings: Glass, base: vec3f,
                sharp: texture_2d<f32>, soft: texture_2d<f32>) -> vec3f {
    let t = optics.clarity * (1.0 - settings.diffusion);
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

fn material(color: vec3f, clarity: f32, settings: Glass) -> vec3f {
    let tint = settings.tint;
    if tint.a == 0.0 { return color; }
    let brightness = luma(color);
    let delta = luma(tint.rgb) - brightness;
    if settings.diffusion > 0.0 {
        let ambient = settings.ambient * smoothstep(0.13, 0.38, brightness);
        let correction = (delta + ambient) * (1.0 - tint.a) * settings.diffusion;
        return saturate(mix(color, tint.rgb, tint.a) + correction);
    }

    let chroma = color - brightness;
    let balance = tint.a * min(settings.blurSigma / 8.0, 1.0);
    let muted = color - chroma * (0.35 * balance);
    let balanced = muted + delta * (0.3 + 0.6 * abs(delta)) * balance;
    let glass = mix(saturate(balanced), tint.rgb, tint.a);
    let tintWeight = tint.a * (1.0 - tint.a);
    return saturate(glass + chroma * clarity * tintWeight);
}

fn lensLighting(ctx: ShaderContext, surface: Surface, glass: vec3f, rim: RimLight, strength: f32) -> vec3f {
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

fn lighting(ctx: ShaderContext, surface: Surface, glass: vec3f, rim: RimLight, settings: Glass) -> vec3f {
    let scatter = smoothstep(0.0, 0.3, settings.diffusion);
    var lensColor = glass;
    if scatter < 1.0 {
        lensColor = lensLighting(ctx, surface, glass, rim, settings.highlight);
    }
    let inset = surface.depth * surface.rimWidth;
    let lip = saturate((1.0 - inset) * ctx.scale + 0.1);
    var reflected = glass;
    if scatter > 0.0 && lip > 0.0 {
        let level = luma(glass);
        let incident = luma(rim.incident);
        let light = mix(smoothstep(0.04, 0.32, incident), 1.0, smoothstep(2.0, 6.0, surface.rimWidth));
        let reflectance = 0.18 + level * (0.55 + 0.8 * level) + 0.4 * incident;
        let chroma = peak(rim.incident) - rim.incident;
        let glint = saturate(vec3f(1.0) - chroma * (1.8 - 1.5 * level));
        reflected = mix(glass, glint, saturate(settings.highlight * reflectance * lip * light));
    }
    return mix(lensColor, reflected, scatter);
}

fn clearLens(uv: vec2f, shape: Contour, travel: f32, reach: f32) -> Lens {
    if travel == 0.0 { return Lens(uv, 0.0); }
    let t = saturate(1.0 - shape.inset / reach);
    let sag = 1.0 - sqrt(1.0 - t * t);
    let bend = travel * (reach / ClearReachFraction) * sag;
    let turn = min(vec2f(max(reach, 1.55 * shape.radius)), 0.5 * shape.size);
    let offset = max(shape.edge + turn, vec2f(0.0));
    let radial = sign(shape.p) * offset * smoothstep(vec2f(0.0), vec2f(1.0), offset);
    let normal = radial / max(1e-5, length(radial));
    return Lens(uv - normal * bend / shape.size, t);
}

fn clearTint(color: vec3f, settings: Glass) -> vec3f {
    return saturate(mix(color * settings.clearGain, settings.tint.rgb, settings.tint.a));
}

fn clearHighlight(glass: vec3f, incident: vec3f, settings: Glass, lip: f32) -> vec3f {
    let level = luma(glass);
    let chroma = glass - level;
    let dark = 0.15 + 0.42 * level + 2.3 * chroma;
    let light = 0.95 * (1.0 - level) + 0.3 * chroma;
    let reflection = mix(dark, light, settings.ambient);
    // A dark tint can hide a bright backdrop that still needs a dark rim.
    let rim = mix(reflection, -0.32 * glass, smoothstep(0.72, 0.96, max(level, luma(incident))));
    return saturate(glass + rim * settings.highlight * lip);
}

fn clearGlass(ctx: ShaderContext, shape: Contour, settings: Glass,
              soft: texture_2d<f32>, diffuse: texture_2d<f32>) -> vec3f {
    let reach = min(20.0, min(shape.size.x, shape.size.y) * ClearReachFraction);
    let lip = saturate((0.8 - shape.inset) * ctx.scale + 0.5);
    var glass: vec3f;
    // Separate texture reads keep FXC from evaluating the lens on the flat pane.
    if (settings.travel == 0.0 || shape.inset >= reach) && lip == 0.0 {
        glass = clearTint(backdrop(diffuse, ctx.uv), settings);
    } else {
        let optics = clearLens(ctx.uv, shape, settings.travel, reach);
        var color = backdrop(diffuse, optics.uv);
        if optics.clarity > 0.0 && settings.blurSigma > 0.0 {
            color = mix(color, backdrop(soft, optics.uv), 0.35 * optics.clarity);
        }
        glass = clearTint(color, settings);
        if lip > 0.0 && settings.highlight > 0.0 {
            glass = clearHighlight(glass, color, settings, lip);
        }
    }
    return glass;
}

fn regularGlass(ctx: ShaderContext, shape: Contour, params: Glass,
                sharp: texture_2d<f32>, soft: texture_2d<f32>, diffuse: texture_2d<f32>, ink: texture_2d<f32>) -> vec3f {
    var settings = params;
    if params.darkTint > 0.0 {
        let weight = light_ink_weight(ink, params.darkThreshold);
        settings.tint = vec4f(mix(params.tint.rgb, vec3f(params.darkTint), weight), params.tint.a);
    }
    let surface = geometry(shape, settings.diffusion);
    let optics = lens(ctx.uv, surface, settings.travel);
    // Evaluate derivatives before branching at the rim so edge quads stay coherent.
    let footprint = dpdx(optics.uv) * surface.normal.x + dpdy(optics.uv) * surface.normal.y;
    let base = backdrop(diffuse, optics.uv);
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
    var glass = material(color, optics.clarity, settings);
    if settings.highlight > 0.0 && surface.depth < DomeReach {
        glass = lighting(ctx, surface, glass, rim, settings);
    }
    return glass;
}

fn shade(ctx: ShaderContext, params: Glass,
         sharp: texture_2d<f32>, soft: texture_2d<f32>, diffuse: texture_2d<f32>, ink: texture_2d<f32>) -> vec4f {
    let shape = panelContour(ctx);
    // Early returns here trigger FXC X4000.
    var color: vec3f;
    if params.clearGain > 0.0 {
        color = clearGlass(ctx, shape, params, soft, diffuse);
    } else {
        color = regularGlass(ctx, shape, params, sharp, soft, diffuse, ink);
    }
    return vec4f(color, 1.0);
}
