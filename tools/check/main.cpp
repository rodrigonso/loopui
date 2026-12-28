#if defined(_WIN32)
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    struct Violation
    {
        std::string Path;
        int Line = 1;
        const char* Code = "";
        const char* What = "";
        std::string Why;
        std::string Text;
    };

    struct FileContext
    {
        std::string DisplayPath;
        bool InFramework = false;
        bool IsPortableLayering = false;
        bool IsHeader = false;
        bool IsWinBackend = false;
        bool IsSyncCpp = false;
        bool IsTimeOrSyncCpp = false;
        bool IsCrashDir = false;
        bool IsLoggingDir = false;
        bool IsComponent = false;
        bool IsEmojiExempt = false;
        bool HeapAllowed = false;
        bool BannerAllowed = false;
    };

    bool IsIdentChar(unsigned char c) { return std::isalnum(c) != 0 || c == '_'; }
    bool IsSpace(unsigned char c) { return c == ' ' || c == '\t'; }
    bool Contains(std::string_view s, std::string_view needle) { return s.find(needle) != std::string_view::npos; }

    bool InList(std::string_view v, std::initializer_list<std::string_view> list)
    {
        for (std::string_view item : list)
            if (v == item) return true;
        return false;
    }

    std::string ToLowerAscii(std::string_view s)
    {
        std::string out(s.size(), '\0');
        for (size_t i = 0; i < s.size(); ++i)
        {
            unsigned char c = (unsigned char)s[i];
            out[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : (char)c;
        }
        return out;
    }

    std::string_view TrimAscii(std::string_view s)
    {
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
            s.remove_prefix(1);
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
            s.remove_suffix(1);
        return s;
    }

    bool IsSourceExtension(std::string_view lowerPath)
    {
        for (std::string_view ext : { ".c", ".cc", ".cpp", ".h", ".hpp", ".m", ".mm" })
            if (lowerPath.ends_with(ext)) return true;
        return false;
    }

    bool IsHeaderExtension(std::string_view lowerPath)
    {
        return lowerPath.ends_with(".h") || lowerPath.ends_with(".hpp");
    }

    bool IsBackendDirName(std::string_view lowerName)
    {
        return InList(lowerName, { "win32", "macos", "d3d11", "metal", "winhttp", "nsurlsession", "wic", "imageio" });
    }

    bool IsBackendPath(std::string_view lowerRel)
    {
        for (std::string_view seg : {
            "/win32/", "/macos/", "/renderer/d3d11/", "/renderer/metal/",
            "/http/winhttp/", "/http/nsurlsession/", "/image/wic/", "/image/imageio/" })
        {
            if (Contains(lowerRel, seg)) return true;
        }
        return false;
    }

    bool IsWinBackendRel(std::string_view lowerRel)
    {
        return lowerRel == "loopui/win32.h"
            || lowerRel.starts_with("loopui/core/memory/win32/")
            || ((lowerRel.starts_with("loopui/platform/") || lowerRel.starts_with("loopui/renderer/"))
                && (Contains(lowerRel, "/win32/")
                    || Contains(lowerRel, "/d3d11/")
                    || Contains(lowerRel, "/winhttp/")
                    || Contains(lowerRel, "/wic/")));
    }

    enum class Layer { Core, Platform, Runtime, Renderer, Ui, Host, Automation, Entry, Other };

    Layer LayerOf(std::string_view path)
    {
        if (path.starts_with("loopui/core/") || path == "loopui/pch_core.h") return Layer::Core;
        if (path.starts_with("loopui/platform/") || path == "loopui/pch_platform.h"
            || path == "loopui/win32.h" || path == "loopui/macos.h") return Layer::Platform;
        if (path.starts_with("loopui/runtime/")) return Layer::Runtime;
        if (path.starts_with("loopui/renderer/")) return Layer::Renderer;
        if (path.starts_with("loopui/ui/") || path == "loopui/pch.h") return Layer::Ui;
        if (path.starts_with("loopui/host/")) return Layer::Host;
        if (path.starts_with("loopui/automation/")) return Layer::Automation;
        if (path == "loopui/entry_internal.h") return Layer::Entry;
        return Layer::Other;
    }

    bool ForbiddenDependency(Layer from, Layer to)
    {
        if (to == Layer::Other) return false;
        if (from == Layer::Other) return to == Layer::Automation;
        return from < to || (from == Layer::Renderer && to == Layer::Runtime);
    }

    bool IsLayeringExemptBackend(std::string_view lowerRel)
    {
        return IsBackendPath(lowerRel)
            || InList(lowerRel, {
                "loopui/win32.h", "loopui/macos.h",
                "loopui/entry.cpp", "loopui/core/compiler.h" });
    }

    bool IsNativePlatformHeader(std::string_view lowerInc)
    {
        if (InList(lowerInc, {
            "windows.h", "windowsx.h", "winhttp.h", "wincodec.h", "imm.h",
            "dwmapi.h", "d3dcompiler.h", "dcomp.h", "presentation.h", "intrin.h",
            "shellapi.h", "shlwapi.h", "combaseapi.h", "objbase.h" }))
        {
            return true;
        }

        if (lowerInc.ends_with(".h") && !Contains(lowerInc, "/"))
        {
            for (std::string_view p : { "d3d11", "dxgi", "dwrite", "d2d1" })
                if (lowerInc.starts_with(p)) return true;
        }

        for (std::string_view p : {
            "appkit/", "foundation/", "corefoundation/", "quartzcore/",
            "metal/", "coretext/", "coregraphics/", "imageio/",
            "os/", "objc/", "dispatch/" })
        {
            if (lowerInc.starts_with(p)) return true;
        }
        return false;
    }

    bool IsBackendInclude(std::string_view lowerInc)
    {
        if (lowerInc == "win32.h" || lowerInc.ends_with("/win32.h")
            || lowerInc == "macos.h" || lowerInc.ends_with("/macos.h"))
        {
            return true;
        }
        for (std::string_view seg : {
            "win32/", "macos/", "renderer/d3d11/", "renderer/metal/",
            "http/winhttp/", "http/nsurlsession/", "image/wic/", "image/imageio/" })
        {
            if (lowerInc.starts_with(seg)) return true;
            size_t pos = lowerInc.find(seg);
            while (pos != std::string_view::npos)
            {
                if (pos > 0 && lowerInc[pos - 1] == '/') return true;
                pos = lowerInc.find(seg, pos + 1);
            }
        }
        return false;
    }

    bool IsBannedStlHeader(std::string_view h)
    {
        return InList(h, {
            "vector", "string", "string_view", "map", "unordered_map", "set", "unordered_set",
            "list", "deque", "queue", "stack", "forward_list", "iostream", "fstream", "sstream",
            "iomanip", "memory", "functional", "filesystem", "regex", "optional", "variant",
            "any", "tuple", "format", "span" });
    }

    bool IsSyncStlHeader(std::string_view h)
    {
        return InList(h, { "thread", "mutex", "condition_variable", "shared_mutex" });
    }

    bool IsBannedStdSymbol(std::string_view sym)
    {
        return InList(sym, {
            "vector", "string", "wstring", "u16string", "string_view", "map", "unordered_map",
            "set", "unordered_set", "list", "deque", "queue", "stack", "shared_ptr", "unique_ptr",
            "weak_ptr", "make_shared", "make_unique", "function", "optional", "variant", "any",
            "stringstream", "ostringstream", "istringstream", "cout", "cerr", "clog", "cin",
            "endl", "filesystem", "regex" });
    }

    bool IsSyncStdSymbol(std::string_view sym)
    {
        return InList(sym, {
            "thread", "mutex", "recursive_mutex", "shared_mutex",
            "unique_lock", "lock_guard", "condition_variable" });
    }

    bool IsHeapAllowlisted(std::string_view lowerRel)
    {
        return InList(lowerRel, {
            "loopui/platform/image/codec.cpp",
            "loopui/platform/resources/macos/macos_resources.mm",
            "loopui/renderer/d3d11/d3d11_text.cpp",
            "loopui/renderer/metal/metal_text.mm" });
    }

    bool IsBannerAllowlisted(std::string_view lowerRel)
    {
        return InList(lowerRel, {
            "loopui/core/types/arena.h",
            "loopui/core/types/arena.cpp",
            "loopui/core/types/spool.h" });
    }

    bool IsCAllocFunc(std::string_view name)
    {
        return InList(name, { "malloc", "calloc", "realloc", "free", "strdup", "_strdup", "wcsdup" });
    }

    bool IsFailBypassFunc(std::string_view name)
    {
        return InList(name, { "assert", "abort", "exit", "_exit", "quick_exit", "terminate", "__debugbreak", "__builtin_trap" });
    }

    bool IsDebugPrintFunc(std::string_view name)
    {
        return InList(name, { "printf", "fprintf", "vprintf", "puts", "OutputDebugString", "OutputDebugStringA", "OutputDebugStringW", "NSLog" });
    }

    bool ReadFileBytes(const fs::path& path, std::string& buffer)
    {
        buffer.clear();
#ifdef _WIN32
        FILE* f = _wfopen(path.c_str(), L"rb");
#else
        FILE* f = std::fopen(path.c_str(), "rb");
#endif
        if (!f) return false;
        std::fseek(f, 0, SEEK_END);
        long sz = std::ftell(f);
        if (sz < 0)
        {
            std::fclose(f);
            return false;
        }
        std::fseek(f, 0, SEEK_SET);
        buffer.resize((size_t)sz);
        if (sz > 0)
        {
            size_t got = std::fread(buffer.data(), 1, (size_t)sz, f);
            buffer.resize(got);
        }
        std::fclose(f);
        return true;
    }

    bool ParseInclude(std::string_view line, std::string_view& outPath, bool& outAngled)
    {
        size_t i = 0;
        while (i < line.size() && IsSpace((unsigned char)line[i])) ++i;
        if (i >= line.size() || line[i] != '#') return false;
        ++i;
        while (i < line.size() && IsSpace((unsigned char)line[i])) ++i;
        if (line.substr(i).starts_with("include")) i += 7;
        else if (line.substr(i).starts_with("import")) i += 6;
        else return false;
        if (i < line.size() && IsIdentChar((unsigned char)line[i])) return false;
        while (i < line.size() && IsSpace((unsigned char)line[i])) ++i;
        if (i >= line.size() || (line[i] != '<' && line[i] != '"')) return false;
        char close = (line[i] == '<') ? '>' : '"';
        outAngled = (line[i] == '<');
        ++i;
        size_t start = i;
        while (i < line.size() && line[i] != close) ++i;
        if (i >= line.size()) return false;
        outPath = line.substr(start, i - start);
        return true;
    }

    bool IsIfZeroDirective(std::string_view codeLine)
    {
        size_t i = 0;
        while (i < codeLine.size() && IsSpace((unsigned char)codeLine[i])) ++i;
        if (i >= codeLine.size() || codeLine[i] != '#') return false;
        ++i;
        while (i < codeLine.size() && IsSpace((unsigned char)codeLine[i])) ++i;
        if (!codeLine.substr(i).starts_with("if")) return false;
        i += 2;
        if (i >= codeLine.size() || !IsSpace((unsigned char)codeLine[i])) return false;
        while (i < codeLine.size() && IsSpace((unsigned char)codeLine[i])) ++i;
        if (i >= codeLine.size() || codeLine[i] != '0') return false;
        ++i;
        while (i < codeLine.size() && IsSpace((unsigned char)codeLine[i])) ++i;
        return i == codeLine.size();
    }

    bool HasDecorativeBanner(std::string_view lineComment)
    {
        size_t i = 0;
        while (i < lineComment.size() && IsSpace((unsigned char)lineComment[i])) ++i;
        if (i + 4 > lineComment.size()) return false;
        char ch = lineComment[i];
        return (ch == '=' || ch == '-' || ch == '*' || ch == '#' || ch == '~')
            && lineComment[i + 1] == ch && lineComment[i + 2] == ch && lineComment[i + 3] == ch;
    }

    bool HasDecorativeEmoji(std::string_view rawLine)
    {
        const unsigned char* p = (const unsigned char*)rawLine.data();
        size_t i = 0;
        while (i < rawLine.size() && p[i] < 0x80) ++i;
        if (i == rawLine.size()) return false;

        for (std::string_view e : {
            "\xE2\x9C\x85", "\xE2\x9D\x8C", "\xE2\x9A\xA0\xEF\xB8\x8F", "\xF0\x9F\x9A\x80",
            "\xF0\x9F\x94\xA5", "\xF0\x9F\x92\xA1", "\xF0\x9F\x93\x9D", "\xF0\x9F\x94\xA7",
            "\xE2\x9C\xA8", "\xF0\x9F\x91\x89" })
        {
            if (Contains(rawLine, e)) return true;
        }
        return false;
    }

    bool HasStubMarker(std::string_view rawLine)
    {
        for (std::string_view w : { "TODO", "FIXME", "HACK", "XXX", "PLACEHOLDER", "NotImplemented" })
        {
            size_t pos = 0;
            while ((pos = rawLine.find(w, pos)) != std::string_view::npos)
            {
                bool leftOk = (pos == 0) || !IsIdentChar((unsigned char)rawLine[pos - 1]);
                size_t end = pos + w.size();
                bool rightOk = (end == rawLine.size()) || !IsIdentChar((unsigned char)rawLine[end]);
                if (leftOk && rightOk) return true;
                pos += w.size();
            }
        }

        size_t pos = 0;
        while ((pos = rawLine.find('"', pos)) != std::string_view::npos)
        {
            size_t i = pos + 1;
            if (i + 3 <= rawLine.size()
                && (rawLine[i] == 'n' || rawLine[i] == 'N')
                && rawLine[i + 1] == 'o' && rawLine[i + 2] == 't')
            {
                i += 3;
                size_t sp = i;
                while (i < rawLine.size() && IsSpace((unsigned char)rawLine[i])) ++i;
                if (i > sp && i + 11 <= rawLine.size()
                    && (rawLine[i] == 'i' || rawLine[i] == 'I')
                    && rawLine.substr(i + 1, 10) == "mplemented")
                {
                    return true;
                }
            }
            ++pos;
        }
        return false;
    }

    bool HasUsingNamespaceStd(std::string_view codeLine)
    {
        size_t pos = 0;
        while ((pos = codeLine.find("using", pos)) != std::string_view::npos)
        {
            bool leftOk = (pos == 0) || !IsIdentChar((unsigned char)codeLine[pos - 1]);
            size_t i = pos + 5;
            if (leftOk && i < codeLine.size() && IsSpace((unsigned char)codeLine[i]))
            {
                while (i < codeLine.size() && IsSpace((unsigned char)codeLine[i])) ++i;
                if (codeLine.substr(i).starts_with("namespace"))
                {
                    i += 9;
                    if (i < codeLine.size() && IsSpace((unsigned char)codeLine[i]))
                    {
                        while (i < codeLine.size() && IsSpace((unsigned char)codeLine[i])) ++i;
                        if (codeLine.substr(i).starts_with("std"))
                        {
                            size_t end = i + 3;
                            if (end == codeLine.size() || !IsIdentChar((unsigned char)codeLine[end]))
                                return true;
                        }
                    }
                }
            }
            pos += 5;
        }
        return false;
    }

    bool HasFromCStrLiteral(std::string_view codeWithStrings)
    {
        size_t pos = 0;
        while ((pos = codeWithStrings.find("SString_FromCStr", pos)) != std::string_view::npos)
        {
            bool leftOk = (pos == 0) || !IsIdentChar((unsigned char)codeWithStrings[pos - 1]);
            size_t i = pos + 16;
            if (leftOk)
            {
                while (i < codeWithStrings.size() && IsSpace((unsigned char)codeWithStrings[i])) ++i;
                if (i < codeWithStrings.size() && codeWithStrings[i] == '(')
                {
                    ++i;
                    int depth = 1;
                    while (i < codeWithStrings.size() && depth > 0)
                    {
                        char c = codeWithStrings[i];
                        if (c == '(') ++depth;
                        else if (c == ')') --depth;
                        else if (c == ',' && depth == 1)
                        {
                            ++i;
                            while (i < codeWithStrings.size() && IsSpace((unsigned char)codeWithStrings[i])) ++i;
                            if (codeWithStrings.substr(i).starts_with("LOOPUI_S")) i += 8;
                            else if (i < codeWithStrings.size() && codeWithStrings[i] == 'S') i += 1;
                            else break;
                            while (i < codeWithStrings.size() && IsSpace((unsigned char)codeWithStrings[i])) ++i;
                            if (i < codeWithStrings.size() && codeWithStrings[i] == '(')
                            {
                                ++i;
                                while (i < codeWithStrings.size() && IsSpace((unsigned char)codeWithStrings[i])) ++i;
                                if (i < codeWithStrings.size() && codeWithStrings[i] == '"') return true;
                            }
                            break;
                        }
                        ++i;
                    }
                }
            }
            pos += 16;
        }
        return false;
    }

    bool IsUnqualifiedOrGlobalCall(std::string_view s, size_t start, bool allowStdPrefix)
    {
        if (start == 0) return true;
        char prev = s[start - 1];
        if (prev == '.' || prev == '>') return false;
        if (prev == ':')
        {
            if (start >= 2 && s[start - 2] == ':')
            {
                if (start == 2) return true;
                char before = s[start - 3];
                if (!IsIdentChar((unsigned char)before)) return true;
                if (allowStdPrefix && start >= 5 && s.substr(start - 5, 3) == "std"
                    && (start == 5 || !IsIdentChar((unsigned char)s[start - 6])))
                {
                    return true;
                }
                return false;
            }
            return false;
        }
        return !IsIdentChar((unsigned char)prev);
    }

    void StripLine(
        std::string_view raw,
        bool& inBlockComment,
        bool& inRawString,
        std::string& rawStringEnd,
        std::string& codeBuf,
        std::string& codeWithStrBuf,
        std::string_view& outCode,
        std::string_view& outCodeWithStr,
        std::string_view& outLineComment)
    {
        const size_t n = raw.size();
        const char* data = raw.data();
        outLineComment = {};

        if (!inBlockComment && !inRawString)
        {
            bool needsStrip = false;
            for (size_t i = 0; i < n; ++i)
            {
                char c = data[i];
                if (c == '/' || c == '"' || c == '\'')
                {
                    needsStrip = true;
                    break;
                }
            }
            if (!needsStrip)
            {
                outCode = raw;
                outCodeWithStr = raw;
                return;
            }
        }

        codeBuf.clear();
        codeWithStrBuf.clear();

        size_t i = 0;
        while (i < n)
        {
            if (inBlockComment)
            {
                size_t end = raw.find("*/", i);
                if (end == std::string_view::npos) break;
                codeBuf.push_back(' ');
                codeWithStrBuf.push_back(' ');
                i = end + 2;
                inBlockComment = false;
                continue;
            }

            if (inRawString)
            {
                size_t end = raw.find(rawStringEnd, i);
                if (end == std::string_view::npos) break;
                codeBuf.push_back(' ');
                codeWithStrBuf.push_back(' ');
                i = end + rawStringEnd.size();
                inRawString = false;
                continue;
            }

            char c = data[i];

            if (c == '/' && i + 1 < n)
            {
                if (data[i + 1] == '/')
                {
                    outLineComment = raw.substr(i + 2);
                    break;
                }
                if (data[i + 1] == '*')
                {
                    inBlockComment = true;
                    i += 2;
                    continue;
                }
            }

            if (c == 'R' && i + 1 < n && data[i + 1] == '"'
                && (i == 0 || !IsIdentChar((unsigned char)data[i - 1])
                    || data[i - 1] == 'L' || data[i - 1] == 'u' || data[i - 1] == 'U' || data[i - 1] == '8'))
            {
                size_t paren = raw.find('(', i + 2);
                if (paren != std::string_view::npos && paren - (i + 2) <= 16)
                {
                    std::string_view delim = raw.substr(i + 2, paren - (i + 2));
                    bool validDelim = true;
                    for (char dc : delim)
                    {
                        if (dc == ' ' || dc == '\t' || dc == '\\' || dc == '(' || dc == ')')
                        {
                            validDelim = false;
                            break;
                        }
                    }
                    if (validDelim)
                    {
                        rawStringEnd.clear();
                        rawStringEnd.push_back(')');
                        rawStringEnd.append(delim);
                        rawStringEnd.push_back('"');
                        codeBuf.push_back('"');
                        codeBuf.push_back('"');
                        codeWithStrBuf.push_back(' ');
                        i = paren + 1;
                        inRawString = true;
                        continue;
                    }
                }
            }

            if (c == '\'' && i > 0 && std::isxdigit((unsigned char)data[i - 1])
                && !(i >= 2 && data[i - 1] == '8' && data[i - 2] == 'u'
                    && (i == 2 || !IsIdentChar((unsigned char)data[i - 3]))))
            {
                codeBuf.push_back(c);
                codeWithStrBuf.push_back(c);
                ++i;
                continue;
            }

            if (c == '"' || c == '\'')
            {
                char quote = c;
                size_t start = i;
                ++i;
                while (i < n)
                {
                    if (data[i] == '\\' && i + 1 < n)
                    {
                        i += 2;
                        continue;
                    }
                    if (data[i] == quote)
                    {
                        ++i;
                        break;
                    }
                    ++i;
                }
                codeWithStrBuf.append(data + start, i - start);
                codeBuf.push_back(quote);
                codeBuf.push_back(quote);
                continue;
            }

            size_t runStart = i;
            ++i;
            while (i < n)
            {
                char ch = data[i];
                if (ch == '/' || ch == '"' || ch == '\'' || ch == 'R') break;
                ++i;
            }
            codeBuf.append(data + runStart, i - runStart);
            codeWithStrBuf.append(data + runStart, i - runStart);
        }

        outCode = codeBuf;
        outCodeWithStr = codeWithStrBuf;
    }

    void CheckFrameworkCodeTokens(
        const FileContext& ctx,
        int lineNo,
        std::string_view rawLine,
        std::string_view code,
        bool hasInclude,
        std::string_view incPath,
        bool incAngled,
        bool reportedStl,
        std::vector<Violation>& violations)
    {
        bool reportedHeap = false;
        bool reportedWchar = false;
        bool reportedExcept = false;
        bool reportedFail = false;
        bool reportedPrint = false;
        bool reportedScale = false;

        auto report = [&](const char* ruleCode, const char* what, const char* why)
        {
            violations.push_back({ ctx.DisplayPath, lineNo, ruleCode, what, why, std::string(TrimAscii(rawLine)) });
        };

        static constexpr const char* kStlMsg =
            "use LoopUI primitives (SArray, SSparseSet, SString, SArena) instead of the C++ standard library";
        static constexpr const char* kSyncMsg =
            "use LoopUI synchronization primitives (core/types/synchronization.h) instead of std::thread/std::mutex";
        static constexpr const char* kHeapMsg =
            "allocate from SArena or SPool instead of malloc/free/new/delete";

        if (!reportedStl && hasInclude && incAngled)
        {
            if (IsBannedStlHeader(incPath))
            {
                reportedStl = true;
                report("LOOPUI010", "STL IN FRAMEWORK", kStlMsg);
            }
            else if (!ctx.IsTimeOrSyncCpp && incPath == "chrono")
            {
                reportedStl = true;
                report("LOOPUI010", "STL IN FRAMEWORK", "use LoopUI time primitives (core/time.h) instead of <chrono>");
            }
            else if (!ctx.IsSyncCpp && IsSyncStlHeader(incPath))
            {
                reportedStl = true;
                report("LOOPUI010", "STL IN FRAMEWORK", kSyncMsg);
            }
        }

        const size_t n = code.size();
        for (size_t i = 0; i < n; )
        {
            unsigned char ch = (unsigned char)code[i];
            if (!std::isalpha(ch) && ch != '_')
            {
                ++i;
                continue;
            }
            size_t start = i;
            ++i;
            while (i < n && IsIdentChar((unsigned char)code[i])) ++i;
            std::string_view tok = code.substr(start, i - start);

            if (!reportedStl && tok == "std" && i + 2 < n && code[i] == ':' && code[i + 1] == ':')
            {
                size_t symStart = i + 2;
                size_t symEnd = symStart;
                while (symEnd < n && IsIdentChar((unsigned char)code[symEnd])) ++symEnd;
                std::string_view sym = code.substr(symStart, symEnd - symStart);
                if (IsBannedStdSymbol(sym))
                {
                    reportedStl = true;
                    report("LOOPUI010", "STL IN FRAMEWORK", kStlMsg);
                }
                else if (!ctx.IsTimeOrSyncCpp && sym == "chrono")
                {
                    reportedStl = true;
                    report("LOOPUI010", "STL IN FRAMEWORK", "use LoopUI time primitives (core/time.h) instead of std::chrono");
                }
                else if (!ctx.IsSyncCpp && IsSyncStdSymbol(sym))
                {
                    reportedStl = true;
                    report("LOOPUI010", "STL IN FRAMEWORK", kSyncMsg);
                }
            }

            size_t next = i;
            while (next < n && IsSpace((unsigned char)code[next])) ++next;
            bool followedByParen = (next < n && code[next] == '(');

            if (!ctx.HeapAllowed && !reportedHeap)
            {
                if (followedByParen && IsCAllocFunc(tok) && IsUnqualifiedOrGlobalCall(code, start, false))
                {
                    reportedHeap = true;
                    report("LOOPUI011", "RAW HEAP ALLOCATION", kHeapMsg);
                }
                else if (tok == "delete" && IsUnqualifiedOrGlobalCall(code, start, false))
                {
                    size_t afterDel = next;
                    if (afterDel < n && code[afterDel] == '[')
                    {
                        ++afterDel;
                        while (afterDel < n && IsSpace((unsigned char)code[afterDel])) ++afterDel;
                        if (afterDel < n && code[afterDel] == ']')
                        {
                            ++afterDel;
                            while (afterDel < n && IsSpace((unsigned char)code[afterDel])) ++afterDel;
                        }
                    }
                    size_t back = start;
                    while (back > 0 && IsSpace((unsigned char)code[back - 1])) --back;
                    bool isExemptDelete = (back > 0 && code[back - 1] == '=')
                        || (back >= 8 && code.substr(back - 8, 8) == "operator"
                            && (back == 8 || !IsIdentChar((unsigned char)code[back - 9])));
                    if (!isExemptDelete && afterDel < n && code[afterDel] != ';' && code[afterDel] != ')')
                    {
                        reportedHeap = true;
                        report("LOOPUI011", "RAW HEAP ALLOCATION", kHeapMsg);
                    }
                }
                else if (tok == "new" && IsUnqualifiedOrGlobalCall(code, start, false))
                {
                    bool isHeapNew = false;
                    if (next < n && next > i && (std::isalpha((unsigned char)code[next]) || code[next] == '_'
                        || (next + 1 < n && code[next] == ':' && code[next + 1] == ':')))
                    {
                        isHeapNew = true;
                    }
                    else if (followedByParen)
                    {
                        size_t inner = next + 1;
                        while (inner < n && IsSpace((unsigned char)code[inner])) ++inner;
                        if (code.substr(inner).starts_with("std::nothrow"))
                        {
                            size_t after = inner + 12;
                            while (after < n && IsSpace((unsigned char)code[after])) ++after;
                            if (after < n && code[after] == ')') isHeapNew = true;
                        }
                    }
                    if (isHeapNew)
                    {
                        reportedHeap = true;
                        report("LOOPUI011", "RAW HEAP ALLOCATION", kHeapMsg);
                    }
                }
            }

            if (!ctx.IsWinBackend && !reportedWchar)
            {
                if (tok == "wchar_t" || (tok == "L" && i < n && (code[i] == '"' || code[i] == '\'')))
                {
                    reportedWchar = true;
                    report("LOOPUI012", "WIDE CHAR IN PORTABLE CODE",
                        "use SChar and S(\"...\") instead of wchar_t or L\"...\" outside Windows backends");
                }
            }

            if (!reportedExcept && (tok == "try" || tok == "catch" || tok == "throw"))
            {
                if (start == 0 || code[start - 1] != '@')
                {
                    reportedExcept = true;
                    report("LOOPUI013", "CPP EXCEPTIONS",
                        "LoopUI Release builds disable C++ exceptions (/EHs-c-); return status values or use S_FAIL_IF");
                }
            }

            if (!ctx.IsCrashDir && !reportedFail && followedByParen
                && IsFailBypassFunc(tok) && IsUnqualifiedOrGlobalCall(code, start, true))
            {
                reportedFail = true;
                report("LOOPUI020", "FAILURE BYPASS", "use S_FAIL_IF or S_FAIL instead of assert/abort/exit/trap");
            }

            if (!ctx.IsLoggingDir && !reportedPrint && followedByParen
                && IsDebugPrintFunc(tok) && IsUnqualifiedOrGlobalCall(code, start, false))
            {
                reportedPrint = true;
                report("LOOPUI021", "STRAY DEBUG OUTPUT", "use Log::Info/Warn/Error instead of printf/OutputDebugString/NSLog");
            }

            if (ctx.IsComponent && !reportedScale && tok == "GetScale")
            {
                reportedScale = true;
                report("LOOPUI022", "MANUAL SCALING", "convert with UI::ToPhysical or UI::ToLogical so every size rounds the same way");
            }
        }
    }

    void CheckDirectoryRules(const fs::path& loopuiDir, std::vector<Violation>& violations)
    {
        std::error_code ec;

        fs::path coreDir = loopuiDir / "core";
        if (fs::is_directory(coreDir, ec))
        {
            for (fs::recursive_directory_iterator it(coreDir, ec), end; it != end && !ec; it.increment(ec))
            {
                if (!it->is_directory(ec)) continue;
                std::string name = ToLowerAscii(it->path().filename().generic_string());
                std::string rel = ToLowerAscii(fs::relative(it->path(), coreDir, ec).generic_string());
                if (IsBackendDirName(name) && rel != "memory/win32" && rel != "memory/macos")
                {
                    violations.push_back({
                        it->path().generic_string(), 1, "LOOPUI001", "LAYERING VIOLATION",
                        "core/ must contain no platform backend. Promote the capability to its own subsystem, or make it portable",
                        "directory '" + name + "'"
                    });
                }
            }
        }

        fs::path platformDir = loopuiDir / "platform";
        if (fs::is_directory(platformDir, ec))
        {
            for (fs::directory_iterator it(platformDir, ec), end; it != end && !ec; it.increment(ec))
            {
                std::string name = it->path().filename().generic_string();
                std::string lowerName = ToLowerAscii(name);
                if (!it->is_directory(ec) || IsBackendDirName(lowerName))
                {
                    violations.push_back({
                        it->path().generic_string(), 1, "LOOPUI001", "LAYERING VIOLATION",
                        "platform/ must contain only capability directories",
                        name
                    });
                }
            }
        }
    }

    struct DiscoveredFile
    {
        fs::path Path;
        fs::file_time_type LastWriteTime = fs::file_time_type::min();
    };

    void CollectSources(const fs::path& dir, std::vector<DiscoveredFile>& out)
    {
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) return;
        for (fs::recursive_directory_iterator it(dir, ec), end; it != end && !ec; it.increment(ec))
        {
            if (!it->is_regular_file(ec)) continue;
            std::string lower = ToLowerAscii(it->path().filename().generic_string());
            if (IsSourceExtension(lower))
            {
                std::error_code timeEc;
                auto mtime = it->last_write_time(timeEc);
                out.push_back({ it->path(), timeEc ? fs::file_time_type::max() : mtime });
            }
        }
    }
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf(stderr, "Usage: loopui_check <repo-root> [--since <stamp-file>]\n");
        return 2;
    }

    fs::path repoRoot;
    fs::path sinceStamp;
    for (int i = 1; i < argc; ++i)
    {
        std::string_view arg = argv[i];
        if (arg == "--since" && i + 1 < argc)
        {
            sinceStamp = fs::path(argv[++i]);
        }
        else if (repoRoot.empty())
        {
            repoRoot = fs::path(argv[i]);
        }
        else
        {
            std::fprintf(stderr, "loopui_check: unexpected argument '%.*s'\n", (int)arg.size(), arg.data());
            return 2;
        }
    }

    std::error_code ec;
    repoRoot = fs::weakly_canonical(repoRoot, ec);
    fs::path loopuiDir = repoRoot / "loopui";
    if (!fs::is_directory(loopuiDir, ec))
    {
        std::fprintf(stderr, "loopui_check: cannot find %s\n", loopuiDir.generic_string().c_str());
        return 2;
    }

    bool incremental = false;
    fs::file_time_type sinceTime = fs::file_time_type::min();
    if (!sinceStamp.empty())
    {
        std::error_code stampEc;
        if (fs::is_regular_file(sinceStamp, stampEc))
        {
            auto stampMtime = fs::last_write_time(sinceStamp, stampEc);
            if (!stampEc)
            {
                std::error_code binEc;
                auto binMtime = fs::last_write_time(fs::path(argv[0]), binEc);
                if (!binEc && binMtime < stampMtime)
                {
                    incremental = true;
                    sinceTime = stampMtime;
                }
            }
        }
    }

    std::vector<Violation> violations;
    CheckDirectoryRules(loopuiDir, violations);

    std::vector<DiscoveredFile> files;
    files.reserve(512);
    CollectSources(loopuiDir, files);
    CollectSources(repoRoot / "harness", files);
    CollectSources(repoRoot / "examples", files);
    CollectSources(repoRoot / "tests", files);
    CollectSources(repoRoot / "templates" / "app" / "src", files);
    std::sort(files.begin(), files.end(),
        [](const DiscoveredFile& a, const DiscoveredFile& b) { return a.Path < b.Path; });

    int checkedFiles = 0;
    int portableChecked = 0;
    std::string content;
    std::string codeBuf;
    std::string codeWithStrBuf;
    std::string rawStringEnd;
    content.reserve(64 * 1024);
    codeBuf.reserve(1024);
    codeWithStrBuf.reserve(1024);

    std::string repoPrefix = repoRoot.generic_string();
    if (!repoPrefix.empty() && repoPrefix.back() != '/') repoPrefix.push_back('/');

    for (const DiscoveredFile& entry : files)
    {
        const fs::path& filePath = entry.Path;
        std::string displayPath = filePath.generic_string();
        std::string_view relView = displayPath.starts_with(repoPrefix)
            ? std::string_view(displayPath).substr(repoPrefix.size())
            : std::string_view(displayPath);
        std::string lowerRel = ToLowerAscii(relView);

        if ((lowerRel.starts_with("loopui/platform/") || lowerRel.starts_with("loopui/renderer/"))
            && !Contains(lowerRel, "/shaders/") && !Contains(lowerRel, "/generated/"))
        {
            std::string parentName = filePath.parent_path().filename().generic_string();
            std::string lowerParent = ToLowerAscii(parentName);
            if (IsBackendDirName(lowerParent))
            {
                std::string fileName = filePath.filename().generic_string();
                std::string lowerFile = ToLowerAscii(fileName);
                std::string prefix = lowerParent + "_";
                if (!lowerFile.starts_with(prefix))
                {
                    violations.push_back({
                        displayPath, 1, "LOOPUI040", "BACKEND NAMING",
                        "backend files in '" + parentName + "/' must start with '" + prefix + "'",
                        fileName
                    });
                }
            }
        }

        if (Contains(lowerRel, "/generated/")) continue;
        if (incremental && entry.LastWriteTime < sinceTime) continue;

        if (!ReadFileBytes(filePath, content)) continue;
        ++checkedFiles;

        FileContext ctx;
        ctx.DisplayPath = std::move(displayPath);
        ctx.InFramework = lowerRel.starts_with("loopui/");
        const Layer layer = LayerOf(lowerRel);
        ctx.IsPortableLayering = ctx.InFramework && !IsLayeringExemptBackend(lowerRel);
        ctx.IsHeader = IsHeaderExtension(lowerRel);
        ctx.IsWinBackend = IsWinBackendRel(lowerRel);
        ctx.IsSyncCpp = (lowerRel == "loopui/core/types/synchronization.cpp");
        ctx.IsTimeOrSyncCpp = ctx.IsSyncCpp || (lowerRel == "loopui/core/time.cpp");
        ctx.IsCrashDir = lowerRel.starts_with("loopui/platform/crash/") || lowerRel == "loopui/core/crash.cpp";
        ctx.IsLoggingDir = lowerRel.starts_with("loopui/platform/logging/");
        ctx.IsComponent = lowerRel.starts_with("loopui/ui/components/");
        ctx.IsEmojiExempt = (lowerRel == "loopui/core/emoji_internal.h") || lowerRel.starts_with("tests/");
        ctx.HeapAllowed = IsHeapAllowlisted(lowerRel);
        ctx.BannerAllowed = IsBannerAllowlisted(lowerRel);

        if (ctx.IsPortableLayering) ++portableChecked;

        bool inBlockComment = false;
        bool inRawString = false;
        int lineNo = 0;

        size_t pos = 0;
        const size_t len = content.size();
        while (pos < len)
        {
            size_t nl = content.find('\n', pos);
            std::string_view rawLine = (nl == std::string_view::npos)
                ? std::string_view(content).substr(pos)
                : std::string_view(content).substr(pos, nl - pos);
            if (!rawLine.empty() && rawLine.back() == '\r') rawLine.remove_suffix(1);
            ++lineNo;

            std::string_view code;
            std::string_view codeWithStr;
            std::string_view lineComment;
            StripLine(rawLine, inBlockComment, inRawString, rawStringEnd, codeBuf, codeWithStrBuf, code, codeWithStr, lineComment);

            std::string_view incPath;
            bool incAngled = false;
            const bool hasInclude = ctx.InFramework && ParseInclude(codeWithStr, incPath, incAngled);

            if (hasInclude)
            {
                std::string lowerInc = ToLowerAscii(incPath);
                std::replace(lowerInc.begin(), lowerInc.end(), '\\', '/');
                if (lowerInc.starts_with("."))
                    lowerInc = (fs::path(lowerRel).parent_path() / lowerInc).lexically_normal().generic_string();
                else if (lowerInc.starts_with("loopui/"))
                    lowerInc = fs::path(lowerInc).lexically_normal().generic_string();
                if (lowerInc == "loopui.h" || lowerInc.ends_with("/loopui.h"))
                {
                    violations.push_back({
                        ctx.DisplayPath, lineNo, "LOOPUI001", "LAYERING VIOLATION",
                        "framework code must not include the public umbrella header 'loopui/loopui.h'; include specific headers instead",
                        std::string(TrimAscii(rawLine))
                    });
                }
                else if (ForbiddenDependency(layer, LayerOf(lowerInc)))
                {
                    violations.push_back({
                        ctx.DisplayPath, lineNo, "LOOPUI001", "LAYERING VIOLATION",
                        "cannot include higher or sibling layer header '" + lowerInc + "'",
                        std::string(TrimAscii(rawLine))
                    });
                }
                else if (lowerRel != "loopui/entry.cpp" && (lowerInc == "entry_internal.h" || lowerInc.ends_with("/entry_internal.h")))
                {
                    violations.push_back({
                        ctx.DisplayPath, lineNo, "LOOPUI001", "LAYERING VIOLATION",
                        "framework layers must not depend on application startup",
                        std::string(TrimAscii(rawLine))
                    });
                }
                else if (ctx.IsPortableLayering)
                {
                    if (IsNativePlatformHeader(lowerInc))
                    {
                        violations.push_back({
                            ctx.DisplayPath, lineNo, "LOOPUI001", "LAYERING VIOLATION",
                            "portable code includes the platform header '" + std::string(incPath) + "'",
                            std::string(TrimAscii(rawLine))
                        });
                    }
                    else if (IsBackendInclude(lowerInc))
                    {
                        violations.push_back({
                            ctx.DisplayPath, lineNo, "LOOPUI001", "LAYERING VIOLATION",
                            "portable code includes a backend header from '" + std::string(incPath) + "'",
                            std::string(TrimAscii(rawLine))
                        });
                    }
                }
            }

            if (HasStubMarker(rawLine))
            {
                violations.push_back({ ctx.DisplayPath, lineNo, "LOOPUI030", "UNFINISHED STUB",
                    "remove TODO/FIXME/HACK/XXX/PLACEHOLDER or 'not implemented' stubs before committing",
                    std::string(TrimAscii(rawLine)) });
            }

            if (!ctx.BannerAllowed && HasDecorativeBanner(lineComment))
            {
                violations.push_back({ ctx.DisplayPath, lineNo, "LOOPUI031", "FORMATTING NOISE",
                    "avoid decorative ASCII divider banners in comments",
                    std::string(TrimAscii(rawLine)) });
            }

            if (!ctx.IsEmojiExempt && HasDecorativeEmoji(rawLine))
            {
                violations.push_back({ ctx.DisplayPath, lineNo, "LOOPUI031", "FORMATTING NOISE",
                    "avoid decorative emoji markers in source files",
                    std::string(TrimAscii(rawLine)) });
            }

            if (IsIfZeroDirective(code))
            {
                violations.push_back({ ctx.DisplayPath, lineNo, "LOOPUI032", "DEAD CODE",
                    "remove '#if 0' disabled code blocks instead of leaving dead code behind",
                    std::string(TrimAscii(rawLine)) });
            }

            bool reportedStl = false;
            if ((ctx.IsHeader || ctx.InFramework) && HasUsingNamespaceStd(code))
            {
                if (ctx.IsHeader)
                {
                    violations.push_back({ ctx.DisplayPath, lineNo, "LOOPUI032", "HEADER POLLUTION",
                        "do not write 'using namespace std' in headers",
                        std::string(TrimAscii(rawLine)) });
                }
                else
                {
                    violations.push_back({ ctx.DisplayPath, lineNo, "LOOPUI010", "STL IN FRAMEWORK",
                        "use LoopUI primitives (SArray, SSparseSet, SString, SArena) instead of the C++ standard library",
                        std::string(TrimAscii(rawLine)) });
                }
                reportedStl = true;
            }

            if (HasFromCStrLiteral(codeWithStr))
            {
                violations.push_back({ ctx.DisplayPath, lineNo, "LOOPUI041", "STRING LITERAL COPY",
                    "use SString_Literal(arena, S(\"...\")) instead of SString_FromCStr for string literals",
                    std::string(TrimAscii(rawLine)) });
            }

            if (ctx.InFramework)
            {
                CheckFrameworkCodeTokens(ctx, lineNo, rawLine, code, hasInclude, incPath, incAngled, reportedStl, violations);
            }

            if (nl == std::string_view::npos) break;
            pos = nl + 1;
        }
    }

    if (violations.empty())
    {
        std::printf("-- loopui_check: OK - %d source files clean (%d portable).\n", checkedFiles, portableChecked);
        return 0;
    }

    for (const Violation& v : violations)
    {
        std::printf("%s(%d): error %s: %s: %s. %s\n",
            v.Path.c_str(), v.Line, v.Code, v.What, v.Why.c_str(), v.Text.c_str());
    }
    std::fprintf(stderr, "loopui_check: found %zu violation(s).\n", violations.size());
    return 1;
}
