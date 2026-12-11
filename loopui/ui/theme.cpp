#include "loopui/pch.h"
#include "loopui/platform/text/text.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/theme_internal.h"

namespace UI::Theme
{
    namespace
    {
        struct AccentColors
        {
            Color Accent;
            Color Subtle;
            Color Foreground;
        };

        constexpr AccentColors c_darkAccents[(u8)Accent::Count] = {
            { Color(0xececee), Color(255, 255, 255, 22), Color(0x18181b) },
            { Color(0x2c6bed), Color(44, 107, 237, 46), Color(0xffffff) },
            { Color(0x7c3aed), Color(124, 58, 237, 46), Color(0xffffff) },
            { Color(0x22c55e), Color(34, 197, 94, 40), Color(0x05210f) },
            { Color(0xf59e0b), Color(245, 158, 11, 40), Color(0x1f1300) },
            { Color(0xf97316), Color(249, 115, 22, 40), Color(0x1f0d00) },
            { Color(0xf26b5b), Color(242, 107, 91, 40), Color(0x230805) },
            { Color(0xe11d48), Color(225, 29, 72, 46), Color(0xffffff) },
        };
        constexpr AccentColors c_lightAccents[(u8)Accent::Count] = {
            { Color(0x18181b), Color(0, 0, 0, 14), Color(0xffffff) },
            { Color(0x2563eb), Color(37, 99, 235, 30), Color(0xffffff) },
            { Color(0x7c3aed), Color(124, 58, 237, 30), Color(0xffffff) },
            { Color(0x15803d), Color(21, 128, 61, 30), Color(0xffffff) },
            { Color(0xb45309), Color(180, 83, 9, 30), Color(0xffffff) },
            { Color(0xc2410c), Color(194, 65, 12, 30), Color(0xffffff) },
            { Color(0xd1432f), Color(209, 67, 47, 30), Color(0xffffff) },
            { Color(0xe11d48), Color(225, 29, 72, 30), Color(0xffffff) },
        };
        constexpr const SChar* c_accentNames[(u8)Accent::Count] = {
            S("Neutral"), S("Blue"), S("Violet"), S("Green"), S("Amber"), S("Orange"), S("Coral"), S("Rose"),
        };

        const AccentColors& PresetAccent(Appearance appearance, Accent accent)
        {
            return (appearance == Appearance::Dark ? c_darkAccents : c_lightAccents)[(u8)accent];
        }

        f32 LinearChannel(u8 value)
        {
            const f32 c = value / 255.0f;
            return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
        }

        f32 ContrastRatio(Color a, Color b)
        {
            const f32 la = 0.2126f * LinearChannel(a.R) + 0.7152f * LinearChannel(a.G) + 0.0722f * LinearChannel(a.B);
            const f32 lb = 0.2126f * LinearChannel(b.R) + 0.7152f * LinearChannel(b.G) + 0.0722f * LinearChannel(b.B);
            return la > lb ? (la + 0.05f) / (lb + 0.05f) : (lb + 0.05f) / (la + 0.05f);
        }

        AccentColors CustomAccentColors(Appearance appearance, Color color)
        {
            const Color shade = color.Darken(0.125f);
            const Color white = Color(0xffffff);
            const Color foreground = ContrastRatio(shade, color) > ContrastRatio(white, color) ? shade : white;
            return { color, Color(color.R, color.G, color.B, appearance == Appearance::Dark ? 40 : 30), foreground };
        }

        // Moves a colour toward black or white, whichever the background contrasts with more, until it
        // reaches the ratio against that background.
        Color WithContrast(Color color, Color background, f32 ratio)
        {
            const Color black = Color(0, 0, 0, color.A);
            const Color white = Color(255, 255, 255, color.A);
            const Color target = ContrastRatio(white, background) > ContrastRatio(black, background) ? white : black;
            Color result = color;
            for (u32 step = 1; step <= 20 && ContrastRatio(result, background) < ratio; step++)
            {
                result = Color::Lerp(color, target, step / 20.0f);
            }
            return result;
        }

