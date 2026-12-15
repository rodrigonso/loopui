#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

// loopui-naga imports these declarations as WGSL constants.
#define LOOPUI_ABI_CONST(name, value) inline constexpr unsigned int name = value
#define LOOPUI_ABI_CONSTF(name, value) inline constexpr float name = value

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
LOOPUI_ABI_CONST(LoopUIShadingTypeGlyphClearType, 11);
LOOPUI_ABI_CONST(LoopUIShadingTypeAsymmetricBorder, 12);

LOOPUI_ABI_CONST(LoopUIDrawFlagNoSDF, 0x100);
LOOPUI_ABI_CONST(LoopUIDrawFlagShadowGlobal, 0x200);
LOOPUI_ABI_CONST(LoopUIDrawFlagImageLinear, 0x400);
LOOPUI_ABI_CONST(LoopUIDrawFlagImageRepeat, 0x800);
LOOPUI_ABI_CONST(LoopUIDrawFlagExpandAA, 0x1000);
LOOPUI_ABI_CONST(LoopUIDrawFlagShadowCutout, 0x2000);

LOOPUI_ABI_CONST(LoopUIGlyphAtlasDimension, 1024);

LOOPUI_ABI_CONSTF(LoopUIShadowSigmaWindow, 2.0);
LOOPUI_ABI_CONSTF(LoopUIShadowEdgeCutoff, 0.1353352832);

LOOPUI_ABI_CONST(LoopUIMaxClipDepth, 32);

#undef LOOPUI_ABI_CONST
#undef LOOPUI_ABI_CONSTF

enum LoopUIBufferIndex
{
    LoopUIBufferIndexQuadVertices = 0,
    LoopUIBufferIndexInstances = 1,
    LoopUIBufferIndexUniforms = 2,
    LoopUIBufferIndexClips = 3,
    LoopUIBufferIndexStorageSizes = 4,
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
    unsigned int ClipIndex;
};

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
    float TintLuminosity;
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
