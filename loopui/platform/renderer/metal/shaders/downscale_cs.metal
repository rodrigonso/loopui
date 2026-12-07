#include "../../internal/shader_abi.h"

kernel void loopui_downscale(uint2 position [[thread_position_in_grid]],
    texture2d<float, access::read> inputTexture [[texture(LoopUITextureIndexComputeInput)]],
    texture2d<float, access::write> outputTexture [[texture(LoopUITextureIndexComputeOutput)]],
    constant LoopUIDownscaleParams& params [[buffer(LoopUIBufferIndexComputeParams)]])
{
    if (position.x >= uint(params.DestinationW) || position.y >= uint(params.DestinationH))
    {
        return;
    }

    const int2 base = int2(position) * 4;
    float4 sum = float4(0.0);
    for (int y = 0; y < 4; ++y)
    {
        for (int x = 0; x < 4; ++x)
        {
            const int2 source = min(base + int2(x, y), int2(params.SourceW - 1, params.SourceH - 1));
            sum += inputTexture.read(uint2(source));
        }
    }
    outputTexture.write(sum * (1.0 / 16.0), position);
}
