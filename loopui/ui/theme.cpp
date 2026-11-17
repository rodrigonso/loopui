#include "loopui/pch.h"
#include "loopui/platform/text/text.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/settings.h"
#include "loopui/ui/theme.h"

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

        // Tuned by hand per appearance rather than derived, so each accent reads as the same hue
        // in both modes, keeps 4.5:1 text on its fill and 3:1 against the window. Neutral is
        // near black in light mode and near white in dark mode.
        constexpr AccentColors c_darkAccents[(u8)Accent::Count] = {
            { Color(0xececee), Color(255, 255, 255, 22), Color(0x18181b) }, // Neutral
            { Color(0x2563eb), Color(37, 99, 235, 46), Color(0xffffff) },   // Blue
            { Color(0x7c3aed), Color(124, 58, 237, 46), Color(0xffffff) },  // Violet
            { Color(0x22c55e), Color(34, 197, 94, 40), Color(0x05210f) },   // Green
            { Color(0xf59e0b), Color(245, 158, 11, 40), Color(0x1f1300) },  // Amber
            { Color(0xf97316), Color(249, 115, 22, 40), Color(0x1f0d00) },  // Orange
            { Color(0xf26b5b), Color(242, 107, 91, 40), Color(0x230805) },  // Coral
            { Color(0xe11d48), Color(225, 29, 72, 46), Color(0xffffff) },   // Rose
        };
        constexpr AccentColors c_lightAccents[(u8)Accent::Count] = {
            { Color(0x18181b), Color(0, 0, 0, 14), Color(0xffffff) },      // Neutral
            { Color(0x2563eb), Color(37, 99, 235, 30), Color(0xffffff) },  // Blue
            { Color(0x7c3aed), Color(124, 58, 237, 30), Color(0xffffff) }, // Violet
            { Color(0x15803d), Color(21, 128, 61, 30), Color(0xffffff) },  // Green
            { Color(0xb45309), Color(180, 83, 9, 30), Color(0xffffff) },   // Amber
            { Color(0xc2410c), Color(194, 65, 12, 30), Color(0xffffff) },  // Orange
            { Color(0xd1432f), Color(209, 67, 47, 30), Color(0xffffff) },  // Coral
            { Color(0xe11d48), Color(225, 29, 72, 30), Color(0xffffff) },  // Rose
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

        // WCAG contrast, the measure the presets were tuned against.
        f32 ContrastRatio(Color a, Color b)
        {
            const f32 la = 0.2126f * LinearChannel(a.R) + 0.7152f * LinearChannel(a.G) + 0.0722f * LinearChannel(a.B);
            const f32 lb = 0.2126f * LinearChannel(b.R) + 0.7152f * LinearChannel(b.G) + 0.0722f * LinearChannel(b.B);
            return la > lb ? (la + 0.05f) / (lb + 0.05f) : (lb + 0.05f) / (la + 0.05f);
        }

        // Derived the way the presets were tuned: the subtle fill is the accent at low opacity, and
        // the foreground is a deep shade of the accent wherever that reads better than white.
        AccentColors CustomAccentColors(Appearance appearance, Color color)
        {
            const Color shade = color.Darken(0.125f);
            const Color white = Color(0xffffff);
            const Color foreground = ContrastRatio(shade, color) > ContrastRatio(white, color) ? shade : white;
            return { color, Color(color.R, color.G, color.B, appearance == Appearance::Dark ? 40 : 30), foreground };
        }

        void ApplyAccent(Definition* theme, const AccentColors& colors)
        {
            theme->Colors[(u8)ColorToken::Accent] = colors.Accent;
            theme->Colors[(u8)ColorToken::AccentSubtle] = colors.Subtle;
            theme->Colors[(u8)ColorToken::AccentForeground] = colors.Foreground;
            theme->Colors[(u8)ColorToken::FocusRing] = colors.Accent;
        }

        // Dark mode builds depth from lightness: the window is darkest and each layer above it
        // one step lighter. Floating layers add a hairline and a close shadow, not a haze.
        Definition MakeDarkTheme()
        {
            Definition t = {};
            SStr_Copy(t.Name, S("Dark"));
            t.Appearance = Appearance::Dark;

            t.Colors[(u8)ColorToken::Background] = Color(0x0f0f11);
            t.Colors[(u8)ColorToken::Surface] = Color(0x161618);
            t.Colors[(u8)ColorToken::SurfaceRaised] = Color(0x1d1d21);
            t.Colors[(u8)ColorToken::SurfaceMuted] = Color(255, 255, 255, 14);
            t.Colors[(u8)ColorToken::Text] = Color(0xececee);
            t.Colors[(u8)ColorToken::TextSecondary] = Color(0xa9a9b0);
            t.Colors[(u8)ColorToken::TextMuted] = Color(0x7c7c84);
            t.Colors[(u8)ColorToken::Border] = Color(255, 255, 255, 28);
            t.Colors[(u8)ColorToken::BorderSubtle] = Color(255, 255, 255, 16);
            t.Colors[(u8)ColorToken::BorderStrong] = Color(255, 255, 255, 90);
            t.Colors[(u8)ColorToken::Success] = Color(0x4ade80);
            t.Colors[(u8)ColorToken::Warning] = Color(0xfbbf24);
            t.Colors[(u8)ColorToken::Danger] = Color(0xf87171);
            t.Colors[(u8)ColorToken::Info] = Color(0x60a5fa);
            t.Colors[(u8)ColorToken::Hover] = Color(255, 255, 255, 12);
            t.Colors[(u8)ColorToken::Pressed] = Color(255, 255, 255, 18);
            t.Colors[(u8)ColorToken::Selection] = Color(255, 255, 255, 24);
            t.Colors[(u8)ColorToken::Scrim] = Color(0, 0, 0, 140);
            t.Colors[(u8)ColorToken::ControlTrack] = Color(255, 255, 255, 40);
            t.Colors[(u8)ColorToken::ControlThumb] = Color(0xa9a9b0);
            ApplyAccent(&t, PresetAccent(t.Appearance, DefaultAccent));

            t.FontSize = 14;
            SStr_Copy(t.FontFamily, Text::Typography::SystemUIFamilyToken);
            SStr_Copy(t.MonoFontFamily, Text::Typography::MonospaceFamilyToken);
            t.Shadows[(u8)Elevation::Raised] = { Color(0, 0, 0, 56), 8.0f, 0.0f, 2.0f, 0.0f };
            t.Shadows[(u8)Elevation::Floating] = { Color(0, 0, 0, 64), 16.0f, 0.0f, 4.0f, -2.0f };
            // WinUI's acrylic recipe, but clearer than its in-app values (luminosity 0.96, blur 30),
            // which keep too little of the backdrop to show over a dark interface.
            t.FrostMaterial = { .TintColor = Color(0x2c2c30), .TintOpacity = 0.15f, .LuminosityOpacity = 0.5f, .BlurSigma = 20.0f };
            return t;
        }

        Definition MakeLightTheme()
        {
            Definition t = {};
            SStr_Copy(t.Name, S("Light"));
            t.Appearance = Appearance::Light;

            t.Colors[(u8)ColorToken::Background] = Color(0xf6f6f7);
            t.Colors[(u8)ColorToken::Surface] = Color(0xffffff);
            t.Colors[(u8)ColorToken::SurfaceRaised] = Color(0xffffff);
            t.Colors[(u8)ColorToken::SurfaceMuted] = Color(0, 0, 0, 10);
            t.Colors[(u8)ColorToken::Text] = Color(0x18181b);
            t.Colors[(u8)ColorToken::TextSecondary] = Color(0x52525b);
            t.Colors[(u8)ColorToken::TextMuted] = Color(0x71717a);
            t.Colors[(u8)ColorToken::Border] = Color(0, 0, 0, 28);
            t.Colors[(u8)ColorToken::BorderSubtle] = Color(0, 0, 0, 16);
            t.Colors[(u8)ColorToken::BorderStrong] = Color(0, 0, 0, 112);
            t.Colors[(u8)ColorToken::Success] = Color(0x15803d);
            t.Colors[(u8)ColorToken::Warning] = Color(0xb45309);
            t.Colors[(u8)ColorToken::Danger] = Color(0xdc2626);
            t.Colors[(u8)ColorToken::Info] = Color(0x2563eb);
            t.Colors[(u8)ColorToken::Hover] = Color(0, 0, 0, 9);
            t.Colors[(u8)ColorToken::Pressed] = Color(0, 0, 0, 14);
            t.Colors[(u8)ColorToken::Selection] = Color(0, 0, 0, 16);
            t.Colors[(u8)ColorToken::Scrim] = Color(0, 0, 0, 82);
            t.Colors[(u8)ColorToken::ControlTrack] = Color(0, 0, 0, 36);
            t.Colors[(u8)ColorToken::ControlThumb] = Color(0x71717a);
            ApplyAccent(&t, PresetAccent(t.Appearance, DefaultAccent));

            t.FontSize = 14;
            SStr_Copy(t.FontFamily, Text::Typography::SystemUIFamilyToken);
            SStr_Copy(t.MonoFontFamily, Text::Typography::MonospaceFamilyToken);
            t.Shadows[(u8)Elevation::Raised] = { Color(0, 0, 0, 16), 6.0f, 0.0f, 2.0f, 0.0f };
            t.Shadows[(u8)Elevation::Floating] = { Color(0, 0, 0, 24), 16.0f, 0.0f, 4.0f, -4.0f };
            // As the dark theme's: clearer than WinUI's in-app acrylic (luminosity 0.85, blur 30).
            t.FrostMaterial = { .TintColor = Color(0xffffff), .TintOpacity = 0.0f, .LuminosityOpacity = 0.5f, .BlurSigma = 20.0f };
            return t;
        }

        const Definition c_darkTheme = MakeDarkTheme();
        const Definition c_lightTheme = MakeLightTheme();

        struct RegisteredTheme
        {
            SChar Id[IdCapacity];
            Definition Value;
            // The built-in Dark or Light, which the accent setting colours.
            bool Accented;
        };
    } // namespace

    struct Internal::State
    {
        Definition Active = {};
        // Whether Active is a built-in the accent colours, and the uncoloured definition it is.
        bool ActiveAccented = false;
        Definition ActiveBase = {};
        Accent Accent = DefaultAccent;
        // Replaces the preset while set.
        Opt<Color> CustomAccent = {};
        RegisteredTheme* Registered = nullptr;
        u32 RegisteredCount = 0;
        u32 RegisteredCapacity = 0;
        Color Presented[(u8)ColorToken::Count] = {};
        Color TransitionStart[(u8)ColorToken::Count] = {};
        f32 TransitionElapsedMs = 0.0f;
        f32 TransitionDurationMs = 0.0f;
        bool ColorTransitionActive = false;
        bool HasResolvedInitialTheme = false;
        SChar FontFamilyOverride[MAX_FONT_FAMILY_NAME] = {};
        u32 FontSizeOverride = 0;
    };

    namespace
    {
        Internal::State* g_theme = nullptr;

        f32 ApplyEaseOut(f32 t)
        {
            if (t <= 0.0f) return 0.0f;
            if (t >= 1.0f) return 1.0f;
            return t * (2.0f - t);
        }

        bool SameColor(Color a, Color b) { return a.R == b.R && a.G == b.G && a.B == b.B && a.A == b.A; }

        void CopyPresentedColorsFrom(const Definition& theme)
        {
            for (u8 i = 0; i < (u8)ColorToken::Count; i++)
            {
                g_theme->Presented[i] = theme.Colors[i];
            }
        }

        void ApplyTypographyOverride()
        {
            if (g_theme->FontFamilyOverride[0] != u'\0')
            {
                SStr_Copy(g_theme->Active.FontFamily, g_theme->FontFamilyOverride);
            }

            if (g_theme->FontSizeOverride > 0)
            {
                g_theme->Active.FontSize = g_theme->FontSizeOverride;
            }
        }

        const Definition& GetBuiltInTheme(BuiltIn theme) { return theme == BuiltIn::Light ? c_lightTheme : c_darkTheme; }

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

        bool AddRegisteredTheme(const SChar* id, const Definition* data, bool accented = false)
        {
            if (!id || id[0] == u'\0' || !data)
            {
                Log::Error(S("Theme: app theme registration requires an ID and UI::Theme::Definition"));
                return false;
            }

            if (SStr_Length(id) >= IdCapacity)
            {
                Log::Error(S("Theme: app theme ID '%s' exceeds %u characters"), id, IdCapacity - 1);
                return false;
            }

            if (SStr_Compare(id, S("System")) == 0)
            {
                Log::Error(S("Theme: 'System' is reserved and cannot be registered"));
                return false;
            }

            if (data->Name[0] == u'\0')
            {
                Log::Error(S("Theme: app theme '%s' requires a display name"), id);
                return false;
            }

            if (data->Appearance != Appearance::Dark && data->Appearance != Appearance::Light)
            {
                Log::Error(S("Theme: app theme '%s' has an invalid appearance"), id);
                return false;
            }

            if (FindRegisteredEntry(id))
            {
                Log::Error(S("Theme: duplicate app theme ID '%s'"), id);
                return false;
            }

            if (g_theme->RegisteredCount >= g_theme->RegisteredCapacity)
            {
                Log::Error(S("Theme: registration capacity reached while adding '%s'"), id);
                return false;
            }

            RegisteredTheme* entry = &g_theme->Registered[g_theme->RegisteredCount++];
            SStr_Copy(entry->Id, id);
            entry->Value = *data;
            entry->Accented = accented;
            return true;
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
    } // namespace

    Internal::State* Internal::Create(SArena* permanentArena, const AppCatalog& appThemes)
    {
        State* theme = SArena_PushAndZeroStruct(permanentArena, State);
        *theme = {};
        Bind(theme);

        constexpr u32 builtInCount = 2;
        g_theme->RegisteredCapacity = builtInCount + appThemes.AdditionalThemeCount;
        size_t registeredBytes = sizeof(RegisteredTheme) * g_theme->RegisteredCapacity;
        g_theme->Registered =
            (RegisteredTheme*)memset(SArena_Alloc(permanentArena, registeredBytes, alignof(RegisteredTheme)), 0, registeredBytes);

        const Definition* darkTheme = ValidateOverride(appThemes.DarkOverride, Appearance::Dark, S("Dark"));
        const Definition* lightTheme = ValidateOverride(appThemes.LightOverride, Appearance::Light, S("Light"));
        // An app's override of Dark or Light is taken as authored; the built-ins take the accent.
        if (!darkTheme || !AddRegisteredTheme(S("Dark"), darkTheme)) AddRegisteredTheme(S("Dark"), &c_darkTheme, true);
        if (!lightTheme || !AddRegisteredTheme(S("Light"), lightTheme)) AddRegisteredTheme(S("Light"), &c_lightTheme, true);

        if (appThemes.AdditionalThemeCount > 0 && !appThemes.AdditionalThemes)
        {
            Log::Error(S("Theme: AdditionalThemeCount requires an AdditionalThemes array"));
        }

        for (u32 i = 0; appThemes.AdditionalThemes && i < appThemes.AdditionalThemeCount; i++)
        {
            const App& theme = appThemes.AdditionalThemes[i];
            AddRegisteredTheme(theme.Id, theme.Value);
        }

        theme->Active = c_darkTheme;
        theme->ActiveBase = c_darkTheme;
        theme->ActiveAccented = true;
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
            ApplyTypographyOverride();

            if (!shouldAnimate)
            {
                CopyPresentedColorsFrom(g_theme->Active);
                g_theme->TransitionElapsedMs = 0.0f;
                g_theme->TransitionDurationMs = 0.0f;
                g_theme->ColorTransitionActive = false;
                g_theme->HasResolvedInitialTheme = true;
            }
            else
            {
                bool hasColorChange = false;
                for (u8 i = 0; i < (u8)ColorToken::Count; i++)
                {
                    g_theme->TransitionStart[i] = g_theme->Presented[i];
                    if (!SameColor(g_theme->Presented[i], theme.Colors[i]))
                    {
                        hasColorChange = true;
                    }
                }

                g_theme->TransitionElapsedMs = 0.0f;
                g_theme->TransitionDurationMs = Motion::Duration(Motion::Expand);
                g_theme->ColorTransitionActive = hasColorChange && g_theme->TransitionDurationMs > 0.0f;
                Runtime::RequestNextFrame(Runtime::FrameReason::Animation);

                if (!g_theme->ColorTransitionActive)
                {
                    CopyPresentedColorsFrom(g_theme->Active);
                }
            }
        }

        void Activate(const Definition& theme, bool accented)
        {
            g_theme->ActiveBase = theme;
            g_theme->ActiveAccented = accented;
            Definition active = theme;
            if (accented)
            {
                ApplyAccent(&active, g_theme->CustomAccent
                    ? CustomAccentColors(active.Appearance, *g_theme->CustomAccent)
                    : PresetAccent(active.Appearance, g_theme->Accent));
            }
            Present(active);
        }
    }

    void SetBuiltIn(BuiltIn theme) { Activate(GetBuiltInTheme(theme), true); }

    void SetActive(const Definition& theme) { Activate(theme, false); }

    void SetAccent(Accent accent)
    {
        if (accent >= Accent::Count || (accent == g_theme->Accent && !g_theme->CustomAccent)) return;
        g_theme->Accent = accent;
        g_theme->CustomAccent = {};
        if (g_theme->ActiveAccented) Activate(g_theme->ActiveBase, true);
    }

    Accent GetAccent() { return g_theme->Accent; }

    void SetCustomAccent(Color color)
    {
        color.A = 255;
        if (g_theme->CustomAccent && *g_theme->CustomAccent == color) return;
        g_theme->CustomAccent = color;
        if (g_theme->ActiveAccented) Activate(g_theme->ActiveBase, true);
    }

    Opt<Color> GetCustomAccent() { return g_theme->CustomAccent; }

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

    bool SetRegistered(const SChar* id)
    {
        const RegisteredTheme* entry = FindRegisteredEntry(id);
        if (!entry) return false;
        Activate(entry->Value, entry->Accented);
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

    bool IsActiveDark() { return g_theme->Active.Appearance == Appearance::Dark; }

    void SetTypographyOverride(const SChar* fontFamily, u32 fontSize)
    {
        if (fontFamily && fontFamily[0] != u'\0')
        {
            SStr_Copy(g_theme->FontFamilyOverride, fontFamily);
        }
        else
        {
            g_theme->FontFamilyOverride[0] = u'\0';
        }

        g_theme->FontSizeOverride = fontSize;
        ApplyTypographyOverride();
        Runtime::RequestNextFrame(Runtime::FrameReason::Window);
    }

    void UpdateTransitions(f32 deltaMs)
    {
        if (!g_theme->ColorTransitionActive) return;

        g_theme->TransitionElapsedMs += deltaMs;
        if (g_theme->TransitionElapsedMs >= g_theme->TransitionDurationMs)
        {
            CopyPresentedColorsFrom(g_theme->Active);
            g_theme->TransitionElapsedMs = g_theme->TransitionDurationMs;
            g_theme->ColorTransitionActive = false;
            return;
        }

        f32 t = ApplyEaseOut(g_theme->TransitionElapsedMs / g_theme->TransitionDurationMs);
        for (u8 i = 0; i < (u8)ColorToken::Count; i++)
        {
            g_theme->Presented[i] = Color::Lerp(g_theme->TransitionStart[i], g_theme->Active.Colors[i], t);
        }
        Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
    }

    Color GetColor(ColorToken token) { return g_theme->Presented[(u8)token]; }

    u32 FontSize() { return g_theme->Active.FontSize; }

    const SChar* FontFamily() { return g_theme->Active.FontFamily; }

    const SChar* MonoFontFamily() { return g_theme->Active.MonoFontFamily; }

    bool UseRoundedCorners() { return g_theme->Active.UseRoundedCorners.Or(UI::Settings::IsRoundedCornersEnabled()); }

    namespace
    {
        // Authored radii are design pixels like every other metric, so they go through Sp and
        // grow with a larger font.
        u16 ScaledRadius(u8 design)
        {
            if (!UseRoundedCorners() || design == 0) return 0;
            const u16 scaled = Sp(design);
            return scaled ? scaled : 1; // a rounded theme never resolves to a square corner
        }
    }

    u16 ControlRadius() { return ScaledRadius(g_theme->Active.Radii.Control); }

    u16 PanelRadius() { return ScaledRadius(g_theme->Active.Radii.Panel); }

    u16 SurfaceRadius() { return ScaledRadius(g_theme->Active.Radii.Surface); }

    const Renderer::ShadowStyle& Shadow(Elevation elevation) { return g_theme->Active.Shadows[(u8)elevation]; }

    const Renderer::MaterialStyle& FrostMaterial() { return g_theme->Active.FrostMaterial; }

    f32 MaxOverlayOpacity() { return g_theme->Active.FrostMaterial.MaxOverlayOpacity; }

    const Definition& GetBuiltInDark() { return c_darkTheme; }
    const Definition& GetBuiltInLight() { return c_lightTheme; }

    Color TextOn(Color fill)
    {
        return fill.A == 255 ? fill.Luminance() > 149 ? Color(0, 0, 0, 255) : Color(255, 255, 255, 255) : GetColor(ColorToken::Text);
    }

    AccentSwatch GetAccentSwatch(Accent accent)
    {
        if ((u8)accent >= (u8)Accent::Count) accent = Accent::Neutral;
        const AccentColors& colors = PresetAccent(g_theme->Active.Appearance, accent);
        return { colors.Accent, colors.Foreground };
    }

} // namespace UI::Theme