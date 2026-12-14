#include "tests/test_common.h"
#include "harness/automation/automation.h"
#include "harness/cli/gallery/state.h"
#include "loopui/host/host_internal.h"
#include "loopui/ui/settings.h"
#include <stdlib.h>

namespace
{
    namespace Automation = Harness::Automation;

    void Print(const Json::Value& value)
    {
        const SArenaTemp arena = SArena_BeginScratch();
        const SChar* text = Json::Serialize(arena.Arena, value, false);
        const u32 units = SStr_Length(text);
        const u32 bytes = SStr_ToUtf8(text, units, nullptr, 0);
        auto* utf8 = SArena_PushArrayRaw<char>(arena.Arena, (size_t)bytes + 1);
        SStr_ToUtf8(text, units, utf8, bytes);
        utf8[bytes] = 0;
        printf("%s\n", utf8);
        SArena_EndScratch(arena);
    }

    const Json::Value& Do(Automation::Engine* engine, const SChar* line, int sourceLine)
    {
        ++LoopTest::g_checks;
        const Json::Value& reply = Automation::Run(engine, line);
        if (!Automation::Succeeded(reply))
        {
            ++LoopTest::g_failures;
            printf("  FAIL %s, line %d: ", LoopTest::g_currentCase, sourceLine);
            Print(reply);
        }
        return reply;
    }
#define DO(engine, line) Do(engine, S(line), __LINE__)

    void MaybeCapture(Automation::Engine* engine, const SChar* shotDir, const SChar* filename)
    {
        if (!shotDir || !shotDir[0]) return;
        SChar full[FileSystem::MaxPathLength] = {};
        if (!FileSystem::JoinPath(shotDir, filename, full, FileSystem::MaxPathLength)) return;
        SChar cmd[FileSystem::MaxPathLength + 32];
        SStr_Format(cmd, S("screenshot --out \"%s\""), full);
        Do(engine, cmd, __LINE__);
    }

