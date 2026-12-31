#include "loopui/pch.h"
#include "loopui/core/types/sarray.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/frame.h"
#include "loopui/ui/theme_internal.h"
#include <float.h>
#include <initializer_list>

namespace UI::Theme
{
    namespace
    {
        struct AccentColors
        {
            Color Accent;
            Color Subtle;
            Color Foreground;
            Opt<Color> Ring = {};
        };

        constexpr AccentColors c_darkAccents[(u8)Accent::Count] = {
            { Color(0xececf0), Color(255, 255, 255, 20), Color(0x111114), Color(0x868690) },
            { Color(0x3b6fd8), Color(59, 111, 216, 42), Color(0xffffff) },
            { Color(0x525eb3), Color(82, 94, 179, 44), Color(0xffffff) },
            { Color(0x6958b8), Color(105, 88, 184, 44), Color(0xffffff) },
            { Color(0x349e72), Color(52, 158, 114, 38), Color(0xffffff) },
            { Color(0xc78c32), Color(199, 140, 50, 38), Color(0x1a1102) },
            { Color(0xd96b27), Color(217, 107, 39, 38), Color(0x1c0c02) },
            { Color(0xd45b52), Color(212, 91, 82, 38), Color(0xffffff) },
            { Color(0xc23656), Color(194, 54, 86, 42), Color(0xffffff) },
        };
        constexpr AccentColors c_lightAccents[(u8)Accent::Count] = {
            { Color(0x1c1c21), Color(0, 0, 0, 15), Color(0xffffff), Color(0x6e6e78) },
            { Color(0x2563eb), Color(37, 99, 235, 26), Color(0xffffff) },
            { Color(0x4752a8), Color(71, 82, 168, 26), Color(0xffffff) },
            { Color(0x5b49ab), Color(91, 73, 171, 26), Color(0xffffff) },
            { Color(0x267352), Color(38, 115, 82, 26), Color(0xffffff) },
            { Color(0x9e6216), Color(158, 98, 22, 26), Color(0xffffff) },
            { Color(0xb54716), Color(181, 71, 22, 26), Color(0xffffff) },
            { Color(0xbd3e34), Color(189, 62, 52, 26), Color(0xffffff) },
            { Color(0xb8284b), Color(184, 40, 75, 26), Color(0xffffff) },
        };
        constexpr const SChar* c_accentNames[(u8)Accent::Count] = {
            S("Neutral"), S("Blue"), S("Indigo"), S("Violet"), S("Green"), S("Amber"), S("Orange"), S("Coral"), S("Rose"),
        };

        const AccentColors& PresetAccent(Appearance appearance, Accent accent)
        {
            return (appearance == Appearance::Dark ? c_darkAccents : c_lightAccents)[(u8)accent];
        }

        constexpr Color c_white(255, 255, 255, 255);
        constexpr Color c_black(0, 0, 0, 255);

        struct SrgbLinearLut
        {
            f32 Values[256];
            SrgbLinearLut()
            {
                for (u32 i = 0; i < 256; i++)
                {
                    const f32 c = i / 255.0f;
                    Values[i] = c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
                }
            }
        };

        const SrgbLinearLut c_srgbLinearLut;

        S_FORCEINLINE f32 LinearChannel(u8 value) { return c_srgbLinearLut.Values[value]; }

        bool IsRaisedSurface(const Color* p, Color fill)
        {
            return fill == p[(u8)ColorToken::SurfaceRaised] || fill == p[(u8)ColorToken::SurfaceControl];
        }

        bool IsNeutralSurface(const Color* p, Color fill)
        {
            return fill == p[(u8)ColorToken::Background] || fill == p[(u8)ColorToken::SurfaceSunken]
                   || fill == p[(u8)ColorToken::Surface] || fill == p[(u8)ColorToken::SurfaceSubtle];
        }

        f32 Luminance(Color c)
        {
            return 0.2126f * LinearChannel(c.R) + 0.7152f * LinearChannel(c.G) + 0.0722f * LinearChannel(c.B);
        }

