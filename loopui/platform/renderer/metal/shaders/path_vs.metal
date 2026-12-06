#include "../../internal/shader_abi.h"

static float4 LoopUIUnpackPathColor(uint packed)
{
    return float4(float((packed >> 24) & 0xFFu), float((packed >> 16) & 0xFFu), float((packed >> 8) & 0xFFu), float(packed & 0xFFu))
           / 255.0;
}

vertex LoopUIPathVertexOutput loopui_path_vertex(uint vertexID [[vertex_id]],
    const device LoopUIPathVertex* vertices [[buffer(LoopUIBufferIndexPathVertices)]],
    constant LoopUIPathUniforms& uniforms [[buffer(LoopUIBufferIndexUniforms)]],
    const device LoopUIClip* clips [[buffer(LoopUIBufferIndexClips)]])
{
    const LoopUIPathVertex pathVertex = vertices[vertexID];
    const float2 position = float2(pathVertex.X, pathVertex.Y);
    const device LoopUIClip& clip = clips[pathVertex.ClipIndex];
    const float4 clipDistances = LoopUIClipDistances(position, clip);

    LoopUIPathVertexOutput output;
    output.Position = float4(position / float2(uniforms.ViewportW, uniforms.ViewportH) * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    output.ClipDistance[0] = clipDistances.x;
    output.ClipDistance[1] = clipDistances.y;
    output.ClipDistance[2] = clipDistances.z;
    output.ClipDistance[3] = clipDistances.w;
    output.Color = LoopUIUnpackPathColor(pathVertex.Color);
    output.ClipMask = clip.Mask;
    return output;
}