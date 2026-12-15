#include "tests/ui/interaction_app.h"
#include "loopui/ui/settings.h"

namespace UiTests
{
    void Theme_CustomAccent_PersistsContrastAndResets()
    {
        LoopTest::TempDir directory(S("accent"));
        if (!CHECK(directory.Ready)) return;

        const Color custom = Color(0x3366cc);
        Session* app = OpenFor<HarnessInteractionApp<0>>(directory);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Settings::GetAccent() == UI::Theme::DefaultAccent);
        CHECK(!UI::Settings::GetCustomAccent());
        const Color pale = Color(0xf0e68c);
        UI::Settings::SetThemeMode(UI::Settings::ThemeMode::Light);
        UI::Settings::SetCustomAccent(pale);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::AccentForeground) == pale.Darken(0.125f));
        const Color paleRing = UI::Theme::GetColor(UI::Theme::ColorToken::FocusRing);
        CHECK(paleRing != pale && paleRing.Luminance() < pale.Luminance());

        UI::Settings::SetCustomAccent(custom);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Settings::GetCustomAccent() && *UI::Settings::GetCustomAccent() == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::FocusRing) == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::AccentForeground) == Color(0xffffff));
        Close(app);

        app = OpenFor<HarnessInteractionApp<0>>(directory);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Settings::GetCustomAccent() && *UI::Settings::GetCustomAccent() == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == custom);
        UI::Settings::SetAccent(UI::Theme::Accent::Blue);
        DO(app->Engine, "wait --frames 1");
        CHECK(!UI::Settings::GetCustomAccent());
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == UI::Theme::GetAccentSwatch(UI::Theme::Accent::Blue).Fill);
        Close(app);
    }

    void Theme_AccentOverride_RespectsBrandOptOut()
    {
        static const UI::Theme::Definition dark = [] {
            UI::Theme::Definition theme = UI::Theme::GetBuiltInDark();
            theme.Colors[(u8)UI::Theme::ColorToken::Background] = Color(0x102030);
            theme.FrostMaterial.BlurSigma = 41.0f;
            theme.FollowsAccent = true;
            return theme;
        }();
        static const UI::Theme::Definition brand = [] {
            UI::Theme::Definition theme = UI::Theme::GetBuiltInDark();
            SStr_Copy(theme.Name, S("Brand"));
            theme.Colors[(u8)UI::Theme::ColorToken::Accent] = Color(0xe94560);
            return theme;
        }();
        static const UI::Theme::App additional[] = { { S("Brand"), &brand } };
        Host::Config config = ConfigFor<HarnessInteractionApp<0>>();
        config.Themes.DarkOverride = &dark;
        config.Themes.AdditionalThemes = additional;
        config.Themes.AdditionalThemeCount = 1;
        Session* app = OpenApp(config);
        UI::Settings::SetThemeMode(UI::Settings::ThemeMode::Dark);
        UI::Settings::SetAccent(UI::Theme::Accent::Blue);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Settings::IsAccentApplied());
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == UI::Theme::GetAccentSwatch(UI::Theme::Accent::Blue).Fill);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::FocusRing) == UI::Theme::GetAccentSwatch(UI::Theme::Accent::Blue).Fill);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::BorderFocus) == UI::Theme::GetColor(UI::Theme::ColorToken::FocusRing));
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Background) == Color(0x102030));
        CHECK(UI::Theme::Shadow(UI::Theme::Elevation::Control).IsVisible());
        CHECK(UI::Theme::Shadow(UI::Theme::Elevation::Floating).Key.ShadowColor.A > 0
            && UI::Theme::Shadow(UI::Theme::Elevation::Floating).Ambient.ShadowColor.A > 0);
        CHECK(UI::Theme::FrostMaterial().BlurSigma == 41.0f);

        CHECK(UI::Settings::SetThemeId(S("Brand")));
        DO(app->Engine, "wait --frames 1");
        CHECK(!UI::Settings::IsAccentApplied());
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == Color(0xe94560));
        Close(app);
    }

    void Theme_InvalidDefinitions_PreserveBuiltInThemes()
    {
        static const UI::Theme::Definition unnamed = {};
        static const UI::Theme::Definition noFont = [] {
            UI::Theme::Definition theme = UI::Theme::GetBuiltInLight();
            SStr_Copy(theme.Name, S("No font"));
            theme.FontSize = 0;
            return theme;
        }();
        static const UI::Theme::Definition opaqueHover = [] {
            UI::Theme::Definition theme = UI::Theme::GetBuiltInDark();
            SStr_Copy(theme.Name, S("Opaque hover"));
            theme.Colors[(u8)UI::Theme::ColorToken::Hover] = Color(0x2a2d2e);
            return theme;
        }();
        static const UI::Theme::Definition opaquePressed = [] {
            UI::Theme::Definition theme = UI::Theme::GetBuiltInDark();
            SStr_Copy(theme.Name, S("Opaque pressed"));
            theme.Colors[(u8)UI::Theme::ColorToken::Pressed] = Color(0x3a3d3e);
            return theme;
        }();
        static const UI::Theme::Definition opaqueSelection = [] {
            UI::Theme::Definition theme = UI::Theme::GetBuiltInDark();
            SStr_Copy(theme.Name, S("Opaque selection"));
            theme.Colors[(u8)UI::Theme::ColorToken::Selection] = Color(0x264f78);
            return theme;
        }();
        static const UI::Theme::App additional[] = {
            { S("Unnamed"), &unnamed },
            { S("NoFont"), &noFont },
            { S("OpaqueHover"), &opaqueHover },
            { S("OpaquePressed"), &opaquePressed },
            { S("OpaqueSelection"), &opaqueSelection },
        };
        Host::Config config = ConfigFor<HarnessInteractionApp<0>>();
        config.Themes.LightOverride = &noFont;
        config.Themes.AdditionalThemes = additional;
        config.Themes.AdditionalThemeCount = 5;
        Session* app = OpenApp(config);
        CHECK(UI::Settings::GetThemeOptionCount() == 4);
        CHECK(!UI::Theme::FindRegistered(S("Unnamed")) && !UI::Theme::FindRegistered(S("NoFont")));
        CHECK(!UI::Theme::FindRegistered(S("OpaqueHover")) && !UI::Theme::FindRegistered(S("OpaquePressed")));
        CHECK(UI::Theme::FindRegistered(S("OpaqueSelection")) != nullptr);
        CHECK(UI::Theme::FindRegistered(S("Light"))->FontSize == UI::Theme::GetBuiltInLight().FontSize);
        Close(app);
    }

    void Theme_TypographyOverride_PersistsAndResets()
    {
        LoopTest::TempDir directory(S("typography"));
        if (!CHECK(directory.Ready)) return;

        Session* app = OpenFor<HarnessInteractionApp<0>>(directory);
        DO(app->Engine, "wait --frames 1");
        const Font::Family family = Font::FamilyOf(S(
            "MissingFamilyNameOne, MissingFamilyNameTwo, MissingFamilyNameThree, MissingFamilyNameFour, "
            "MissingFamilyNameFive, MissingFamilyNameSix, Georgia, serif"));
        CHECK(UI::Settings::SetTypography(family, 18));
        CHECK(!UI::Settings::SetTypography({}, 200));
        UI::Settings::SetThemeMode(UI::Settings::ThemeMode::Light);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Theme::FontSize() == 18);
        CHECK(UI::Theme::FontFamily() == family);
        Close(app);

        app = OpenFor<HarnessInteractionApp<0>>(directory);
        DO(app->Engine, "wait --frames 1");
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
