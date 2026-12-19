#include "loopui/pch.h"
#include "loopui/ui/frame_internal.h"
#include "loopui/ui/settings_internal.h"

namespace UI::Settings
{
    namespace
    {
        Internal::State* g_settings = nullptr;

        constexpr const SChar* c_motionNames[] = { S("System"), S("Full"), S("Reduced") };
        // Persistent identifiers are independent of API and display names.
        constexpr const SChar* c_surfaceNames[] = { S("Solid"), S("Frost"), S("LiquidGlass") };
        constexpr const SChar* c_windowNames[] = { S("Solid"), S("Subtle"), S("Layered"), S("Frosted") };
        constexpr const SChar* c_componentSizeNames[] = { S("Small"), S("Medium"), S("Large") };

        template <typename E, u32 N> const SChar* EnumName(const SChar* const (&names)[N], E value, E fallback)
        {
            static_assert(N == (u32)E::Count, "name table out of sync with the enum");
            u32 index = (u32)value;
            return names[index < N ? index : (u32)fallback];
        }

        template <typename E, u32 N> bool EnumFromName(const SChar* const (&names)[N], const SChar* name, E& out)
        {
            static_assert(N == (u32)E::Count, "name table out of sync with the enum");
            for (u32 i = 0; i < N; i++)
            {
                if (SStr_Compare(names[i], name) != 0) continue;
                out = (E)i;
                return true;
            }
            return false;
        }

        template <typename E, u32 N>
        void LoadMaterial(const Json::Value* section, const SChar* key, const SChar* const (&names)[N], E& setting)
        {
            const auto* value = Json::Get(section, key);
            if (!value || EnumFromName(names, Json::AsString(value), setting)) return;
            Log::Error(S("UI settings: invalid %s; using Solid"), key);
            setting = E::Solid;
            UI::Internal::RequestSaveSettings();
        }

        template <typename E> void SetMaterialPreference(E& setting, E value, const SChar* name)
        {
            if (value >= E::Count)
            {
                Log::Error(S("UI settings: invalid %s"), name);
                return;
            }
            if (setting == value) return;
            setting = value;
            UI::RequestNextFrame(UI::FrameReason::Window);
            UI::Internal::SaveSettingsDeferred();
        }

        constexpr u32 c_minFontSize = 8;
        constexpr u32 c_maxFontSize = 48;

        bool IsValidFontSize(u32 fontSize)
        {
            return fontSize == 0 || (fontSize >= c_minFontSize && fontSize <= c_maxFontSize);
        }

        i32 HexDigit(SChar c)
        {
            if (c >= u'0' && c <= u'9') return c - u'0';
            if (c >= u'a' && c <= u'f') return c - u'a' + 10;
            if (c >= u'A' && c <= u'F') return c - u'A' + 10;
            return -1;
        }

        bool ParseAccentColor(const SChar* text, Color* out)
        {
            if (!text || text[0] != u'#' || SStr_Length(text) != 7) return false;
            u8 channels[3] = {};
            for (u32 i = 0; i < 3; i++)
            {
                const i32 high = HexDigit(text[1 + 2 * i]);
                const i32 low = HexDigit(text[2 + 2 * i]);
                if (high < 0 || low < 0) return false;
                channels[i] = (u8)(high * 16 + low);
            }
            *out = Color(channels[0], channels[1], channels[2]);
            return true;
        }
    }

    Json::Value Internal::SaveConfig(SArena* arena, void*)
    {
        const auto& prefs = g_settings->Appearance;
        Json::Value root = Json::MakeObject(arena, 11);
        Json::ObjectSet(arena, &root, S("theme"), Json::MakeString(arena, Theme::GetName(prefs.Selected)));
        SChar customAccent[8] = {};
        if (prefs.CustomAccent)
        {
            const Color color = *prefs.CustomAccent;
            SStr_Format(customAccent, S("#%02X%02X%02X"), (u32)color.R, (u32)color.G, (u32)color.B);
        }
        Json::ObjectSet(arena, &root, S("accent"),
            Json::MakeString(arena, prefs.CustomAccent ? customAccent : Theme::AccentName(prefs.Accent)));
        Json::ObjectSet(arena, &root, S("fontFamily"), Json::MakeString(arena, Font::GetName(prefs.FontFamily)));
        Json::ObjectSet(arena, &root, S("fontSize"), Json::MakeNumber(prefs.FontSize));
        Json::ObjectSet(arena, &root, S("motion"),
            Json::MakeString(arena, EnumName(c_motionNames, g_settings->Motion, MotionPreference::System)));
        Json::ObjectSet(arena, &root, S("roundedCorners"), Json::MakeBool(prefs.UseRoundedCorners));
        Json::ObjectSet(arena, &root, S("roundnessPercent"), Json::MakeNumber(prefs.RoundnessPercent));
        Json::ObjectSet(arena, &root, S("uiSize"),
            Json::MakeString(arena, EnumName(c_componentSizeNames, g_settings->DefaultComponentSize, ComponentSize::Medium)));
        Json::ObjectSet(arena, &root, S("shadows"), Json::MakeBool(g_settings->ShadowsEnabled));
        Json::ObjectSet(arena, &root, S("surfaceAppearance"),
            Json::MakeString(arena, EnumName(c_surfaceNames, g_settings->Surface, SurfaceMaterial::Solid)));
        Json::ObjectSet(arena, &root, S("windowBackdrop"),
            Json::MakeString(arena, EnumName(c_windowNames, g_settings->Window, WindowMaterial::Solid)));
        return root;
    }

