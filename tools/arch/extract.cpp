#include "tools/arch/extract.h"
#include "tools/arch/clang_api.h"
#include "tools/arch/json.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <thread>
#include <unordered_set>

#if !defined(_WIN32)
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace LoopUIArch
{
    namespace fs = std::filesystem;

    bool ReadTextFile(const fs::path& path, std::string& out, std::string& err)
    {
        std::ifstream f(path, std::ios::binary);
        if (!f)
        {
            err = "cannot open file for reading: " + path.string();
            return false;
        }
        f.seekg(0, std::ios::end);
        const std::streamoff sz = f.tellg();
        if (sz < 0)
        {
            err = "failed reading file size: " + path.string();
            return false;
        }
        f.seekg(0, std::ios::beg);
        out.resize(static_cast<std::size_t>(sz));
        if (sz > 0 && !f.read(out.data(), sz))
        {
            err = "failed reading file: " + path.string();
            return false;
        }
        return true;
    }

    bool WriteTextFile(const fs::path& path, std::string_view text, std::string& err)
    {
        std::error_code ec;
        if (path.has_parent_path())
        {
            fs::create_directories(path.parent_path(), ec);
            if (ec)
            {
                err = "failed creating directory " + path.parent_path().string() + ": " + ec.message();
                return false;
            }
        }
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        if (!f)
        {
            err = "cannot open file for writing: " + path.string();
            return false;
        }
        if (!text.empty())
        {
            f.write(text.data(), static_cast<std::streamsize>(text.size()));
            if (!f)
            {
                err = "failed writing file: " + path.string();
                return false;
            }
        }
        return true;
    }

    namespace
    {
        std::string ToLowerAscii(std::string_view s)
        {
            std::string out(s);
            for (char& c : out)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        }

#if defined(_WIN32)
        std::vector<int> ParseVersionKey(std::string_view name)
        {
            std::vector<int> parts;
            std::size_t pos = 0;
            while (pos < name.size())
            {
                const std::size_t dot = name.find('.', pos);
                const std::string_view seg = (dot == std::string_view::npos)
                    ? name.substr(pos)
                    : name.substr(pos, dot - pos);
                int val = 0;
                if (!seg.empty())
                {
                    auto [ptr, ec] = std::from_chars(seg.data(), seg.data() + seg.size(), val);
                    if (ec == std::errc{} && ptr == seg.data() + seg.size())
                        parts.push_back(val);
                }
                if (dot == std::string_view::npos) break;
                pos = dot + 1;
            }
            return parts;
        }
#endif

        std::string ReadCMakeCacheVar(const fs::path& buildDir, std::string_view varName)
        {
            std::string content, ignoreErr;
            if (!ReadTextFile(buildDir / "CMakeCache.txt", content, ignoreErr)) return {};
            const std::string prefix = std::string(varName) + ":";
            std::size_t pos = 0;
            while (pos < content.size())
            {
                std::size_t nl = content.find('\n', pos);
                if (nl == std::string::npos) nl = content.size();
                std::string_view line(content.data() + pos, nl - pos);
                if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
                if (line.starts_with(prefix))
                {
                    const std::size_t eq = line.find('=', prefix.size());
                    if (eq != std::string_view::npos) return std::string(line.substr(eq + 1));
                }
                pos = nl + 1;
            }
            return {};
        }

        std::vector<std::string> FindWindowsSystemIncludes()
        {
            std::vector<std::string> includes;
#if defined(_WIN32)
            std::error_code ec;
            const char* pfEnv = std::getenv("ProgramFiles");
            const char* pf86Env = std::getenv("ProgramFiles(x86)");
            const fs::path pf = (pfEnv && *pfEnv) ? fs::path(pfEnv) : fs::path("C:\\Program Files");
            const fs::path pf86 = (pf86Env && *pf86Env) ? fs::path(pf86Env) : fs::path("C:\\Program Files (x86)");

            fs::path msvcRoot;
            if (const char* env = std::getenv("LOOPUI_MSVC_ROOT"); env && *env)
            {
                msvcRoot = fs::path(env);
            }
            else
            {
                std::vector<fs::path> candidates;
                const fs::path vsRoot = pf / "Microsoft Visual Studio";
                if (fs::is_directory(vsRoot, ec))
                {
                    for (const auto& year : fs::directory_iterator(vsRoot, ec))
                    {
                        if (!year.is_directory(ec)) continue;
                        for (const auto& ed : fs::directory_iterator(year.path(), ec))
                        {
                            const fs::path msvcDir = ed.path() / "VC" / "Tools" / "MSVC";
                            if (!fs::is_directory(msvcDir, ec)) continue;
                            for (const auto& ver : fs::directory_iterator(msvcDir, ec))
                            {
                                if (fs::is_regular_file(ver.path() / "include" / "vector", ec))
                                    candidates.push_back(ver.path());
                            }
                        }
                    }
                }
                std::sort(candidates.begin(), candidates.end(), [](const fs::path& a, const fs::path& b) {
                    return ParseVersionKey(a.filename().string()) > ParseVersionKey(b.filename().string());
                });
                if (!candidates.empty()) msvcRoot = candidates.front();
            }
            if (!msvcRoot.empty() && fs::is_directory(msvcRoot / "include", ec))
                includes.push_back((msvcRoot / "include").string());

            fs::path sdkRoot;
            if (const char* env = std::getenv("LOOPUI_WINDOWS_SDK_ROOT"); env && *env)
                sdkRoot = fs::path(env);
            else
                sdkRoot = pf86 / "Windows Kits" / "10";

            const fs::path sdkInc = sdkRoot / "Include";
            if (fs::is_directory(sdkInc, ec))
            {
                std::vector<fs::path> vers;
                for (const auto& d : fs::directory_iterator(sdkInc, ec))
                {
                    if (!d.is_directory(ec)) continue;
                    const std::string name = d.path().filename().string();
                    if (!name.empty() && std::isdigit(static_cast<unsigned char>(name[0])))
                        vers.push_back(d.path());
                }
                std::sort(vers.begin(), vers.end(), [](const fs::path& a, const fs::path& b) {
                    return ParseVersionKey(a.filename().string()) > ParseVersionKey(b.filename().string());
                });
                if (!vers.empty())
                {
                    for (const char* sub : { "ucrt", "shared", "um", "winrt", "cppwinrt" })
                    {
                        const fs::path p = vers.front() / sub;
                        if (fs::is_directory(p, ec)) includes.push_back(p.string());
                    }
                }
            }
#endif
            return includes;
        }

        bool FindNinja(const fs::path& buildDir, fs::path& outPath, std::string& err)
        {
            std::error_code ec;
            if (const char* env = std::getenv("LOOPUI_NINJA"); env && *env)
            {
                fs::path p(env);
                if (fs::is_regular_file(p, ec)) { outPath = p; return true; }
            }
            if (std::string cached = ReadCMakeCacheVar(buildDir, "CMAKE_MAKE_PROGRAM"); !cached.empty())
            {
                fs::path p(cached);
                if (fs::is_regular_file(p, ec)) { outPath = p; return true; }
            }
            if (const char* pathEnv = std::getenv("PATH"); pathEnv && *pathEnv)
            {
#if defined(_WIN32)
                const char sep = ';';
                const char* exeName = "ninja.exe";
#else
                const char sep = ':';
                const char* exeName = "ninja";
#endif
                std::string_view sv(pathEnv);
                std::size_t pos = 0;
                while (pos < sv.size())
                {
                    std::size_t next = sv.find(sep, pos);
                    std::string_view dir = (next == std::string_view::npos) ? sv.substr(pos) : sv.substr(pos, next - pos);
                    if (!dir.empty())
                    {
                        fs::path cand = fs::path(dir) / exeName;
                        if (fs::is_regular_file(cand, ec)) { outPath = cand; return true; }
                    }
                    if (next == std::string_view::npos) break;
                    pos = next + 1;
                }
            }
#if defined(_WIN32)
            const char* pfEnv = std::getenv("ProgramFiles");
            const fs::path pf = (pfEnv && *pfEnv) ? fs::path(pfEnv) : fs::path("C:\\Program Files");
            if (fs::path p = pf / "Ninja" / "ninja.exe"; fs::is_regular_file(p, ec)) { outPath = p; return true; }
            const fs::path vsRoot = pf / "Microsoft Visual Studio";
            if (fs::is_directory(vsRoot, ec))
            {
                for (const auto& year : fs::directory_iterator(vsRoot, ec))
                {
                    if (!year.is_directory(ec)) continue;
                    for (const auto& ed : fs::directory_iterator(year.path(), ec))
                    {
                        fs::path p = ed.path() / "Common7" / "IDE" / "CommonExtensions" / "Microsoft" / "CMake" / "Ninja" / "ninja.exe";
                        if (fs::is_regular_file(p, ec)) { outPath = p; return true; }
                    }
                }
            }
#endif
            err = "Could not find ninja executable. Set LOOPUI_NINJA or run cmake configure first.";
            return false;
        }

        bool RunProcessCaptureStdout(const std::vector<std::string>& args, std::string& outStdout, std::string& err)
        {
            if (args.empty()) { err = "empty command"; return false; }
#if defined(_WIN32)
            auto quoteWinArg = [](const std::string& a) -> std::string {
                if (!a.empty() && a.find_first_of(" \t\n\v\"") == std::string::npos) return a;
                std::string q = "\"";
                for (std::size_t i = 0; i < a.size(); ++i)
                {
                    std::size_t backslashes = 0;
                    while (i < a.size() && a[i] == '\\') { ++backslashes; ++i; }
                    if (i == a.size())
                    {
                        q.append(backslashes * 2, '\\');
                        break;
                    }
                    if (a[i] == '"')
                    {
                        q.append(backslashes * 2 + 1, '\\');
                        q.push_back('"');
                    }
                    else
                    {
                        q.append(backslashes, '\\');
                        q.push_back(a[i]);
                    }
                }
                q.push_back('"');
                return q;
            };
            std::string cmdUtf8;
            for (std::size_t i = 0; i < args.size(); ++i)
            {
                if (i > 0) cmdUtf8.push_back(' ');
                cmdUtf8 += quoteWinArg(args[i]);
            }
            const int wlen = MultiByteToWideChar(CP_UTF8, 0, cmdUtf8.data(), static_cast<int>(cmdUtf8.size()), nullptr, 0);
            std::wstring cmdW(static_cast<std::size_t>(wlen + 1), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, cmdUtf8.data(), static_cast<int>(cmdUtf8.size()), cmdW.data(), wlen);

            SECURITY_ATTRIBUTES sa{};
            sa.nLength = sizeof(sa);
            sa.bInheritHandle = TRUE;
            HANDLE readPipe = nullptr, writePipe = nullptr;
            if (!CreatePipe(&readPipe, &writePipe, &sa, 0))
            {
                err = "CreatePipe failed";
                return false;
            }
            SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

            STARTUPINFOW si{};
            si.cb = sizeof(si);
            si.dwFlags = STARTF_USESTDHANDLES;
            si.hStdOutput = writePipe;
            si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
            si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

            PROCESS_INFORMATION pi{};
            const BOOL ok = CreateProcessW(nullptr, cmdW.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi);
            CloseHandle(writePipe);
            if (!ok)
            {
                CloseHandle(readPipe);
                err = "CreateProcess failed for: " + args[0];
                return false;
            }

            outStdout.clear();
            char buf[65536];
            DWORD got = 0;
            while (ReadFile(readPipe, buf, sizeof(buf), &got, nullptr) && got > 0)
                outStdout.append(buf, got);
            CloseHandle(readPipe);

            WaitForSingleObject(pi.hProcess, INFINITE);
            DWORD exitCode = 1;
            GetExitCodeProcess(pi.hProcess, &exitCode);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            if (exitCode != 0)
            {
                err = "command exited with code " + std::to_string(exitCode) + ": " + args[0];
                return false;
            }
            return true;
#else
            int pipefd[2];
            if (pipe(pipefd) != 0) { err = "pipe() failed"; return false; }
            pid_t pid = fork();
            if (pid < 0)
            {
                close(pipefd[0]);
                close(pipefd[1]);
                err = "fork() failed";
                return false;
            }
            if (pid == 0)
            {
                close(pipefd[0]);
                dup2(pipefd[1], STDOUT_FILENO);
                close(pipefd[1]);
                std::vector<char*> argv;
                argv.reserve(args.size() + 1);
                for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
                argv.push_back(nullptr);
                execvp(argv[0], argv.data());
                _exit(127);
            }
            close(pipefd[1]);
            outStdout.clear();
            char buf[65536];
            ssize_t n = 0;
            while ((n = read(pipefd[0], buf, sizeof(buf))) > 0)
                outStdout.append(buf, static_cast<std::size_t>(n));
            close(pipefd[0]);
            int status = 0;
            waitpid(pid, &status, 0);
            if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
            {
                err = "command failed: " + args[0];
                return false;
            }
            return true;
#endif
        }

        struct CompDbEntry
        {
            std::string File;
            std::string Command;
            std::string Output;
        };

        bool LoadCompDb(const fs::path& buildDir, const std::string& config, const fs::path& compdbPath,
                        std::vector<CompDbEntry>& outEntries, std::string& err)
        {
            std::error_code ec;
            std::string rawJson;
            if (!compdbPath.empty())
            {
                if (!ReadTextFile(compdbPath, rawJson, err)) return false;
            }
            else
            {
                fs::path ninjaFile = buildDir / ("build-" + config + ".ninja");
                if (!fs::is_regular_file(ninjaFile, ec)) ninjaFile = buildDir / "build.ninja";
                if (!fs::is_regular_file(ninjaFile, ec))
                {
                    err = "No Ninja build file found in " + buildDir.string() + ". Configure the build first.";
                    return false;
                }
                fs::path ninjaExe;
                if (!FindNinja(buildDir, ninjaExe, err)) return false;
                if (!RunProcessCaptureStdout(
                        { ninjaExe.string(), "-C", buildDir.string(), "-f", ninjaFile.filename().string(), "-t", "compdb" },
                        rawJson, err))
                {
                    return false;
                }
            }

            JsonValue root;
            if (!ParseJson(rawJson, root, err) || !root.IsArray())
            {
                if (err.empty()) err = "compile_commands JSON is not an array";
                return false;
            }
            outEntries.clear();
            outEntries.reserve(root.ArrVal.size());
            for (const auto& item : root.ArrVal)
            {
                if (!item.IsObject()) continue;
                CompDbEntry e;
                if (const auto* f = item.Find("file"); f && f->IsString()) e.File = f->StrVal;
                if (const auto* c = item.Find("command"); c && c->IsString()) e.Command = c->StrVal;
                if (const auto* o = item.Find("output"); o && o->IsString()) e.Output = o->StrVal;
                outEntries.push_back(std::move(e));
            }
            return true;
        }

        std::string NormalizePath(std::string_view rawPath, const std::string& repoRootGeneric,
                                  const std::string& repoRootLower)
        {
            if (rawPath.empty()) return {};
            std::error_code ec;
            fs::path resolved = fs::weakly_canonical(fs::path(rawPath), ec);
            if (ec) resolved = fs::path(rawPath).lexically_normal();
            std::string g = resolved.generic_string();
#if defined(_WIN32)
            (void)repoRootGeneric;
            std::string gLow = ToLowerAscii(g);
            if (gLow.size() > repoRootLower.size() &&
                gLow.starts_with(repoRootLower) &&
                gLow[repoRootLower.size()] == '/')
            {
                return g.substr(repoRootLower.size() + 1);
            }
            return {};
#else
            (void)repoRootLower;
            if (g.size() > repoRootGeneric.size() &&
                g.starts_with(repoRootGeneric) &&
                g[repoRootGeneric.size()] == '/')
            {
                return g.substr(repoRootGeneric.size() + 1);
            }
            return {};
#endif
        }

        std::vector<std::string> SplitCommand(std::string_view cmd)
        {
            std::vector<std::string> tokens;
            std::size_t i = 0;
            const std::size_t n = cmd.size();
            while (i < n)
            {
                while (i < n && std::isspace(static_cast<unsigned char>(cmd[i]))) ++i;
                if (i >= n) break;
                std::string tok;
                bool inSingle = false, inDouble = false;
                while (i < n)
                {
                    const char c = cmd[i];
                    if (!inSingle && !inDouble && std::isspace(static_cast<unsigned char>(c))) break;
                    if (c == '\'' && !inDouble)
                    {
#if defined(_WIN32)
                        tok.push_back(c);
#else
                        inSingle = !inSingle;
#endif
                        ++i;
                    }
                    else if (c == '"' && !inSingle)
                    {
                        inDouble = !inDouble;
                        ++i;
                    }
                    else if (c == '\\' && !inSingle && i + 1 < n && cmd[i + 1] == '"')
                    {
                        tok.push_back('"');
                        i += 2;
                    }
#if !defined(_WIN32)
                    else if (c == '\\' && !inSingle && !inDouble && i + 1 < n)
                    {
                        tok.push_back(cmd[i + 1]);
                        i += 2;
                    }
#endif
                    else
                    {
                        tok.push_back(c);
                        ++i;
                    }
                }
                tokens.push_back(std::move(tok));
            }
            return tokens;
        }

        std::vector<std::string> BuildLibClangArgs(const CompDbEntry& entry,
                                                   const std::vector<std::string>& sysIncludes,
                                                   const fs::path& repoRoot)
        {
            const std::vector<std::string> tokens = SplitCommand(entry.Command);
            if (tokens.empty()) return {};

            const std::string exeLow = ToLowerAscii(tokens[0]);
            const bool isCl = exeLow.find("clang-cl") != std::string::npos;

            std::vector<std::string> args;
            if (isCl) args.push_back("--driver-mode=cl");

            bool skipNext = false;
            for (std::size_t i = 1; i < tokens.size(); ++i)
            {
                if (skipNext) { skipNext = false; continue; }
                const std::string& tok = tokens[i];
                if (tok == "--") break;
                if (isCl)
                {
                    if (tok == "/c" || tok == "-c" || tok == "/nologo" || tok == "/Zi" || tok == "/Z7" ||
                        tok == "/RTC1" || tok == "/Ob0" || tok == "/Od" || tok == "/GS" ||
                        tok == "/WX" || tok == "-WX" || tok == "-Werror")
                        continue;
                    if (tok.starts_with("/Yu") || tok.starts_with("/Yc") || tok.starts_with("/Fp") ||
                        tok.starts_with("/Fo") || tok.starts_with("/Fd") ||
                        tok.starts_with("/W") || tok.starts_with("/clang:-W") ||
                        tok.starts_with("/clang:-gcodeview") || tok.starts_with("-clang:-M") ||
                        tok.starts_with("/clang:-M"))
                        continue;
                    args.push_back(tok);
                }
                else
                {
                    if (tok == "-c" || tok == "-MD" || tok == "-MMD" ||
                        tok == "-Werror" || tok.starts_with("-Werror=") ||
                        tok.starts_with("-MF") || tok.starts_with("-MT"))
                        continue;
                    if (tok == "-Xclang" && i + 1 < tokens.size() && tokens[i + 1] == "-include-pch")
                    {
                        // Clang emits: -Xclang -include-pch -Xclang <pch-path> (or -Xclang -include-pch <pch-path>)
                        i += 1;
                        if (i + 1 < tokens.size() && tokens[i + 1] == "-Xclang") i += 1;
                        if (i + 1 < tokens.size()) i += 1;
                        continue;
                    }
                    if (tok == "-o" || tok == "-MF" || tok == "-MT" || tok == "-MQ" || tok == "-include-pch")
                    {
                        skipNext = true;
                        continue;
                    }
                    args.push_back(tok);
                }
            }

            args.push_back("-I" + repoRoot.string());
            for (const auto& inc : sysIncludes)
            {
                args.push_back("-imsvc");
                args.push_back(inc);
            }
            return args;
        }

        const char* RefKindFor(int cursorKind)
        {
            switch (cursorKind)
            {
                case CXCursor_TypeRef:
                case CXCursor_CXXBaseSpecifier:
                case CXCursor_TemplateRef:
                    return "type";
                case CXCursor_DeclRefExpr:
                case CXCursor_MemberRefExpr:
                    return "ref";
                case CXCursor_CallExpr:
                    return "call";
                default:
                    return nullptr;
            }
        }

        const char* ApiKindFor(int cursorKind)
        {
            switch (cursorKind)
            {
                case CXCursor_StructDecl:
                case CXCursor_ClassTemplate:
                    return "struct";
                case CXCursor_UnionDecl:
                    return "union";
                case CXCursor_ClassDecl:
                    return "class";
                case CXCursor_EnumDecl:
                    return "enum";
                case CXCursor_FunctionDecl:
                case CXCursor_FunctionTemplate:
                    return "fn";
                case CXCursor_TypedefDecl:
                case CXCursor_TypeAliasDecl:
                    return "alias";
                case CXCursor_VarDecl:
                    return "const";
                default:
                    return nullptr;
            }
        }

        bool EndsWithAny(std::string_view s, std::initializer_list<std::string_view> exts)
        {
            for (auto ext : exts)
                if (s.ends_with(ext)) return true;
            return false;
        }

        std::string JoinNs(const std::vector<std::string>& stack)
        {
            std::string out;
            for (std::size_t i = 0; i < stack.size(); ++i)
            {
                if (i > 0) out += "::";
                out += stack[i];
            }
            return out;
        }

        struct WorkerResult
        {
            RawGraph Graph;
            int TotalTUs = 0;
            int FailedTUs = 0;
            int TUsWithDiag = 0;
        };

        struct FileCacheEntry
        {
            std::string Rel;
            bool IsSys = false;
        };

        struct UsrCacheEntry
        {
            std::string DstRel;
            std::string DstNs;
            std::string DstName;
            bool IsSys = false;
            bool IsDef = false;
        };

        struct TuWalkContext
        {
            const LibClang* Lc = nullptr;
            const std::string* RepoRootGeneric = nullptr;
            const std::string* RepoRootLower = nullptr;
            std::string RelFile;
            bool IncludeOs = false;
            RawGraph* Out = nullptr;
            std::unordered_set<std::string>* WalkedHeaders = nullptr;
            std::unordered_set<std::string> HeadersSeenThisTu;
            std::unordered_map<CXFile, FileCacheEntry> FileCache;
            std::unordered_map<std::string, UsrCacheEntry> UsrCache;
            std::vector<std::string> NsStack;

            const FileCacheEntry& ResolveFile(CXFile fp, const std::string& fname, CXSourceLocation loc)
            {
                auto it = FileCache.find(fp);
                if (it != FileCache.end()) return it->second;
                FileCacheEntry val;
                val.Rel = NormalizePath(fname, *RepoRootGeneric, *RepoRootLower);
                val.IsSys = Lc->Location_isInSystemHeader(loc) != 0;
                return FileCache.emplace(fp, std::move(val)).first->second;
            }

            static std::string JoinTokensCompact(const std::vector<std::string>& toks)
            {
                std::string out;
                for (std::size_t i = 0; i < toks.size(); ++i)
                {
                    const std::string& tok = toks[i];
                    if (tok.empty()) continue;
                    if (!out.empty())
                    {
                        const std::string& prev = toks[i - 1];
                        const bool noSpaceBefore = (tok == "," || tok == ")" || tok == "]" || tok == "}" ||
                                                    tok == ";" || tok == "." || tok == "->" || tok == "::" ||
                                                    tok == "(" || tok == "[" || tok == ">" || tok == "...");
                        const bool noSpaceAfter = (prev == "(" || prev == "[" || prev == "{" || prev == "." ||
                                                   prev == "->" || prev == "::" || prev == "!" || prev == "~" ||
                                                   prev == "<" ||
                                                   ((prev == "-" || prev == "+" || prev == "&" || prev == "*") &&
                                                    (i == 1 || toks[i - 2] == "(" || toks[i - 2] == "," || toks[i - 2] == "{")));
                        const bool templateOpen = (tok == "<" && !prev.empty() &&
                                                   (std::isalnum(static_cast<unsigned char>(prev.back())) || prev.back() == '_'));
                        if (!noSpaceBefore && !noSpaceAfter && !templateOpen)
                            out.push_back(' ');
                    }
                    out += tok;
                }
                return out;
            }

            std::vector<std::string> TokenizeCursor(CXCursor cursor) const
            {
                std::vector<std::string> out;
                CXTranslationUnit tu = Lc->Cursor_getTranslationUnit(cursor);
                if (!tu) return out;
                CXSourceRange range = Lc->getCursorExtent(cursor);
                CXToken* toks = nullptr;
                unsigned nToks = 0;
                Lc->tokenize(tu, range, &toks, &nToks);
                if (!toks || nToks == 0) return out;
                out.reserve(nToks);
                for (unsigned i = 0; i < nToks; ++i)
                    out.push_back(Lc->TakeString(Lc->getTokenSpelling(tu, toks[i])));
                Lc->disposeTokens(tu, toks, nToks);
                return out;
            }

            static int HasDefaultExprVisitor(CXCursor cur, CXCursor, CXClientData data)
            {
                if (cur.kind >= 100)
                {
                    *static_cast<bool*>(data) = true;
                    return 0;
                }
                return CXChildVisit_Continue;
            }

            std::string ExtractDefaultArg(CXCursor parmCursor) const
            {
                bool hasDefault = false;
                Lc->visitChildren(parmCursor, &HasDefaultExprVisitor, &hasDefault);
                if (!hasDefault) return {};

                const std::vector<std::string> toks = TokenizeCursor(parmCursor);
                int depth = 0;
                std::size_t eqPos = std::string::npos;
                for (std::size_t i = 0; i < toks.size(); ++i)
                {
                    const std::string& t = toks[i];
                    if (t == "(" || t == "{" || t == "[") ++depth;
                    else if (t == ")" || t == "}" || t == "]") { if (depth > 0) --depth; }
                    else if (t == "=" && depth == 0) { eqPos = i; break; }
                }
                if (eqPos == std::string::npos || eqPos + 1 >= toks.size()) return {};

                std::vector<std::string> defToks;
                depth = 0;
                for (std::size_t i = eqPos + 1; i < toks.size(); ++i)
                {
                    const std::string& t = toks[i];
                    if (depth == 0 && (t == "," || t == ")" || t == ";")) break;
                    if (t == "(" || t == "{" || t == "[") ++depth;
                    else if (t == ")" || t == "}" || t == "]") { if (depth > 0) --depth; }
                    defToks.push_back(t);
                }
                std::string val = JoinTokensCompact(defToks);
                if (val.empty() || val == "delete" || val == "default" ||
                    val.size() > 48 || val.find('\n') != std::string::npos)
                    return {};
                return val;
            }

            std::string FormatParmDecl(CXCursor arg) const
            {
                std::string ptype = Lc->TakeString(Lc->getTypeSpelling(Lc->getCursorType(arg)));
                std::string pname = Lc->TakeString(Lc->getCursorSpelling(arg));
                std::string out = ptype;
                if (!pname.empty())
                {
                    if (!ptype.empty() && ptype.back() != '*' && ptype.back() != '&') out.push_back(' ');
                    out += pname;
                }
                const std::string defVal = ExtractDefaultArg(arg);
                if (!defVal.empty()) out += " = " + defVal;
                return out;
            }

            std::string FormatTemplateParam(CXCursor cur) const
            {
                const int k = cur.kind;
                std::string name = Lc->TakeString(Lc->getCursorSpelling(cur));
                const std::vector<std::string> toks = TokenizeCursor(cur);
                const bool isPack = std::find(toks.begin(), toks.end(), "...") != toks.end();
                if (k == CXCursor_TemplateTypeParameter)
                {
                    std::string out = isPack ? "typename..." : "typename";
                    if (!name.empty()) { out.push_back(' '); out += name; }
                    return out;
                }
                if (k == CXCursor_NonTypeTemplateParameter)
                {
                    std::string t = Lc->TakeString(Lc->getTypeSpelling(Lc->getCursorType(cur)));
                    if (isPack) t += "...";
                    if (!name.empty())
                    {
                        if (!t.empty() && t.back() != '*' && t.back() != '&') t.push_back(' ');
                        t += name;
                    }
                    return t;
                }
                return name.empty() ? "template<...> typename" : ("template<...> typename " + name);
            }

            struct TemplateFnCtx
            {
                const TuWalkContext* Self = nullptr;
                std::vector<std::string> TParams;
                std::vector<std::string> Params;
            };

            static int TemplateFnVisitor(CXCursor cur, CXCursor, CXClientData data)
            {
                auto* tctx = static_cast<TemplateFnCtx*>(data);
                const int k = cur.kind;
                if (k == CXCursor_TemplateTypeParameter ||
                    k == CXCursor_NonTypeTemplateParameter ||
                    k == CXCursor_TemplateTemplateParameter)
                {
                    tctx->TParams.push_back(tctx->Self->FormatTemplateParam(cur));
                }
                else if (k == CXCursor_ParmDecl)
                {
                    tctx->Params.push_back(tctx->Self->FormatParmDecl(cur));
                }
                return CXChildVisit_Continue;
            }

            std::string ExtractTemplateReturnType(CXCursor fnCursor) const
            {
                std::string ret = Lc->TakeString(Lc->getTypeSpelling(Lc->getCursorResultType(fnCursor)));
                if (!ret.empty()) return ret;

                const std::string fnName = Lc->TakeString(Lc->getCursorSpelling(fnCursor));
                const std::vector<std::string> toks = TokenizeCursor(fnCursor);
                std::size_t start = 0;
                if (toks.size() >= 2 && toks[0] == "template" && toks[1] == "<")
                {
                    int depth = 0;
                    for (std::size_t i = 1; i < toks.size(); ++i)
                    {
                        if (toks[i] == "<") ++depth;
                        else if (toks[i] == ">")
                        {
                            --depth;
                            if (depth == 0) { start = i + 1; break; }
                        }
                    }
                }
                std::vector<std::string> retToks;
                for (std::size_t i = start; i < toks.size(); ++i)
                {
                    if (toks[i] == fnName) break;
                    if (toks[i] == "{" || toks[i] == ";") break;
                    if (toks[i] == "inline") continue;
                    retToks.push_back(toks[i]);
                }
                return JoinTokensCompact(retToks);
            }

            std::string FormatTemplateFnSig(CXCursor fnCursor, bool includeReturn) const
            {
                TemplateFnCtx tctx;
                tctx.Self = this;
                Lc->visitChildren(fnCursor, &TemplateFnVisitor, &tctx);

                std::string header = "template <";
                for (std::size_t i = 0; i < tctx.TParams.size(); ++i)
                {
                    if (i > 0) header += ", ";
                    header += tctx.TParams[i];
                }
                header += ">";

                std::string params = "(";
                for (std::size_t i = 0; i < tctx.Params.size(); ++i)
                {
                    if (i > 0) params += ", ";
                    params += tctx.Params[i];
                }
                params.push_back(')');

                if (!includeReturn) return header + " " + params;
                const std::string ret = ExtractTemplateReturnType(fnCursor);
                return ret.empty() ? (header + " " + params) : (header + " " + ret + " " + params);
            }

            std::string FormatFnSig(CXCursor fnCursor, bool includeReturn) const
            {
                const int nArgs = Lc->Cursor_getNumArguments(fnCursor);
                if (nArgs < 0)
                {
                    std::string full = Lc->TakeString(Lc->getTypeSpelling(Lc->getCursorType(fnCursor)));
                    if (includeReturn) return full;
                    const std::size_t lp = full.find('(');
                    return lp != std::string::npos ? full.substr(lp) : "()";
                }
                std::string params = "(";
                for (int idx = 0; idx < nArgs; ++idx)
                {
                    if (idx > 0) params += ", ";
                    CXCursor arg = Lc->Cursor_getArgument(fnCursor, static_cast<unsigned>(idx));
                    params += FormatParmDecl(arg);
                }
                params.push_back(')');
                if (!includeReturn) return params;
                std::string ret = Lc->TakeString(Lc->getTypeSpelling(Lc->getCursorResultType(fnCursor)));
                return ret.empty() ? params : (ret + " " + params);
            }

            struct MemberSummaryCtx
            {
                const TuWalkContext* Self = nullptr;
                int ParentKind = 0;
                std::string ParentName;
                std::vector<std::string> TemplateParams;
                std::vector<std::string> Bases;
                std::vector<std::string> Items;
                int Extra = 0;
                static constexpr std::size_t kLimit = 256;
            };

            static int MemberVisitor(CXCursor cur, CXCursor, CXClientData data)
            {
                auto* mctx = static_cast<MemberSummaryCtx*>(data);
                const LibClang* lc = mctx->Self->Lc;
                const int mk = cur.kind;
                if (mctx->ParentKind == CXCursor_EnumDecl)
                {
                    if (mk == CXCursor_EnumConstantDecl)
                    {
                        std::string mname = lc->TakeString(lc->getCursorSpelling(cur));
                        if (!mname.empty())
                        {
                            if (mctx->Items.size() < MemberSummaryCtx::kLimit)
                                mctx->Items.push_back(std::move(mname));
                            else
                                ++mctx->Extra;
                        }
                    }
                    return CXChildVisit_Continue;
                }

                if (mk == CXCursor_TemplateTypeParameter ||
                    mk == CXCursor_NonTypeTemplateParameter ||
                    mk == CXCursor_TemplateTemplateParameter)
                {
                    if (mctx->ParentKind == CXCursor_ClassTemplate)
                        mctx->TemplateParams.push_back(mctx->Self->FormatTemplateParam(cur));
                    return CXChildVisit_Continue;
                }

                if (mk == CXCursor_CXXBaseSpecifier)
                {
                    const int bacc = lc->getCXXAccessSpecifier(cur);
                    if (bacc == 0 || bacc == 1)
                    {
                        std::string btype = lc->TakeString(lc->getTypeSpelling(lc->getCursorType(cur)));
                        if (btype.starts_with("struct ")) btype.erase(0, 7);
                        else if (btype.starts_with("class ")) btype.erase(0, 6);
                        if (!btype.empty()) mctx->Bases.push_back(std::move(btype));
                    }
                    return CXChildVisit_Continue;
                }

                const int access = lc->getCXXAccessSpecifier(cur);
                if (access != 0 && access != 1) return CXChildVisit_Continue;

                if (mk == CXCursor_FieldDecl)
                {
                    std::string mname = lc->TakeString(lc->getCursorSpelling(cur));
                    if (!mname.empty() && mname[0] != '_')
                    {
                        if (mctx->Items.size() < MemberSummaryCtx::kLimit)
                        {
                            std::string mtype = lc->TakeString(lc->getTypeSpelling(lc->getCursorType(cur)));
                            std::string item = mtype;
                            if (!mtype.empty() && mtype.back() != '*' && mtype.back() != '&') item.push_back(' ');
                            item += mname;
                            mctx->Items.push_back(std::move(item));
                        }
                        else
                        {
                            ++mctx->Extra;
                        }
                    }
                }
                else if (mk == CXCursor_Constructor)
                {
                    const int nArgs = lc->Cursor_getNumArguments(cur);
                    if (nArgs == 1)
                    {
                        CXCursor a0 = lc->Cursor_getArgument(cur, 0);
                        std::string t0 = lc->TakeString(lc->getTypeSpelling(lc->getCursorType(a0)));
                        if (t0 == ("const " + mctx->ParentName + " &") ||
                            t0 == (mctx->ParentName + " &&") ||
                            t0.ends_with("::" + mctx->ParentName + " &") ||
                            t0.ends_with("::" + mctx->ParentName + " &&"))
                            return CXChildVisit_Continue;
                    }
                    if (mctx->Items.size() < MemberSummaryCtx::kLimit)
                        mctx->Items.push_back(mctx->ParentName + mctx->Self->FormatFnSig(cur, false));
                    else
                        ++mctx->Extra;
                }
                else if (mk == CXCursor_CXXMethod)
                {
                    std::string mname = lc->TakeString(lc->getCursorSpelling(cur));
                    if (!mname.empty() && mname[0] != '_' && !mname.starts_with("operator"))
                    {
                        if (mctx->Items.size() < MemberSummaryCtx::kLimit)
                        {
                            std::string ret = lc->TakeString(lc->getTypeSpelling(lc->getCursorResultType(cur)));
                            std::string prefix = lc->CXXMethod_isStatic(cur) ? "static " : "";
                            if (!ret.empty())
                            {
                                prefix += ret;
                                if (ret.back() != '*' && ret.back() != '&') prefix.push_back(' ');
                            }
                            mctx->Items.push_back(prefix + mname + mctx->Self->FormatFnSig(cur, false));
                        }
                        else
                        {
                            ++mctx->Extra;
                        }
                    }
                }
                else if (mk == CXCursor_FunctionTemplate)
                {
                    std::string mname = lc->TakeString(lc->getCursorSpelling(cur));
                    if (!mname.empty() && mname[0] != '_' && !mname.starts_with("operator"))
                    {
                        if (mctx->Items.size() < MemberSummaryCtx::kLimit)
                        {
                            const std::string tsig = mctx->Self->FormatTemplateFnSig(cur, true);
                            const std::size_t lp = tsig.find('(');
                            if (lp != std::string::npos)
                            {
                                std::string head = tsig.substr(0, lp);
                                while (!head.empty() && head.back() == ' ') head.pop_back();
                                std::string item = head;
                                if (!item.empty() && item.back() != '*' && item.back() != '&') item.push_back(' ');
                                item += mname + tsig.substr(lp);
                                mctx->Items.push_back(std::move(item));
                            }
                        }
                        else
                        {
                            ++mctx->Extra;
                        }
                    }
                }
                return CXChildVisit_Continue;
            }

            std::string SummarizeMembers(CXCursor parentCursor, int parentKind) const
            {
                MemberSummaryCtx mctx;
                mctx.Self = this;
                mctx.ParentKind = parentKind;
                mctx.ParentName = Lc->TakeString(Lc->getCursorSpelling(parentCursor));
                Lc->visitChildren(parentCursor, &MemberVisitor, &mctx);

                std::string prefix;
                if (!mctx.TemplateParams.empty())
                {
                    prefix = "template <";
                    for (std::size_t i = 0; i < mctx.TemplateParams.size(); ++i)
                    {
                        if (i > 0) prefix += ", ";
                        prefix += mctx.TemplateParams[i];
                    }
                    prefix += "> ";
                }
                if (parentKind == CXCursor_EnumDecl)
                {
                    std::string baseT = Lc->TakeString(Lc->getTypeSpelling(Lc->getEnumDeclIntegerType(parentCursor)));
                    if (!baseT.empty()) prefix += ": " + baseT + " ";
                }
                else if (!mctx.Bases.empty())
                {
                    prefix += ": ";
                    for (std::size_t i = 0; i < mctx.Bases.size(); ++i)
                    {
                        if (i > 0) prefix += ", ";
                        prefix += mctx.Bases[i];
                    }
                    prefix += " ";
                }
                if (mctx.Items.empty()) return prefix + "{ }";

                const char* sep = (parentKind == CXCursor_EnumDecl) ? ", " : "; ";
                std::string out = prefix + "{ ";
                for (std::size_t i = 0; i < mctx.Items.size(); ++i)
                {
                    if (i > 0) out += sep;
                    out += mctx.Items[i];
                }
                if (mctx.Extra > 0) out += std::string(sep) + "+" + std::to_string(mctx.Extra) + " more";
                out += " }";
                return out;
            }

            bool GetTargetInfo(CXCursor refCursor, std::string& outUsr, UsrCacheEntry& outInfo)
            {
                CXCursor canon = Lc->getCanonicalCursor(refCursor);
                if (Lc->Cursor_isNull(canon)) canon = refCursor;
                outUsr = Lc->TakeString(Lc->getCursorUSR(canon));
                if (outUsr.empty()) return false;

                if (auto it = UsrCache.find(outUsr); it != UsrCache.end())
                {
                    outInfo = it->second;
                    return true;
                }

                CXCursor defn = Lc->getCursorDefinition(refCursor);
                const bool isDef = Lc->Cursor_isNull(defn) == 0;
                CXCursor ownerCursor = isDef ? defn : canon;
                const CXSourceLocation loc = Lc->getCursorLocation(ownerCursor);
                const SourceLocInfo sinfo = Lc->GetLocation(ownerCursor);
                std::string dstRel;
                bool isSys = false;
                if (sinfo.File)
                {
                    const auto& fce = ResolveFile(sinfo.File, sinfo.FileName, loc);
                    dstRel = fce.Rel;
                    isSys = fce.IsSys;
                }

                const auto headerPrivacyRank = [](std::string_view p) -> int {
                    if (p.find("/internal/") != std::string_view::npos) return 2;
                    if (p.ends_with("_internal.h")) return 1;
                    return 0;
                };
                const auto isSameOrParentDir = [](std::string_view headerPath, std::string_view implPath) {
                    const std::size_t slash = headerPath.rfind('/');
                    if (slash == std::string_view::npos) return false;
                    return implPath.starts_with(headerPath.substr(0, slash + 1));
                };
                const bool dstIsSource = EndsWithAny(dstRel, { ".cpp", ".mm" });
                const bool dstIsBackend = IsBackendPath(dstRel);
                const int dstRank = headerPrivacyRank(dstRel);
                if (isDef && !dstRel.empty() && (dstIsSource || dstIsBackend || dstRank > 0))
                {
                    const CXSourceLocation cLoc = Lc->getCursorLocation(canon);
                    const SourceLocInfo cInfo = Lc->GetLocation(canon);
                    if (cInfo.File)
                    {
                        const auto& cfce = ResolveFile(cInfo.File, cInfo.FileName, cLoc);
                        if (!cfce.Rel.empty() && EndsWithAny(cfce.Rel, { ".h", ".hpp" }) &&
                            (dstIsSource ||
                             (dstIsBackend && !IsBackendPath(cfce.Rel)) ||
                             (dstRank > 0 && headerPrivacyRank(cfce.Rel) < dstRank && !IsBackendPath(cfce.Rel) &&
                              isSameOrParentDir(cfce.Rel, dstRel))))
                        {
                            dstRel = cfce.Rel;
                            ownerCursor = canon;
                        }
                    }
                }

                UsrCacheEntry val;
                val.DstRel = std::move(dstRel);
                val.DstNs = Lc->GetNamespace(ownerCursor);
                val.DstName = Lc->TakeString(Lc->getCursorSpelling(ownerCursor));
                val.IsSys = isSys;
                val.IsDef = isDef;
                outInfo = val;
                UsrCache.emplace(outUsr, std::move(val));
                return true;
            }

            void RecordOwner(const std::string& usr, const std::string& dstRel,
                             const std::string& dstNs, const std::string& dstName, bool isDef)
            {
                auto it = Out->Owners.find(usr);
                if (it == Out->Owners.end() || (isDef && !it->second.IsDef))
                    Out->Owners[usr] = UsrOwner{ dstRel, dstNs, dstName, isDef, {} };
            }

            int WalkNode(CXCursor cursor, bool topLevel, bool inNsScope)
            {
                const CXSourceLocation loc = Lc->getCursorLocation(cursor);
                const SourceLocInfo sinfo = Lc->GetLocation(cursor);
                if (!sinfo.File) return CXChildVisit_Continue;

                const std::string srcRel = ResolveFile(sinfo.File, sinfo.FileName, loc).Rel;
                if (srcRel.empty() || srcRel.starts_with("build/")) return CXChildVisit_Continue;

                if (topLevel && srcRel != RelFile)
                {
                    if (WalkedHeaders->count(srcRel)) return CXChildVisit_Continue;
                    HeadersSeenThisTu.insert(srcRel);
                }

                const int kind = cursor.kind;
                if (kind == CXCursor_Namespace)
                {
                    std::string nsName = Lc->TakeString(Lc->getCursorSpelling(cursor));
                    NsStack.push_back(nsName.empty() ? "(anon)" : std::move(nsName));
                    Lc->visitChildren(cursor, &NsVisitor, this);
                    NsStack.pop_back();
                    return CXChildVisit_Continue;
                }
                if (kind == CXCursor_LinkageSpec)
                {
                    Lc->visitChildren(cursor, &NsVisitor, this);
                    return CXChildVisit_Continue;
                }

                // Track non-backend source definitions of header-declared symbols so cross-node
                // split declarations ("declare in lower layer, define in higher layer") cannot hide edges.
                if (EndsWithAny(srcRel, { ".cpp", ".cc", ".cxx", ".mm" }) && !IsBackendPath(srcRel) &&
                    (kind == CXCursor_FunctionDecl || kind == CXCursor_CXXMethod ||
                     kind == CXCursor_Constructor || kind == CXCursor_Destructor ||
                     kind == CXCursor_FunctionTemplate || kind == CXCursor_VarDecl) &&
                    Lc->isCursorDefinition(cursor) != 0)
                {
                    const bool hasAnon = std::find(NsStack.begin(), NsStack.end(), "(anon)") != NsStack.end();
                    if (!hasAnon)
                    {
                        CXCursor canon = Lc->getCanonicalCursor(cursor);
                        if (!Lc->Cursor_isNull(canon))
                        {
                            const CXSourceLocation cLoc = Lc->getCursorLocation(canon);
                            const SourceLocInfo cInfo = Lc->GetLocation(canon);
                            if (cInfo.File)
                            {
                                const auto& cfce = ResolveFile(cInfo.File, cInfo.FileName, cLoc);
                                if (!cfce.Rel.empty() && EndsWithAny(cfce.Rel, { ".h", ".hpp" }))
                                {
                                    std::string usr = Lc->TakeString(Lc->getCursorUSR(canon));
                                    if (!usr.empty()) Out->DefFiles.emplace(std::move(usr), srcRel);
                                }
                            }
                        }
                    }
                }

                if (inNsScope && EndsWithAny(srcRel, { ".h", ".hpp" }))
                {
                    if (const char* apiKind = ApiKindFor(kind))
                    {
                        const bool hasAnon = std::find(NsStack.begin(), NsStack.end(), "(anon)") != NsStack.end();
                        const std::string nsStr = JoinNs(NsStack);
                        if (!hasAnon && !IsInternalSymbol(srcRel, nsStr) && !IsBackendPath(srcRel))
                        {
                            const bool isDef = Lc->isCursorDefinition(cursor) != 0;
                            bool keep = true;
                            if (kind == CXCursor_StructDecl || kind == CXCursor_UnionDecl ||
                                kind == CXCursor_ClassDecl || kind == CXCursor_EnumDecl ||
                                kind == CXCursor_ClassTemplate)
                            {
                                if (!isDef)
                                {
                                    keep = (kind == CXCursor_StructDecl || kind == CXCursor_ClassDecl) &&
                                           (Lc->Cursor_isNull(Lc->getCursorDefinition(cursor)) != 0);
                                }
                            }
                            if (keep)
                            {
                                std::string name = Lc->TakeString(Lc->getCursorSpelling(cursor));
                                if (!name.empty() && name[0] != '_')
                                {
                                    std::string usr = Lc->TakeString(Lc->getCursorUSR(cursor));
                                    std::string apiKey = (!usr.empty() && IsBackendPath(srcRel)) ? (srcRel + "::" + usr) : usr;
                                    auto prevIt = apiKey.empty() ? Out->Api.end() : Out->Api.find(apiKey);
                                    if (!apiKey.empty() && (prevIt == Out->Api.end() || (isDef && !prevIt->second.IsDef)))
                                    {
                                        std::string sig;
                                        bool store = true;
                                        if (kind == CXCursor_FunctionDecl)
                                        {
                                            sig = FormatFnSig(cursor, true);
                                        }
                                        else if (kind == CXCursor_FunctionTemplate)
                                        {
                                            sig = FormatTemplateFnSig(cursor, true);
                                        }
                                        else if (kind == CXCursor_TypedefDecl || kind == CXCursor_TypeAliasDecl)
                                        {
                                            sig = Lc->TakeString(Lc->getTypeSpelling(Lc->getTypedefDeclUnderlyingType(cursor)));
                                        }
                                        else if (kind == CXCursor_VarDecl)
                                        {
                                            std::string tspell = Lc->TakeString(Lc->getTypeSpelling(Lc->getCursorType(cursor)));
                                            if (tspell.find("const") == std::string::npos)
                                                store = false;
                                            else
                                                sig = std::move(tspell);
                                        }
                                        else
                                        {
                                            sig = isDef ? SummarizeMembers(cursor, kind) : "opaque";
                                        }
                                        if (store)
                                        {
                                            Out->Api[apiKey] = ApiDecl{ srcRel, nsStr, std::move(name), apiKind, std::move(sig), isDef };
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                if (const char* refKind = RefKindFor(kind))
                {
                    CXCursor ref = Lc->getCursorReferenced(cursor);
                    if (!Lc->Cursor_isNull(ref))
                    {
                        std::string usr;
                        UsrCacheEntry info;
                        if (GetTargetInfo(ref, usr, info))
                        {
                            if (!info.DstRel.empty() && !info.DstRel.starts_with("build/"))
                            {
                                const bool scopeToFile = EndsWithAny(info.DstRel, { ".cpp", ".cc", ".cxx", ".mm" }) ||
                                                         IsBackendPath(info.DstRel);
                                const std::string effUsr = scopeToFile ? (info.DstRel + "::" + usr) : usr;
                                RecordOwner(effUsr, info.DstRel, info.DstNs, info.DstName, info.IsDef);
                                RawEdgeKey key{ srcRel, sinfo.Line, sinfo.Col, effUsr };
                                auto it = Out->Edges.find(key);
                                if (it == Out->Edges.end() || (std::string_view(refKind) == "call" && it->second.Kind != "call"))
                                {
                                    Out->Edges[std::move(key)] = RawEdgeVal{ JoinNs(NsStack), refKind };
                                }
                            }
                            else if (IncludeOs && info.IsSys && !info.DstNs.starts_with("std"))
                            {
                                RecordOwner(usr, "<OS>", "OS", info.DstName, true);
                                RawEdgeKey key{ srcRel, sinfo.Line, sinfo.Col, usr };
                                if (Out->Edges.find(key) == Out->Edges.end())
                                    Out->Edges[std::move(key)] = RawEdgeVal{ JoinNs(NsStack), refKind };
                            }
                        }
                    }
                }

                if (inNsScope)
                {
                    Lc->visitChildren(cursor, &ChildVisitor, this);
                    return CXChildVisit_Continue;
                }
                return CXChildVisit_Recurse;
            }

            static int RootVisitor(CXCursor c, CXCursor, CXClientData d)
            {
                return static_cast<TuWalkContext*>(d)->WalkNode(c, true, true);
            }
            static int NsVisitor(CXCursor c, CXCursor, CXClientData d)
            {
                return static_cast<TuWalkContext*>(d)->WalkNode(c, false, true);
            }
            static int ChildVisitor(CXCursor c, CXCursor, CXClientData d)
            {
                return static_cast<TuWalkContext*>(d)->WalkNode(c, false, false);
            }
        };

        void RunWorkerBatch(const std::vector<std::pair<std::string, CompDbEntry>>& batch,
                            const LibClang& lc,
                            const fs::path& repoRoot,
                            const std::string& repoRootGeneric,
                            const std::string& repoRootLower,
                            const std::vector<std::string>& sysIncludes,
                            bool includeOs,
                            bool skipBodies,
                            WorkerResult& out)
        {
            CXIndex index = lc.createIndex(0, 0);
            std::unordered_set<std::string> walkedHeaders;
            unsigned parseOpts = CXTranslationUnit_KeepGoing;
            if (skipBodies) parseOpts |= CXTranslationUnit_SkipFunctionBodies;

            for (const auto& [relFile, entry] : batch)
            {
                ++out.TotalTUs;
                std::error_code ec;
                const std::string tuPath = fs::weakly_canonical(repoRoot / relFile, ec).string();
                std::vector<std::string> args = BuildLibClangArgs(entry, sysIncludes, repoRoot);
                std::vector<const char*> cArgs;
                cArgs.reserve(args.size());
                for (const auto& a : args) cArgs.push_back(a.c_str());

                CXTranslationUnit tu = nullptr;
                const int rc = lc.parseTranslationUnit2(
                    index, tuPath.c_str(), cArgs.data(), static_cast<int>(cArgs.size()),
                    nullptr, 0, parseOpts, &tu);
                if (rc != 0 || !tu)
                {
                    ++out.FailedTUs;
                    continue;
                }

                const unsigned numDiag = lc.getNumDiagnostics(tu);
                bool hasErr = false;
                for (unsigned i = 0; i < numDiag; ++i)
                {
                    CXDiagnostic d = lc.getDiagnostic(tu, i);
                    if (lc.getDiagnosticSeverity(d) >= 3) hasErr = true;
                    lc.disposeDiagnostic(d);
                }
                if (hasErr) ++out.TUsWithDiag;

                TuWalkContext ctx;
                ctx.Lc = &lc;
                ctx.RepoRootGeneric = &repoRootGeneric;
                ctx.RepoRootLower = &repoRootLower;
                ctx.RelFile = relFile;
                ctx.IncludeOs = includeOs;
                ctx.Out = &out.Graph;
                ctx.WalkedHeaders = &walkedHeaders;

                CXCursor root = lc.getTranslationUnitCursor(tu);
                lc.visitChildren(root, &TuWalkContext::RootVisitor, &ctx);

                for (const auto& h : ctx.HeadersSeenThisTu) walkedHeaders.insert(h);
                lc.disposeTranslationUnit(tu);
            }

            lc.disposeIndex(index);
        }
    }

    bool ExtractGraph(const ExtractOptions& opts, RawGraph& outGraph, ExtractStats& outStats, std::string& err)
    {
        const auto t0 = std::chrono::steady_clock::now();
        std::error_code ec;
        const fs::path repoRoot = fs::weakly_canonical(opts.RepoRoot, ec);
        const std::string repoRootGeneric = repoRoot.generic_string();
        const std::string repoRootLower = ToLowerAscii(repoRootGeneric);

        fs::path libclangPath;
        if (!FindLibClangPath(libclangPath, err))
        {
            if (std::string cxx = ReadCMakeCacheVar(opts.BuildDir, "CMAKE_CXX_COMPILER"); !cxx.empty())
            {
#if defined(_WIN32)
                fs::path cand = fs::path(cxx).parent_path() / "libclang.dll";
#elif defined(__APPLE__)
                fs::path cand = fs::path(cxx).parent_path().parent_path() / "lib" / "libclang.dylib";
#else
                fs::path cand = fs::path(cxx).parent_path().parent_path() / "lib" / "libclang.so";
#endif
                if (fs::is_regular_file(cand, ec)) { libclangPath = cand; err.clear(); }
            }
            if (libclangPath.empty()) return false;
        }

        LibClang lc;
        if (!lc.Load(libclangPath, err)) return false;

        std::vector<CompDbEntry> entries;
        if (!LoadCompDb(opts.BuildDir, opts.Config, opts.CompDbPath, entries, err)) return false;

        std::string scopePrefix;
        if (opts.Scope == "framework") scopePrefix = "loopui/";
        else if (opts.Scope == "harness") scopePrefix = "harness/";
        else if (opts.Scope == "gallery") scopePrefix = "examples/Gallery/";
        else if (opts.Scope != "all" && !opts.Scope.empty())
        {
            scopePrefix = opts.Scope;
            while (!scopePrefix.empty() && scopePrefix.front() == '/') scopePrefix.erase(scopePrefix.begin());
            while (!scopePrefix.empty() && scopePrefix.back() == '/') scopePrefix.pop_back();
            scopePrefix.push_back('/');
        }

        std::unordered_set<std::string> seen;
        std::vector<std::pair<std::string, CompDbEntry>> selected;
        for (const auto& e : entries)
        {
            const std::string cmdLow = ToLowerAscii(e.Command);
            if (cmdLow.find("clang-cl") == std::string::npos &&
                cmdLow.find("clang++") == std::string::npos &&
                cmdLow.find("clang ") == std::string::npos)
                continue;
            std::string outNorm = e.Output;
            std::replace(outNorm.begin(), outNorm.end(), '\\', '/');
            if (outNorm.find("LoopUIHeaderChecks.dir") != std::string::npos ||
                e.File.find("cmake_pch") != std::string::npos ||
                e.File.find("layering_check.cpp") != std::string::npos)
                continue;
            const std::string rel = NormalizePath(e.File, repoRootGeneric, repoRootLower);
            if (rel.empty() || rel.starts_with("build/") ||
                !EndsWithAny(rel, { ".cpp", ".cc", ".cxx", ".mm" }))
                continue;
            if (!scopePrefix.empty() && !rel.starts_with(scopePrefix) && rel != opts.Scope)
                continue;
            if (seen.insert(rel).second)
                selected.emplace_back(rel, e);
        }

        if (selected.empty())
        {
            err = "No translation units matched scope '" + opts.Scope + "'.";
            return false;
        }

        const std::vector<std::string> sysIncludes = FindWindowsSystemIncludes();
        int hw = static_cast<int>(std::thread::hardware_concurrency());
        if (hw <= 0) hw = 4;
        int workers = opts.Workers > 0 ? opts.Workers : std::min(hw, 8);
        workers = std::max(1, std::min(workers, static_cast<int>(selected.size())));

        std::fprintf(stderr, "Parsing %zu TUs with libclang (%d workers)...\n", selected.size(), workers);

        std::vector<std::vector<std::pair<std::string, CompDbEntry>>> batches(static_cast<std::size_t>(workers));
        for (std::size_t i = 0; i < selected.size(); ++i)
            batches[i % static_cast<std::size_t>(workers)].push_back(selected[i]);

        std::vector<WorkerResult> results(static_cast<std::size_t>(workers));
        if (workers == 1)
        {
            RunWorkerBatch(batches[0], lc, repoRoot, repoRootGeneric, repoRootLower,
                           sysIncludes, opts.IncludeOs, opts.SkipBodies, results[0]);
        }
        else
        {
            std::vector<std::thread> threads;
            threads.reserve(static_cast<std::size_t>(workers));
            for (int w = 0; w < workers; ++w)
            {
                threads.emplace_back([&, w]() {
                    RunWorkerBatch(batches[static_cast<std::size_t>(w)], lc, repoRoot, repoRootGeneric,
                                   repoRootLower, sysIncludes, opts.IncludeOs, opts.SkipBodies,
                                   results[static_cast<std::size_t>(w)]);
                });
            }
            for (auto& t : threads) t.join();
        }

        outGraph = RawGraph{};
        outStats = ExtractStats{};
        for (auto& r : results)
        {
            outStats.TotalTUs += r.TotalTUs;
            outStats.FailedTUs += r.FailedTUs;
            outStats.TUsWithDiagnostics += r.TUsWithDiag;
            for (auto& [k, v] : r.Graph.Edges)
            {
                auto it = outGraph.Edges.find(k);
                if (it == outGraph.Edges.end() || (v.Kind == "call" && it->second.Kind != "call"))
                    outGraph.Edges[k] = std::move(v);
            }
            for (auto& [u, o] : r.Graph.Owners)
            {
                auto it = outGraph.Owners.find(u);
                if (it == outGraph.Owners.end() || (o.IsDef && !it->second.IsDef))
                    outGraph.Owners[u] = std::move(o);
            }
            for (auto& [u, a] : r.Graph.Api)
            {
                auto it = outGraph.Api.find(u);
                if (it == outGraph.Api.end() || (a.IsDef && !it->second.IsDef))
                    outGraph.Api[u] = std::move(a);
            }
            for (auto& [u, df] : r.Graph.DefFiles)
            {
                auto it = outGraph.DefFiles.find(u);
                if (it == outGraph.DefFiles.end() || df < it->second)
                    outGraph.DefFiles[u] = std::move(df);
            }
        }

        for (auto& [u, o] : outGraph.Owners)
        {
            if (auto it = outGraph.DefFiles.find(u); it != outGraph.DefFiles.end())
                o.DefFile = it->second;
        }

        const auto t1 = std::chrono::steady_clock::now();
        outStats.ElapsedSec = std::chrono::duration<double>(t1 - t0).count();
        return true;
    }

    bool SaveCache(const fs::path& path, const RawGraph& graph, std::string& err)
    {
        std::vector<const std::pair<const RawEdgeKey, RawEdgeVal>*> edges;
        edges.reserve(graph.Edges.size());
        for (const auto& kv : graph.Edges) edges.push_back(&kv);
        std::sort(edges.begin(), edges.end(), [](const auto* a, const auto* b) {
            if (a->first.SrcFile != b->first.SrcFile) return a->first.SrcFile < b->first.SrcFile;
            if (a->first.Line != b->first.Line) return a->first.Line < b->first.Line;
            if (a->first.Col != b->first.Col) return a->first.Col < b->first.Col;
            return a->first.DstUsr < b->first.DstUsr;
        });

        JsonValue jEdges = JsonValue::MakeArray();
        jEdges.ArrVal.reserve(edges.size());
        for (const auto* kv : edges)
        {
            JsonValue row = JsonValue::MakeArray();
            row.ArrVal.reserve(6);
            row.Push(JsonValue::String(kv->first.SrcFile));
            row.Push(JsonValue::Int(kv->first.Line));
            row.Push(JsonValue::Int(kv->first.Col));
            row.Push(JsonValue::String(kv->first.DstUsr));
            row.Push(JsonValue::String(kv->second.SrcNs));
            row.Push(JsonValue::String(kv->second.Kind));
            jEdges.Push(std::move(row));
        }

        std::vector<const std::pair<const std::string, UsrOwner>*> owners;
        owners.reserve(graph.Owners.size());
        for (const auto& kv : graph.Owners) owners.push_back(&kv);
        std::sort(owners.begin(), owners.end(), [](const auto* a, const auto* b) { return a->first < b->first; });

        JsonValue jOwners = JsonValue::MakeObject();
        jOwners.ObjVal.reserve(owners.size());
        for (const auto* kv : owners)
        {
            JsonValue arr = JsonValue::MakeArray();
            arr.ArrVal.reserve(kv->second.DefFile.empty() ? 4 : 5);
            arr.Push(JsonValue::String(kv->second.File));
            arr.Push(JsonValue::String(kv->second.Ns));
            arr.Push(JsonValue::String(kv->second.Name));
            arr.Push(JsonValue::Bool(kv->second.IsDef));
            if (!kv->second.DefFile.empty()) arr.Push(JsonValue::String(kv->second.DefFile));
            jOwners.ObjVal.emplace_back(kv->first, std::move(arr));
        }

        std::vector<const std::pair<const std::string, ApiDecl>*> apis;
        apis.reserve(graph.Api.size());
        for (const auto& kv : graph.Api) apis.push_back(&kv);
        std::sort(apis.begin(), apis.end(), [](const auto* a, const auto* b) { return a->first < b->first; });

        JsonValue jApi = JsonValue::MakeObject();
        jApi.ObjVal.reserve(apis.size());
        for (const auto* kv : apis)
        {
            JsonValue arr = JsonValue::MakeArray();
            arr.ArrVal.reserve(5);
            arr.Push(JsonValue::String(kv->second.File));
            arr.Push(JsonValue::String(kv->second.Ns));
            arr.Push(JsonValue::String(kv->second.Name));
            arr.Push(JsonValue::String(kv->second.Kind));
            arr.Push(JsonValue::String(kv->second.Sig));
            jApi.ObjVal.emplace_back(kv->first, std::move(arr));
        }

        JsonValue root = JsonValue::MakeObject();
        root.Set("edges", std::move(jEdges));
        root.Set("owners", std::move(jOwners));
        root.Set("api", std::move(jApi));
        return WriteTextFile(path, DumpJson(root, false), err);
    }

    bool LoadCache(const fs::path& path, RawGraph& outGraph, std::string& err)
    {
        std::string raw;
        if (!ReadTextFile(path, raw, err)) return false;

        JsonValue root;
        if (!ParseJson(raw, root, err) || !root.IsObject())
        {
            if (err.empty()) err = "cache root must be a JSON object";
            return false;
        }

        const auto* jEdges = root.Find("edges");
        const auto* jOwners = root.Find("owners");
        const auto* jApi = root.Find("api");
        if (!jEdges || !jEdges->IsArray() || !jOwners || !jOwners->IsObject())
        {
            err = "cache JSON missing 'edges' array or 'owners' object";
            return false;
        }

        outGraph = RawGraph{};
        outGraph.Edges.reserve(jEdges->ArrVal.size());
        for (const auto& row : jEdges->ArrVal)
        {
            if (!row.IsArray() || row.ArrVal.size() < 6) continue;
            const auto& a = row.ArrVal;
            if (!a[0].IsString() || !a[3].IsString() || !a[4].IsString() || !a[5].IsString()) continue;
            RawEdgeKey key{ a[0].StrVal, static_cast<std::uint32_t>(a[1].AsInt()),
                            static_cast<std::uint32_t>(a[2].AsInt()), a[3].StrVal };
            outGraph.Edges.emplace(std::move(key), RawEdgeVal{ a[4].StrVal, a[5].StrVal });
        }

        outGraph.Owners.reserve(jOwners->ObjVal.size());
        for (const auto& [usr, val] : jOwners->ObjVal)
        {
            if (!val.IsArray() || val.ArrVal.size() < 4) continue;
            const auto& a = val.ArrVal;
            if (!a[0].IsString() || !a[1].IsString() || !a[2].IsString()) continue;
            std::string defFile = (a.size() >= 5 && a[4].IsString()) ? a[4].StrVal : std::string{};
            outGraph.Owners.emplace(usr, UsrOwner{ a[0].StrVal, a[1].StrVal, a[2].StrVal, a[3].IsBool() ? a[3].BoolVal : false, std::move(defFile) });
        }

        if (jApi && jApi->IsObject())
        {
            outGraph.Api.reserve(jApi->ObjVal.size());
            for (const auto& [usr, val] : jApi->ObjVal)
            {
                if (!val.IsArray() || val.ArrVal.size() < 5) continue;
                const auto& a = val.ArrVal;
                if (!a[0].IsString() || !a[1].IsString() || !a[2].IsString() || !a[3].IsString() || !a[4].IsString()) continue;
                outGraph.Api.emplace(usr, ApiDecl{ a[0].StrVal, a[1].StrVal, a[2].StrVal, a[3].StrVal, a[4].StrVal, true });
            }
        }
        return true;
    }
}
