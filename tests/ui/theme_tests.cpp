#include "tests/ui/interaction_app.h"
#include "loopui/runtime/tasks_internal.h"
#include "loopui/ui/settings.h"

namespace UiTests
{
    namespace Theme = UI::Theme;
    namespace Settings = UI::Settings;

    void Settings_Offscreen_WindowAndSurfacePreferencesPersistAndReset()
    {
        LoopTest::TempDir directory(S("appearance"));
        if (!CHECK(directory.Ready)) return;
        Session* app = OpenFor<HarnessInteractionApp<0>>(directory);
        CHECK(Settings::GetSurfaceMaterial() == UI::SurfaceMaterial::Solid);
        CHECK(Settings::GetWindowMaterial() == UI::WindowMaterial::Solid);
        Settings::SetSurfaceMaterial(UI::SurfaceMaterial::Glass);
        Settings::SetWindowMaterial(UI::WindowMaterial::Layered);
        CHECK(Settings::SetRoundnessPercent(150));
        CHECK(!Settings::SetRoundnessPercent(321));
        Close(app);

        app = OpenFor<HarnessInteractionApp<0>>(directory);
        CHECK(Settings::GetRoundnessPercent() == 150);
        CHECK(Theme::ControlRadius() == 9 && Theme::PanelRadius() == 15);
        CHECK(Settings::GetSurfaceMaterial() == UI::SurfaceMaterial::Glass);
        CHECK(Settings::GetWindowMaterial() == UI::WindowMaterial::Layered);
        DO(app->Engine, "step 1");
        CHECK(UI::GetEnvironment().WindowMaterial == UI::WindowMaterial::Solid);
        CHECK(Host::GetLastOutput(app->Host).Appearance.Backdrop == UI::WindowMaterial::Layered);
        const auto custom = Theme::IdOf(S("Custom"));
        auto draft = Theme::GetBuiltInLight();
        draft.Radii = { 0, 5 };
        draft.FontSize = 26;
        CHECK(Theme::Set(custom, draft) && Settings::SetTheme(custom));
        CHECK(Theme::ControlRadius() == 0 && Theme::PanelRadius() == 15 && Theme::CornerRadius(180) == 540);
        Theme::Definition stored;
        CHECK(Theme::Get(custom, &stored) && stored == draft);
        Settings::SetWindowMaterial(UI::WindowMaterial::Frost);
        Settings::ResetToDefaults();
        Close(app);

        app = OpenFor<HarnessInteractionApp<0>>(directory);
        CHECK(Settings::GetRoundnessPercent() == 100 && Theme::ControlRadius() == 6);
        CHECK(Settings::GetSurfaceMaterial() == UI::SurfaceMaterial::Solid);
        CHECK(Settings::GetWindowMaterial() == UI::WindowMaterial::Solid);
        Close(app);
    }

    void Settings_SavedMaterialIdentifiers_RestoreGlassAndFrost()
    {
        LoopTest::TempDir directory(S("material-settings"));
        SChar config[FileSystem::MaxPathLength];
        if (!CHECK(directory.Ready && directory.Join(S("config.json"), config, FileSystem::MaxPathLength))) return;
        constexpr char saved[] = R"({"config":{"surfaceAppearance":"LiquidGlass","windowBackdrop":"Frosted"}})";
        if (!CHECK(FileSystem::WriteEntireFileAtomic(config, saved, sizeof(saved) - 1))) return;
        Session* app = OpenFor<HarnessInteractionApp<0>>(directory);
        CHECK(Settings::GetSurfaceMaterial() == UI::SurfaceMaterial::Glass);
        CHECK(Settings::GetWindowMaterial() == UI::WindowMaterial::Frost);
        Close(app);
    }