        f32 ContrastRatio(f32 la, f32 lb)
        {
            return la > lb ? (la + 0.05f) / (lb + 0.05f) : (lb + 0.05f) / (la + 0.05f);
        }

        f32 ContrastRatio(Color a, Color b) { return ContrastRatio(Luminance(a), Luminance(b)); }

        AccentColors CustomAccentColors(Appearance appearance, Color color)
        {
            const Color shade = color.Darken(0.125f);
            const Color foreground = ContrastRatio(shade, color) > ContrastRatio(c_white, color) ? shade : c_white;
            return { color, Color(color.R, color.G, color.B, appearance == Appearance::Dark ? 40 : 30), foreground };
        }

        f32 LowestSurfaceContrast(const Color* p, Color color)
        {
            const f32 luminance = Luminance(color);
            f32 lowest = FLT_MAX;
            for (ColorToken surface : { ColorToken::Background, ColorToken::Surface, ColorToken::SurfaceRaised })
            {
                const Color base = p[(u8)surface];
                lowest = LoopUI::Min(lowest, ContrastRatio(luminance, Luminance(base)));
                for (ColorToken token : { ColorToken::SurfaceSubtle, ColorToken::SurfaceSunken })
                {
                    const Color fill = p[(u8)token];
                    const Color blended = Color::Lerp(base, Color(fill.R, fill.G, fill.B, base.A), fill.A / 255.0f);
                    lowest = LoopUI::Min(lowest, ContrastRatio(luminance, Luminance(blended)));
                }
            }
            return lowest;
        }

        Color WithSurfaceContrast(const Color* p, Color color, f32 ratio)
        {
            const Color background = p[(u8)ColorToken::Background];
            const Color black = Color(0, 0, 0, color.A);
            const Color white = Color(255, 255, 255, color.A);
            const Color target = ContrastRatio(white, background) > ContrastRatio(black, background) ? white : black;
            Color result = color;
            f32 best = LowestSurfaceContrast(p, color);
            for (u32 step = 1; step <= 20 && best < ratio; step++)
            {
                const Color candidate = Color::Lerp(color, target, step / 20.0f);
                const f32 contrast = LowestSurfaceContrast(p, candidate);
                if (contrast <= best) continue;
                result = candidate;
                best = contrast;
            }
            return result;
        }

        Color OverlayForContrast(Color base, Color tint, f32 ratio)
        {
            const f32 lb = Luminance(base);
            if (ContrastRatio(Luminance(tint), lb) < 1.03f) return {};
            f32 lo = 0.0f, hi = 1.0f;
            for (u32 i = 0; i < 8; i++)
            {
                const f32 mid = 0.5f * (lo + hi);
                if (ContrastRatio(Luminance(Color::Lerp(base, tint, mid)), lb) < ratio) lo = mid;
                else hi = mid;
            }
            return Color(tint.R, tint.G, tint.B, (u8)(hi * 255.0f + 0.5f));
        }

        void ApplyAccent(Definition* theme, const AccentColors& colors)
        {
            theme->Colors[(u8)ColorToken::Accent] = colors.Accent;
            theme->Colors[(u8)ColorToken::AccentSubtle] = colors.Subtle;
            theme->Colors[(u8)ColorToken::AccentForeground] = colors.Foreground;
            theme->Colors[(u8)ColorToken::FocusRing] = WithSurfaceContrast(theme->Colors, colors.Ring.Or(colors.Accent), 3.0f);
            theme->Colors[(u8)ColorToken::BorderFocus] = WithSurfaceContrast(theme->Colors, colors.Accent, 3.0f);
        }

