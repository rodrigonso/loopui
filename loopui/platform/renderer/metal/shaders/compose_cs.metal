#include "../../shader_abi.h"

static float3 LoopUIRGBToHSL(float3 color)
{
    const float maximum = max(max(color.r, color.g), color.b);
    const float minimum = min(min(color.r, color.g), color.b);
    const float lightness = 0.5 * (maximum + minimum);
    float hue = 0.0;
    float saturation = 0.0;
    const float delta = maximum - minimum;

    if (delta > 1e-5)
    {
        saturation = lightness > 0.5 ? delta / (2.0 - maximum - minimum) : delta / (maximum + minimum);
        if (maximum == color.r)
        {
            hue = (color.g - color.b) / delta + (color.g < color.b ? 6.0 : 0.0);
        }
        else if (maximum == color.g)
        {
            hue = (color.b - color.r) / delta + 2.0;
        }
        else
        {
            hue = (color.r - color.g) / delta + 4.0;
        }
        hue *= 1.0 / 6.0;
    }
    return float3(hue, saturation, lightness);
}

static float LoopUIHueToRGB(float p, float q, float t)
{
    if (t < 0.0) t += 1.0;
    if (t > 1.0) t -= 1.0;
    if (t < 1.0 / 6.0) return p + (q - p) * 6.0 * t;
    if (t < 0.5) return q;
    if (t < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
    return p;
}

static float3 LoopUIHSLToRGB(float3 hsl)
{
    if (hsl.y < 1e-5)
    {
        return hsl.zzz;
    }
    const float q = hsl.z < 0.5 ? hsl.z * (1.0 + hsl.y) : hsl.z + hsl.y - hsl.z * hsl.y;
    const float p = 2.0 * hsl.z - q;
    return float3(LoopUIHueToRGB(p, q, hsl.x + 1.0 / 3.0), LoopUIHueToRGB(p, q, hsl.x), LoopUIHueToRGB(p, q, hsl.x - 1.0 / 3.0));
}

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
    float3 backdropHSL = LoopUIRGBToHSL(blurred);
    backdropHSL.y = saturate(backdropHSL.y * params.SaturationBoost);

    const float3 luminosityBlend = LoopUIHSLToRGB(float3(backdropHSL.x, backdropHSL.y, params.LuminosityL));
    const float3 boosted = LoopUIHSLToRGB(backdropHSL);
    const float3 layer1 = mix(boosted, luminosityBlend, params.LuminosityOpacity);

    const float3 tintHSL = LoopUIRGBToHSL(float3(params.TintR, params.TintG, params.TintB));
    const float3 layer1HSL = LoopUIRGBToHSL(layer1);
    const float3 colorBlend = LoopUIHSLToRGB(float3(tintHSL.x, tintHSL.y, layer1HSL.z));
    const float3 result = mix(layer1, colorBlend, params.EffectiveTintOpacity);
    outputTexture.write(float4(saturate(result), 1.0), position);
}
