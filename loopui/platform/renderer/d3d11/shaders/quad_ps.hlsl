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
Texture2D rectTex : register(t0);
SamplerState samp : register(s0);
Texture2D backdropTex : register(t1);
SamplerState backdropSamp : register(s1);
Texture2D<float> noiseTex : register(t2);
Texture2D glyphTex : register(t3);
SamplerState noiseSamp : register(s2);
SamplerState imageSamp : register(s3);

// r = (TL, TR, BR, BL). Picks the radius for p's quadrant: p.x > 0 is the right
// half and, in screen-Y-down coords, p.y > 0 is the bottom.
float QuadrantRadius(float2 p, float4 r)
{
    r.xy = (p.x > 0.0) ? r.yz : r.xw;
    return (p.y > 0.0) ? r.y : r.x;
}

// q is the offset from the quadrant's corner-arc centre. Positive on both axes
// means the point is in the rounded corner rather than along a straight edge.
float RoundedBoxDistance(float2 q, float radius) { return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius; }

float sdRoundedBox(float2 p, float2 b, float4 r)
{
    float radius = QuadrantRadius(p, r);
    return RoundedBoxDistance(abs(p) - b + radius, radius);
}

// Signed distance to an axis-aligned ellipse, first-order approximation:
// |p/ab| - 1 is zero on the boundary, and dividing by its gradient turns it into a
// distance. Only the ~1px antialiasing band needs to be right.
float sdEllipse(float2 p, float2 ab)
{
    float k1 = length(p / ab);
    float k2 = length(p / (ab * ab));
    if (k2 < 1e-6) return -min(ab.x, ab.y);
    return (k1 - 1.0) * k1 / k2;
}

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

#ifdef LOOPUI_OPAQUE
float4 main(P p) : SV_Target0 { return p.color; }
#else
struct O
{
    float4 color : SV_Target0;
    float4 weights : SV_Target1;
};

float DWriteLightOnDarkContrast(float enhancedContrast, float3 color)
{
    return enhancedContrast * saturate(dot(color, float3(0.30, 0.59, 0.11) * -4.0) + 3.0);
}

float DWriteColorIntensity(float3 color) { return dot(color, float3(0.25, 0.50, 0.25)); }

float DWriteEnhanceContrast(float alpha, float contrast) { return alpha * (contrast + 1.0) / (alpha * contrast + 1.0); }

float3 DWriteEnhanceContrast3(float3 alpha, float contrast) { return alpha * (contrast + 1.0) / (alpha * contrast + 1.0); }

float DWriteApplyAlphaCorrection(float alpha, float foreground, float4 gammaRatios)
{
    return alpha
           + alpha * (1.0 - alpha) * ((gammaRatios.x * foreground + gammaRatios.y) * alpha + (gammaRatios.z * foreground + gammaRatios.w));
}

float3 DWriteApplyAlphaCorrection3(float3 alpha, float3 foreground, float4 gammaRatios)
{
    return alpha
           + alpha * (1.0 - alpha) * ((gammaRatios.x * foreground + gammaRatios.y) * alpha + (gammaRatios.z * foreground + gammaRatios.w));
}

float CorrectGrayscaleCoverage(float coverage, float3 foreground)
{
    float contrast = DWriteLightOnDarkContrast(GrayscaleEnhancedContrast, foreground);
    float contrasted = DWriteEnhanceContrast(coverage, contrast);
    return DWriteApplyAlphaCorrection(contrasted, DWriteColorIntensity(foreground), GammaRatios);
}