    void Settings_RapidAppearanceChanges_CoalesceWritesAndKeepLatestSelection()
    {
        LoopTest::TempDir directory(S("appearance-changes"));
        if (!CHECK(directory.Ready)) return;
        Session* app = OpenFor<HarnessInteractionApp<0>>(directory);
        DO(app->Engine, "files changes --reset");
        Settings::SetWindowMaterial(UI::WindowMaterial::Subtle);
        Settings::SetWindowMaterial(UI::WindowMaterial::Layered);
        Settings::SetSurfaceMaterial(UI::SurfaceMaterial::Frost);
        Settings::SetWindowMaterial(UI::WindowMaterial::Frost);
        CHECK(Tasks::Internal::Snapshot(Host::GetEvents(app->Host)).InFlight == 1);
        DO(app->Engine, "wait");
        const auto* writes = Automation::Result(DO(app->Engine, "files changes"));
        CHECK(Json::IsArray(writes) && writes->ArrayValue.Count == 2);
        Close(app);

        app = OpenFor<HarnessInteractionApp<0>>(directory);
        CHECK(Settings::GetWindowMaterial() == UI::WindowMaterial::Frost);
        CHECK(Settings::GetSurfaceMaterial() == UI::SurfaceMaterial::Frost);
        Close(app);
    }

