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
        Count
    };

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

    void SetAccent(Theme::Accent accent);
    Theme::Accent GetAccent();
    void SetCustomAccent(Color color);
    Opt<Color> GetCustomAccent();
    // Whether the active theme follows the accent, so an accent picker can disable itself when it doesn't.
    bool IsAccentApplied();

    void SetMotionPreference(MotionPreference preference);
    MotionPreference GetMotionPreference();
    bool IsMotionReduced();

    ComponentSize GetDefaultComponentSize();
    bool IsRoundedCornersEnabled();

    void SetUseRoundedCorners(bool enabled);
    void SetDefaultComponentSize(ComponentSize size);
    void SetShadowsEnabled(bool enabled);
    void SetFrostedLayers(bool enabled);

    bool IsShadowsEnabled();
    bool IsFrostedLayersEnabled();
    bool IsEffectiveThemeDark();
    void ResetToDefaults();

    namespace Internal
    {
        struct State;
        State* Create(SArena* permanentArena);
        void Bind(State* settings);
        void Load();
        // Resolves the theme again, as when "System" must follow a change in the OS appearance.
        void RefreshTheme();
    }
}
