#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include "loopui/core/time.h"

namespace Harness::Cli
{
    namespace
    {
        constexpr Automation::OptionInfo c_options[OptionCount] = {
            { S("--session"), true }, { S("--data-dir"), true }, { S("--size"), true }, { S("--scale"), true },
            { S("--theme"), true }, { S("--clock"), true },
            { S("--tail"), true }, { S("--keep-going"), false }, { S("--console"), false }, { S("--view"), false }, { S("--reduced-motion"), false },
            { S("--script"), true }, { S("--watch"), false }, { S("--only"), true }, { S("--no-build"), false }, { S("--path"), true },
            { S("--sdk"), true }, { S("--config"), true }, { S("--arch"), true }, { S("--release-harness"), false }, { S("--target"), true },
            { S("--restart"), false }, { S("--no-hot-reload"), false }, { S("--raw"), false },
        };

        bool TakesValue(const SChar* name)
        {
            for (const auto& option : c_options)
                if (Is(name, option.Name)) return option.TakesValue;
            return Automation::TakesValue(name);
        }

        bool ParseArguments(const Platform::Arguments& arguments, u32 allowed, u32 minPositionals, u32 maxPositionals)
        {
            Automation::ArgumentSlots slots = { g_values, g_positionals, c_maxPositionals };
            const bool read = Automation::ReadArguments(arguments.Values + 2, arguments.Count - 2, c_options, OptionCount, allowed,
                minPositionals, maxPositionals, &slots);
            g_positionalCount = slots.PositionalCount;
            if (read) return true;
            if (slots.Option) Detail(S("option"), Text(slots.Option));
            return Invalid(slots.Problem);
        }

        struct Command
        {
            const SChar* Name;
            void (*Run)();
            u32 Options;
            u32 MinPositionals;
            u32 MaxPositionals;
        };
        constexpr Command c_commands[] = {
            { S("start"), Start, Bit(OSession) | Bit(ODataDir) | Bit(OConsole) | Bit(OView) | c_launchOptions, 0, 1 },
            { S("stop"), Stop, Bit(OSession), 0, 0 },
            { S("reload"), Reload, Bit(OSession), 0, 0 },
            { S("status"), Status, Bit(OSession), 0, 0 },
            { S("logs"), Logs, Bit(OSession) | Bit(OTail), 0, 0 },
        };
        const Command* FindCommand(const SChar* name)
        {
            for (const auto& command : c_commands)
                if (Is(name, command.Name)) return &command;
            return nullptr;
        }

