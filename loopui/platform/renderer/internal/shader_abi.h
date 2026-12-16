#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

// The shader build imports these declarations as WGSL constants.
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

LOOPUI_ABI_CONSTF(LoopUIShadowSigmaWindow, 2.0);

LOOPUI_ABI_CONST(LoopUIMaxClipDepth, 32);

#undef LOOPUI_ABI_CONST
#undef LOOPUI_ABI_CONSTF

enum LoopUIBufferIndex : unsigned int
{
    LoopUIBufferIndexQuadVertices = 0,
    LoopUIBufferIndexInstances = 1,
    LoopUIBufferIndexUniforms = 2,
    LoopUIBufferIndexShader = 3,
    LoopUIBufferIndexClips = 4, // D3D11 shares the SRV slots with fragment textures 0-3.
    LoopUIBufferIndexPathVertices = 0,
    LoopUIBufferIndexComputeParams = 0,
};

enum LoopUITextureIndex
{
    LoopUITextureIndexPrimary = 0,
    LoopUITextureIndexBackdrop = 1,
    LoopUITextureIndexNoise = 2,
    LoopUITextureIndexGlyph = 3,
    LoopUITextureIndexShader = 5,
    LoopUITextureIndexComputeInput = 0,
    LoopUITextureIndexComputeOutput = 1,
};

enum LoopUISamplerIndex
{
    LoopUISamplerIndexPointClamp = 0,
    LoopUISamplerIndexLinearClamp = 1,
    LoopUISamplerIndexPointRepeat = 2,
    LoopUISamplerIndexLinearRepeat = 3,
    LoopUISamplerIndexPointMirror = 4,
    LoopUISamplerIndexLinearMirror = 5,
    LoopUISamplerCount,
};

struct LoopUIQuadVertex
{
    float X;
    float Y;
};

inline constexpr LoopUIQuadVertex LoopUIQuadVertices[] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
inline constexpr std::uint16_t LoopUIQuadIndices[] = { 0, 1, 2, 0, 2, 3 };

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

enum class LoopUIVertexFormat { Float, Float2, Float4, UInt };

struct LoopUIVertexAttribute
{
    LoopUIBufferIndex Buffer;
    LoopUIVertexFormat Format;
    unsigned int Offset;
};

// Array indices are WGSL @location numbers.
inline constexpr LoopUIVertexAttribute LoopUIQuadAttributes[] = {
    { LoopUIBufferIndexQuadVertices, LoopUIVertexFormat::Float2, offsetof(LoopUIQuadVertex, X) },
    { LoopUIBufferIndexInstances, LoopUIVertexFormat::Float2, offsetof(LoopUIDrawInstance, PosX) },
    { LoopUIBufferIndexInstances, LoopUIVertexFormat::Float2, offsetof(LoopUIDrawInstance, SizeW) },
    { LoopUIBufferIndexInstances, LoopUIVertexFormat::Float2, offsetof(LoopUIDrawInstance, TexX) },
    { LoopUIBufferIndexInstances, LoopUIVertexFormat::Float2, offsetof(LoopUIDrawInstance, TexW) },
    { LoopUIBufferIndexInstances, LoopUIVertexFormat::UInt, offsetof(LoopUIDrawInstance, Color) },
    { LoopUIBufferIndexInstances, LoopUIVertexFormat::UInt, offsetof(LoopUIDrawInstance, Color2) },
    { LoopUIBufferIndexInstances, LoopUIVertexFormat::Float4, offsetof(LoopUIDrawInstance, CornerRadii) },
    { LoopUIBufferIndexInstances, LoopUIVertexFormat::Float, offsetof(LoopUIDrawInstance, BorderThickness) },
    { LoopUIBufferIndexInstances, LoopUIVertexFormat::UInt, offsetof(LoopUIDrawInstance, Flags) },
    { LoopUIBufferIndexInstances, LoopUIVertexFormat::UInt, offsetof(LoopUIDrawInstance, ClipIndex) },
};

inline constexpr LoopUIVertexAttribute LoopUIPathAttributes[] = {
    { LoopUIBufferIndexPathVertices, LoopUIVertexFormat::Float2, offsetof(LoopUIPathVertex, X) },
    { LoopUIBufferIndexPathVertices, LoopUIVertexFormat::UInt, offsetof(LoopUIPathVertex, Color) },
    { LoopUIBufferIndexPathVertices, LoopUIVertexFormat::UInt, offsetof(LoopUIPathVertex, ClipIndex) },
};

struct LoopUIViewport
{
    float ViewportW;
    float ViewportH;
    float _Pad0;
    float _Pad1;
};

struct LoopUIQuadUniforms
{
    LoopUIViewport Viewport;
    float GammaRatios[4];
    float ClearTypeEnhancedContrast;
    float GrayscaleEnhancedContrast;
    float ClearTypeLevel;
    unsigned int PixelGeometry;
};

// The first two vec4s of LoopUniforms, before the app's settings.
struct LoopUIShaderUniforms
{
    float Width, Height;
    float PointerX, PointerY;
    float Time, Delta;
    float Scale, Hover;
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
    unsigned int X;
    unsigned int Y;
    unsigned int Width;
    unsigned int Height;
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
static_assert(sizeof(LoopUIShaderUniforms) == 32);
static_assert(sizeof(LoopUIViewport) == 16);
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
