#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include "harness/diagnostics.h"
#include "loopui/core/time.h"

namespace Harness::Cli
{
    namespace
    {
        Json::Value BuildOutput(const SChar* path)
        {
            constexpr u32 c_shown = 40;
            const auto all = Tail(path, c_shown * 2);
            auto kept = Json::MakeArray(g_arena, all.ArrayValue.Count);
            for (u32 i = 0; i < all.ArrayValue.Count; ++i)
            {
                if (i && StartsWith(Json::AsString(&all.ArrayValue.Items[i - 1]), S("FAILED:"))) continue;
                Json::ArrayPush(g_arena, &kept, Shorten(Json::AsString(&all.ArrayValue.Items[i]), 300));
            }
            auto lines = Json::MakeArray(g_arena, c_shown);
            for (u32 i = kept.ArrayValue.Count > c_shown ? kept.ArrayValue.Count - c_shown : 0; i < kept.ArrayValue.Count; ++i)
                Json::ArrayPush(g_arena, &lines, kept.ArrayValue.Items[i]);
            return lines;
        }

        SChar g_lastBuildOutput[c_maxPath] = {};
        SChar g_lastBuildRoot[c_maxPath] = {};

        constexpr u32 c_shownDiagnostics = 20;

        bool ReadBuildDiagnostics(const SChar* output, const SChar* root, BuildDiagnostics* diagnostics)
        {
            char* bytes = nullptr;
            u32 length = 0;
            if (!Platform::ReadTail(output, 4u << 20, g_arena, &bytes, &length)) return false;
            *diagnostics = ReadDiagnostics(g_arena, bytes, length, root, c_shownDiagnostics);
            return true;
        }

        void AddWarnings(const BuildDiagnostics& diagnostics, Json::Value* result)
        {
            if (!diagnostics.WarningCount) return;
            Set(result, S("compilerWarnings"), diagnostics.Warnings);
            Set(result, S("compilerWarningCount"), Json::MakeNumber(diagnostics.WarningCount));
        }

        bool CheckHarness(const Json::Value& app, const SChar* executable)
        {
            const auto* harness = Field(&app, S("harness"));
            if (!Json::IsBool(harness) || Json::AsBool(harness)) return true;
            Detail(S("executable"), Text(executable));
            Detail(S("message"),
                Text(S("Release builds leave the harness out of apps, so they ship without it. Drive the Debug build, or build "
                       "with tools/build.ps1 -ReleaseHarness (tools/build.sh Release --release-harness) to drive Release.")));
            return FailTransport(S("harness_disabled"));
        }
    }

    void DiscardBuildOutput()
    {
        if (!g_lastBuildOutput[0]) return;
        FileSystem::RemoveFile(g_lastBuildOutput);
        SChar dir[c_maxPath] = {};
        ParentDirectory(g_lastBuildOutput, dir);
        if (dir[0]) Platform::RemoveEmptyDirectory(dir);
        g_lastBuildOutput[0] = 0;
    }

    void AddCompilerWarnings(Json::Value* result)
    {
        if (!g_lastBuildOutput[0]) return;
        BuildDiagnostics diagnostics;
        if (ReadBuildDiagnostics(g_lastBuildOutput, g_lastBuildRoot, &diagnostics)) AddWarnings(diagnostics, result);
        DiscardBuildOutput();
    }

    namespace
    {
        Manifest LoadManifestFile(const SChar* path)
        {
            Manifest manifest;
            byte* data = nullptr;
            u64 size = 0;
            Json::Value value;
            if (!path || !path[0] || !FileSystem::ReadEntireFile(path, g_arena, &data, &size, 1 << 20)
                || !Protocol::Decode(g_arena, (const char*)data, (u32)size, &value))
                return manifest;
            if (const auto* apps = Field(&value, S("apps"))) manifest.Apps = *apps;
            if (const auto* build = Field(&value, S("build"))) manifest.Build = *build;
            if (const auto* env = Field(&value, S("env"))) manifest.Env = *env;
            if (const auto* sources = Field(&value, S("sources"))) manifest.Sources = *sources;
            manifest.BinaryDirectory = StringField(&value, S("binaryDir"));
            manifest.Root = StringField(&value, S("root"));
            return manifest;
        }
    }

