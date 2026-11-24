#include "loopui/pch.h"
#include "loopui/runtime/runtime.h"
#include "loopui/runtime/settings.h"
#include "loopui/ui/settings.h"

namespace UI::Settings
{
    struct Internal::State
    {
        SChar ThemeId[Theme::IdCapacity];
        Theme::Accent Accent;
        Opt<Color> CustomAccent;
        SChar FontFamily[MAX_FONT_FAMILY_NAME];
        u32 FontSize;
        MotionPreference Motion;
        ComponentSize DefaultComponentSize;
        u8 UseRoundedCorners : 1;
        u8 ShadowsEnabled : 1;
        u8 FrostedLayers : 1;
    };

    namespace
    {
        Internal::State* g_settings = nullptr;

        constexpr const SChar* c_themeModeNames[] = { S("System"), S("Dark"), S("Light") };

        constexpr const SChar* c_motionNames[] = { S("System"), S("Full"), S("Reduced") };
        constexpr const SChar* c_componentSizeNames[] = { S("Small"), S("Medium"), S("Large") };

        template <typename E, u32 N> const SChar* EnumName(const SChar* const (&names)[N], E value, E fallback)
        {
            static_assert(N == (u32)E::Count, "name table out of sync with the enum");
            u32 index = (u32)value;
            return names[index < N ? index : (u32)fallback];
        }

        template <typename E, u32 N> bool EnumFromName(const SChar* const (&names)[N], const SChar* name, E* out)
        {
            static_assert(N == (u32)E::Count, "name table out of sync with the enum");
            if (!name || !out) return false;
            for (u32 i = 0; i < N; i++)
            {
                if (SStr_Compare(names[i], name) == 0)
                {
                    *out = (E)i;
                    return true;
                }
            }
            return false;
        }

        void SetThemeSelection(const SChar* id) { SStr_Copy(g_settings->ThemeId, id); }

        constexpr u32 c_minFontSize = 8;
        constexpr u32 c_maxFontSize = 48;

        bool IsValidTypography(const SChar* fontFamily, u32 fontSize)
        {
            return (!fontFamily || SStr_Length(fontFamily) < MAX_FONT_FAMILY_NAME) && (fontSize == 0 || (fontSize >= c_minFontSize && fontSize <= c_maxFontSize));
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

        bool ApplyResolvedTheme()
        {
            const SChar* resolvedId = g_settings->ThemeId;
            if (SStr_Compare(resolvedId, S("System")) == 0)
            {
                resolvedId = Runtime::GetEnvironment().SystemDark ? S("Dark") : S("Light");
            }
            Theme::Internal::SetAccent(g_settings->Accent, g_settings->CustomAccent);
            Theme::Internal::SetTypography(g_settings->FontFamily, g_settings->FontSize);
            return Theme::Internal::SetRegistered(resolvedId);
        }

        Json::Value SaveConfig(SArena* arena, void*)
        {
            Json::Value root = Json::MakeObject(arena, 8);
            Json::ObjectSet(arena, &root, S("theme"), Json::MakeString(arena, g_settings->ThemeId));
            SChar customAccent[8] = {};
            if (g_settings->CustomAccent)
            {
                const Color color = *g_settings->CustomAccent;
                SStr_Format(customAccent, S("#%02X%02X%02X"), (u32)color.R, (u32)color.G, (u32)color.B);
            }
            Json::ObjectSet(arena, &root, S("accent"),
                Json::MakeString(arena, g_settings->CustomAccent ? customAccent : Theme::AccentName(g_settings->Accent)));
            Json::ObjectSet(arena, &root, S("fontFamily"), Json::MakeString(arena, g_settings->FontFamily));
            Json::ObjectSet(arena, &root, S("fontSize"), Json::MakeNumber(g_settings->FontSize));
            Json::ObjectSet(arena, &root, S("motion"),
                Json::MakeString(arena, EnumName(c_motionNames, g_settings->Motion, MotionPreference::System)));
            Json::ObjectSet(arena, &root, S("roundedCorners"), Json::MakeBool(g_settings->UseRoundedCorners));
            Json::ObjectSet(arena, &root, S("uiSize"),
                Json::MakeString(arena, EnumName(c_componentSizeNames, g_settings->DefaultComponentSize, ComponentSize::Medium)));
            Json::ObjectSet(arena, &root, S("shadows"), Json::MakeBool(g_settings->ShadowsEnabled));
            Json::ObjectSet(arena, &root, S("frostedLayers"), Json::MakeBool(g_settings->FrostedLayers));
            return root;
        }

        void LoadConfig(const Json::Value* section, void*)
        {
            if (!section || !Json::IsObject(section)) return;

            if (const Json::Value* value = Json::Get(section, S("theme")); value && Json::IsString(value))
            {
                const SChar* id = Json::AsString(value);
                if (id[0] != u'\0' && SStr_Length(id) < Theme::IdCapacity)
                {
                    SetThemeSelection(id);
                }
                else
                {
                    Log::Error(S("UI settings: invalid theme ID; using System"));
                    Runtime::Settings::RequestSaveAfterInitialization();
                }
            }

            if (const Json::Value* value = Json::Get(section, S("accent")); value && Json::IsString(value))
            {
                Theme::Accent accent;
                Color custom = {};
                if (Theme::AccentFromName(Json::AsString(value), &accent)) g_settings->Accent = accent;
                else if (ParseAccentColor(Json::AsString(value), &custom)) g_settings->CustomAccent = custom;
                else Runtime::Settings::RequestSaveAfterInitialization();
            }

            {
                const SChar* family = Json::AsString(Json::Get(section, S("fontFamily")));
                const u32 size = Json::AsUInt(Json::Get(section, S("fontSize")));
                if (IsValidTypography(family, size))
                {
                    SStr_Copy(g_settings->FontFamily, family);
                    g_settings->FontSize = size;
                }
                else
                {
                    Log::Error(S("UI settings: invalid typography; using the theme's"));
                    Runtime::Settings::RequestSaveAfterInitialization();
                }
            }

            if (const Json::Value* value = Json::Get(section, S("motion")); value && Json::IsString(value))
            {
                MotionPreference motion;
                if (EnumFromName(c_motionNames, Json::AsString(value), &motion)) g_settings->Motion = motion;
            }

            if (const Json::Value* value = Json::Get(section, S("roundedCorners")); value && Json::IsBool(value))
            {
                g_settings->UseRoundedCorners = Json::AsBool(value, true);
            }

            if (const Json::Value* value = Json::Get(section, S("uiSize")); value && Json::IsString(value))
            {
                ComponentSize size;
                if (EnumFromName(c_componentSizeNames, Json::AsString(value), &size))
                {
                    g_settings->DefaultComponentSize = size;
                }
            }

            if (const Json::Value* value = Json::Get(section, S("shadows")); value && Json::IsBool(value))
            {
                g_settings->ShadowsEnabled = Json::AsBool(value, true);
            }

            if (const Json::Value* value = Json::Get(section, S("frostedLayers")); value && Json::IsBool(value))
            {
                g_settings->FrostedLayers = Json::AsBool(value, false);
            }
        }
    }