        constexpr const char* c_usage =
            "usage: loopui <command> [arguments] [--session NAME]\n"
            "\n"
            "Session\n"
            "  start <app|path> [--console] [--view] [--data-dir DIR] [--size WxH] [--scale N] [--theme light|dark]\n"
            "        [--clock TIME] [--reduced-motion]       Launch an app under the harness, offscreen at WxH\n"
            "                                                logical pixels (1280x800 by default). --console opens\n"
            "                                                a terminal showing each command; --view opens a live\n"
            "                                                window showing the screen the agent sees.\n"
            "                                                --scale, --theme and --reduced-motion set the display\n"
            "                                                scale (1 by default), the system theme (dark) and\n"
            "                                                motion the app sees, as prefer does while it runs.\n"
            "                                                --clock sets its local time, 2026-01-15T09:30, which\n"
            "                                                then moves with frame time.\n"
            "                                                An app older than its sources fails with stale_build.\n"
            "  stop                                          Quit the app.\n"
            "  reload                                        Reload the app in place (App::Shutdown -> App::Initialize,\n"
            "                                                keeping the same process and data directory; unloads and\n"
            "                                                reloads the module in hot-reload builds).\n"
            "  dev [app] [--restart] [--script FILE] [--watch] [--console] [--view] [--data-dir DIR] [--size WxH]\n"
            "      [--scale N] [--theme light|dark] [--clock TIME] [--reduced-motion]\n"
            "                                                Build the app and hot-reload it if running (or start it\n"
            "                                                with the data and options it had). --restart forces a\n"
            "                                                full rebuild and fresh process. --watch repeats whenever\n"
            "                                                a source file changes, for a person: it never returns.\n"
            "  status                                        Show the running app.\n"
            "  logs [--tail N]                               Show the end of the app's log.\n"
            "  watch [--tail N]                              Follow the commands run in the session, for a person.\n"
            "  view [--tail N]                               Open a live window showing the session's screen and activity.\n"
            "  resize W H [--wait]                           Resize the app's viewport, in logical pixels.\n"
            "  prefer [theme light|dark | scale N | motion full|reduced] [--wait]\n"
            "                                                Change a system setting while the app runs, or\n"
            "                                                report them all (systemTheme vs effectiveTheme,\n"
            "                                                themeOverridden, scale, motion). Pass --wait to\n"
            "                                                settle theme crossfades.\n"
            "  clock [set TIME] [--wait]                     The app's local time, or set it: clock set\n"
            "                                                2026-01-15T09:30. It moves with frame time.\n"
            "  run <file|-> [--keep-going]                   Run commands from a file or stdin, one per line.\n"
            "Test\n"
            "  test [app] [file|dir ...] [--only TEXT] [--no-build] [--config Debug|Release] [--arch x64|arm64] [--release-harness]\n"
            "                                                Build the app and run its .test files, from its\n"
            "                                                tests directory unless named, each test in a fresh\n"
            "                                                app with fresh data. In an SDK app with loopui.json,\n"
            "                                                app defaults to the project's app.\n"
            "Project & SDK\n"
            "  new <Name> [--path DIR] [--sdk VER|PATH] [--no-build]\n"
            "                                                Create an app from LoopUI's template in DIR or ./Name,\n"
            "                                                pinned to the SDK in loopui.json, then build and test it.\n"
            "  build [--config Debug|Release] [--arch x64|arm64] [--release-harness] [--no-hot-reload] [--target T] [--keep-going] [--sdk VER|PATH]\n"
            "                                                Ensure the app's pinned SDK is installed and build the app.\n"
            "  upgrade [version]                             Install a LoopUI SDK release (newest unless named) and\n"
            "                                                update loopui.json with its version and SHA-256.\n"
            "  sdk [list | install [ver] | remove <ver> | path [ver]]\n"
            "                                                Manage installed LoopUI SDKs under LOOPUI_HOME.\n"
            "  docs [topic|symbol [query]] [--raw] [--sdk VER|PATH]\n"
            "                                                List guides, read a guide or API symbol, or filter sections\n"
            "                                                by query (--raw prints plain text instead of JSON).\n"
            "  doctor                                        Check the local toolchain and installed SDKs.\n"
            "  version                                       Report the CLI version, home directory and active SDK.\n"
            "Observe\n"
            "  query [target] [--depth N] [--fields a,b.c] [--diagnostics] [--interactive]\n"
            "                                                The UI tree, or the elements a target matches and their\n"
            "                                                descendants to --depth (0 by default). --diagnostics\n"
            "                                                returns only elements with layout diagnostics. --interactive\n"
            "                                                returns compact summaries of interactive elements.\n"
            "  screenshot [target] [--out PATH]              Save the last frame, or one element, as a PNG.\n"
            "  screenshot [target] --reference PNG [--origin X,Y] [--tolerance N] [--out PATH]\n"
            "                                                Count the pixels that differ from a reference image.\n"
            "  ink [target] [--tolerance N]                  The bounds of what is drawn against the background.\n"
            "  ink --at X,Y                                  The colour at a logical position.\n"
            "Act (add --wait to let the app settle afterwards; the result says whether it did)\n"
            "  click <target> [--button right|middle] [--count 2|3] [--modifiers A+B]\n"
            "                                                --count 2 is a double-click.\n"
            "  hover <target>                                Rest the pointer on the target.\n"
            "  drag <target> --to <id> | --by DX,DY [--modifiers A+B]\n"
            "                                                Press on the target, move to the id or by DX,DY\n"
            "                                                logical pixels, and release.\n"
            "  drop <target> [--files P,P] [--virtual P,P] [--url URL] [--plain TEXT] [--html HTML] [--image PNG]\n"
            "       [--hold]                                 Drag files, a link, text, HTML or an image in from\n"
            "                                                another app and drop it on the target. --hold leaves\n"
            "                                                the drag over it; drop --leave carries it away.\n"
            "  click, hover, drag and drop take --offset X,Y: where in the target to aim, from its top-left,\n"
            "  rather than its centre.\n"
            "  type [id] <text>                              Types into the id, or the focused input.\n"
            "  key <chord>                                   For example enter, Primary+s, Shift+arrow-down, +.\n"
            "  key --action <id> [--modifiers Shift]         Press what the action is bound to here, e.g. edit.deleteWordPrevious.\n"
            "  scroll <target> [up|down|left|right [N]] [--x N] [--y N] [--unit pixel|line] [--phase P] [--modifiers A+B]\n"
            "  scroll --into-view <target> [--wait]          Scroll scrollable ancestors so the target is in view.\n"
            "  magnify <target> [--delta F] [--phase P] [--modifiers A+B]\n"
            "  pointer <move|down|up> X Y [--button left|right|middle] [--modifiers A+B]\n"
            "                                                Raw pointer input at a position, for any other gesture.\n"
            "  touch <down|move|up|cancel> <id> X Y [--modifiers A+B]\n"
            "                                                Raw touch contact input (multi-touch via contact id).\n"
            "Time and checks\n"
            "  wait [condition] [--max-frames N] [--timeout-ms N]\n"
            "                                                Until the condition holds, or the app is idle.\n"
            "  wait --frames N [--delta-us N]                Step exactly N frames of virtual time.\n"
            "  assert <condition>                            Check a condition once.\n"
            "Perf (counts of the app's work since the app started or the last --reset)\n"
            "  perf [target] [--top N] [--by COUNTER]        Report the counts, the busiest elements and frame\n"
            "                                                times; with a target, its subtree's counts.\n"
            "  perf [target] <count> <op> <number>           Check a count: perf text.shaped == 0.\n"
            "  perf --reset                                  Start counting again from zero.\n"
            "\n"
            "A target is an element id, or --id, --type, --name, --text, --element 0x..., --path a/b/c,\n"
            "and --in ID to keep to the elements inside one with that id.\n"
            "A condition is a target, then missing, or a property, an operator and a value: field missing,\n"
            "field.value == Hello, count.text >= 3. Operators: == != < <= > >= contains. A property is read\n"
            "from data unless it is one of the element's own fields: value is data.value. With target\n"
            "options, write the property as .path: --type dialog .open == true.\n"
            "App commands accept --frame N, which fails with stale_frame if the UI has moved on.\n";

