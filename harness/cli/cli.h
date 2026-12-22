#pragma once
#include "loopui/automation/app_internal.h"
#include "loopui/automation/command_internal.h"
#include "harness/common.h"
#include "harness/crash.h"
#include "harness/platform.h"
#include "loopui/core/json.h"
#include "loopui/platform/filesystem/filesystem.h"

namespace Harness::Cli
{
    using Platform::Result;

    constexpr u32 c_maxPath = FileSystem::MaxPathLength;
    constexpr const SChar* c_standaloneMessage =
        S("run, attach, detach, view, gallery, build, test, new, sdk, docs, doctor and version run on their own, not in a script or a test.");
#define LOOPUI_CLI_WIDEN(text) S(text)
    constexpr const SChar* c_version = LOOPUI_CLI_WIDEN(LOOPUI_VERSION);

    extern SArena* g_arena;
    extern SArena* g_scriptArena;

    extern const SChar* g_error;
    extern bool g_transport;
    extern Json::Value g_details;
    extern Json::Value g_hint;
    extern Json::Value g_result;
    extern u32 g_frame;

    bool Fail(const SChar* code);
    bool FailTransport(const SChar* code);
    void Detail(const SChar* name, const Json::Value& value);
    bool Invalid(const SChar* message);

    Json::Value Text(const SChar* text);
    Json::Value Text(const char* bytes, u32 length);
    Json::Value Object();
    void Set(Json::Value* object, const SChar* name, const Json::Value& value);
    Json::Value Shorten(const SChar* text, u32 max);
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

    enum Option : u32
    {
        ODataDir = Automation::LaunchOptions::Count, OTail, OKeepGoing, OScript, OOnly, ONoBuild, OPath,
        OSdk, OConfig, OArch, ORestart, ONoHotReload, ORaw, OForeground,
        OptionCount
    };
    constexpr u32 Bit(Option option) { return 1u << option; }
    constexpr u32 c_launchOptions = Bit(ODataDir) - 1;
    constexpr u32 c_buildOptions = Bit(OConfig) | Bit(OArch) | Bit(OSdk);
    constexpr u32 c_maxPositionals = 256;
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
    int ShowHelp(const SChar* topic);
    void Reset();

    bool Standalone(const SChar* name);
    bool IsSessionCommand(const SChar* name);
    void Perform(const Platform::Arguments& arguments, bool script, bool prepared = false);
    int Execute(const Platform::Arguments& arguments, u32 line);

    using Automation::LaunchOptions;

    struct BuildOptions
    {
        const SChar* Config = S("Debug");
        const SChar* Arch = nullptr;
        const SChar* Sdk = nullptr;
        bool HasConfig = false;
        bool HasArch = false;
        bool IsRelease = false;
        bool NoBuild = false;
        bool NoHotReload = false;
        bool KeepGoing = false;

        bool HotReload() const { return !IsRelease && !NoHotReload; }
    };
    bool ParseBuildOptions(BuildOptions* options);

    enum class Ownership : u8 { None, Launched, Attached };

    struct Session
    {
        const SChar* Name = S("default");
        SChar File[c_maxPath] = {};
        Ownership Owner = Ownership::None;
        const SChar* App = S("");
        const SChar* Executable = S("");
        const SChar* Endpoint = S("");
        const SChar* DataDirectory = S("");
        u64 Pid = 0;
        const SChar* WindowInstance = S("");
        const SChar* Grant = S("");
        bool Exists() const { return Owner != Ownership::None; }
        bool Attached() const { return Owner == Ownership::Attached; }
        LaunchOptions Launch = {};
    };
    extern Session g_session;
    extern bool g_connected;

    struct ActiveSession
    {
        SChar Name[64] = {};
        SChar App[128] = {};
        SChar Scope[c_maxPath] = {};
        SChar Prefix[c_maxPath] = {};
        u64 Pid = 0;
        bool CurrentScope = false;
    };

    bool ValidSessionName(const SChar* name);
    bool SessionFile(const SChar* name, const SChar* extension, SChar* path, bool create = true);
    void CleanupSession(const SChar* name);
    u32 ListActiveSessions(SArena* scratch, ActiveSession* out, u32 capacity);
    bool LoadSession();
    bool ProcessAlive(u64 pid);
    Json::Value Tail(const SChar* path, u32 count);
    void Diagnose(u32 lines);
    void Disconnect();
    void DetailError(const Json::Value* error);
    bool StopApp();
    bool StartApp(const SChar* app, const SChar* executable, const SChar* dataDirectory, const LaunchOptions& launch);
    bool ReloadApp(const SChar* libraryPath);
    void StartInScript();
    void Stop();
    int Windows(const Platform::Arguments& arguments);
    void AttachWindow();
    void Detach();
    void Reload();
    void Status();
    void Logs();
    bool PreparePaths(SArena* arena, const Platform::Arguments& arguments, const SChar* directory);
    struct TestCommand
    {
        const SChar* File;
        u32 Line;
        Platform::Arguments Arguments;
    };
    bool Preflight(const TestCommand* commands, u32 count);
    bool BeginTest();
    void Forward(const Platform::Arguments& arguments, bool prepared);

