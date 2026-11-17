// FXC does not understand #pragma once and warns on it (X3568), so this header
// alone uses a classic include guard.
#ifndef LOOPUI_SHADER_ABI_H
#define LOOPUI_SHADER_ABI_H

// The ABI the CPU and the GPU agree on, read by C++, HLSL and MSL alike.
//
// FXC is SM4/5: it rejects `enum`, `constexpr` and `static_assert`, and offers no
// discriminator of its own, so the build passes /D LOOPUI_HLSL=1 and constants go
// through LOOPUI_ABI_CONST. The layout structs are excluded from the HLSL branch on
// purpose — D3D declares its instance layout via D3D11_INPUT_ELEMENT_DESC and its
// cbuffers inline, so mirroring them here would drag HLSL float4 packing into an ABI
// that C++ and MSL define by offsetof.
//
// The clip table's semantics are part of the contract, so the shader side of it --
// clip distances for a clip's rect and the coverage of its rounded chain -- lives
// here once per shading language, next to the struct it reads.
//
// Portable by path, which is what lets draw_list.h include it; <metal_stdlib> is
// reachable only from the __METAL_VERSION__ branch.

#if defined(LOOPUI_HLSL)
#define LOOPUI_ABI_CONST(name, value) static const uint name = value
#define LOOPUI_ABI_CONSTF(name, value) static const float name = value
#elif defined(__METAL_VERSION__)
#include <metal_stdlib>
using namespace metal;
#define LOOPUI_ABI_CONST(name, value) constant uint name = value
#define LOOPUI_ABI_CONSTF(name, value) constant float name = value
#else
#include <cstddef>
#include <cstdint>
#include <type_traits>
#define LOOPUI_ABI_CONST(name, value) inline constexpr unsigned int name = value
#define LOOPUI_ABI_CONSTF(name, value) inline constexpr float name = value
#endif

// Low 8 bits of DrawInstance::Flags select the shading branch.
LOOPUI_ABI_CONST(LoopUIShadingTypeMask, 0xFF);

LOOPUI_ABI_CONST(LoopUIShadingTypeSolidRect, 0);
LOOPUI_ABI_CONST(LoopUIShadingTypeStrokedRect, 1);
LOOPUI_ABI_CONST(LoopUIShadingTypeGlyphGrayscale, 2);
LOOPUI_ABI_CONST(LoopUIShadingTypeTextured, 3);
LOOPUI_ABI_CONST(LoopUIShadingTypeEllipse, 4);
LOOPUI_ABI_CONST(LoopUIShadingTypeStrokedEllipse, 5);
LOOPUI_ABI_CONST(LoopUIShadingTypeCompositeBackdrop, 6);
LOOPUI_ABI_CONST(LoopUIShadingTypeShadow, 7);
LOOPUI_ABI_CONST(LoopUIShadingTypeLinearGradient, 8);
LOOPUI_ABI_CONST(LoopUIShadingTypeColorGlyph, 10);
// Subpixel-antialiased glyph. D3D only; CoreText rasterizes grayscale.
LOOPUI_ABI_CONST(LoopUIShadingTypeGlyphClearType, 11);
LOOPUI_ABI_CONST(LoopUIShadingTypeAsymmetricBorder, 12);

LOOPUI_ABI_CONST(LoopUIDrawFlagNoSDF, 0x100);        // bit 8: skip SDF evaluation
LOOPUI_ABI_CONST(LoopUIDrawFlagShadowGlobal, 0x200); // bit 9: shadow SDF uses Tex fields as global center/half
LOOPUI_ABI_CONST(LoopUIDrawFlagImageLinear, 0x400);  // bit 10: sample textured quads with the linear image sampler

LOOPUI_ABI_CONST(LoopUIGlyphAtlasDimension, 1024);

LOOPUI_ABI_CONSTF(LoopUIShadowSigmaWindow, 2.0);
LOOPUI_ABI_CONSTF(LoopUIShadowEdgeCutoff, 0.1353352832);

// Rounded clips nest at most this deep (the draw list's clip stack depth), which
// bounds the shaders' walk up a clip's chain of rounded ancestors.
LOOPUI_ABI_CONST(LoopUIMaxClipDepth, 32);

#if !defined(LOOPUI_HLSL)

enum LoopUIBufferIndex
{
    LoopUIBufferIndexQuadVertices = 0,
    LoopUIBufferIndexInstances = 1,
    LoopUIBufferIndexUniforms = 2,
    LoopUIBufferIndexClips = 3,
    LoopUIBufferIndexPathVertices = 0,
    LoopUIBufferIndexComputeParams = 0,
};

enum LoopUITextureIndex
{
    LoopUITextureIndexPrimary = 0,
    LoopUITextureIndexBackdrop = 1,
    LoopUITextureIndexNoise = 2,
    LoopUITextureIndexGlyph = 3,
    LoopUITextureIndexComputeInput = 0,
    LoopUITextureIndexComputeOutput = 1,
};

