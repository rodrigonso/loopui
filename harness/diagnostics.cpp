#include "loopui/pch.h"
#include "harness/diagnostics.h"
#include "harness/common.h"
#include <ctype.h>
#include <string.h>

namespace Harness
{
    namespace
    {
        constexpr u32 c_maxRead = 4096;
        constexpr u32 c_maxNotes = 4;
        constexpr u32 c_maxDetail = 6;
        constexpr u32 c_maxText = 400;

        struct Slice
        {
            const char* Text = nullptr;
            u32 Length = 0;
        };

        Slice Part(Slice s, u32 from, u32 to) { return { s.Text + from, to - from }; }
        Slice From(Slice s, u32 from) { return Part(s, from, s.Length); }

        bool Equal(Slice a, Slice b) { return a.Length == b.Length && (!a.Length || !memcmp(a.Text, b.Text, a.Length)); }

        bool StartsWith(Slice s, const char* prefix)
        {
            const u32 length = (u32)strlen(prefix);
            return s.Length >= length && !memcmp(s.Text, prefix, length);
        }

        bool Blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }

        Slice Trim(Slice s)
        {
            while (s.Length && Blank(s.Text[0]))
            {
                ++s.Text;
                --s.Length;
            }
            while (s.Length && Blank(s.Text[s.Length - 1])) --s.Length;
            return s;
        }

        bool Number(Slice s, u32* value)
        {
            if (!s.Length || s.Length > 9) return false;
            u32 result = 0;
            for (u32 i = 0; i < s.Length; ++i)
            {
                if (s.Text[i] < '0' || s.Text[i] > '9') return false;
                result = result * 10 + (u32)(s.Text[i] - '0');
            }
            *value = result;
            return true;
        }

        u32 FindLast(Slice s, char c, u32 before)
        {
            for (u32 i = before; i-- > 0;)
                if (s.Text[i] == c) return i;
            return UINT32_MAX;
        }

        enum class Severity : u8
        {
            Error,
            Warning,
            Note,
        };

        struct Location
        {
            Slice File;
            u32 Line = 0;
            u32 Column = 0;
        };

        struct Note
        {
            Location At;
            Slice Message;
        };

        struct Diagnostic
        {
            Severity Kind = Severity::Error;
            Location At;
            Slice Tool;
            Slice Message;
            Slice Flag;
            Slice Code;
            Note Notes[c_maxNotes];
            u32 NoteCount = 0;
            Slice Detail[c_maxDetail];
            u32 DetailCount = 0;
        };

        // file(line,column), file(line), file:line:column or file:line. Anything else names a tool.
        bool ParseLocation(Slice text, Location* at)
        {
            text = Trim(text);
            if (text.Length && text.Text[text.Length - 1] == ')')
            {
                const u32 open = FindLast(text, '(', text.Length);
                if (open == UINT32_MAX || !open) return false;
                const Slice inside = Part(text, open + 1, text.Length - 1);
                const u32 comma = FindLast(inside, ',', inside.Length);
                const bool parsed = comma == UINT32_MAX ? Number(inside, &at->Line)
                                                        : Number(Part(inside, 0, comma), &at->Line) && Number(From(inside, comma + 1), &at->Column);
                if (!parsed) return false;
                at->File = Trim(Part(text, 0, open));
                return true;
            }
            u32 numbers[2] = {}, count = 0, end = text.Length;
            while (count < 2)
            {
                const u32 colon = FindLast(text, ':', end);
                if (colon == UINT32_MAX || !Number(Part(text, colon + 1, end), &numbers[count])) break;
                ++count;
                end = colon;
            }
            // A bare drive letter is not a file.
            if (!count || end <= 1) return false;
            at->File = Part(text, 0, end);
            at->Line = numbers[count - 1];
            at->Column = count == 2 ? numbers[0] : 0;
            return true;
        }

        struct Found
        {
            u32 LocationEnd = 0;
            Severity Kind = Severity::Error;
            Slice Code;
            u32 MessageStart = 0;
        };

        // ": error:", ": fatal error:", ": warning:" or ": note:", the first two with an optional
        // code, as MSVC writes ": error C2065:" and its linker ": error LNK2019:".
        bool FindSeverity(Slice line, Found* found)
        {
            struct Word
            {
                const char* Text;
                Severity Kind;
            };
            constexpr Word c_words[] = { { "fatal error", Severity::Error }, { "error", Severity::Error }, { "warning", Severity::Warning }, { "note", Severity::Note } };
            for (u32 p = 0; p + 2 < line.Length; ++p)
            {
                if (line.Text[p] != ':' || line.Text[p + 1] != ' ') continue;
                const Slice rest = From(line, p + 2);
                for (const Word& word : c_words)
                {
                    if (!StartsWith(rest, word.Text)) continue;
                    u32 at = p + 2 + (u32)strlen(word.Text);
                    Slice code;
                    if (at < line.Length && line.Text[at] == ' ')
                    {
                        u32 end = at + 1;
                        while (end < line.Length && (isalnum((unsigned char)line.Text[end]))) ++end;
                        if (end > at + 1 && end < line.Length && line.Text[end] == ':')
                        {
                            code = Part(line, at + 1, end);
                            at = end;
                        }
                    }
                    if (at >= line.Length || line.Text[at] != ':') break;
                    found->LocationEnd = p;
                    found->Kind = word.Kind;
                    found->Code = code;
                    found->MessageStart = at + 1;
                    return true;
                }
            }
            return false;
        }

