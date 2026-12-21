#include "loopui/pch.h"
#include "harness/cli/cli.h"

namespace Harness::Cli
{
    namespace
    {
        constexpr const SChar* c_repo = S("rodrigonso/loopui");
        constexpr int c_cmdNotRun = -1;
        constexpr int c_cmdTimedOut = -2;

        const SChar* StripLeadingV(const SChar* version)
        {
            return (version && (version[0] == u'v' || version[0] == u'V')) ? version + 1 : version;
        }

        bool ValidVersionString(const SChar* version)
        {
            const u32 length = SStr_Length(version);
            if (!length || length > 64) return false;
            for (u32 i = 0; i < length; ++i)
            {
                const SChar c = version[i];
                const bool allowed = (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || c == u'.' || c == u'-';
                if (!allowed || (!i && c == u'-')) return false;
            }
            return true;
        }

        bool IsHex64(const SChar* text)
        {
            if (!text || SStr_Length(text) != 64) return false;
            for (u32 i = 0; i < 64; ++i)
            {
                const SChar c = text[i];
                const bool hex = (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f') || (c >= u'A' && c <= u'F');
                if (!hex) return false;
            }
            return true;
        }

        bool IsSdkDirectory(const SChar* directory)
        {
            SChar cmake[c_maxPath], loopuiDir[c_maxPath];
            return directory && directory[0]
                && FileSystem::JoinPath(directory, S("CMakeLists.txt"), cmake, c_maxPath) && FileSystem::Exists(cmake)
                && FileSystem::JoinPath(directory, S("loopui"), loopuiDir, c_maxPath) && FileSystem::Exists(loopuiDir);
        }

        bool SdkBaseDir(SChar* out, u32 capacity, bool reportError = true)
        {
            SChar home[c_maxPath];
            if (!Platform::HomeDirectory(home, c_maxPath))
            {
                if (reportError)
                {
                    Detail(S("message"), Text(S("Could not resolve LoopUI home directory. Set LOOPUI_HOME.")));
                    FailTransport(S("sdk_install_failed"));
                }
                return false;
            }
            return FileSystem::JoinPath(home, S("sdk"), out, capacity);
        }

        bool DownloadFile(const SChar* url, const SChar* destination)
        {
            const SChar* output = S("");
            const SChar* args[] = { S("curl"), S("-fsSL"), S("--proto"), S("=https"), S("-A"), S("loopui-cli"), S("-o"), destination, url };
            const int code = RunCommand(args, LoopUI::ArrayCount(args), &output, 5 * 60 * 1000);
            if (!code) return true;
            Detail(S("url"), Text(url));
            if (code > 0) Detail(S("exitCode"), Json::MakeNumber(code));
            if (output[0]) Detail(S("output"), Shorten(output, 400));
            Detail(S("message"), Text(code == c_cmdNotRun ? S("Could not run curl. Is it installed and on PATH?")
                    : code == c_cmdTimedOut                ? S("Download timed out.")
                                                           : S("Failed to download from GitHub.")));
            return FailTransport(S("download_failed"));
        }

        bool ReadSha256Marker(const SChar* sdkDir, SChar* shaOut, u32 capacity)
        {
            shaOut[0] = 0;
            SChar marker[c_maxPath];
            byte* data = nullptr;
            u64 size = 0;
            if (!FileSystem::JoinPath(sdkDir, S(".loopui-sha256"), marker, c_maxPath)
                || !FileSystem::ReadEntireFile(marker, g_arena, &data, &size, 256))
                return false;
            while (size && (data[size - 1] == '\n' || data[size - 1] == '\r' || data[size - 1] == ' ')) --size;
            if (size != 64) return false;
            const SChar* text = Text((const char*)data, (u32)size).StringValue.Chars;
            if (!IsHex64(text)) return false;
            SStr_Copy(shaOut, capacity, text);
            return true;
        }

        void WriteSha256Marker(const SChar* sdkDir, const SChar* sha)
        {
            if (!sha || !IsHex64(sha)) return;
            SChar marker[c_maxPath];
            if (!FileSystem::JoinPath(sdkDir, S(".loopui-sha256"), marker, c_maxPath)) return;
            u32 len = 0;
            const char* utf8 = Utf8(g_arena, sha, &len);
            FileSystem::WriteEntireFileAtomic(marker, utf8, len);
        }

        bool SortNames(const SChar** names, u32 count)
        {
            for (u32 i = 1; i < count; ++i)
                for (u32 j = i; j && SStr_Compare(names[j - 1], names[j]) > 0; --j)
                {
                    const SChar* swap = names[j];
                    names[j] = names[j - 1];
                    names[j - 1] = swap;
                }
            return true;
        }

        bool ContainsAsciiI(const char* hay, u32 hayLen, const char* needle, u32 needleLen)
        {
            if (!needleLen || needleLen > hayLen) return false;
            for (u32 i = 0; i + needleLen <= hayLen; ++i)
            {
                bool match = true;
                for (u32 j = 0; j < needleLen; ++j)
                {
                    char a = hay[i + j];
                    char b = needle[j];
                    if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
                    if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
                    if (a != b) { match = false; break; }
                }
                if (match) return true;
            }
            return false;
        }

        bool FilterMarkdownSections(SArena* arena, const char* content, u32 contentLen, const SChar* query,
            const char** outContent, u32* outLen)
        {
            u32 queryLen = 0;
            const char* queryUtf8 = Utf8(arena, query, &queryLen);

            struct Section
            {
                u32 Start;
                u32 TitleStart;
                u32 TitleEnd;
                u32 HeadingEnd;
                u32 End;
                u8 Level;
                bool Matched;
            };
            SArray<Section> sections = SArray_Make<Section>(arena, 64);
            bool inFence = false;
            for (u32 pos = 0; pos < contentLen; )
            {
                u32 lineEnd = pos;
                while (lineEnd < contentLen && content[lineEnd] != '\n') ++lineEnd;
                u32 trimmedEnd = lineEnd;
                if (trimmedEnd > pos && content[trimmedEnd - 1] == '\r') --trimmedEnd;
                const u32 lineLen = trimmedEnd - pos;
                if (lineLen >= 3 && content[pos] == '`' && content[pos + 1] == '`' && content[pos + 2] == '`')
                {
                    inFence = !inFence;
                }
                else if (!inFence && lineLen >= 3 && content[pos] == '#' && content[pos + 1] == '#')
                {
                    u8 level = 0;
                    if (content[pos + 2] == ' ') level = 2;
                    else if (lineLen >= 4 && content[pos + 2] == '#' && content[pos + 3] == ' ') level = 3;
                    if (level)
                    {
                        for (u32 j = sections.Count; j > 0; --j)
                        {
                            Section& prev = sections.Data[j - 1];
                            if (prev.End == contentLen && prev.Level >= level) prev.End = pos;
                        }
                        const u32 titleStart = pos + level + 1;
                        u32 titleEnd = trimmedEnd;
                        for (u32 k = titleStart; k + 2 < trimmedEnd; ++k)
                        {
                            if (content[k] == ' ' && content[k + 1] == '(' && content[k + 2] == '`')
                            {
                                titleEnd = k;
                                break;
                            }
                        }
                        SArray_Push(&sections, Section{ pos, titleStart, titleEnd, trimmedEnd, contentLen, level, false });
                    }
                }
                pos = lineEnd < contentLen ? lineEnd + 1 : contentLen;
            }

            auto selectTier = [&](auto predicate) -> bool
            {
                bool any = false;
                for (u32 i = 0; i < sections.Count; ++i)
                {
                    if (predicate(sections.Data[i]))
                    {
                        sections.Data[i].Matched = true;
                        any = true;
                    }
                }
                return any;
            };
            auto exactTitle = [&](const Section& s, u8 level) {
                const u32 len = s.TitleEnd - s.TitleStart;
                return s.Level == level && len == queryLen && ContainsAsciiI(content + s.TitleStart, len, queryUtf8, queryLen);
            };

            const bool hit =
                selectTier([&](const Section& s) { return exactTitle(s, 2); })
                || selectTier([&](const Section& s) { return exactTitle(s, 3); })
                || selectTier([&](const Section& s) {
                    return s.Level == 2 && ContainsAsciiI(content + s.TitleStart, s.TitleEnd - s.TitleStart, queryUtf8, queryLen);
                })
                || selectTier([&](const Section& s) {
                    return s.Level == 3 && ContainsAsciiI(content + s.TitleStart, s.TitleEnd - s.TitleStart, queryUtf8, queryLen);
                })
                || selectTier([&](const Section& s) {
                    return s.Level == 2 && ContainsAsciiI(content + s.Start, s.HeadingEnd - s.Start, queryUtf8, queryLen);
                })
                || selectTier([&](const Section& s) {
                    return s.Level == 2 && ContainsAsciiI(content + s.Start, s.End - s.Start, queryUtf8, queryLen);
                });

            if (!hit) return false;

            u32 filteredLen = 0;
            for (u32 i = 0; i < sections.Count; ++i)
                if (sections.Data[i].Matched) filteredLen += sections.Data[i].End - sections.Data[i].Start;

            char* filtered = SArena_PushArrayRaw<char>(arena, (size_t)filteredLen + 1);
            u32 writePos = 0;
            for (u32 i = 0; i < sections.Count; ++i)
            {
                const Section& s = sections.Data[i];
                if (!s.Matched) continue;
                memcpy(filtered + writePos, content + s.Start, s.End - s.Start);
                writePos += s.End - s.Start;
            }
            filtered[writePos] = 0;
            *outContent = filtered;
            *outLen = writePos;
            return true;
        }
    }

    void ForwardSlashes(SChar* path)
    {
        for (; *path; ++path)
            if (*path == u'\\') *path = u'/';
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

    int RunCommand(const SChar* const* arguments, u32 count, const SChar** output, u32 timeoutMs)
    {
        *output = S("");
        SChar path[c_maxPath];
        if (!TempPath(S("cmd"), S(".txt"), path)) return c_cmdNotRun;
        Platform::Process process;
        if (!Platform::Launch(arguments, count, path, &process)) return c_cmdNotRun;
        int code = 0;
        if (Platform::WaitForExit(process, timeoutMs, &code) != Result::Success)
        {
            Platform::Terminate(process);
            code = c_cmdTimedOut;
        }
        Platform::Release(&process);
        byte* data = nullptr;
        u64 size = 0;
        if (FileSystem::ReadEntireFile(path, g_arena, &data, &size, 1 << 20))
        {
            while (size && (data[size - 1] == '\n' || data[size - 1] == '\r' || data[size - 1] == ' ')) --size;
            *output = Text((const char*)data, (u32)size).StringValue.Chars;
        }
        FileSystem::RemoveFile(path);
        return code;
    }

    namespace
    {
        int CompareSemver(const SChar* a, const SChar* b)
        {
            auto parse = [](const SChar* text, u32 parts[3]) -> bool
            {
                const SChar* p = StripLeadingV(text);
                if (!p || !p[0]) return false;
                for (u32 i = 0; i < 3; ++i)
                {
                    if (*p < u'0' || *p > u'9') return false;
                    u32 v = 0;
                    while (*p >= u'0' && *p <= u'9')
                    {
                        v = v * 10 + (u32)(*p - u'0');
                        ++p;
                    }
                    parts[i] = v;
                    if (i < 2)
                    {
                        if (*p != u'.') return false;
                        ++p;
                    }
                }
                return *p == 0 || *p == u'-' || *p == u'+';
            };
            u32 av[3] = {}, bv[3] = {};
            if (!parse(a, av) || !parse(b, bv)) return 0;
            for (u32 i = 0; i < 3; ++i)
                if (av[i] != bv[i]) return av[i] < bv[i] ? -1 : 1;
            return 0;
        }

        const SChar* CliUpgradeCommand()
        {
#if defined(_WIN32)
            return S("irm https://raw.githubusercontent.com/rodrigonso/loopui/master/tools/install.ps1 | iex");
#else
            return S("curl -fsSL https://raw.githubusercontent.com/rodrigonso/loopui/master/tools/install.sh | sh");
#endif
        }
    }

    const SChar* DefaultArch()
    {
#if defined(_M_ARM64) || defined(__aarch64__)
        return S("arm64");
#else
        return S("x64");
#endif
    }

    Json::Value ListInstalledSdks(SChar* sdkBaseOut, u32 capacity)
    {
        SChar base[c_maxPath] = {};
        if (sdkBaseOut && capacity) sdkBaseOut[0] = 0;
        auto installed = Json::MakeArray(g_arena, 8);
        if (!SdkBaseDir(base, c_maxPath, false)) return installed;
        if (sdkBaseOut && capacity) SStr_Copy(sdkBaseOut, capacity, base);
        const SChar** dirs = nullptr;
        u32 count = 0;
        if (Platform::ListSubdirectories(base, g_arena, &dirs, &count))
        {
            SortNames(dirs, count);
            for (u32 i = 0; i < count; ++i)
            {
                if (dirs[i][0] == u'.') continue;
                SChar full[c_maxPath];
                if (FileSystem::JoinPath(base, dirs[i], full, c_maxPath) && IsSdkDirectory(full))
                    Json::ArrayPush(g_arena, &installed, Text(dirs[i]));
            }
        }
        return installed;
    }

    void MaybeWarnCliOlder(Json::Value* result, const SChar* sdkVersion, const SChar* context, const SChar* note)
    {
        if (!sdkVersion || !sdkVersion[0] || CompareSemver(c_version, sdkVersion) >= 0) return;
        auto warnings = Json::MakeArray(g_arena, 1);
        SChar msg[512];
        SStr_Format(msg, S("The installed loopui CLI is v%s, which is older than %s v%s%s. Update the CLI with: %s"),
            c_version, context, sdkVersion, note ? note : S(""), CliUpgradeCommand());
        Json::ArrayPush(g_arena, &warnings, Text(msg));
        Set(result, S("warnings"), warnings);
    }

    bool FindProjectAt(const SChar* directory, Project* project, SArena* arena)
    {
        *project = {};
        if (!directory || !directory[0]) return false;
        SArena* alloc = arena ? arena : g_arena;
        SChar full[c_maxPath], file[c_maxPath];
        if (!FullDirectoryPath(directory, full) || !FileSystem::JoinPath(full, S("loopui.json"), file, c_maxPath)
            || !FileSystem::Exists(file))
            return false;
        byte* data = nullptr;
        u64 size = 0;
        Json::Value root;
        if (!FileSystem::ReadEntireFile(file, alloc, &data, &size, 256 * 1024)
            || !Json::FromUtf8(alloc, (const char*)data, (u32)size, &root) || !Json::IsObject(&root))
            return false;
        project->Found = true;
        SStr_Copy(project->Root, c_maxPath, full);
        SStr_Copy(project->File, c_maxPath, file);
        project->App = StringField(&root, S("app"));
        if (const auto* sdk = Field(&root, S("sdk")); sdk && Json::IsObject(sdk))
        {
            project->SdkVersion = StringField(sdk, S("version"));
            project->SdkSha256 = StringField(sdk, S("sha256"));
            project->SdkPath = StringField(sdk, S("path"));
        }
        return true;
    }

    bool FindProject(Project* project, SArena* arena)
    {
        *project = {};
        SChar cursor[c_maxPath];
        if (!Platform::CurrentDirectory(cursor, c_maxPath)) return false;
        for (;;)
        {
            if (FindProjectAt(cursor, project, arena)) return true;
            SChar parent[c_maxPath];
            ParentDirectory(cursor, parent);
            if (!parent[0] || !SStr_Compare(parent, cursor)) return false;
            SStr_Copy(cursor, c_maxPath, parent);
        }
    }

    namespace
    {
        bool ProjectBuildDir(const Project& project, const SChar* arch, SChar* out, u32 capacity)
        {
            SChar relative[128];
#if defined(_WIN32)
            const SChar* a = (arch && arch[0]) ? arch : DefaultArch();
            SChar lower[32];
            SStr_Copy(lower, a);
            SStr_ToLowerAscii(lower);
            if (!SStr_Compare(lower, S("amd64"))) SStr_Copy(lower, S("x64"));
            SStr_Format(relative, S("build\\cmake\\windows-%s"), lower);
#else
            (void)arch;
            SStr_Copy(relative, S("build/cmake/macos-arm64"));
#endif
            return FileSystem::JoinPath(project.Root, relative, out, capacity);
        }
    }

    bool ProjectManifestPath(const Project& project, const SChar* config, const SChar* arch, SChar* out, u32 capacity)
    {
        SChar buildDir[c_maxPath], relative[128];
        if (!ProjectBuildDir(project, arch, buildDir, c_maxPath)) return false;
        const SChar* cfg = (config && config[0]) ? config : S("Debug");
        SStr_Format(relative, S("harness/%s/loopui-apps.json"), cfg);
        return FileSystem::JoinPath(buildDir, relative, out, capacity);
    }

    namespace
    {
        bool FetchLatestRelease(const SChar** outTag)
    {
        *outTag = S("");
        SChar path[c_maxPath];
        if (!TempPath(S("release"), S(".json"), path)) return FailTransport(S("download_failed"));
        SChar url[256];
        SStr_Format(url, S("https://api.github.com/repos/%s/releases/latest"), c_repo);
        const bool downloaded = DownloadFile(url, path);
        byte* data = nullptr;
        u64 size = 0;
        Json::Value json;
        bool ok = downloaded && FileSystem::ReadEntireFile(path, g_arena, &data, &size, 1 << 20)
            && Json::FromUtf8(g_arena, (const char*)data, (u32)size, &json) && Json::IsObject(&json);
        FileSystem::RemoveFile(path);
        if (!ok)
        {
            if (!g_error)
            {
                Detail(S("message"), Text(S("Could not read GitHub release metadata.")));
                FailTransport(S("download_failed"));
            }
            return false;
        }
        const SChar* tag = StringField(&json, S("tag_name"));
        if (!tag[0])
        {
            Detail(S("message"), Text(S("GitHub release metadata had no tag_name.")));
            return FailTransport(S("download_failed"));
        }
        *outTag = tag;
        return true;
    }

    bool FetchReleaseSha256(const SChar* tag, const SChar* assetName, SChar* hexOut, u32 capacity)
    {
        hexOut[0] = 0;
        SChar path[c_maxPath], url[512];
        if (!TempPath(S("sums"), S(".txt"), path)) return FailTransport(S("download_failed"));
        SStr_Format(url, S("https://github.com/%s/releases/download/%s/SHA256SUMS.txt"), c_repo, tag);
        const bool downloaded = DownloadFile(url, path);
        byte* data = nullptr;
        u64 size = 0;
        const bool read = downloaded && FileSystem::ReadEntireFile(path, g_arena, &data, &size, 256 * 1024);
        FileSystem::RemoveFile(path);
        if (!read)
        {
            if (!g_error) FailTransport(S("download_failed"));
            return false;
        }
        const SChar* text = Text((const char*)data, (u32)size).StringValue.Chars;
        SChar* copy = Copy(g_arena, text, SStr_Length(text));
        for (SChar* line = copy; *line;)
        {
            SChar* end = line;
            while (*end && *end != u'\n') ++end;
            const bool last = !*end;
            *end = 0;
            if (end > line && end[-1] == u'\r') end[-1] = 0;
            // Format: "<64-hex>  <filename>" or "<64-hex> *<filename>"
            SChar* sep = line;
            while (*sep && *sep != u' ' && *sep != u'\t') ++sep;
            if ((u32)(sep - line) == 64)
            {
                *sep = 0;
                SChar* file = sep + 1;
                while (*file == u' ' || *file == u'\t') ++file;
                if (*file == u'*') ++file;
                if (!SStr_Compare(file, assetName) && IsHex64(line))
                {
                    SStr_Copy(hexOut, capacity, line);
                    SStr_ToLowerAscii(hexOut);
                    return true;
                }
            }
            if (last) break;
            line = end + 1;
        }
        Detail(S("asset"), Text(assetName));
        Detail(S("release"), Text(tag));
        Detail(S("message"), Text(S("SHA256SUMS.txt for this release does not list the source SDK archive.")));
        return FailTransport(S("checksum_failed"));
    }

    bool InstallSdk(const SChar* version, const SChar* expectedSha256, SChar* sdkDirOut, SChar* actualSha256Out, bool* alreadyInstalled)
    {
        if (alreadyInstalled) *alreadyInstalled = false;
        if (actualSha256Out) actualSha256Out[0] = 0;
        const SChar* clean = StripLeadingV(version);
        if (!ValidVersionString(clean))
        {
            Detail(S("version"), Text(version ? version : S("")));
            return Invalid(S("A version is a release's number, such as 0.2.0 or v0.2.0."));
        }

        SChar base[c_maxPath], tag[96], dest[c_maxPath];
        if (!SdkBaseDir(base, c_maxPath)) return false;
        SStr_Format(tag, S("v%s"), clean);
        if (!FileSystem::JoinPath(base, tag, dest, c_maxPath))
        {
            Detail(S("message"), Text(S("The SDK destination path is too long.")));
            return FailTransport(S("sdk_install_failed"));
        }

        if (IsSdkDirectory(dest))
        {
            if (sdkDirOut) SStr_Copy(sdkDirOut, c_maxPath, dest);
            if (alreadyInstalled) *alreadyInstalled = true;
            if (actualSha256Out)
            {
                if (!ReadSha256Marker(dest, actualSha256Out, 65) && expectedSha256 && IsHex64(expectedSha256))
                    SStr_Copy(actualSha256Out, 65, expectedSha256);
            }
            return true;
        }

        SChar asset[128], expected[65] = {};
        SStr_Format(asset, S("LoopUI-%s-src.tar.gz"), clean);
        if (expectedSha256 && expectedSha256[0])
        {
            if (!IsHex64(expectedSha256))
            {
                Detail(S("sha256"), Text(expectedSha256));
                Detail(S("message"), Text(S("Expected SHA-256 must be 64 hexadecimal characters.")));
                return FailTransport(S("checksum_failed"));
            }
            SStr_Copy(expected, 65, expectedSha256);
            SStr_ToLowerAscii(expected);
        }
        else if (!FetchReleaseSha256(tag, asset, expected, 65)) return false;

        SChar archive[c_maxPath], url[512];
        if (!TempPath(S("sdk"), S(".tar.gz"), archive)) return FailTransport(S("download_failed"));
        SStr_Format(url, S("https://github.com/%s/releases/download/%s/%s"), c_repo, tag, asset);
        if (!DownloadFile(url, archive))
        {
            FileSystem::RemoveFile(archive);
            return false;
        }

        SChar actual[65] = {};
        const bool hashed = Platform::Sha256File(archive, actual, 65);
        if (!hashed || SStr_CompareIgnoreCaseAscii(actual, expected) != 0)
        {
            FileSystem::RemoveFile(archive);
            Detail(S("expected"), Text(expected));
            Detail(S("actual"), Text(actual));
            Detail(S("message"), Text(S("Downloaded SDK archive failed SHA-256 verification.")));
            return FailTransport(S("checksum_failed"));
        }

        if (!MakeDirectories(base))
        {
            FileSystem::RemoveFile(archive);
            return FailTransport(S("sdk_install_failed"));
        }

        SChar stagingName[96], staging[c_maxPath];
        SStr_Format(stagingName, S(".staging-%s-%08x"), tag, (u32)Random());
        if (!FileSystem::JoinPath(base, stagingName, staging, c_maxPath) || !MakeDirectories(staging))
        {
            FileSystem::RemoveFile(archive);
            return FailTransport(S("sdk_install_failed"));
        }

        const SChar* tarOutput = S("");
        const SChar* tarArgs[] = { S("tar"), S("-xzf"), archive, S("--strip-components=1"), S("-C"), staging };
        const int tarCode = RunCommand(tarArgs, LoopUI::ArrayCount(tarArgs), &tarOutput, 5 * 60 * 1000);
        FileSystem::RemoveFile(archive);
        if (tarCode || !IsSdkDirectory(staging))
        {
            Platform::RemoveTree(staging);
            if (tarOutput[0]) Detail(S("output"), Shorten(tarOutput, 400));
            Detail(S("message"), Text(S("Failed to extract the downloaded SDK archive.")));
            return FailTransport(S("sdk_install_failed"));
        }

        WriteSha256Marker(staging, actual);
        if (FileSystem::Exists(dest)) Platform::RemoveTree(dest);
        if (const u32 osError = Platform::RenameDirectory(staging, dest))
        {
            Platform::RemoveTree(staging);
            Detail(S("path"), Text(dest));
            Detail(S("osError"), Json::MakeNumber(osError));
            Detail(S("message"), Text(S("Could not move the extracted SDK into place.")));
            return FailTransport(S("sdk_install_failed"));
        }

        if (sdkDirOut) SStr_Copy(sdkDirOut, c_maxPath, dest);
        if (actualSha256Out) SStr_Copy(actualSha256Out, 65, actual);
        return true;
    }
    }

    bool ResolveSdk(const Project* project, const SChar* overrideSdk, bool allowDownload, SChar* sdkDirOut, SChar* versionOut, SChar* sha256Out,
        bool* isLocalOut, bool reportError)
    {
        if (sdkDirOut) sdkDirOut[0] = 0;
        if (versionOut) versionOut[0] = 0;
        if (sha256Out) sha256Out[0] = 0;
        if (isLocalOut) *isLocalOut = false;

        auto finishLocal = [&](const SChar* dir) -> bool
        {
            SChar full[c_maxPath];
            if (!FullDirectoryPath(dir, full) || !IsSdkDirectory(full))
            {
                if (reportError)
                {
                    Detail(S("path"), Text(dir));
                    Detail(S("message"), Text(S("Directory is not a LoopUI SDK or checkout.")));
                    FailTransport(S("sdk_missing"));
                }
                return false;
            }
            if (sdkDirOut) SStr_Copy(sdkDirOut, c_maxPath, full);
            if (isLocalOut) *isLocalOut = true;
            return true;
        };

        auto resolveVersion = [&](const SChar* ver, const SChar* sha) -> bool
        {
            const SChar* clean = StripLeadingV(ver);
            if (versionOut) SStr_Copy(versionOut, 64, clean);
            SChar base[c_maxPath], tag[96], dest[c_maxPath];
            if (!SdkBaseDir(base, c_maxPath, reportError)) return false;
            SStr_Format(tag, S("v%s"), clean);
            if (!FileSystem::JoinPath(base, tag, dest, c_maxPath))
            {
                if (reportError)
                {
                    Detail(S("message"), Text(S("The SDK path is too long.")));
                    FailTransport(S("sdk_install_failed"));
                }
                return false;
            }
            if (IsSdkDirectory(dest))
            {
                if (sdkDirOut) SStr_Copy(sdkDirOut, c_maxPath, dest);
                if (sha256Out)
                {
                    if (!ReadSha256Marker(dest, sha256Out, 65) && sha && IsHex64(sha)) SStr_Copy(sha256Out, 65, sha);
                }
                return true;
            }
            if (!allowDownload)
            {
                if (reportError)
                {
                    Detail(S("version"), Text(clean));
                    Detail(S("message"), Text(S("LoopUI SDK is not installed. Run `loopui sdk install` first.")));
                    FailTransport(S("sdk_missing"));
                }
                return false;
            }
            return InstallSdk(clean, sha, sdkDirOut, sha256Out, nullptr);
        };

        // 1. Explicit --sdk override (directory or version)
        if (overrideSdk && overrideSdk[0])
        {
            if (IsSdkDirectory(overrideSdk)) return finishLocal(overrideSdk);
            if (ValidVersionString(overrideSdk)) return resolveVersion(overrideSdk, nullptr);
            return finishLocal(overrideSdk);
        }

        // 2. LOOPUI_SDK_DIR env var
        SChar envSdk[c_maxPath];
        if (Platform::GetEnv(S("LOOPUI_SDK_DIR"), envSdk, c_maxPath)) return finishLocal(envSdk);

        // 3. Project loopui.json
        if (project && project->Found)
        {
            if (project->SdkPath[0])
            {
                const bool absolute = project->SdkPath[0] == u'/' || project->SdkPath[0] == u'\\'
                    || (project->SdkPath[0] && project->SdkPath[1] == u':');
                SChar combined[c_maxPath];
                if (absolute) SStr_Copy(combined, c_maxPath, project->SdkPath);
                else FileSystem::JoinPath(project->Root, project->SdkPath, combined, c_maxPath);
                return finishLocal(combined);
            }
            if (project->SdkVersion[0]) return resolveVersion(project->SdkVersion, project->SdkSha256);
        }

        // 4. Repo-built CLI running beside loopui-apps.json
        const Manifest manifest = LoadSelfManifest();
        if (manifest.Root[0] && IsSdkDirectory(manifest.Root)) return finishLocal(manifest.Root);

        // 5. Installed SDK matching this CLI's version
        return resolveVersion(c_version, nullptr);
    }

    namespace
    {
        bool SameDirectory(const SChar* a, const SChar* b)
        {
            SChar left[c_maxPath], right[c_maxPath];
            if (!a[0] || !b[0] || !FullDirectoryPath(a, left) || !FullDirectoryPath(b, right)) return false;
#if S_PLATFORM_WINDOWS
            return !SStr_CompareIgnoreCaseAscii(left, right);
#else
            return Is(left, right);
#endif
        }

        bool MatchesBuildMode(const Manifest& manifest, bool hotReload)
        {
            if (Json::IsBool(manifest.HotReload)) return Json::AsBool(manifest.HotReload) == hotReload;
            // Older SDKs only record the mode on reloadable apps.
            if (manifest.HotReload || !hotReload || !Json::IsObject(&manifest.Apps)) return false;
            for (u32 i = 0; i < manifest.Apps.ObjectValue.Count; ++i)
                if (StringField(&manifest.Apps.ObjectValue.Members[i].Value, S("hotModule"))[0]) return true;
            return false;
        }

        bool HasNinjaBuild(const Manifest& manifest, const Project& project, const BuildOptions& options)
        {
            // Only the generated Ninja command accepts arbitrary targets and -k.
            SChar dir[c_maxPath], file[c_maxPath], ninjaFile[64];
            if (!Json::IsArray(&manifest.Build) || manifest.Build.ArrayValue.Count != 5
                || !ProjectBuildDir(project, options.Arch, dir, c_maxPath) || !SameDirectory(manifest.BinaryDirectory, dir))
                return false;

            const auto* args = manifest.Build.ArrayValue.Items;
            SStr_Format(ninjaFile, S("build-%s.ninja"), options.Config);
            return Is(Json::AsString(&args[1]), S("-C")) && SameDirectory(Json::AsString(&args[2]), dir)
                && Is(Json::AsString(&args[3]), S("-f")) && Is(Json::AsString(&args[4]), ninjaFile)
                && String(&args[0]) && FileSystem::Exists(Json::AsString(&args[0]))
                && FileSystem::JoinPath(dir, ninjaFile, file, c_maxPath) && FileSystem::Exists(file)
                && FileSystem::JoinPath(dir, S("CMakeCache.txt"), file, c_maxPath) && FileSystem::Exists(file);
        }
    }

    bool ResolveProjectBuild(const Project& project, const BuildOptions& options, SChar* sdkDir, Manifest* manifest)
    {
        if (!ResolveSdk(&project, options.Sdk, true, sdkDir, nullptr, nullptr)) return false;

        *manifest = LoadManifest(project, options);
        if (!SameDirectory(manifest->Root, sdkDir) || !MatchesBuildMode(*manifest, options.HotReload())
            || !HasNinjaBuild(*manifest, project, options))
            *manifest = {};
        return true;
    }

    bool BuildProject(const Project& project, const BuildOptions& options, const SChar* target, BuildTiming* timing, SChar* sdkDir)
    {
        Manifest manifest;
        if (!ResolveProjectBuild(project, options, sdkDir, &manifest)) return false;
        if (Json::IsArray(&manifest.Build))
            return Build(manifest, target, timing, project.Root, options.KeepGoing);
        return BuildWithScript(project.Root, sdkDir, options, target, timing);
    }

    bool BuildWithScript(const SChar* root, const SChar* sdkDir, const BuildOptions& options,
        const SChar* target, BuildTiming* timing, bool runTests)
    {
        SChar self[c_maxPath] = {};
        Module::ExecutablePath(self, c_maxPath);

        const SChar* args[28];
        u32 n = 0;

#if defined(_WIN32)
        SChar script[c_maxPath];
        FileSystem::JoinPath(sdkDir, S("tools\\build.ps1"), script, c_maxPath);
        args[n++] = S("powershell");
        args[n++] = S("-NoProfile");
        args[n++] = S("-ExecutionPolicy");
        args[n++] = S("Bypass");
        args[n++] = S("-File");
        args[n++] = script;
        args[n++] = S("-Architecture");
        args[n++] = options.Arch ? options.Arch : DefaultArch();
        args[n++] = S("-Configuration");
        args[n++] = options.Config;
        args[n++] = S("-SourceDirectory");
        args[n++] = root;
        if (self[0])
        {
            args[n++] = S("-Cli");
            args[n++] = self;
        }
        if (options.HotReload()) args[n++] = S("-HotReload");
        if (options.KeepGoing) args[n++] = S("-KeepGoing");
        if (runTests) args[n++] = S("-Test");
        if (target && target[0])
        {
            args[n++] = S("-Target");
            args[n++] = target;
        }
#else
        SChar script[c_maxPath];
        FileSystem::JoinPath(sdkDir, S("tools/build.sh"), script, c_maxPath);
        args[n++] = S("/bin/sh");
        args[n++] = script;
        args[n++] = options.Config;
        args[n++] = S("--source-dir");
        args[n++] = root;
        if (self[0])
        {
            args[n++] = S("--cli");
            args[n++] = self;
        }
        if (options.HotReload()) args[n++] = S("--hot-reload");
        if (options.KeepGoing) args[n++] = S("--keep-going");
        if (runTests) args[n++] = S("--test");
        if (target && target[0])
        {
            args[n++] = S("--target");
            args[n++] = target;
        }
#endif

        return RunBuild(args, n, root, timing);
    }

    int BuildCmd(const Platform::Arguments& arguments)
    {
        Reset();
        const u32 allowed = c_buildOptions | Bit(ONoHotReload) | Bit(OKeepGoing);
        BuildOptions build;
        if (!Parse(arguments, allowed, 0, 1) || !ParseBuildOptions(&build)) return Usage();
        const SChar* target = g_positionalCount ? g_positionals[0] : nullptr;

        BuildTiming timing;
        Project project;
        if (FindProject(&project))
        {
            SChar sdkDir[c_maxPath] = {};
            if (BuildProject(project, build, target, &timing, sdkDir))
            {
                g_result = Object();
                if (target && target[0]) Set(&g_result, S("app"), Text(target));
                else if (project.App[0]) Set(&g_result, S("app"), Text(project.App));
                Set(&g_result, S("root"), Text(project.Root));
                Set(&g_result, S("config"), Text(build.Config));
                Set(&g_result, S("arch"), Text(build.Arch));
                Set(&g_result, S("sdk"), Text(sdkDir));
                Set(&g_result, S("buildMs"), Json::MakeNumber(timing.ElapsedMs));
                AddCompilerWarnings(&g_result);
            }
            return Emit(0);
        }

        if (!target)
        {
            Detail(S("message"), Text(S("No loopui.json found in this directory or any parent. Name an app to build, or run `loopui new <Name>` to create a project.")));
            FailTransport(S("no_project"));
            return Emit(0);
        }

        const Manifest manifest = LoadManifest(project, build);
        SChar executable[c_maxPath];
        const SChar* name = nullptr;
        if (FindApp(manifest, target, false, executable, &name, nullptr) && Build(manifest, name, &timing))
        {
            timing.MarkCurrent(executable);
            g_result = Object();
            Set(&g_result, S("app"), Text(name));
            Set(&g_result, S("executable"), Text(executable));
            if (build.HasConfig) Set(&g_result, S("config"), Text(build.Config));
            Set(&g_result, S("buildMs"), Json::MakeNumber(timing.ElapsedMs));
            AddCompilerWarnings(&g_result);
        }
        return Emit(0);
    }

    int Sdk(const Platform::Arguments& arguments)
    {
        Reset();
        if (!Parse(arguments, 0, 0, 2)) return Usage();
        constexpr const SChar* c_sdkUsage = S("Usage: loopui sdk [list | install [version] | upgrade [version] | remove <version>]");
        const SChar* action = g_positionalCount ? g_positionals[0] : S("list");
        const SChar* versionArg = g_positionalCount > 1 ? g_positionals[1] : nullptr;

        if (Is(action, S("list")))
        {
            if (versionArg)
            {
                Invalid(c_sdkUsage);
                return Usage();
            }
            SChar home[c_maxPath] = {}, base[c_maxPath] = {};
            Platform::HomeDirectory(home, c_maxPath);
            auto installed = ListInstalledSdks(base, c_maxPath);
            g_result = Object();
            Set(&g_result, S("home"), Text(home));
            Set(&g_result, S("sdkDir"), Text(base));
            Set(&g_result, S("installed"), installed);
            Project project;
            FindProject(&project);
            SChar sdkDir[c_maxPath] = {}, ver[64] = {}, sha[65] = {};
            if (ResolveSdk(&project, nullptr, false, sdkDir, ver, sha, nullptr, false))
            {
                auto active = Object();
                if (ver[0]) Set(&active, S("version"), Text(ver));
                Set(&active, S("path"), Text(sdkDir));
                SChar docsDir[c_maxPath];
                if (FileSystem::JoinPath(sdkDir, S("docs"), docsDir, c_maxPath)) Set(&active, S("docs"), Text(docsDir));
                Set(&g_result, S("active"), active);
            }
            else if (project.Found)
            {
                auto active = Object();
                if (project.SdkVersion[0]) Set(&active, S("version"), Text(project.SdkVersion));
                if (project.SdkPath[0]) Set(&active, S("path"), Text(project.SdkPath));
                Set(&active, S("installed"), Json::MakeBool(false));
                Set(&g_result, S("active"), active);
            }
            return Emit(0);
        }

        if (Is(action, S("install")))
        {
            const SChar* target = versionArg;
            if (!target)
            {
                if (!FetchLatestRelease(&target)) return Emit(0);
            }
            SChar dir[c_maxPath] = {}, sha[65] = {};
            bool existed = false;
            if (InstallSdk(target, nullptr, dir, sha, &existed))
            {
                g_result = Object();
                Set(&g_result, S("version"), Text(StripLeadingV(target)));
                Set(&g_result, S("path"), Text(dir));
                if (sha[0]) Set(&g_result, S("sha256"), Text(sha));
                Set(&g_result, S("alreadyInstalled"), Json::MakeBool(existed));
            }
            return Emit(0);
        }

        if (Is(action, S("upgrade")))
        {
            if (versionArg && !ValidVersionString(versionArg))
            {
                Detail(S("version"), Text(versionArg));
                Invalid(S("A version is a release's number, such as 0.2.0 or v0.2.0."));
                return Usage();
            }
            Project project;
            if (!FindProject(&project))
            {
                Detail(S("message"), Text(S("No loopui.json found in this directory or any parent. Run 'loopui sdk upgrade' inside a LoopUI app.")));
                FailTransport(S("no_project"));
                return Emit(0);
            }
            SChar tagBuf[96] = {};
            const SChar* tag = nullptr;
            if (versionArg)
            {
                SStr_Format(tagBuf, S("v%s"), StripLeadingV(versionArg));
                tag = tagBuf;
            }
            else if (!FetchLatestRelease(&tag))
            {
                return Emit(0);
            }
            const SChar* targetVersion = StripLeadingV(tag);
            SChar sdkDir[c_maxPath] = {}, sha256[65] = {};
            bool alreadyInstalled = false;
            if (!InstallSdk(targetVersion, nullptr, sdkDir, sha256, &alreadyInstalled)) return Emit(0);

            const bool changed = SStr_Compare(project.SdkVersion, targetVersion) != 0
                || SStr_CompareIgnoreCaseAscii(project.SdkSha256, sha256) != 0 || project.SdkPath[0] != 0;
            if (changed)
            {
                auto root = Object();
                Set(&root, S("app"), Text(project.App));
                auto sdk = Object();
                Set(&sdk, S("version"), Text(targetVersion));
                if (sha256[0]) Set(&sdk, S("sha256"), Text(sha256));
                Set(&root, S("sdk"), sdk);
                u32 length = 0;
                const char* bytes = Json::ToUtf8(g_arena, root, &length, true);
                if (!FileSystem::WriteEntireFileAtomic(project.File, bytes, length))
                {
                    Detail(S("file"), Text(project.File));
                    Detail(S("message"), Text(S("Could not write loopui.json.")));
                    FailTransport(S("io_failed"));
                    return Emit(0);
                }
            }

            auto from = Object();
            if (project.SdkVersion[0]) Set(&from, S("version"), Text(project.SdkVersion));
            if (project.SdkSha256[0]) Set(&from, S("sha256"), Text(project.SdkSha256));
            if (project.SdkPath[0]) Set(&from, S("path"), Text(project.SdkPath));

            auto to = Object();
            Set(&to, S("version"), Text(targetVersion));
            if (sha256[0]) Set(&to, S("sha256"), Text(sha256));
            Set(&to, S("path"), Text(sdkDir));

            g_result = Object();
            Set(&g_result, S("app"), Text(project.App));
            Set(&g_result, S("root"), Text(project.Root));
            Set(&g_result, S("cliVersion"), Text(c_version));
            Set(&g_result, S("from"), from);
            Set(&g_result, S("to"), to);
            Set(&g_result, S("changed"), Json::MakeBool(changed));
            SChar link[512];
            SStr_Format(link, S("https://github.com/%s/blob/%s/CHANGELOG.md"), c_repo, tag);
            Set(&g_result, S("changelog"), Text(link));
            MaybeWarnCliOlder(&g_result, targetVersion, S("SDK"), S(" (`sdk upgrade` updates the project SDK only)"));
            if (changed)
                Set(&g_result, S("next"), Text(S("Run `loopui test` to rebuild with the new SDK and verify your tests. Commit loopui.json when they pass.")));
            return Emit(0);
        }

        if (Is(action, S("remove")))
        {
            if (!versionArg || !ValidVersionString(StripLeadingV(versionArg)))
            {
                Invalid(S("Usage: loopui sdk remove <version>"));
                return Usage();
            }
            SChar base[c_maxPath], tag[96], dir[c_maxPath];
            if (!SdkBaseDir(base, c_maxPath)) return Emit(0);
            SStr_Format(tag, S("v%s"), StripLeadingV(versionArg));
            if (!FileSystem::JoinPath(base, tag, dir, c_maxPath) || !FileSystem::Exists(dir))
            {
                Detail(S("version"), Text(StripLeadingV(versionArg)));
                FailTransport(S("sdk_missing"));
                return Emit(0);
            }
            if (!Platform::RemoveTree(dir))
            {
                Detail(S("path"), Text(dir));
                Detail(S("message"), Text(S("Could not remove the SDK directory.")));
                FailTransport(S("sdk_install_failed"));
                return Emit(0);
            }
            g_result = Object();
            Set(&g_result, S("removed"), Text(tag));
            Set(&g_result, S("path"), Text(dir));
            return Emit(0);
        }

        Invalid(c_sdkUsage);
        return Usage();
    }

    namespace
    {
        bool FindApiDoc(const SChar* sdkDir, SChar* pathOut, u32 capacity)
        {
            SChar docsDir[c_maxPath] = {};
            if (FileSystem::JoinPath(sdkDir, S("docs"), docsDir, c_maxPath)
                && FileSystem::JoinPath(docsDir, S("api.md"), pathOut, capacity)
                && FileSystem::Exists(pathOut))
                return true;
            SChar buildDir[c_maxPath] = {};
            SChar buildDocsDir[c_maxPath] = {};
            if (FileSystem::JoinPath(sdkDir, S("build"), buildDir, c_maxPath)
                && FileSystem::JoinPath(buildDir, S("docs"), buildDocsDir, c_maxPath)
                && FileSystem::JoinPath(buildDocsDir, S("api.md"), pathOut, capacity)
                && FileSystem::Exists(pathOut))
                return true;
            return false;
        }
    }

    int Docs(const Platform::Arguments& arguments)
    {
        Reset();
        if (!Parse(arguments, Bit(OSdk) | Bit(ORaw), 0, 2)) return Usage();
        Project project;
        FindProject(&project);
        SChar sdkDir[c_maxPath], ver[64], sha[65];
        if (!ResolveSdk(&project, g_values[OSdk], false, sdkDir, ver, sha)) return Emit(0);

        const SChar* topic = g_positionalCount ? g_positionals[0] : nullptr;
        const bool isApi = topic && Is(topic, S("api"));

        SChar docsDir[c_maxPath] = {};
        if (!isApi && (!FileSystem::JoinPath(sdkDir, S("docs"), docsDir, c_maxPath) || !FileSystem::Exists(docsDir)))
        {
            Detail(S("path"), Text(docsDir));
            FailTransport(S("docs_missing"));
            return Emit(0);
        }

        if (!topic)
        {
            const SChar** files = nullptr;
            u32 count = 0;
            auto topics = Json::MakeArray(g_arena, 16);
            SChar apiPath[c_maxPath] = {};
            if (FindApiDoc(sdkDir, apiPath, c_maxPath))
                Json::ArrayPush(g_arena, &topics, Text(S("api")));
            if (Platform::ListFiles(docsDir, S(".md"), false, g_arena, &files, &count))
            {
                SortNames(files, count);
                for (u32 i = 0; i < count; ++i)
                {
                    const SChar* base = LastComponent(files[i]);
                    const u32 len = SStr_Length(base);
                    const SChar* name = Copy(g_arena, base, len > 3 ? len - 3 : len);
                    if (!Is(name, S("api"))) Json::ArrayPush(g_arena, &topics, Text(name));
                }
            }
            if (Has(ORaw))
            {
                for (u32 i = 0; i < topics.ArrayValue.Count; ++i)
                {
                    u32 utf8Len = 0;
                    const char* name = Utf8(g_arena, Json::AsString(&topics.ArrayValue.Items[i]), &utf8Len);
                    Platform::WriteOutput(name, utf8Len);
                    Platform::WriteOutput("\n", 1);
                }
                return 0;
            }
            g_result = Object();
            if (ver[0]) Set(&g_result, S("version"), Text(ver));
            Set(&g_result, S("docsDir"), Text(docsDir));
            Set(&g_result, S("topics"), topics);
            return Emit(0);
        }

        for (const SChar* c = topic; *c; ++c)
            if (*c == u'/' || *c == u'\\' || *c == u'.')
            {
                Invalid(S("Topic must be a guide name or API symbol (e.g. api, styling, css, harness, TextInput)."));
                return Usage();
            }

        SChar filePath[c_maxPath] = {};
        const char* content = nullptr;
        u32 contentLen = 0;
        const SChar* effectiveTopic = topic;
        const SChar* query = g_positionalCount > 1 ? g_positionals[1] : nullptr;
        bool alreadyFiltered = false;

        constexpr const SChar* c_apiDocHint =
            S("Generate build/docs/api.md with 'loopui_arch extract --skip-bodies --scope framework && loopui_arch render api', or use a packaged LoopUI SDK.");

        if (isApi)
        {
            byte* data = nullptr;
            u64 size = 0;
            if (!FindApiDoc(sdkDir, filePath, c_maxPath)
                || !FileSystem::ReadEntireFile(filePath, g_arena, &data, &size, 4 << 20))
            {
                SChar expectedDocs[c_maxPath] = {};
                SChar expected[c_maxPath] = {};
                FileSystem::JoinPath(sdkDir, S("docs"), expectedDocs, c_maxPath);
                FileSystem::JoinPath(expectedDocs, S("api.md"), expected, c_maxPath);
                Detail(S("topic"), Text(topic));
                Detail(S("path"), Text(expected));
                Detail(S("hint"), Text(c_apiDocHint));
                FailTransport(S("docs_missing"));
                return Emit(0);
            }
            content = (const char*)data;
            contentLen = (u32)size;
        }
        else
        {
            SChar fileName[128];
            SStr_Format(fileName, S("%s.md"), topic);
            byte* data = nullptr;
            u64 size = 0;
            if (FileSystem::JoinPath(docsDir, fileName, filePath, c_maxPath)
                && FileSystem::ReadEntireFile(filePath, g_arena, &data, &size, 4 << 20))
            {
                content = (const char*)data;
                contentLen = (u32)size;
            }
            else
            {
                bool matchedApi = false;
                bool hasApi = false;
                if (!query)
                {
                    SChar apiPath[c_maxPath] = {};
                    byte* apiData = nullptr;
                    u64 apiSize = 0;
                    hasApi = FindApiDoc(sdkDir, apiPath, c_maxPath)
                        && FileSystem::ReadEntireFile(apiPath, g_arena, &apiData, &apiSize, 4 << 20);
                    if (hasApi
                        && FilterMarkdownSections(g_arena, (const char*)apiData, (u32)apiSize, topic, &content, &contentLen))
                    {
                        SStr_Copy(filePath, c_maxPath, apiPath);
                        effectiveTopic = S("api");
                        query = topic;
                        alreadyFiltered = true;
                        matchedApi = true;
                    }
                }
                if (!matchedApi)
                {
                    Detail(S("topic"), Text(topic));
                    Detail(S("docsDir"), Text(docsDir));
                    if (!query && !hasApi)
                    {
                        Detail(S("message"), Text(S("No guide matches that topic, and the API reference (api.md) is not present in this SDK.")));
                        Detail(S("hint"), Text(c_apiDocHint));
                    }
                    else
                    {
                        Detail(S("message"), Text(S("No guide or API section matches that topic.")));
                    }
                    FailTransport(S("docs_missing"));
                    return Emit(0);
                }
            }
        }

        if (!alreadyFiltered && query && query[0])
        {
            if (!FilterMarkdownSections(g_arena, content, contentLen, query, &content, &contentLen))
            {
                Detail(S("topic"), Text(effectiveTopic));
                Detail(S("query"), Text(query));
                Detail(S("message"), Text(S("No section in that guide matches the query.")));
                FailTransport(S("docs_missing"));
                return Emit(0);
            }
        }

        if (Has(ORaw))
        {
            Platform::WriteOutput(content, contentLen);
            return 0;
        }
        g_result = Object();
        Set(&g_result, S("topic"), Text(effectiveTopic));
        if (query && query[0]) Set(&g_result, S("query"), Text(query));
        Set(&g_result, S("path"), Text(filePath));
        Set(&g_result, S("content"), Text(content, contentLen));
        return Emit(0);
    }
}
