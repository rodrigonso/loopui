#pragma once
#include "harness/automation/command.h"
#include "harness/common.h"
#include "harness/crash.h"
#include "harness/platform.h"
#include "harness/protocol.h"
#include "loopui/core/json.h"
#include "loopui/platform/filesystem/filesystem.h"

// The loopui CLI. It keeps named sessions of apps running under the harness, launches, rebuilds
// and stops them, runs scripts and tests, follows a session's activity and makes new apps. Every
// other command runs inside the app, in its automation engine: the CLI checks it, forwards it and
// prints the reply as one JSON line. Each command runs in one process, so its state is global.
namespace Harness::Cli
{
    using Platform::Result;

    constexpr u32 c_maxPath = FileSystem::MaxPathLength;
    constexpr const SChar* c_sizeMessage = S("--size takes WIDTHxHEIGHT in logical pixels from 1 to 16384, such as 1024x768.");
    constexpr const SChar* c_standaloneMessage = S("run, watch, dev, test and new run on their own, not in a script or a test.");

    // ── cli.cpp: a command's outcome, helpers, arguments and dispatch ────

    // Reset before each command.
    extern SArena g_arena;
    // Holds the script being run, or the tests; reset before each.
    extern SArena g_scriptArena;

    extern const SChar* g_error;
    // Whether the error is the CLI's or the session's, rather than the app's: exit code 2, not 1.
    extern bool g_transport;
    extern Json::Value g_details;
    extern Json::Value g_result;
    // The app's last completed frame, as its last reply gave it.
    extern u32 g_frame;

    bool Fail(const SChar* code);
    bool FailTransport(const SChar* code);
    void Detail(const SChar* name, const Json::Value& value);
    // Fails with invalid_arguments.
    bool Invalid(const SChar* message);

    // Values in g_arena.
    Json::Value Text(const SChar* text);
    Json::Value Text(const char* bytes, u32 length);
    Json::Value Object();
    void Set(Json::Value* object, const SChar* name, const Json::Value& value);
    Json::Value Shorten(const SChar* text, u32 max);
    // An object's string member, or "".
    const SChar* StringField(const Json::Value* object, const SChar* name);

    char* Utf8(SArena* arena, const SChar* text, u32* length);
    SChar* Copy(SArena* arena, const SChar* text, u32 length);
    bool StartsWith(const SChar* text, const SChar* part);
    bool EndsWith(const SChar* text, const SChar* part);
    const SChar* LastComponent(const SChar* path);
    void ParentDirectory(const SChar* path, SChar* directory);
    bool FullDirectoryPath(const SChar* path, SChar* full);
    u64 Random();
    bool TempPath(const SChar* stem, const SChar* extension, SChar* path);

    // The options of the commands the CLI runs itself; app commands' options are the engine's.
    enum Option : u32
    {
        OSession, ODataDir, OSize, OTail, OKeepGoing, OConsole, OReducedMotion, OScript, OWatch, OOnly, ONoBuild, OPath, OptionCount
    };
    constexpr u32 Bit(Option option) { return 1u << option; }
    // test takes any number of files.
    constexpr u32 c_maxPositionals = 256;
    // What Parse read from the command line.
    extern const SChar* g_values[OptionCount];
    extern const SChar* g_positionals[c_maxPositionals];
    extern u32 g_positionalCount;

    bool Has(Option option);
    bool OptionInteger(Option option, i64 low, i64 high, i64 fallback, i64* result, const SChar* message);
    bool Parse(const Platform::Arguments& arguments, u32 options, u32 minPositionals, u32 maxPositionals);

    int ExitCode();
    Json::Value ErrorObject();
    int Emit(u32 line);
    int Usage();
    void Reset();

    bool Standalone(const SChar* name);
    bool IsSessionCommand(const SChar* name);
    void Perform(const Platform::Arguments& arguments, bool script);
    int Execute(const Platform::Arguments& arguments, u32 line);

    // ── session.cpp: sessions, the link to their apps, start, stop, status and logs ──

