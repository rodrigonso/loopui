#include "../../shader_abi.h"

// radii = (TL, TR, BR, BL). Picks the radius for the point's quadrant: x > 0 is the
// right half and, in screen-Y-down coords, y > 0 is the bottom.
static float LoopUIQuadrantRadius(float2 position, float4 radii)
{
    radii.xy = position.x > 0.0 ? radii.yz : radii.xw;
    return position.y > 0.0 ? radii.y : radii.x;
}

// cornerOffset is the offset from the quadrant's corner-arc centre. Positive on both
// axes means the point is in the rounded corner rather than along a straight edge.
static float LoopUICornerDistance(float2 cornerOffset, float radius)
{
    return min(max(cornerOffset.x, cornerOffset.y), 0.0) + length(max(cornerOffset, 0.0)) - radius;
}

static float LoopUIRoundedBoxDistance(float2 position, float2 halfSize, float4 radii)
{
    const float radius = LoopUIQuadrantRadius(position, radii);
    return LoopUICornerDistance(abs(position) - halfSize + radius, radius);
}

// Signed distance to an axis-aligned ellipse, first-order approximation:
// |p/ab| - 1 is zero on the boundary, and dividing by its gradient turns it into a
// distance. Only the ~1px antialiasing band needs to be right.
static float LoopUIEllipseDistance(float2 position, float2 semiAxes)
{
    const float k1 = length(position / semiAxes);
    const float k2 = length(position / (semiAxes * semiAxes));
    if (k2 < 1e-6) return -min(semiAxes.x, semiAxes.y);
    return (k1 - 1.0) * k1 / k2;
}

// Levels, contrast and saturation on straight colour, as Image::ApplyAdjustments makes them.
// levels = (black, white, the midtones' exponent, contrast).
static float3 LoopUIAdjustImage(float3 color, float4 levels, float saturation)
{
    float3 level = saturate((color - levels.x) / max(levels.y - levels.x, 1e-5));
    level = select(float3(0.0), pow(max(level, float3(1e-30)), float3(levels.z)), level > 0.0);
    const float3 toned = saturate((level - 0.5) * levels.w + 0.5);
    const float luma = dot(toned, float3(0.2126, 0.7152, 0.0722));
    return saturate(luma + (toned - luma) * saturation);
}

// How much of a pixel falls on the image, for a turned image whose quad reaches past its edges.
static float LoopUIImageCoverage(float2 uv)
{
    const float2 outside = (abs(uv - 0.5) - 0.5) / max(fwidth(uv), float2(1e-6));
    const float2 inside = saturate(0.5 - outside);
    return inside.x * inside.y;
}