        void ApplyAccent(Definition* theme, const AccentColors& colors)
        {
            const Color focus = WithContrast(colors.Accent, theme->Colors[(u8)ColorToken::Background], 3.0f);
            theme->Colors[(u8)ColorToken::Accent] = colors.Accent;
            theme->Colors[(u8)ColorToken::AccentSubtle] = colors.Subtle;
            theme->Colors[(u8)ColorToken::AccentForeground] = colors.Foreground;
            theme->Colors[(u8)ColorToken::FocusRing] = focus;
            theme->Colors[(u8)ColorToken::BorderFocus] = focus;
        }

        Definition MakeDarkTheme()
        {
            Definition t = {};
            SStr_Copy(t.Name, S("Dark"));
            t.Appearance = Appearance::Dark;

            t.Colors[(u8)ColorToken::Background] = Color(0x161619);
            t.Colors[(u8)ColorToken::SurfaceSunken] = Color(0, 0, 0, 56);
            t.Colors[(u8)ColorToken::Surface] = Color(0x1d1d21);
            t.Colors[(u8)ColorToken::SurfaceSubtle] = Color(255, 255, 255, 11);
            t.Colors[(u8)ColorToken::SurfaceControl] = Color(255, 255, 255, 22);
            t.Colors[(u8)ColorToken::SurfaceRaised] = Color(0x25252a);
            t.Colors[(u8)ColorToken::Text] = Color(0xf4f4f6);
            t.Colors[(u8)ColorToken::TextSecondary] = Color(0xa6a6b0);
            t.Colors[(u8)ColorToken::TextMuted] = Color(0x767680);
            t.Colors[(u8)ColorToken::BorderSubtle] = Color(255, 255, 255, 14);
            t.Colors[(u8)ColorToken::Border] = Color(255, 255, 255, 24);
            t.Colors[(u8)ColorToken::BorderHover] = Color(255, 255, 255, 48);
            t.Colors[(u8)ColorToken::BorderStrong] = Color(255, 255, 255, 84);
            t.Colors[(u8)ColorToken::BorderHighlight] = Color(255, 255, 255, 16);
            t.Colors[(u8)ColorToken::Success] = Color(0x4ade80);
            t.Colors[(u8)ColorToken::SuccessSubtle] = Color(74, 222, 128, 26);
            t.Colors[(u8)ColorToken::Warning] = Color(0xfbbf24);
            t.Colors[(u8)ColorToken::WarningSubtle] = Color(251, 191, 36, 26);
            t.Colors[(u8)ColorToken::Danger] = Color(0xf87171);
            t.Colors[(u8)ColorToken::DangerSubtle] = Color(248, 113, 113, 26);
            t.Colors[(u8)ColorToken::Info] = Color(0x60a5fa);
            t.Colors[(u8)ColorToken::InfoSubtle] = Color(96, 165, 250, 26);
            t.Colors[(u8)ColorToken::Hover] = Color(255, 255, 255, 14);
            t.Colors[(u8)ColorToken::Pressed] = Color(255, 255, 255, 24);
            t.Colors[(u8)ColorToken::Selection] = Color(255, 255, 255, 28);
            t.Colors[(u8)ColorToken::Scrim] = Color(0, 0, 0, 88);
            t.Colors[(u8)ColorToken::ControlTrack] = Color(255, 255, 255, 42);
            t.Colors[(u8)ColorToken::ControlThumb] = Color(0xd4d4d8);
            ApplyAccent(&t, PresetAccent(t.Appearance, DefaultAccent));

            t.FontSize = 13;
            SStr_Copy(t.FontFamily, Renderer::Typography::SystemUIFamilyToken);
            SStr_Copy(t.MonoFontFamily, Renderer::Typography::MonospaceFamilyToken);
            t.Shadows[(u8)Elevation::Control] = {
                .Key = { Color(0, 0, 0, 44), 2.0f, 0.0f, 1.0f, 0.0f },
            };
            t.Shadows[(u8)Elevation::Raised] = {
                .Key = { Color(0, 0, 0, 68), 4.0f, 0.0f, 1.0f, 0.0f },
                .Ambient = { Color(0, 0, 0, 88), 14.0f, 0.0f, 5.0f, -2.0f },
            };
            t.Shadows[(u8)Elevation::Floating] = {
                .Key = { Color(0, 0, 0, 84), 6.0f, 0.0f, 2.0f, 0.0f },
                .Ambient = { Color(0, 0, 0, 120), 28.0f, 0.0f, 10.0f, -4.0f },
            };
            t.FrostMaterial = { .TintColor = Color(0x222227), .TintOpacity = 0.20f, .LuminosityOpacity = 0.80f, .BlurSigma = 30.0f };
            return t;
        }

