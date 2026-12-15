struct Clip {
    rect: vec4f,
    shape: vec4f,
    radii: vec4f,
    links: vec4u,
}

@group(1) @binding(4) var<storage, read> clips: array<Clip>;
