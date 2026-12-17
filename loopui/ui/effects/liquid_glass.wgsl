struct LiquidGlass {
    travel: f32,
    highlight: f32,
    reflection: f32,
    diffusion: f32,
    blendFocus: u32,
    tint: vec4f,
}

const BendPeak: f32 = 0.30;
const FocusReach: f32 = 1.5;
const DomeReach: f32 = 3.0;

struct Surface {
    direction: vec2f,
    rimUV: vec2f,
    rimWidth: f32,
    depth: f32,
}

struct Lens {
    uv: vec2f,
    clarity: f32,
}

fn geometry(ctx: ShaderContext) -> Surface {
    let size = ctx.resolution / ctx.scale;
    let p = (ctx.uv - 0.5) * size;
    let radius = quadrant_radius(p, ctx.cornerRadii * (size.x / ctx.hostSize.x));
    let edge = abs(p) - size * 0.5;
    let inset = max(0.0, -corner_distance(edge + radius, radius));
    let width = min(16.0, min(size.x, size.y) * 0.125);

    let radial = sign(p) * max(edge + max(radius, DomeReach * width), vec2f(0.0));
    let direction = radial / max(length(radial), 1e-5);
    return Surface(direction, direction * width / size, width, inset / width);
}

fn lens(uv: vec2f, surface: Surface, travel: f32) -> Lens {
    if travel == 0.0 { return Lens(uv, 0.0); }
    let lip = mix(0.28, 1.0, smoothstep(0.0, BendPeak, surface.depth));
    let dome = 1.0 - smoothstep(BendPeak, DomeReach, surface.depth);
    let clarity = 1.0 - smoothstep(0.0, FocusReach, surface.depth);
    return Lens(uv - surface.rimUV * (travel * lip * dome), clarity);
}

fn backdrop(source: texture_2d<f32>, uv: vec2f) -> vec3f {
    let pixel = textureSampleLevel(source, linear_clamp, uv, 0.0);
    return pixel.rgb / max(pixel.a, 1e-8);
}

fn transmission(optics: Lens, blendFocus: u32,
                sharp: texture_2d<f32>, soft: texture_2d<f32>, diffuse: texture_2d<f32>) -> vec3f {
    let base = backdrop(diffuse, optics.uv);
    let t = optics.clarity;
    if blendFocus == 0u || t == 0.0 { return base; }
    let middle = backdrop(soft, optics.uv);
    let detail = backdrop(sharp, optics.uv);
    return mix(mix(base, middle, t), mix(middle, detail, t), t);
}

fn reflection(uv: vec2f, surface: Surface, sharp: texture_2d<f32>, color: vec3f, strength: f32) -> vec3f {
    if strength == 0.0 || surface.depth >= 1.0 { return color; }
    let reflected = backdrop(sharp, uv - surface.rimUV * (2.4 - 2.0 * surface.depth));
    let rim = 1.0 - surface.depth;
    return mix(color, reflected, strength * rim * rim);
}

fn material(color: vec3f, luma: f32, settings: LiquidGlass) -> vec3f {
    let delta = dot(settings.tint.rgb, vec3f(0.3, 0.59, 0.11)) - luma;
    let muted = mix(color, vec3f(luma), 0.35 * settings.diffusion);
    let balanced = muted + delta * (0.3 + 0.6 * abs(delta)) * settings.diffusion;
    return mix(saturate(balanced), settings.tint.rgb, settings.tint.a);
}

fn lighting(surface: Surface, scale: f32) -> f32 {
    let light = dot(surface.direction, vec2f(-0.6, -0.8));
    let key = max(light, 0.0);
    let fill = max(-light, 0.0);
    let inset = surface.depth * surface.rimWidth;
    let hairline = (1.0 - smoothstep(0.0, 1.0, inset * scale)) * (0.16 + 0.28 * key);
    let sheen = (1.0 - smoothstep(0.0, min(3.0, surface.rimWidth), inset)) * (0.04 + 1.45 * key * key + 0.22 * fill * fill);
    let glow = 0.075 * (1.0 - smoothstep(0.0, DomeReach, surface.depth));
    return hairline + sheen + glow;
}

fn shade(ctx: ShaderContext, settings: LiquidGlass,
         sharp: texture_2d<f32>, soft: texture_2d<f32>, diffuse: texture_2d<f32>) -> vec4f {
    let surface = geometry(ctx);
    let optics = lens(ctx.uv, surface, settings.travel);
    let transmitted = transmission(optics, settings.blendFocus, sharp, soft, diffuse);
    let color = reflection(ctx.uv, surface, sharp, transmitted, settings.reflection * optics.clarity);
    let luma = dot(color, vec3f(0.3, 0.59, 0.11));
    let rimChroma = (color - luma) * optics.clarity * (1.0 - settings.tint.a);
    let glass = saturate(material(color, luma, settings) + rimChroma * settings.tint.a);
    let highlight = saturate(vec3f(1.0) + 3.0 * rimChroma);
    return vec4f(mix(glass, highlight, saturate(lighting(surface, ctx.scale) * settings.highlight)), 1.0);
}
