#include "loopui/platform/renderer/internal/shader_abi.h"

cbuffer CB : register(b0)
{
    float2 ViewportDim;
    float2 _pad;
    float4 GammaRatios;
    float ClearTypeEnhancedContrast;
    float GrayscaleEnhancedContrast;
    float ClearTypeLevel;
    uint PixelGeometry;
};
struct V
{
    float2 pos : POSITION;
    float2 iPos : INST_POS;
    float2 iSize : INST_SIZE;
    float2 iTex : INST_TEXPOS;
    float2 iTexSz : INST_TEXSIZE;
    uint iColor : INST_COLOR;
    uint iColor2 : INST_ENDCOLOR;
    float4 iRadii : INST_RADII;
    float iBorder : INST_BORDER;
    uint iFlags : INST_FLAGS;
    uint iClip : INST_CLIP;
};
struct P
{
    float4 pos : SV_Position;
    float4 clipDist : SV_ClipDistance;
    float2 rectUV : TEXCOORD0;
    float2 localPos : TEXCOORD1;
    nointerpolation float4 color : COLOR0;
    nointerpolation float4 color2 : COLOR1;
    nointerpolation float4 radii : TEXCOORD2;
    nointerpolation float2 halfSize : TEXCOORD3;
    nointerpolation float border : TEXCOORD4;
    nointerpolation uint flags : TEXCOORD5;
    nointerpolation float4 extra : TEXCOORD6;
    nointerpolation uint clipMask : TEXCOORD7;
};
float4 Unpack(uint c) { return float4((c >> 24) & 0xFF, (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF) / 255.0; }
P main(V v)
{
    P o;
    float pad = (v.iFlags & LoopUIDrawFlagExpandAA) != 0 ? 1.0 : 0.0;
    float2 local = v.pos * (v.iSize + 2.0 * pad) - pad;
    float2 sp = v.iPos + local;
    o.pos = float4(sp / ViewportDim * float2(2, -2) + float2(-1, 1), 0, 1);
    o.clipDist = LoopUIClipDistances(sp, v.iClip);
    o.rectUV = v.iTex + v.pos * v.iTexSz;
    o.localPos = local;
    o.color = Unpack(v.iColor);
    o.color2 = Unpack(v.iColor2);
    o.radii = v.iRadii;
    o.halfSize = v.iSize * 0.5;
    o.border = v.iBorder;
    o.flags = v.iFlags;
    o.extra = float4(v.iTex, v.iTexSz);
    o.clipMask = LoopUIClipMask(v.iClip);
    return o;
}