enum LoopUISamplerIndex
{
    LoopUISamplerIndexPointClamp = 0,
    LoopUISamplerIndexLinearClamp = 1,
    LoopUISamplerIndexPointRepeat = 2,
    LoopUISamplerIndexImageLinear = 3,
    LoopUISamplerIndexComputeLinear = 0,
};

struct LoopUIQuadVertex
{
    float X;
    float Y;
};

// One quad: a rect, glyph, image, shadow or backdrop composite, shaded by the
// branch Flags selects. Tex is the UV rect for sampled kinds and a free float4 for
// the rest (border insets, shadow centre and half size, backdrop offset and scale).
struct LoopUIDrawInstance
{
    float PosX;
    float PosY;
    float SizeW;
    float SizeH;
    float TexX;
    float TexY;
    float TexW;
    float TexH;
    unsigned int Color;
    unsigned int Color2;
    float CornerRadii[4];
    float BorderThickness;
    unsigned int Flags;
    // Index into the frame's clip table (LoopUIClip).
    unsigned int ClipIndex;
};

// A clip in effect for some draws: the axis-aligned rect every draw under it is
// clipped to, and, for a rounded clip, its rounded rect. Physical pixels.
// Mask is the innermost rounded clip in effect (this entry when it is rounded) and
// ParentMask the rounded clip enclosing a rounded entry; 0 is none, since entry 0
// is always the unrounded viewport. Shaders cover a pixel by walking Mask, then
// ParentMask, until 0.
struct LoopUIClip
{
    float Left;
    float Top;
    float Right;
    float Bottom;
    float CenterX;
    float CenterY;
    float HalfW;
    float HalfH;
    float Radii[4];
    unsigned int Mask;
    unsigned int ParentMask;
    unsigned int _Pad0;
    unsigned int _Pad1;
};

struct LoopUIPathVertex
{
    float X;
    float Y;
    unsigned int Color;
    unsigned int ClipIndex;
};

struct LoopUIQuadUniforms
{
    float ViewportW;
    float ViewportH;
    float _Pad0;
    float _Pad1;
    float GammaRatios[4];
    float ClearTypeEnhancedContrast;
    float GrayscaleEnhancedContrast;
    float ClearTypeLevel;
    unsigned int PixelGeometry;
};

struct LoopUIPathUniforms
{
    float ViewportW;
    float ViewportH;
    float _Pad0;
    float _Pad1;
};

struct LoopUIKawaseParams
{
    float TexelW;
    float TexelH;
    int TextureW;
    int TextureH;
    float Offset;
    float ContentUVMaxX;
    float ContentUVMaxY;
    float _Pad0;
};

struct LoopUIComposeParams
{
    float TintR;
    float TintG;
    float TintB;
    float EffectiveTintOpacity;
    float LuminosityL;
    float LuminosityOpacity;
    float SaturationBoost;
    float _Pad0;
    int TextureW;
    int TextureH;
    int _Pad1;
    int _Pad2;
};

struct LoopUIDownscaleParams
{
    int SourceW;
    int SourceH;
    int DestinationW;
    int DestinationH;
};

#endif // !LOOPUI_HLSL

#if defined(__METAL_VERSION__)
struct LoopUIQuadVertexOutput
{
    float4 Position [[position]];
    float ClipDistance [[clip_distance]][4];
    float2 RectUV [[user(locn0)]];
    float2 LocalPosition [[user(locn1)]];
    float4 Color [[user(locn2), flat]];
    float4 Color2 [[user(locn3), flat]];
    float4 CornerRadii [[user(locn4), flat]];
    float2 HalfSize [[user(locn5), flat]];
    float BorderThickness [[user(locn6), flat]];
    uint Flags [[user(locn7), flat]];
    float4 Extra [[user(locn8), flat]];
    uint ClipMask [[user(locn9), flat]];
};

struct LoopUIQuadFragmentInput
{
    float4 Position [[position]];
    float2 RectUV [[user(locn0)]];
    float2 LocalPosition [[user(locn1)]];
    float4 Color [[user(locn2), flat]];
    float4 Color2 [[user(locn3), flat]];
    float4 CornerRadii [[user(locn4), flat]];
    float2 HalfSize [[user(locn5), flat]];
    float BorderThickness [[user(locn6), flat]];
    uint Flags [[user(locn7), flat]];
    float4 Extra [[user(locn8), flat]];
    uint ClipMask [[user(locn9), flat]];
};

struct LoopUIPathVertexOutput
{
    float4 Position [[position]];
    float ClipDistance [[clip_distance]][4];
    float4 Color [[user(locn0)]];
    uint ClipMask [[user(locn1), flat]];
};

struct LoopUIPathFragmentInput
{
    float4 Position [[position]];
    float4 Color [[user(locn0)]];
    uint ClipMask [[user(locn1), flat]];
};

