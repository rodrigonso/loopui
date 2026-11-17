#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include "loopui/core/time.h"

// Every command appends one JSON line to its session's activity log, sessions/NAME.log, which
// `loopui watch` follows so a person can see what an agent is doing.
namespace Harness::Cli
{
    namespace
    {
        // Past this size the log is started afresh.
        constexpr u64 c_maxActivityBytes = 4 << 20;
        constexpr u32 c_maxSummary = 240;

        // The command as a script line would spell it.
        const SChar* CommandText(const Platform::Arguments& arguments)
        {
            u32 capacity = 1;
            for (u32 i = 1; i < arguments.Count; ++i) capacity += SStr_Length(arguments.Values[i]) * 2 + 3;
            auto* text = (SChar*)SArena_Alloc(&g_arena, (size_t)capacity * sizeof(SChar), alignof(SChar));
            u32 length = 0;
            for (u32 i = 1; i < arguments.Count; ++i)
            {
                const SChar* argument = arguments.Values[i];
                bool quote = !argument[0];
                for (u32 j = 0; argument[j]; ++j)
                    if (argument[j] == u' ' || argument[j] == u'\t' || argument[j] == u'\n' || argument[j] == u'"' || argument[j] == u'\'')
                        quote = true;
                if (length) text[length++] = u' ';
                if (quote) text[length++] = u'"';
                for (u32 j = 0; argument[j]; ++j)
                {
                    const SChar c = argument[j];
                    if (quote && (c == u'"' || c == u'\\' || c == u'\n' || c == u'\t'))
                    {
                        text[length++] = u'\\';
                        text[length++] = c == u'\n' ? u'n' : c == u'\t' ? u't' : c;
                    }
                    else text[length++] = c;
                }
                if (quote) text[length++] = u'"';
            }
            text[length] = 0;
            return text;
        }

        // A value as compact JSON, cut short when it is long.
        Json::Value Summary(const Json::Value& value) { return Shorten(Json::Serialize(&g_arena, value, false), c_maxSummary); }

        // The process ID of the last watcher of a session, which may since have exited.
        u64 WatcherPid(const SChar* session)
        {
            SChar path[c_maxPath];
            byte* data = nullptr;
            u64 size = 0, pid = 0;
            if (!SessionFile(session, S(".watch"), path) || !FileSystem::ReadEntireFile(path, &g_arena, &data, &size, 64)) return 0;
            for (u64 i = 0; i < size && data[i] >= '0' && data[i] <= '9'; ++i) pid = pid * 10 + (data[i] - '0');
            return pid;
        }

        bool g_colors = false;
        bool g_watching = true;

        void Print(const char* text)
        {
            if (g_watching && !Platform::WriteOutput(text, (u32)strlen(text))) g_watching = false;
        }
        void Print(const SChar* text)
        {
            u32 length = 0;
            const char* bytes = Utf8(&g_arena, text, &length);
            if (g_watching && !Platform::WriteOutput(bytes, length)) g_watching = false;
        }
        void Color(const char* escape)
        {
            if (g_colors) Print(escape);
        }

        // Prints one activity entry for a person to read.
        void PrintEntry(const char* bytes, u32 length)
        {
            Json::Value entry;
            const auto* command = Protocol::Decode(&g_arena, bytes, length, &entry) ? Field(&entry, S("command")) : nullptr;
            if (!String(command)) return;
            const auto* exit = Field(&entry, S("exit"));
            const u32 code = exit ? Json::AsUInt(exit) : 0;
            const auto* error = Field(&entry, S("error"));
            const auto* detail = Field(&entry, String(error) ? S("details") : S("result"));
            Color("\x1b[2m");
            Print(StringField(&entry, S("time")));
            Color("\x1b[0m");
            Print("  ");
            Color(code ? "\x1b[31m" : "\x1b[32m");
            Print(code == 0 ? "ok   " : code == 1 ? "fail " : "error");
            Color("\x1b[0m");
            Print("  ");
            Print(Json::AsString(command));
            Print("\n");
            if (!String(error) && !String(detail)) return;
            Print("                 ");
            if (String(error))
            {
                Color("\x1b[31m");
                Print(Json::AsString(error));
                Color("\x1b[0m");
                if (String(detail)) Print(" ");
            }
            if (String(detail))
            {
                Color("\x1b[2m");
                Print(Json::AsString(detail));
                Color("\x1b[0m");
            }
            Print("\n");
        }

        void PrintEntries(const char* bytes, u32 length)
        {
            for (u32 start = 0; start < length && g_watching;)
            {
                u32 stop = start;
                while (stop < length && bytes[stop] != '\n') ++stop;
                PrintEntry(bytes + start, stop - start);
                start = stop + 1;
            }
        }

