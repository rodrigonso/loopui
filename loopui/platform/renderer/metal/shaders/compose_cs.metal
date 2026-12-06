#include "../../internal/shader_abi.h"

// The W3C non-separable blend modes, as in compose_cs.hlsl: they keep a colour's chroma while
// moving its luminosity, so a near-black backdrop stays neutral instead of turning vivid.
static float LoopUILum(float3 color) { return dot(color, float3(0.3, 0.59, 0.11)); }

static float3 LoopUIClipColor(float3 color)
{
    const float luminosity = LoopUILum(color);
    const float minimum = min(min(color.r, color.g), color.b);
    const float maximum = max(max(color.r, color.g), color.b);
    if (minimum < 0.0)
    {
        color = luminosity + (color - luminosity) * luminosity / max(luminosity - minimum, 1e-6);
    }
    if (maximum > 1.0)
    {
        color = luminosity + (color - luminosity) * (1.0 - luminosity) / max(maximum - luminosity, 1e-6);
    }
    return color;
}

static float3 LoopUISetLum(float3 color, float luminosity) { return LoopUIClipColor(color + (luminosity - LoopUILum(color))); }

kernel void loopui_compose(uint2 position [[thread_position_in_grid]],
    texture2d<float, access::read> inputTexture [[texture(LoopUITextureIndexComputeInput)]],
    texture2d<float, access::write> outputTexture [[texture(LoopUITextureIndexComputeOutput)]],
    constant LoopUIComposeParams& params [[buffer(LoopUIBufferIndexComputeParams)]])
{
    if (position.x >= uint(params.TextureW) || position.y >= uint(params.TextureH))
    {
        return;
    }

    const float3 blurred = inputTexture.read(position).rgb;
    const float3 boosted = saturate(mix(float3(LoopUILum(blurred)), blurred, params.SaturationBoost));

    const float3 layer1 = mix(boosted, LoopUISetLum(boosted, params.TintLuminosity), params.LuminosityOpacity);

    const float3 tint = float3(params.TintR, params.TintG, params.TintB);
    const float3 result = mix(layer1, LoopUISetLum(tint, LoopUILum(layer1)), params.EffectiveTintOpacity);
    outputTexture.write(float4(saturate(result), 1.0), position);
}