    Manifest LoadSelfManifest()
    {
        SChar self[c_maxPath], directory[c_maxPath], path[c_maxPath];
        if (!Platform::ExecutablePath(self, c_maxPath)) return {};
        ParentDirectory(self, directory);
        if (!FileSystem::JoinPath(directory, S("loopui-apps.json"), path, c_maxPath)) return {};
        return LoadManifestFile(path);
    }

    Manifest LoadManifest(const SChar* config, const SChar* arch)
    {
        Project project;
        if (FindProject(&project))
        {
            SChar path[c_maxPath];
            if (config && config[0])
            {
                if (ProjectManifestPath(project, config, arch, path, c_maxPath) && FileSystem::Exists(path))
                    return LoadManifestFile(path);
                return {};
            }
            if (ProjectManifestPath(project, S("Debug"), arch, path, c_maxPath) && FileSystem::Exists(path))
                return LoadManifestFile(path);
            if (ProjectManifestPath(project, S("Release"), arch, path, c_maxPath) && FileSystem::Exists(path))
                return LoadManifestFile(path);
            return {};
        }
        if (config && config[0])
        {
            SChar self[c_maxPath], cfgDir[c_maxPath], harnessDir[c_maxPath], targetDir[c_maxPath], path[c_maxPath];
            if (Platform::ExecutablePath(self, c_maxPath))
            {
                ParentDirectory(self, cfgDir);
                ParentDirectory(cfgDir, harnessDir);
                if (FileSystem::JoinPath(harnessDir, config, targetDir, c_maxPath)
                    && FileSystem::JoinPath(targetDir, S("loopui-apps.json"), path, c_maxPath)
                    && FileSystem::Exists(path))
                    return LoadManifestFile(path);
            }
            return {};
        }
        return LoadSelfManifest();
    }

    namespace
    {
        const Json::Value* LookupManifestApp(const Manifest& manifest, const SChar* app)
        {
            if (!app || !app[0] || !Json::IsObject(&manifest.Apps)) return nullptr;
            for (u32 i = 0; i < manifest.Apps.ObjectValue.Count; ++i)
            {
                const auto& member = manifest.Apps.ObjectValue.Members[i];
                if (!SStr_CompareIgnoreCaseAscii(member.Key, app)) return &member.Value;
            }
            return nullptr;
        }
    }

    bool HasManifestApp(const Manifest& manifest, const SChar* app)
    {
        const Json::Value* entry = LookupManifestApp(manifest, app);
        return entry && String(Field(entry, S("executable")));
    }

    bool FindApp(const Manifest& manifest, const SChar* app, bool built, SChar* executable, const SChar** name, const SChar** sources,
        const SChar** hotModule, const SChar** hotLibrary)
    {
        auto names = Json::MakeArray(g_arena, 8);
        for (u32 i = 0; Json::IsObject(&manifest.Apps) && i < manifest.Apps.ObjectValue.Count; ++i)
        {
            const auto& member = manifest.Apps.ObjectValue.Members[i];
            Json::ArrayPush(g_arena, &names, Text(member.Key));
            const auto* path = Field(&member.Value, S("executable"));
            if (SStr_CompareIgnoreCaseAscii(member.Key, app) || !String(path)) continue;
            SStr_Copy(executable, c_maxPath, Json::AsString(path));
            *name = member.Key;
            if (sources) *sources = StringField(&member.Value, S("sources"));
            if (hotModule) *hotModule = StringField(&member.Value, S("hotModule"));
            if (hotLibrary) *hotLibrary = StringField(&member.Value, S("hotLibrary"));
            if (!CheckHarness(member.Value, executable)) return false;
            if (!built || FileSystem::Exists(executable)) return true;
            Detail(S("executable"), Text(executable));
            Detail(S("message"), Text(S("The app has not been built.")));
            return FailTransport(S("app_not_built"));
        }
        Detail(S("apps"), names);
        return FailTransport(S("unknown_app"));
    }

