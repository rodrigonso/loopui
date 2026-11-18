#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include "loopui/core/time.h"

// The build tree the CLI came from, as loopui-apps.json describes it: the apps it builds, whether an
// app is older than its sources, and building one.
namespace Harness::Cli
{
    namespace
    {
        // The end of a build's output: what the compiler and linker said. The command line Ninja
        // prints under each FAILED says nothing a reader can act on, so it is left out; the whole
        // output is in the file.
        Json::Value BuildOutput(const SChar* path)
        {
            constexpr u32 c_shown = 40;
            const auto all = Tail(path, c_shown * 2);
            auto kept = Json::MakeArray(&g_arena, all.ArrayValue.Count);
            for (u32 i = 0; i < all.ArrayValue.Count; ++i)
            {
                if (i && StartsWith(Json::AsString(&all.ArrayValue.Items[i - 1]), S("FAILED:"))) continue;
                Json::ArrayPush(&g_arena, &kept, Shorten(Json::AsString(&all.ArrayValue.Items[i]), 300));
            }
            auto lines = Json::MakeArray(&g_arena, c_shown);
            for (u32 i = kept.ArrayValue.Count > c_shown ? kept.ArrayValue.Count - c_shown : 0; i < kept.ArrayValue.Count; ++i)
                Json::ArrayPush(&g_arena, &lines, kept.ArrayValue.Items[i]);
            return lines;
        }

        // The build output of the last Build, for its warnings.
        SChar g_lastBuildOutput[c_maxPath] = {};

        bool HasWarning(const char* line, u32 length)
        {
            static const char c_marker[] = ": warning:";
            constexpr u32 c_markerLength = sizeof(c_marker) - 1;
            for (u32 i = 0; i + c_markerLength <= length; ++i)
                if (!memcmp(line + i, c_marker, c_markerLength)) return true;
            return false;
        }
    }

    void AddCompilerWarnings(Json::Value* result)
    {
        // Ninja prints a compiler's output only for what it rebuilt, so these are the warnings in
        // what changed: the ones a change just made.
        constexpr u32 c_shown = 20;
        if (!g_lastBuildOutput[0]) return;
        char* bytes = nullptr;
        u32 length = 0;
        if (!Platform::ReadTail(g_lastBuildOutput, 4u << 20, &g_arena, &bytes, &length)) return;
        auto warnings = Json::MakeArray(&g_arena, 8);
        u32 count = 0;
        for (u32 start = 0; start < length;)
        {
            u32 stop = start;
            while (stop < length && bytes[stop] != '\n') ++stop;
            u32 end = stop;
            if (end > start && bytes[end - 1] == '\r') --end;
            if (HasWarning(bytes + start, end - start))
            {
                // A warning in a header is printed once for every file that includes it.
                const Json::Value text = Text(bytes + start, end - start);
                bool seen = false;
                for (u32 i = 0; i < warnings.ArrayValue.Count && !seen; ++i)
                    seen = !SStr_Compare(Json::AsString(&warnings.ArrayValue.Items[i]), Json::AsString(&text));
                if (!seen)
                {
                    ++count;
                    if (warnings.ArrayValue.Count < c_shown) Json::ArrayPush(&g_arena, &warnings, Shorten(Json::AsString(&text), 300));
                }
            }
            start = stop + 1;
        }
        if (!count) return;
        Set(result, S("compilerWarnings"), warnings);
        Set(result, S("compilerWarningCount"), Json::MakeNumber(count));
    }

    Manifest LoadManifest()
    {
        Manifest manifest;
        SChar self[c_maxPath], directory[c_maxPath], path[c_maxPath];
        if (!Platform::ExecutablePath(self, c_maxPath)) return manifest;
        ParentDirectory(self, directory);
        byte* data = nullptr;
        u64 size = 0;
        Json::Value value;
        if (!FileSystem::JoinPath(directory, S("loopui-apps.json"), path, c_maxPath)
            || !FileSystem::ReadEntireFile(path, &g_arena, &data, &size, 1 << 20)
            || !Protocol::Decode(&g_arena, (const char*)data, (u32)size, &value))
            return manifest;
        if (const auto* apps = Field(&value, S("apps"))) manifest.Apps = *apps;
        if (const auto* build = Field(&value, S("build"))) manifest.Build = *build;
        if (const auto* sources = Field(&value, S("sources"))) manifest.Sources = *sources;
        manifest.BinaryDirectory = StringField(&value, S("binaryDir"));
        manifest.Root = StringField(&value, S("root"));
        return manifest;
    }

    // Finds an app by its name in the manifest; built asks that its executable exists.
    bool FindApp(const Manifest& manifest, const SChar* app, bool built, SChar* executable, const SChar** name, const SChar** sources)
    {
        auto names = Json::MakeArray(&g_arena, 8);
        for (u32 i = 0; Json::IsObject(&manifest.Apps) && i < manifest.Apps.ObjectValue.Count; ++i)
        {
            const auto& member = manifest.Apps.ObjectValue.Members[i];
            Json::ArrayPush(&g_arena, &names, Text(member.Key));
            const auto* path = Field(&member.Value, S("executable"));
            if (SStr_CompareIgnoreCaseAscii(member.Key, app) || !String(path)) continue;
            SStr_Copy(executable, c_maxPath, Json::AsString(path));
            *name = member.Key;
            if (sources) *sources = StringField(&member.Value, S("sources"));
            if (!built || FileSystem::Exists(executable)) return true;
            Detail(S("executable"), Text(executable));
            Detail(S("message"), Text(S("The app has not been built.")));
            return FailTransport(S("app_not_built"));
        }
        Detail(S("apps"), names);
        return FailTransport(S("unknown_app"));
    }