        Definition MakeLightTheme()
        {
            Definition t = {};
            SStr_Copy(t.Name, S("Light"));
            t.Appearance = Appearance::Light;

            t.Colors[(u8)ColorToken::Background] = Color(0xf6f6f7);
            t.Colors[(u8)ColorToken::SurfaceSunken] = Color(0, 0, 0, 11);
            t.Colors[(u8)ColorToken::Surface] = Color(0xffffff);
            t.Colors[(u8)ColorToken::SurfaceSubtle] = Color(0, 0, 0, 10);
            t.Colors[(u8)ColorToken::SurfaceControl] = Color(0xffffff);
            t.Colors[(u8)ColorToken::SurfaceRaised] = Color(0xffffff);
            t.Colors[(u8)ColorToken::Text] = Color(0x18181b);
            t.Colors[(u8)ColorToken::TextSecondary] = Color(0x52525b);
            t.Colors[(u8)ColorToken::TextMuted] = Color(0x71717a);
            t.Colors[(u8)ColorToken::BorderSubtle] = Color(0, 0, 0, 16);
            t.Colors[(u8)ColorToken::Border] = Color(0, 0, 0, 28);
            t.Colors[(u8)ColorToken::BorderHover] = Color(0, 0, 0, 52);
            t.Colors[(u8)ColorToken::BorderStrong] = Color(0, 0, 0, 96);
            t.Colors[(u8)ColorToken::BorderHighlight] = Color(255, 255, 255, 72);
            t.Colors[(u8)ColorToken::Success] = Color(0x15803d);
            t.Colors[(u8)ColorToken::SuccessSubtle] = Color(21, 128, 61, 22);
            t.Colors[(u8)ColorToken::Warning] = Color(0xb45309);
            t.Colors[(u8)ColorToken::WarningSubtle] = Color(180, 83, 9, 22);
            t.Colors[(u8)ColorToken::Danger] = Color(0xdc2626);
            t.Colors[(u8)ColorToken::DangerSubtle] = Color(220, 38, 38, 22);
            t.Colors[(u8)ColorToken::Info] = Color(0x2563eb);
            t.Colors[(u8)ColorToken::InfoSubtle] = Color(37, 99, 235, 22);
            t.Colors[(u8)ColorToken::Hover] = Color(0, 0, 0, 10);
            t.Colors[(u8)ColorToken::Pressed] = Color(0, 0, 0, 18);
            t.Colors[(u8)ColorToken::Selection] = Color(0, 0, 0, 20);
            t.Colors[(u8)ColorToken::Scrim] = Color(0, 0, 0, 64);
            t.Colors[(u8)ColorToken::ControlTrack] = Color(0, 0, 0, 38);
            t.Colors[(u8)ColorToken::ControlThumb] = Color(0x71717a);
            ApplyAccent(&t, PresetAccent(t.Appearance, DefaultAccent));

            t.FontSize = 13;
            SStr_Copy(t.FontFamily, Renderer::Typography::SystemUIFamilyToken);
            SStr_Copy(t.MonoFontFamily, Renderer::Typography::MonospaceFamilyToken);
            t.Shadows[(u8)Elevation::Control] = {
                .Key = { Color(0, 0, 0, 14), 2.0f, 0.0f, 1.0f, 0.0f },
            };
            t.Shadows[(u8)Elevation::Raised] = {
                .Key = { Color(0, 0, 0, 14), 3.0f, 0.0f, 1.0f, 0.0f },
                .Ambient = { Color(0, 0, 0, 20), 12.0f, 0.0f, 4.0f, -2.0f },
            };
            t.Shadows[(u8)Elevation::Floating] = {
                .Key = { Color(0, 0, 0, 18), 4.0f, 0.0f, 2.0f, 0.0f },
                .Ambient = { Color(0, 0, 0, 30), 24.0f, 0.0f, 10.0f, -4.0f },
            };
            t.FrostMaterial = { .TintColor = Color(0xfafafa), .TintOpacity = 0.05f, .LuminosityOpacity = 0.85f, .BlurSigma = 30.0f };
            return t;
        }