        Definition MakeDarkTheme()
        {
            Definition t = {};
            SStr_Copy(t.Name, S("Dark"));
            t.Appearance = Appearance::Dark;

            t.Colors[(u8)ColorToken::Background] = Color(0x0e0e11);
            t.Colors[(u8)ColorToken::SurfaceSunken] = Color(0, 0, 0, 36);
            t.Colors[(u8)ColorToken::Surface] = Color(0x15151a);
            t.Colors[(u8)ColorToken::SurfaceSubtle] = Color(255, 255, 255, 14);
            t.Colors[(u8)ColorToken::SurfaceControl] = Color(255, 255, 255, 20);
            t.Colors[(u8)ColorToken::SurfaceRaised] = Color(0x1c1c23);
            t.Colors[(u8)ColorToken::Text] = Color(0xf3f3f6);
            t.Colors[(u8)ColorToken::TextSecondary] = Color(0x9a9aa6);
            t.Colors[(u8)ColorToken::TextMuted] = Color(0x6b6b78);
            t.Colors[(u8)ColorToken::BorderSubtle] = Color(255, 255, 255, 14);
            t.Colors[(u8)ColorToken::Border] = Color(255, 255, 255, 7);
            t.Colors[(u8)ColorToken::BorderHover] = Color(255, 255, 255, 16);
            t.Colors[(u8)ColorToken::BorderStrong] = Color(255, 255, 255, 72);
            t.Colors[(u8)ColorToken::BorderHighlight] = Color(255, 255, 255, 10);
            t.Colors[(u8)ColorToken::Success] = Color(0x349e72);
            t.Colors[(u8)ColorToken::SuccessSubtle] = Color(52, 158, 114, 30);
            t.Colors[(u8)ColorToken::Warning] = Color(0xc78c32);
            t.Colors[(u8)ColorToken::WarningSubtle] = Color(199, 140, 50, 30);
            t.Colors[(u8)ColorToken::Danger] = Color(0xb5333c);
            t.Colors[(u8)ColorToken::DangerSubtle] = Color(181, 51, 60, 34);
            t.Colors[(u8)ColorToken::Info] = Color(0x4f81bd);
            t.Colors[(u8)ColorToken::InfoSubtle] = Color(79, 129, 189, 30);
            t.Colors[(u8)ColorToken::Hover] = Color(255, 255, 255, 13);
            t.Colors[(u8)ColorToken::Pressed] = Color(255, 255, 255, 22);
            t.Colors[(u8)ColorToken::Selection] = Color(255, 255, 255, 24);
            t.Colors[(u8)ColorToken::Scrim] = Color(0, 0, 0, 112);
            t.Colors[(u8)ColorToken::ControlTrack] = Color(255, 255, 255, 36);
            t.Colors[(u8)ColorToken::ControlThumb] = Color(0xe4e4e8);
            ApplyAccent(&t, PresetAccent(t.Appearance, DefaultAccent));

            t.FontSize = 13;
            t.Shadows[(u8)Elevation::Control] = {
                .Key = { Color(0, 0, 0, 32), 2.0f, 0.0f, 1.0f, 0.0f },
            };
            t.Shadows[(u8)Elevation::Raised] = {
                .Key = { Color(0, 0, 0, 36), 3.0f, 0.0f, 1.0f, 0.0f },
                .Ambient = { Color(0, 0, 0, 48), 14.0f, 0.0f, 5.0f, -2.0f },
            };
            t.Shadows[(u8)Elevation::Floating] = {
                .Key = { Color(0, 0, 0, 46), 5.0f, 0.0f, 2.0f, 0.0f },
                .Ambient = { Color(0, 0, 0, 72), 26.0f, 0.0f, 10.0f, -4.0f },
            };
            return t;
        }