    void Theme_CustomAccent_PersistsContrastAndResets()
    {
        LoopTest::TempDir directory(S("accent"));
        if (!CHECK(directory.Ready)) return;

        const Color custom = Color(0x3366cc);
        Session* app = OpenFor<HarnessInteractionApp<0>>(directory);
        DO(app->Engine, "step 1");
        CHECK(UI::Settings::GetAccent() == UI::Theme::DefaultAccent);
        CHECK(!UI::Settings::GetCustomAccent());
        const Color pale = Color(0xf0e68c);
        CHECK(Settings::SetTheme(Theme::Light));
        UI::Settings::SetCustomAccent(pale);
        DO(app->Engine, "step 1");
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::AccentForeground) == pale.Darken(0.125f));
        const Color paleRing = UI::Theme::GetColor(UI::Theme::ColorToken::FocusRing);
        CHECK(paleRing != pale && paleRing.Luminance() < pale.Luminance());

        UI::Settings::SetCustomAccent(custom);
        DO(app->Engine, "step 1");
        CHECK(UI::Settings::GetCustomAccent() && *UI::Settings::GetCustomAccent() == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::FocusRing) == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::AccentForeground) == Color(0xffffff));
        Close(app);

        app = OpenFor<HarnessInteractionApp<0>>(directory);
        DO(app->Engine, "step 1");
        CHECK(UI::Settings::GetCustomAccent() && *UI::Settings::GetCustomAccent() == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == custom);
        UI::Settings::SetAccent(UI::Theme::Accent::Blue);
        DO(app->Engine, "step 1");
        CHECK(!UI::Settings::GetCustomAccent());
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == UI::Theme::GetAccentSwatch(UI::Theme::Accent::Blue).Fill);
        Close(app);
    }

    void Theme_AccentOverride_RespectsBrandOptOut()
    {
        Session* app = OpenFor<HarnessInteractionApp<0>>();
        Theme::Definition dark;
        CHECK(Theme::Get(Theme::Dark, &dark));
        dark.Colors[(u8)Theme::ColorToken::Background] = Color(0x102030);
        CHECK(Theme::Set(Theme::Dark, dark));
        Theme::Definition brand = Theme::GetBuiltInDark();
        SStr_Copy(brand.Name, S("Brand"));
        brand.Colors[(u8)Theme::ColorToken::Accent] = Color(0xe94560);
        const Theme::Id id = Theme::IdOf(S("Brand"));
        CHECK(Theme::Set(id, brand));
        CHECK(Settings::SetTheme(Theme::Dark));
        UI::Settings::SetAccent(UI::Theme::Accent::Blue);
        DO(app->Engine, "step 1");
        CHECK(UI::Settings::IsAccentApplied());
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == UI::Theme::GetAccentSwatch(UI::Theme::Accent::Blue).Fill);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::FocusRing) == UI::Theme::GetAccentSwatch(UI::Theme::Accent::Blue).Fill);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::BorderFocus) == UI::Theme::GetColor(UI::Theme::ColorToken::FocusRing));
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Background) == Color(0x102030));
        CHECK(UI::Theme::Shadow(UI::Theme::Elevation::Control).IsVisible());
        CHECK(UI::Theme::Shadow(UI::Theme::Elevation::Floating).Key.ShadowColor.A > 0
            && UI::Theme::Shadow(UI::Theme::Elevation::Floating).Ambient.ShadowColor.A > 0);

        CHECK(Settings::SetTheme(id));
        DO(app->Engine, "step 1");
        CHECK(!UI::Settings::IsAccentApplied());
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == Color(0xe94560));
        Close(app);
    }

    void Theme_InvalidDefinitions_PreserveBuiltInThemes()
    {
        Session* app = OpenFor<HarnessInteractionApp<0>>();
        const Theme::Id id = Theme::IdOf(S("Invalid"));
        CHECK(!Theme::Set(id, {}));
        CHECK(!Theme::Set(Theme::System, Theme::GetBuiltInDark()));
        CHECK(!Theme::Remove(Theme::Light) && !Theme::Remove(Theme::Dark));
        CHECK(!Theme::Set(Theme::Light, Theme::GetBuiltInDark()));
        CHECK(!Settings::SetTheme(id));
        Theme::Definition original;
        CHECK(Theme::Get(Theme::Light, &original));
        Theme::Definition edit = original;
        edit.FontSize = 0;
        CHECK(!Theme::Set(Theme::Light, edit));
        CHECK(Theme::Get(Theme::Light, &edit) && edit == original);
        for (auto token : { Theme::ColorToken::Hover, Theme::ColorToken::Pressed })
        {
            edit = original;
            edit.Colors[(u8)token] = Color(0x2a2d2e);
            CHECK(!Theme::Set(id, edit));
        }
        CHECK(Theme::GetCount() == 2 && !Theme::Get(id, &edit));
        edit = original;
        edit.Colors[(u8)Theme::ColorToken::Selection] = Color(0x264f78);
        CHECK(Theme::Set(id, edit));
        CHECK(Settings::GetThemeOptionCount() == 4);
        Close(app);
    }

    void Theme_RegistryGrowth_PreservesHandlesAndOrder()
    {
        Session* app = OpenFor<HarnessInteractionApp<0>>();
        SChar name[32] = S("First");
        const Theme::Id first = Theme::IdOf(name);
        const Theme::Id second = Theme::IdOf(S("Second"));
        Theme::Definition draft = Theme::GetBuiltInLight();
        CHECK(Theme::Set(first, draft));
        CHECK(Theme::Set(second, draft));
        CHECK(Settings::SetTheme(second));
        for (u32 i = 0; i < 32; ++i)
        {
            SStr_Format(name, S("Extra%u"), i);
            CHECK(Theme::Set(Theme::IdOf(name), draft));
        }
        CHECK(Theme::GetCount() == 36 && !Theme::GetId(36));
        CHECK(first == Theme::IdOf(S("First")) && SStr_Compare(Theme::GetName(first), S("First")) == 0);
        CHECK(Theme::Remove(first));
        CHECK(Theme::GetId(2) == second && Settings::GetSelectedThemeOptionIndex() == 3);
        CHECK(!Theme::Get(first, &draft));
        SStr_Copy(draft.Name, S("New label"));
        CHECK(Theme::Set(first, draft));
        CHECK(Theme::GetId(35) == first && Settings::GetThemeOptionId(36) == first);
        CHECK(SStr_Compare(Settings::GetThemeOptionLabel(36), S("New label")) == 0);
        CHECK(Theme::Get(second, &draft) && draft == Theme::GetBuiltInLight());
        Close(app);
    }

    struct ThemeStartupApp
    {
        static void Initialize(SArena*, SArena*, const SChar*)
        {
            auto draft = Theme::GetBuiltInLight();
            draft.FontSize = 21;
            CHECK(Theme::Set(Theme::IdOf(S("Ocean")), draft));
        }
        static void Build() { UI::Text(S("sample"), SString_Literal(UI::GetArena(), S("Ocean"))); }
    };

    void Theme_SelectedDefinition_RequiresSwitchBeforeRemoval()
    {
        LoopTest::TempDir directory(S("theme"));
        if (!CHECK(directory.Ready)) return;
        const Theme::Id ocean = Theme::IdOf(S("Ocean"));
        Session* app = OpenFor<ThemeStartupApp>(directory);
        CHECK(Settings::SetTheme(ocean));
        CHECK(!Theme::Remove(ocean));
        Theme::Definition stored;
        CHECK(Theme::Get(ocean, &stored) && stored.FontSize == 21);
        CHECK(Settings::GetTheme() == ocean && Theme::FontSize() == 21);
        Close(app);

        app = OpenFor<ThemeStartupApp>(directory);
        CHECK(Settings::GetTheme() == ocean && Theme::FontSize() == 21);
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert sample data.fontSize == 21");
        CHECK(Settings::SetTheme(Theme::Dark));
        CHECK(Theme::Remove(ocean));
        CHECK(!Theme::Get(ocean, &stored) && Settings::GetTheme() == Theme::Dark);
        Close(app);

        app = OpenFor<ThemeStartupApp>(directory);
        CHECK(Settings::GetTheme() == Theme::Dark);
        Close(app);
    }

    void Theme_MissingSavedDefinition_PersistsSystemFallback()
    {
        LoopTest::TempDir directory(S("theme-missing"));
        if (!CHECK(directory.Ready)) return;
        const Theme::Id ocean = Theme::IdOf(S("Ocean"));
        Session* app = OpenFor<ThemeStartupApp>(directory);
        CHECK(Settings::SetTheme(ocean));
        Close(app);

        app = OpenFor<HarnessInteractionApp<0>>(directory);
        Theme::Definition missing;
        CHECK(!Theme::Get(ocean, &missing) && Settings::IsFollowingSystemTheme());
        Close(app);

        app = OpenFor<ThemeStartupApp>(directory);
        CHECK(Settings::IsFollowingSystemTheme());
        Close(app);
    }

    void Theme_RuntimeEdits_RespectPreferencesAndTransitions()
    {
        Session* app = OpenFor<HarnessInteractionApp<0>>({ 640, 480 }, false);
        DO(app->Engine, "prefer theme dark --wait");
        CHECK(Settings::SetTypography(Font::Serif, 18));
        Settings::SetCustomAccent(Color(0x123456));
        Settings::SetRoundedCornersEnabled(false);
        constexpr auto background = Theme::ColorToken::Background;
        Theme::Definition draft;
        CHECK(Theme::Get(Theme::Dark, &draft));
        draft.FontSize = 16;
        draft.Radii.Control = 12;
        draft.Colors[(u8)background] = Color(0x102030);
        CHECK(Theme::Set(Theme::Dark, draft, false));
        CHECK(Theme::GetColor(background) == Color(0x102030));
        CHECK(Theme::FontFamily() == Font::Serif && Theme::FontSize() == 18 && Theme::ControlRadius() == 0);
        CHECK(Theme::GetColor(Theme::ColorToken::Accent) == Color(0x123456));
        Theme::Definition stored;
        CHECK(Theme::Get(Theme::Dark, &stored) && stored == draft);
        CHECK(Settings::SetTypography({}, 0));
        Settings::SetRoundedCornersEnabled(true);
        CHECK(Theme::FontSize() == 16 && Theme::ControlRadius() == UI::Sp(12));

        draft.Colors[(u8)background] = Color(0xf0f0f0);
        CHECK(Theme::Set(Theme::Dark, draft));
        DO(app->Engine, "step 2");
        const Color middle = Theme::GetColor(background);
        CHECK(middle != Color(0x102030) && middle != Color(0xf0f0f0));
        CHECK(Theme::Set(Theme::Dark, draft));
        DO(app->Engine, "wait");
        CHECK(Theme::GetColor(background) == Color(0xf0f0f0));
        DO(app->Engine, "prefer theme light --wait");
        CHECK(Settings::IsFollowingSystemTheme() && !Settings::IsEffectiveThemeDark());
        CHECK(Theme::Set(Theme::Dark, Theme::GetBuiltInDark(), false));
        CHECK(Theme::GetColor(background) == Theme::GetBuiltInLight().Colors[(u8)background]);
        Close(app);
    }

    struct FocusRingApp
    {
        static constexpr const SChar* c_buttons[3] = { S("on_window"), S("on_card"), S("on_popover") };
        static constexpr Theme::ColorToken c_surfaces[3] = { Theme::ColorToken::Background, Theme::ColorToken::Surface,
            Theme::ColorToken::SurfaceRaised };

        static void Build()
        {
            for (u32 i = 0; i < 3; ++i)
            {
                UI::BeginContainer(S("surface"), i,
                    UI::ElementOptions{}.Column().Padding(20).BackgroundColor(Theme::GetColor(c_surfaces[i])));
                UI::Button::Build(c_buttons[i], SString_Literal(UI::GetArena(), S("Save")), UI::Button::Options{}.Primary());
                UI::EndContainer();
            }
        }
    };

    f32 WcagContrast(Color a, Color b)
    {
        const auto luminance = [](Color c) {
            const auto linear = [](u8 value) {
                const f32 v = value / 255.0f;
                return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
            };
            return 0.2126f * linear(c.R) + 0.7152f * linear(c.G) + 0.0722f * linear(c.B) + 0.05f;
        };
        const f32 la = luminance(a), lb = luminance(b);
        return la > lb ? la / lb : lb / la;
    }

    void Theme_FocusRing_KeepsContrastBesideAccentButtons()
    {
        using App = FocusRingApp;
        Session* app = OpenFor<App>();
        for (u32 button = 0; button < 3; ++button)
        {
            DO(app->Engine, "key tab --wait");
            const Physical::Rect box = QueryBorderBox(app->Engine, App::c_buttons[button]);
            const i32 x = (box.Left + box.Right) / 2;
            for (const Theme::Id theme : { Theme::Dark, Theme::Light })
            {
                CHECK(Settings::SetTheme(theme));
                for (u8 accent = 0; accent < (u8)Theme::Accent::Count; ++accent)
                {
                    Settings::SetAccent((Theme::Accent)accent);
                    DO(app->Engine, "wait");
                    const Color ring = InkAt(app->Engine, x, box.Top - 2);
                    CHECK(WcagContrast(ring, InkAt(app->Engine, x, box.Top - 1)) >= 3.0f);
                    CHECK(WcagContrast(ring, InkAt(app->Engine, x, box.Top - 6)) >= 3.0f);
                }
            }
        }
        Close(app);
    }

    void Theme_CustomFocusRing_DrawsExactColorForKeyboardOnly()
    {
        using App = FocusRingApp;
        Session* app = OpenFor<App>();
        Theme::Definition brand = Theme::GetBuiltInDark();
        SStr_Copy(brand.Name, S("Brand"));
        brand.Colors[(u8)Theme::ColorToken::FocusRing] = Color(0x305070);
        const Theme::Id id = Theme::IdOf(S("Brand"));
        CHECK(Theme::Set(id, brand) && Settings::SetTheme(id));
        DO(app->Engine, "click on_window --wait");
        const Physical::Rect box = QueryBorderBox(app->Engine, S("on_window"));
        const i32 x = (box.Left + box.Right) / 2;
        CHECK(InkAt(app->Engine, x, box.Top - 2) != Color(0x305070));
        DO(app->Engine, "key tab --wait");
        DO(app->Engine, "key shift+tab --wait");
        CHECK(InkAt(app->Engine, x, box.Top - 2) == Color(0x305070));
        Close(app);
    }

    struct FocusRingClipApp
    {
        static void Build()
        {
            UI::BeginContainer(S("page"), UI::ElementOptions{}.Column().Padding(40));
            UI::BeginContainer(S("list"), UI::ElementOptions{}.Column().Width(UI::SizePixels(200)).Height(UI::SizePixels(80))
                .Padding(10).Overflow(UI::Overflow::Auto));
            UI::Button::Build(S("item"), SString_Literal(UI::GetArena(), S("Item")));
            UI::BeginContainer(S("rest"), UI::ElementOptions{}.Height(UI::SizePixels(300)).FlexShrink(0));
            UI::EndContainer();
            UI::EndContainer();
            UI::EndContainer();
        }
    };

    void Theme_FocusRing_StaysInsideScrollArea()
    {
        using App = FocusRingClipApp;
        Session* app = OpenFor<App>();
        CHECK(Settings::SetTheme(Theme::Dark));
        DO(app->Engine, "key tab --wait");
        DO(app->Engine, "assert item state.keyboardFocus == hot");
        DO(app->Engine, "scroll list --by 0,20 --wait");
        for (const SChar* prefer : { S("prefer scale 1 --wait"), S("prefer scale 1.5 --wait") })
        {
            Do(app->Engine, prefer, __LINE__);
            const Physical::Rect list = QueryBorderBox(app->Engine, S("list"));
            const Physical::Rect item = QueryBorderBox(app->Engine, S("item"));
            const i32 x = (item.Left + item.Right) / 2;
            if (CHECK(item.Top < list.Top - 4 && item.Bottom > list.Top))
            {
                CHECK(InkAt(app->Engine, x, item.Top - 2) == InkAt(app->Engine, list.Right + 10, item.Top - 2));
                CHECK(InkAt(app->Engine, x, item.Bottom + UI::ToPhysical(3) - 1) == Theme::GetColor(Theme::ColorToken::FocusRing));
            }
        }
        Close(app);
    }

    struct FocusRingWindowApp
    {
        static void Build()
        {
            UI::Button::Build(S("fill"), SString_Literal(UI::GetArena(), S("Fill")),
                UI::Button::Options{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
        }
    };

    void Theme_FocusRing_StaysInsideWindowAtEveryScale()
    {
        using App = FocusRingWindowApp;
        Session* app = OpenFor<App>();
        CHECK(Settings::SetTheme(Theme::Dark));
        DO(app->Engine, "key tab --wait");
        for (const SChar* prefer : { S("prefer scale 1 --wait"), S("prefer scale 1.25 --wait"), S("prefer scale 1.5 --wait"),
            S("prefer scale 1.75 --wait") })
        {
            Do(app->Engine, prefer, __LINE__);
            const Physical::Rect box = QueryBorderBox(app->Engine, S("fill"));
            const Physical::Size window = UI::GetWindowPixels();
            CHECK(box.Right == (i32)window.Width && box.Bottom == (i32)window.Height);
            const Color ring = Theme::GetColor(Theme::ColorToken::FocusRing);
            CHECK(InkAt(app->Engine, box.Right - 1, (box.Top + box.Bottom) / 2) == ring);
            CHECK(InkAt(app->Engine, (box.Left + box.Right) / 2, box.Bottom - 1) == ring);
        }
        Close(app);
    }

    struct ThemeFrameApp
    {
        static inline bool Editing = false;

        static void Build()
        {
            UI::BeginContainer(S("root"));
            UI::Text(S("before"), SString_Literal(UI::GetArena(), S("Before")));
            if (Editing)
            {
                auto draft = Theme::GetBuiltInDark();
                draft.FontSize = 22;
                CHECK(Theme::Set(Theme::Dark, draft, false));
            }
            UI::Text(S("after"), SString_Literal(UI::GetArena(), S("After")));
            UI::EndContainer();
        }
    };

    void Theme_BuildEdits_ApplyOnceAfterFrame()
    {
        Session* app = OpenFor<ThemeFrameApp>();
        CHECK(Settings::SetTheme(Theme::Dark));
        DO(app->Engine, "wait");
        DO(app->Engine, "perf --reset");
        ThemeFrameApp::Editing = true;
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert before data.fontSize == 13");
        DO(app->Engine, "assert after data.fontSize == 13");
        DO(app->Engine, "perf requested.layout == 1");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert before data.fontSize == 22");
        DO(app->Engine, "assert after data.fontSize == 22");
        DO(app->Engine, "perf requested.layout == 0");
        ThemeFrameApp::Editing = false;
        Close(app);
    }

    void Theme_TypographyOverride_PersistsAndResets()
    {
        LoopTest::TempDir directory(S("typography"));
        if (!CHECK(directory.Ready)) return;

        Session* app = OpenFor<HarnessInteractionApp<0>>(directory);
        DO(app->Engine, "step 1");
        const Font::Family family = Font::FamilyOf(S(
            "MissingFamilyNameOne, MissingFamilyNameTwo, MissingFamilyNameThree, MissingFamilyNameFour, "
            "MissingFamilyNameFive, MissingFamilyNameSix, Georgia, serif"));
        CHECK(UI::Settings::SetTypography(family, 18));
        CHECK(!UI::Settings::SetTypography({}, 200));
        CHECK(Settings::SetTheme(Theme::Light));
        DO(app->Engine, "step 1");
        CHECK(UI::Theme::FontSize() == 18);
        CHECK(UI::Theme::FontFamily() == family);
        Close(app);

        app = OpenFor<HarnessInteractionApp<0>>(directory);
        DO(app->Engine, "step 1");
        CHECK(UI::Settings::GetFontSizeOverride() == 18);
        CHECK(UI::Settings::GetFontFamilyOverride() == family);
        CHECK(UI::Theme::FontFamily() == family);
        CHECK(UI::Theme::FontSize() == 18);
        CHECK(UI::Settings::SetTypography({}, 0));
        CHECK(!UI::Settings::GetFontFamilyOverride());
        CHECK(UI::Theme::FontSize() == UI::Theme::GetBuiltInLight().FontSize);
        CHECK(UI::Theme::FontFamily() == UI::Theme::GetBuiltInLight().FontFamily);
        Close(app);
    }
}
