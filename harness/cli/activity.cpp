#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include "loopui/core/time.h"

namespace Harness::Cli
{
    namespace
    {
        constexpr u64 c_maxActivityBytes = 4 << 20;
        constexpr u32 c_activityChunkBytes = 1u << 20;
        constexpr u32 c_maxSummary = 240;
        constexpr u32 c_maxDetail = 16384;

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

        Json::Value DetailJson(const Json::Value& value) { return Shorten(Json::Serialize(&g_arena, value, false), c_maxDetail); }

        u64 SessionPid(const SChar* session, const SChar* extension)
        {
            SChar path[c_maxPath];
            byte* data = nullptr;
            u64 size = 0, pid = 0;
            if (!SessionFile(session, extension, path) || !FileSystem::ReadEntireFile(path, &g_arena, &data, &size, 64)) return 0;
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
                const Json::Value compact = Shorten(Json::AsString(detail), c_maxSummary);
                Color("\x1b[2m");
                Print(Json::AsString(&compact));
                Color("\x1b[0m");
            }
            Print("\n");
        }

        void PrintLine(const char* bytes, u32 length, void*)
        {
            if (g_watching) PrintEntry(bytes, length);
        }

        u32 CompleteLines(const char* bytes, u32 length)
        {
            while (length && bytes[length - 1] != '\n') --length;
            return length;
        }

        void DispatchLines(const char* bytes, u32 length, void (*onLine)(const char* bytes, u32 length, void* user), void* user)
        {
            for (u32 start = 0; start < length;)
            {
                u32 stop = start;
                while (stop < length && bytes[stop] != '\n') ++stop;
                u32 trimmed = stop;
                if (trimmed > start && bytes[trimmed - 1] == '\r') --trimmed;
                onLine(bytes + start, trimmed - start, user);
                start = stop + 1;
            }
        }
    }

    void WriteSessionPid(const SChar* path)
    {
        SChar pid[32];
        u32 pidLength = 0;
        SStr_Format(pid, S("%llu"), (unsigned long long)Platform::CurrentProcessID());
        const char* pidBytes = Utf8(&g_arena, pid, &pidLength);
        FileSystem::WriteEntireFileAtomic(path, pidBytes, pidLength);
    }

    void ReadActivityTail(const SChar* path, u32 tailLines, SArena* arena, u64* offset,
        void (*onLine)(const char* bytes, u32 length, void* user), void* user)
    {
        char* bytes = nullptr;
        u32 length = 0;
        u64 size = 0;
        if (!Platform::ReadAt(path, 0, 0, arena, &bytes, &length, &size)) return;
        const u64 start = size > c_activityChunkBytes ? size - c_activityChunkBytes : 0;
        if (!Platform::ReadAt(path, start, c_activityChunkBytes, arena, &bytes, &length, &size)) return;
        const u32 end = CompleteLines(bytes, length);
        u32 first = end, seen = 0;
        while (first > 0 && !(bytes[first - 1] == '\n' && seen++ == tailLines)) --first;
        DispatchLines(bytes + first, end - first, onLine, user);
        *offset = start + end;
    }

    void PollActivityLog(const SChar* path, SArena* arena, u64* offset,
        void (*onLine)(const char* bytes, u32 length, void* user), void* user)
    {
        char* bytes = nullptr;
        u32 length = 0;
        u64 size = 0;
        if (!Platform::ReadAt(path, *offset, c_activityChunkBytes, arena, &bytes, &length, &size)) return;
        if (size < *offset)
        {
            *offset = 0;
            if (!Platform::ReadAt(path, 0, c_activityChunkBytes, arena, &bytes, &length, &size)) return;
        }
        const u32 end = CompleteLines(bytes, length);
        if (!end) return;
        DispatchLines(bytes, end, onLine, user);
        *offset += end;
    }

    void Record(const Platform::Arguments& arguments, const SChar* session)
    {
        SChar path[c_maxPath], time[16];
        if (!session || !SessionFile(session, S(".log"), path)) return;
        if (FileSystem::GetSize(path) > c_maxActivityBytes) FileSystem::RemoveFile(path);
        const auto now = Time::GetLocalDateTime();
        SStr_Format(time, S("%02u:%02u:%02u"), (u32)now.Hour, (u32)now.Minute, (u32)now.Second);
        auto entry = Object();
        Set(&entry, S("time"), Text(time));
        Set(&entry, S("command"), Text(CommandText(arguments)));
        Set(&entry, S("exit"), Json::MakeNumber(ExitCode()));
        if (g_frame) Set(&entry, S("frame"), Json::MakeNumber(g_frame));
        if (g_error)
        {
            Set(&entry, S("error"), Text(g_error));
            if (!Json::IsNull(&g_details)) Set(&entry, S("details"), DetailJson(g_details));
        }
        else if (!Json::IsNull(&g_result)) Set(&entry, S("result"), DetailJson(g_result));
        u32 length = 0;
        const char* text = Protocol::Encode(&g_arena, entry, &length);
        Platform::AppendFile(path, text, length);
    }

    void OpenConsole(const SChar* session)
    {
        if (!session || ProcessAlive(SessionPid(session, S(".watch")))) return;
        SChar self[c_maxPath];
        const SChar* arguments[] = { self, S("watch"), S("--session"), session, S("--tail"), S("1") };
        if (Platform::ExecutablePath(self, c_maxPath) && Platform::OpenTerminal(arguments, 6)) return;
        if (Json::IsObject(&g_result)) Set(&g_result, S("console"), Json::MakeBool(false));
    }

    void OpenView(const SChar* session)
    {
        if (!session || ProcessAlive(SessionPid(session, S(".view")))) return;
        SChar self[c_maxPath];
        const SChar* arguments[] = { self, S("view"), S("--session"), session };
        if (Platform::ExecutablePath(self, c_maxPath) && Platform::OpenDetached(arguments, 4)) return;
        if (Json::IsObject(&g_result)) Set(&g_result, S("view"), Json::MakeBool(false));
    }

    int Watch(const Platform::Arguments& arguments)
    {
        Reset();
        i64 tail = 0;
        if (!Parse(arguments, Bit(OSession) | Bit(OTail), 0, 0)
            || !OptionInteger(OTail, 0, 10000, 10, &tail, S("--tail takes an entry count from 0 to 10000.")))
            return Usage();
        SChar log[c_maxPath], watcher[c_maxPath];
        if (!SessionFile(g_session.Name, S(".log"), log) || !SessionFile(g_session.Name, S(".watch"), watcher))
        {
            FailTransport(S("session_failed"));
            return Emit(0);
        }
        WriteSessionPid(watcher);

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

        u64 offset = 0;
        ReadActivityTail(log, (u32)tail, &g_arena, &offset, PrintLine, nullptr);
        while (g_watching)
        {
            SArena_Reset(&g_arena);
            Platform::Pause(100);
            PollActivityLog(log, &g_arena, &offset, PrintLine, nullptr);
        }
        return 0;
    }
}