        Definition MakeLightTheme()
        {
            Definition t = {};
            SStr_Copy(t.Name, S("Light"));
            t.Appearance = Appearance::Light;

            t.Colors[(u8)ColorToken::Background] = Color(0xf6f6f8);
            t.Colors[(u8)ColorToken::SurfaceSunken] = Color(0, 0, 0, 11);
            t.Colors[(u8)ColorToken::Surface] = Color(0xffffff);
            t.Colors[(u8)ColorToken::SurfaceSubtle] = Color(0, 0, 0, 9);
            t.Colors[(u8)ColorToken::SurfaceControl] = Color(0xffffff);
            t.Colors[(u8)ColorToken::SurfaceRaised] = Color(0xffffff);
            t.Colors[(u8)ColorToken::Text] = Color(0x141417);
            t.Colors[(u8)ColorToken::TextSecondary] = Color(0x52525c);
            t.Colors[(u8)ColorToken::TextMuted] = Color(0x767684);
            t.Colors[(u8)ColorToken::BorderSubtle] = Color(0, 0, 0, 14);
            t.Colors[(u8)ColorToken::Border] = Color(0, 0, 0, 7);
            t.Colors[(u8)ColorToken::BorderHover] = Color(0, 0, 0, 18);
            t.Colors[(u8)ColorToken::BorderStrong] = Color(0, 0, 0, 84);
            t.Colors[(u8)ColorToken::BorderHighlight] = Color(255, 255, 255, 48);
            t.Colors[(u8)ColorToken::Success] = Color(0x267352);
            t.Colors[(u8)ColorToken::SuccessSubtle] = Color(38, 115, 82, 22);
            t.Colors[(u8)ColorToken::Warning] = Color(0x9e6216);
            t.Colors[(u8)ColorToken::WarningSubtle] = Color(158, 98, 22, 22);
            t.Colors[(u8)ColorToken::Danger] = Color(0xb52d36);
            t.Colors[(u8)ColorToken::DangerSubtle] = Color(181, 45, 54, 22);
            t.Colors[(u8)ColorToken::Info] = Color(0x3664a8);
            t.Colors[(u8)ColorToken::InfoSubtle] = Color(54, 100, 168, 22);
            t.Colors[(u8)ColorToken::Hover] = Color(0, 0, 0, 9);
            t.Colors[(u8)ColorToken::Pressed] = Color(0, 0, 0, 16);
            t.Colors[(u8)ColorToken::Selection] = Color(0, 0, 0, 16);
            t.Colors[(u8)ColorToken::Scrim] = Color(0, 0, 0, 56);
            t.Colors[(u8)ColorToken::ControlTrack] = Color(0, 0, 0, 42);
            t.Colors[(u8)ColorToken::ControlThumb] = Color(0xffffff);
            ApplyAccent(&t, PresetAccent(t.Appearance, DefaultAccent));

            t.FontSize = 13;
            t.Shadows[(u8)Elevation::Control] = {
                .Key = { Color(0, 0, 0, 5), 1.5f, 0.0f, 1.0f, 0.0f },
            };
            t.Shadows[(u8)Elevation::Raised] = {
                .Key = { Color(0, 0, 0, 6), 2.5f, 0.0f, 1.0f, 0.0f },
                .Ambient = { Color(0, 0, 0, 8), 12.0f, 0.0f, 4.0f, -2.0f },
            };
            t.Shadows[(u8)Elevation::Floating] = {
                .Key = { Color(0, 0, 0, 8), 3.0f, 0.0f, 1.5f, 0.0f },
                .Ambient = { Color(0, 0, 0, 14), 24.0f, 0.0f, 8.0f, -4.0f },
            };
            return t;
        }

        const Definition c_darkTheme = MakeDarkTheme();
        const Definition c_lightTheme = MakeLightTheme();

        struct Names
        {
            SArena* Arena = SArena_Create({ .Name = "theme names", .Reserve = 64ull << 20, .Flags = SArenaFlag::Untracked });
            SArray<const SChar*> Items = SArray_Make<const SChar*>(Arena);

            Names()
            {
                SArray_Push<const SChar*>(&Items, S("System"));
                SArray_Push<const SChar*>(&Items, S("Dark"));
                SArray_Push<const SChar*>(&Items, S("Light"));
            }

            ~Names() { SArena_Release(Arena); }
        };

        Names& NamePool()
        {
            static Names pool;
            return pool;
        }

        struct Entry
        {
            Id Key;
            Definition Value;
        };
    }