        const Definition c_darkTheme = MakeDarkTheme();
        const Definition c_lightTheme = MakeLightTheme();

        struct RegisteredTheme
        {
            SChar Id[IdCapacity];
            Definition Value;
        };
    }

    struct Internal::State
    {
        Definition Active = {};
        Accent Accent = DefaultAccent;
        Opt<Color> CustomAccent = {};
        SChar FontFamilyOverride[MAX_FONT_FAMILY_NAME] = {};
        u32 FontSizeOverride = 0;
        RegisteredTheme* Registered = nullptr;
        u32 RegisteredCount = 0;
        u32 RegisteredCapacity = 0;
        Color Presented[(u8)ColorToken::Count] = {};
        Color TransitionStart[(u8)ColorToken::Count] = {};
        AnimFloat Transition = {};
        bool HasResolvedInitialTheme = false;
        bool UseRoundedCorners = true;
    };

    namespace
    {
        Internal::State* g_theme = nullptr;

        void CopyPresentedColorsFrom(const Definition& theme)
        {
            for (u8 i = 0; i < (u8)ColorToken::Count; i++)
            {
                g_theme->Presented[i] = theme.Colors[i];
            }
        }

        const RegisteredTheme* FindRegisteredEntry(const SChar* id)
        {
            if (!id || id[0] == u'\0') return nullptr;
            for (u32 i = 0; i < g_theme->RegisteredCount; i++)
            {
                if (SStr_Compare(g_theme->Registered[i].Id, id) == 0)
                {
                    return &g_theme->Registered[i];
                }
            }
            return nullptr;
        }

        RegisteredTheme* AddRegisteredTheme(const SChar* id, const Definition* data)
        {
            if (!id || id[0] == u'\0' || !data)
            {
                Log::Error(S("Theme: app theme registration requires an ID and UI::Theme::Definition"));
                return nullptr;
            }

            if (SStr_Length(id) >= IdCapacity)
            {
                Log::Error(S("Theme: app theme ID '%s' exceeds %u characters"), id, IdCapacity - 1);
                return nullptr;
            }

            if (SStr_Compare(id, S("System")) == 0)
            {
                Log::Error(S("Theme: 'System' is reserved and cannot be registered"));
                return nullptr;
            }

            if (data->Name[0] == u'\0')
            {
                Log::Error(S("Theme: app theme '%s' requires a display name"), id);
                return nullptr;
            }

            if (data->Appearance != Appearance::Dark && data->Appearance != Appearance::Light)
            {
                Log::Error(S("Theme: app theme '%s' has an invalid appearance"), id);
                return nullptr;
            }

            if (data->FontSize == 0)
            {
                Log::Error(S("Theme: app theme '%s' requires a font size"), id);
                return nullptr;
            }

            if (data->Colors[(u8)ColorToken::Hover].A == 255 || data->Colors[(u8)ColorToken::Pressed].A == 255)
            {
                Log::Error(S("Theme: app theme '%s' must use translucent alpha (< 255) for Hover and Pressed overlays"), id);
                return nullptr;
            }

            if (FindRegisteredEntry(id))
            {
                Log::Error(S("Theme: duplicate app theme ID '%s'"), id);
                return nullptr;
            }

            if (g_theme->RegisteredCount >= g_theme->RegisteredCapacity)
            {
                Log::Error(S("Theme: registration capacity reached while adding '%s'"), id);
                return nullptr;
            }

            RegisteredTheme* entry = &g_theme->Registered[g_theme->RegisteredCount++];
            SStr_Copy(entry->Id, id);
            entry->Value = *data;
            return entry;
        }

        void AddStandardTheme(const SChar* id, const Definition* overrideTheme, const Definition& builtIn)
        {
            if (overrideTheme && AddRegisteredTheme(id, overrideTheme)) return;
            if (RegisteredTheme* entry = AddRegisteredTheme(id, &builtIn)) entry->Value.FollowsAccent = true;
        }

