#include "../../internal/shader_abi.h"

fragment float4 loopui_path_fragment(LoopUIPathFragmentInput input [[stage_in]],
    const device LoopUIClip* clips [[buffer(LoopUIBufferIndexClips)]])
{
    return input.Color * LoopUIClipCoverage(input.Position.xy, input.ClipMask, clips);
}