    struct Manifest
    {
        const Json::Value* ProtocolVersion = nullptr;
        const Json::Value* HotReload = nullptr;
        Json::Value Apps = {};
        Json::Value Build = {};
        Json::Value Env = {};
        Json::Value Sources = {};
        const SChar* BinaryDirectory = S("");
        const SChar* Root = S("");
    };

    Manifest LoadManifest();
    Manifest LoadSelfManifest();
    bool CheckProtocol(const Json::Value* version);
    bool HasManifestApp(const Manifest& manifest, const SChar* app);
    bool FindApp(const Manifest& manifest, const SChar* app, bool built, SChar* executable, const SChar** name, const SChar** sources,
        const SChar** hotModule = nullptr, const SChar** hotLibrary = nullptr);
    bool FrameworkChanged(const Manifest& manifest, const SChar* executable);
    bool IsPath(const SChar* app);
    bool ResolveBuiltApp(const Manifest& manifest, const SChar* app, SChar* executable, const SChar** name, const SChar** sources = nullptr);
    struct BuildTiming
    {
        u64 Started = 0;
        u32 ElapsedMs = 0;

        void MarkCurrent(const SChar* path) const;
    };

    // A failure reports the compiler's errors and warnings with paths relative to root.
    bool RunBuild(const SChar* const* arguments, u32 count, const SChar* root, BuildTiming* timing,
        const Platform::EnvVar* env = nullptr, u32 envCount = 0);
    bool Build(const Manifest& manifest, const SChar* target, BuildTiming* timing,
        const SChar* projectRoot = nullptr, bool keepGoing = false);
    void AddCompilerWarnings(Json::Value* result);
    void DiscardBuildOutput();

    void Record(const Platform::Arguments& arguments, const SChar* session);
    void ReadActivityTail(const SChar* path, u32 tailLines, SArena* arena, u64* offset,
        void (*onLine)(const char* bytes, u32 length, void* user), void* user);
    void PollActivityLog(const SChar* path, SArena* arena, u64* offset,
        void (*onLine)(const char* bytes, u32 length, void* user), void* user);
    int RelaunchDetached(const Platform::Arguments& arguments, bool includeSession);
    int View(const Platform::Arguments& arguments);
    int Gallery(const Platform::Arguments& arguments);

    struct ScriptLines
    {
        SChar* Chars = nullptr;
        u32 Length = 0;
        u32 Cursor = 0;
        u32 Number = 0;
        SChar* Line = nullptr;
        u32 LineLength = 0;

        bool Next();
    };

    bool Tokenize(const SChar* line, u32 length, Platform::Arguments* arguments);
    bool ReadScript(const SChar* source, SChar** text, u32* length);
    int RunLines(const SChar* source, bool keepGoing);
    int RunScript(const Platform::Arguments& arguments);

    bool MakeDirectories(const SChar* path);
    int RunCommand(const SChar* const* arguments, u32 count, const SChar** output, u32 timeoutMs = 10 * 60 * 1000);

    struct Project
    {
        bool Found = false;
        SChar Root[c_maxPath] = {};
        SChar File[c_maxPath] = {};
        const SChar* App = S("");
        const SChar* SdkVersion = S("");
        const SChar* SdkSha256 = S("");
        const SChar* SdkPath = S("");
    };

    const SChar* DefaultArch();
    Json::Value ListInstalledSdks(SChar* sdkBaseOut = nullptr, u32 capacity = 0);
    void MaybeWarnCliOlder(Json::Value* result, const SChar* sdkVersion, const SChar* context, const SChar* note = nullptr);
    bool FindProjectAt(const SChar* directory, Project* project, SArena* arena = nullptr);
    bool FindProject(Project* project, SArena* arena = nullptr);
    bool ProjectManifestPath(const Project& project, const SChar* config, const SChar* arch, SChar* out, u32 capacity);
    Manifest LoadManifest(const Project& project, const BuildOptions& options);

    enum class SdkLookup { Install, RequireInstalled, Probe };
    struct ResolvedSdk
    {
        SChar Path[c_maxPath] = {};
        const SChar* Version = S("");
        SChar Sha256[65] = {};
        bool AlreadyInstalled = false;
    };
    bool ResolveSdk(const Project* project, const SChar* overrideSdk, SdkLookup lookup, ResolvedSdk& sdk);
    Json::Value SdkInfo(const SChar* version, const SChar* path, const SChar* sha256 = S(""));
    bool WriteProjectManifest(const SChar* file, const SChar* app, const ResolvedSdk& sdk);
    bool ResolveProjectBuild(const Project& project, const BuildOptions& options, ResolvedSdk& sdk, Manifest* manifest);
    bool BuildWithScript(const SChar* root, const SChar* sdkDir, const BuildOptions& options,
        const SChar* target, BuildTiming* timing, bool runTests = false);
    bool BuildProject(const Project& project, const BuildOptions& options, const SChar* target, BuildTiming* timing, ResolvedSdk& sdk);

    int StartCmd(const Platform::Arguments& arguments);
    int BuildCmd(const Platform::Arguments& arguments);
    int Test(const Platform::Arguments& arguments);
    int New(const Platform::Arguments& arguments);
    int Sdk(const Platform::Arguments& arguments);
    int Docs(const Platform::Arguments& arguments);
    int Doctor(const Platform::Arguments& arguments);
    int Version(const Platform::Arguments& arguments);
}
