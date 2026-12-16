fn image_effect(color: vec4f, uv: vec2f, params: ImageParams) -> vec4f {
    let gray = dot(color.rgb, vec3f(0.2126, 0.7152, 0.0722));
    return vec4f(mix(color.rgb, vec3f(gray), params.a.x), color.a);
}