// Coverage of the pixel at position (framebuffer space, physical pixels) by the
// rounded clips from mask outwards. The rect of every clip is applied by the vertex
// stage's clip distances instead.
static float LoopUIRoundedClipDistance(float2 position, float2 halfSize, float4 radii)
{
    const float2 pair = position.x > 0.0 ? radii.yz : radii.xw;
    const float radius = position.y > 0.0 ? pair.y : pair.x;
    const float2 q = abs(position) - halfSize + radius;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;
}

static float LoopUIClipCoverage(float2 position, uint mask, const device LoopUIClip* clips)
{
    float coverage = 1.0;
    for (uint depth = 0; mask != 0 && depth < LoopUIMaxClipDepth; ++depth)
    {
        const device LoopUIClip& clip = clips[mask];
        const float2 center = float2(clip.CenterX, clip.CenterY);
        const float2 halfSize = float2(clip.HalfW, clip.HalfH);
        const float4 radii = float4(clip.Radii[0], clip.Radii[1], clip.Radii[2], clip.Radii[3]);
        coverage *= saturate(0.5 - LoopUIRoundedClipDistance(position - center, halfSize, radii));
        mask = clip.ParentMask;
    }
    return coverage;
}

// (left, top, right, bottom) distances of position inside the clip's rect.
static float4 LoopUIClipDistances(float2 position, const device LoopUIClip& clip)
{
    return float4(position.x - clip.Left, position.y - clip.Top, clip.Right - position.x, clip.Bottom - position.y);
}
#elif defined(LOOPUI_HLSL)
// LoopUIClip, as the structured buffer bound at t4 for both stages sees it.
struct LoopUIClipData
{
    float4 Rect;
    float4 Shape;
    float4 Radii;
    uint4 Link;
};
StructuredBuffer<LoopUIClipData> LoopUIClips : register(t4);

float LoopUIRoundedClipDistance(float2 position, float2 halfSize, float4 radii)
{
    float2 pair = position.x > 0.0 ? radii.yz : radii.xw;
    float radius = position.y > 0.0 ? pair.y : pair.x;
    float2 q = abs(position) - halfSize + radius;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;
}

// See the MSL twin above.
float LoopUIClipCoverage(float2 position, uint mask)
{
    float coverage = 1.0;
    [loop] for (uint depth = 0; mask != 0 && depth < LoopUIMaxClipDepth; ++depth)
    {
        LoopUIClipData clip = LoopUIClips[mask];
        coverage *= saturate(0.5 - LoopUIRoundedClipDistance(position - clip.Shape.xy, clip.Shape.zw, clip.Radii));
        mask = clip.Link.y;
    }
    return coverage;
}

float4 LoopUIClipDistances(float2 position, uint clipIndex)
{
    float4 rect = LoopUIClips[clipIndex].Rect;
    return float4(position - rect.xy, rect.zw - position);
}

uint LoopUIClipMask(uint clipIndex) { return LoopUIClips[clipIndex].Link.x; }
#else
static_assert(std::is_standard_layout_v<LoopUIQuadVertex>);
static_assert(std::is_standard_layout_v<LoopUIDrawInstance>);
static_assert(std::is_standard_layout_v<LoopUIClip>);
static_assert(std::is_standard_layout_v<LoopUIPathVertex>);
static_assert(sizeof(LoopUIQuadVertex) == 8);
static_assert(sizeof(LoopUIDrawInstance) == 68);
static_assert(sizeof(LoopUIClip) == 64);
static_assert(sizeof(LoopUIPathVertex) == 16);
static_assert(sizeof(LoopUIQuadUniforms) == 48);
static_assert(sizeof(LoopUIPathUniforms) == 16);
static_assert(sizeof(LoopUIKawaseParams) == 32);
static_assert(sizeof(LoopUIComposeParams) == 48);
static_assert(sizeof(LoopUIDownscaleParams) == 16);
static_assert(offsetof(LoopUIDrawInstance, TexX) == 16);
static_assert(offsetof(LoopUIDrawInstance, Color) == 32);
static_assert(offsetof(LoopUIDrawInstance, CornerRadii) == 40);
static_assert(offsetof(LoopUIDrawInstance, BorderThickness) == 56);
static_assert(offsetof(LoopUIDrawInstance, Flags) == 60);
static_assert(offsetof(LoopUIDrawInstance, ClipIndex) == 64);
static_assert(offsetof(LoopUIClip, CenterX) == 16);
static_assert(offsetof(LoopUIClip, Radii) == 32);
static_assert(offsetof(LoopUIClip, Mask) == 48);
static_assert(offsetof(LoopUIPathVertex, ClipIndex) == 12);
static_assert(offsetof(LoopUIQuadUniforms, GammaRatios) == 16);
static_assert(offsetof(LoopUIQuadUniforms, PixelGeometry) == 44);
static_assert(offsetof(LoopUIKawaseParams, Offset) == 16);
static_assert(offsetof(LoopUIComposeParams, TextureW) == 32);
#endif

#endif // LOOPUI_SHADER_ABI_H
