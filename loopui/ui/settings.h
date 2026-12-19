#pragma once
#include "loopui/ui/materials.h"
#include "loopui/ui/theme.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Json
{
    struct Value;
}

namespace UI::Settings
{
    enum class MotionPreference : u8
    {
        System = 0,
        Full,
        Reduced,
        Count
    };

    bool SetTheme(Theme::Id id);
    Theme::Id GetTheme();
    bool IsFollowingSystemTheme();
    u32 GetThemeOptionCount();
    Theme::Id GetThemeOptionId(u32 index);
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
    inline constexpr u32 MaxRoundnessPercent = 320;
    u32 GetRoundnessPercent();
    bool SetRoundnessPercent(u32 percent);

    bool IsShadowsEnabled();
    void SetShadowsEnabled(bool enabled);

    SurfaceMaterial GetSurfaceMaterial();
    void SetSurfaceMaterial(SurfaceMaterial material);

    // The saved preference. GetEnvironment().WindowMaterial reports the effective material.
    WindowMaterial GetWindowMaterial();
    void SetWindowMaterial(WindowMaterial material);

    bool IsEffectiveThemeDark();
    void ResetToDefaults();
}