    void RunGallerySuite(const char* shotDirUtf8)
    {
        const bool capture = shotDirUtf8 && shotDirUtf8[0] != 0;
        SChar shotDir[FileSystem::MaxPathLength] = {};
        if (capture) SStr_FromUtf8(shotDirUtf8, (u32)strlen(shotDirUtf8), shotDir, FileSystem::MaxPathLength);

        LoopTest::TempDir dataDir(S("gallery"));
        Host::Config app = Harness::Cli::GalleryApp::CreateConfig();
        Host::Offscreen::Desc desc = {};
        desc.App = &app;
        desc.AppDataDirectory = dataDir.Ready ? dataDir.Path : nullptr;
        desc.Size = { 1360, 860 };
        desc.ReducedMotion = true;

        Host::Offscreen::Instance* host = Host::Offscreen::Create(desc);
        Automation::Engine* engine = Automation::Create({ .Host = host, .ImageDirectory = capture ? shotDir : nullptr });

        LoopTest::g_currentCase = "Overview page";
        DO(engine, "wait --frames 2");
        DO(engine, "assert overview_hero.geometry.border.width > 100");
        DO(engine, "assert featured_grid.geometry.border.width > 100");
        MaybeCapture(engine, shotDir, S("01_overview_dark.png"));

        DO(engine, "click bar_theme --wait");
        MaybeCapture(engine, shotDir, S("01_overview_light.png"));
        DO(engine, "click bar_theme --wait");

        DO(engine, "click bar_studio --wait");
        DO(engine, "assert studio_popover.open == true");
        MaybeCapture(engine, shotDir, S("02_studio_popover.png"));
        DO(engine, "key Escape --wait");

        LoopTest::g_currentCase = "Theme Studio page";
        DO(engine, "click nav_item:1 --wait");
        DO(engine, "assert studio_card.geometry.border.width > 100");
        DO(engine, "assert tok_grid.geometry.border.width > 100");
        MaybeCapture(engine, shotDir, S("03_theme_studio.png"));

        LoopTest::g_currentCase = "Text page";
        DO(engine, "click nav_item:2 --wait");
        DO(engine, "assert txt_stage.geometry.border.width > 100");
        DO(engine, "assert txt_scale_card.geometry.border.width > 100");
        DO(engine, "assert stage_rich.geometry.border.width > 100");
        MaybeCapture(engine, shotDir, S("04_text.png"));

        LoopTest::g_currentCase = "Icons page";
        DO(engine, "click nav_item:3 --wait");
        DO(engine, "assert icons_grid.geometry.border.width > 100");
        MaybeCapture(engine, shotDir, S("05_icons.png"));
        DO(engine, "type icon_search Folder --wait");
        DO(engine, "assert icons_count.text contains \"of\"");
        {
            SChar clickFolder[64];
            SStr_Format(clickFolder, S("click ic_tile:%u --wait"), (u32)Icons::Id::Folder);
            Do(engine, clickFolder, __LINE__);
        }
        DO(engine, "assert icon_sel_pill.geometry.border.width > 40");
        MaybeCapture(engine, shotDir, S("06_icons_filtered.png"));

        LoopTest::g_currentCase = "Button story and live controls";
        DO(engine, "click nav_item:4 --wait");
        DO(engine, "assert btn_stage.geometry.border.width > 100");
        DO(engine, "click stage_btn --wait");
        DO(engine, "click ctrl_btn_ld --wait");
        MaybeCapture(engine, shotDir, S("07_button_story.png"));
        DO(engine, "click ctrl_btn_ld --wait");

        LoopTest::g_currentCase = "Featured component jumps";
        DO(engine, "click nav_item:0 --wait");
        DO(engine, "click feat_card:1 --wait");
        DO(engine, "assert ed_stage.geometry.border.width > 100");
        MaybeCapture(engine, shotDir, S("08_text_editor.png"));

        DO(engine, "click nav_item:0 --wait");
        DO(engine, "click feat_card:2 --wait");
        DO(engine, "assert cal_stage.geometry.border.width > 100");
        MaybeCapture(engine, shotDir, S("09_date_calendar.png"));

        DO(engine, "click nav_item:0 --wait");
        DO(engine, "click feat_card:3 --wait");
        DO(engine, "assert tabs_stage.geometry.border.width > 100");
        MaybeCapture(engine, shotDir, S("10_tabs.png"));
        DO(engine, "click ctrl_tabs_reorder --wait");
        DO(engine, "drag __tabs_item:1 --to __tabs_item:3 --wait");
        DO(engine, "assert tabs_status.text == \"Reordered \\\"Overview\\\" (1 -> 3)\"");
        DO(engine, "click ctrl_tabs_tearout --wait");
        DO(engine, "drag __tabs_item:2 --by 0,120 --wait");
        DO(engine, "assert stage_doc_tabs.count == 3");
        DO(engine, "assert tabs_status.text == \"Torn out \\\"Activity\\\"\"");
        DO(engine, "click ctrl_tabs_restore --wait");
        DO(engine, "assert stage_doc_tabs.count == 4");

        DO(engine, "click nav_item:0 --wait");
        DO(engine, "click feat_card:4 --wait");
        DO(engine, "assert mod_stage.geometry.border.width > 100");
        DO(engine, "click btn_open_modal --wait");
        DO(engine, "assert gal_info_modal.open == true");
        MaybeCapture(engine, shotDir, S("11_modal_open.png"));
        DO(engine, "key Escape --wait");

        DO(engine, "click nav_item:0 --wait");
        DO(engine, "click feat_card:5 --wait");
        DO(engine, "assert tbl_stage.geometry.border.width > 100");
        MaybeCapture(engine, shotDir, S("12_table_view.png"));

        LoopTest::g_currentCase = "Composed TagInput and MultiSelect pages";
        DO(engine, "scroll --into-view nav_item:15 --wait");
        DO(engine, "click nav_item:15 --wait");
        DO(engine, "assert stage_tags.count == 3");
        DO(engine, "assert tag_icon --in tag:0");
        DO(engine, "click __remove --in tag:0 --wait");
        DO(engine, "assert stage_tags.count == 2");
        DO(engine, "scroll --into-view nav_item:18 --wait");
        DO(engine, "click nav_item:18 --wait");
        DO(engine, "click stage_ms --wait");
        DO(engine, "assert target_icon --in __row:1");
        DO(engine, "click __row:1 --in stage_ms_flyout --wait");
        DO(engine, "assert stage_ms.selectedCount == 1");
        DO(engine, "key Escape --wait");

        LoopTest::g_currentCase = "TreeView page";
        DO(engine, "scroll --into-view nav_item:40 --wait");
        DO(engine, "click nav_item:40 --wait");
        DO(engine, "assert tv_stage.geometry.border.width > 100");
        DO(engine, "assert __row:21 missing");
        DO(engine, "click __tv_chevron --in __row:20 --wait");
        DO(engine, "assert __row:21");
        MaybeCapture(engine, shotDir, S("13_tree_view.png"));

        LoopTest::g_currentCase = "Desktop page";
        DO(engine, "scroll --into-view nav_item:42 --wait");
        DO(engine, "click nav_item:42 --wait");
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
        DO(engine, "desktop button 1");
        DO(engine, "click unsaved --wait");
        DO(engine, "assert message_result.text == Discard");
        DO(engine, "desktop button 1");
        DO(engine, "click confirm_delete --wait");
        DO(engine, "assert message_result.text == Cancel");
        DO(engine, "scroll --into-view copy_text --wait");
        DO(engine, "click copy_text --wait");
        DO(engine, "assert clipboard_result.text == Copied");
        DO(engine, "type clipboard_text replaced");
        DO(engine, "click paste_text --wait");
        DO(engine, "assert clipboard_text.value == \"Hello from LoopUI!\"");

        Automation::Destroy(engine);
        Host::Offscreen::Destroy(host);
    }
}

int main(int argc, char** argv)
{
    const char* shotDir = (argc >= 3 && strcmp(argv[1], "--shots") == 0) ? argv[2] : nullptr;
    Host::InitializeProcess({ S("LoopUIGalleryTests"), nullptr, nullptr, true });
    printf("LoopUI Gallery Tests\n");
    RunGallerySuite(shotDir);
    printf("Gallery tests: %u checks, %u failures\n", LoopTest::g_checks, LoopTest::g_failures);
    Host::ShutdownProcess();
    return LoopTest::g_failures ? 1 : 0;
}