    namespace
    {
        struct Sources
        {
            SChar Roots[8][c_maxPath] = {};
            u32 Count = 0;
            const Json::Value* Resources = nullptr;
            SChar Skip[c_maxPath] = {};
            bool HasSkip = false;
        };

        bool IsSourceFile(const SChar* name)
        {
            if (!SStr_CompareIgnoreCaseAscii(name, S("CMakeLists.txt"))
                || !SStr_CompareIgnoreCaseAscii(name, S("Cargo.toml"))
                || !SStr_CompareIgnoreCaseAscii(name, S("Cargo.lock"))
                || !SStr_CompareIgnoreCaseAscii(name, S("loopui.json")))
                return true;
            constexpr const SChar* c_extensions[] = {
                S(".c"), S(".cc"), S(".cpp"), S(".cxx"),
                S(".h"), S(".hh"), S(".hpp"), S(".hxx"), S(".inl"), S(".inc"),
                S(".m"), S(".mm"), S(".wgsl"), S(".rs"),
                S(".hlsl"), S(".metal"), S(".glsl"), S(".vert"), S(".frag"), S(".comp"),
                S(".cmake"), S(".in"), S(".rc"), S(".manifest"), S(".plist"), S(".def"), S(".natvis"),
                S(".ico"), S(".icns"),
            };
            for (const SChar* ext : c_extensions)
                if (EndsWith(name, ext)) return true;
            return false;
        }

        void FindSources(const Manifest& manifest, const SChar* appName, Sources* sources)
        {
            sources->Count = 0;
            sources->Resources = nullptr;
            auto add = [&](const SChar* directory)
            {
                if (directory && directory[0] && sources->Count < 8 && Platform::FullPath(directory, sources->Roots[sources->Count], c_maxPath))
                    ++sources->Count;
            };
            if (const Json::Value* entry = LookupManifestApp(manifest, appName))
            {
                add(StringField(entry, S("sources")));
                if (const auto* resources = Field(entry, S("resources")); Json::IsArray(resources))
                    sources->Resources = resources;
            }
            for (u32 i = 0; Json::IsArray(&manifest.Sources) && i < manifest.Sources.ArrayValue.Count; ++i)
                if (String(&manifest.Sources.ArrayValue.Items[i])) add(Json::AsString(&manifest.Sources.ArrayValue.Items[i]));
            sources->HasSkip = manifest.BinaryDirectory[0] && Platform::FullPath(manifest.BinaryDirectory, sources->Skip, c_maxPath);
        }

        Platform::Tree Scan(const Sources& sources)
        {
            Platform::Tree tree;
            for (u32 i = 0; i < sources.Count; ++i)
                Platform::ScanTree(sources.Roots[i], sources.HasSkip ? sources.Skip : nullptr, IsSourceFile, &tree);
            for (u32 i = 0; sources.Resources && i < sources.Resources->ArrayValue.Count; ++i)
            {
                const auto* item = &sources.Resources->ArrayValue.Items[i];
                if (String(item)) Platform::ScanFile(Json::AsString(item), &tree);
            }
            return tree;
        }
    }

    bool FrameworkChanged(const Manifest& manifest, const SChar* executable)
    {
        if (!Json::IsArray(&manifest.Sources) || !manifest.Sources.ArrayValue.Count) return false;
        Sources sources;
        FindSources(manifest, nullptr, &sources);
        if (!sources.Count) return false;
        const Platform::Tree tree = Scan(sources);
        return tree.Newest > Platform::ModifiedTime(executable);
    }