    void Internal::LoadConfig(const Json::Value* section, void*)
    {
        if (!section || !Json::IsObject(section)) return;
        auto& prefs = g_settings->Appearance;

        if (const Json::Value* value = Json::Get(section, S("theme")); value && Json::IsString(value))
        {
            if (const Theme::Id id = Theme::IdOf(Json::AsString(value))) prefs.Selected = id;
            else UI::Internal::RequestSaveSettings();
        }

        if (const Json::Value* value = Json::Get(section, S("accent")); value && Json::IsString(value))
        {
            Theme::Accent accent;
            Color custom = {};
            if (Theme::AccentFromName(Json::AsString(value), &accent)) prefs.Accent = accent;
            else if (ParseAccentColor(Json::AsString(value), &custom)) prefs.CustomAccent = custom;
            else UI::Internal::RequestSaveSettings();
        }

        {
            const SChar* family = Json::AsString(Json::Get(section, S("fontFamily")));
            const u32 size = Json::AsUInt(Json::Get(section, S("fontSize")));
            if (IsValidFontSize(size))
            {
                prefs.FontFamily = Font::FamilyOf(family);
                prefs.FontSize = size;
            }
            else
            {
                Log::Error(S("UI settings: invalid typography; using the theme's"));
                UI::Internal::RequestSaveSettings();
            }
        }

        EnumFromName(c_motionNames, Json::AsString(Json::Get(section, S("motion"))), g_settings->Motion);
        prefs.UseRoundedCorners = Json::AsBool(Json::Get(section, S("roundedCorners")), prefs.UseRoundedCorners);
        if (const auto* value = Json::Get(section, S("roundnessPercent")))
        {
            const u32 percent = Json::AsUInt(value, UINT32_MAX);
            if (percent <= MaxRoundnessPercent && percent == Json::AsNumber(value)) prefs.RoundnessPercent = percent;
            else
            {
                Log::Error(S("UI settings: invalid roundnessPercent; using the default"));
                UI::Internal::RequestSaveSettings();
            }
        }
        EnumFromName(c_componentSizeNames, Json::AsString(Json::Get(section, S("uiSize"))), g_settings->DefaultComponentSize);
        g_settings->ShadowsEnabled = Json::AsBool(Json::Get(section, S("shadows")), g_settings->ShadowsEnabled);
        LoadMaterial(section, S("surfaceAppearance"), c_surfaceNames, g_settings->Surface);
        LoadMaterial(section, S("windowBackdrop"), c_windowNames, g_settings->Window);
    }

    void Internal::Bind(State* settings)
    {
        g_settings = settings;
        if (settings) UI::Internal::SetMotionReduced(IsMotionReduced());
    }

    void Internal::SyncMotion() { UI::Internal::SetMotionReduced(IsMotionReduced()); }

    void Internal::CompleteInitialization()
    {
        if (!IsFollowingSystemTheme() && !Theme::Internal::Find(GetTheme()))
        {
            Log::Error(S("UI settings: theme '%s' is not registered; using System"), Theme::GetName(GetTheme()));
            g_settings->Appearance.Selected = Theme::System;
            UI::Internal::RequestSaveSettings();
        }
        SyncMotion();
        Theme::Internal::CompleteInitialization();
    }

    bool SetTheme(Theme::Id id)
    {
        if (id != Theme::System && !Theme::Internal::Find(id))
        {
            Log::Error(S("UI settings: theme '%s' is not registered"), Theme::GetName(id));
            return false;
        }
        if (GetTheme() == id) return true;
        g_settings->Appearance.Selected = id;
        Theme::Internal::Apply();
        UI::Internal::SaveSettings();
        return true;
    }

    Theme::Id GetTheme() { return g_settings ? g_settings->Appearance.Selected : Theme::System; }

    bool IsFollowingSystemTheme() { return GetTheme() == Theme::System; }

    u32 GetThemeOptionCount() { return 1 + Theme::GetCount(); }

    Theme::Id GetThemeOptionId(u32 index) { return index == 0 ? Theme::System : Theme::GetId(index - 1); }

    const SChar* GetThemeOptionLabel(u32 index)
    {
        if (index == 0) return S("System");
        const Theme::Definition* theme = Theme::Internal::Find(GetThemeOptionId(index));
        return theme ? theme->Name : nullptr;
    }

    i64 GetSelectedThemeOptionIndex()
    {
        if (!g_settings || IsFollowingSystemTheme()) return 0;

        u32 optionCount = GetThemeOptionCount();
        for (u32 i = 1; i < optionCount; i++)
        {
            if (GetThemeOptionId(i) == GetTheme()) return (i64)i;
        }
        return 0;
    }

