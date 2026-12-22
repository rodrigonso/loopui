#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include <initializer_list>

namespace Harness::Cli
{
    namespace
    {
        constexpr const char* c_target =
            "  Target: ID or --id, --type, --name, --text, --element 0x...; narrow with --in ID.\n"
            "  Or use --path a/b/c alone, starting at the root.\n";
        constexpr const char* c_condition =
            "  Condition: target [exists | missing | property OP value]. Operators: == != < <= > >= contains.\n"
            "  Examples: field value == Hello, count text >= 3, --type modal open == true, card style.opacity == 1.\n"
            "  Properties default to data (value means data.value) unless the element owns the field.\n";
        constexpr const char* c_wait = "  --wait [--timeout-ms N] lets the app settle and reports result.settled.\n";
        constexpr const char* c_observe =
            "  --observe ID returns result.observed. If null, check hint.observation; don't repeat the action.\n";
        constexpr const char* c_offset = "  --offset X,Y aims from the target's top-left instead of its centre.\n";

        constexpr auto c_action = { c_wait, c_observe };
        constexpr auto c_targetAction = { c_wait, c_observe, c_target };
        constexpr auto c_offsetAction = { c_offset, c_wait, c_observe, c_target };

        struct HelpEntry
        {
            const SChar* Command;
            const char* Text;
            std::initializer_list<const char*> Notes = {};
        };