    Id IdOf(const SChar* name)
    {
        const u32 length = name ? SStr_Length(name) : 0;
        if (!length || length >= IdCapacity)
        {
            Log::Error(S("Theme: ID must contain 1 to %u characters"), IdCapacity - 1);
            return {};
        }
        Names& pool = NamePool();
        for (u32 i = 0; i < pool.Items.Count; ++i)
            if (SStr_Compare(pool.Items.Data[i], name) == 0) return { i + 1 };

        const SChar* copy = SArena_PushCopy(pool.Arena, name, length + 1);
        SArray_Push(&pool.Items, copy);
        return { pool.Items.Count };
    }

    const SChar* GetName(Id id)
    {
        const auto& names = NamePool().Items;
        return id && id.Value <= names.Count ? names.Data[id.Value - 1] : S("");
    }

    struct Internal::State
    {
        const Preferences* Prefs = nullptr;
        SArray<Entry> Entries = {};
        Definition Active = {};
        f32 Roundness = 1.0f;
        Color Presented[(u8)ColorToken::Count] = {};
        Color TransitionStart[(u8)ColorToken::Count] = {};
        Animation::Float Transition = {};
        bool Ready = false;
        bool InFrame = false;
        Opt<bool> PendingAnimation;
    };

    namespace
    {
        Internal::State* g_theme = nullptr;

        Id SelectedId()
        {
            if (g_theme->Prefs->Selected != System) return g_theme->Prefs->Selected;
            return UI::GetEnvironment().SystemDark ? Dark : Light;
        }

        Entry* FindEntry(Id id)
        {
            for (u32 i = 0; i < GetCount(); ++i)
                if (g_theme->Entries.Data[i].Key == id) return &g_theme->Entries.Data[i];
            return nullptr;
        }

        void Present(const Definition& theme, bool animate)
        {
            const bool colorsChanged = memcmp(theme.Colors, g_theme->Active.Colors, sizeof(theme.Colors)) != 0;
            g_theme->Active = theme;
            if (animate && !colorsChanged) return;
            if (animate && memcmp(theme.Colors, g_theme->Presented, sizeof(theme.Colors)) != 0)
            {
                memcpy(g_theme->TransitionStart, g_theme->Presented, sizeof(theme.Colors));
                Animation::From(&g_theme->Transition, 0.0f, 1.0f, Motion::Expand);
            }
            else Animation::Snap(&g_theme->Transition, 1.0f);
            if (g_theme->Transition.Finished) memcpy(g_theme->Presented, theme.Colors, sizeof(theme.Colors));
        }
    }

    Internal::State* Internal::Create(SArena* permanentArena, const Preferences* preferences)
    {
        State* theme = SArena_Push<State>(permanentArena);
        theme->Prefs = preferences;
        theme->Entries = SArray_Make<Entry>(permanentArena, 4);
        SArray_Push(&theme->Entries, { Dark, c_darkTheme })->Value.FollowsAccent = true;
        SArray_Push(&theme->Entries, { Light, c_lightTheme })->Value.FollowsAccent = true;
        theme->Active = theme->Entries.Data[0].Value;
        memcpy(theme->Presented, theme->Active.Colors, sizeof(theme->Presented));
        return theme;
    }

    void Internal::Bind(State* theme) { g_theme = theme; }

    void Internal::CompleteInitialization()
    {
        g_theme->Ready = true;
        Apply(false);
    }

    const Definition* Internal::Find(Id id)
    {
        const Entry* entry = FindEntry(id);
        return entry ? &entry->Value : nullptr;
    }

    u32 GetCount() { return g_theme ? g_theme->Entries.Count : 0; }

    Id GetId(u32 index) { return index < GetCount() ? g_theme->Entries.Data[index].Key : Id{}; }

    bool Get(Id id, Definition* out)
    {
        const Definition* theme = Internal::Find(id);
        if (!theme || !out) return false;
        *out = *theme;
        return true;
    }