    bool IsPath(const SChar* app)
    {
        if (EndsWith(app, S(".exe"))) return true;
        for (const SChar* c = app; *c; ++c)
            if (*c == u'\\' || *c == u'/') return true;
        return false;
    }

    bool ResolveApp(const SChar* app, SChar* executable, const SChar** name)
    {
        if (IsPath(app))
        {
            if (!Platform::FullPath(app, executable, c_maxPath) || !FileSystem::Exists(executable))
            {
                Detail(S("executable"), Text(app));
                return FailTransport(S("unknown_app"));
            }
            const SChar* file = LastComponent(executable);
            const u32 length = SStr_Length(file);
            *name = Copy(g_arena, file, EndsWith(file, S(".exe")) ? length - 4 : length);
            return true;
        }
        return FindApp(LoadManifest(), app, true, executable, name, nullptr);
    }

    bool ParseBuildOptions(BuildOptions* options)
    {
        *options = {};
        options->HasConfig = Has(OConfig);
        const SChar* config = options->HasConfig ? g_values[OConfig] : S("Debug");
        if (SStr_CompareIgnoreCaseAscii(config, S("Debug")) && SStr_CompareIgnoreCaseAscii(config, S("Release")))
            return Invalid(S("--config must be Debug or Release."));
        options->IsRelease = !SStr_CompareIgnoreCaseAscii(config, S("Release"));
        options->Config = options->IsRelease ? S("Release") : S("Debug");

        options->HasArch = Has(OArch);
        const SChar* arch = options->HasArch ? g_values[OArch] : DefaultArch();
        if (SStr_CompareIgnoreCaseAscii(arch, S("x64")) && SStr_CompareIgnoreCaseAscii(arch, S("AMD64"))
            && SStr_CompareIgnoreCaseAscii(arch, S("arm64")))
            return Invalid(S("--arch must be x64 or arm64."));
        options->Arch = arch;

        options->Sdk = g_values[OSdk];
        options->ReleaseHarness = Has(OReleaseHarness);
        options->NoBuild = Has(ONoBuild);
        options->NoHotReload = Has(ONoHotReload);
        options->KeepGoing = Has(OKeepGoing);
        return true;
    }

    bool CheckBuilt(const SChar* executable, const Manifest* manifestOverride)
    {
        const Manifest loaded = manifestOverride ? Manifest{} : LoadManifest();
        const Manifest& manifest = manifestOverride ? *manifestOverride : loaded;
        SChar full[c_maxPath], candidate[c_maxPath];
        if (!Platform::FullPath(executable, full, c_maxPath)) return true;
        for (u32 i = 0; Json::IsObject(&manifest.Apps) && i < manifest.Apps.ObjectValue.Count; ++i)
        {
            const auto& member = manifest.Apps.ObjectValue.Members[i];
            const auto* path = Field(&member.Value, S("executable"));
            if (!String(path) || !Platform::FullPath(Json::AsString(path), candidate, c_maxPath) || SStr_CompareIgnoreCaseAscii(candidate, full))
                continue;
            if (!CheckHarness(member.Value, full)) return false;
            static Sources s_sources;
            FindSources(manifest, member.Key, &s_sources);
            const Platform::Tree tree = Scan(s_sources);
            if (tree.Newest <= Platform::ModifiedTime(full)) return true;
            SChar message[320];
            SStr_Format(message,
                S("A source file changed after the app was built. Run loopui start %s to build and start it. A build by "
                  "tools/build that finds nothing to do leaves this as it is; loopui start and loopui test mark the app current."),
                member.Key);
            Detail(S("executable"), Text(full));
            Detail(S("changed"), Text(tree.NewestPath));
            Detail(S("message"), Text(message));
            return FailTransport(S("stale_build"));
        }
        return true;
    }