        const SChar* SessionArgument(const Platform::Arguments& arguments)
        {
            for (u32 i = 2; i + 1 < arguments.Count; ++i)
            {
                if (Is(arguments.Values[i], S("--"))) break;
                if (Is(arguments.Values[i], S("--session")))
                    return ValidSessionName(arguments.Values[i + 1]) ? arguments.Values[i + 1] : nullptr;
                if (TakesValue(arguments.Values[i])) ++i;
            }
            return S("default");
        }
    }

    SArena* g_arena = nullptr;
    SArena* g_scriptArena = nullptr;

    const SChar* g_error = nullptr;
    bool g_transport = false;
    Json::Value g_details = {};
    Json::Value g_hint = {};
    Json::Value g_result = {};
    u32 g_frame = 0;

    const SChar* g_values[OptionCount] = {};
    const SChar* g_positionals[c_maxPositionals] = {};
    u32 g_positionalCount = 0;

    bool Fail(const SChar* code)
    {
        if (!g_transport) g_error = code;
        return false;
    }
    bool FailTransport(const SChar* code)
    {
        if (!g_transport) g_error = code;
        g_transport = true;
        return false;
    }
    void Detail(const SChar* name, const Json::Value& value)
    {
        if (Json::IsNull(&g_details)) g_details = Json::MakeObject(g_arena, 4);
        Json::ObjectSet(g_arena, &g_details, name, value);
    }

    Json::Value Text(const SChar* text) { return Json::MakeString(g_arena, text); }
    Json::Value Text(const char* bytes, u32 length)
    {
        const u32 units = SStr_FromUtf8(bytes, length, nullptr, 0);
        auto* text = SArena_PushArrayRaw<SChar>(g_arena, (size_t)units + 1);
        SStr_FromUtf8(bytes, length, text, units);
        text[units] = 0;
        return Text(text);
    }
    Json::Value Object() { return Json::MakeObject(g_arena, 4); }
    void Set(Json::Value* object, const SChar* name, const Json::Value& value) { Json::ObjectSet(g_arena, object, name, value); }

    char* Utf8(SArena* arena, const SChar* text, u32* length)
    {
        const u32 units = SStr_Length(text);
        const u32 bytes = SStr_ToUtf8(text, units, nullptr, 0);
        auto* output = SArena_PushArrayRaw<char>(arena, (size_t)bytes + 2);
        SStr_ToUtf8(text, units, output, bytes);
        output[bytes] = 0;
        *length = bytes;
        return output;
    }

    SChar* Copy(SArena* arena, const SChar* text, u32 length)
    {
        auto* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
        SStr_CopyCounted(copy, length + 1, text, length);
        return copy;
    }

