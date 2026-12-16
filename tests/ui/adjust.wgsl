fn image_effect(color: vec4f, uv: vec2f, params: ImageParams) -> vec4f {
    return vec4f(color.bgr * params.a.xyz + params.d.xyz, color.a * params.d.w);
}
