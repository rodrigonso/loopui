#include "tests/ui/support.h"
#include "harness/cli/gallery/state.h"
#include "loopui/runtime/event_queue_internal.h"

namespace
{
    using namespace UiTests;
    using Harness::Cli::GalleryApp::PageId;

    const SChar* g_shotDir = nullptr;

    void MaybeCapture(Automation::Engine* engine, const SChar* filename)
    {
        if (!g_shotDir) return;
        SChar full[FileSystem::MaxPathLength];
        if (!CHECK(FileSystem::JoinPath(g_shotDir, filename, full, FileSystem::MaxPathLength))) return;
        SChar cmd[FileSystem::MaxPathLength + 32];
        SStr_Format(cmd, S("screenshot --out \"%s\""), full);
        Do(engine, cmd, __LINE__);
    }

    void ScrollTo(Automation::Engine* engine, const SChar* id)
    {
        SChar cmd[64];
        SStr_Format(cmd, S("scroll --into-view %s --wait"), id);
        Do(engine, cmd, __LINE__);
    }

    void OpenPage(Automation::Engine* engine, PageId page, const SChar* section = nullptr)
    {
        SChar item[32], cmd[64];
        SStr_Format(item, S("nav_item:%u"), (u32)page);
        ScrollTo(engine, item);
        SStr_Format(cmd, S("click %s --wait"), item);
        Do(engine, cmd, __LINE__);
        if (section) ScrollTo(engine, section);
    }

    void NarrowViewport(Automation::Engine* engine, const SChar* section = nullptr)
    {
        DO(engine, "resize 720x740");
        DO(engine, "prefer scale 1.5");
        if (section) ScrollTo(engine, section);
    }

    void EnterPickerColor(Automation::Engine* engine, const SChar* hex)
    {
        DO(engine, "click __hex --wait");
        DO(engine, "key Primary+a");
        SChar cmd[32];
        SStr_Format(cmd, S("type \"%s\""), hex);
        Do(engine, cmd, __LINE__);
        DO(engine, "key shift+tab --wait");
        DO(engine, "key enter --wait");
    }

    void ChooseSetting(Automation::Engine* engine, const SChar* id, const SChar* label)
    {
        SChar cmd[96];
        SStr_Format(cmd, S("click %s --wait"), id);
        Do(engine, cmd, __LINE__);
        SStr_Format(cmd, S("click --in %s_popup --text \"%s\" --wait"), id, label);
        Do(engine, cmd, __LINE__);
    }

    Color CenterColor(Automation::Engine* engine, const SChar* id)
    {
        const auto box = QueryBorderBox(engine, id);
        return InkAt(engine, (box.Left + box.Right) / 2, (box.Top + box.Bottom) / 2);
    }

    struct GalleryCase
    {
        const char* Name;
        void (*Run)(Automation::Engine*);
    };

