#include "loopui/pch.h"
#include "harness/cli/cli.h"

namespace Harness::Cli
{
    namespace
    {
        void ForwardSlashes(SChar* path)
        {
            for (; *path; ++path)
                if (*path == u'\\') *path = u'/';
        }

        constexpr char c_placeholder[] = "__APP_NAME__";
        constexpr u32 c_placeholderLength = sizeof(c_placeholder) - 1;

        constexpr const SChar* c_reservedNames[] = {
            S("all"), S("clean"), S("help"), S("install"), S("test"), S("package"), S("package_source"), S("edit_cache"),
            S("rebuild_cache"), S("list_install_components"), S("all_build"), S("zero_check"), S("run_tests"),
            S("con"), S("prn"), S("aux"), S("nul"),
        };

        const SChar* AppNameProblem(const SChar* name)
        {
            const u32 length = SStr_Length(name);
            if (!length || length > 64) return S("An app's name has 1 to 64 characters.");
            for (u32 i = 0; i < length; ++i)
            {
                const SChar c = name[i];
                const bool letter = (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || c == u'_';
                if (!letter && (!i || c < u'0' || c > u'9'))
                    return S("An app's name has letters, digits and '_', and starts with a letter or '_'.");
            }
            for (const SChar* reserved : c_reservedNames)
                if (!SStr_CompareIgnoreCaseAscii(name, reserved)) return S("CMake or Windows keeps that name for itself.");
            if (length == 4 && (StartsWith(name, S("com")) || StartsWith(name, S("lpt"))) && name[3] >= u'1' && name[3] <= u'9')
                return S("CMake or Windows keeps that name for itself.");
            if (StartsWith(name, S("loopui"))) return S("LoopUI's own targets start with LoopUI, so an app's name cannot.");
            return nullptr;
        }

        bool MakeDirectories(const SChar* path)
        {
            SChar directory[c_maxPath];
            SStr_Copy(directory, c_maxPath, path);
            for (u32 i = 1; directory[i]; ++i)
            {
                const SChar c = directory[i];
                if (c != u'\\' && c != u'/') continue;
                directory[i] = 0;
                FileSystem::MakeDirectory(directory);
                directory[i] = c;
            }
            return FileSystem::MakeDirectory(directory);
        }
    }

    namespace
    {
        constexpr int c_gitNotRun = -1;
        constexpr int c_gitTimedOut = -2;
    }

    int Git(const SChar* const* words, u32 count, const SChar** output)
    {
        constexpr u32 c_gitTimeoutMs = 10 * 60 * 1000;
        *output = S("");
        SChar path[c_maxPath];
        if (!TempPath(S("git"), S(".txt"), path)) return c_gitNotRun;
        auto** arguments = (const SChar**)SArena_Alloc(&g_arena, ((size_t)count + 1) * sizeof(SChar*), alignof(SChar*));
        arguments[0] = S("git");
        for (u32 i = 0; i < count; ++i) arguments[i + 1] = words[i];
        Platform::Process process;
        if (!Platform::Launch(arguments, count + 1, path, &process)) return c_gitNotRun;
        int code = 0;
        if (Platform::WaitForExit(process, c_gitTimeoutMs, &code) != Result::Success)
        {
            Platform::Terminate(process);
            code = c_gitTimedOut;
        }
        Platform::Release(&process);
        byte* data = nullptr;
        u64 size = 0;
        if (FileSystem::ReadEntireFile(path, &g_arena, &data, &size, 1 << 20))
        {
            while (size && (data[size - 1] == '\n' || data[size - 1] == '\r' || data[size - 1] == ' ')) --size;
            *output = Text((const char*)data, (u32)size).StringValue.Chars;
        }
        FileSystem::RemoveFile(path);
        return code;
    }

    bool RequireGit(const SChar* const* words, u32 count, const SChar** output, const SChar* message)
    {
        const int code = Git(words, count, output);
        if (!code) return true;
        auto command = Json::MakeArray(&g_arena, count + 1);
        Json::ArrayPush(&g_arena, &command, Text(S("git")));
        for (u32 i = 0; i < count; ++i) Json::ArrayPush(&g_arena, &command, Text(words[i]));
        Detail(S("command"), command);
        if (code > 0) Detail(S("exitCode"), Json::MakeNumber(code));
        if ((*output)[0]) Detail(S("output"), Text(*output));
        Detail(S("message"), Text(code == c_gitNotRun ? S("Could not run git. Is it installed, and on the PATH?")
                : code == c_gitTimedOut                ? S("git did not finish in 10 minutes.")
                                                       : message));
        return FailTransport(S("git_failed"));
    }