    bool Set(Id id, const Definition& theme, bool animate)
    {
        const SChar* name = GetName(id);
        if (!g_theme || !*name || id == System)
        {
            Log::Error(S("Theme: Set requires a UI context and a valid ID other than System"));
            return false;
        }
        u32 length = 0;
        while (length < LoopUI::ArrayCount(theme.Name) && theme.Name[length]) ++length;
        if (!length || length == LoopUI::ArrayCount(theme.Name))
        {
            Log::Error(S("Theme: '%s' requires a nonempty, terminated display name"), name);
            return false;
        }
        if ((theme.Appearance != Appearance::Dark && theme.Appearance != Appearance::Light)
            || (id == Dark && theme.Appearance != Appearance::Dark) || (id == Light && theme.Appearance != Appearance::Light))
        {
            Log::Error(S("Theme: '%s' has an invalid appearance"), name);
            return false;
        }
        if (!theme.FontSize)
        {
            Log::Error(S("Theme: '%s' requires a font size"), name);
            return false;
        }
        if (theme.Colors[(u8)ColorToken::Hover].A == 255 || theme.Colors[(u8)ColorToken::Pressed].A == 255)
        {
            Log::Error(S("Theme: '%s' must use translucent Hover and Pressed overlays"), name);
            return false;
        }

        Definition value = theme;
        for (u32 i = length + 1; i < LoopUI::ArrayCount(value.Name); ++i) value.Name[i] = 0;
        if (Entry* entry = FindEntry(id))
        {
            if (entry->Value == value) return true;
            entry->Value = value;
        }
        else SArray_Push(&g_theme->Entries, { id, value });

        if (g_theme->Ready)
        {
            if (id == SelectedId()) Internal::Apply(animate);
            else UI::RequestNextFrame(UI::FrameReason::Window);
        }
        return true;
    }

    bool Remove(Id id)
    {
        const Entry* entry = FindEntry(id);
        if (!entry || id == Dark || id == Light)
        {
            Log::Error(S("Theme: '%s' is not a registered custom theme"), GetName(id));
            return false;
        }
        if (g_theme->Prefs->Selected == id)
        {
            Log::Error(S("Theme: select another theme before removing '%s'"), GetName(id));
            return false;
        }
        SArray_RemoveAt(&g_theme->Entries, (u32)(entry - g_theme->Entries.Data));
        if (g_theme->Ready) UI::RequestNextFrame(UI::FrameReason::Window);
        return true;
    }

    void Internal::Apply(bool animate)
    {
        if (!g_theme->Ready) return;
        if (g_theme->InFrame)
        {
            g_theme->PendingAnimation = animate;
            return;
        }
        const Preferences& prefs = *g_theme->Prefs;
        Definition active = *Find(SelectedId());
        if (active.FollowsAccent)
        {
            ApplyAccent(&active, prefs.CustomAccent ? CustomAccentColors(active.Appearance, *prefs.CustomAccent)
                                                    : PresetAccent(active.Appearance, prefs.Accent));
        }
        if (prefs.FontFamily) active.FontFamily = prefs.FontFamily;
        if (prefs.FontSize) active.FontSize = prefs.FontSize;
        const f32 roundness = prefs.UseRoundedCorners ? prefs.RoundnessPercent / 100.0f : 0.0f;
        if (active == g_theme->Active && roundness == g_theme->Roundness && g_theme->Transition.Initialized) return;
        g_theme->Roundness = roundness;
        Present(active, animate);
        UI::RequestNextFrame(UI::FrameReason::Layout);
    }

    void Internal::EndFrame()
    {
        g_theme->InFrame = false;
        if (!g_theme->PendingAnimation) return;
        const bool animate = *g_theme->PendingAnimation;
        g_theme->PendingAnimation = {};
        Apply(animate);
    }

    bool Internal::IsAccentApplied() { return g_theme->Active.FollowsAccent; }

    bool Internal::IsActiveDark() { return g_theme->Active.Appearance == Appearance::Dark; }

    f32 Internal::Roundness() { return g_theme->Roundness; }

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