    constexpr GalleryCase c_tests[] = {
        { "Sidebar_AppBarToggle_HidesTheWholePaneAndStaysBeforeTheLogo", [](Automation::Engine* engine) {
            const auto toggle = QueryBorderBox(engine, S("toggle_sidebar"));
            const auto logo = QueryBorderBox(engine, S("app_logo"));
            const auto height = QueryBorderDim(engine, S("content_scroll"), S("height"));
            DO(engine, "assert dock_left --in app_bar");
            DO(engine, "assert toggle_sidebar variant == ghost");
            DO(engine, "assert toggle_sidebar style.backgroundColor == \"#00000000\"");
            DO(engine, "assert toggle_sidebar style.borderColor == \"#00000000\"");
            CHECK(toggle.Right <= logo.Left);
            CHECK(logo.Right <= QueryBorderBox(engine, S("app_title")).Left);
            DO(engine, "click toggle_sidebar --in app_bar --wait");
            DO(engine, "assert sidebar missing");
            DO(engine, "assert toggle_sidebar label == \"Expand sidebar\"");
            CHECK(QueryBorderBox(engine, S("toggle_sidebar")).Left == toggle.Left);
            CHECK(QueryBorderBox(engine, S("app_logo")).Left == logo.Left);
            const auto content = QueryBorderBox(engine, S("content_scroll"));
            CHECK(content.Left == QueryBorderBox(engine, S("shell")).Right - content.Right);
            CHECK(QueryBorderDim(engine, S("content_scroll"), S("height")) == height);
            MaybeCapture(engine, S("01_overview_collapsed.png"));
            DO(engine, "click toggle_sidebar --in app_bar --wait");
            DO(engine, "assert toggle_sidebar label == \"Collapse sidebar\"");
            DO(engine, "assert nav_foot --in sidebar");
        } },
        { "Sidebar_AnimatedToggle_SlidesWithoutResizingThePane", [](Automation::Engine* engine) {
            DO(engine, "prefer motion full --wait");
            const auto workspaceX = [&] { return QueryBorderDim(engine, S("content_scroll"), S("x")); };
            const auto expanded = workspaceX();
            const auto width = QueryBorderDim(engine, S("sidebar"), S("width"));
            DO(engine, "click toggle_sidebar");
            DO(engine, "step 2");
            const auto closing = workspaceX();
            CHECK(closing < expanded);
            CHECK(QueryBorderDim(engine, S("sidebar"), S("width")) == width);
            DO(engine, "assert sidebar geometry.border.x < 0");
            MaybeCapture(engine, S("01_sidebar_closing.png"));
            DO(engine, "wait");
            DO(engine, "assert sidebar missing");
            const auto collapsed = workspaceX();
            CHECK(collapsed < closing);

            DO(engine, "key Primary+k");
            DO(engine, "step 2");
            const auto opening = workspaceX();
            CHECK(collapsed < opening && opening < expanded);
            DO(engine, "wait");
            CHECK(workspaceX() == expanded);
            DO(engine, "assert page_search state.keyboardFocus == active");

            DO(engine, "click toggle_sidebar");
            DO(engine, "step 1");
            DO(engine, "click toggle_sidebar");
            const auto reversed = workspaceX();
            CHECK(collapsed < reversed && reversed < expanded);
            DO(engine, "step 2");
            CHECK(workspaceX() > reversed);
            DO(engine, "wait");
            CHECK(workspaceX() == expanded);

            DO(engine, "prefer motion reduced --wait");
            DO(engine, "click toggle_sidebar");
            CHECK(workspaceX() == collapsed);
            DO(engine, "assert sidebar missing");
        } },
        { "Sidebar_SearchAndCollapse_PreservesTheSelectedPage", [](Automation::Engine* engine) {
            CHECK(QueryBorderDim(engine, S("nav_list"), S("width")) == QueryBorderDim(engine, S("sidebar"), S("width")));
            CHECK(QueryBorderBox(engine, S("--type scrollbar --in nav_list")).Right > QueryBorderBox(engine, S("nav_item:0")).Right);
            DO(engine, "assert search_shortcut --in page_search");
            const auto height = QueryBorderDim(engine, S("page_search"), S("height"));
            DO(engine, "type page_search sLiDe --wait");
            DO(engine, "assert search_shortcut missing");
            CHECK(QueryBorderDim(engine, S("page_search"), S("height")) == height);
            MaybeCapture(engine, S("01_search_filtered.png"));
            DO(engine, "assert --in nav_list --name Slider");
            CHECK(QueryCount(engine, S("query --in nav_list --type icon")) == 0);
            DO(engine, "assert --in nav_list --name Buttons missing");
            DO(engine, "key enter --wait");
            DO(engine, "assert sl_stage");
            const auto width = QueryBorderDim(engine, S("content_scroll"), S("width"));
            DO(engine, "click toggle_sidebar --wait");
            DO(engine, "assert sidebar missing");
            DO(engine, "assert sl_stage");
            CHECK(QueryBorderDim(engine, S("content_scroll"), S("width")) > width);
            DO(engine, "key Primary+k --wait");
            DO(engine, "assert page_search state.keyboardFocus == active");
            DO(engine, "assert page_search value == sLiDe");
            DO(engine, "click --in page_search __text_input_clear_button --wait");
            DO(engine, "assert search_shortcut --in page_search");
            DO(engine, "assert --in nav_list --name Buttons");
            MaybeCapture(engine, S("01_search_cleared.png"));
        } },
        { "Sidebar_ComponentSizeChanges_KeepAllRowsTheSameHeight", [](Automation::Engine* engine) {
            CHECK(QueryCount(engine, S("query --in nav_list --type icon")) == 11);
            CHECK(QueryCount(engine, S("query --in nav_groups --id section_icon")) == 9);
            DO(engine, "assert --in nav_item:1 --id section_icon icon == Color");
            DO(engine, "assert --in hero_studio --id __leading icon == Color");
            const auto checkRows = [&] {
                const auto height = QueryBorderDim(engine, S("nav_item:0"), S("height"));
                for (auto row : { S("nav_item:1"), S("--in nav_groups --name Controls"), S("--in nav_list --name Buttons") })
                    CHECK(QueryBorderDim(engine, row, S("height")) == height);
                const auto iconX = QueryBorderBox(engine, S("--in __item:1 --id section_icon")).Left;
                const auto labelX = QueryBorderBox(engine, S("--in __item:1 --id section_title")).Left;
                for (auto icon : { S("--in nav_item:0 --id section_icon"), S("--in nav_item:1 --id section_icon") })
                    CHECK(QueryBorderBox(engine, icon).Left == iconX);
                for (auto label : { S("--in nav_item:0 --id section_title"), S("--in nav_item:1 --id section_title") })
                    CHECK(QueryBorderBox(engine, label).Left == labelX);
                const auto* title = SingleResult(DO(engine,
                    "query --in nav_groups --id section_title --text Controls --fields data.fontSize,data.fontWeight,data.color"));
                const auto* data = Json::Get(title, S("data"));
                CHECK(Json::AsUInt(Json::Get(data, S("fontSize"))) == UI::Theme::FontSize());
                CHECK(Json::AsUInt(Json::Get(data, S("fontWeight"))) == 400);
                CHECK(JsonColor(Json::Get(data, S("color"))) == UI::Theme::GetColor(UI::Theme::ColorToken::Text));
            };
            checkRows();
            for (auto size : { UI::ComponentSize::Small, UI::ComponentSize::Large })
            {
                UI::Settings::SetDefaultComponentSize(size);
                DO(engine, "step 2");
                checkRows();
            }
            DO(engine, "prefer scale 1.25 --wait");
            checkRows();
        } },
        { "Sidebar_SectionGuide_EndsAtTheLastPageWithoutBranches", [](Automation::Engine* engine) {
            const auto checkSection = [&](const SChar* icon, const SChar* first, const SChar* last) {
                const auto box = QueryBorderBox(engine, icon);
                const auto firstRow = QueryBorderBox(engine, first);
                const auto lastRow = QueryBorderBox(engine, last);
                const auto x = (box.Left + box.Right) / 2;
                const auto start = (firstRow.Top + firstRow.Bottom) / 2;
                const auto end = (lastRow.Top + lastRow.Bottom) / 2;
                const auto line = InkAt(engine, x, start - 4);
                CHECK(line != InkAt(engine, x + 4, start));
                CHECK(line == InkAt(engine, x, start + 4));
                CHECK(line == InkAt(engine, x, end));
                CHECK(line != InkAt(engine, x + 4, end));
                CHECK(line != InkAt(engine, x, end + 4));
            };
            checkSection(S("--in __item:1 --id section_icon"), S("--in nav_list --name Text"), S("--in nav_list --name Icons"));
            DO(engine, "click --in nav_groups --name Foundations --wait");
            DO(engine, "assert --in __item:1 --id __content missing");
            DO(engine, "prefer scale 1.25 --wait");
            ScrollTo(engine, S("--in nav_list --name TableView"));
            checkSection(S("--in __item:8 --id section_icon"), S("--in nav_list --name ListView"), S("--in nav_list --name TableView"));
        } },
        { "Sidebar_CollapsedCategory_SearchOpensTheMatchingExample", [](Automation::Engine* engine) {
            CHECK(QueryCount(engine, S("query --in nav_list --type button")) == 36);
            DO(engine, "click --in nav_groups --name Controls --wait");
            DO(engine, "assert --in nav_list --name Buttons missing");
            DO(engine, "assert --in nav_list --name Slider");
            DO(engine, "type page_search \"radio group\" --wait");
            DO(engine, "key enter --wait");
            DO(engine, "assert title text == \"Selection Controls\"");
            DO(engine, "assert example_tabs activeIndex == 2");
            DO(engine, "assert stage_radio");
            DO(engine, "click --in page_search __text_input_clear_button --wait");
            DO(engine, "assert --in nav_groups --name Controls expanded == false");
            DO(engine, "click --in nav_groups --name Controls --wait");
            DO(engine, "assert --in nav_list --name \"Selection Controls\" behavior.selected == true");
            DO(engine, "click --in example_tabs --name Checkbox --wait");
            DO(engine, "assert stage_chk");
            DO(engine, "assert stage_radio missing");
        } },
        { "Sidebar_NarrowWindow_FloatsAndDismissesOnNavigation", [](Automation::Engine* engine) {
            DO(engine, "resize 420x720 --wait");
            DO(engine, "assert sidebar missing");
            CHECK(QueryBorderDim(engine, S("feat_card:0"), S("y")) == QueryBorderDim(engine, S("feat_card:1"), S("y")));
            MaybeCapture(engine, S("01_overview_narrow.png"));
            const auto width = QueryBorderDim(engine, S("content_scroll"), S("width"));
            DO(engine, "click toggle_sidebar --in app_bar --wait");
            DO(engine, "assert nav_foot --in sidebar");
            DO(engine, "click toggle_sidebar --wait");
            DO(engine, "assert sidebar missing");
            DO(engine, "key --action gallery.findPage --wait");
            DO(engine, "assert page_search state.keyboardFocus == active");
            CHECK(QueryBorderDim(engine, S("content_scroll"), S("width")) == width);
            DO(engine, "type Switch --wait");
            DO(engine, "key enter --wait");
            DO(engine, "assert sidebar missing");
            DO(engine, "assert sw_stage");
        } },
        { "Overview_ListMode_OpensSamplesAndKeepsTheChosenLayout", [](Automation::Engine* engine) {
            DO(engine, "click --in featured_mode __segment:1 --wait");
            CHECK(QueryBorderDim(engine, S("feat_card:0"), S("width")) == QueryBorderDim(engine, S("featured_grid"), S("width")));
            MaybeCapture(engine, S("01_overview_list.png"));
            DO(engine, "click feat_card:1 --wait");
            DO(engine, "assert sw_stage");
            DO(engine, "assert example_tabs activeIndex == 1");
            OpenPage(engine, PageId::Overview);
            DO(engine, "assert --in featured_mode __segment:1 behavior.selected == true");
            DO(engine, "click hero_studio --wait");
            DO(engine, "assert studio_settings");
        } },
        { "Overview_ThemeSwitch_ShowsFeaturedGridAndSettingsModal", [](Automation::Engine* engine) {
            DO(engine, "assert stop_sharing missing");
            DO(engine, "assert overview_hero geometry.border.width > 100");
            CHECK(QueryBorderDim(engine, S("hero_studio"), S("width")) < QueryBorderDim(engine, S("overview_hero"), S("width")) / 2);
            DO(engine, "assert featured_grid geometry.border.width > 100");
            CHECK(CenterColor(engine, S("app_bar")) == UI::Theme::GetColor(UI::Theme::ColorToken::Background));
            MaybeCapture(engine, S("01_overview_dark.png"));

            DO(engine, "click bar_theme --wait");
            CHECK(CenterColor(engine, S("app_bar")) == UI::Theme::GetColor(UI::Theme::ColorToken::Background));
            MaybeCapture(engine, S("01_overview_light.png"));
            DO(engine, "click bar_theme --wait");

            DO(engine, "click bar_studio --wait");
            DO(engine, "assert settings_modal open == true");
            DO(engine, "assert settings_title text == Settings");
            DO(engine, "assert settings_close variant == ghost");
            const auto close = QueryBorderBox(engine, S("settings_close"));
            const auto theme = QueryBorderBox(engine, S("sp_theme"));
            CHECK(close.Top < theme.Top && close.Right == theme.Right);
            DO(engine, "assert sp_corners labelSide == left");
            for (const auto* control : { S("sp_size"), S("sp_accent"), S("sp_backdrop"), S("sp_surface") })
                CHECK(QueryBorderBox(engine, control).Left == theme.Left);
            const auto divider = QueryBorderBox(engine, S("sp_div")).Top;
            CHECK(QueryBorderBox(engine, S("sp_accent")).Top < divider && divider < QueryBorderBox(engine, S("sp_backdrop")).Top);
            MaybeCapture(engine, S("02_settings_dark.png"));
            ChooseSetting(engine, S("sp_surface"), S("Glass"));
            DO(engine, "assert settings_modal style.backdropShader == true");
            ChooseSetting(engine, S("sp_surface"), S("Solid"));
            DO(engine, "assert settings_modal style.backdropShader == false");
            DO(engine, "click sp_shadows --wait");
            ChooseSetting(engine, S("sp_theme"), S("Light"));
            ChooseSetting(engine, S("sp_size"), S("Small"));
            const Color selection = CenterColor(engine, S("nav_item:0"));
            DO(engine, "click sp_accent --wait");
            DO(engine, "click __preset:2 --wait");
            DO(engine, "key tab --wait");
            DO(engine, "key enter --wait");
            CHECK(CenterColor(engine, S("nav_item:0")) == selection);
            DO(engine, "assert sp_accent expanded == false");
            MaybeCapture(engine, S("02_settings_light.png"));
            DO(engine, "click settings_close --wait");
            DO(engine, "assert settings_modal missing");
            DO(engine, "assert bar_studio state.keyboardFocus == hot");
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "assert --in seg_theme --name Light behavior.selected == true");
            DO(engine, "assert --in seg_size --name Small behavior.selected == true");
            DO(engine, "assert swatch:2 toggled == true");
            DO(engine, "assert tog_shadows on == false");
        } },
        { "ThemeStudio_Roundness_ScalesControlsAndSurfacesAcrossThemes", [](Automation::Engine* engine) {
            DO(engine, "prefer scale 1.25");
            OpenPage(engine, PageId::ComboBox);
            CHECK(QueryBox(engine, S("stage_cb")).Radius == UI::ToPhysical(UI::ControlCornerRadius()));
            DO(engine, "click bar_studio --wait");
            DO(engine, "click sp_roundness --wait");
            DO(engine, "key end --wait");
            DO(engine, "key escape --wait");
            const auto trigger = QueryBox(engine, S("stage_cb"));
            CHECK(trigger.Radius >= trigger.Height / 2);
            DO(engine, "click stage_cb --wait");
            DO(engine, "hover __row:1 --wait");
            const auto popup = QueryBox(engine, S("stage_cb_pop"));
            const auto row = QueryBox(engine, S("__row:1"));
            const i32 inset = row.X - popup.X;
            CHECK(inset == UI::ToPhysical((u16)3) && row.Y - popup.Y == inset);
            const u16 panelRadius = UI::PanelCornerRadius();
            CHECK(row.Radius == UI::ToPhysical((u16)(panelRadius - 3)) && popup.Radius == UI::ToPhysical(panelRadius));
            CHECK(QueryBox(engine, S("__label --in __row:1")).X - row.X >= 10);
            MaybeCapture(engine, S("roundness_picker.png"));
            DO(engine, "key escape --wait");
            DO(engine, "click bar_theme --wait");
            OpenPage(engine, PageId::Modal);
            DO(engine, "click btn_open_modal --wait");
            CHECK(QueryBox(engine, S("gal_info_modal")).Radius == popup.Radius);
            MaybeCapture(engine, S("roundness_modal.png"));
            DO(engine, "key escape --wait");
            DO(engine, "click --in example_tabs --name Sheet --wait");
            DO(engine, "click ctrl_sh_side --wait");
            DO(engine, "click --in ctrl_sh_side_popup --text Bottom --wait");
            DO(engine, "click btn_open_sheet --wait");
            const auto* sheet = SingleResult(DO(engine, "query gal_sheet --fields style.borderRadius"));
            const auto* corners = Json::Get(Json::Get(sheet, S("style")), S("borderRadius"));
            if (CHECK(Json::IsArray(corners) && corners->ArrayValue.Count == 4))
            {
                for (u32 i = 0; i < 4; ++i)
                    CHECK(RoundToPixel(UI::ToPhysical((f32)Json::AsNumber(&corners->ArrayValue.Items[i], -1))) == (i < 2 ? popup.Radius : 0));
            }
            MaybeCapture(engine, S("roundness_sheet.png"));
            DO(engine, "key escape --wait");
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "assert roundness value == 320");
            CHECK(QueryBox(engine, S("studio_settings")).Radius == popup.Radius);
            DO(engine, "click tog_corners --wait");
            DO(engine, "assert roundness behavior.disabled == true");
            DO(engine, "assert studio_settings style.borderRadius == 0");
            DO(engine, "click tog_corners --wait");
            CHECK(QueryBox(engine, S("studio_settings")).Radius == popup.Radius);
            DO(engine, "click roundness --wait");
            DO(engine, "key home --wait");
            DO(engine, "assert studio_settings style.borderRadius == 0");
            DO(engine, "assert btn_reset_theme style.borderRadius == 0");
            DO(engine, "key page-up --wait");
            CHECK(QueryBox(engine, S("studio_settings")).Radius == UI::ToPhysical((u16)3));
            DO(engine, "click custom_accent --wait");
            CHECK(QueryBox(engine, S("__hue")).Radius == UI::ToPhysical((u16)2));
            DO(engine, "key escape --wait");
            DO(engine, "click btn_reset_theme --wait");
            DO(engine, "assert roundness value == 100");
            CHECK(QueryBox(engine, S("studio_settings")).Radius == UI::ToPhysical((u16)10));
        } },
        { "ThemeStudio_RoundnessPresets_KeepHighlightsInsideThePanel", [](Automation::Engine* engine) {
            DO(engine, "prefer motion reduced");
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "click --in seg_size --text Small --wait");
            ScrollTo(engine, S("roundness_presets"));
            DO(engine, "assert --in roundness_presets --name Default toggled == true");
            const auto small = QueryBox(engine, S("default --in roundness_presets"));
            DO(engine, "click square --in roundness_presets --wait");
            DO(engine, "assert roundness value == 0");
            DO(engine, "assert roundness_presets style.borderRadius == 0");
            CHECK(QueryBox(engine, S("square --in roundness_presets")).Radius == 0);
            DO(engine, "key tab --wait");
            DO(engine, "key space --wait");
            DO(engine, "assert roundness value == 100");
            DO(engine, "click bar_theme --wait");
            ScrollTo(engine, S("seg_size"));
            DO(engine, "click --in seg_size --text Large --wait");
            ScrollTo(engine, S("roundness_presets"));
            DO(engine, "click max --in roundness_presets --wait");
            DO(engine, "assert roundness value == 320");
            const auto panel = QueryBox(engine, S("roundness_presets"));
            const auto last = QueryBox(engine, S("max --in roundness_presets"));
            const i32 inset = last.Y - panel.Y;
            CHECK(last.Height > small.Height && last.Radius == last.Height / 2);
            CHECK(inset > 0 && panel.X + panel.Width - last.X - last.Width == inset);
            CHECK(panel.Radius == last.Radius + inset);
            MaybeCapture(engine, S("roundness_presets.png"));
            DO(engine, "click tog_corners --wait");
            DO(engine, "assert --in roundness_presets --name Max behavior.disabled == true");
        } },
        { "SettingsModal_CustomAccent_PreviewsCancelsAndSyncsWithStudio", [](Automation::Engine* engine) {
            DO(engine, "click bar_studio --wait");
            DO(engine, "click sp_accent --wait");
            MaybeCapture(engine, S("02_settings_picker.png"));
            EnterPickerColor(engine, S("#336699"));
            DO(engine, "assert sp_accent value == \"#336699ff\"");
            DO(engine, "click sp_accent --wait");
            DO(engine, "click __preset:3 --wait");
            DO(engine, "key Escape --wait");
            DO(engine, "assert settings_modal open == true");
            DO(engine, "assert sp_accent value == \"#336699ff\"");
            DO(engine, "key Escape --wait");
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "assert custom_accent value == \"#336699ff\"");
        } },
        { "SettingsModal_NarrowWindow_StacksLabelsAndKeepsCloseVisible", [](Automation::Engine* engine) {
            DO(engine, "resize 420x620 --wait");
            DO(engine, "click toggle_sidebar --wait");
            DO(engine, "click bar_studio --wait");
            const auto label = QueryBorderBox(engine, S("label --in theme_row"));
            const auto theme = QueryBorderBox(engine, S("sp_theme"));
            CHECK(label.Top < theme.Top && label.Left == theme.Left);
            ChooseSetting(engine, S("sp_backdrop"), S("Frost"));
            MaybeCapture(engine, S("02_settings_narrow.png"));
            DO(engine, "click sp_shadows --wait");
            DO(engine, "click settings_close --wait");
            DO(engine, "assert settings_modal missing");
        } },
        { "ThemeStudio_WindowMaterial_SyncsWithSettingsModalAndResets", [](Automation::Engine* engine) {
            NarrowViewport(engine);
            DO(engine, "click toggle_sidebar --wait");
            DO(engine, "click bar_studio --wait");
            ChooseSetting(engine, S("sp_size"), S("Large"));
            ChooseSetting(engine, S("sp_backdrop"), S("Frost"));
            DO(engine, "key Escape --wait");
            DO(engine, "assert settings_modal missing");
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "assert --in seg_backdrop --name Frost behavior.selected == true");
            DO(engine, "assert --in seg_surface --name Solid behavior.selected == true");
            DO(engine, "click --in seg_backdrop --text Subtle --wait");
            DO(engine, "click toggle_sidebar --wait");
            DO(engine, "click bar_studio --wait");
            DO(engine, "assert sp_backdrop selectedLabel == Subtle");
            ChooseSetting(engine, S("sp_backdrop"), S("Layered"));
            DO(engine, "key Escape --wait");
            DO(engine, "key Escape --wait");
            DO(engine, "assert --in seg_backdrop --name Layered behavior.selected == true");
            ScrollTo(engine, S("btn_reset_theme"));
            DO(engine, "click btn_reset_theme --wait");
            DO(engine, "assert --in seg_backdrop --name Solid behavior.selected == true");
        } },
        { "ThemeStudio_BackdropPresets_KeepEditsPerMaterialAndReset", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "assert backdrop_adjustments missing");
            DO(engine, "click --in seg_backdrop --text Frost --wait");
            DO(engine, "click backdrop_tint --wait");
            EnterPickerColor(engine, S("#336699"));
            DO(engine, "click backdrop_opacity --wait");
            DO(engine, "key end --wait");
            DO(engine, "click backdrop_fallback --wait");
            EnterPickerColor(engine, S("#112233"));
            DO(engine, "click --in seg_backdrop --text Subtle --wait");
