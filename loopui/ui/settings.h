#pragma once
#include "loopui/ui/theme.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Json
{
    struct Value;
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

    // Replaces every theme's UI font family and base font size, which every Em and Sp scales from.
    bool SetTypography(Font::Family fontFamily, u32 fontSize);
    Font::Family GetFontFamilyOverride();
    u32 GetFontSizeOverride();

    void SetMotionPreference(MotionPreference preference);
    MotionPreference GetMotionPreference();
    bool IsMotionReduced();

    ComponentSize GetDefaultComponentSize();
    void SetDefaultComponentSize(ComponentSize size);

    bool IsRoundedCornersEnabled();
    void SetRoundedCornersEnabled(bool enabled);

    bool IsShadowsEnabled();
    void SetShadowsEnabled(bool enabled);

    bool IsFrostedLayersEnabled();
    void SetFrostedLayersEnabled(bool enabled);

    bool IsEffectiveThemeDark();
    void ResetToDefaults();
}