        const Definition* ValidateOverride(const Definition* overrideTheme, Appearance expected, const SChar* slot)
        {
            if (!overrideTheme) return nullptr;

            if (overrideTheme->Appearance != expected)
            {
                Log::Error(S("Theme: %s override has the wrong appearance; using the LoopUI built-in"), slot);
                return nullptr;
            }
            return overrideTheme;
        }
    }

    Internal::State* Internal::Create(SArena* permanentArena, const AppCatalog& appThemes)
    {
        State* theme = SArena_Push<State>(permanentArena);
        Bind(theme);

        constexpr u32 builtInCount = 2;
        g_theme->RegisteredCapacity = builtInCount + appThemes.AdditionalThemeCount;
        g_theme->Registered = SArena_PushArray<RegisteredTheme>(permanentArena, g_theme->RegisteredCapacity);

        AddStandardTheme(S("Dark"), ValidateOverride(appThemes.DarkOverride, Appearance::Dark, S("Dark")), c_darkTheme);
        AddStandardTheme(S("Light"), ValidateOverride(appThemes.LightOverride, Appearance::Light, S("Light")), c_lightTheme);

        if (appThemes.AdditionalThemeCount > 0 && !appThemes.AdditionalThemes)
        {
            Log::Error(S("Theme: AdditionalThemeCount requires an AdditionalThemes array"));
        }

        for (u32 i = 0; appThemes.AdditionalThemes && i < appThemes.AdditionalThemeCount; i++)
        {
            const App& appTheme = appThemes.AdditionalThemes[i];
            AddRegisteredTheme(appTheme.Id, appTheme.Value);
        }

        theme->Active = c_darkTheme;
        theme->Active.FollowsAccent = true;
        CopyPresentedColorsFrom(theme->Active);
        return theme;
    }

    void Internal::Bind(State* theme) { g_theme = theme; }

    namespace
    {
        void Present(const Definition& theme)
        {
            bool shouldAnimate = g_theme->HasResolvedInitialTheme;
            g_theme->Active = theme;

            if (!shouldAnimate)
            {
                CopyPresentedColorsFrom(g_theme->Active);
                Snap(&g_theme->Transition, 1.0f);
                g_theme->HasResolvedInitialTheme = true;
            }
            else
            {
                bool hasColorChange = false;
                for (u8 i = 0; i < (u8)ColorToken::Count; i++)
                {
                    g_theme->TransitionStart[i] = g_theme->Presented[i];
                    if (g_theme->Presented[i] != theme.Colors[i]) hasColorChange = true;
                }

                if (hasColorChange) AnimateFrom(&g_theme->Transition, 0.0f, 1.0f, Motion::Expand);
                else Snap(&g_theme->Transition, 1.0f);
                UI::RequestNextFrame(UI::FrameReason::Animation);

                if (g_theme->Transition.Finished)
                {
                    CopyPresentedColorsFrom(g_theme->Active);
                }
            }
        }

        void Activate(const Definition& theme)
        {
            Definition active = theme;
            if (theme.FollowsAccent)
            {
                ApplyAccent(&active, g_theme->CustomAccent
                    ? CustomAccentColors(active.Appearance, *g_theme->CustomAccent)
                    : PresetAccent(active.Appearance, g_theme->Accent));
            }
            if (g_theme->FontFamilyOverride[0] != u'\0') SStr_Copy(active.FontFamily, g_theme->FontFamilyOverride);
            if (g_theme->FontSizeOverride > 0) active.FontSize = g_theme->FontSizeOverride;
            Present(active);
        }
    }

    void Internal::SetAccent(Accent accent, Opt<Color> custom)
    {
        g_theme->Accent = accent < Accent::Count ? accent : DefaultAccent;
        g_theme->CustomAccent = custom;
    }

    void Internal::SetTypography(const SChar* fontFamily, u32 fontSize)
    {
        if (fontFamily && SStr_Length(fontFamily) < MAX_FONT_FAMILY_NAME) SStr_Copy(g_theme->FontFamilyOverride, fontFamily);
        else g_theme->FontFamilyOverride[0] = u'\0';
        g_theme->FontSizeOverride = fontSize;
    }