#if S_PLATFORM_MACOS
            DO(engine, "assert backdrop_opacity value == 0.5");
            DO(engine, "prefer theme light --wait");
            DO(engine, "assert backdrop_opacity value > 0.59");
            DO(engine, "click --in seg_backdrop --text Layered --wait");
            DO(engine, "assert backdrop_opacity value > 0.29");
            DO(engine, "assert backdrop_opacity value < 0.31");
            DO(engine, "click backdrop_opacity --wait");
            DO(engine, "key home --wait");
            DO(engine, "prefer theme dark --wait");
            DO(engine, "assert backdrop_opacity value == 0");
            DO(engine, "click reset_backdrop --wait");
            DO(engine, "assert backdrop_opacity value == 0.25");
            DO(engine, "click --in seg_backdrop --text Subtle --wait");
#else
            DO(engine, "assert backdrop_opacity value == 0");
#endif
            DO(engine, "assert theme_backdrop_tint behavior.disabled == true");
            DO(engine, "assert theme_backdrop_fallback behavior.disabled == true");
            DO(engine, "click backdrop_opacity --wait");
            DO(engine, "key end --wait");
            DO(engine, "click --in seg_backdrop --text Frost --wait");
            DO(engine, "assert backdrop_tint value == \"#336699ff\"");
            DO(engine, "assert backdrop_opacity value == 1");
            DO(engine, "assert backdrop_fallback value == \"#112233ff\"");
            DO(engine, "click reset_backdrop --wait");
            DO(engine, "assert --in seg_backdrop --name Frost behavior.selected == true");
            DO(engine, "assert backdrop_opacity value == 0");
            DO(engine, "assert theme_backdrop_tint behavior.disabled == true");
            DO(engine, "assert theme_backdrop_fallback behavior.disabled == true");
            DO(engine, "click --in seg_backdrop --text Subtle --wait");
            DO(engine, "assert backdrop_opacity value == 1");
            DO(engine, "click btn_reset_theme --wait");
            DO(engine, "assert backdrop_adjustments missing");
            DO(engine, "click --in seg_backdrop --text Subtle --wait");
#if S_PLATFORM_MACOS
            DO(engine, "assert backdrop_opacity value == 0.5");
#else
            DO(engine, "assert backdrop_opacity value == 0");