        // clang and GCC end a warning with the flag that enables it: [-Wunused-variable].
        void SplitFlag(Diagnostic* diagnostic)
        {
            Slice& message = diagnostic->Message;
            if (!message.Length || message.Text[message.Length - 1] != ']') return;
            const u32 open = FindLast(message, '[', message.Length);
            if (open == UINT32_MAX || !StartsWith(From(message, open + 1), "-W")) return;
            diagnostic->Flag = Part(message, open + 1, message.Length - 1);
            message = Trim(Part(message, 0, open));
        }

        // A source excerpt clang prints under a diagnostic: "  263 | code" or "      |   ^".
        bool IsExcerpt(Slice line)
        {
            u32 i = 0;
            while (i < line.Length && line.Text[i] == ' ') ++i;
            while (i < line.Length && line.Text[i] >= '0' && line.Text[i] <= '9') ++i;
            while (i < line.Length && line.Text[i] == ' ') ++i;
            return i < line.Length && line.Text[i] == '|';
        }

        bool Same(const Diagnostic& a, const Diagnostic& b)
        {
            return a.Kind == b.Kind && a.At.Line == b.At.Line && a.At.Column == b.At.Column && Equal(a.At.File, b.At.File) && Equal(a.Message, b.Message)
                && Equal(a.Tool, b.Tool);
        }

        struct Writer
        {
            SArena* Arena;
            const SChar* Root;

            Json::Value Text(Slice s, bool path = false)
            {
                SChar* chars = (SChar*)SArena_Alloc(Arena, ((size_t)s.Length + 2) * sizeof(SChar), alignof(SChar));
                u32 length = SStr_FromUtf8(s.Text, s.Length, chars, s.Length + 1);
                if (length > c_maxText)
                {
                    length = SChar_IsHighSurrogate(chars[c_maxText - 1]) ? c_maxText - 1 : c_maxText;
                    chars[length++] = u'\u2026';
                }
                chars[length] = 0;
                if (!path) return Json::MakeString(Arena, chars);
                for (SChar* c = chars; *c; ++c)
                    if (*c == u'\\') *c = u'/';
                const SChar* rest = chars;
                Under(chars, Root, &rest);
                return Json::MakeString(Arena, rest);
            }

            void Put(Json::Value* object, const SChar* key, Slice s, bool path = false)
            {
                if (s.Length) Json::ObjectSet(Arena, object, key, Text(s, path));
            }

            void PutAt(Json::Value* object, const Location& at)
            {
                Put(object, S("file"), at.File, true);
                if (at.Line) Json::ObjectSet(Arena, object, S("line"), Json::MakeNumber(at.Line));
                if (at.Column) Json::ObjectSet(Arena, object, S("column"), Json::MakeNumber(at.Column));
            }

            Json::Value Object(const Diagnostic& d)
            {
                auto object = Json::MakeObject(Arena, 8);
                PutAt(&object, d.At);
                Put(&object, S("tool"), d.Tool);
                Put(&object, S("message"), d.Message);
                Put(&object, S("flag"), d.Flag);
                Put(&object, S("code"), d.Code);
                if (d.NoteCount)
                {
                    auto notes = Json::MakeArray(Arena, d.NoteCount);
                    for (u32 i = 0; i < d.NoteCount; ++i)
                    {
                        auto note = Json::MakeObject(Arena, 4);
                        PutAt(&note, d.Notes[i].At);
                        Put(&note, S("message"), d.Notes[i].Message);
                        Json::ArrayPush(Arena, &notes, note);
                    }
                    Json::ObjectSet(Arena, &object, S("notes"), notes);
                }
                if (d.DetailCount)
                {
                    auto detail = Json::MakeArray(Arena, d.DetailCount);
                    for (u32 i = 0; i < d.DetailCount; ++i) Json::ArrayPush(Arena, &detail, Text(d.Detail[i]));
                    Json::ObjectSet(Arena, &object, S("detail"), detail);
                }
                return object;
            }
        };