        // The length of the complete lines at the start of bytes.
        u32 CompleteLines(const char* bytes, u32 length)
        {
            while (length && bytes[length - 1] != '\n') --length;
            return length;
        }
    }

    // Appends the command that just ran, and how it went, to the session's activity log.
    void Record(const Platform::Arguments& arguments, const SChar* session)
    {
        SChar path[c_maxPath], time[16];
        if (!session || !SessionFile(session, S(".log"), path)) return;
        // A watcher notices the log shrink and starts again from its beginning.
        if (FileSystem::GetSize(path) > c_maxActivityBytes) FileSystem::RemoveFile(path);
        const auto now = Time::GetLocalDateTime();
        SStr_Format(time, S("%02u:%02u:%02u"), (u32)now.Hour, (u32)now.Minute, (u32)now.Second);
        auto entry = Object();
        Set(&entry, S("time"), Text(time));
        Set(&entry, S("command"), Text(CommandText(arguments)));
        Set(&entry, S("exit"), Json::MakeNumber(ExitCode()));
        if (g_error)
        {
            Set(&entry, S("error"), Text(g_error));
            if (!Json::IsNull(&g_details)) Set(&entry, S("details"), Summary(g_details));
        }
        else if (!Json::IsNull(&g_result)) Set(&entry, S("result"), Summary(g_result));
        u32 length = 0;
        const char* text = Protocol::Encode(&g_arena, entry, &length);
        Platform::AppendFile(path, text, length);
    }

    // Opens a console window that follows the session's activity, unless a watcher already does.
    void OpenConsole(const SChar* session)
    {
        if (!session || ProcessAlive(WatcherPid(session))) return;
        SChar self[c_maxPath];
        // The window starts with the entry just recorded: the command that opened it.
        const SChar* arguments[] = { self, S("watch"), S("--session"), session, S("--tail"), S("1") };
        if (Platform::ExecutablePath(self, c_maxPath) && Platform::OpenTerminal(arguments, 6)) return;
        if (Json::IsObject(&g_result)) Set(&g_result, S("console"), Json::MakeBool(false));
    }

    // Follows the session's activity log, printing each command as it runs, until the person stops it.
    int Watch(const Platform::Arguments& arguments)
    {
        constexpr u32 c_chunk = 1 << 20;
        Reset();
        i64 tail = 0;
        if (!Parse(arguments, Bit(OSession) | Bit(OTail), 0, 0)
            || !OptionInteger(OTail, 0, 10000, 10, &tail, S("--tail takes an entry count from 0 to 10000.")))
            return Usage();
        SChar log[c_maxPath], watcher[c_maxPath], pid[32];
        if (!SessionFile(g_session.Name, S(".log"), log) || !SessionFile(g_session.Name, S(".watch"), watcher))
        {
            FailTransport(S("session_failed"));
            return Emit(0);
        }
        // Tells start --console that the session already has a watcher.
        u32 pidLength = 0;
        SStr_Format(pid, S("%llu"), (unsigned long long)Platform::CurrentProcessID());
        const char* pidBytes = Utf8(&g_arena, pid, &pidLength);
        FileSystem::WriteEntireFileAtomic(watcher, pidBytes, pidLength);

        g_colors = Platform::EnableColors();
        if (g_colors)
        {
            SChar title[64];
            SStr_Format(title, S("\x1b]0;loopui watch: %s\x07"), g_session.Name);
            Print(title);
        }
        Color("\x1b[2m");
        Print("Following session '");
        Print(g_session.Name);
        Print("'. Each command run in it appears here. Close the window or press Ctrl+C to stop.\n");
        Color("\x1b[0m");

        // Begins with the last entries already logged.
        char* bytes = nullptr;
        u32 length = 0;
        u64 size = 0, offset = 0;
        if (Platform::ReadAt(log, 0, 0, &g_arena, &bytes, &length, &size))
        {
            const u64 start = size > c_chunk ? size - c_chunk : 0;
            if (Platform::ReadAt(log, start, c_chunk, &g_arena, &bytes, &length, &size))
            {
                const u32 end = CompleteLines(bytes, length);
                u32 first = end, seen = 0;
                while (first > 0 && !(bytes[first - 1] == '\n' && seen++ == (u32)tail)) --first;
                PrintEntries(bytes + first, end - first);
                offset = start + end;
            }
        }
        while (g_watching)
        {
            SArena_Reset(&g_arena);
            Platform::Pause(100);
            if (!Platform::ReadAt(log, offset, c_chunk, &g_arena, &bytes, &length, &size) || size < offset)
            {
                // The log is gone or was started afresh.
                offset = 0;
                continue;
            }
            const u32 end = CompleteLines(bytes, length);
            PrintEntries(bytes, end);
            offset += end;
        }
        return 0;
    }
}
