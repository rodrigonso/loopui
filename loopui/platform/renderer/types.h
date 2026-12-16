#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/platform/text/text.h"

namespace GPU
{
    namespace Internal
    {
        struct Node;
        struct Program
        {
            const u8* Data;
            u32 Size;
            u64 Key;
            bool Animated;
        };
    }

    enum class ShaderFormat : u8
    {
        BGRA8,
        RGBA16Float,
        Count,
    };

    struct ShaderOutput
    {
        f32 Scale = 1;
        ShaderFormat Format = ShaderFormat::BGRA8;

        constexpr bool operator==(const ShaderOutput&) const = default;
    };

    struct Shader
    {
        const Internal::Node* Node = nullptr;
        u32 Frame = 0;
        bool Animated = false;
        f32 ResolutionScale = 1;
        ShaderFormat Format = ShaderFormat::BGRA8;
        explicit operator bool() const { return Node != nullptr; }

        ShaderOutput Output() const { return { ResolutionScale, Format }; }
        [[nodiscard]] Shader AtScale(f32 scale) const { return { Node, Frame, Animated, scale, Format }; }
        [[nodiscard]] Shader WithFormat(ShaderFormat format) const { return { Node, Frame, Animated, ResolutionScale, format }; }
    };
}

namespace Renderer
{
    struct ShaderContext
    {
        f32 PointerX = 0;
        f32 PointerY = 0;
        f32 Time = 0;
        f32 Delta = 0;
        f32 Hover = 0;
        Corners CornerRadii = {};
    };

    struct ShadowStyle
    {
        Color ShadowColor = Color(0, 0, 0, 64);
        f32 BlurRadius = 8.0f;
        f32 OffsetX = 0.0f;
        f32 OffsetY = 4.0f;
        f32 Spread = 0.0f;

        constexpr bool operator==(const ShadowStyle&) const = default;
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

        constexpr bool operator==(const MaterialStyle&) const = default;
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
    enum FontStyleFlags : u8
    {
        FontStyle_None = 0,
        FontStyle_Bold = 1 << 0,
        FontStyle_Italic = 1 << 1,
    };

    enum class FontWeight : u16
    {
        Default = 0,
        Thin = 100,
        ExtraLight = 200,
        Light = 300,
        Regular = 400,
        Medium = 500,
        SemiBold = 600,
        Bold = 700,
        ExtraBold = 800,
        Black = 900,
    };

    inline u16 ClampFontWeight(u16 weight)
    {
        if (weight < 100) return 100;
        if (weight > 900) return 900;
        return weight;
    }

    inline FontWeight SanitizeFontWeight(FontWeight weight)
    {
        const u16 value = (u16)weight;
        return value == 0 ? FontWeight::Default : (FontWeight)ClampFontWeight(value);
    }

    enum FontFeatureFlags : u8
    {
        FontFeature_None                   = 0,
        FontFeature_TabularNums            = 1 << 0,
        FontFeature_OldstyleNums           = 1 << 1,
        FontFeature_SmallCaps              = 1 << 2,
        FontFeature_DisableLigatures       = 1 << 3,
        FontFeature_DiscretionaryLigatures = 1 << 4,
        FontFeature_SlashedZero            = 1 << 5,
    };

    inline u8 SanitizeFontFeatures(u8 features)
    {
        return (u8)(features & (FontFeature_TabularNums | FontFeature_OldstyleNums | FontFeature_SmallCaps
                                | FontFeature_DisableLigatures | FontFeature_DiscretionaryLigatures | FontFeature_SlashedZero));
    }

    inline u8 SanitizeTabSpaces(u8 spaces) { return spaces > 16 ? 16 : spaces; }

    inline f32 SanitizeLetterSpacing(f32 spacing)
    {
        if (!(spacing >= -64.0f && spacing <= 256.0f))
        {
            if (spacing < -64.0f) return -64.0f;
            if (spacing > 256.0f) return 256.0f;
            return 0.0f;
        }
        return spacing == 0.0f ? 0.0f : spacing;
    }

    inline f32 SanitizeDecorationThickness(f32 thickness)
    {
        if (!(thickness > 0.0f)) return 0.0f;
        if (thickness < 0.25f) return 0.25f;
        if (thickness > 32.0f) return 32.0f;
        return thickness;
    }

    enum TextDecorationFlags : u8
    {
        TextDecoration_None            = 0,
        TextDecoration_Underline       = 1 << 0,
        TextDecoration_DoubleUnderline = 1 << 1,
        TextDecoration_Strikethrough   = 1 << 2,
        TextDecoration_WavyUnderline   = 1 << 3,
        TextDecoration_DashedUnderline = 1 << 4,
    };

    struct FontSpec
    {
        Font::Family Family = {};
        u16 Size = 0;
        u8 Style = FontStyle_None;
        FontWeight Weight = FontWeight::Default;
        u8 Features = FontFeature_None;
        u8 TabSpaces = 0;
        f32 LetterSpacing = 0.0f;

        u16 ResolvedWeight() const
        {
            if (Weight != FontWeight::Default) return ClampFontWeight((u16)Weight);
            return (Style & FontStyle_Bold) ? (u16)FontWeight::Bold : (u16)FontWeight::Regular;
        }
        bool IsBold() const { return ResolvedWeight() >= (u16)FontWeight::Bold; }
        bool IsItalic() const { return (Style & FontStyle_Italic) != 0; }
        u8 ResolvedFeatures() const { return SanitizeFontFeatures(Features); }
        u8 ResolvedTabSpaces() const { return SanitizeTabSpaces(TabSpaces); }
        f32 ResolvedLetterSpacing() const { return SanitizeLetterSpacing(LetterSpacing); }
        bool HasDefaultStyle() const
        {
            return Weight == FontWeight::Default && Style == FontStyle_None
                   && Features == FontFeature_None && TabSpaces == 0 && LetterSpacing == 0.0f;
        }

        FontSpec Sanitized() const
        {
            const FontWeight weight = SanitizeFontWeight(Weight);
            return {
                Family,
                Size,
                IsItalic() ? (u8)FontStyle_Italic : (u8)FontStyle_None,
                weight != FontWeight::Default ? weight : ((Style & FontStyle_Bold) ? FontWeight::Bold : FontWeight::Default),
                ResolvedFeatures(),
                ResolvedTabSpaces(),
                ResolvedLetterSpacing(),
            };
        }

        bool operator==(const FontSpec& other) const
        {
            if (Family != other.Family || Size != other.Size) return false;
            const bool sameRaw = Weight == other.Weight && Style == other.Style && Features == other.Features
                                 && TabSpaces == other.TabSpaces && LetterSpacing == other.LetterSpacing;
            return sameRaw || (ResolvedWeight() == other.ResolvedWeight() && IsItalic() == other.IsItalic()
                && ResolvedFeatures() == other.ResolvedFeatures() && ResolvedTabSpaces() == other.ResolvedTabSpaces()
                && ResolvedLetterSpacing() == other.ResolvedLetterSpacing());
        }
    };
    static_assert(sizeof(FontSpec) == 16);

    struct FontMetrics
    {
        f32 CharWidth = 0.0f;
        f32 SpaceWidth = 0.0f;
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
        Opt<u8> FontStyle = {};
        Opt<FontWeight> FontWeight = {};
        Opt<u8> Decorations = {};
        Opt<Color> DecorationColor = {};
        f32 DecorationThickness = 0.0f;
        Font::Family FontFamily = {};
        u16 FontSize = 0;
    };
}