    void SetAccent(Theme::Accent accent)
    {
        auto& prefs = g_settings->Appearance;
        if (accent >= Theme::Accent::Count || (prefs.Accent == accent && !prefs.CustomAccent)) return;
        prefs.Accent = accent;
        prefs.CustomAccent = {};
        Theme::Internal::Apply();
        UI::Internal::SaveSettings();
    }

    Theme::Accent GetAccent() { return g_settings ? g_settings->Appearance.Accent : Theme::DefaultAccent; }

    void SetCustomAccent(Color color)
    {
        color.A = 255;
        auto& custom = g_settings->Appearance.CustomAccent;
        if (custom && *custom == color) return;
        custom = color;
        Theme::Internal::Apply();
        UI::Internal::SaveSettings();
    }

    Opt<Color> GetCustomAccent() { return g_settings ? g_settings->Appearance.CustomAccent : Opt<Color>{}; }

    bool IsAccentApplied() { return Theme::Internal::IsAccentApplied(); }

    bool SetTypography(Font::Family fontFamily, u32 fontSize)
    {
        if (!IsValidFontSize(fontSize))
        {
            Log::Error(S("UI settings: font size %u is not valid"), fontSize);
            return false;
        }
        auto& prefs = g_settings->Appearance;
        if (prefs.FontFamily == fontFamily && prefs.FontSize == fontSize) return true;
        prefs.FontFamily = fontFamily;
        prefs.FontSize = fontSize;
        Theme::Internal::Apply();
        UI::Internal::SaveSettings();
        return true;
    }

    Font::Family GetFontFamilyOverride() { return g_settings ? g_settings->Appearance.FontFamily : Font::Family{}; }

    u32 GetFontSizeOverride() { return g_settings ? g_settings->Appearance.FontSize : 0; }

    void SetMotionPreference(MotionPreference preference)
    {
        if (preference >= MotionPreference::Count || g_settings->Motion == preference) return;
        g_settings->Motion = preference;
        UI::Internal::SetMotionReduced(IsMotionReduced());
        UI::Internal::SaveSettings();
    }

    MotionPreference GetMotionPreference() { return g_settings ? g_settings->Motion : MotionPreference::System; }

    bool IsMotionReduced()
    {
        switch (GetMotionPreference())
        {
        case MotionPreference::Full: return false;
        case MotionPreference::Reduced: return true;
        default: return UI::GetEnvironment().ReducedMotion;
        }
    }

    ComponentSize GetDefaultComponentSize() { return g_settings ? g_settings->DefaultComponentSize : ComponentSize::Medium; }

    bool IsRoundedCornersEnabled() { return !g_settings || g_settings->Appearance.UseRoundedCorners; }

    void ResetToDefaults()
    {
        *g_settings = {};
        Internal::SyncMotion();
        Theme::Internal::Apply();
        UI::RequestNextFrame(UI::FrameReason::Window);
        UI::Internal::SaveSettings();
    }

    void SetRoundedCornersEnabled(bool enabled)
    {
        if (g_settings->Appearance.UseRoundedCorners == enabled) return;
        g_settings->Appearance.UseRoundedCorners = enabled;
        Theme::Internal::Apply();
        UI::Internal::SaveSettings();
    }

    u32 GetRoundnessPercent() { return g_settings ? g_settings->Appearance.RoundnessPercent : 100; }

    bool SetRoundnessPercent(u32 percent)
    {
        if (percent > MaxRoundnessPercent)
        {
            Log::Error(S("UI settings: invalid roundness %u%%"), percent);
            return false;
        }
        if (GetRoundnessPercent() == percent) return true;
        g_settings->Appearance.RoundnessPercent = percent;
        Theme::Internal::Apply();
        UI::Internal::SaveSettingsDeferred();
        return true;
    }

    void SetDefaultComponentSize(ComponentSize size)
    {
        if (g_settings->DefaultComponentSize == size) return;
        g_settings->DefaultComponentSize = size;
        UI::RequestNextFrame(UI::FrameReason::Window);
        UI::Internal::SaveSettings();
    }

    void SetShadowsEnabled(bool enabled)
    {
        if (g_settings->ShadowsEnabled == enabled) return;
        g_settings->ShadowsEnabled = enabled;
        UI::RequestNextFrame(UI::FrameReason::Window);
        UI::Internal::SaveSettings();
    }

    bool IsShadowsEnabled() { return g_settings && g_settings->ShadowsEnabled; }

    SurfaceMaterial GetSurfaceMaterial() { return g_settings ? g_settings->Surface : SurfaceMaterial::Solid; }

    void SetSurfaceMaterial(SurfaceMaterial material)
    {
        SetMaterialPreference(g_settings->Surface, material, S("surface material"));
    }

    WindowMaterial GetWindowMaterial() { return g_settings ? g_settings->Window : WindowMaterial::Solid; }

    void SetWindowMaterial(WindowMaterial material)
    {
        SetMaterialPreference(g_settings->Window, material, S("window material"));
    }

    bool IsEffectiveThemeDark() { return Theme::Internal::IsActiveDark(); }
}
