#include "../../internal/shader_abi.h"

kernel void loopui_kawase_blur(uint2 position [[thread_position_in_grid]],
    texture2d<float, access::sample> inputTexture [[texture(LoopUITextureIndexComputeInput)]],
    texture2d<float, access::write> outputTexture [[texture(LoopUITextureIndexComputeOutput)]],
    sampler linearClamp [[sampler(LoopUISamplerIndexComputeLinear)]],
    constant LoopUIKawaseParams& params [[buffer(LoopUIBufferIndexComputeParams)]])
{
    if (position.x >= uint(params.TextureW) || position.y >= uint(params.TextureH))
    {
        return;
    }

    const float2 texelSize = float2(params.TexelW, params.TexelH);
    const float2 uv = (float2(position) + 0.5) * texelSize;
    const float2 delta = (params.Offset + 0.5) * texelSize;
    const float2 low = 0.5 * texelSize;
    const float2 high = float2(params.ContentUVMaxX, params.ContentUVMaxY);

    const float4 sum = inputTexture.sample(linearClamp, clamp(uv + float2(-delta.x, -delta.y), low, high), level(0.0))
                       + inputTexture.sample(linearClamp, clamp(uv + float2(delta.x, -delta.y), low, high), level(0.0))
                       + inputTexture.sample(linearClamp, clamp(uv + float2(-delta.x, delta.y), low, high), level(0.0))
                       + inputTexture.sample(linearClamp, clamp(uv + float2(delta.x, delta.y), low, high), level(0.0));
    outputTexture.write(sum * 0.25, position);
}