    // A named session records the app a CLI invocation should attach to.
    struct Session
    {
        const SChar* Name = S("default");
        SChar File[c_maxPath] = {};
        bool Exists = false;
        const SChar* App = S("");
        const SChar* Executable = S("");
        const SChar* Endpoint = S("");
        const SChar* DataDirectory = S("");
        u64 Pid = 0;
        // Whether start asked for a console window following the session's activity.
        bool Console = false;
        // The size start gave the app, in logical pixels; zero for the default.
        Size32 Size = {};
        // Whether start asked the app to keep motion to a minimum.
        bool ReducedMotion = false;
    };
    extern Session g_session;
    // Set by a command that should leave a console window following the session's activity.
    extern bool g_openConsole;
    // Whether the CLI is connected to the session's app, as a script stays between its lines.
    extern bool g_connected;

    bool ValidSessionName(const SChar* name);
    bool SessionFile(const SChar* name, const SChar* extension, SChar* path);
    bool LoadSession();
    bool ProcessAlive(u64 pid);
    Json::Value Tail(const SChar* path, u32 count);
    void Diagnose(u32 lines);
    void Disconnect();
    void DetailError(const Json::Value* error);
    Json::Value StopApp();
    bool StartApp(const SChar* app, const SChar* executable, const SChar* dataDirectory, bool console, Size32 size, bool reducedMotion);
    void Start();
    void Stop();
    void Status();
    void Logs();
    void Forward(const Platform::Arguments& arguments, bool script);

    // ── build.cpp: the build tree, whether an app is up to date, and building it ──

    // What loopui-apps.json, next to the CLI, says about the build tree the CLI came from.
    struct Manifest
    {
        // Each app registered with loopui_add_app(... HARNESS): { executable, sources }, by name.
        Json::Value Apps = {};
        // The command that builds a target, whose name follows it.
        Json::Value Build = {};
        // The framework's source directories.
        Json::Value Sources = {};
        const SChar* BinaryDirectory = S("");
        // The framework's checkout, which holds the app template.
        const SChar* Root = S("");
    };

    // The directories whose files an app is built from: its own and the framework's.
    struct Sources
    {
        SChar Roots[8][c_maxPath] = {};
        u32 Count = 0;
        // The build directory, which may lie inside a root.
        SChar Skip[c_maxPath] = {};
        bool HasSkip = false;
        // The stamp of the sources the last build started from.
        u64 Built = 0;
    };

    Manifest LoadManifest();
    bool FindApp(const Manifest& manifest, const SChar* app, bool built, SChar* executable, const SChar** name, const SChar** sources);
    bool IsPath(const SChar* app);
    bool ResolveApp(const SChar* app, SChar* executable, const SChar** name);
    void FindSources(const Manifest& manifest, const SChar* app, Sources* sources);
    Platform::Tree Scan(const Sources& sources);
    bool CheckBuilt(const SChar* executable);
    bool RunBuild(const SChar* const* arguments, u32 count, const SChar* output, u32* elapsedMs);
    bool Build(const Manifest& manifest, const SChar* app, const SChar* executable, u32* elapsedMs);
    // After a Build that succeeded: sets compilerWarnings and compilerWarningCount on result when
    // the build printed any warnings, each one once.
    void AddCompilerWarnings(Json::Value* result);

    // ── activity.cpp: the session's activity log, and watch ──────────────

    void Record(const Platform::Arguments& arguments, const SChar* session);
    void OpenConsole(const SChar* session);
    int Watch(const Platform::Arguments& arguments);

    // ── script.cpp: run ──────────────────────────────────────────────────

    // A script's lines that hold commands: not blank and not a # comment.
    struct ScriptLines
    {
        SChar* Chars = nullptr;
        u32 Length = 0;
        u32 Cursor = 0;
        // The current line: its number from 1, and its text, trimmed and ended with a null.
        u32 Number = 0;
        SChar* Line = nullptr;
        u32 LineLength = 0;

        bool Next();
    };

    bool Tokenize(const SChar* line, u32 length, Platform::Arguments* arguments);
    bool ReadScript(const SChar* source, SChar** text, u32* length);
    int RunLines(const SChar* source, bool keepGoing);
    int RunScript(const Platform::Arguments& arguments);

    // ── dev.cpp, test.cpp and new.cpp ───────────────────────────────────

    int Dev(const Platform::Arguments& arguments);
    int Test(const Platform::Arguments& arguments);
    int New(const Platform::Arguments& arguments);
}