// The premultiplied colour of the quad before clipping.
static float4 LoopUIShadeQuad(LoopUIQuadFragmentInput input, texture2d<float> primaryTexture, texture2d<float> glyphTexture,
    texture2d<float> backdropTexture, texture2d<float> noiseTexture, sampler pointClamp, sampler linearClamp, sampler pointRepeat,
    sampler imageLinear)
{
    const uint shadingType = input.Flags & LoopUIShadingTypeMask;

    if (shadingType == LoopUIShadingTypeGlyphGrayscale)
    {
        const float coverage = glyphTexture.sample(pointClamp, input.RectUV).r;
        const float alpha = coverage * input.Color.a;
        return float4(input.Color.rgb * alpha, alpha);
    }

    if ((input.Flags & (LoopUIShadingTypeMask | LoopUIDrawFlagNoSDF)) == LoopUIDrawFlagNoSDF)
    {
        return input.Color;
    }

    if (shadingType == LoopUIShadingTypeSolidRect)
    {
        const float2 center = input.LocalPosition - input.HalfSize;
        const float distance = LoopUIRoundedBoxDistance(center, input.HalfSize, input.CornerRadii);
        const float antialias = 1.0 - smoothstep(-0.5, 0.5, distance);
        return input.Color * antialias;
    }

    if (shadingType == LoopUIShadingTypeStrokedRect)
    {
        const float2 center = input.LocalPosition - input.HalfSize;
        const float distance = LoopUIRoundedBoxDistance(center, input.HalfSize, input.CornerRadii);
        const float outer = 1.0 - smoothstep(-0.5, 0.5, distance);
        const float inner = 1.0 - smoothstep(-0.5, 0.5, distance + input.BorderThickness);
        return input.Color * (outer - inner);
    }

    if (shadingType == LoopUIShadingTypeAsymmetricBorder)
    {
        // The ring between the element's rounded rect and that rect inset by a
        // different amount per edge. Extra carries (left, top, right, bottom).
        const float2 center = input.LocalPosition - input.HalfSize;
        const float2 folded = abs(center);
        const float radius = LoopUIQuadrantRadius(center, input.CornerRadii);
        const float2 q = folded - input.HalfSize + radius;

        // The two widths adjacent to this quadrant's corner.
        const float widthX = center.x > 0.0 ? input.Extra.z : input.Extra.x;
        const float widthY = center.y > 0.0 ? input.Extra.w : input.Extra.y;

        // In the corner the inner boundary is the ellipse sharing the arc's centre
        // with semi-axes (radius - widthX, radius - widthY), which is what makes it
        // meet both inset edges tangentially; along a straight run it is just the
        // inset edge. A width at or past the radius collapses an axis and fills the
        // corner solid.
        const float innerDistance = (q.x > 0.0 && q.y > 0.0)
                                        ? LoopUIEllipseDistance(q, max(float2(radius - widthX, radius - widthY), float2(1e-4)))
                                        : max(folded.x - (input.HalfSize.x - widthX), folded.y - (input.HalfSize.y - widthY));

        const float outer = 1.0 - smoothstep(-0.5, 0.5, LoopUICornerDistance(q, radius));
        const float inner = 1.0 - smoothstep(-0.5, 0.5, innerDistance);
        return input.Color * saturate(outer - inner);
    }

    if (shadingType == LoopUIShadingTypeTextured)
    {
        float4 image;
        if ((input.Flags & LoopUIDrawFlagImageRepeat) != 0) image = primaryTexture.sample(pointRepeat, input.RectUV);
        else if ((input.Flags & LoopUIDrawFlagImageLinear) != 0) image = primaryTexture.sample(imageLinear, input.RectUV);
        else image = primaryTexture.sample(pointClamp, input.RectUV);
        if ((input.Flags & LoopUIDrawFlagImageAdjust) != 0 && image.a > 0.0)
        {
            image.rgb = LoopUIAdjustImage(image.rgb / image.a, input.CornerRadii, input.BorderThickness) * image.a;
        }
        if ((input.Flags & LoopUIDrawFlagImageBounded) != 0) image *= LoopUIImageCoverage(input.RectUV);
        return image * input.Color;
    }

    if (shadingType == LoopUIShadingTypeEllipse)
    {
        const float distance = LoopUIEllipseDistance(input.LocalPosition - input.HalfSize, input.HalfSize);
        return input.Color * (1.0 - smoothstep(-1.0, 1.0, distance));
    }

    if (shadingType == LoopUIShadingTypeStrokedEllipse)
    {
        const float distance = LoopUIEllipseDistance(input.LocalPosition - input.HalfSize, input.HalfSize);
        const float outer = 1.0 - smoothstep(-1.0, 1.0, distance);
        const float inner = 1.0 - smoothstep(-1.0, 1.0, distance + input.BorderThickness);
        return input.Color * (outer - inner);
    }

    if (shadingType == LoopUIShadingTypeCompositeBackdrop)
    {
        // Extra.xy is the quad's offset inside the captured region and Extra.zw the
        // blur's downscale, so their product is a texel position in the blurred
        // backdrop. BorderThickness carries the noise strength.
        const float2 backdropSize = float2(backdropTexture.get_width(), backdropTexture.get_height());
        const float2 contentTexels = ceil(input.Extra.xy + 2.0 * input.HalfSize) * input.Extra.zw;
        const float2 texel = clamp((input.LocalPosition + input.Extra.xy) * input.Extra.zw, float2(0.5), max(contentTexels - 0.5, float2(0.5)));
        const float2 backdropUV = texel / backdropSize;
        float3 rgb = backdropTexture.sample(linearClamp, backdropUV, level(0.0)).rgb;
        const float noise = noiseTexture.sample(pointRepeat, input.Position.xy / 256.0, level(0.0)).r;
        rgb = mix(rgb, float3(noise), input.BorderThickness);

        const float2 center = input.LocalPosition - input.HalfSize;
        const float distance = LoopUIRoundedBoxDistance(center, input.HalfSize, input.CornerRadii);
        const float mask = 1.0 - smoothstep(-0.5, 0.5, distance);
        return float4(rgb * mask, mask) * input.Color.a;
    }

    if (shadingType == LoopUIShadingTypeShadow)
    {
        const float sigma = max(input.BorderThickness, 0.5);
        float2 originalHalfSize = input.HalfSize - sigma * LoopUIShadowSigmaWindow;
        float2 center = input.LocalPosition - input.HalfSize;
        if ((input.Flags & LoopUIDrawFlagShadowGlobal) != 0)
        {
            originalHalfSize = input.Extra.zw;
            center = input.Position.xy - input.Extra.xy;
        }
        const float distance = LoopUIRoundedBoxDistance(center, originalHalfSize, input.CornerRadii);
        // Windowed rather than raw: the quad stops at LoopUIShadowSigmaWindow sigma, where the
        // Gaussian is still LoopUIShadowEdgeCutoff of its peak, so sampling it directly ends
        // the shadow on a step instead of a fade. Rescaling the remainder over [cutoff, 1]
        // reaches 0 exactly where the quad does.
        const float gauss = exp(-0.5 * (distance * distance) / (sigma * sigma));
        const float alpha = distance <= 0.0 ? 1.0 : saturate((gauss - LoopUIShadowEdgeCutoff) / (1.0 - LoopUIShadowEdgeCutoff));
        return input.Color * alpha;
    }

    if (shadingType == LoopUIShadingTypeLinearGradient)
    {
        const float2 center = input.LocalPosition - input.HalfSize;
        const float distance = LoopUIRoundedBoxDistance(center, input.HalfSize, input.CornerRadii);
        const float antialias = 1.0 - smoothstep(-0.5, 0.5, distance);
        const float2 direction = float2(cos(input.BorderThickness), sin(input.BorderThickness));
        const float halfLength = max(abs(input.HalfSize.x * direction.x) + abs(input.HalfSize.y * direction.y), 1e-6);
        const float amount = saturate(dot(center, direction) / (2.0 * halfLength) + 0.5);
        return mix(input.Color, input.Color2, amount) * antialias;
    }

    if (shadingType == LoopUIShadingTypeColorGlyph)
    {
        return glyphTexture.sample(pointClamp, input.RectUV) * input.Color.a;
    }

    return primaryTexture.sample(pointClamp, input.RectUV);
}

fragment float4 loopui_quad_fragment(LoopUIQuadFragmentInput input [[stage_in]],
    texture2d<float> primaryTexture [[texture(LoopUITextureIndexPrimary)]],
    texture2d<float> backdropTexture [[texture(LoopUITextureIndexBackdrop)]],
    texture2d<float> noiseTexture [[texture(LoopUITextureIndexNoise)]],
    texture2d<float> glyphTexture [[texture(LoopUITextureIndexGlyph)]], sampler pointClamp [[sampler(LoopUISamplerIndexPointClamp)]],
    sampler linearClamp [[sampler(LoopUISamplerIndexLinearClamp)]], sampler pointRepeat [[sampler(LoopUISamplerIndexPointRepeat)]],
    sampler imageLinear [[sampler(LoopUISamplerIndexImageLinear)]],
    const device LoopUIClip* clips [[buffer(LoopUIBufferIndexClips)]])
{
    const float4 color = LoopUIShadeQuad(input, primaryTexture, glyphTexture, backdropTexture, noiseTexture, pointClamp, linearClamp,
        pointRepeat, imageLinear);
    return color * LoopUIClipCoverage(input.Position.xy, input.ClipMask, clips);
}