#endif
        } },
        { "ThemeStudio_Navigation_ShowsTokenGrid", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "assert surface_playground missing");
            DO(engine, "assert tokens:0 geometry.border.width > 100");
            DO(engine, "assert tok:7");
            MaybeCapture(engine, S("03_theme_studio.png"));
        } },
        { "CustomShaders_SurfacePlayground_SharesAppearanceWithThemeStudio", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "click --in seg_surface --text Frost --wait");
            OpenPage(engine, PageId::CustomShaders);
            DO(engine, "assert --in seg_surface --name Frost behavior.selected == true");
            DO(engine, "assert studio_card geometry.border.width > 100");
            DO(engine, "assert studio_card style.backdropShader == true");
            MaybeCapture(engine, S("15_playground_frost.png"));
            DO(engine, "click --in seg_surface --text Glass --wait");
            DO(engine, "assert studio_card style.backdropShader == true");
            MaybeCapture(engine, S("15_playground_glass_dark.png"));
            DO(engine, "click bar_theme --wait");
            MaybeCapture(engine, S("15_playground_glass_light.png"));
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "assert --in seg_surface --name Glass behavior.selected == true");
            OpenPage(engine, PageId::CustomShaders);
            DO(engine, "click --in seg_surface --text Solid --wait");
            DO(engine, "assert studio_card style.backdropShader == false");
        } },
        { "CustomShaders_SurfacePlayground_KeepsPositionAcrossPresets", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::CustomShaders);
            DO(engine, "assert scene_bloom");
            const auto card = [&](const SChar* dim) { return QueryBorderDim(engine, S("studio_card"), dim); };
            const u64 x = card(S("x")), y = card(S("y"));
            DO(engine, "drag scene_canvas --by 150,-36 --wait");
            DO(engine, "click --in seg_surface --text Frost --wait");
            DO(engine, "click --in scene_background --text Pacific --wait");
            DO(engine, "assert scene_pacific");
            DO(engine, "click --in seg_surface --text Glass --wait");
            CHECK(card(S("x")) == x + 150 && card(S("y")) == y - 36);
            MaybeCapture(engine, S("15_playground_pacific.png"));
            DO(engine, "drag scene_canvas --by -30,16 --wait");
            CHECK(card(S("x")) == x + 120 && card(S("y")) == y - 20);
            DO(engine, "click --in scene_shape --text Circle --wait");
            CHECK(card(S("width")) == card(S("height")));
            DO(engine, "click --in scene_shape --text Pill --wait");
            DO(engine, "assert studio_card geometry.border.height < 100");
            DO(engine, "click --in scene_background --text Photo --wait");
            DO(engine, "assert scene_photo data.ready == true");
            CHECK(QueryBorderDim(engine, S("scene_photo"), S("width")) >= QueryBorderDim(engine, S("scene_canvas"), S("width")));
            MaybeCapture(engine, S("15_playground_photo.png"));
            DO(engine, "prefer scale 1.25");
            DO(engine, "click --in scene_background --text Bloom --wait");
            DO(engine, "assert scene_bloom");
            MaybeCapture(engine, S("15_playground_pill.png"));
            DO(engine, "click --in seg_surface --text Frost --wait");
            MaybeCapture(engine, S("15_playground_pill_frost.png"));
            DO(engine, "prefer scale 1");
            DO(engine, "click scene_center --wait");
            DO(engine, "click --in scene_shape --text Card --wait");
            CHECK(card(S("x")) == x && card(S("y")) == y);
        } },
        { "CustomShaders_MaterialVariants_FollowSelectionAndResetIndependently", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::CustomShaders);
            DO(engine, "click --in seg_surface --text Frost --wait");
            DO(engine, "click --in material_variant --text Light --wait");
            DO(engine, "assert blur_sigma value == 12");
            DO(engine, "click --in seg_surface --text Glass --wait");
            DO(engine, "assert --in material_variant --name Light behavior.selected == true");
            DO(engine, "assert blur_sigma value == 1.5");
            DO(engine, "click --in seg_surface --text Frost --wait");
            DO(engine, "click --in material_variant --text Regular --wait");
            DO(engine, "assert blur_sigma value == 30");
            NarrowViewport(engine, S("material_variant"));
            DO(engine, "click --in material_variant --text Heavy --wait");
            DO(engine, "assert blur_sigma value > 30");
            ScrollTo(engine, S("blur_sigma"));
            DO(engine, "click blur_sigma --wait");
            DO(engine, "key home --wait");
            CHECK(UI::Materials::GetFrostPreset(UI::MaterialVariant::Heavy).BlurSigma == 0);
            ScrollTo(engine, S("reset_preset"));
            DO(engine, "click reset_preset --wait");
            CHECK(UI::Materials::GetFrostPreset(UI::MaterialVariant::Heavy) == UI::FrostStyle::Heavy());
            CHECK(UI::Materials::GetFrostPreset() == UI::FrostStyle{});
        } },
        { "CustomShaders_Glass_AppliesPresetsAndReusesTextures", [](Automation::Engine* engine) {
            const auto checkTextureReuse = [engine] {
                DO(engine, "perf --reset");
                DO(engine, "step 2");
                DO(engine, "perf shader.surfaceCreates == 0");
                DO(engine, "perf shader.surfaceReuses > 0");
            };
            OpenPage(engine, PageId::CustomShaders);
            DO(engine, "click --in seg_surface --text Glass --wait");
            DO(engine, "click --in scene_background --text Pacific --wait");
            DO(engine, "click prism --wait");
            DO(engine, "assert highlight value == 1.5");
            checkTextureReuse();
            DO(engine, "drag scene_canvas --by 140,-40 --wait");
            DO(engine, "click --in material_variant --text Light --wait");
            DO(engine, "assert highlight value < 1");
            checkTextureReuse();
            MaybeCapture(engine, S("15_glass_clear.png"));
            DO(engine, "click --in material_variant --text Heavy --wait");
            DO(engine, "assert blur_sigma value > 4");
            MaybeCapture(engine, S("15_glass_heavy.png"));
            DO(engine, "prefer theme light");
            NarrowViewport(engine, S("glass_tools"));
            DO(engine, "click diffuse --wait");
            DO(engine, "assert tint_opacity value == 0");
            DO(engine, "assert blur_sigma value < 10");
            ScrollTo(engine, S("scene_canvas"));
            MaybeCapture(engine, S("15_glass_narrow.png"));
        } },
        { "CustomShaders_SurfacePresets_KeepEditsAndInheritThemeDefaults", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::CustomShaders);
            DO(engine, "assert tint_opacity missing");
            DO(engine, "click --in seg_surface --text Frost --wait");
            ScrollTo(engine, S("tint_opacity"));
            DO(engine, "click tint_opacity --wait");
            DO(engine, "key end --wait");
            DO(engine, "click tint_color --wait");
            DO(engine, "click __area --wait");
            DO(engine, "assert theme_tint behavior.disabled == false");
            DO(engine, "key escape --wait");
            DO(engine, "assert theme_tint behavior.disabled == true");
            DO(engine, "click tint_color --wait");
            EnterPickerColor(engine, S("#00FF00"));
            DO(engine, "assert tint_color expanded == false");
            DO(engine, "assert tint_color value == \"#00ff00ff\"");
            CHECK(CenterColor(engine, S("studio_card")) == Color(0x00ff00));
            DO(engine, "click theme_tint --wait");
            DO(engine, "assert theme_tint behavior.disabled == true");
            DO(engine, "click --in seg_surface --text Glass --wait");
            DO(engine, "assert luminosity missing");
            DO(engine, "click refraction --wait");
            DO(engine, "key end --wait");
            DO(engine, "assert refraction value == 1");
            DO(engine, "key home --wait");
            const auto tint = UI::Materials::GetGlassPreset().TintOpacity;
            DO(engine, "click bar_theme --wait");
            CHECK(UI::Materials::GetGlassPreset().TintOpacity == tint);
            DO(engine, "assert refraction value == 0");
            DO(engine, "click --in seg_surface --text Frost --wait");
            DO(engine, "assert tint_opacity value == 1");
            DO(engine, "assert luminosity value > 0.84");
            DO(engine, "click reset_preset --wait");
            DO(engine, "assert tint_opacity value < 0.07");
            DO(engine, "click --in seg_surface --text Glass --wait");
            DO(engine, "assert refraction value == 0");
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "click btn_reset_theme --wait");
            OpenPage(engine, PageId::CustomShaders);
            DO(engine, "assert tint_opacity missing");
            DO(engine, "click --in seg_surface --text Glass --wait");
            CHECK(UI::Materials::GetGlassPreset() == UI::GlassStyle{});
        } },
        { "CustomShaders_CompactGlassPill_MovesBetweenBrightAndDarkBackdrops", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::CustomShaders);
            DO(engine, "prefer motion full --wait");
            DO(engine, "click --in seg_surface --text Glass --wait");
            DO(engine, "click --in material_variant --text Light --wait");
            DO(engine, "click --in scene_shape --text Pill --wait");
            DO(engine, "click --in scene_background --text Split --wait");
            DO(engine, "assert studio_card geometry.border.height <= 64");
            DO(engine, "assert --in studio_card --id scene_icon");
            DO(engine, "assert scene_title text == \"Search music\"");
            DO(engine, "drag scene_canvas --by -185,0 --wait");
            const auto surface = [&] {
                const auto box = QueryBorderBox(engine, S("studio_card"));
                return InkAt(engine, box.Left + 40, (box.Top + box.Bottom) / 2).R;
            };
            DO(engine, "prefer theme light --wait");
            CHECK(surface() > 220);
            DO(engine, "prefer theme dark --wait");
            const auto bright = surface();
            CHECK(bright > 170 && bright < 200);
            MaybeCapture(engine, S("glass_pill_bright.png"));
            DO(engine, "drag scene_canvas --by 370,0 --wait");
            CHECK(surface() < 35);
            MaybeCapture(engine, S("glass_pill_dark.png"));
            DO(engine, "prefer theme light --wait");
            const auto dim = surface();
            CHECK(dim > 65 && dim < 110);
            DO(engine, "click scene_center --wait");
            DO(engine, "click scene_play");
            DO(engine, "wait");
            DO(engine, "click scene_play --wait");
        } },
        { "CustomShaders_SurfacePlayground_RespectsMotionPreference", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::CustomShaders);
            DO(engine, "assert scene_play behavior.disabled == true");
            DO(engine, "prefer motion full --wait");
            DO(engine, "click scene_play --wait");
            const auto backdropX = [&] { return QueryBorderDim(engine, S("scene_bloom"), S("x")); };
            const u64 start = backdropX();
            DO(engine, "step 20");
            CHECK(backdropX() != start);
            DO(engine, "click scene_play --wait");
            const u64 paused = backdropX();
            DO(engine, "step 20");
            CHECK(backdropX() == paused);
            DO(engine, "click scene_play --wait");
            DO(engine, "prefer motion reduced --wait");
            DO(engine, "assert scene_play behavior.disabled == true");
            const u64 still = backdropX();
            DO(engine, "step 20");
            CHECK(backdropX() == still);
            NarrowViewport(engine, S("scene_canvas"));
            CHECK(QueryBorderDim(engine, S("studio_card"), S("width")) < QueryBorderDim(engine, S("scene_canvas"), S("width")));
            MaybeCapture(engine, S("15_playground_narrow.png"));
        } },
        { "Automation_CopyPrompt_CopiesDisplayedInstructions", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Automation);
            DO(engine, "assert agent_connection label == \"Not sharing\"");
            MaybeCapture(engine, S("automation.png"));
            DO(engine, "click copy_prompt");
            const auto scratch = SArena_BeginScratch();
            const auto* text = Clipboard::GetText(scratch.Arena);
            if (CHECK(text && Contains(text, S("LoopUI Gallery"))))
                CHECK(IsText(Json::Get(SingleResult(DO(engine, "query agent_prompt --fields text")), S("text")), text));
            SArena_EndScratch(scratch);
        } },
        { "Text_Navigation_ShowsScaleAndRichText", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Text);
            DO(engine, "assert txt_stage geometry.border.width > 100");
            DO(engine, "assert txt_scale_card geometry.border.width > 100");
            DO(engine, "assert stage_rich geometry.border.width > 100");
            MaybeCapture(engine, S("04_text.png"));
        } },
        { "Markdown_Stream_RebuildsTheDocument", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Markdown);
            MaybeCapture(engine, S("04_markdown.png"));
            const i32 height = QueryBorderBox(engine, S("stage_markdown")).Bottom;
            DO(engine, "click ctrl_md_stream");
            DO(engine, "step 60");
            const i32 partial = QueryBorderBox(engine, S("stage_markdown")).Bottom;
            CHECK(partial > 0 && partial < height);
            MaybeCapture(engine, S("04_markdown_stream.png"));
            DO(engine, "wait");
            CHECK(QueryBorderBox(engine, S("stage_markdown")).Bottom == height);
            DO(engine, "scroll content_scroll --by 0,5000 --wait");
            MaybeCapture(engine, S("04_markdown_end.png"));
        } },
        { "Markdown_Editing_FormatsFromTheKeyboardAndButtons", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Markdown);
            DO(engine, "click --in ctrl_md_mode --text WYSIWYG --wait");
            DO(engine, "click stage_markdown --offset 80,60");
            DO(engine, "key --action edit.moveDocumentStart");
            MaybeCapture(engine, S("04_markdown_edit.png"));
            DO(engine, "key --action markdown.heading3");
            DO(engine, "assert stage_markdown value contains '### Release notes'");
            DO(engine, "click ctrl_md_heading");
            DO(engine, "assert stage_markdown value contains '## Release notes'");
            DO(engine, "click --in ctrl_md_mode --text Source --wait");
            MaybeCapture(engine, S("04_markdown_source.png"));
            DO(engine, "assert stage_markdown value contains '## Release notes'");
            DO(engine, "click --in ctrl_md_mode --text Read --wait");
            DO(engine, "assert stage_markdown text contains '## Release notes'");
        } },
        { "ChatView_Reply_StreamsAtTheEndAndHistoryLoadsAbove", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::ChatView);
            DO(engine, "wait");
            DO(engine, "assert stage_chat atEnd == true");
            DO(engine, "assert chat_latest missing");
            MaybeCapture(engine, S("04_chat.png"));
            DO(engine, "type chat_draft \"How do I follow a reply?\"");
            DO(engine, "key enter");
            DO(engine, "step 20");
            DO(engine, "assert --in stage_chat --id running exists");
            DO(engine, "step 90");
            DO(engine, "assert stage_chat count == 33");
            DO(engine, "assert stage_chat atEnd == true");
            DO(engine, "prefer theme light");
            MaybeCapture(engine, S("04_chat_stream.png"));
            DO(engine, "scroll stage_chat --by 0,-120");
            DO(engine, "step 30");
            DO(engine, "assert stage_chat atEnd == false");
            MaybeCapture(engine, S("04_chat_scrolled.png"));
            DO(engine, "click chat_stop --wait");
            DO(engine, "assert chat_send");
            DO(engine, "scroll stage_chat --by 0,-10000 --wait");
            DO(engine, "assert stage_chat count > 33");
            DO(engine, "assert chat_loaded text contains 'messages loaded'");
            DO(engine, "click chat_latest --wait");
            DO(engine, "assert stage_chat atEnd == true");
            DO(engine, "click stage_chat --offset 4,40 --button right --wait");
            DO(engine, "assert chat_copy behavior.disabled == true");
            DO(engine, "click chat_select_all --wait");
            DO(engine, "assert stage_chat hasSelection == true");
            DO(engine, "assert stage_chat atEnd == true");
            MaybeCapture(engine, S("04_chat_selected.png"));
            DO(engine, "click --in __row:1202 --type accordionHeader --wait");
            DO(engine, "assert --in __row:1202 --id output exists");
            DO(engine, "assert stage_chat atEnd == false");
            MaybeCapture(engine, S("04_chat_tool.png"));
        } },
        { "Icons_FilterByFolder_SelectsMatchingIcon", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Icons);
            DO(engine, "assert icons_grid geometry.border.width > 100");
            DO(engine, "assert icons_grid columns == 5");
            const u32 built = QueryCount(engine, S("query --type gridViewItem --in icons_grid"));
            CHECK(built > 0 && built < (u32)Icons::Id::Count - 1);
            MaybeCapture(engine, S("05_icons.png"));
            DO(engine, "scroll icons_grid --by 0,5000 --wait");
            DO(engine, "assert icons_grid firstVisibleItem > 0");
            DO(engine, "assert --in icons_grid --id __item:1 missing");
            MaybeCapture(engine, S("05_icons_end.png"));
            DO(engine, "type icon_search Folder --wait");
            DO(engine, "assert icons_grid firstVisibleItem == 0");
            DO(engine, "assert icons_count text contains \"of\"");
            SChar clickFolder[64];
            SStr_Format(clickFolder, S("click --in icons_grid __item:%u --wait"), (u32)Icons::Id::Folder);
            Do(engine, clickFolder, __LINE__);
            DO(engine, "assert icon_sel_pill geometry.border.width > 40");
            DO(engine, "assert sel_code text == \"UI::IconId::Folder\"");
            const auto scratch = SArena_BeginScratch();
            const auto* copied = Clipboard::GetText(scratch.Arena);
            CHECK(copied && SStr_Compare(copied, S("UI::IconId::Folder")) == 0);
            SArena_EndScratch(scratch);
            MaybeCapture(engine, S("06_icons_filtered.png"));
            DO(engine, "type icon_search zzzz --wait");
            DO(engine, "assert icons_empty");
            DO(engine, "click --in icons_empty --name \"Clear filter\" --wait");
            DO(engine, "assert --in icons_grid --id __item:1 exists");
            DO(engine, "resize 420x720 --wait");
            DO(engine, "assert icons_grid columns == 2");
            DO(engine, "assert sel_code text == \"UI::IconId::Folder\"");
            MaybeCapture(engine, S("06_icons_narrow.png"));
        } },
        { "Button_LiveControls_ToggleLoading", [](Automation::Engine* engine) {
            DO(engine, "click feat_card:0 --wait");
            DO(engine, "assert btn_stage geometry.border.width > 100");
            DO(engine, "click stage_btn --wait");
            DO(engine, "assert btn_clicks text == \"Clicked 1 time(s)\"");
            DO(engine, "click ctrl_btn_ld --wait");
            DO(engine, "assert ctrl_btn_ld on == true");
            MaybeCapture(engine, S("07_button_story.png"));
            DO(engine, "click ctrl_btn_ld --wait");
            DO(engine, "assert ctrl_btn_ld on == false");
        } },
        { "Playground_TabAndWindowChanges_KeepPropertiesWithThePreview", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Button);
            CHECK(QueryBorderBox(engine, S("btn_stage")).Right < QueryBorderBox(engine, S("story_controls")).Left);
            DO(engine, "click ctrl_btn_var --wait");
            DO(engine, "click --in ctrl_btn_var_popup --text Outline --wait");
            DO(engine, "assert stage_btn variant == outline");
            DO(engine, "click --in example_tabs --name \"Segmented Button\" --wait");
            DO(engine, "assert stage_seg");
            DO(engine, "assert ctrl_btn_var missing");
            DO(engine, "click --in example_tabs --name Button --wait");
            DO(engine, "assert stage_btn variant == outline");
            DO(engine, "assert ctrl_btn_var selectedLabel == Outline");
            DO(engine, "resize 420x780 --wait");
            CHECK(QueryBorderBox(engine, S("btn_stage")).Bottom < QueryBorderBox(engine, S("story_controls")).Top);
            CHECK(QueryBorderDim(engine, S("btn_stage"), S("width")) == QueryBorderDim(engine, S("story_controls"), S("width")));
            DO(engine, "click ctrl_btn_dis --wait");
            DO(engine, "assert ctrl_btn_dis on == true");
            MaybeCapture(engine, S("07_button_narrow.png"));
        } },
        { "Playground_NotificationTabs_SwitchBetweenAlertAndToast", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::AlertBanner);
            DO(engine, "click ctrl_al_ban --wait");
            DO(engine, "assert stage_banner");
            DO(engine, "click --in example_tabs --name Toast --wait");
            DO(engine, "assert tst_stage");
            DO(engine, "assert story_controls missing");
            DO(engine, "click --in example_tabs --name \"Alert & Banner\" --wait");
            DO(engine, "assert stage_banner");
        } },
        { "TextEditor_WhitespaceControl_SelectsBoundary", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::TextEditor);
            DO(engine, "assert ed_stage geometry.border.width > 100");
            DO(engine, "click --in ctrl_ed_whitespace --text Boundary --wait");
            DO(engine, "assert --in ctrl_ed_whitespace --name Boundary behavior.selected == true");
            MaybeCapture(engine, S("08_text_editor.png"));
        } },
        { "Featured_CalendarCard_OpensDateCalendar", [](Automation::Engine* engine) {
            DO(engine, "click feat_card:5 --wait");
            DO(engine, "assert cal_stage geometry.border.width > 100");
            MaybeCapture(engine, S("09_date_calendar.png"));
        } },
        { "Tabs_PageTransitions_AnimateOnlyWhenSelected", [](Automation::Engine* engine) {
            DO(engine, "prefer motion full --wait");
            OpenPage(engine, PageId::Tabs);
            DO(engine, "click __tabs_item:3");
            DO(engine, "assert tab_body text contains \"Workspace defaults\"");
            DO(engine, "assert __tabs_transition style.opacity == 1");
            DO(engine, "assert __tabs_transition geometry.transform.translateX == 0");
            DO(engine, "click --in ctrl_tabs_transition --text Fade --wait");
            const auto panel = QueryBox(engine, S("tab_panel"));
            const auto body = QueryBox(engine, S("tab_body"));
            DO(engine, "click __tabs_item:2");
            DO(engine, "assert tab_body text contains \"Latest commits\"");
            DO(engine, "assert __tabs_transition geometry.transform.translateX == 0");
            DO(engine, "assert __tabs_transition style.opacity < 1");
            MaybeCapture(engine, S("10_fade.png"));
            const auto mid = QueryBox(engine, S("tab_panel"));
            CHECK(mid.X == panel.X && mid.Y == panel.Y && mid.Width == panel.Width && mid.Height == panel.Height);
            const auto text = QueryBox(engine, S("tab_body"));
            CHECK(text.X == body.X && text.Y == body.Y && text.Height == body.Height);
            DO(engine, "step 1 --delta-us 82333");
            DO(engine, "assert __tabs_transition style.opacity < 1");
            DO(engine, "step 1 --delta-us 1000");
            DO(engine, "assert __tabs_transition style.opacity == 1");
            DO(engine, "click __tabs_item:3");
            DO(engine, "click __tabs_item:2");
            DO(engine, "click --in __tabs_item:2 --id __tabs_close");
            DO(engine, "assert tab_body text contains \"Workspace defaults\"");
            DO(engine, "assert __tabs_transition geometry.transform.translateX == 0");
            DO(engine, "click --in ctrl_tabs_transition --text \"Slide + fade\" --wait");
            DO(engine, "click __tabs_item:1");
            DO(engine, "assert __tabs_transition geometry.transform.translateX < 0");
        } },
        { "Tabs_DocumentControls_ToggleDividersAndButtonsIndependently", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Tabs);
            DO(engine, "click ctrl_tabs_dividers --wait");
            DO(engine, "assert __tabs_newtab_divider");
            DO(engine, "click ctrl_tabs_new_divider --wait");
            DO(engine, "assert __tabs_newtab_divider missing");
            DO(engine, "assert __tabs_newtab");
            DO(engine, "click ctrl_tabs_new_button --wait");
            DO(engine, "assert __tabs_newtab missing");
            DO(engine, "assert ctrl_tabs_new_divider behavior.disabled == true");
            DO(engine, "click ctrl_tabs_close --wait");
            DO(engine, "assert __tabs_close missing");
            DO(engine, "click ctrl_tabs_middle --wait");
            DO(engine, "click __tabs_item:2 --button middle --wait");
            DO(engine, "assert stage_doc_tabs count == 3");
            DO(engine, "click ctrl_tabs_new_button --wait");
            DO(engine, "assert __tabs_newtab_divider missing");
            DO(engine, "click __tabs_newtab --wait");
            DO(engine, "assert stage_doc_tabs activeKey == 2");
        } },
        { "Tabs_CollapsedRail_RespectsHoverPreference", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Tabs);
            DO(engine, "click --in ctrl_tab_mode --text \"Vertical Rail\" --wait");
            DO(engine, "assert ctrl_tabs_new_button missing");
            DO(engine, "assert ctrl_rail_expand behavior.disabled == true");
            const auto railWidth = [&] { return QueryBorderDim(engine, S("__tabs_bar"), S("width")); };
            const auto expanded = railWidth();
            DO(engine, "click ctrl_rail_col --wait");
            const auto collapsed = railWidth();
            CHECK(collapsed < expanded);
            for (const auto expected : { collapsed, expanded })
            {
                DO(engine, "click ctrl_rail_expand --wait");
                DO(engine, "hover __tabs_item:10");
                DO(engine, "step 30");
                CHECK(railWidth() == expected);
            }
        } },
        { "Tabs_ReorderAndTearOut_RestoresDocuments", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Tabs);
            DO(engine, "assert tabs_stage geometry.border.width > 100");
            MaybeCapture(engine, S("10_tabs.png"));
            DO(engine, "assert __tabs_item:1 reorderable == false");
            DO(engine, "click ctrl_tabs_folder --wait");
            const auto detached = QueryBox(engine, S("__tabs_item:1"));
            CHECK(QueryBox(engine, S("tab_panel")).Y - detached.Y - detached.Height == UI::Sp(UI::Theme::Spacing::S));
            DO(engine, "click ctrl_tabs_folder --wait");
            DO(engine, "click ctrl_tabs_reorder --wait");
            DO(engine, "assert __tabs_item:1 reorderable == true");
            DO(engine, "assert __tabs_item:1 tearOut == false");
            DO(engine, "drag __tabs_item:1 --to __tabs_item:3 --wait");
            DO(engine, "assert tabs_status text == \"Reordered \\\"Overview\\\" (1 -> 3)\"");
            DO(engine, "click ctrl_tabs_tearout --wait");
            DO(engine, "assert __tabs_item:2 tearOut == true");
            DO(engine, "drag __tabs_item:2 --by 0,120 --wait");
            DO(engine, "assert stage_doc_tabs count == 3");
            DO(engine, "assert tabs_status text == \"Torn out \\\"Activity\\\"\"");
            DO(engine, "click ctrl_tabs_restore --wait");
            DO(engine, "assert stage_doc_tabs count == 4");
            DO(engine, "click __tabs_newtab --wait");
            DO(engine, "assert stage_doc_tabs activeKey == 5");
            DO(engine, "click --in __tabs_item:2 --id __tabs_close --wait");
            DO(engine, "click __tabs_newtab --wait");
            DO(engine, "assert stage_doc_tabs activeKey == 2");
            DO(engine, "click --in __tabs_item:2 --id __tabs_close --wait");
            DO(engine, "assert stage_doc_tabs count == 4");
            DO(engine, "click ctrl_tabs_restore --wait");
            DO(engine, "assert __tabs_item:2 label == Activity");
        } },
        { "Modal_InfoDialog_RestoresFocusOnClose", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Modal);
            DO(engine, "assert mod_stage geometry.border.width > 100");
            DO(engine, "click btn_open_modal --wait");
            DO(engine, "assert gal_info_modal open == true");
            MaybeCapture(engine, S("11_modal_open.png"));
            DO(engine, "assert m_in state.keyboardFocus == active");
            DO(engine, "key --action edit.selectAll");
            DO(engine, "type v1.0.0-demo");
            DO(engine, "assert m_in value == v1.0.0-demo");
            DO(engine, "key Escape --wait");
            DO(engine, "assert btn_open_modal state.keyboardFocus == hot");
        } },
        { "TableView_Navigation_ShowsTable", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::TableView);
            DO(engine, "assert tbl_stage geometry.border.width > 100");
            MaybeCapture(engine, S("12_table_view.png"));
        } },
        { "Panels_Roundness_MatchesFlyoutsAndNestedCorners", [](Automation::Engine* engine) {
            for (auto size : { UI::ComponentSize::Medium, UI::ComponentSize::Small, UI::ComponentSize::Large })
            {
                UI::Settings::SetDefaultComponentSize(size);
                CHECK(UI::Settings::SetRoundnessPercent(size == UI::ComponentSize::Medium ? 100 : 320));
                OpenPage(engine, PageId::ComboBox);
                DO(engine, "click stage_cb --wait");
                const auto combo = QueryBox(engine, S("stage_cb_pop"));
                DO(engine, "key escape --wait");
                OpenPage(engine, PageId::TableView);
                CHECK(QueryBox(engine, S("stage_tableview")).Radius == combo.Radius);
                OpenPage(engine, PageId::SplitView);
                CHECK(QueryBox(engine, S("stage_split")).Radius == combo.Radius);
                OpenPage(engine, PageId::Tabs);
                CHECK(QueryBox(engine, S("tab_panel")).Radius == combo.Radius);
                DO(engine, "click --in ctrl_tab_mode --text \"Vertical Rail\" --wait");
                const auto rail = QueryBox(engine, S("rail_pane"));
                const auto first = QueryBox(engine, S("__tabs_item:10"));
                const auto last = QueryBox(engine, S("__tabs_item:13"));
                const i32 clearance = rail.Radius + min(first.Height / 2, (i32)UI::ControlCornerRadius(size));
                CHECK(rail.Radius == combo.Radius);
                CHECK(first.Y - rail.Y >= clearance);
                CHECK(rail.Y + rail.Height - last.Y - last.Height >= clearance);
                DO(engine, "click --in ctrl_tab_mode --text \"Document Strip\" --wait");
                OpenPage(engine, PageId::DateCalendar);
                DO(engine, "click --in example_tabs --name \"Time Picker\" --wait");
                DO(engine, "click stage_tp --wait");
                const auto flyout = QueryBox(engine, S("stage_tp_flyout"));
                const auto hours = QueryBox(engine, S("__hours"));
                const auto selected = QueryBox(engine, S("__hour:2"));
                CHECK(flyout.Radius == combo.Radius);
                CHECK(hours.Radius + hours.X - flyout.X == flyout.Radius);
                CHECK(selected.Radius + selected.X - hours.X == hours.Radius);
                CHECK(QueryBox(engine, S("__ok")).Radius == hours.Radius);
                if (size == UI::ComponentSize::Large) MaybeCapture(engine, S("roundness_time.png"));
                DO(engine, "key escape --wait");
            }
        } },
        { "Navigation_ThemeChanges_KeepStepsAndCrumbsPadded", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Navigation);
            DO(engine, "hover __step:1 --wait");
            for (auto size : { UI::ComponentSize::Medium, UI::ComponentSize::Large })
            {
                UI::Settings::SetDefaultComponentSize(size);
                DO(engine, "step 2");
                const auto metrics = UI::GetControlMetrics(size);
                const auto step = QueryBox(engine, S("__step:1"));
                const auto indicator = QueryBox(engine, S("__indicator --in __step:1"));
                const auto description = QueryBox(engine, S("__description --in __step:1"));
                CHECK(indicator.Radius == step.Radius && step.Radius == metrics.CornerRadius);
                CHECK(indicator.X - step.X == metrics.Padding.Left);
                CHECK(step.X + step.Width - description.X - description.Width >= metrics.Padding.Right);
                CHECK(step.Y + step.Height - description.Y - description.Height >= metrics.Padding.Bottom);
                const auto crumb = QueryBox(engine, S("__crumb:1"));
                const auto label = QueryBox(engine, S("__label --in __crumb:1"));
                CHECK(crumb.Radius == metrics.CornerRadius && crumb.Height >= (i32)metrics.Height.Value);
                CHECK(label.X - crumb.X == metrics.Padding.Left);
                CHECK(crumb.X + crumb.Width - label.X - label.Width == metrics.Padding.Right);
                CHECK(label.Y - crumb.Y >= metrics.Padding.Top);
                CHECK(crumb.Y + crumb.Height - label.Y - label.Height >= metrics.Padding.Bottom);
                MaybeCapture(engine, size == UI::ComponentSize::Medium ? S("roundness_navigation.png") : S("roundness_navigation_large.png"));
            }
            UI::Settings::SetRoundedCornersEnabled(false);
            DO(engine, "step 2");
            DO(engine, "assert --in __step:1 __indicator style.borderRadius == 0");
            DO(engine, "assert __step:1 style.borderRadius == 0");
            DO(engine, "assert __crumb:1 style.borderRadius == 0");
            MaybeCapture(engine, S("roundness_navigation_square.png"));
        } },
        { "Collections_MaxRoundness_KeepsContentInsideCurves", [](Automation::Engine* engine) {
            CHECK(UI::Settings::SetRoundnessPercent(320));
            DO(engine, "prefer scale 1.25");
            OpenPage(engine, PageId::ListView);
            DO(engine, "hover __row:1 --wait");
            const auto list = QueryBox(engine, S("stage_listview"));
            const auto row = QueryBox(engine, S("__row:1"));
            const auto badge = QueryBox(engine, S("b --in __row:1"));
            CHECK(row.X - list.X == UI::ToPhysical((u16)3));
            const u16 panelRadius = UI::PanelCornerRadius();
            CHECK(row.Radius == UI::ToPhysical((u16)(panelRadius - 3)) && list.Radius == UI::ToPhysical(panelRadius));
            CHECK(QueryBox(engine, S("t --in __row:1")).X - row.X >= 10);
            CHECK(row.X + row.Width - badge.X - badge.Width >= 10);
            MaybeCapture(engine, S("roundness_list.png"));

            OpenPage(engine, PageId::TreeView);
            CHECK(QueryBox(engine, S("stage_treeview")).Radius == list.Radius);
            CHECK(QueryBox(engine, S("__tv_chevron --in __row:1")).X - QueryBox(engine, S("__row:1")).X >= 10);
            MaybeCapture(engine, S("roundness_tree.png"));

            OpenPage(engine, PageId::TableView);
            DO(engine, "click __col_hdr:3 --wait");
            const auto table = QueryBox(engine, S("stage_tableview"));
            CHECK(table.Radius == list.Radius);
            const auto label = QueryBox(engine, S("__label --in __col_hdr:0"));
            const auto sort = QueryBox(engine, S("__sort --in __col_hdr:3"));
            auto inside = [&](i32 x, i32 y) {
                const i32 dx = max(0, table.Radius - x), dy = max(0, table.Radius - y);
                return dx * dx + dy * dy <= (table.Radius - 1) * (table.Radius - 1);
            };
            CHECK(inside(label.X - table.X, label.Y - table.Y));
            CHECK(inside(table.X + table.Width - sort.X - sort.Width, sort.Y - table.Y));
            CHECK(label.X == QueryBox(engine, S("c0 --in __row:1")).X);
            MaybeCapture(engine, S("roundness_table.png"));
        } },
        { "Fields_Roundness_AlignsTextAndInsetsChips", [](Automation::Engine* engine) {
            CHECK(UI::Settings::SetRoundnessPercent(320));
            OpenPage(engine, PageId::TextInput);
            DO(engine, "click --in example_tabs --name \"Form Field\" --wait");
            const auto plain = QueryBox(engine, S("__text_input_text_area --in ff_email_in"));
            const auto clearable = QueryBox(engine, S("__text_input_text_area --in ff_slug_in"));
            CHECK(plain.X == clearable.X);
            auto checkChip = [&](const SChar* fieldId, const SChar* chipId) {
                const auto field = QueryBox(engine, fieldId);
                const auto chip = QueryBox(engine, chipId);
                CHECK(chip.X - field.X == chip.Y - field.Y);
                CHECK(chip.X - field.X + chip.Radius == field.Radius);
            };
            OpenPage(engine, PageId::TagInput);
            checkChip(S("stage_tags"), S("tag:0"));
            OpenPage(engine, PageId::ComboBox);
            DO(engine, "click --in example_tabs --name MultiSelect --wait");
            checkChip(S("stage_ms"), S("__chip:0"));
        } },
        { "TagInput_RemoveIconTag_DecrementsCount", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::TagInput);
            DO(engine, "assert stage_tags count == 3");
            DO(engine, "assert tag_icon --in tag:0");
            DO(engine, "click __remove --in tag:0 --wait");
            DO(engine, "assert stage_tags count == 2");
        } },
        { "MultiSelect_ChooseIconRow_UpdatesSelection", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::ComboBox);
            DO(engine, "click stage_cb --wait");
            DO(engine, "click --in stage_cb_pop --text Metal --wait");
            DO(engine, "assert cb_val text == Metal");
            DO(engine, "click --in example_tabs --name MultiSelect --wait");
            DO(engine, "click __label --in __chip:0 --wait");
            DO(engine, "assert target_icon --in __row:1");
            DO(engine, "click __row:1 --in stage_ms_flyout --wait");
            DO(engine, "assert stage_ms selectedCount == 1");
            DO(engine, "key Escape --wait");
        } },
        { "TreeView_ExpandParent_RevealsChild", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::TreeView);
            DO(engine, "assert tv_stage geometry.border.width > 100");
            DO(engine, "assert __row:21 missing");
            DO(engine, "click __tv_chevron --in __row:20 --wait");
            DO(engine, "assert __row:21");
            MaybeCapture(engine, S("13_tree_view.png"));
        } },
        { "Desktop_FileDialogs_ReportSelectionAndFailures", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Desktop);
            DO(engine, "desktop files photo.png");
            DO(engine, "click open_image --wait");
            DO(engine, "assert native_selection text == photo.png");
            DO(engine, "desktop files one.txt,two.txt");
            DO(engine, "click open_many --wait");
            DO(engine, "assert selected_1 text == two.txt");
            DO(engine, "desktop accept");
            DO(engine, "click reveal_path --wait");
            DO(engine, "assert shell_result text == Accepted");
            DO(engine, "desktop cancel");
            DO(engine, "click save_file --wait");
            DO(engine, "assert native_selection text == Cancelled");
            DO(engine, "desktop files Documents");
            DO(engine, "click pick_folder --wait");
            DO(engine, "assert native_selection text == Documents");
            DO(engine, "desktop fail");
            DO(engine, "click open_file --wait");
            DO(engine, "assert native_selection text == Failed");
        } },
        { "Desktop_MessageButtons_ReportChosenAction", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Desktop);
            DO(engine, "desktop button 1");
            DO(engine, "click unsaved --wait");
            DO(engine, "assert message_result text == Discard");
            DO(engine, "desktop button 1");
            DO(engine, "click confirm_delete --wait");
            DO(engine, "assert message_result text == Cancel");
        } },
        { "Desktop_ClipboardPaste_RestoresCopiedText", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Desktop, S("copy_text"));
            DO(engine, "click copy_text --wait");
            DO(engine, "assert clipboard_result text == Copied");
            DO(engine, "type clipboard_text replaced");
            DO(engine, "click paste_text --wait");
            DO(engine, "assert clipboard_text value == \"Hello from LoopUI!\"");
        } },
        { "CustomShaders_PhotoStudio_CompareAndChangeImage", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::CustomShaders, S("photo_studio"));
            DO(engine, "assert photo data.ready == true");
            DO(engine, "assert photo data.shader == true");
            MaybeCapture(engine, S("14_photo_studio.png"));
            DO(engine, "click mono --wait");
            DO(engine, "assert saturation value == 0");
            DO(engine, "drag photo_canvas --by 180,0 --wait");
            DO(engine, "assert split value > 0.65");
            DO(engine, "desktop files missing-photo.jpg");
            DO(engine, "click open_photo --wait");
            DO(engine, "assert photo_error");
            DO(engine, "assert photo data.ready == true");
            DO(engine, "click sample --wait");
            DO(engine, "assert photo_error missing");
        } },
        { "CustomShaders_Aurora_RespectsMotionAndPointer", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::CustomShaders, S("aurora"));
            DO(engine, "assert aurora_sky data.animated == true");
            MaybeCapture(engine, S("16_aurora.png"));
            const auto still = CenterColor(engine, S("aurora_sky"));
            DO(engine, "step 10");
            CHECK(CenterColor(engine, S("aurora_sky")) == still);
            DO(engine, "hover aurora_sky");
            CHECK(CenterColor(engine, S("aurora_sky")) != still);
            DO(engine, "prefer motion full --wait");
            const auto firstFrame = CenterColor(engine, S("aurora_sky"));
            DO(engine, "step 30");
            CHECK(CenterColor(engine, S("aurora_sky")) != firstFrame);
            DO(engine, "click ember --wait");
            DO(engine, "assert hue value > 0.9");
        } },
        { "CustomShaders_HolographicCard_ReflectsPointer", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::CustomShaders, S("holographic_card"));
            MaybeCapture(engine, S("17_hologram.png"));
            const auto before = CenterColor(engine, S("foil"));
            DO(engine, "hover foil_card");
            CHECK(CenterColor(engine, S("foil")) != before);
            DO(engine, "click chrome --wait");
            DO(engine, "assert iridescence value == 0");
            NarrowViewport(engine, S("foil_card"));
            const auto cardWidth = QueryBorderDim(engine, S("foil_card"), S("width"));
            CHECK(cardWidth < QueryBorderDim(engine, S("card_stage"), S("width")));
            CHECK(QueryBorderDim(engine, S("foil"), S("width")) == cardWidth);
            MaybeCapture(engine, S("17_hologram_narrow.png"));
        } },
        { "CustomShaders_RetroCrt_BypassesFilter", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::CustomShaders, S("retro_crt"));
            MaybeCapture(engine, S("18_crt.png"));
            const auto filtered = CenterColor(engine, S("crt_screen"));
            DO(engine, "click original --wait");
            DO(engine, "assert scanlines value == 0");
            CHECK(CenterColor(engine, S("crt_screen")) != filtered);
            DO(engine, "perf --reset");
            DO(engine, "step 1");
            DO(engine, "perf shader.surfaceCreates == 0");
            DO(engine, "perf shader.surfaceReuses == 0");
            MaybeCapture(engine, S("18_sunset.png"));
            DO(engine, "click vhs --wait");
            DO(engine, "assert fringing value == 4");
            DO(engine, "step 1");
            DO(engine, "perf shader.surfaceReuses > 0");
        } },
    };

    void Gallery_AttachRequest_RequiresExplicitApproval()
    {
        LoopTest::TempDir dir(S("gallery-request"));
        if (!CHECK(dir.Ready)) return;
        SChar executable[FileSystem::MaxPathLength];
        if (!CHECK(dir.Join(S("loopui.exe"), executable, FileSystem::MaxPathLength))) return;
        auto* app = OpenApp(Harness::Cli::GalleryApp::CreateConfig(), { 980, 760 }, false, dir.Path, g_shotDir);
        auto* engine = app->Engine;
        DO(engine, "prefer scale 1.25 --wait");
        const auto& escaped = Host::BeginAutomationRequest(app->Host, 314, executable);
        DO(engine, "step 20");
        DO(engine, "assert access text == \"loopui.exe wants to view and control this window. It can also take screenshots.\"");
        const auto checkCollapsed = [&] {
            DO(engine, "assert agent_executable missing");
            DO(engine, "assert agent_process missing");
            DO(engine, "assert duration missing");
        };
        checkCollapsed();
        DO(engine, "assert stop_sharing missing");
        MaybeCapture(engine, S("agent_request.png"));
        DO(engine, "click __header --in request_details --wait");
        const auto headerX = QueryBorderDim(engine, S("__header --in request_details"), S("x"));
        const auto titleX = QueryBorderDim(engine, S("__title --in request_details"), S("x"));
        CHECK(headerX == QueryBorderDim(engine, S("access"), S("x")));
        CHECK(titleX > headerX);
        for (const auto* id : { S("agent_executable"), S("agent_process"), S("duration") })
            CHECK(titleX == QueryBorderDim(engine, id, S("x")));
        CHECK(IsText(Json::Get(SingleResult(DO(engine, "query agent_executable --fields text")), S("text")), executable));
        DO(engine, "assert agent_process text contains 314");
        DO(engine, "assert duration text contains \"10 minutes\"");
        MaybeCapture(engine, S("agent_request_details.png"));
        DO(engine, "key escape");
        CHECK(!escaped.Pending.Id && !escaped.Allowed);

        Host::SetReducedMotion(app->Host, true);
        const auto& denied = Host::BeginAutomationRequest(app->Host, 315, S("second.exe"));
        DO(engine, "step 2");
        DO(engine, "assert access text contains second.exe");
        checkCollapsed();
        DO(engine, "click __header --in request_details --wait");
        DO(engine, "assert agent_executable text == second.exe");
        DO(engine, "click __header --in request_details --wait");
        checkCollapsed();
        DO(engine, "click agent_deny --wait");
        CHECK(!denied.Pending.Id && !denied.Allowed);

        const auto& allowed = Host::BeginAutomationRequest(app->Host, 316, S("third.exe"));
        DO(engine, "step 2");
        DO(engine, "click agent_allow --wait");
        CHECK(!allowed.Pending.Id && allowed.Allowed);
        DO(engine, "assert agent_allow missing");

        const auto& revoked = Host::BeginAutomationRequest(app->Host, 317, S("revoked.exe"));
        DO(engine, "step 2");
        DO(engine, "assert agent_allow");
        Host::RevokeAutomation();
        DO(engine, "step 2");
        DO(engine, "assert agent_allow missing");
        CHECK(!revoked.Pending.Id && !revoked.Allowed);
        OpenPage(engine, PageId::Automation);
        DO(engine, "click __segment:1 --in agent_permission");
        const auto blocked = Host::BeginAutomationRequest(app->Host, 318, S("blocked.exe"));
        CHECK(!blocked.Pending.Id && !blocked.Allowed);
        DO(engine, "click __segment:0 --in agent_permission");
        CHECK(Host::BeginAutomationRequest(app->Host, 319, S("again.exe")).Pending.Id);
        Close(app);
    }

    const UI::Element* AgentPointer() { return UI::FindChild(UI::GetRootElement(), S("agent_pointer")); }
    const UI::Element* AgentLabel() { return UI::FindChild(UI::GetRootElement(), S("agent_label")); }

    f32 PointerOpacity()
    {
        const auto* pointer = AgentPointer();
        return CHECK(pointer) ? pointer->Style.Opacity : 0.0f;
    }

    void Gallery_LiveDriver_ShowsActionsAndYieldsToUserInput(Session* app)
    {
        auto* host = app->Host;
        auto* engine = app->Engine;

        DO(engine, "assert stop_sharing --in app_bar");
        DO(engine, "assert agent_strip missing");
        DO(engine, "assert agent_pointer missing");
        DO(engine, "key arrow-left");
        DO(engine, "assert agent_key --in agent_label");
        DO(engine, "type page_search Form --wait");
        DO(engine, "click --in nav_list --name \"Form Field\"");
        DO(engine, "assert agent_status text == \"Clicking Form Field\"");
        DO(engine, "assert agent_status --in agent_label");
        DO(engine, "assert agent_name missing");
        DO(engine, "assert agent_pointer style.opacity == 1");
        UI::Settings::SetCustomAccent(Color(0x126578));
        Host::Step(host, 16667);
        DO(engine, "assert agent_label style.backgroundColor == \"#126578ff\"");

        const auto pointerX = [&] { return QueryBorderDim(engine, S("agent_pointer"), S("x")); };
        const u64 start = pointerX();
        CHECK(start == (u64)Host::GetAutomationState().PointerPosition.X);
        Host::SetReducedMotion(host, false);
        DO(engine, "click ff_email_in");
        const u64 end = (u64)Host::GetAutomationState().PointerPosition.X;
        Host::Step(host, 75000);
        const u64 moving = pointerX();
        CHECK(start < moving && moving < end);
        DO(engine, "assert agent_press missing");
        Host::Step(host, 250000);
        CHECK(pointerX() == end);
        DO(engine, "assert agent_press");
        Host::Step(host, 45000);
        DO(engine, "assert agent_pointer geometry.transform.scaleX < 0.9");
        CHECK(pointerX() == end);
        Host::Step(host, 90000);
        DO(engine, "assert agent_pointer geometry.transform.scaleX > 1");

        Host::SetReducedMotion(host, true);
        DO(engine, "key --action edit.selectAll");
        MaybeCapture(engine, S("agent_keys.png"));
        DO(engine, "assert agent_status text == Pressing");
        DO(engine, "assert agent_key label == A");
        DO(engine, "assert agent_key style.opacity == 1");
        DO(engine, "assert agent_status style.opacity == 1");
        const u64 shortcutHeight = QueryBorderDim(engine, S("agent_label"), S("height"));
        const u64 shortcutBaseline = QueryBorderDim(engine, S("agent_status"), S("y"));
        const auto checkLabelLayout = [&] {
            CHECK(QueryBorderDim(engine, S("agent_label"), S("height")) == shortcutHeight);
            CHECK(QueryBorderDim(engine, S("agent_status"), S("y")) == shortcutBaseline);
        };
        SChar modifier[96];
        const u16 primary = Input::GetPrimaryModifier();
        SStr_Format(modifier, S("assert agent_modifier:%u label == \"%s\""), primary, Input::GetModifierDisplayName(primary));
        Do(engine, modifier, __LINE__);
        DO(engine, "key Shift+x");
        DO(engine, "assert agent_status text == Typing");
        DO(engine, "assert agent_keys missing");
        checkLabelLayout();
        DO(engine, "key arrow-left");
        DO(engine, "assert agent_key");
        DO(engine, "key arrow-right");
        Host::Step(host, 1300000);
        DO(engine, "assert agent_keys missing");
        DO(engine, "assert agent_status text == Idle");
        checkLabelLayout();
        CHECK(PointerOpacity() == 0.8f);

        DO(engine, "type ff_email_in demo");
        MaybeCapture(engine, S("agent.png"));
        DO(engine, "assert agent_status text == \"Typing in Work email\"");
        DO(engine, "assert agent_keys missing");
        Host::SetReducedMotion(host, false);
        DO(engine, "click --in nav_list --name \"Form Field\"");
        Host::Step(host, 75000);
        const u64 interrupted = pointerX();
        CHECK(start < interrupted && interrupted < end);
        EventQueue::Sink(Host::GetEvents(host)).Text(u'x');
        Host::Step(host, 1);
        DO(engine, "assert agent_status text == \"You\u2019re in control\"");
        Host::Step(host, 75000);
        DO(engine, "assert agent_pointer style.opacity > 0.4");
        DO(engine, "assert agent_pointer style.opacity < 1");
        DO(engine, "assert agent_status style.opacity < 1");
        Host::Step(host, 75000);
        CHECK(PointerOpacity() == 0.4f);
        DO(engine, "assert agent_press missing");
        MaybeCapture(engine, S("agent_yielding.png"));
        DO(engine, "wait --user-idle");
        DO(engine, "assert agent_status text == \"Awaiting inspection\"");
        Host::Step(host, 150000);
        CHECK(PointerOpacity() == 0.65f);
        CHECK(pointerX() == interrupted);
        MaybeCapture(engine, S("agent_observing.png"));
        DO(engine, "query ff_email_in");
        Host::Step(host, 1);
        Host::Step(host, 75000);
        const f32 resuming = PointerOpacity();
        CHECK(resuming > 0.65f && resuming < 0.8f);
        CHECK(pointerX() < interrupted);
        Host::Step(host, 350000);
        CHECK(PointerOpacity() == 0.8f);
        CHECK(pointerX() == start);
        DO(engine, "assert agent_press missing");
    }

    void Gallery_AutomationSettings_ApplyToCurrentDriverUntilRevoked(Session* app)
    {
        auto* host = app->Host;
        auto* engine = app->Engine;
        OpenPage(engine, PageId::Automation);
        DO(engine, "assert agent_connection label == Sharing");
        DO(engine, "assert agent_speed value == 0");
        DO(engine, "click agent_speed");
        DO(engine, "key end");
        DO(engine, "assert delay_value text == \"1000 ms\"");
        DO(engine, "key arrow-left");
        DO(engine, "assert delay_value text == \"990 ms\"");
        const u64 before = app->Driver.LastInputUs;
        DO(engine, "key home");
        CHECK(app->Driver.LastInputUs >= before + 990000);
        DO(engine, "assert delay_value text == \"0 ms\"");
        DO(engine, "click __segment:2 --in agent_size");
        DO(engine, "click agent_animation");
        DO(engine, "click agent_ripple");
        DO(engine, "click agent_show_label");
        CHECK(AgentLabel());
        Host::Step(host, 1300000);
        DO(engine, "assert agent_label missing");
        DO(engine, "click agent_show_action");
        Host::SetReducedMotion(host, false);
        ScrollTo(engine, S("nav_item:0"));
        DO(engine, "click --in nav_list --name Overview");
        DO(engine, "assert agent_pointer geometry.border.width == 28");
        CHECK(QueryBorderDim(engine, S("agent_pointer"), S("x")) == (u64)Host::GetAutomationState().PointerPosition.X);
        DO(engine, "assert agent_press missing");
        DO(engine, "assert agent_label missing");
        DO(engine, "assert agent_status missing");
        DO(engine, "assert stop_sharing --in app_bar");
        DO(engine, "key enter");
        DO(engine, "assert agent_keys missing");
        DO(engine, "click stop_sharing");
        CHECK(!Host::GetAutomationState().Authorized);
    }

    void Gallery_AgentFeedback_AnimatesWithoutBlockingCommands(Session* app)
    {
        auto* host = app->Host;
        Host::SetReducedMotion(host, false);
        DO(app->Engine, "key arrow-left --wait");
        const auto key = [] { return UI::FindChild(UI::FindChild(AgentLabel(), S("agent_keys")), S("agent_key")); };
        const f32 entering = PointerOpacity();
        CHECK(entering > 0 && entering < 1);
        CHECK(AgentLabel() && AgentLabel()->VisualTransform.ScaleX < 1);
        CHECK(key() && key()->Style.Opacity > 0 && key()->Style.Opacity < 1);
        Host::Step(host, 55000);
        CHECK(key() && key()->Style.Opacity == 1 && key()->VisualTransform.ScaleX < 1);
        Host::Step(host, 150000);
        CHECK(key() && key()->VisualTransform.IsIdentity());
        CHECK(PointerOpacity() == 0.8f && AgentPointer()->VisualTransform.IsIdentity());

        Host::RevokeAutomation();
        Host::Step(host, 1);
        CHECK(!Host::GetAutomationState().Authorized);
        Host::Step(host, 75000);
        const f32 leaving = PointerOpacity();
        CHECK(leaving > 0 && leaving < 1);
        CHECK(AgentLabel() && AgentLabel()->Style.Opacity * 0.8f == leaving);
        Host::Step(host, 75000);
        CHECK(!AgentPointer() && !AgentLabel());
    }

    void Gallery_AgentLabel_ResizesAroundShortcutsWithoutMovingItsAnchor(Session* app)
    {
        auto* host = app->Host;
        const auto bounds = [] {
            const auto* label = AgentLabel();
            return CHECK(label) ? label->Geometry.BorderRect : Physical::Rect{};
        };
        DO(app->Engine, "key arrow-left");
        const auto wide = bounds();
        Host::Step(host, 1300000);
        const auto idle = bounds();
        CHECK(idle.Left > wide.Left && idle.Right == wide.Right);

        const auto checkTransition = [&](i32 destination) {
            Host::Step(host, 16667);
            Host::Step(host, 50000);
            const auto moving = bounds();
            CHECK(wide.Left < moving.Left && moving.Left < idle.Left);
            CHECK(moving.Right == idle.Right && moving.Top == idle.Top && moving.Bottom == idle.Bottom);
            Host::Step(host, 150000);
            CHECK(bounds().Left == destination);
        };
        Host::SetReducedMotion(host, false);
        DO(app->Engine, "key arrow-left --wait");
        CHECK(bounds().Left > wide.Left);
        checkTransition(wide.Left);

        Host::Step(host, 1300000);
        CHECK(bounds().Left == wide.Left);
        checkTransition(idle.Left);
    }

    void RunAttachedCase(LoopTest::Runner& runner, const char* name, void (*test)(Session*))
    {
        runner.Run(name, [test] {
            LoopTest::TempDir dir(S("gallery-driver"));
            if (!CHECK(dir.Ready)) return;
            auto* app = OpenAttachedApp(Harness::Cli::GalleryApp::CreateConfig(), dir.Path, g_shotDir);
            test(app);
            Close(app);
        });
    }

    void RunGalleryCase(const GalleryCase& test)
    {
        LoopTest::TempDir dataDir(S("gallery"));
        if (!CHECK(dataDir.Ready)) return;
        Session* app = OpenApp(Harness::Cli::GalleryApp::CreateConfig(), { 1360, 860 }, true, dataDir.Path, g_shotDir);
        DO(app->Engine, "step 2");
        test.Run(app->Engine);
        Close(app);
    }
}