    Internal::State* Internal::Create(SArena* permanentArena)
    {
        State* settings = SArena_PushAndZeroStruct(permanentArena, State);
        SStr_Copy(settings->ThemeId, S("System"));
        settings->Accent = Theme::DefaultAccent;
        settings->UseRoundedCorners = true;
        settings->DefaultComponentSize = ComponentSize::Medium;
        settings->ShadowsEnabled = true;
        return settings;
    }

    void Internal::Bind(State* settings) { g_settings = settings; }

    void Internal::Load()
    {
        Runtime::Settings::RegisterSection({ S("config"), LoadConfig, SaveConfig, nullptr });

        if (!ApplyResolvedTheme())
        {
            Log::Error(S("UI settings: theme '%s' is not registered; using System"), g_settings->ThemeId);
            SetThemeSelection(S("System"));
            ApplyResolvedTheme();
            Runtime::Settings::RequestSaveAfterInitialization();
        }
    }

    void Internal::RefreshTheme() { ApplyResolvedTheme(); }

    void SetThemeMode(ThemeMode mode)
    {
        if (mode >= ThemeMode::Count) return;
        SetThemeId(EnumName(c_themeModeNames, mode, ThemeMode::System));
    }

    bool SetThemeId(const SChar* id)
    {
        if (!id || id[0] == u'\0')
        {
            Log::Error(S("UI settings: theme ID cannot be empty"));
            return false;
        }

        if (SStr_Compare(id, S("System")) != 0 && !Theme::FindRegistered(id))
        {
            Log::Error(S("UI settings: theme '%s' is not registered"), id);
            return false;
        }

        if (SStr_Compare(g_settings->ThemeId, id) == 0) return true;

        SetThemeSelection(id);
        ApplyResolvedTheme();
        Runtime::Settings::Save();
        return true;
    }

    const SChar* GetThemeId() { return g_settings ? g_settings->ThemeId : S("System"); }

    bool IsFollowingSystemTheme() { return g_settings && SStr_Compare(g_settings->ThemeId, S("System")) == 0; }

    u32 GetThemeOptionCount() { return 1 + Theme::GetRegisteredCount(); }

    const SChar* GetThemeOptionId(u32 index) { return index == 0 ? S("System") : Theme::GetRegisteredId(index - 1); }

    const SChar* GetThemeOptionLabel(u32 index)
    {
        if (index == 0) return S("System");
        const Theme::Definition* theme = Theme::GetRegisteredDefinition(index - 1);
        return theme ? theme->Name : nullptr;
    }

    i64 GetSelectedThemeOptionIndex()
    {
        if (!g_settings || IsFollowingSystemTheme()) return 0;

        u32 optionCount = GetThemeOptionCount();
        for (u32 i = 1; i < optionCount; i++)
        {
            const SChar* id = GetThemeOptionId(i);
            if (id && SStr_Compare(id, g_settings->ThemeId) == 0) return (i64)i;
        }
        return 0;
    }

