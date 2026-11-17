#pragma once
#include "loopui/core/types/basictypes.h"

namespace Renderer
{
    struct ShadowStyle
    {
        Color ShadowColor = Color(0, 0, 0, 64);
        f32 BlurRadius = 8.0f; // DIPs — controls softness
        f32 OffsetX = 0.0f;    // DIPs — horizontal offset
        f32 OffsetY = 4.0f;    // DIPs — vertical offset (positive = down)
        f32 Spread = 0.0f;     // DIPs — inflate the shadow shape before blurring
    };

    struct MaterialStyle
    {
        Color TintColor;
        f32 TintOpacity = 0.5f;
        // How much of the backdrop's lightness gives way to the tint's (WinUI's TintLuminosityOpacity).
        // Unset, it follows TintOpacity.
        Opt<f32> LuminosityOpacity;
        f32 BlurSigma = 30.0f; // DIPs
        f32 SaturationBoost = 1.25f;
        f32 NoiseStrength = 0.02f;
        f32 MaxOverlayOpacity = 0.65f; // most of the blur any one fill over the material may hide
    };

    struct GradientStyle
    {
        Color StartColor;
        Color EndColor;
        f32 AngleDegrees = 0.0f; // 0 = left-to-right, 90 = top-to-bottom
    };

    enum class TextAlign : u8
    {
        MiddleLeft = 0,
        TopLeft,
        TopCenter,
        TopRight,
        Center,
        MiddleRight,
        BottomLeft,
        BottomCenter,
        BottomRight
    };
    enum class TextOverflow : u8
    {
        Hidden = 0,
        Visible,
        Ellipsis
    };
    enum TextStyleFlags : u16
    {
        TextStyle_None = 0,
        TextStyle_Bold = 1 << 0,
        TextStyle_Italic = 1 << 1,
        TextStyle_Underline = 1 << 2,
        TextStyle_DoubleUnderline = 1 << 3,
        TextStyle_Strikethrough = 1 << 4,
    };

    // Descent and Leading are positive distances below the baseline and between lines.
    struct FontMetrics
    {
        f32 CharWidth = 0.0f;
        f32 LineHeight = 0.0f;
        f32 Ascent = 0.0f;
        f32 Descent = 0.0f;
        f32 Leading = 0.0f;
        f32 CapHeight = 0.0f;
        f32 UnderlineOffset = 0.0f;
        f32 UnderlineThickness = 0.0f;
        f32 StrikethroughOffset = 0.0f;
        f32 StrikethroughThickness = 0.0f;
    };

    // Natural is the painted size; LineBox and Baseline are used for inline layout.
    struct InlineMetrics
    {
        Size16 Natural = {};
        Size16 LineBox = {};
        u16 Baseline = 0;
    };

    struct TextColorRange
    {
        u32 StartPosition;
        u32 Length;
        Color TextColor;
    };
    struct TextStyleRange
    {
        u32 StartPosition;
        u32 Length;
        Color TextColor;
        u16 StyleFlags;
    };
}
