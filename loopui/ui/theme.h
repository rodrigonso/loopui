#pragma once
#include "loopui/platform/renderer/types.h"
#include "loopui/core/types/schar.h"

struct SArena;

// The design language's values. docs/design.md states the rules these encode; a component reads
// them rather than spelling a colour, radius, shadow or duration of its own.
namespace UI::Theme
{
    // Colour roles. A component asks for a role, never a colour, so every theme and accent
    // reaches it.
    enum class ColorToken : u8
    {
        // Surfaces, darkest to lightest in dark mode: the window, content panels and cards,
        // floating layers. SurfaceMuted is a translucent fill for grouped or secondary areas
        // that sits on any of them.
        Background,
        Surface,
        SurfaceRaised,
        SurfaceMuted,

        Text,
        TextSecondary,
        // Placeholders, hints and disabled text: legible, but never what must be read to act.
        TextMuted,

        // Hairlines between regions; shared component outlines; opt-in stronger outlines.
        Border,
        BorderSubtle,
        BorderStrong,

        // The one accent, spent on selection, progress, focus and the primary action.
        Accent,
        AccentSubtle,     // an accent-tinted fill
        AccentForeground, // text and glyphs on Accent

        // Status, and only status: always with a label or icon.
        Success,
        Warning,
        Danger,
        Info,

        Hover,
        Pressed,
        Selection,
        FocusRing,
        Scrim, // behind a modal

        ControlTrack, // the off track of a switch or slider
        ControlThumb, // the thumb riding it

        Count
    };

    enum class Appearance : u8
    {
        Dark,
        Light
    };

    // The built-in themes are one light and one dark palette, coloured by an accent.
    enum class BuiltIn : u8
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

    // Shadows belong to things that float. A card rests on its border instead.
    enum class Elevation : u8
    {
        None,
        Raised,   // lifted while dragged
        Floating, // menus, popovers, tooltips, toasts and dialogs
        Count
    };

    // Corner radii by role, in design pixels. The larger the container, the rounder: a row reads
    // as nested in the menu around it, and the menu in nothing.
    struct Radii
    {
        u8 Control = 6; // buttons, fields, chips
        u8 Panel = 10;  // menus, popovers, cards
        u8 Surface = 12; // dialogs
    };

    inline constexpr Accent DefaultAccent = Accent::Orange;

    // One opacity for everything disabled.
    inline constexpr f32 DisabledOpacity = 0.45f;

    inline constexpr u32 IdCapacity = 64;

    // The spacing scale, in design pixels. Pass through Sp() to scale by the active font size. ML
    // sits between M and L for the Large component size's 10px inset.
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

    // The type scale, as multipliers of the active font size. Pass through Em(). Body is the font
    // size itself.
    namespace Type
    {
        inline constexpr f32 Caption = 0.75f; // affix glyphs: chevrons, sort arrows
        inline constexpr f32 Small = 0.85f;   // secondary text: menu shortcuts, small badges
        inline constexpr f32 Compact = 0.92f; // slightly under body, for dense inline chrome
        inline constexpr f32 Body = 1.0f;
        inline constexpr f32 Large = 1.15f; // tracks the Large/Medium control-height ratio
        inline constexpr f32 Title = 1.25f; // modal and section titles
    }

    struct Definition
    {
        SChar Name[64] = S("Dark");
        Appearance Appearance = Appearance::Dark;

        Color Colors[(u8)ColorToken::Count] = {};

        u32 FontSize = 14;
        SChar FontFamily[MAX_FONT_FAMILY_NAME] = S("system-ui");
        SChar MonoFontFamily[MAX_FONT_FAMILY_NAME] = S("monospace");

        Radii Radii = {};
        Opt<bool> UseRoundedCorners = {};

        Renderer::ShadowStyle Shadows[(u8)Elevation::Count] = {};
        // The frosted fill of floating layers, when UI::Settings asks for it.
        Renderer::MaterialStyle FrostMaterial;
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

    void SetBuiltIn(BuiltIn theme);
    void SetActive(const Definition& theme);
    // Colours the built-in themes; a registered app theme keeps the accent it was authored with.
    // Choosing a preset clears a custom accent.
    void SetAccent(Accent accent);
    // The last preset chosen, which a custom accent hides without replacing.
    Accent GetAccent();
    // Colours the built-in themes with any colour in place of a preset: the same fill in both
    // appearances, opaque, with the foreground that reads best on it.
    void SetCustomAccent(Color color);
    // The colour SetCustomAccent chose, until a preset replaces it.
    Opt<Color> GetCustomAccent();
    const SChar* AccentName(Accent accent);
    bool AccentFromName(const SChar* name, Accent* accent);
    bool SetRegistered(const SChar* id);
    void SetTypographyOverride(const SChar* fontFamily, u32 fontSize);

    u32 GetRegisteredCount();
    const SChar* GetRegisteredId(u32 index);
    const Definition* GetRegisteredDefinition(u32 index);
    const Definition* FindRegistered(const SChar* id);
    bool IsActiveDark();

    void UpdateTransitions(f32 deltaMs);
    Color GetColor(ColorToken token);
    u32 FontSize();
    const SChar* FontFamily();
    const SChar* MonoFontFamily();
    bool UseRoundedCorners();
    // A radius in physical pixels at the active font size: scaled with Sp like every metric, and
    // zero when rounded corners are off.
    u16 ControlRadius();
    u16 PanelRadius();
    u16 SurfaceRadius();
    const Renderer::ShadowStyle& Shadow(Elevation elevation);
    const Renderer::MaterialStyle& FrostMaterial();
    f32 MaxOverlayOpacity();

    // A built-in theme with the default accent, for an app to start an override from.
    const Definition& GetBuiltInDark();
    const Definition& GetBuiltInLight();

    Color TextOn(Color fill);

    // One accent's fill and the foreground tuned for it, in the active appearance, whichever
    // accent the theme itself uses. For colouring by identity, such as an avatar per person.
    struct AccentSwatch
    {
        Color Fill;
        Color Foreground;
    };
    AccentSwatch GetAccentSwatch(Accent accent);

    // A context owns its theme catalog and the presented colours, and binds them while current.
    namespace Internal
    {
        struct State;
        State* Create(SArena* permanentArena, const AppCatalog& appThemes);
        void Bind(State* theme);
    }

    inline constexpr f32 c_designFontSize = 14.0f;
    inline u16 Em(f32 multiplier) { return (u16)(FontSize() * multiplier); }
    inline u16 Sp(u16 designPixels) { return (u16)(FontSize() * designPixels / c_designFontSize + 0.5f); }
}
