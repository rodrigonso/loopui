#pragma once
#include "harness/automation/command.h"
#include "harness/common.h"
#include "harness/crash.h"
#include "harness/platform.h"
#include "harness/protocol.h"
#include "loopui/core/json.h"
#include "loopui/platform/filesystem/filesystem.h"

namespace Harness::Cli
{
    using Platform::Result;

    constexpr u32 c_maxPath = FileSystem::MaxPathLength;
    constexpr const SChar* c_sizeMessage = S("--size takes WxH in logical pixels from 1 to 16384, such as 1024x768.");
    constexpr const SChar* c_standaloneMessage =
        S("run, view, build, test, new, upgrade, sdk, docs, doctor and version run on their own, not in a script or a test.");
#define LOOPUI_CLI_WIDEN(text) S(text)
    constexpr const SChar* c_version = LOOPUI_CLI_WIDEN(LOOPUI_VERSION);
    constexpr const SChar* c_repo = S("rodrigonso/loopui");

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
        ODataDir, OSize, OScale, OTheme, OClock, OTail, OKeepGoing, OView, OReducedMotion, OScript, OWatch, OOnly, ONoBuild, OPath,
        OSdk, OConfig, OArch, OReleaseHarness, ORestart, ONoHotReload, ORaw,
        OptionCount
    };
    constexpr u32 Bit(Option option) { return 1u << option; }
    constexpr u32 c_launchOptions = Bit(OSize) | Bit(OScale) | Bit(OTheme) | Bit(OClock) | Bit(OReducedMotion);
    constexpr u32 c_buildOptions = Bit(OConfig) | Bit(OArch) | Bit(OReleaseHarness) | Bit(OSdk);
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
    void Reset();

    bool Standalone(const SChar* name);
    bool IsSessionCommand(const SChar* name);
    void Perform(const Platform::Arguments& arguments, bool script);
    int Execute(const Platform::Arguments& arguments, u32 line);

    enum class ThemeChoice : u8
    {
        Unset,
        Light,
        Dark,
    };

    // The viewport and system settings an app starts with. Unset fields take the app's defaults:
    // 1280x800, scale 1, dark, full motion, the system's time.
    struct LaunchOptions
    {
        Size32 Size = {};
        f32 Scale = 0;
        ThemeChoice Theme = ThemeChoice::Unset;
        // The local time the app starts at, as --clock takes it, or null for the system's.
        const SChar* Clock = nullptr;
        bool ReducedMotion = false;
    };
    bool ParseLaunchOptions(LaunchOptions* options);

    struct BuildOptions
    {
        const SChar* Config = S("Debug");
        const SChar* Arch = nullptr;
        const SChar* Sdk = nullptr;
        bool HasConfig = false;
        bool HasArch = false;
        bool IsRelease = false;
        bool ReleaseHarness = false;
        bool NoBuild = false;
        bool NoHotReload = false;
        bool KeepGoing = false;
    };
    bool ParseBuildOptions(BuildOptions* options);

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
        bool View = false;
        LaunchOptions Launch = {};
    };
    extern Session g_session;
    extern bool g_openView;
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
    bool StartApp(const SChar* app, const SChar* executable, const SChar* dataDirectory, bool view, const LaunchOptions& launch);
    bool ReloadApp(const SChar* libraryPath);
    void StartInScript();
    void Stop();
    void Reload();
    void Status();
    void Logs();
    void Forward(const Platform::Arguments& arguments);

    struct Manifest
    {
        Json::Value Apps = {};
        Json::Value Build = {};
        Json::Value Env = {};
        Json::Value Sources = {};
        const SChar* BinaryDirectory = S("");
        const SChar* Root = S("");
    };

    struct Sources
    {
        SChar Roots[8][c_maxPath] = {};
        u32 Count = 0;
        const Json::Value* Resources = nullptr;
        SChar Skip[c_maxPath] = {};
        bool HasSkip = false;
        u64 Built = 0;
    };

    Manifest LoadManifest(const SChar* config = nullptr, const SChar* arch = nullptr);
    Manifest LoadSelfManifest();
    bool HasManifestApp(const Manifest& manifest, const SChar* app);
    bool FindApp(const Manifest& manifest, const SChar* app, bool built, SChar* executable, const SChar** name, const SChar** sources,
        const SChar** hotModule = nullptr, const SChar** hotLibrary = nullptr);
    bool FrameworkChanged(const Manifest& manifest, const SChar* executable);
    bool IsPath(const SChar* app);
    bool ResolveApp(const SChar* app, SChar* executable, const SChar** name);
    void FindSources(const Manifest& manifest, const SChar* appName, Sources* sources);
    Platform::Tree Scan(const Sources& sources);
    bool CheckBuilt(const SChar* executable, const Manifest* manifest = nullptr);
    // Runs a build, writing its output to `output`. A failure reports the compiler's errors and
    // warnings, with paths relative to root.
    bool RunBuild(const SChar* const* arguments, u32 count, const SChar* output, const SChar* root, u32* elapsedMs,
        const Platform::EnvVar* env = nullptr, u32 envCount = 0);
    bool Build(const Manifest& manifest, const SChar* app, const SChar* executable, u32* elapsedMs);
    void AddCompilerWarnings(Json::Value* result);

    void Record(const Platform::Arguments& arguments, const SChar* session);
    void WriteSessionPid(const SChar* path);
    void ReadActivityTail(const SChar* path, u32 tailLines, SArena* arena, u64* offset,
        void (*onLine)(const char* bytes, u32 length, void* user), void* user);
    void PollActivityLog(const SChar* path, SArena* arena, u64* offset,
        void (*onLine)(const char* bytes, u32 length, void* user), void* user);
    void OpenView(const SChar* session);
    int View(const Platform::Arguments& arguments);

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
    void ForwardSlashes(SChar* path);
    const SChar* StripLeadingV(const SChar* version);
    int RunCommand(const SChar* const* arguments, u32 count, const SChar** output, u32 timeoutMs = 10 * 60 * 1000);
    bool ValidVersionString(const SChar* version);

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
    bool FindProjectAt(const SChar* directory, Project* project);
    bool FindProject(Project* project);
    bool ProjectBuildDir(const Project& project, const SChar* arch, SChar* out, u32 capacity);
    bool ProjectManifestPath(const Project& project, const SChar* config, const SChar* arch, SChar* out, u32 capacity);
    bool FetchLatestRelease(const SChar** outTag);
    bool FetchReleaseSha256(const SChar* tag, const SChar* assetName, SChar* hexOut, u32 capacity);
    bool InstallSdk(const SChar* version, const SChar* expectedSha256, SChar* sdkDirOut, SChar* actualSha256Out, bool* alreadyInstalled);
    bool ResolveSdk(const Project* project, const SChar* overrideSdk, bool allowDownload, SChar* sdkDirOut, SChar* versionOut, SChar* sha256Out,
        bool* isLocalOut = nullptr, bool reportError = true);
    bool BuildProject(const Project& project, const SChar* sdkOverride, const SChar* config, const SChar* arch, bool releaseHarness,
        bool hotReload, const SChar* target, bool keepGoing, bool runTests, u32* elapsedMs, SChar* resolvedSdkOut = nullptr);

    int StartCmd(const Platform::Arguments& arguments);
    int BuildCmd(const Platform::Arguments& arguments);
    int Test(const Platform::Arguments& arguments);
    int New(const Platform::Arguments& arguments);
    int Upgrade(const Platform::Arguments& arguments);
    int Sdk(const Platform::Arguments& arguments);
    int Docs(const Platform::Arguments& arguments);
    int Doctor(const Platform::Arguments& arguments);
    int Version(const Platform::Arguments& arguments);
}
