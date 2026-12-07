#include "../../internal/shader_abi.h"

static float4 LoopUIUnpackColor(uint packed)
{
    return float4(float((packed >> 24) & 0xFFu), float((packed >> 16) & 0xFFu), float((packed >> 8) & 0xFFu), float(packed & 0xFFu))
           / 255.0;
}

vertex LoopUIQuadVertexOutput loopui_quad_vertex(uint vertexID [[vertex_id]], uint instanceID [[instance_id]],
    const device LoopUIQuadVertex* vertices [[buffer(LoopUIBufferIndexQuadVertices)]],
    const device LoopUIDrawInstance* instances [[buffer(LoopUIBufferIndexInstances)]],
    constant LoopUIQuadUniforms& uniforms [[buffer(LoopUIBufferIndexUniforms)]],
    const device LoopUIClip* clips [[buffer(LoopUIBufferIndexClips)]])
{
    const device LoopUIQuadVertex& unitVertex = vertices[vertexID];
    const device LoopUIDrawInstance& instance = instances[instanceID];
    const float2 unitPosition = float2(unitVertex.X, unitVertex.Y);
    const float2 instanceSize = float2(instance.SizeW, instance.SizeH);
    const float pad = (instance.Flags & LoopUIDrawFlagExpandAA) != 0 ? 1.0 : 0.0;
    const float2 localPosition = unitPosition * (instanceSize + 2.0 * pad) - pad;
    const float2 screenPosition = float2(instance.PosX, instance.PosY) + localPosition;

    LoopUIQuadVertexOutput output;
    output.Position =
        float4(screenPosition / float2(uniforms.ViewportW, uniforms.ViewportH) * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    const device LoopUIClip& clip = clips[instance.ClipIndex];
    const float4 clipDistances = LoopUIClipDistances(screenPosition, clip);
    output.ClipDistance[0] = clipDistances.x;
    output.ClipDistance[1] = clipDistances.y;
    output.ClipDistance[2] = clipDistances.z;
    output.ClipDistance[3] = clipDistances.w;
    output.RectUV = float2(instance.TexX, instance.TexY) + unitPosition * float2(instance.TexW, instance.TexH);
    output.LocalPosition = localPosition;
    output.Color = LoopUIUnpackColor(instance.Color);
    output.Color2 = LoopUIUnpackColor(instance.Color2);
    output.CornerRadii = float4(instance.CornerRadii[0], instance.CornerRadii[1], instance.CornerRadii[2], instance.CornerRadii[3]);
    output.HalfSize = instanceSize * 0.5;
    output.BorderThickness = instance.BorderThickness;
    output.Flags = instance.Flags;
    output.Extra = float4(instance.TexX, instance.TexY, instance.TexW, instance.TexH);
    output.ClipMask = clip.Mask;
    return output;
}