#ifdef LOOPUI_SINGLE_SOURCE
float4 main(P p) : SV_Target0
#else
O main(P p)
#endif
{
    uint shadingType = p.flags & LoopUIShadingTypeMask;
    float clipCoverage = LoopUIClipCoverage(p.pos.xy, p.clipMask);
    float4 result;

#ifndef LOOPUI_SINGLE_SOURCE
    if (shadingType == LoopUIShadingTypeGlyphGrayscale)
    {
        float coverage = CorrectGrayscaleCoverage(glyphTex.Sample(samp, p.rectUV).a, p.color.rgb);
        float alpha = coverage * p.color.a * clipCoverage;
        O output;
        output.color = float4(p.color.rgb * alpha, alpha);
        output.weights = output.color.aaaa;
        return output;
    }
    else if (shadingType == LoopUIShadingTypeGlyphClearType)
    {
        float4 glyph = glyphTex.Sample(samp, p.rectUV);
        float3 coverage = PixelGeometry == 2 ? glyph.bgr : glyph.rgb;
        float contrast = DWriteLightOnDarkContrast(ClearTypeEnhancedContrast, p.color.rgb);
        float3 contrasted = DWriteEnhanceContrast3(coverage, contrast);
        float3 corrected = DWriteApplyAlphaCorrection3(contrasted, p.color.rgb, GammaRatios);
        float grayscale = CorrectGrayscaleCoverage(glyph.a, p.color.rgb);
        float3 weights = lerp(grayscale.xxx, corrected, saturate(ClearTypeLevel)) * (p.color.a * clipCoverage);

        float alpha = max(weights.r, max(weights.g, weights.b));

        O output;
        output.color = float4(p.color.rgb * weights, alpha);
        output.weights = float4(weights, alpha);
        return output;
    }
#endif

    // Fast path: solid rect with no corner radii.
    // Quad matches the rect exactly; SDF AA is unnecessary.
    if ((p.flags & (LoopUIShadingTypeMask | LoopUIDrawFlagNoSDF)) == LoopUIDrawFlagNoSDF)
    {
        result = p.color;
    }
    else if (shadingType == LoopUIShadingTypeSolidRect)
    {
        float2 center = p.localPos - p.halfSize;
        float d = sdRoundedBox(center, p.halfSize, p.radii);
        float aa = 1.0 - smoothstep(-0.5, 0.5, d);
        result = p.color * aa;
    }
    else if (shadingType == LoopUIShadingTypeStrokedRect)
    {
        float2 center = p.localPos - p.halfSize;
        float d = sdRoundedBox(center, p.halfSize, p.radii);
        float outer = 1.0 - smoothstep(-0.5, 0.5, d);
        float inner = 1.0 - smoothstep(-0.5, 0.5, d + p.border);
        result = p.color * (outer - inner);
    }
    else if (shadingType == LoopUIShadingTypeAsymmetricBorder)
    {
        // The ring between the element's rounded rect and that rect inset by a
        // different amount per edge. p.extra carries (left, top, right, bottom).
        float2 center = p.localPos - p.halfSize;
        float2 a = abs(center);
        float radius = QuadrantRadius(center, p.radii);
        float2 q = a - p.halfSize + radius;

        // The two widths adjacent to this quadrant's corner.
        float wx = (center.x > 0.0) ? p.extra.z : p.extra.x;
        float wy = (center.y > 0.0) ? p.extra.w : p.extra.y;

        // In the corner the inner boundary is the ellipse sharing the arc's centre
        // with semi-axes (radius - wx, radius - wy), which is what makes it meet
        // both inset edges tangentially; along a straight run it is just the inset
        // edge. A width at or past the radius collapses an axis and fills the
        // corner solid.
        float dInner = (q.x > 0.0 && q.y > 0.0) ? sdEllipse(q, max(float2(radius - wx, radius - wy), float2(1e-4, 1e-4)))
                                                : max(a.x - (p.halfSize.x - wx), a.y - (p.halfSize.y - wy));

        float outer = 1.0 - smoothstep(-0.5, 0.5, RoundedBoxDistance(q, radius));
        float inner = 1.0 - smoothstep(-0.5, 0.5, dInner);
        result = p.color * saturate(outer - inner);
    }
    else if (shadingType == LoopUIShadingTypeTextured)
    {
        float4 image;
        if ((p.flags & LoopUIDrawFlagImageRepeat) != 0) image = rectTex.Sample(noiseSamp, p.rectUV);
        else if ((p.flags & LoopUIDrawFlagImageLinear) != 0) image = rectTex.Sample(imageSamp, p.rectUV);
        else image = rectTex.Sample(samp, p.rectUV);
        result = image * p.color;
    }
    else if (shadingType == LoopUIShadingTypeEllipse)
    {
        float d = sdEllipse(p.localPos - p.halfSize, p.halfSize);
        result = p.color * (1.0 - smoothstep(-1.0, 1.0, d));
    }
    else if (shadingType == LoopUIShadingTypeStrokedEllipse)
    {
        float d = sdEllipse(p.localPos - p.halfSize, p.halfSize);
        float outer = 1.0 - smoothstep(-1.0, 1.0, d);
        float inner = 1.0 - smoothstep(-1.0, 1.0, d + p.border);
        result = p.color * (outer - inner);
    }
    else if (shadingType == LoopUIShadingTypeCompositeBackdrop)
    {
        // extra.xy is the quad's offset inside the captured region and extra.zw
        // the blur's downscale, so their product is a texel position in the
        // blurred backdrop.
        float2 backdropSize;
        backdropTex.GetDimensions(backdropSize.x, backdropSize.y);
        float2 contentTexels = ceil(p.extra.xy + 2.0 * p.halfSize) * p.extra.zw;
        float2 texel = clamp((p.localPos + p.extra.xy) * p.extra.zw, 0.5, max(contentTexels - 0.5, 0.5));
        float2 backdropUV = texel / backdropSize;
        float3 rgb = backdropTex.SampleLevel(backdropSamp, backdropUV, 0).rgb;
        // Static, band-limited grain tiled 1:1 with device pixels (matches
        // WinUI's baked NoiseAsset texture rather than raw per-pixel hash
        // noise, which reads as harsh static instead of soft frost). border
        // carries the noise strength.
        float n = noiseTex.SampleLevel(noiseSamp, p.pos.xy / 256.0, 0);
        rgb = lerp(rgb, float3(n, n, n), p.border);
        float2 center = p.localPos - p.halfSize;
        float d = sdRoundedBox(center, p.halfSize, p.radii);
        float mask = 1.0 - smoothstep(-0.5, 0.5, d);
        result = float4(rgb * mask, mask) * p.color.a;
    }
    else if (shadingType == LoopUIShadingTypeShadow)
    {
        float sigma = max(p.border, 0.5);
        float2 origHalf = p.halfSize - sigma * LoopUIShadowSigmaWindow;
        float2 center = p.localPos - p.halfSize;
        if ((p.flags & LoopUIDrawFlagShadowGlobal) != 0)
        {
            origHalf = p.extra.zw;
            center = p.pos.xy - p.extra.xy;
        }
        float d = sdRoundedBox(center, origHalf, p.radii);
        // Windowed rather than raw: the quad stops at LoopUIShadowSigmaWindow sigma, where the
        // Gaussian is still LoopUIShadowEdgeCutoff of its peak, so sampling it directly ends
        // the shadow on a step instead of a fade. Rescaling the remainder over [cutoff, 1]
        // reaches 0 exactly where the quad does.
        float gauss = exp(-0.5 * (d * d) / (sigma * sigma));
        float alpha = (d <= 0.0) ? 1.0 : saturate((gauss - LoopUIShadowEdgeCutoff) / (1.0 - LoopUIShadowEdgeCutoff));
        // p.color arrives premultiplied (PackPremulColor), so modulating by the
        // Gaussian coverage is the whole operation. Multiplying by p.color.a
        // again darkened the RGB of any non-black shadow toward black.
        result = p.color * alpha;
    }
    else if (shadingType == LoopUIShadingTypeLinearGradient)
    {
        // Linear gradient with SDF rounded-box mask
        float2 center = p.localPos - p.halfSize;
        float d = sdRoundedBox(center, p.halfSize, p.radii);
        float aa = 1.0 - smoothstep(-0.5, 0.5, d);
        float2 dir = float2(cos(p.border), sin(p.border));
        float halfLength = max(abs(p.halfSize.x * dir.x) + abs(p.halfSize.y * dir.y), 1e-6);
        float t = saturate(dot(center, dir) / (2.0 * halfLength) + 0.5);
        result = lerp(p.color, p.color2, t) * aa;
    }
#ifndef LOOPUI_SINGLE_SOURCE
    else if (shadingType == LoopUIShadingTypeColorGlyph)
    {
        // Color emoji glyph: atlas holds premultiplied BGRA from Direct2D.
        // Apply opacity/alpha only (p.color.a), never tint by the text color.
        result = glyphTex.Sample(samp, p.rectUV) * p.color.a;
    }
#endif
    else
    {
        result = rectTex.Sample(samp, p.rectUV);
    }

#ifdef LOOPUI_SINGLE_SOURCE
    return result * clipCoverage;
#else
    O output;
    output.color = result * clipCoverage;
    output.weights = output.color.aaaa;
    return output;
#endif
}
#endif
