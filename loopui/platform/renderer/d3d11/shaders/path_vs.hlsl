// Pre-transformed 2D position + premultiplied RGBA color packed into
// a u32 (R,G,B,A from high to low byte). The vertex shader maps the
// screen-space position into NDC using the viewport dimensions from
// the constant buffer. AA fringe is encoded entirely in vertex alpha;
// the pixel shader only applies the clip.

#include "loopui/platform/renderer/internal/shader_abi.h"

cbuffer CB : register(b0)
{
    float2 ViewportDim;
    float2 _pad;
};
struct V
{
    float2 pos : POSITION;
    uint color : COLOR;
    uint clip : CLIP;
};
struct P
{
    float4 pos : SV_Position;
    float4 clipDist : SV_ClipDistance;
    float4 color : COLOR0;
    nointerpolation uint clipMask : TEXCOORD0;
};
P main(V v)
{
    P o;
    o.pos = float4(v.pos / ViewportDim * float2(2, -2) + float2(-1, 1), 0, 1);
    o.clipDist = LoopUIClipDistances(v.pos, v.clip);
    o.color = float4((v.color >> 24) & 0xFF, (v.color >> 16) & 0xFF, (v.color >> 8) & 0xFF, v.color & 0xFF) / 255.0;
    o.clipMask = LoopUIClipMask(v.clip);
    return o;
}