    bool RunBuild(const SChar* const* arguments, u32 count, const SChar* output, const SChar* root, u32* elapsedMs,
        const Platform::EnvVar* env, u32 envCount)
    {
        constexpr u32 c_buildTimeoutMs = 30 * 60 * 1000;
        g_lastBuildOutput[0] = 0;
        FileSystem::RemoveFile(output);
        const u64 started = Time::GetTickCountUs();
        Platform::Process process;
        if (!Platform::Launch(arguments, count, output, &process, env, envCount))
        {
            Detail(S("command"), Text(arguments[0]));
            Detail(S("message"), Text(S("Could not run the build command.")));
            return FailTransport(S("build_failed"));
        }
        int code = 0;
        const auto exited = Platform::WaitForExit(process, c_buildTimeoutMs, &code);
        if (exited != Result::Success) Platform::Terminate(process);
        Platform::Release(&process);
        *elapsedMs = (u32)((Time::GetTickCountUs() - started) / 1000);
        if (exited == Result::Success && code == 0)
        {
            SStr_Copy(g_lastBuildOutput, output);
            SStr_Copy(g_lastBuildRoot, root);
            return true;
        }
        if (exited == Result::Success) Detail(S("exitCode"), Json::MakeNumber(code));
        else Detail(S("message"), Text(S("The build did not finish in 30 minutes.")));
        BuildDiagnostics diagnostics;
        const bool read = ReadBuildDiagnostics(output, root, &diagnostics);
        if (read && diagnostics.ErrorCount)
        {
            Detail(S("compilerErrors"), diagnostics.Errors);
            Detail(S("compilerErrorCount"), Json::MakeNumber(diagnostics.ErrorCount));
        }
        if (read && diagnostics.WarningCount)
        {
            Detail(S("compilerWarnings"), diagnostics.Warnings);
            Detail(S("compilerWarningCount"), Json::MakeNumber(diagnostics.WarningCount));
        }
        Detail(S("outputPath"), Text(output));
        // Without a diagnostic to point at, as when CMake or the build script fails, the end of the output says what happened.
        if (!read || !diagnostics.ErrorCount) Detail(S("output"), BuildOutput(output));
        return FailTransport(S("build_failed"));
    }

    bool Build(const Manifest& manifest, const SChar* app, const SChar* executable, u32* elapsedMs)
    {
        const u32 words = Json::IsArray(&manifest.Build) ? manifest.Build.ArrayValue.Count : 0;
        SChar output[c_maxPath];
        if (!words || !SessionFile(g_session.Name, S(".build.txt"), output))
        {
            Detail(S("message"), Text(S("loopui-apps.json names no build command. Build the app with tools/build first.")));
            return FailTransport(S("build_failed"));
        }
        auto** arguments = SArena_PushArrayRaw<const SChar*>(g_arena, (size_t)words + 1);
        for (u32 i = 0; i < words; ++i)
        {
            const auto* word = &manifest.Build.ArrayValue.Items[i];
            arguments[i] = String(word) ? Json::AsString(word) : S("");
        }
        arguments[words] = app;
        Platform::EnvVar* envVars = nullptr;
        u32 envCount = 0;
        if (Json::IsObject(&manifest.Env) && manifest.Env.ObjectValue.Count)
        {
            const u32 memberCount = manifest.Env.ObjectValue.Count;
            envVars = SArena_PushArrayRaw<Platform::EnvVar>(g_arena, memberCount);
            for (u32 i = 0; i < memberCount; ++i)
            {
                const auto& member = manifest.Env.ObjectValue.Members[i];
                if (member.Key && String(&member.Value))
                    envVars[envCount++] = { member.Key, Json::AsString(&member.Value) };
            }
        }
        const u64 buildStarted = Platform::FileTimeNow();
        if (!RunBuild(arguments, words + 1, output, manifest.Root, elapsedMs, envVars, envCount)) return false;
        if (Platform::ModifiedTime(executable) < buildStarted) Platform::SetModifiedTime(executable, buildStarted);
        return true;
    }
}
