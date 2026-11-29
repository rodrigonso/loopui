#define _CRT_SECURE_NO_WARNINGS

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    enum class Mode
    {
        All,
        Layering,
        Slop,
    };

    struct Violation
    {
        std::string Path;
        int Line = 1;
        const char* Code = "";
        const char* What = "";
        std::string Why;
        std::string Text;
    };

    bool IsIdentChar(unsigned char c)
    {
        return std::isalnum(c) != 0 || c == '_';
    }

    bool IsSpace(unsigned char c)
    {
        return c == ' ' || c == '\t';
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

    std::string NormalizeSlashes(const fs::path& p)
    {
        std::string s = p.generic_string();
        return s;
    }

    bool EndsWith(std::string_view s, std::string_view suffix)
    {
        return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
    }

    bool StartsWith(std::string_view s, std::string_view prefix)
    {
        return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
    }

    bool Contains(std::string_view s, std::string_view needle)
    {
        return s.find(needle) != std::string_view::npos;
    }

    bool IsSourceExtension(std::string_view lowerPath)
    {
        return EndsWith(lowerPath, ".c")
            || EndsWith(lowerPath, ".cc")
            || EndsWith(lowerPath, ".cpp")
            || EndsWith(lowerPath, ".h")
            || EndsWith(lowerPath, ".hpp")
            || EndsWith(lowerPath, ".m")
            || EndsWith(lowerPath, ".mm");
    }

    bool IsHeaderExtension(std::string_view lowerPath)
    {
        return EndsWith(lowerPath, ".h") || EndsWith(lowerPath, ".hpp");
    }

    bool IsBackendDirName(std::string_view lowerName)
    {
        static constexpr std::string_view kBackends[] = {
            "win32", "macos", "d3d11", "metal", "winhttp", "nsurlsession", "wic", "imageio"
        };
        for (std::string_view b : kBackends)
        {
            if (lowerName == b) return true;
        }
        return false;
    }

    bool IsBackendPath(std::string_view lowerRel)
    {
        return Contains(lowerRel, "/win32/")
            || Contains(lowerRel, "/macos/")
            || Contains(lowerRel, "/renderer/d3d11/")
            || Contains(lowerRel, "/renderer/metal/")
            || Contains(lowerRel, "/http/winhttp/")
            || Contains(lowerRel, "/http/nsurlsession/")
            || Contains(lowerRel, "/image/wic/")
            || Contains(lowerRel, "/image/imageio/");
    }

    bool IsWinBackendRel(std::string_view lowerRel)
    {
        return lowerRel == "loopui/win32.h"
            || (StartsWith(lowerRel, "loopui/platform/")
                && (Contains(lowerRel, "/win32/")
                    || Contains(lowerRel, "/d3d11/")
                    || Contains(lowerRel, "/winhttp/")
                    || Contains(lowerRel, "/wic/")));
    }

    bool IsLayeringExemptBackend(std::string_view lowerRel)
    {
        return IsBackendPath(lowerRel)
            || lowerRel == "loopui/layering_check.cpp"
            || lowerRel == "loopui/win32.h"
            || lowerRel == "loopui/macos.h"
            || lowerRel == "loopui/runtime/entry.cpp"
            || lowerRel == "loopui/core/compiler.h";
    }

    bool IsNativePlatformHeader(std::string_view lowerInc)
    {
        static constexpr std::string_view kExactHeaders[] = {
            "windows.h", "windowsx.h", "winhttp.h", "wincodec.h", "imm.h",
            "dwmapi.h", "d3dcompiler.h", "dcomp.h", "presentation.h", "intrin.h",
            "shellapi.h", "shlwapi.h", "combaseapi.h", "objbase.h"
        };
        for (std::string_view h : kExactHeaders)
        {
            if (lowerInc == h) return true;
        }

        if (EndsWith(lowerInc, ".h") && !Contains(lowerInc, "/"))
        {
            if (StartsWith(lowerInc, "d3d11")
                || StartsWith(lowerInc, "dxgi")
                || StartsWith(lowerInc, "dwrite")
                || StartsWith(lowerInc, "d2d1"))
            {
                return true;
            }
        }

        static constexpr std::string_view kFrameworkPrefixes[] = {
            "appkit/", "foundation/", "corefoundation/", "quartzcore/",
            "metal/", "coretext/", "coregraphics/", "imageio/",
            "os/", "objc/", "dispatch/"
        };
        for (std::string_view p : kFrameworkPrefixes)
        {
            if (StartsWith(lowerInc, p)) return true;
        }
        return false;
    }

    bool IsBackendInclude(std::string_view lowerInc)
    {
        return StartsWith(lowerInc, "win32/") || Contains(lowerInc, "/win32/")
            || StartsWith(lowerInc, "macos/") || Contains(lowerInc, "/macos/")
            || lowerInc == "win32.h" || EndsWith(lowerInc, "/win32.h")
            || lowerInc == "macos.h" || EndsWith(lowerInc, "/macos.h")
            || StartsWith(lowerInc, "renderer/d3d11/") || Contains(lowerInc, "/renderer/d3d11/")
            || StartsWith(lowerInc, "renderer/metal/") || Contains(lowerInc, "/renderer/metal/")
            || StartsWith(lowerInc, "http/winhttp/") || Contains(lowerInc, "/http/winhttp/")
            || StartsWith(lowerInc, "http/nsurlsession/") || Contains(lowerInc, "/http/nsurlsession/")
            || StartsWith(lowerInc, "image/wic/") || Contains(lowerInc, "/image/wic/")
            || StartsWith(lowerInc, "image/imageio/") || Contains(lowerInc, "/image/imageio/");
    }

    bool IsBannedStlHeader(std::string_view h)
    {
        static constexpr std::string_view kHeaders[] = {
            "vector", "string", "string_view", "map", "unordered_map", "set", "unordered_set",
            "list", "deque", "queue", "stack", "forward_list", "iostream", "fstream", "sstream",
            "iomanip", "memory", "functional", "filesystem", "regex", "optional", "variant",
            "any", "tuple", "format", "span"
        };
        for (std::string_view item : kHeaders)
        {
            if (h == item) return true;
        }
        return false;
    }

    bool IsSyncStlHeader(std::string_view h)
    {
        return h == "thread" || h == "mutex" || h == "condition_variable" || h == "shared_mutex";
    }

    bool IsBannedStdSymbol(std::string_view sym)
    {
        static constexpr std::string_view kSyms[] = {
            "vector", "string", "wstring", "u16string", "string_view", "map", "unordered_map",
            "set", "unordered_set", "list", "deque", "queue", "stack", "shared_ptr", "unique_ptr",
            "weak_ptr", "make_shared", "make_unique", "function", "optional", "variant", "any",
            "stringstream", "ostringstream", "istringstream", "cout", "cerr", "clog", "cin",
            "endl", "filesystem", "regex"
        };
        for (std::string_view item : kSyms)
        {
            if (sym == item) return true;
        }
        return false;
    }

    bool IsSyncStdSymbol(std::string_view sym)
    {
        static constexpr std::string_view kSyms[] = {
            "thread", "mutex", "recursive_mutex", "shared_mutex",
            "unique_lock", "lock_guard", "condition_variable"
        };
        for (std::string_view item : kSyms)
        {
            if (sym == item) return true;
        }
        return false;
    }

    bool IsHeapAllowlisted(std::string_view lowerRel)
    {
        return lowerRel == "loopui/platform/image/image_internal.cpp"
            || lowerRel == "loopui/platform/app_resources/macos/macos_app_resources.mm"
            || lowerRel == "loopui/platform/renderer/d3d11/d3d11_text.cpp"
            || lowerRel == "loopui/platform/renderer/metal/metal_text.mm";
    }

    bool IsBannerAllowlisted(std::string_view lowerRel)
    {
        return lowerRel == "loopui/core/types/arena.h"
            || lowerRel == "loopui/core/types/arena.cpp"
            || lowerRel == "loopui/core/types/spool.h";
    }

    bool IsCAllocFunc(std::string_view name)
    {
        return name == "malloc" || name == "calloc" || name == "realloc" || name == "free"
            || name == "strdup" || name == "_strdup" || name == "wcsdup";
    }

    bool IsFailBypassFunc(std::string_view name)
    {
        return name == "assert" || name == "abort" || name == "exit" || name == "_exit"
            || name == "quick_exit" || name == "terminate"
            || name == "__debugbreak" || name == "__builtin_trap";
    }

    bool IsDebugPrintFunc(std::string_view name)
    {
        return name == "printf" || name == "fprintf" || name == "vprintf" || name == "puts"
            || name == "OutputDebugString" || name == "OutputDebugStringA"
            || name == "OutputDebugStringW" || name == "NSLog";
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

    // Parses `# include <...>` or `# include "..."` from a code-only line.
    bool ParseInclude(std::string_view line, std::string_view& outPath, bool& outAngled)
    {
        size_t i = 0;
        while (i < line.size() && IsSpace((unsigned char)line[i])) ++i;
        if (i >= line.size() || line[i] != '#') return false;
        ++i;
        while (i < line.size() && IsSpace((unsigned char)line[i])) ++i;
        if (line.substr(i, 7) != "include") return false;
        i += 7;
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

    // Parses `# if 0` (exact integer 0 followed by whitespace or EOL).
    bool IsIfZeroDirective(std::string_view codeLine)
    {
        size_t i = 0;
        while (i < codeLine.size() && IsSpace((unsigned char)codeLine[i])) ++i;
        if (i >= codeLine.size() || codeLine[i] != '#') return false;
        ++i;
        while (i < codeLine.size() && IsSpace((unsigned char)codeLine[i])) ++i;
        if (codeLine.substr(i, 2) != "if") return false;
        i += 2;
        if (i >= codeLine.size() || !IsSpace((unsigned char)codeLine[i])) return false;
        while (i < codeLine.size() && IsSpace((unsigned char)codeLine[i])) ++i;
        if (i >= codeLine.size() || codeLine[i] != '0') return false;
        ++i;
        return i == codeLine.size() || IsSpace((unsigned char)codeLine[i]);
    }

    bool HasDecorativeBanner(std::string_view rawLine)
    {
        size_t pos = 0;
        while ((pos = rawLine.find("//", pos)) != std::string_view::npos)
        {
            size_t i = pos + 2;
            while (i < rawLine.size() && IsSpace((unsigned char)rawLine[i])) ++i;
            if (i + 4 <= rawLine.size())
            {
                char ch = rawLine[i];
                if ((ch == '=' || ch == '-' || ch == '*' || ch == '#' || ch == '~')
                    && rawLine[i + 1] == ch && rawLine[i + 2] == ch && rawLine[i + 3] == ch)
                {
                    return true;
                }
            }
            pos += 2;
        }
        return false;
    }

    bool HasDecorativeEmoji(std::string_view rawLine)
    {
        bool hasHighByte = false;
        const unsigned char* p = (const unsigned char*)rawLine.data();
        for (size_t i = 0, n = rawLine.size(); i < n; ++i)
        {
            if (p[i] >= 0x80)
            {
                hasHighByte = true;
                break;
            }
        }
        if (!hasHighByte) return false;

        // UTF-8 byte sequences for common LLM decorative markers:
        // U+2705, U+274C, U+26A0+FE0F, U+1F680, U+1F525, U+1F4A1, U+1F4DD, U+1F527, U+2728, U+1F449
        static constexpr std::string_view kEmojis[] = {
            "\xE2\x9C\x85",
            "\xE2\x9D\x8C",
            "\xE2\x9A\xA0\xEF\xB8\x8F",
            "\xF0\x9F\x9A\x80",
            "\xF0\x9F\x94\xA5",
            "\xF0\x9F\x92\xA1",
            "\xF0\x9F\x93\x9D",
            "\xF0\x9F\x94\xA7",
            "\xE2\x9C\xA8",
            "\xF0\x9F\x91\x89"
        };
        for (std::string_view e : kEmojis)
        {
            if (Contains(rawLine, e)) return true;
        }
        return false;
    }

    bool HasStubMarker(std::string_view rawLine)
    {
        static constexpr std::string_view kStubs[] = {
            "TODO", "FIXME", "HACK", "XXX", "PLACEHOLDER", "NotImplemented"
        };
        for (std::string_view w : kStubs)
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
                if (codeLine.substr(i, 9) == "namespace")
                {
                    i += 9;
                    if (i < codeLine.size() && IsSpace((unsigned char)codeLine[i]))
                    {
                        while (i < codeLine.size() && IsSpace((unsigned char)codeLine[i])) ++i;
                        if (codeLine.substr(i, 3) == "std")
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
                            if (StartsWith(codeWithStrings.substr(i), "LOOPUI_S")) i += 8;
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

    // Checks whether an identifier at [start, end) is preceded by member access (. ->) or qualified
    // by a non-global, non-std prefix.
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

    // Strips comments and string/char literals from a single source line while updating block-comment
    // and C++ raw-string state. `outCode` replaces string literals with empty quotes/spaces;
    // `outCodeWithStr` keeps regular string literals (for #include "...", L"...", SString_FromCStr)
    // while stripping comments and raw-string bodies.
    void StripLine(
        std::string_view raw,
        bool& inBlockComment,
        bool& inRawString,
        std::string& rawStringEnd,
        std::string& codeBuf,
        std::string& codeWithStrBuf,
        std::string_view& outCode,
        std::string_view& outCodeWithStr)
    {
        const size_t n = raw.size();
        const char* data = raw.data();

        // Fast zero-copy path for ordinary code lines with no quotes or comment starts.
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
                if (data[i + 1] == '/') break;
                if (data[i + 1] == '*')
                {
                    inBlockComment = true;
                    i += 2;
                    continue;
                }
            }

            // Raw string literal: R"delim(...)delim"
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
                        codeBuf.push_back(' ');
                        codeWithStrBuf.push_back(' ');
                        i = paren + 1;
                        inRawString = true;
                        continue;
                    }
                }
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

            // Copy run of ordinary characters in one chunk.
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
        const std::string& displayPath,
        int lineNo,
        std::string_view rawLine,
        std::string_view code,
        std::string_view codeWithStr,
        bool isSyncCpp,
        bool isTimeOrSyncCpp,
        bool heapAllowed,
        bool isWinBackend,
        bool isCrashDir,
        bool isLoggingDir,
        std::vector<Violation>& violations)
    {
        bool reportedStl = false;
        bool reportedHeap = false;
        bool reportedWchar = false;
        bool reportedExcept = false;
        bool reportedFail = false;
        bool reportedPrint = false;

        auto report = [&](const char* ruleCode, const char* what, const char* why)
        {
            violations.push_back({ displayPath, lineNo, ruleCode, what, why, std::string(TrimAscii(rawLine)) });
        };

        static constexpr const char* kStlMsg =
            "use LoopUI primitives (SArray, SSparseSet, SString, SArena) instead of the C++ standard library";
        static constexpr const char* kSyncMsg =
            "use LoopUI synchronization primitives (core/types/synchronization.h) instead of std::thread/std::mutex";
        static constexpr const char* kHeapMsg =
            "allocate from SArena or SPool instead of malloc/free/new/delete";

        // Check #include <...> for banned STL headers.
        std::string_view incPath;
        bool angled = false;
        if (ParseInclude(codeWithStr, incPath, angled) && angled)
        {
            if (IsBannedStlHeader(incPath))
            {
                reportedStl = true;
                report("LOOPUI010", "STL IN FRAMEWORK", kStlMsg);
            }
            else if (!isTimeOrSyncCpp && incPath == "chrono")
            {
                reportedStl = true;
                report("LOOPUI010", "STL IN FRAMEWORK", "use LoopUI time primitives (core/time.h) instead of <chrono>");
            }
            else if (!isSyncCpp && IsSyncStlHeader(incPath))
            {
                reportedStl = true;
                report("LOOPUI010", "STL IN FRAMEWORK", kSyncMsg);
            }
        }

        if (!reportedStl && HasUsingNamespaceStd(code))
        {
            reportedStl = true;
            report("LOOPUI010", "STL IN FRAMEWORK", kStlMsg);
        }

        // Scan identifier tokens in `code`.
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

            // Check std::<symbol>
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
                else if (!isSyncCpp && IsSyncStdSymbol(sym))
                {
                    reportedStl = true;
                    report("LOOPUI010", "STL IN FRAMEWORK", kSyncMsg);
                }
            }

            // Look ahead past optional whitespace.
            size_t next = i;
            while (next < n && IsSpace((unsigned char)code[next])) ++next;
            bool followedByParen = (next < n && code[next] == '(');

            // LOOPUI011: Raw heap allocation.
            if (!heapAllowed && !reportedHeap)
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
                    // Ignore `= delete;` and `operator delete`.
                    bool isDefaultedDelete = false;
                    size_t back = start;
                    while (back > 0 && IsSpace((unsigned char)code[back - 1])) --back;
                    if (back > 0 && code[back - 1] == '=') isDefaultedDelete = true;
                    if (!isDefaultedDelete && afterDel < n && code[afterDel] != ';' && code[afterDel] != ')')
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
                        if (StartsWith(code.substr(inner), "std::nothrow"))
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

            // LOOPUI012: wchar_t or L"..." in portable code.
            if (!isWinBackend && !reportedWchar)
            {
                if (tok == "wchar_t" || (tok == "L" && i < n && code[i] == '"'))
                {
                    reportedWchar = true;
                    report("LOOPUI012", "WIDE CHAR IN PORTABLE CODE",
                        "use SChar and S(\"...\") instead of wchar_t or L\"...\" outside Windows backends");
                }
            }

            // LOOPUI013: C++ exceptions (allow Objective-C @try/@catch/@throw).
            if (!reportedExcept && (tok == "try" || tok == "catch" || tok == "throw"))
            {
                if (start == 0 || code[start - 1] != '@')
                {
                    reportedExcept = true;
                    report("LOOPUI013", "CPP EXCEPTIONS",
                        "LoopUI Release builds disable C++ exceptions (/EHs-c-); return status values or use S_FAIL_IF");
                }
            }

            // LOOPUI020: Failure bypass.
            if (!isCrashDir && !reportedFail && followedByParen
                && IsFailBypassFunc(tok) && IsUnqualifiedOrGlobalCall(code, start, true))
            {
                reportedFail = true;
                report("LOOPUI020", "FAILURE BYPASS", "use S_FAIL_IF or S_FAIL instead of assert/abort/exit/trap");
            }

            // LOOPUI021: Stray debug output.
            if (!isLoggingDir && !reportedPrint && followedByParen
                && IsDebugPrintFunc(tok) && IsUnqualifiedOrGlobalCall(code, start, false))
            {
                reportedPrint = true;
                report("LOOPUI021", "STRAY DEBUG OUTPUT", "use Log::Info/Warn/Error instead of printf/OutputDebugString/NSLog");
            }
        }
    }

    void CheckDirectoryRules(
        const fs::path& loopuiDir,
        Mode mode,
        std::vector<Violation>& violations)
    {
        std::error_code ec;

        if (mode == Mode::All || mode == Mode::Layering)
        {
            // Foundations may not grow native implementation directories.
            fs::path coreDir = loopuiDir / "core";
            if (fs::is_directory(coreDir, ec))
            {
                for (fs::recursive_directory_iterator it(coreDir, ec), end; it != end && !ec; it.increment(ec))
                {
                    if (!it->is_directory(ec)) continue;
                    std::string name = ToLowerAscii(it->path().filename().generic_string());
                    if (IsBackendDirName(name))
                    {
                        violations.push_back({
                            NormalizeSlashes(it->path()), 1, "LOOPUI001", "LAYERING VIOLATION",
                            "core/ must contain no platform backend. Promote the capability to its own subsystem, or make it portable",
                            "directory '" + name + "'"
                        });
                    }
                }
            }

            // platform/ contains capability directories, never loose files or platform buckets.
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
                            NormalizeSlashes(it->path()), 1, "LOOPUI001", "LAYERING VIOLATION",
                            "platform/ must contain only capability directories",
                            name
                        });
                    }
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
        std::fprintf(stderr, "Usage: loopui_check <repo-root> [--mode all|layering|slop] [--since <stamp-file>]\n");
        return 2;
    }

    Mode mode = Mode::All;
    fs::path repoRoot;
    fs::path sinceStamp;
    for (int i = 1; i < argc; ++i)
    {
        std::string_view arg = argv[i];
        if (arg == "--mode" && i + 1 < argc)
        {
            std::string_view m = argv[++i];
            if (m == "all") mode = Mode::All;
            else if (m == "layering") mode = Mode::Layering;
            else if (m == "slop") mode = Mode::Slop;
            else
            {
                std::fprintf(stderr, "loopui_check: unknown mode '%.*s'\n", (int)m.size(), m.data());
                return 2;
            }
        }
        else if (arg == "--since" && i + 1 < argc)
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
        std::fprintf(stderr, "loopui_check: cannot find %s\n", NormalizeSlashes(loopuiDir).c_str());
        return 2;
    }

    // Incremental mode: when --since <stamp> exists and is newer than this binary, only scan files
    // modified at or after the stamp's timestamp.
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
                if (binEc || binMtime < stampMtime)
                {
                    incremental = true;
                    sinceTime = stampMtime;
                }
            }
        }
    }

    std::vector<Violation> violations;
    CheckDirectoryRules(loopuiDir, mode, violations);

    std::vector<DiscoveredFile> files;
    files.reserve(512);
    CollectSources(loopuiDir, files);
    if (mode == Mode::All || mode == Mode::Slop)
    {
        CollectSources(repoRoot / "harness", files);
        CollectSources(repoRoot / "examples", files);
        CollectSources(repoRoot / "tests", files);
        CollectSources(repoRoot / "templates" / "app" / "src", files);
    }
    std::sort(files.begin(), files.end(),
        [](const DiscoveredFile& a, const DiscoveredFile& b) { return a.Path < b.Path; });

    const bool runLayering = (mode == Mode::All || mode == Mode::Layering);
    const bool runSlop = (mode == Mode::All || mode == Mode::Slop);

    int checkedFiles = 0;
    int portableChecked = 0;
    std::string content;
    std::string codeBuf;
    std::string codeWithStrBuf;
    std::string rawStringEnd;
    content.reserve(64 * 1024);
    codeBuf.reserve(1024);
    codeWithStrBuf.reserve(1024);

    std::string repoPrefix = NormalizeSlashes(repoRoot);
    if (!repoPrefix.empty() && repoPrefix.back() != '/') repoPrefix.push_back('/');

    for (const DiscoveredFile& entry : files)
    {
        const fs::path& filePath = entry.Path;
        std::string displayPath = NormalizeSlashes(filePath);
        std::string_view relView = StartsWith(displayPath, repoPrefix)
            ? std::string_view(displayPath).substr(repoPrefix.size())
            : std::string_view(displayPath);
        std::string lowerRel = ToLowerAscii(relView);

        // Backend naming rule (LOOPUI040) is a cheap filename check — always run it.
        if (runSlop && StartsWith(lowerRel, "loopui/platform/")
            && !Contains(lowerRel, "/shaders/") && !Contains(lowerRel, "/generated/"))
        {
            std::string parentName = filePath.parent_path().filename().generic_string();
            std::string lowerParent = ToLowerAscii(parentName);
            if (IsBackendDirName(lowerParent))
            {
                std::string fileName = filePath.filename().generic_string();
                std::string lowerFile = ToLowerAscii(fileName);
                std::string prefix = lowerParent + "_";
                if (!StartsWith(lowerFile, prefix))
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

        const bool inFramework = StartsWith(lowerRel, "loopui/");
        const bool inPlatform = StartsWith(lowerRel, "loopui/platform/");
        const bool isPortableLayering = inFramework && !IsLayeringExemptBackend(lowerRel);
        if (runLayering && isPortableLayering) ++portableChecked;

        const bool isHeader = IsHeaderExtension(lowerRel);
        const bool isWinBackend = IsWinBackendRel(lowerRel);
        const bool isSyncCpp = (lowerRel == "loopui/core/types/synchronization.cpp");
        const bool isTimeOrSyncCpp = isSyncCpp || (lowerRel == "loopui/core/time.cpp");
        const bool isCrashDir = StartsWith(lowerRel, "loopui/platform/crash/");
        const bool isLoggingDir = StartsWith(lowerRel, "loopui/platform/logging/");
        const bool isEmojiExempt = (lowerRel == "loopui/core/emoji.h") || StartsWith(lowerRel, "tests/");
        const bool heapAllowed = IsHeapAllowlisted(lowerRel);
        const bool bannerAllowed = IsBannerAllowlisted(lowerRel);

        bool inBlockComment = false;
        bool inRawString = false;
        int lineNo = 0;

        size_t pos = 0;
        const size_t len = content.size();
        while (pos <= len)
        {
            if (pos == len && len > 0 && content[len - 1] == '\n') break;
            size_t nl = content.find('\n', pos);
            std::string_view rawLine = (nl == std::string::npos)
                ? std::string_view(content).substr(pos)
                : std::string_view(content).substr(pos, nl - pos);
            if (!rawLine.empty() && rawLine.back() == '\r') rawLine.remove_suffix(1);
            ++lineNo;

            std::string_view code;
            std::string_view codeWithStr;
            StripLine(rawLine, inBlockComment, inRawString, rawStringEnd, codeBuf, codeWithStrBuf, code, codeWithStr);

            // ---- Layering checks (LOOPUI001) ----
            if (runLayering && inFramework)
            {
                std::string_view incPath;
                bool angled = false;
                if (ParseInclude(codeWithStr, incPath, angled))
                {
                    std::string lowerInc = ToLowerAscii(incPath);
                    if (inPlatform && Contains(lowerInc, "loopui/ui/"))
                    {
                        violations.push_back({
                            displayPath, lineNo, "LOOPUI001", "LAYERING VIOLATION",
                            "platform/ includes a UI header. A capability is called by the UI layer, not the other way round",
                            std::string(TrimAscii(rawLine))
                        });
                    }
                    else if (isPortableLayering)
                    {
                        if (IsNativePlatformHeader(lowerInc))
                        {
                            violations.push_back({
                                displayPath, lineNo, "LOOPUI001", "LAYERING VIOLATION",
                                "portable code includes the platform header '" + std::string(incPath) + "'",
                                std::string(TrimAscii(rawLine))
                            });
                        }
                        else if (IsBackendInclude(lowerInc))
                        {
                            violations.push_back({
                                displayPath, lineNo, "LOOPUI001", "LAYERING VIOLATION",
                                "portable code includes a backend header from '" + std::string(incPath) + "'",
                                std::string(TrimAscii(rawLine))
                            });
                        }
                    }
                }
            }

            // ---- Slop checks (LOOPUI010 - LOOPUI041) ----
            if (runSlop)
            {
                if (HasStubMarker(rawLine))
                {
                    violations.push_back({ displayPath, lineNo, "LOOPUI030", "UNFINISHED STUB",
                        "remove TODO/FIXME/HACK/XXX/PLACEHOLDER or 'not implemented' stubs before committing",
                        std::string(TrimAscii(rawLine)) });
                }

                if (!bannerAllowed && HasDecorativeBanner(rawLine))
                {
                    violations.push_back({ displayPath, lineNo, "LOOPUI031", "FORMATTING NOISE",
                        "avoid decorative ASCII divider banners in comments",
                        std::string(TrimAscii(rawLine)) });
                }

                if (!isEmojiExempt && HasDecorativeEmoji(rawLine))
                {
                    violations.push_back({ displayPath, lineNo, "LOOPUI031", "FORMATTING NOISE",
                        "avoid decorative emoji markers in source files",
                        std::string(TrimAscii(rawLine)) });
                }

                if (IsIfZeroDirective(code))
                {
                    violations.push_back({ displayPath, lineNo, "LOOPUI032", "DEAD CODE",
                        "remove '#if 0' disabled code blocks instead of leaving dead code behind",
                        std::string(TrimAscii(rawLine)) });
                }

                if (isHeader && HasUsingNamespaceStd(code))
                {
                    violations.push_back({ displayPath, lineNo, "LOOPUI032", "HEADER POLLUTION",
                        "do not write 'using namespace std' in headers",
                        std::string(TrimAscii(rawLine)) });
                }

                if (HasFromCStrLiteral(codeWithStr))
                {
                    violations.push_back({ displayPath, lineNo, "LOOPUI041", "STRING LITERAL COPY",
                        "use SString_Literal(arena, S(\"...\")) instead of SString_FromCStr for string literals",
                        std::string(TrimAscii(rawLine)) });
                }

                if (inFramework)
                {
                    CheckFrameworkCodeTokens(
                        displayPath, lineNo, rawLine, code, codeWithStr,
                        isSyncCpp, isTimeOrSyncCpp, heapAllowed, isWinBackend,
                        isCrashDir, isLoggingDir, violations);
                }
            }

            if (nl == std::string::npos) break;
            pos = nl + 1;
        }
    }

    if (violations.empty())
    {
        if (mode == Mode::Layering)
        {
            std::printf("-- loopui_check: OK - %d portable files, no platform headers.\n", portableChecked);
        }
        else if (mode == Mode::Slop)
        {
            std::printf("-- loopui_check: OK - %d source files clean.\n", checkedFiles);
        }
        else
        {
            std::printf("-- loopui_check: OK - %d source files clean (%d portable).\n", checkedFiles, portableChecked);
        }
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