    void SetAccent(Theme::Accent accent)
    {
        if (accent >= Theme::Accent::Count || (g_settings->Accent == accent && !g_settings->CustomAccent)) return;
        g_settings->Accent = accent;
        g_settings->CustomAccent = {};
        ApplyResolvedTheme();
        Runtime::Settings::Save();
    }

    Theme::Accent GetAccent() { return g_settings ? g_settings->Accent : Theme::DefaultAccent; }

    void SetCustomAccent(Color color)
    {
        color.A = 255;
        if (g_settings->CustomAccent && *g_settings->CustomAccent == color) return;
        g_settings->CustomAccent = color;
        ApplyResolvedTheme();
        Runtime::Settings::Save();
    }

    Opt<Color> GetCustomAccent() { return g_settings ? g_settings->CustomAccent : Opt<Color>{}; }

    bool IsAccentApplied() { return Theme::Internal::IsAccentApplied(); }

    bool SetTypography(const SChar* fontFamily, u32 fontSize)
    {
        if (!fontFamily) fontFamily = S("");
        if (!IsValidTypography(fontFamily, fontSize))
        {
            Log::Error(S("UI settings: font family '%s' or size %u is not valid"), fontFamily, fontSize);
            return false;
        }
        if (SStr_Compare(g_settings->FontFamily, fontFamily) == 0 && g_settings->FontSize == fontSize) return true;
        SStr_Copy(g_settings->FontFamily, fontFamily);
        g_settings->FontSize = fontSize;
        ApplyResolvedTheme();
        Runtime::RequestNextFrame(Runtime::FrameReason::Window);
        Runtime::Settings::Save();
        return true;
    }

    const SChar* GetFontFamilyOverride() { return g_settings ? g_settings->FontFamily : S(""); }

    u32 GetFontSizeOverride() { return g_settings ? g_settings->FontSize : 0; }

    void SetMotionPreference(MotionPreference preference)
    {
        if (preference >= MotionPreference::Count || g_settings->Motion == preference) return;
        g_settings->Motion = preference;
        Runtime::Settings::Save();
    }

    MotionPreference GetMotionPreference() { return g_settings ? g_settings->Motion : MotionPreference::System; }

    bool IsMotionReduced()
    {
        switch (GetMotionPreference())
        {
        case MotionPreference::Full: return false;
        case MotionPreference::Reduced: return true;
        default: return Runtime::GetEnvironment().ReducedMotion;
        }
    }

    ComponentSize GetDefaultComponentSize() { return g_settings ? g_settings->DefaultComponentSize : ComponentSize::Medium; }

    bool IsRoundedCornersEnabled() { return !g_settings || g_settings->UseRoundedCorners; }

    void ResetToDefaults()
    {
        SetThemeSelection(S("System"));
        g_settings->Accent = Theme::DefaultAccent;
        g_settings->CustomAccent = {};
        g_settings->FontFamily[0] = u'\0';
        g_settings->FontSize = 0;
        g_settings->Motion = MotionPreference::System;
        g_settings->UseRoundedCorners = true;
        g_settings->DefaultComponentSize = ComponentSize::Medium;
        g_settings->ShadowsEnabled = true;
        g_settings->FrostedLayers = false;
        ApplyResolvedTheme();
        Runtime::RequestNextFrame(Runtime::FrameReason::Window);
        Runtime::Settings::Save();
    }

    void SetUseRoundedCorners(bool enabled)
    {
        if (g_settings->UseRoundedCorners == enabled) return;
        g_settings->UseRoundedCorners = enabled;
        Runtime::RequestNextFrame(Runtime::FrameReason::Window);
        Runtime::Settings::Save();
    }

    void SetDefaultComponentSize(ComponentSize size)
    {
        if (g_settings->DefaultComponentSize == size) return;
        g_settings->DefaultComponentSize = size;
        Runtime::RequestNextFrame(Runtime::FrameReason::Window);
        Runtime::Settings::Save();
    }

    void SetShadowsEnabled(bool enabled)
    {
        if (g_settings->ShadowsEnabled == enabled) return;
        g_settings->ShadowsEnabled = enabled;
        Runtime::RequestNextFrame(Runtime::FrameReason::Window);
        Runtime::Settings::Save();
    }

    bool IsShadowsEnabled() { return g_settings && g_settings->ShadowsEnabled; }

    void SetFrostedLayers(bool enabled)
    {
        if (g_settings->FrostedLayers == enabled) return;
        g_settings->FrostedLayers = enabled;
        Runtime::RequestNextFrame(Runtime::FrameReason::Window);
        Runtime::Settings::Save();
    }

    bool IsFrostedLayersEnabled() { return g_settings && g_settings->FrostedLayers; }

    bool IsEffectiveThemeDark() { return Theme::Internal::IsActiveDark(); }
}
