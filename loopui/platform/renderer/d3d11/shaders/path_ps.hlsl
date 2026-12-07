#include "loopui/platform/renderer/internal/shader_abi.h"

struct P
{
    float4 pos : SV_Position;
    float4 clipDist : SV_ClipDistance;
    float4 color : COLOR0;
    nointerpolation uint clipMask : TEXCOORD0;
};
float4 main(P i) : SV_Target { return i.color * LoopUIClipCoverage(i.pos.xy, i.clipMask); }