    bool IsReleaseTag(const SChar* tag)
    {
        if (tag[0] != u'v' || tag[1] < u'0' || tag[1] > u'9') return false;
        for (const SChar* c = tag + 1; *c; ++c)
            if ((*c < u'0' || *c > u'9') && (*c != u'.' || c[-1] == u'.' || !c[1])) return false;
        return true;
    }

    const SChar* ReleaseTagAt(const SChar* root, const SChar* commit)
    {
        const SChar* output = S("");
        const SChar* tags[] = { S("-C"), root, S("tag"), S("--points-at"), commit, S("--list"), S("v*") };
        if (Git(tags, &output)) return S("");
        for (SChar* line = Copy(&g_arena, output, SStr_Length(output)); *line;)
        {
            SChar* end = line;
            while (*end && *end != u'\n') ++end;
            const bool last = !*end;
            *end = 0;
            if (end > line && end[-1] == u'\r') end[-1] = 0;
            if (IsReleaseTag(line)) return line;
            if (last) break;
            line = end + 1;
        }
        return S("");
    }

    namespace
    {
        bool CopyFailed(const SChar* file, const SChar* message)
        {
            Detail(S("file"), Text(file));
            Detail(S("message"), Text(message));
            return FailTransport(S("copy_failed"));
        }

        bool CopyTemplate(const SChar* const* files, u32 count, u32 templateLength, const SChar* destination, const SChar* name, Json::Value* scripts)
        {
            u32 nameLength = 0;
            const char* utf8Name = Utf8(&g_arena, name, &nameLength);
            for (u32 i = 0; i < count; ++i)
            {
                const SChar* relative = files[i] + templateLength + 1;
                SChar target[c_maxPath], parent[c_maxPath];
                byte* data = nullptr;
                u64 size = 0;
                if (!FileSystem::ReadEntireFile(files[i], &g_arena, &data, &size, 1 << 20))
                    return CopyFailed(files[i], S("Could not read a file of the template."));
                auto* copy = (char*)SArena_Alloc(&g_arena, (size_t)size + (size / c_placeholderLength + 1) * nameLength + 1, 1);
                u64 length = 0;
                for (u64 at = 0; at < size;)
                {
                    if (size - at >= c_placeholderLength && !memcmp(data + at, c_placeholder, c_placeholderLength))
                    {
                        memcpy(copy + length, utf8Name, nameLength);
                        length += nameLength;
                        at += c_placeholderLength;
                    }
                    else copy[length++] = (char)data[at++];
                }
                if (!FileSystem::JoinPath(destination, relative, target, c_maxPath)) return CopyFailed(relative, S("The app's path is too long."));
                ParentDirectory(target, parent);
                if (!MakeDirectories(parent) || !FileSystem::WriteEntireFileAtomic(target, copy, length))
                    return CopyFailed(target, S("Could not write a file of the app."));
                if (EndsWith(relative, S(".sh")))
                {
                    Platform::MarkExecutable(target);
                    SChar* script = Copy(&g_arena, relative, SStr_Length(relative));
                    ForwardSlashes(script);
                    Json::ArrayPush(&g_arena, scripts, Text(script));
                }
            }
            return true;
        }

        const SChar* BuildSetting(const Manifest& manifest, const SChar* flag, const SChar* fallback)
        {
            const u32 words = Json::IsArray(&manifest.Build) ? manifest.Build.ArrayValue.Count : 0;
            const Json::Value* items = words ? manifest.Build.ArrayValue.Items : nullptr;
            for (u32 i = 0; i + 1 < words; ++i)
                if (String(&items[i]) && Is(Json::AsString(&items[i]), flag) && String(&items[i + 1])) return Json::AsString(&items[i + 1]);
            return fallback;
        }

