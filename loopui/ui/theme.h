#pragma once
#include "loopui/platform/renderer/types.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace UI::Theme
{
    enum class ColorToken : u8
    {
        Background,
        Surface,
        SurfaceRaised,
        SurfaceMuted,

        Text,
        TextSecondary,
        TextMuted,

        Border,
        BorderSubtle,
        BorderStrong,

        Accent,
        AccentSubtle,
        AccentForeground,

        Success,
        Warning,
        Danger,
        Info,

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
        Raised,
        Floating,
        Count
    };

    struct Radii
    {
        u8 Control = 6;
        u8 Panel = 10;
        u8 Surface = 12;
    };

    inline constexpr Accent DefaultAccent = Accent::Orange;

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
        inline constexpr f32 Caption = 0.75f;
        inline constexpr f32 Small = 0.85f;
        inline constexpr f32 Compact = 0.92f;
        inline constexpr f32 Body = 1.0f;
        inline constexpr f32 Large = 1.15f;
        inline constexpr f32 Title = 1.25f;
    }

    struct Definition
    {
        SChar Name[64] = {};
        Appearance Appearance = Appearance::Dark;

        Color Colors[(u8)ColorToken::Count] = {};

        u32 FontSize = 14;
        SChar FontFamily[MAX_FONT_FAMILY_NAME] = LOOPUI_S("system-ui");
        SChar MonoFontFamily[MAX_FONT_FAMILY_NAME] = LOOPUI_S("monospace");

        Radii Radii = {};

        Renderer::ShadowStyle Shadows[(u8)Elevation::Count] = {};
        Renderer::MaterialStyle FrostMaterial;

        // The user's accent replaces Accent, AccentSubtle, AccentForeground and FocusRing. The
        // built-in Dark and Light themes always follow it.
        bool FollowsAccent = false;
    };

    struct App
    {
        const SChar* Id = nullptr;
        const Definition* Value = nullptr;
    };

    struct AppCatalog
    {
        const Definition* DarkOverride = nullptr;
        const Definition* LightOverride = nullptr;
        const App* AdditionalThemes = nullptr;
        u32 AdditionalThemeCount = 0;
    };

    const SChar* AccentName(Accent accent);
    bool AccentFromName(const SChar* name, Accent* accent);

    u32 GetRegisteredCount();
    const SChar* GetRegisteredId(u32 index);
    const Definition* GetRegisteredDefinition(u32 index);
    const Definition* FindRegistered(const SChar* id);

    Color GetColor(ColorToken token);
    u32 FontSize();
    const SChar* FontFamily();
    const SChar* MonoFontFamily();
    bool UseRoundedCorners();
    u16 ControlRadius();
    u16 PanelRadius();
    u16 SurfaceRadius();
    const Renderer::ShadowStyle& Shadow(Elevation elevation);
    const Renderer::MaterialStyle& FrostMaterial();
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

    namespace Internal
    {
        struct State;
        State* Create(SArena* permanentArena, const AppCatalog& appThemes);
        void Bind(State* theme);

        // UI::Settings owns these selections and persists them; apps change them through it.
        // SetAccent only records the accent: the next SetRegistered applies it.
        void SetAccent(Accent accent, Opt<Color> custom);
        // Like SetAccent: an empty family or a size of 0 keeps the theme's own.
        void SetTypography(const SChar* fontFamily, u32 fontSize);
        void SetRoundedCorners(bool enabled);
        bool SetRegistered(const SChar* id);
        bool IsAccentApplied();
        bool IsActiveDark();
        void UpdateTransitions();
    }

    inline constexpr f32 c_designFontSize = 14.0f;
    inline u16 Em(f32 multiplier) { return (u16)(FontSize() * multiplier); }
    inline u16 Sp(u16 designPixels) { return (u16)(FontSize() * designPixels / c_designFontSize + 0.5f); }
}