    void Internal::BeginFrame()
    {
        g_theme->InFrame = true;
        if (g_theme->Transition.Finished) return;

        const f32 t = Animation::To(&g_theme->Transition, 1.0f, Motion::Expand);
        for (u8 i = 0; i < (u8)ColorToken::Count; i++)
        {
            g_theme->Presented[i] = Color::Lerp(g_theme->TransitionStart[i], g_theme->Active.Colors[i], t);
        }
    }

    Color GetColor(ColorToken token) { return g_theme->Presented[(u8)token]; }

    u32 FontSize() { return g_theme->Active.FontSize; }

    Font::Family FontFamily() { return g_theme->Active.FontFamily; }

    Font::Family MonoFontFamily() { return g_theme->Active.MonoFontFamily; }

    u16 CornerRadius(u16 designPixels)
    {
        if (!designPixels || !g_theme->Roundness) return 0;
        const f32 pixels = designPixels * g_theme->Roundness * FontSize() / DesignFontSize;
        return (u16)LoopUI::Min(LoopUI::Max(pixels + 0.5f, 1.0f), (f32)UINT16_MAX);
    }

    u16 ControlRadius() { return CornerRadius(g_theme->Active.Radii.Control); }

    u16 PanelRadius() { return CornerRadius(g_theme->Active.Radii.Panel); }

    const ElevationShadow& Shadow(Elevation elevation) { return g_theme->Active.Shadows[(u8)elevation]; }

    const Definition& GetBuiltInDark() { return c_darkTheme; }
    const Definition& GetBuiltInLight() { return c_lightTheme; }

    Color TextOn(Color fill)
    {
        if (fill.A != 255) return GetColor(ColorToken::Text);
        return ContrastRatio(c_black, fill) > ContrastRatio(c_white, fill) ? c_black : c_white;
    }

    Internal::ForegroundEdge Internal::ResolveForegroundEdge(Color fill, Color border, bool needHoverBorder)
    {
        const Color* p = g_theme->Presented;
        const bool hasControlBorder = border == p[(u8)ColorToken::Border];
        ForegroundEdge edge = {
            .Border = border,
            .HoverBorder = p[(u8)ColorToken::BorderHover],
            .TopHighlight = {},
            .InteractiveEdge = hasControlBorder || border == p[(u8)ColorToken::BorderSubtle],
        };

        const Color themeHighlight = p[(u8)ColorToken::BorderHighlight];
        if (IsRaisedSurface(p, fill))
        {
            if (themeHighlight.A > 0 && (fill.A < 255 || ContrastRatio(themeHighlight, fill) >= 1.03f))
                edge.TopHighlight = themeHighlight;
            return edge;
        }

        if (!hasControlBorder || fill.A != 255 || IsNeutralSurface(p, fill)) return edge;

        const bool dark = g_theme->Active.Appearance == Appearance::Dark;
        const Color edgeTint = dark ? c_white : c_black;

        edge.Border = OverlayForContrast(fill, edgeTint, dark ? 1.10f : 1.14f);
        if (needHoverBorder) edge.HoverBorder = OverlayForContrast(fill, edgeTint, dark ? 1.26f : 1.30f);
        if (themeHighlight.A > 0) edge.TopHighlight = OverlayForContrast(fill, c_white, 1.22f);
        return edge;
    }

    Internal::StateOverlays Internal::ResolveStateOverlays(Color fill)
    {
        const Color* p = g_theme->Presented;
        if (fill.A != 255 || IsRaisedSurface(p, fill) || IsNeutralSurface(p, fill))
            return { p[(u8)ColorToken::Hover], p[(u8)ColorToken::Pressed] };

        const Color overlayTint = ContrastRatio(c_white, fill) >= 2.2f ? c_white : c_black;
        return {
            OverlayForContrast(fill, overlayTint, 1.12f),
            OverlayForContrast(fill, overlayTint, 1.24f),
        };
    }

    AccentSwatch GetAccentSwatch(Accent accent)
    {
        if ((u8)accent >= (u8)Accent::Count) accent = Accent::Neutral;
        const AccentColors& colors = PresetAccent(g_theme->Active.Appearance, accent);
        return { colors.Accent, colors.Foreground };
    }

}