        bool BuildNewApp(const Manifest& manifest, const SChar* destination)
        {
            SChar output[c_maxPath], script[c_maxPath];
            if (!TempPath(S("new"), S(".txt"), output)) return FailTransport(S("build_failed"));
    #if defined(_WIN32)
            const SChar* configuration = BuildSetting(manifest, S("-Configuration"), S("Debug"));
            const auto* shell = Json::IsArray(&manifest.Build) && manifest.Build.ArrayValue.Count ? &manifest.Build.ArrayValue.Items[0] : nullptr;
            FileSystem::JoinPath(destination, S("tools\\build.ps1"), script, c_maxPath);
            const SChar* arguments[] = { String(shell) ? Json::AsString(shell) : S("powershell"), S("-NoProfile"), S("-File"), script,
                S("-Architecture"), BuildSetting(manifest, S("-Architecture"), S("x64")), S("-Configuration"), configuration, S("-Test") };
    #else
            const SChar* configuration = BuildSetting(manifest, S("--config"), S("Debug"));
            FileSystem::JoinPath(destination, S("tools/build.sh"), script, c_maxPath);
            const SChar* arguments[] = { S("/bin/sh"), script, configuration, S("--test") };
    #endif
            u32 elapsedMs = 0;
            if (!RunBuild(arguments, sizeof(arguments) / sizeof(arguments[0]), output, destination, &elapsedMs))
            {
                Detail(S("path"), Text(destination));
                return false;
            }
            FileSystem::RemoveFile(output);
            Set(&g_result, S("buildMs"), Json::MakeNumber(elapsedMs));
            SChar self[c_maxPath], relative[c_maxPath], joined[c_maxPath], cli[c_maxPath];
            if (Platform::ExecutablePath(self, c_maxPath)
                && SStr_Format(relative, S("build/cmake/%s/harness/%s/%s"), LastComponent(manifest.BinaryDirectory), configuration, LastComponent(self))
                    < c_maxPath - 1
                && FileSystem::JoinPath(destination, relative, joined, c_maxPath) && Platform::FullPath(joined, cli, c_maxPath)
                && FileSystem::Exists(cli))
                Set(&g_result, S("cli"), Text(cli));
            return true;
        }

