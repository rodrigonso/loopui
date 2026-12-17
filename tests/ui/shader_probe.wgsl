struct Probe {
    transform: mat2x3<f32>,
    coordinates: array<f32, 2>,
    mode: u32,
}

fn shade(ctx: ShaderContext, p: Probe, a: texture_2d<f32>, b: texture_2d<f32>) -> vec4f {
    let uv = vec2f(p.coordinates[select(0, 1, ctx.uv.x >= 0.5)], 0.5);
    var pixel: vec4f;
    switch p.mode {
        case 0: { pixel = textureSampleLevel(a, point_clamp, uv, 0); }
        case 1: { pixel = textureSampleLevel(a, linear_clamp, uv, 0); }
        case 2: { pixel = textureSampleLevel(a, point_repeat, uv, 0); }
        case 3: { pixel = textureSampleLevel(a, linear_repeat, uv, 0); }
        case 4: { pixel = textureSampleLevel(a, point_mirror, uv, 0); }
        case 5: { pixel = textureSampleLevel(a, linear_mirror, uv, 0); }
        case 6: { return vec4f(ctx.resolution / 255.0, ctx.scale * (128.0 / 255.0), 1.0); }
        case 7: {
            let sizes = vec3u(textureDimensions(a), textureDimensions(b).x);
            return vec4f(vec3f(sizes) / 255.0, 1.0);
        }
        case 9: { return probe_host(ctx); }
        case 10: { return vec4f(1.0 / 1024.0, 0, 0, 1); }
        case 11: {
            let x = textureSampleLevel(a, point_clamp, ctx.uv, 0).r;
            let y = textureSampleLevel(b, point_clamp, ctx.uv, 0).r;
            return vec4f(x * 1024.0, y * 1024.0, 0, 1);
        }
        case 12: { return vec4f(ctx.hover, ctx.pointer.x / 255.0, ctx.time, 1.0); }
        default: { discard; }
    }
    return vec4f(p.transform * pixel.rg, 1.0);
}
