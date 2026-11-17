#pragma once
#include "loopui/ui/theme.h"
#include "loopui/core/types/schar.h"

namespace UI
{
    enum class ComponentSize : u8;
}

namespace UI::Settings
{
    enum class ThemeMode : u8
    {
        System = 0,
        Dark,
        Light,
        Custom = 0xff
    };

    // Whether animations play. System follows the platform's reduce-motion setting.
    enum class MotionPreference : u8
    {
        System = 0,
        Full,
        Reduced,
        Count
    };

    void SetThemeMode(ThemeMode mode);
    bool SetThemeId(const SChar* id);
    const SChar* GetThemeId();
    bool IsFollowingSystemTheme();
    u32 GetThemeOptionCount();
    const SChar* GetThemeOptionId(u32 index);
    const SChar* GetThemeOptionLabel(u32 index);
    i64 GetSelectedThemeOptionIndex();
    void RefreshTheme();

    // The accent of the built-in themes. A preset replaces a custom accent.
    void SetAccent(Theme::Accent accent);
    Theme::Accent GetAccent();
    // Any colour as the accent, saved as "#RRGGBB" in place of a preset's name.
    void SetCustomAccent(Color color);
    Opt<Color> GetCustomAccent();

    void SetMotionPreference(MotionPreference preference);
    MotionPreference GetMotionPreference();
    // Whether animations land at once: the preference, or the platform's setting under System.
    bool IsMotionReduced();

    ComponentSize GetDefaultComponentSize();
    bool IsRoundedCornersEnabled();

    void SetUseRoundedCorners(bool enabled);
    void SetDefaultComponentSize(ComponentSize size);
    void SetShadowsEnabled(bool enabled);
    // Floating layers (menus, popovers, dialogs) draw the theme's frost material instead of a
    // solid fill. Off by default.
    void SetFrostedLayers(bool enabled);

    bool IsShadowsEnabled();
    bool IsFrostedLayersEnabled();
    bool IsEffectiveThemeDark();
    void ResetToDefaults();

    // A context owns one set of presentation settings and binds it while current.
    namespace Internal
    {
        struct State;
        State* Create(SArena* permanentArena);
        void Bind(State* settings);
        // Reads the "config" section and resolves the theme it names. Runs once the theme
        // catalog is bound.
        void Load();
    }
}