        bool CreateApp(const SChar* name, const SChar* path, bool build)
        {
            const Manifest manifest = LoadManifest();
            SChar root[c_maxPath], joined[c_maxPath] = {}, templateDirectory[c_maxPath], destination[c_maxPath];
            if (!manifest.Root[0] || !Platform::FullPath(manifest.Root, root, c_maxPath))
            {
                Detail(S("message"), Text(S("loopui-apps.json names no LoopUI checkout. Build LoopUI with tools/build first.")));
                return FailTransport(S("template_missing"));
            }
            const SChar** files = nullptr;
            u32 fileCount = 0;
            if (!FileSystem::JoinPath(root, S("templates/app"), joined, c_maxPath) || !Platform::FullPath(joined, templateDirectory, c_maxPath)
                || !Platform::ListFiles(templateDirectory, S(""), true, &g_arena, &files, &fileCount) || !fileCount)
            {
                Detail(S("template"), Text(joined));
                return FailTransport(S("template_missing"));
            }

            if (!FullDirectoryPath(path, destination))
            {
                Detail(S("path"), Text(path));
                return Invalid(S("The path is not a valid path."));
            }
            const bool existed = FileSystem::Exists(destination);
            if (existed)
            {
                const SChar** present = nullptr;
                u32 presentCount = 0;
                if (!Platform::ListFiles(destination, S(""), true, &g_arena, &present, &presentCount) || presentCount)
                {
                    Detail(S("path"), Text(destination));
                    Detail(S("message"), Text(S("The destination is a file, or a directory with files in it.")));
                    return FailTransport(S("destination_not_empty"));
                }
            }

            const SChar* commit = S("");
            const SChar* url = S("");
            const SChar* output = S("");
            auto warnings = Json::MakeArray(&g_arena, 4);
            const SChar* head[] = { S("-C"), root, S("rev-parse"), S("HEAD") };
            if (!RequireGit(head, &commit, S("LoopUI must be a git checkout: a new app pins the commit it is on."))) return false;
            const SChar* release = ReleaseTagAt(root, commit);
            if (!release[0])
                Json::ArrayPush(&g_arena, &warnings,
                    Text(S("LoopUI's commit is not a release, so the app pins unreleased LoopUI. Check out a vX.Y.Z tag of LoopUI to pin a release.")));
            const SChar* remote[] = { S("-C"), root, S("remote"), S("get-url"), S("origin") };
            if (!Git(remote, &output)) url = output;
            const SChar* status[] = { S("-C"), root, S("status"), S("--porcelain") };
            if (!Git(status, &output) && output[0])
                Json::ArrayPush(&g_arena, &warnings, Text(S("LoopUI has uncommitted changes, which the app does not get: it pins LoopUI's last commit.")));
            if (url[0])
            {
                const SChar* pushed[] = { S("-C"), root, S("branch"), S("-r"), S("--contains"), commit };
                if (!Git(pushed, &output) && !output[0])
                    Json::ArrayPush(&g_arena, &warnings,
                        Text(S("LoopUI's commit is on no remote branch, so a clone of the app cannot fetch LoopUI until it is pushed.")));
            }
            else
                Json::ArrayPush(&g_arena, &warnings,
                    Text(S("LoopUI's checkout has no origin remote, so the app's submodule points at the checkout's path.")));

            SChar source[c_maxPath], submodule[c_maxPath];
            SStr_Copy(source, root);
            ForwardSlashes(source);
            auto scripts = Json::MakeArray(&g_arena, 2);
            const SChar* init[] = { S("-C"), destination, S("init"), S("-q") };
            const SChar* add[] = { S("-C"), destination, S("-c"), S("protocol.file.allow=always"), S("submodule"), S("add"), S("-q"), S("--"),
                source, S("extern/loopui") };
            bool ok = (MakeDirectories(destination) || CopyFailed(destination, S("Could not make the app's directory.")))
                && CopyTemplate(files, fileCount, SStr_Length(templateDirectory), destination, name, &scripts)
                && RequireGit(init, &output, S("Could not make the app a git repository."))
                && RequireGit(add, &output, S("Could not add LoopUI to the app as a submodule."))
                && FileSystem::JoinPath(destination, S("extern/loopui"), submodule, c_maxPath);
            const SChar* pin[] = { S("-C"), submodule, S("checkout"), S("-q"), S("--detach"), commit };
            ok = ok && RequireGit(pin, &output, S("Could not check out LoopUI's commit in the app."));
            if (ok && url[0])
            {
                const SChar* setUrl[] = { S("-C"), destination, S("submodule"), S("set-url"), S("--"), S("extern/loopui"), url };
                ok = RequireGit(setUrl, &output, S("Could not point the app's submodule at LoopUI's origin."));
            }
            const SChar* follow[] = { S("-C"), destination, S("submodule"), S("set-branch"), S("--branch"), S("stable"), S("--"), S("extern/loopui") };
            ok = ok && RequireGit(follow, &output, S("Could not make the app's submodule follow LoopUI's stable branch."));
            const SChar* stage[] = { S("-C"), destination, S("add"), S("-A") };
            ok = ok && RequireGit(stage, &output, S("Could not stage the app's files."));
            if (ok && scripts.ArrayValue.Count)
            {
                const u32 count = 5 + scripts.ArrayValue.Count;
                auto** words = (const SChar**)SArena_Alloc(&g_arena, (size_t)count * sizeof(SChar*), alignof(SChar*));
                words[0] = S("-C");
                words[1] = destination;
                words[2] = S("update-index");
                words[3] = S("--chmod=+x");
                words[4] = S("--");
                for (u32 i = 0; i < scripts.ArrayValue.Count; ++i) words[5 + i] = Json::AsString(&scripts.ArrayValue.Items[i]);
                ok = RequireGit(words, count, &output, S("Could not mark the app's scripts executable."));
            }
            if (!ok)
            {
                Platform::RemoveTree(destination);
                if (existed) FileSystem::MakeDirectory(destination);
                return false;
            }

            g_result = Object();
            Set(&g_result, S("app"), Text(name));
            Set(&g_result, S("path"), Text(destination));
            auto loopui = Object();
            Set(&loopui, S("version"), Text(c_version));
            if (release[0]) Set(&loopui, S("release"), Text(release));
            Set(&loopui, S("commit"), Text(commit));
            if (url[0]) Set(&loopui, S("url"), Text(url));
            Set(&g_result, S("loopui"), loopui);
            Set(&g_result, S("warnings"), warnings);
            return !build || BuildNewApp(manifest, destination);
        }
    }

    int New(const Platform::Arguments& arguments)
    {
        Reset();
        bool valid = Parse(arguments, Bit(OPath) | Bit(ONoBuild), 1, 1);
        if (const SChar* problem = valid ? AppNameProblem(g_positionals[0]) : nullptr)
        {
            Detail(S("name"), Text(g_positionals[0]));
            valid = Invalid(problem);
        }
        if (!valid) return Usage();
        CreateApp(g_positionals[0], Has(OPath) ? g_values[OPath] : g_positionals[0], !Has(ONoBuild));
        return Emit(0);
    }
}
