#include "loopui/pch.h"
#include "harness/cli/cli.h"

// run: commands from a file or standard input, one per line, over one connection to the app.
namespace Harness::Cli
{
    // Splits a script line into arguments after the program name.
    bool Tokenize(const SChar* line, u32 length, Platform::Arguments* arguments)
    {
        const SChar** words = nullptr;
        u32 count = 0;
        if (!Automation::Split(&g_scriptArena, line, length, &words, &count)) return false;
        auto** values = (const SChar**)SArena_Alloc(&g_scriptArena, ((size_t)count + 1) * sizeof(SChar*), alignof(SChar*));
        values[0] = S("loopui");
        for (u32 i = 0; i < count; ++i) values[i + 1] = words[i];
        arguments->Count = count + 1;
        arguments->Values = values;
        return true;
    }

    // Reads a script from a file, or with "-" from standard input, into g_scriptArena.
    bool ReadScript(const SChar* source, SChar** text, u32* length)
    {
        constexpr u32 c_maxScript = 1 << 20;
        char* bytes = nullptr;
        u32 size = 0;
        bool read = false;
        if (Is(source, S("-"))) read = Platform::ReadInput(&g_scriptArena, c_maxScript, &bytes, &size);
        else
        {
            SChar path[c_maxPath];
            byte* data = nullptr;
            u64 fileSize = 0;
            read = Platform::FullPath(source, path, c_maxPath)
                && FileSystem::ReadEntireFile(path, &g_scriptArena, &data, &fileSize, c_maxScript);
            bytes = (char*)data;
            size = (u32)fileSize;
        }
        if (!read) return false;
        if (size >= 3 && (u8)bytes[0] == 0xEF && (u8)bytes[1] == 0xBB && (u8)bytes[2] == 0xBF)
        {
            bytes += 3;
            size -= 3;
        }
        *text = (SChar*)SArena_Alloc(&g_scriptArena, ((size_t)size + 1) * sizeof(SChar), alignof(SChar));
        *length = SStr_FromUtf8(bytes, size, *text, size);
        (*text)[*length] = 0;
        return true;
    }

    bool ScriptLines::Next()
    {
        while (Cursor < Length)
        {
            u32 end = Cursor;
            while (end < Length && Chars[end] != u'\n') ++end;
            const u32 next = end + 1;
            ++Number;
            if (end > Cursor && Chars[end - 1] == u'\r') --end;
            u32 first = Cursor;
            while (first < end && (Chars[first] == u' ' || Chars[first] == u'\t')) ++first;
            Cursor = next;
            if (first == end || Chars[first] == u'#') continue;
            Chars[end] = 0;
            Line = Chars + first;
            LineLength = end - first;
            return true;
        }
        return false;
    }

    // Runs a script of commands, one per line, from a file or with "-" standard input, over one
    // connection to the app. Each line prints its own result. The script stops at the first
    // failure unless keepGoing, and returns the worst exit code.
    int RunLines(const SChar* source, bool keepGoing)
    {
        SArena_Reset(&g_scriptArena);
        ScriptLines lines;
        if (!ReadScript(source, &lines.Chars, &lines.Length))
        {
            Reset();
            Detail(S("script"), Text(source));
            FailTransport(S("script_unreadable"));
            return Emit(0);
        }
        int worst = 0;
        while (lines.Next())
        {
            Platform::Arguments line;
            int code = 0;
            if (Tokenize(lines.Line, lines.LineLength, &line)) code = Execute(line, lines.Number);
            else
            {
                Reset();
                Invalid(S("A quote is not closed."));
                code = Emit(lines.Number);
            }
            if (code > worst) worst = code;
            if (code && !keepGoing) break;
        }
        return worst;
    }

    int RunScript(const Platform::Arguments& arguments)
    {
        Reset();
        if (!Parse(arguments, Bit(OSession) | Bit(OKeepGoing), 1, 1)) return Usage();
        const int worst = RunLines(g_positionals[0], Has(OKeepGoing));
        Disconnect();
        return worst;
    }
}