    bool StartsWith(const SChar* text, const SChar* part)
    {
        for (; *part; ++text, ++part)
            if (SChar_ToLowerAscii(*text) != SChar_ToLowerAscii(*part)) return false;
        return true;
    }
    bool EndsWith(const SChar* text, const SChar* part)
    {
        const u32 length = SStr_Length(text), partLength = SStr_Length(part);
        return length > partLength && !SStr_CompareIgnoreCaseAscii(text + length - partLength, part);
    }

    Json::Value Shorten(const SChar* text, u32 max)
    {
        u32 length = SStr_Length(text);
        if (length <= max) return Text(text);
        length = max;
        if (SChar_IsHighSurrogate(text[length - 1])) --length;
        auto* cut = SArena_PushArrayRaw<SChar>(g_arena, (size_t)length + 4);
        SStr_CopyCounted(cut, length + 1, text, length);
        SStr_Append(cut, length + 4, S("..."));
        return Text(cut);
    }

    const SChar* LastComponent(const SChar* path)
    {
        const SChar* last = path;
        for (const SChar* c = path; *c; ++c)
            if (*c == u'\\' || *c == u'/') last = c + 1;
        return last;
    }

    void ParentDirectory(const SChar* path, SChar* directory)
    {
        const u32 length = (u32)(LastComponent(path) - path);
        SStr_CopyCounted(directory, c_maxPath, path, length ? length - 1 : 0);
    }

    bool FullDirectoryPath(const SChar* path, SChar* full)
    {
        if (!Platform::FullPath(path, full, c_maxPath)) return false;
        u32 length = SStr_Length(full);
        while (length > 3 && (full[length - 1] == u'\\' || full[length - 1] == u'/')) full[--length] = 0;
        return true;
    }

    const SChar* StringField(const Json::Value* object, const SChar* name)
    {
        const auto* value = Field(object, name);
        return value && Json::IsString(value) ? Json::AsString(value) : S("");
    }

    bool Has(Option option) { return g_values[option] != nullptr; }
    bool Invalid(const SChar* message)
    {
        Detail(S("message"), Text(message));
        return FailTransport(S("invalid_arguments"));
    }

    bool OptionInteger(Option option, i64 low, i64 high, i64 fallback, i64* result, const SChar* message)
    {
        *result = fallback;
        return !Has(option) || Automation::ParseInteger(g_values[option], low, high, result) || Invalid(message);
    }

