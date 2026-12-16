#include "tests/ui/support.h"
#include "harness/cli/gallery/state.h"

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

    void NarrowViewport(Automation::Engine* engine, const SChar* section)
    {
        DO(engine, "resize 720x740");
        DO(engine, "prefer scale 1.5");
        ScrollTo(engine, section);
    }

    Color CenterColor(Automation::Engine* engine, const SChar* id)
    {
        const auto x = QueryBorderDim(engine, id, S("x")) + QueryBorderDim(engine, id, S("width")) / 2;
        const auto y = QueryBorderDim(engine, id, S("y")) + QueryBorderDim(engine, id, S("height")) / 2;
        SChar cmd[64];
        SStr_Format(cmd, S("ink --at %u,%u"), (u32)x, (u32)y);
        const auto* pixel = Json::AsString(Json::Get(Automation::Result(Do(engine, cmd, __LINE__)), S("color")));
        Color color = {};
        CHECK(UI::ColorPicker::ParseColorHex(pixel, SStr_Length(pixel), &color));
        return color;
    }

    struct GalleryCase
    {
        const char* Name;
        void (*Run)(Automation::Engine*);
    };

    constexpr GalleryCase c_tests[] = {
        { "Overview_ThemeSwitch_ShowsFeaturedGridAndStudioPopover", [](Automation::Engine* engine) {
            DO(engine, "assert overview_hero.geometry.border.width > 100");
            DO(engine, "assert featured_grid.geometry.border.width > 100");
            MaybeCapture(engine, S("01_overview_dark.png"));

            DO(engine, "click bar_theme --wait");
            MaybeCapture(engine, S("01_overview_light.png"));
            DO(engine, "click bar_theme --wait");

            DO(engine, "click bar_studio --wait");
            DO(engine, "assert studio_popover.open == true");
            MaybeCapture(engine, S("02_studio_popover.png"));
            DO(engine, "click --in sp_surface --text \"Liquid Glass\" --wait");
            DO(engine, "assert studio_popover.style.backdropShader == true");
            DO(engine, "click --in sp_surface --text Solid --wait");
            DO(engine, "assert studio_popover.style.backdropShader == false");
            DO(engine, "click --in sp_theme --text Light --wait");
            DO(engine, "click --in sp_size --text Small --wait");
            DO(engine, "click sp_sw:2 --wait");
            DO(engine, "click sp_shadows --wait");
            DO(engine, "key Escape --wait");
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "assert --in seg_theme --name Light .behavior.selected == true");
            DO(engine, "assert --in seg_size --name Small .behavior.selected == true");
            DO(engine, "assert swatch:2.toggled == true");
            DO(engine, "assert tog_shadows.on == false");
        } },
        { "ThemeStudio_Navigation_ShowsTokenGrid", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "assert studio_card.geometry.border.width > 100");
            DO(engine, "assert tok_grid.geometry.border.width > 100");
            MaybeCapture(engine, S("03_theme_studio.png"));
            DO(engine, "click --in seg_surface --text Frost --wait");
            DO(engine, "assert studio_card.style.backdropShader == true");
            MaybeCapture(engine, S("03_theme_studio_frost.png"));
            DO(engine, "click --in seg_surface --text \"Liquid Glass\" --wait");
            DO(engine, "assert studio_card.style.backdropShader == true");
            MaybeCapture(engine, S("03_theme_studio_glass_dark.png"));
            DO(engine, "click --in seg_theme --text Light --wait");
            MaybeCapture(engine, S("03_theme_studio_glass_light.png"));
            DO(engine, "click --in seg_surface --text Solid --wait");
            DO(engine, "assert studio_card.style.backdropShader == false");
        } },
        { "ThemeStudio_SurfacePlayground_KeepsPositionAcrossPresets", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "assert scene_photo.data.ready == true");
            const auto card = [&](const SChar* dim) { return QueryBorderDim(engine, S("studio_card"), dim); };
            const u64 x = card(S("x")), y = card(S("y"));
            DO(engine, "drag scene_canvas --by 150,-36 --wait");
            DO(engine, "click --in seg_surface --text Frost --wait");
            DO(engine, "click --in scene_background --text Spectrum --wait");
            DO(engine, "assert scene_spectrum");
            DO(engine, "click --in seg_surface --text \"Liquid Glass\" --wait");
            CHECK(card(S("x")) == x + 150 && card(S("y")) == y - 36);
            DO(engine, "drag scene_canvas --by -30,16 --wait");
            CHECK(card(S("x")) == x + 120 && card(S("y")) == y - 20);
            DO(engine, "click --in scene_background --text Grid --wait");
            DO(engine, "assert scene_grid");
            DO(engine, "click --in scene_shape --text Circle --wait");
            CHECK(card(S("width")) == card(S("height")));
            MaybeCapture(engine, S("03_playground_grid.png"));
            DO(engine, "click --in scene_background --text Spectrum --wait");
            DO(engine, "assert scene_spectrum");
            DO(engine, "click --in scene_shape --text Pill --wait");
            DO(engine, "assert studio_card.geometry.border.height < 100");
            DO(engine, "prefer scale 1.25");
            DO(engine, "click --in scene_background --text Photo --wait");
            MaybeCapture(engine, S("03_playground_pill.png"));
            DO(engine, "click --in seg_surface --text Frost --wait");
            MaybeCapture(engine, S("03_playground_pill_frost.png"));
            DO(engine, "prefer scale 1");
            DO(engine, "click scene_center --wait");
            DO(engine, "click --in scene_shape --text Card --wait");
            CHECK(card(S("x")) == x && card(S("y")) == y);
        } },
        { "ThemeStudio_LiquidGlass_AppliesPresetsAndReusesTextures", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "click --in seg_surface --text \"Liquid Glass\" --wait");
            DO(engine, "click --in scene_background --text Spectrum --wait");
            DO(engine, "assert lettering");
            DO(engine, "click prism --wait");
            DO(engine, "assert highlight.value == 1.5");
            DO(engine, "perf --reset");
            DO(engine, "wait --frames 2");
            DO(engine, "perf shader.surfaceCreates == 0");
            DO(engine, "perf shader.surfaceReuses > 0");
            DO(engine, "drag scene_canvas --by 140,-40 --wait");
            DO(engine, "click clear_glass --wait");
            DO(engine, "assert blur_radius.value == 0");
            MaybeCapture(engine, S("03_glass_clear.png"));
            DO(engine, "prefer theme light");
            NarrowViewport(engine, S("glass_tools"));
            DO(engine, "click frost --wait");
            DO(engine, "assert blur_radius.value == 22");
            ScrollTo(engine, S("scene_canvas"));
            MaybeCapture(engine, S("03_glass_narrow.png"));
        } },
        { "ThemeStudio_SurfacePresets_KeepEditsAndInheritThemeDefaults", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "assert tint_opacity missing");
            DO(engine, "click --in seg_surface --text Frost --wait");
            DO(engine, "click tint_opacity --wait");
            DO(engine, "key end --wait");
            DO(engine, "click tint_color --wait");
            DO(engine, "click __area --wait");
            DO(engine, "assert theme_tint.behavior.disabled == false");
            DO(engine, "key escape --wait");
            DO(engine, "assert theme_tint.behavior.disabled == true");
            DO(engine, "click tint_color --wait");
            DO(engine, "click __hex --wait");
            DO(engine, "key Primary+a");
            DO(engine, "type \"#00FF00\"");
            DO(engine, "key tab --wait");
            DO(engine, "key enter --wait");
            DO(engine, "assert tint_color.expanded == false");
            DO(engine, "assert tint_color.value == \"#00ff00ff\"");
            CHECK(CenterColor(engine, S("studio_card")) == Color(0x00ff00));
            DO(engine, "click theme_tint --wait");
            DO(engine, "assert theme_tint.behavior.disabled == true");
            DO(engine, "click --in seg_surface --text \"Liquid Glass\" --wait");
            DO(engine, "assert luminosity missing");
            DO(engine, "click refraction --wait");
            DO(engine, "key home --wait");
            DO(engine, "assert tint_opacity.value > 0.44");
            DO(engine, "click --in seg_theme --text Light --wait");
            DO(engine, "assert tint_opacity.value < 0.41");
            DO(engine, "assert refraction.value == 0");
            DO(engine, "click --in seg_surface --text Frost --wait");
            DO(engine, "assert tint_opacity.value == 1");
            DO(engine, "assert luminosity.value > 0.84");
            DO(engine, "click reset_effect --wait");
            DO(engine, "assert tint_opacity.value < 0.07");
            DO(engine, "click --in seg_surface --text \"Liquid Glass\" --wait");
            DO(engine, "assert refraction.value == 0");
            DO(engine, "click btn_reset_theme --wait");
            DO(engine, "assert tint_opacity missing");
            DO(engine, "click --in seg_surface --text \"Liquid Glass\" --wait");
            DO(engine, "assert refraction.value == 24");
        } },
        { "ThemeStudio_SurfacePlayground_RespectsMotionPreference", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::ThemeStudio);
            DO(engine, "assert scene_play.behavior.disabled == true");
            DO(engine, "prefer motion full --wait");
            DO(engine, "click scene_play --wait");
            const auto backdropX = [&] { return QueryBorderDim(engine, S("scene_backdrop"), S("x")); };
            const u64 start = backdropX();
            DO(engine, "wait --frames 20");
            CHECK(backdropX() != start);
            DO(engine, "click scene_play --wait");
            const u64 paused = backdropX();
            DO(engine, "wait --frames 20");
            CHECK(backdropX() == paused);
            DO(engine, "click scene_play --wait");
            DO(engine, "prefer motion reduced --wait");
            DO(engine, "assert scene_play.behavior.disabled == true");
            const u64 still = backdropX();
            DO(engine, "wait --frames 20");
            CHECK(backdropX() == still);
            NarrowViewport(engine, S("scene_canvas"));
            CHECK(QueryBorderDim(engine, S("studio_card"), S("width")) < QueryBorderDim(engine, S("scene_canvas"), S("width")));
            MaybeCapture(engine, S("03_playground_narrow.png"));
        } },
        { "Text_Navigation_ShowsScaleAndRichText", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Text);
            DO(engine, "assert txt_stage.geometry.border.width > 100");
            DO(engine, "assert txt_scale_card.geometry.border.width > 100");
            DO(engine, "assert stage_rich.geometry.border.width > 100");
            MaybeCapture(engine, S("04_text.png"));
        } },
        { "Icons_FilterByFolder_SelectsMatchingIcon", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Icons);
            DO(engine, "assert icons_grid.geometry.border.width > 100");
            MaybeCapture(engine, S("05_icons.png"));
            DO(engine, "type icon_search Folder --wait");
            DO(engine, "assert icons_count.text contains \"of\"");
            SChar clickFolder[64];
            SStr_Format(clickFolder, S("click ic_tile:%u --wait"), (u32)Icons::Id::Folder);
            Do(engine, clickFolder, __LINE__);
            DO(engine, "assert icon_sel_pill.geometry.border.width > 40");
            MaybeCapture(engine, S("06_icons_filtered.png"));
        } },
        { "Button_LiveControls_ToggleLoading", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Button);
            DO(engine, "assert btn_stage.geometry.border.width > 100");
            DO(engine, "click stage_btn --wait");
            DO(engine, "assert btn_clicks.text == \"Clicked 1 time(s)\"");
            DO(engine, "click ctrl_btn_ld --wait");
            DO(engine, "assert ctrl_btn_ld.on == true");
            MaybeCapture(engine, S("07_button_story.png"));
            DO(engine, "click ctrl_btn_ld --wait");
            DO(engine, "assert ctrl_btn_ld.on == false");
        } },
        { "Featured_EditorCard_OpensTextEditor", [](Automation::Engine* engine) {
            DO(engine, "click feat_card:1 --wait");
            DO(engine, "assert ed_stage.geometry.border.width > 100");
            MaybeCapture(engine, S("08_text_editor.png"));
        } },
        { "Featured_CalendarCard_OpensDateCalendar", [](Automation::Engine* engine) {
            DO(engine, "click feat_card:2 --wait");
            DO(engine, "assert cal_stage.geometry.border.width > 100");
            MaybeCapture(engine, S("09_date_calendar.png"));
        } },
        { "Tabs_ReorderAndTearOut_RestoresDocuments", [](Automation::Engine* engine) {
            DO(engine, "click feat_card:3 --wait");
            DO(engine, "assert tabs_stage.geometry.border.width > 100");
            MaybeCapture(engine, S("10_tabs.png"));
            DO(engine, "click ctrl_tabs_reorder --wait");
            DO(engine, "drag __tabs_item:1 --to __tabs_item:3 --wait");
            DO(engine, "assert tabs_status.text == \"Reordered \\\"Overview\\\" (1 -> 3)\"");
            DO(engine, "click ctrl_tabs_tearout --wait");
            DO(engine, "drag __tabs_item:2 --by 0,120 --wait");
            DO(engine, "assert stage_doc_tabs.count == 3");
            DO(engine, "assert tabs_status.text == \"Torn out \\\"Activity\\\"\"");
            DO(engine, "click ctrl_tabs_restore --wait");
            DO(engine, "assert stage_doc_tabs.count == 4");
        } },
        { "Modal_FeaturedCard_OpensInfoDialog", [](Automation::Engine* engine) {
            DO(engine, "click feat_card:4 --wait");
            DO(engine, "assert mod_stage.geometry.border.width > 100");
            DO(engine, "click btn_open_modal --wait");
            DO(engine, "assert gal_info_modal.open == true");
            MaybeCapture(engine, S("11_modal_open.png"));
            DO(engine, "key Escape --wait");
        } },
        { "Featured_TableCard_OpensTableView", [](Automation::Engine* engine) {
            DO(engine, "click feat_card:5 --wait");
            DO(engine, "assert tbl_stage.geometry.border.width > 100");
            MaybeCapture(engine, S("12_table_view.png"));
        } },
        { "TagInput_RemoveIconTag_DecrementsCount", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::TagInput);
            DO(engine, "assert stage_tags.count == 3");
            DO(engine, "assert tag_icon --in tag:0");
            DO(engine, "click __remove --in tag:0 --wait");
            DO(engine, "assert stage_tags.count == 2");
        } },
        { "MultiSelect_ChooseIconRow_UpdatesSelection", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::MultiSelect);
            DO(engine, "click stage_ms --wait");
            DO(engine, "assert target_icon --in __row:1");
            DO(engine, "click __row:1 --in stage_ms_flyout --wait");
            DO(engine, "assert stage_ms.selectedCount == 1");
            DO(engine, "key Escape --wait");
        } },
        { "TreeView_ExpandParent_RevealsChild", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::TreeView);
            DO(engine, "assert tv_stage.geometry.border.width > 100");
            DO(engine, "assert __row:21 missing");
            DO(engine, "click __tv_chevron --in __row:20 --wait");
            DO(engine, "assert __row:21");
            MaybeCapture(engine, S("13_tree_view.png"));
        } },
        { "Desktop_FileDialogs_ReportSelectionAndFailures", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Desktop);
            DO(engine, "desktop files photo.png");
            DO(engine, "click open_image --wait");
            DO(engine, "assert native_selection.text == photo.png");
            DO(engine, "desktop files one.txt,two.txt");
            DO(engine, "click open_many --wait");
            DO(engine, "assert selected_1.text == two.txt");
            DO(engine, "desktop accept");
            DO(engine, "click reveal_path --wait");
            DO(engine, "assert shell_result.text == Accepted");
            DO(engine, "desktop cancel");
            DO(engine, "click save_file --wait");
            DO(engine, "assert native_selection.text == Cancelled");
            DO(engine, "desktop files Documents");
            DO(engine, "click pick_folder --wait");
            DO(engine, "assert native_selection.text == Documents");
            DO(engine, "desktop fail");
            DO(engine, "click open_file --wait");
            DO(engine, "assert native_selection.text == Failed");
        } },
        { "Desktop_MessageButtons_ReportChosenAction", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Desktop);
            DO(engine, "desktop button 1");
            DO(engine, "click unsaved --wait");
            DO(engine, "assert message_result.text == Discard");
            DO(engine, "desktop button 1");
            DO(engine, "click confirm_delete --wait");
            DO(engine, "assert message_result.text == Cancel");
        } },
        { "Desktop_ClipboardPaste_RestoresCopiedText", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::Desktop, S("copy_text"));
            DO(engine, "click copy_text --wait");
            DO(engine, "assert clipboard_result.text == Copied");
            DO(engine, "type clipboard_text replaced");
            DO(engine, "click paste_text --wait");
            DO(engine, "assert clipboard_text.value == \"Hello from LoopUI!\"");
        } },
        { "CustomShaders_PhotoStudio_CompareAndChangeImage", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::CustomShaders);
            DO(engine, "assert photo.data.ready == true");
            DO(engine, "assert photo.data.shader == true");
            MaybeCapture(engine, S("14_photo_studio.png"));
            DO(engine, "click mono --wait");
            DO(engine, "assert saturation.value == 0");
            DO(engine, "drag photo_canvas --by 180,0 --wait");
            DO(engine, "assert split.value > 0.65");
            DO(engine, "desktop files missing-photo.jpg");
            DO(engine, "click open_photo --wait");
            DO(engine, "assert photo_error");
            DO(engine, "assert photo.data.ready == true");
            DO(engine, "click sample --wait");
            DO(engine, "assert photo_error missing");
        } },
        { "CustomShaders_Aurora_RespectsMotionAndPointer", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::CustomShaders, S("aurora"));
            DO(engine, "assert aurora_sky.data.animated == true");
            MaybeCapture(engine, S("16_aurora.png"));
            const auto still = CenterColor(engine, S("aurora_sky"));
            DO(engine, "wait --frames 10");
            CHECK(CenterColor(engine, S("aurora_sky")) == still);
            DO(engine, "hover aurora_sky");
            CHECK(CenterColor(engine, S("aurora_sky")) != still);
            DO(engine, "prefer motion full --wait");
            const auto firstFrame = CenterColor(engine, S("aurora_sky"));
            DO(engine, "wait --frames 30");
            CHECK(CenterColor(engine, S("aurora_sky")) != firstFrame);
            DO(engine, "click ember --wait");
            DO(engine, "assert hue.value > 0.9");
        } },
        { "CustomShaders_HolographicCard_ReflectsPointer", [](Automation::Engine* engine) {
            OpenPage(engine, PageId::CustomShaders, S("holographic_card"));
            MaybeCapture(engine, S("17_hologram.png"));
            const auto before = CenterColor(engine, S("foil"));
            DO(engine, "hover foil_card");
            CHECK(CenterColor(engine, S("foil")) != before);
            DO(engine, "click chrome --wait");
            DO(engine, "assert iridescence.value == 0");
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
            DO(engine, "assert scanlines.value == 0");
            CHECK(CenterColor(engine, S("crt_screen")) != filtered);
            DO(engine, "perf --reset");
            DO(engine, "wait --frames 1");
            DO(engine, "perf shader.surfaceCreates == 0");
            DO(engine, "perf shader.surfaceReuses == 0");
            MaybeCapture(engine, S("18_sunset.png"));
            DO(engine, "click vhs --wait");
            DO(engine, "assert fringing.value == 4");
            DO(engine, "wait --frames 1");
            DO(engine, "perf shader.surfaceReuses > 0");
        } },
    };

    void RunGalleryCase(const GalleryCase& test)
    {
        LoopTest::TempDir dataDir(S("gallery"));
        if (!CHECK(dataDir.Ready)) return;
        Session* app = OpenApp(Harness::Cli::GalleryApp::CreateConfig(), { 1360, 860 }, true, dataDir.Path, g_shotDir);
        DO(app->Engine, "wait --frames 2");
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
    for (const GalleryCase& test : c_tests) runner.Run(test.Name, [&] { RunGalleryCase(test); });
    Host::ShutdownProcess();
    return runner.Result();
}