int main(int argc, char** argv)
{
    const char* only = nullptr;
    const char* shots = nullptr;
    if (!LoopTest::ReadOption(argc, argv, "--only", only) || !LoopTest::ReadOption(argc, argv, "--shots", shots)) return 1;
    SChar shotDir[FileSystem::MaxPathLength] = {};
    if (shots)
    {
        if (SStr_FromUtf8(shots, (u32)strlen(shots), nullptr, 0) >= FileSystem::MaxPathLength)
        {
            fprintf(stderr, "--shots directory path is too long\n");
            return 1;
        }
        SStr_FromUtf8(shots, (u32)strlen(shots), shotDir, FileSystem::MaxPathLength);
        g_shotDir = shotDir;
    }

    Host::InitializeProcess({ S("LoopUIGalleryTests"), nullptr, nullptr, true });
    LoopTest::Runner runner{ only };
    runner.Run("Gallery_AttachRequest_RequiresExplicitApproval", Gallery_AttachRequest_RequiresExplicitApproval);
    RunAttachedCase(runner, "Gallery_LiveDriver_ShowsActionsAndYieldsToUserInput", Gallery_LiveDriver_ShowsActionsAndYieldsToUserInput);
    RunAttachedCase(runner, "Gallery_AutomationSettings_ApplyToCurrentDriverUntilRevoked", Gallery_AutomationSettings_ApplyToCurrentDriverUntilRevoked);
    RunAttachedCase(runner, "Gallery_AgentFeedback_AnimatesWithoutBlockingCommands", Gallery_AgentFeedback_AnimatesWithoutBlockingCommands);
    RunAttachedCase(runner, "Gallery_AgentLabel_ResizesAroundShortcutsWithoutMovingItsAnchor", Gallery_AgentLabel_ResizesAroundShortcutsWithoutMovingItsAnchor);
    for (const GalleryCase& test : c_tests) runner.Run(test.Name, [&] { RunGalleryCase(test); });
    Host::ShutdownProcess();
    return runner.Result();
}