    u64 Random()
    {
        static u64 s_state = Time::GetHighResTicks() ^ (Platform::CurrentProcessID() << 32);
        u64 z = (s_state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }

    bool TempPath(const SChar* stem, const SChar* extension, SChar* path)
    {
        SChar temp[c_maxPath], name[64];
        SStr_Format(name, S("loopui-%s-%08x%s"), stem, (u32)Random(), extension);
        return Platform::TempDirectory(temp, c_maxPath) && FileSystem::JoinPath(temp, name, path, c_maxPath);
    }

    bool Standalone(const SChar* name)
    {
        return Is(name, S("run")) || Is(name, S("watch")) || Is(name, S("view")) || Is(name, S("build")) || Is(name, S("dev"))
            || Is(name, S("test")) || Is(name, S("new")) || Is(name, S("upgrade")) || Is(name, S("sdk")) || Is(name, S("docs"))
            || Is(name, S("doctor")) || Is(name, S("version")) || Is(name, S("--version"));
    }
    bool IsSessionCommand(const SChar* name) { return FindCommand(name) != nullptr; }

    int ExitCode() { return g_error ? (g_transport ? 2 : 1) : 0; }

    Json::Value ErrorObject()
    {
        auto error = Object();
        Set(&error, S("code"), Text(g_error));
        for (u32 i = 0; Json::IsObject(&g_details) && i < g_details.ObjectValue.Count; ++i)
            Set(&error, g_details.ObjectValue.Members[i].Key, g_details.ObjectValue.Members[i].Value);
        return error;
    }

    int Emit(u32 line)
    {
        auto output = Object();
        if (line) Set(&output, S("line"), Json::MakeNumber(line));
        Set(&output, S("ok"), Json::MakeBool(!g_error));
        if (g_frame) Set(&output, S("frame"), Json::MakeNumber(g_frame));
        if (g_error) Set(&output, S("error"), ErrorObject());
        else
        {
            Set(&output, S("result"), g_result);
            if (!Json::IsNull(&g_hint)) Set(&output, S("hint"), g_hint);
        }
        u32 length = 0;
        const char* text = Protocol::Encode(g_arena, output, &length);
        Platform::WriteOutput(text, length);
        return ExitCode();
    }

    int Usage()
    {
        const int code = Emit(0);
        Platform::WriteError(c_usage);
        return code;
    }

    void Reset()
    {
        SArena_Reset(g_arena);
        g_error = nullptr;
        g_transport = false;
        g_details = Json::MakeNull();
        g_hint = Json::MakeNull();
        g_result = Json::MakeNull();
        g_positionalCount = 0;
        g_openConsole = false;
        g_openView = false;
        for (auto& value : g_values) value = nullptr;
        const SChar* name = g_session.Name;
        g_session = Session();
        g_session.Name = name;
        if (!g_connected) g_frame = 0;
    }

    bool Parse(const Platform::Arguments& arguments, u32 options, u32 minPositionals, u32 maxPositionals)
    {
        if (!ParseArguments(arguments, options, minPositionals, maxPositionals)) return false;
        if (!Has(OSession)) return true;
        if (!ValidSessionName(g_values[OSession])) return Invalid(S("A session name has up to 32 letters, digits, '-' or '_'."));
        g_session.Name = g_values[OSession];
        return true;
    }

    void Perform(const Platform::Arguments& arguments, bool script)
    {
        Reset();
        const SChar* session = script ? g_session.Name : SessionArgument(arguments);
        const SChar* name = arguments.Count > 1 ? arguments.Values[1] : S("");
        const Command* command = FindCommand(name);
        if (script && Standalone(name)) Invalid(c_standaloneMessage);
        else if (Automation::IsCommand(name)) Forward(arguments, script);
        else if (!command) Invalid(arguments.Count > 1 ? S("Unknown command.") : S("No command given."));
        else if (Parse(arguments, script ? command->Options & ~Bit(OSession) : command->Options, command->MinPositionals,
                     command->MaxPositionals))
            command->Run();
        Record(arguments, session);
        if (g_openConsole) OpenConsole(session);
        if (g_openView) OpenView(session);
    }

    int Execute(const Platform::Arguments& arguments, u32 line)
    {
        Perform(arguments, line != 0);
        return Emit(line);
    }

    int Version(const Platform::Arguments& arguments)
    {
        Reset();
        if (!Parse(arguments, 0, 0, 0)) return Usage();
        g_result = Object();
        Set(&g_result, S("version"), Text(c_version));
        SChar home[c_maxPath] = {};
        if (Platform::HomeDirectory(home, c_maxPath)) Set(&g_result, S("home"), Text(home));
        Project project;
        if (FindProject(&project))
        {
            auto sdk = Object();
            if (project.SdkVersion[0]) Set(&sdk, S("version"), Text(project.SdkVersion));
            if (project.SdkPath[0]) Set(&sdk, S("path"), Text(project.SdkPath));
            Set(&g_result, S("sdk"), sdk);
        }
        return Emit(0);
    }
}

int main(int argc, char** argv)
{
    using namespace Harness;
    using namespace Harness::Cli;
    g_arena = SArena_Create();
    g_scriptArena = SArena_Create();
    SArena* input = SArena_Create();
    const auto arguments = Platform::ReadArguments(input, argc, argv);
    const SChar* name = arguments.Count > 1 ? arguments.Values[1] : S("");
    if (Is(name, S("help")) || Is(name, S("--help")) || Is(name, S("-h")))
    {
        Platform::WriteOutput(c_usage, (u32)strlen(c_usage));
        return 0;
    }
    if (Is(name, S("run"))) return RunScript(arguments);
    if (Is(name, S("build"))) return BuildCmd(arguments);
    if (Is(name, S("dev"))) return Dev(arguments);
    if (Is(name, S("test"))) return Test(arguments);
    if (Is(name, S("new"))) return New(arguments);
    if (Is(name, S("upgrade"))) return Upgrade(arguments);
    if (Is(name, S("sdk"))) return Sdk(arguments);
    if (Is(name, S("docs"))) return Docs(arguments);
    if (Is(name, S("doctor"))) return Doctor(arguments);
    if (Is(name, S("version")) || Is(name, S("--version"))) return Version(arguments);
    if (Is(name, S("watch"))) return Watch(arguments);
    if (Is(name, S("view"))) return View(arguments);
    const int code = Execute(arguments, 0);
    Disconnect();
    if (Is(g_error, S("invalid_arguments"))) Platform::WriteError(c_usage);
    return code;
}