    void Internal::SetRoundedCorners(bool enabled)
    {
        if (g_theme) g_theme->UseRoundedCorners = enabled;
    }

    bool Internal::IsAccentApplied() { return g_theme->Active.FollowsAccent; }

    bool Internal::IsActiveDark() { return g_theme->Active.Appearance == Appearance::Dark; }

    const SChar* AccentName(Accent accent) { return accent < Accent::Count ? c_accentNames[(u8)accent] : S(""); }

    bool AccentFromName(const SChar* name, Accent* accent)
    {
        for (u8 i = 0; name && i < (u8)Accent::Count; i++)
        {
            if (SStr_Compare(name, c_accentNames[i]) != 0) continue;
            *accent = (Accent)i;
            return true;
        }
        return false;
    }

    bool Internal::SetRegistered(const SChar* id)
    {
        const RegisteredTheme* entry = FindRegisteredEntry(id);
        if (!entry) return false;
        Activate(entry->Value);
        return true;
    }

    u32 GetRegisteredCount() { return g_theme->RegisteredCount; }

    const SChar* GetRegisteredId(u32 index)
    {
        if (index >= g_theme->RegisteredCount) return nullptr;
        return g_theme->Registered[index].Id;
    }

    const Definition* GetRegisteredDefinition(u32 index)
    {
        if (index >= g_theme->RegisteredCount) return nullptr;
        return &g_theme->Registered[index].Value;
    }

    const Definition* FindRegistered(const SChar* id)
    {
        const RegisteredTheme* entry = FindRegisteredEntry(id);
        return entry ? &entry->Value : nullptr;
    }

    void Internal::UpdateTransitions()
    {
        if (g_theme->Transition.Finished) return;

        const f32 t = Animate(&g_theme->Transition, 1.0f, Motion::Expand);
        for (u8 i = 0; i < (u8)ColorToken::Count; i++)
        {
            g_theme->Presented[i] = Color::Lerp(g_theme->TransitionStart[i], g_theme->Active.Colors[i], t);
        }
    }

    Color GetColor(ColorToken token) { return g_theme->Presented[(u8)token]; }

    u32 FontSize() { return g_theme->Active.FontSize; }

    const SChar* FontFamily() { return g_theme->Active.FontFamily; }

    const SChar* MonoFontFamily() { return g_theme->Active.MonoFontFamily; }

    namespace
    {
        u16 ScaledRadius(u8 design)
        {
            if ((g_theme && !g_theme->UseRoundedCorners) || design == 0) return 0;
            const u16 scaled = Sp(design);
            return scaled ? scaled : 1;
        }
    }

    u16 ControlRadius() { return ScaledRadius(g_theme->Active.Radii.Control); }

    u16 PanelRadius() { return ScaledRadius(g_theme->Active.Radii.Panel); }

    u16 SurfaceRadius() { return ScaledRadius(g_theme->Active.Radii.Surface); }

    const ElevationShadow& Shadow(Elevation elevation) { return g_theme->Active.Shadows[(u8)elevation]; }

    const Renderer::MaterialStyle& FrostMaterial() { return g_theme->Active.FrostMaterial; }

    f32 MaxOverlayOpacity() { return g_theme->Active.FrostMaterial.MaxOverlayOpacity; }

    const Definition& GetBuiltInDark() { return c_darkTheme; }
    const Definition& GetBuiltInLight() { return c_lightTheme; }

    Color TextOn(Color fill)
    {
        if (fill.A != 255) return GetColor(ColorToken::Text);
        const Color black = Color(0, 0, 0, 255);
        const Color white = Color(255, 255, 255, 255);
        return ContrastRatio(black, fill) > ContrastRatio(white, fill) ? black : white;
    }

    AccentSwatch GetAccentSwatch(Accent accent)
    {
        if ((u8)accent >= (u8)Accent::Count) accent = Accent::Neutral;
        const AccentColors& colors = PresetAccent(g_theme->Active.Appearance, accent);
        return { colors.Accent, colors.Foreground };
    }

}