    // Whether an app is given as a path to its executable rather than by name.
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
            *name = Copy(&g_arena, file, EndsWith(file, S(".exe")) ? length - 4 : length);
            return true;
        }
        return FindApp(LoadManifest(), app, true, executable, name, nullptr);
    }

    void FindSources(const Manifest& manifest, const SChar* app, Sources* sources)
    {
        sources->Count = 0;
        auto add = [&](const SChar* directory)
        {
            if (directory[0] && sources->Count < 8 && Platform::FullPath(directory, sources->Roots[sources->Count], c_maxPath))
                ++sources->Count;
        };
        add(app);
        for (u32 i = 0; Json::IsArray(&manifest.Sources) && i < manifest.Sources.ArrayValue.Count; ++i)
            if (String(&manifest.Sources.ArrayValue.Items[i])) add(Json::AsString(&manifest.Sources.ArrayValue.Items[i]));
        sources->HasSkip = manifest.BinaryDirectory[0] && Platform::FullPath(manifest.BinaryDirectory, sources->Skip, c_maxPath);
    }

    Platform::Tree Scan(const Sources& sources)
    {
        Platform::Tree tree;
        for (u32 i = 0; i < sources.Count; ++i) Platform::ScanTree(sources.Roots[i], sources.HasSkip ? sources.Skip : nullptr, &tree);
        return tree;
    }

    // Fails when a registered app's executable is older than a file it is built from: it would run
    // code that is not the code on disk.
    bool CheckBuilt(const SChar* executable)
    {
        const Manifest manifest = LoadManifest();
        SChar full[c_maxPath], candidate[c_maxPath];
        if (!Platform::FullPath(executable, full, c_maxPath)) return true;
        for (u32 i = 0; Json::IsObject(&manifest.Apps) && i < manifest.Apps.ObjectValue.Count; ++i)
        {
            const auto& member = manifest.Apps.ObjectValue.Members[i];
            const auto* path = Field(&member.Value, S("executable"));
            if (!String(path) || !Platform::FullPath(Json::AsString(path), candidate, c_maxPath) || SStr_CompareIgnoreCaseAscii(candidate, full))
                continue;
            static Sources s_sources;
            FindSources(manifest, StringField(&member.Value, S("sources")), &s_sources);
            const Platform::Tree tree = Scan(s_sources);
            if (tree.Newest <= Platform::ModifiedTime(full)) return true;
            SChar message[320];
            SStr_Format(message,
                S("A source file changed after the app was built. Run loopui dev %s to build and start it. A build by "
                  "tools/build that finds nothing to do leaves this as it is; loopui dev and loopui test mark the app current."),
                member.Key);
            Detail(S("executable"), Text(full));
            Detail(S("changed"), Text(tree.NewestPath));
            Detail(S("message"), Text(message));
            return FailTransport(S("stale_build"));
        }
        return true;
    }

    // Runs a build command with its output in a file, and waits for it.
    bool RunBuild(const SChar* const* arguments, u32 count, const SChar* output, u32* elapsedMs)
    {
        constexpr u32 c_buildTimeoutMs = 30 * 60 * 1000;
        // The output is appended to, so each build starts it afresh.
        FileSystem::RemoveFile(output);
        const u64 started = Time::GetTickCountUs();
        Platform::Process process;
        if (!Platform::Launch(arguments, count, output, &process))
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
        if (exited == Result::Success && code == 0) return true;
        if (exited == Result::Success) Detail(S("exitCode"), Json::MakeNumber(code));
        else Detail(S("message"), Text(S("The build did not finish in 30 minutes.")));
        Detail(S("outputPath"), Text(output));
        Detail(S("output"), BuildOutput(output));
        return FailTransport(S("build_failed"));
    }

    // Builds an app's target with the build tree's own command, and waits for it.
    bool Build(const Manifest& manifest, const SChar* app, const SChar* executable, u32* elapsedMs)
    {
        const u32 words = Json::IsArray(&manifest.Build) ? manifest.Build.ArrayValue.Count : 0;
        SChar output[c_maxPath];
        if (!words || !SessionFile(g_session.Name, S(".build.txt"), output))
        {
            Detail(S("message"), Text(S("loopui-apps.json names no build command. Build the app with tools/build first.")));
            return FailTransport(S("build_failed"));
        }
        auto** arguments = (const SChar**)SArena_Alloc(&g_arena, ((size_t)words + 1) * sizeof(SChar*), alignof(SChar*));
        for (u32 i = 0; i < words; ++i)
        {
            const auto* word = &manifest.Build.ArrayValue.Items[i];
            arguments[i] = String(word) ? Json::AsString(word) : S("");
        }
        arguments[words] = app;
        const u64 buildStarted = Platform::FileTimeNow();
        g_lastBuildOutput[0] = 0;
        if (!RunBuild(arguments, words + 1, output, elapsedMs)) return false;
        SStr_Copy(g_lastBuildOutput, output);
        // A build with nothing to relink leaves the executable older than sources it is up to
        // date with, and start judges an executable by its time.
        if (Platform::ModifiedTime(executable) < buildStarted) Platform::SetModifiedTime(executable, buildStarted);
        return true;
    }
}