        // The full reference prints Text in order. A single topic also gets its shared notes.
        constexpr HelpEntry c_help[] = {
            { nullptr, "usage: loopui [--session NAME] <command> [arguments]\n"
                "       loopui help <command> | loopui <command> --help\n\n"
                "Session (--session NAME may appear before or after the command)\n" },
            { S("start"), "  start [app|path] [--no-build] [--restart] [--config Debug|Release] [--arch x64|arm64]\n"
                "        [--sdk VER|PATH] [--data-dir DIR]\n"
                "        [--size WxH] [--scale N] [--theme light|dark] [--time live|stepped]\n"
                "        [--clock TIME] [--reduced-motion]\n"
                "    Build and launch offscreen (1280x800 logical pixels, scale 1, dark theme by default).\n"
                "    Re-running keeps data and launch options, hot-reloading app changes when available.\n"
                "    --restart forces a fresh process. --no-build uses an existing binary or fails with\n"
                "    stale_build if sources are newer. Example local time: --clock 2026-01-15T09:30.\n"
                "    The app keeps running between commands; --time stepped holds time still instead.\n" },
            { S("stop"), "  stop    Quit a launched app, or detach from a window.\n" },
            { S("reload"), "  reload    Run App::Shutdown and App::Initialize in place, keeping data and process.\n"
                "    Hot-reload builds also unload and reload the app module.\n" },
            { S("windows"), "  windows    List running windows that accept attachment requests.\n" },
            { S("attach"), "  attach <pid|app|path>    Request control of a live window. The app must allow Attach.\n"
                "    A name or path can launch an app if it isn't running.\n" },
            { S("detach"), "  detach    End the session without closing the attached window.\n" },
            { S("status"), "  status    Show the running app.\n" },
            { S("logs"), "  logs [--tail N]    Show the end of the app's log.\n" },
            { S("view"), "  view [--tail N] [--foreground]    Watch and switch between active sessions.\n" },
            { S("gallery"), "  gallery [--foreground]    Open the interactive LoopUI component gallery.\n" },
            { S("resize"), "  resize WxH [--wait] [--observe ID]    Resize the viewport in logical pixels.\n", c_action },
            { S("prefer"), "  prefer [theme light|dark | scale N | motion full|reduced] [--wait]\n"
                "    Change a setting or report systemTheme, effectiveTheme, themeOverridden, scale and motion.\n"
                "    Use --wait to settle theme crossfades.\n" },
            { S("desktop"), "  desktop files PATH[,PATH...] | button INDEX | cancel | fail | accept\n"
                "    Answer the next desktop request.\n" },
            { S("clock"), "  clock [set TIME] [--wait]    Read or set local time.\n"
                "    Example: clock set 2026-01-15T09:30\n" },
            { S("http"), "  http route PATTERN [--method M] [--times N] [--status N] [--json TEXT | --body FILE] [--headers JSON]\n"
                "  http fail|hold PATTERN [--method M] [--times N]\n"
                "  http release [ID] [--wait] | offline | live\n"
                "  http requests [--url PATTERN] [--count N] [--reset]\n" },
            { S("files"), "  files changes [--reset]    List changes in the app's data directory.\n"
                "  files put PATH --from FILE    Copy a file into that directory.\n" },
            { S("run"), "  run <file|-> [--keep-going]    Run one command per line; stop at the first failure by default.\n"
                "    PowerShell: 'click field','type Hello' | loopui run -\n" },
            { S("test"), "  test [app] [file|dir ...] [--only TEXT] [--no-build] [--config Debug|Release] [--arch x64|arm64]\n"
                "       [--sdk VER|PATH]\n"
                "    Build and run .test files (default: the app's tests directory), each in a fresh app with fresh data.\n"
                "    In an SDK project, app defaults to the app in loopui.json.\n" },

            { nullptr, "\nProject & SDK\n" },
            { S("new"), "  new <Name> [--path DIR] [--sdk VER|PATH] [--no-build]\n"
                "    Create an app in DIR or ./Name, pin the SDK in loopui.json, then build and test it.\n" },
            { S("build"), "  build [app] [--config Debug|Release] [--arch x64|arm64] [--no-hot-reload]\n"
                "        [--keep-going] [--sdk VER|PATH]\n"
                "    Ensure the pinned SDK is installed and build the app.\n" },
            { S("sdk"), "  sdk [list | install [ver] | upgrade [ver] | remove <ver>]\n"
                "    List SDKs and active paths, install, upgrade loopui.json to a release, or remove an SDK.\n" },
            { S("docs"), "  docs [topic|symbol [query]] [--raw] [--sdk VER|PATH]\n"
                "    List guides, read a guide or API symbol, or filter sections. --raw prints text instead of JSON.\n" },
            { S("doctor"), "  doctor    Check the local toolchain and installed SDKs.\n" },
            { S("version"), "  version    Report CLI and automation protocol versions, home directory and active SDK.\n" },

            { nullptr, "\nObserve\n" },
            { S("query"), "  query [target] [--depth N] [--fields a,b.c] [--diagnostics] [--interactive]\n"
                "    Show the UI tree. Depth defaults to 0 for a target, unlimited without one or with\n"
                "    --interactive (controls, focus, values, drag offsets) or --diagnostics (layout issues only).\n"
                "    --fields uses assert paths: text for labels, value for editors, geometry.border for bounds.\n"
                "    Examples: query --interactive --in panel; query field --fields value,caret,behavior.disabled\n", { c_target } },
            { S("screenshot"), "  screenshot [target] [--out PATH]    Save the last frame or one element as a PNG.\n"
                "  screenshot [target] --reference PNG [--origin X,Y] [--tolerance N] [--out PATH]\n"
                "    Count pixels that differ from the reference.\n", { c_target } },
            { S("ink"), "  ink [target] [--tolerance N]    Find the bounds drawn against the background.\n"
                "  ink --at X,Y    Read the colour at a logical position.\n", { c_target } },

            { nullptr, "\nAct (all actions accept both options below; --observe ID also works with any wait)\n" },
            { nullptr, c_wait },
            { nullptr, c_observe },
            { S("click"), "  click <target> [--button right|middle] [--count 2|3] [--modifiers A+B]\n"
                "    --count 2 is a double-click. result.activated says whether the control received the click.\n", c_offsetAction },
            { S("hover"), "  hover <target>    Rest the pointer on the target.\n", c_offsetAction },
            { S("drag"), "  drag <target> (--to ID | --by DX,DY) [--modifiers A+B]\n"
                "    Drag to another element or by a distance in logical pixels.\n"
                "    Example: drag volume --by 40,0 --wait --observe volume\n", c_offsetAction },
            { S("drop"), "  drop <target> [--files P,P] [--virtual P,P] [--url URL] [--plain TEXT] [--html HTML] [--image PNG] [--hold]\n"
                "    Drop content from another app. --hold leaves the drag over the target; drop --leave carries it away.\n", c_offsetAction },
            { nullptr, "  For click, hover, drag and drop:" },
            { nullptr, c_offset },
            { S("type"), "  type [target] <text>    Click the target first, or type into the active editor.\n"
                "    To replace: click ID, key Primary+a, then type TEXT (no ID).\n", c_targetAction },
            { S("key"), "  key <chord>    Examples: enter, Primary+s, Shift+arrow-down, +.\n"
                "  key --action <id> [--modifiers Shift]    Press the bound shortcut, e.g. edit.deleteWordPrevious.\n", c_action },
            { S("scroll"), "  scroll <target> [up|down|left|right [N]] [--by DX,DY] [--unit pixel|line] [--phase P] [--modifiers A+B]\n"
                "    Defaults to 300 pixels, or 3 lines with --unit line.\n"
                "  scroll --into-view <target>    Scroll ancestors to bring the target into view.\n", c_targetAction },
            { S("magnify"), "  magnify <target> [--delta F] [--phase P] [--modifiers A+B]\n", c_targetAction },
            { S("pointer"), "  pointer <move|down|up> X,Y [--button left|right|middle] [--modifiers A+B]\n"
                "    Send raw pointer input at a position.\n", c_action },
            { S("touch"), "  touch <down|move|up|cancel> <id> X,Y [--modifiers A+B]\n"
                "    Send raw touch input; use distinct contact ids for multi-touch.\n", c_action },

            { nullptr, "\nTime and checks\n" },
            { S("wait"), "  wait [condition] [--timeout-ms N]    Wait for a condition or an idle app, up to 5 s by default.\n"
                "  wait --user-idle [--timeout-ms N]    Wait for 500 ms of quiet in a live window.\n"
                "    Inspect with --observe ID, query or screenshot before acting again.\n",
                { c_observe, c_condition, c_target } },
            { S("step"), "  step N [--delta-us N]    Skip exactly N frames ahead, 60 to a second. To see a result, use wait.\n", { c_observe } },
            { S("assert"), "  assert <condition>    Check a condition once.\n", { c_condition, c_target } },
            { S("perf"), "  perf [target] [--top N] [--by COUNTER]    Report counts, busiest elements and frame times.\n"
                "    Counts cover the app or target subtree since startup or the last --reset.\n"
                "  perf [target] <count> <op> <number>    Check a count: perf text.shaped == 0.\n"
                "  perf --reset    Start counting again from zero.\n", { c_target } },

            { nullptr, "\nShared options\n" },
            { nullptr, c_target },
            { nullptr, c_condition },
        };

        bool Write(const char* text) { return Platform::WriteOutput(text, (u32)strlen(text)); }
    }

    int ShowHelp(const SChar* topic)
    {
        if (!topic)
        {
            for (const auto& entry : c_help)
                if (!Write(entry.Text)) return 2;
            return 0;
        }

        if (Is(topic, S("--version"))) topic = S("version");
        for (const auto& entry : c_help)
        {
            if (!Is(entry.Command, topic)) continue;
            if (!Write(entry.Text)) return 2;
            for (const char* note : entry.Notes)
                if (!Write(note)) return 2;
            return 0;
        }
        Detail(S("command"), Text(topic));
        Invalid(S("Unknown help topic."));
        return Usage();
    }
}
