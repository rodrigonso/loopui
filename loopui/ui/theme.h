#pragma once
#include "loopui/platform/renderer/types.h"
#include "loopui/core/types/schar.h"

namespace UI
{
    struct FrostStyle
    {
        Color TintColor = {};
        f32 TintOpacity = 0.5f;
        Opt<f32> LuminosityOpacity = {};
        f32 BlurSigma = 30.0f;
        f32 SaturationBoost = 1.0f;
        f32 NoiseStrength = 0.02f;
        f32 MaxOverlayOpacity = 0.65f;

        constexpr bool operator==(const FrostStyle&) const = default;
    };

    enum class ComponentSize : u8
    {
        Small = 0,
        Medium,
        Large,
        Count
    };
}

namespace UI::Theme
{
    enum class ColorToken : u8
    {
        Background,
        SurfaceSunken,
        Surface,
        SurfaceSubtle,
        SurfaceControl,
        SurfaceRaised,

        Text,
        TextSecondary,
        TextMuted,

        BorderSubtle,
        Border,
        BorderHover,
        BorderFocus,
        BorderStrong,
        BorderHighlight,

        Accent,
        AccentSubtle,
        AccentForeground,

        Success,
        SuccessSubtle,
        Warning,
        WarningSubtle,
        Danger,
        DangerSubtle,
        Info,
        InfoSubtle,

        Hover,
        Pressed,
        Selection,
        FocusRing,
        Scrim,

        ControlTrack,
        ControlThumb,

        Count
    };

    enum class Appearance : u8
    {
        Dark,
        Light
    };

    enum class Accent : u8
    {
        Neutral,
        Blue,
        Indigo,
        Violet,
        Green,
        Amber,
        Orange,
        Coral,
        Rose,
        Count
    };

    enum class Elevation : u8
    {
        None,
        Control,
        Raised,
        Floating,
        Count
    };

    struct ElevationShadow
    {
        Renderer::ShadowStyle Key = { Color(0, 0, 0, 0), 0.0f, 0.0f, 0.0f, 0.0f };
        Renderer::ShadowStyle Ambient = { Color(0, 0, 0, 0), 0.0f, 0.0f, 0.0f, 0.0f };

        constexpr bool IsVisible() const { return Key.ShadowColor.A > 0 || Ambient.ShadowColor.A > 0; }
        constexpr bool operator==(const ElevationShadow&) const = default;
    };

    struct Radii
    {
        u8 Control = 6;
        u8 Panel = 10;
        u8 Surface = 12;

        constexpr bool operator==(const Radii&) const = default;
    };

    inline constexpr Accent DefaultAccent = Accent::Neutral;

    inline constexpr f32 DisabledOpacity = 0.45f;

    inline constexpr u32 IdCapacity = 64;

    namespace Spacing
    {
        inline constexpr u16 XXS = 2;
        inline constexpr u16 XS = 4;
        inline constexpr u16 S = 6;
        inline constexpr u16 M = 8;
        inline constexpr u16 ML = 10;
        inline constexpr u16 L = 12;
        inline constexpr u16 XL = 16;
        inline constexpr u16 XXL = 24;
        inline constexpr u16 XXXL = 32;
    }

    namespace Type
    {
        inline constexpr f32 Caption = 0.85f;
        inline constexpr f32 Small = 0.92f;
        inline constexpr f32 Compact = 0.92f;
        inline constexpr f32 Body = 1.0f;
        inline constexpr f32 Large = 1.15f;
        inline constexpr f32 Title = 1.38f;
    }

    struct Definition
    {
        SChar Name[64] = {};
        Appearance Appearance = Appearance::Dark;

        Color Colors[(u8)ColorToken::Count] = {};

        u32 FontSize = 13;
        Font::Family FontFamily = Font::SystemUI;
        Font::Family MonoFontFamily = Font::Monospace;

        Radii Radii = {};

        ElevationShadow Shadows[(u8)Elevation::Count] = {};
        FrostStyle FrostMaterial;

        // The user's accent replaces Accent, AccentSubtle, AccentForeground, FocusRing, and
        // BorderFocus. The built-in Dark and Light themes always follow it.
        bool FollowsAccent = false;

        constexpr bool operator==(const Definition&) const = default;
    };

    struct Id
    {
        u32 Value = 0;

        constexpr explicit operator bool() const { return Value != 0; }
        constexpr bool operator==(const Id&) const = default;
    };

    inline constexpr Id System{ 1 };
    inline constexpr Id Dark{ 2 };
    inline constexpr Id Light{ 3 };

    Id IdOf(const SChar* name);
    const SChar* GetName(Id id);

    bool Set(Id id, const Definition& theme, bool animate = true);
    bool Get(Id id, Definition* out);
    bool Remove(Id id);
    u32 GetCount();
    Id GetId(u32 index);

    const SChar* AccentName(Accent accent);
    bool AccentFromName(const SChar* name, Accent* accent);

    Color GetColor(ColorToken token);
    u32 FontSize();
    Font::Family FontFamily();
    Font::Family MonoFontFamily();
    u16 ControlRadius();
    u16 PanelRadius();
    u16 SurfaceRadius();
    const ElevationShadow& Shadow(Elevation elevation);
    const FrostStyle& FrostMaterial();
    f32 MaxOverlayOpacity();

    const Definition& GetBuiltInDark();
    const Definition& GetBuiltInLight();

    Color TextOn(Color fill);

    struct AccentSwatch
    {
        Color Fill;
        Color Foreground;
    };
    AccentSwatch GetAccentSwatch(Accent accent);
}

namespace UI
{
    inline constexpr f32 DesignFontSize = 13.0f;
    inline u16 Em(f32 multiplier) { return (u16)(Theme::FontSize() * multiplier + 0.5f); }
    inline u16 Sp(u16 designPixels) { return (u16)(Theme::FontSize() * designPixels / DesignFontSize + 0.5f); }
}
