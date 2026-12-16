struct Display {
    curvature: f32,
    scanlines: f32,
    fringing: f32,
}

fn shade(ctx: ShaderContext, p: Display, source: texture_2d<f32>) -> vec4f {
    let xy = ctx.uv * 2.0 - 1.0;
    let warped = xy * (1.0 + p.curvature * xy.yx * xy.yx);
    let uv = warped * 0.5 + 0.5;

    let offset = vec2f(p.fringing * ctx.scale / ctx.resolution.x, 0.0);
    let red = sample_image(source, uv + offset).r;
    let green = sample_image(source, uv).g;
    let blue = sample_image(source, uv - offset).b;

    let third_turn = 2.0944;
    let scan = 0.5 + 0.5 * cos(uv.y * ctx.resolution.y / ctx.scale * third_turn);
    let mask = 0.5 + 0.5 * cos(ctx.position.x * third_turn + vec3f(0, third_turn, 2.0 * third_turn));
    let phosphor = 1.0 + p.scanlines * (0.38 - 0.78 * scan - 0.24 * mask);

    let vignette = saturate(1.0 - p.curvature * dot(xy, xy));
    let edge = max(abs(warped.x), abs(warped.y));
    let screen = 1.0 - smoothstep(0.994, 1.0, edge);
    return vec4f(vec3f(red, green, blue) * phosphor * vignette * screen, 1.0);
}