        // CMake Error at CMakeLists.txt:12 (add_executable):
        //   Cannot find source file:
        // with the message indented on the lines after it, up to a line that isn't.
        Slice CMakeMessage(SArena* arena, Slice output, u32* next)
        {
            char* text = (char*)SArena_Alloc(arena, c_maxText + 1, 1);
            u32 length = 0;
            u32 at = *next;
            while (at < output.Length)
            {
                u32 stop = at;
                while (stop < output.Length && output.Text[stop] != '\n') ++stop;
                const Slice raw = Part(output, at, stop);
                const Slice line = Trim(raw);
                if (line.Length && !Blank(raw.Text[0])) break;
                if (line.Length && length < c_maxText)
                {
                    if (length) text[length++] = ' ';
                    const u32 take = line.Length < c_maxText - length ? line.Length : c_maxText - length;
                    memcpy(text + length, line.Text, take);
                    length += take;
                }
                at = stop + 1;
            }
            *next = at;
            return { text, length };
        }
    }

    BuildDiagnostics ReadDiagnostics(SArena* arena, const char* bytes, u32 size, const SChar* root, u32 shown)
    {
        const Slice output = { bytes, size };
        auto* read = SArena_PushArray<Diagnostic>(arena, c_maxRead);
        u32 count = 0;
        Diagnostic* last = nullptr;
        bool detail = false;
        for (u32 start = 0; start < output.Length;)
        {
            u32 stop = start;
            while (stop < output.Length && output.Text[stop] != '\n') ++stop;
            Slice line = Part(output, start, stop);
            if (line.Length && line.Text[line.Length - 1] == '\r') --line.Length;
            u32 next = stop + 1;

            // Ninja prints the failed command after FAILED:; it holds nothing to read.
            if (StartsWith(line, "FAILED:"))
            {
                while (next < output.Length && output.Text[next] != '\n') ++next;
                ++next;
                last = nullptr;
                detail = false;
                start = next;
                continue;
            }
            // A linker error without a source line continues on lines such as ">>> referenced by f.cpp:12".
            if (detail && last && (StartsWith(line, ">>>") || (line.Length && Blank(line.Text[0]) && !IsExcerpt(line))))
            {
                const Slice item = Trim(line);
                if (item.Length && last->DetailCount < c_maxDetail) last->Detail[last->DetailCount++] = item;
                const char* c_referenced = ">>> referenced by ";
                if (!last->At.File.Length && StartsWith(item, c_referenced)) ParseLocation(From(item, (u32)strlen(c_referenced)), &last->At);
                start = next;
                continue;
            }
            detail = false;

            Diagnostic diagnostic;
            bool found = false;
            if (StartsWith(line, "CMake Error"))
            {
                const char* c_at = " at ";
                for (u32 i = 0; i + 4 <= line.Length; ++i)
                {
                    if (memcmp(line.Text + i, c_at, 4)) continue;
                    Slice where = From(line, i + 4);
                    const u32 paren = FindLast(where, '(', where.Length);
                    if (paren != UINT32_MAX) where = Part(where, 0, paren);
                    else if (where.Length && where.Text[where.Length - 1] == ':') --where.Length;
                    ParseLocation(where, &diagnostic.At);
                    break;
                }
                diagnostic.Tool = diagnostic.At.File.Length ? Slice{} : Slice{ "cmake", 5 };
                diagnostic.Message = CMakeMessage(arena, output, &next);
                found = true;
            }
            else
            {
                Found severity;
                if (FindSeverity(line, &severity))
                {
                    diagnostic.Kind = severity.Kind;
                    diagnostic.Code = severity.Code;
                    diagnostic.Message = Trim(From(line, severity.MessageStart));
                    const Slice where = Part(line, 0, severity.LocationEnd);
                    if (!ParseLocation(where, &diagnostic.At)) diagnostic.Tool = Trim(where);
                    found = true;
                }
            }
            start = next;
            if (!found) continue;

            if (diagnostic.Kind == Severity::Note)
            {
                if (last && last->NoteCount < c_maxNotes) last->Notes[last->NoteCount++] = { diagnostic.At, diagnostic.Message };
                continue;
            }
            // The compiler driver repeats the linker's failure, which the linker has already explained.
            if (StartsWith(diagnostic.Message, "linker command failed")) continue;
            SplitFlag(&diagnostic);
            if (count == c_maxRead) continue;
            read[count] = diagnostic;
            last = &read[count++];
            detail = !diagnostic.At.File.Length;
        }

        BuildDiagnostics result;
        result.Errors = Json::MakeArray(arena, shown);
        result.Warnings = Json::MakeArray(arena, shown);
        Writer writer = { arena, root };
        for (u32 i = 0; i < count; ++i)
        {
            bool repeated = false;
            for (u32 j = 0; j < i && !repeated; ++j) repeated = Same(read[i], read[j]);
            if (repeated) continue;
            const bool error = read[i].Kind == Severity::Error;
            Json::Value* list = error ? &result.Errors : &result.Warnings;
            u32* total = error ? &result.ErrorCount : &result.WarningCount;
            if (++*total <= shown) Json::ArrayPush(arena, list, writer.Object(read[i]));
        }
        return result;
    }
}
