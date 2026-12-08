#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

namespace Renderer
{
    struct ShadowStyle
    {
        Color ShadowColor = Color(0, 0, 0, 64);
        f32 BlurRadius = 8.0f;
        f32 OffsetX = 0.0f;
        f32 OffsetY = 4.0f;
        f32 Spread = 0.0f;
    };

    struct MaterialStyle
    {
        Color TintColor;
        f32 TintOpacity = 0.5f;
        Opt<f32> LuminosityOpacity;
        f32 BlurSigma = 30.0f;
        f32 SaturationBoost = 1.0f;
        f32 NoiseStrength = 0.02f;
        f32 MaxOverlayOpacity = 0.65f;
    };

    struct GradientStyle
    {
        Color StartColor;
        Color EndColor;
        f32 AngleDegrees = 0.0f;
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

    struct InlineMetrics
    {
        Size16 Natural = {};
        Size16 LineBox = {};
        u16 Baseline = 0;
    };

    struct TextSpan
    {
        u32 Start = 0;
        u32 Length = 0;
        Opt<Color> TextColor = {};
        Opt<u16> StyleFlags = {};
        const SChar* FontFamily = nullptr;
        u16 FontSize = 0;
    };
}
