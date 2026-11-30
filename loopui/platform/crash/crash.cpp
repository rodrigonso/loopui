#include "loopui/pch.h"
#include "loopui/platform/crash/crash.h"
#include "loopui/platform/crash/crash_internal.h"
#include "loopui/platform/filesystem/filesystem.h"
#if S_PLATFORM_WINDOWS
#include <stdio.h>
#else
#include <errno.h>
#include <unistd.h>
#endif

namespace Crash
{
    Internal::Notes Internal::g_notes = {};

    void NoteFrame(u64 thread, u32 frame)
    {
        Internal::g_notes.UiThread = thread;
        Internal::g_notes.Frame = frame;
    }

    void NotePhase(Phase phase)
    {
        Internal::g_notes.Phase = phase;
        Internal::g_notes.Element = nullptr;
        Internal::g_notes.Parent = nullptr;
    }

    void NoteElement(const SChar* id, const SChar* parent)
    {
        Internal::g_notes.Element = id;
        Internal::g_notes.Parent = parent;
    }

    namespace
    {
        constexpr u32 c_maxModules = 24;
        constexpr u32 c_maxRegions = 64;

        struct Region
        {
            u32 Seq;
            u64 Base;
            u64 Size;
            const char* What;
        };
        Region g_regions[c_maxRegions] = {};
        SLock g_regionLock = {};

        SChar g_path[FileSystem::MaxPathLength] = {};
        u32 g_entered = 0;
        u64 g_reporter = 0;
        SEvent g_never = {};

        char g_report[24 * 1024];
        char g_summary[1024];
        char g_modulePath[1024];
        u64 g_moduleBases[c_maxModules];

        struct Writer
        {
            char* Data;
            u32 Capacity;
            u32 Length = 0;
            bool First = true;
        };

        void Put(Writer& out, char c)
        {
            if (out.Length + 1 < out.Capacity) out.Data[out.Length++] = c;
        }

        void Raw(Writer& out, const char* text)
        {
            for (; text && *text; ++text) Put(out, *text);
        }

        void Number(Writer& out, u64 value)
        {
            char digits[20];
            u32 count = 0;
            do digits[count++] = (char)('0' + value % 10);
            while (value /= 10);
            while (count) Put(out, digits[--count]);
        }

        void Hex(Writer& out, u64 value)
        {
            Raw(out, "0x");
            bool started = false;
            for (int shift = 60; shift >= 0; shift -= 4)
            {
                const u32 nibble = (u32)(value >> shift) & 15;
                if (!nibble && !started && shift) continue;
                started = true;
                Put(out, "0123456789abcdef"[nibble]);
            }
        }

        void CodePoint(Writer& out, u32 c)
        {
            if (c == '"' || c == '\\')
            {
                Put(out, '\\');
                Put(out, (char)c);
            }
            else if (c == '\n') Raw(out, "\\n");
            else if (c == '\t') Raw(out, "\\t");
            else if (c < 0x20) Put(out, ' ');
            else if (c < 0x80) Put(out, (char)c);
            else if (c < 0x800)
            {
                Put(out, (char)(0xC0 | (c >> 6)));
                Put(out, (char)(0x80 | (c & 0x3F)));
            }
            else if (c < 0x10000)
            {
                Put(out, (char)(0xE0 | (c >> 12)));
                Put(out, (char)(0x80 | ((c >> 6) & 0x3F)));
                Put(out, (char)(0x80 | (c & 0x3F)));
            }
            else
            {
                Put(out, (char)(0xF0 | (c >> 18)));
                Put(out, (char)(0x80 | ((c >> 12) & 0x3F)));
                Put(out, (char)(0x80 | ((c >> 6) & 0x3F)));
                Put(out, (char)(0x80 | (c & 0x3F)));
            }
        }

        void Escaped(Writer& out, const char* text, u32 limit = 2048)
        {
            for (u32 i = 0; text && text[i] && i < limit; ++i)
            {
                const u8 c = (u8)text[i];
                if (c < 0x80) CodePoint(out, c);
                else Put(out, (char)c);
            }
        }

        void Escaped(Writer& out, const SChar* text, u32 limit = 2048)
        {
            for (u32 i = 0; text && text[i] && i < limit; ++i)
            {
                u32 c = (u16)text[i];
                const u32 low = (u16)text[i + 1];
                if (c >= 0xD800 && c < 0xDC00 && low >= 0xDC00 && low < 0xE000)
                {
                    c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                    ++i;
                }
                else if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
                CodePoint(out, c);
            }
        }

        void Key(Writer& out, const char* name)
        {
            if (!out.First) Put(out, ',');
            out.First = false;
            Put(out, '"');
            Raw(out, name);
            Raw(out, "\":");
        }

        template <typename TText> void Member(Writer& out, const char* name, const TText* text)
        {
            if (!text || !text[0]) return;
            Key(out, name);
            Put(out, '"');
            Escaped(out, text);
            Put(out, '"');
        }

        void MemberNumber(Writer& out, const char* name, u64 value)
        {
            Key(out, name);
            Number(out, value);
        }

        void MemberHex(Writer& out, const char* name, u64 value)
        {
            Key(out, name);
            Put(out, '"');
            Hex(out, value);
            Put(out, '"');
        }

        const char* PhaseName(Phase phase)
        {
            switch (phase)
            {
                case Phase::Initialize: return "initialize";
                case Phase::Dispatch: return "dispatch";
                case Phase::Begin: return "begin";
                case Phase::Build: return "build";
                case Phase::Layout: return "layout";
                case Phase::Render: return "render";
                case Phase::End: return "end";
                case Phase::Shutdown: return "shutdown";
                default: return nullptr;
            }
        }

        void Frames(Writer& out, const Internal::Fault& fault)
        {
            i32 moduleOf[Internal::MaxFrames];
            u32 moduleCount = 0;
            Key(out, "modules");
            Put(out, '[');
            for (u32 i = 0; i < fault.FrameCount; ++i)
            {
                moduleOf[i] = -1;
                u64 base = 0;
                if (!fault.Frames[i] || !Internal::FindModule(fault.Frames[i], &base, g_modulePath, sizeof(g_modulePath))) continue;
                u32 index = 0;
                while (index < moduleCount && g_moduleBases[index] != base) ++index;
                if (index == moduleCount)
                {
                    if (moduleCount == c_maxModules) continue;
                    g_moduleBases[moduleCount++] = base;
                    if (index) Put(out, ',');
                    Raw(out, "{\"path\":\"");
                    Escaped(out, g_modulePath);
                    Raw(out, "\",\"base\":\"");
                    Hex(out, base);
                    Raw(out, "\"}");
                }
                moduleOf[i] = (i32)index;
            }
            Put(out, ']');

            Key(out, "frames");
            Put(out, '[');
            for (u32 i = 0; i < fault.FrameCount; ++i)
            {
                if (i) Put(out, ',');
                Raw(out, "{\"address\":\"");
                Hex(out, fault.Frames[i]);
                Put(out, '"');
                if (moduleOf[i] >= 0)
                {
                    Raw(out, ",\"module\":");
                    Number(out, (u64)moduleOf[i]);
                }
                Put(out, '}');
            }
            Put(out, ']');
        }

        void Summarize(Writer& out, const Internal::Fault& fault)
        {
            Raw(out, "Crash (");
            Raw(out, fault.Kind);
            Raw(out, ")");
            if (fault.Message || fault.Text || fault.Expression) Raw(out, ": ");
            for (const SChar* c = fault.Message; c && *c && out.Length + 4 < out.Capacity; ++c) Put(out, *c < 0x80 ? (char)*c : '?');
            if (!fault.Message) Raw(out, fault.Text);
            if (fault.Expression)
            {
                Raw(out, fault.Message || fault.Text ? " [" : "");
                Raw(out, fault.Expression);
                Raw(out, fault.Message || fault.Text ? "]" : "");
            }
            if (fault.File)
            {
                Raw(out, " at ");
                Raw(out, fault.File);
                Put(out, ':');
                Number(out, (u64)fault.Line);
            }
            if (fault.HasAddress)
            {
                Raw(out, fault.Access ? ", " : ", address ");
                if (fault.Access)
                {
                    Raw(out, fault.Access);
                    Raw(out, " of ");
                }
                Hex(out, fault.Address);
            }
            if (g_path[0]) Raw(out, ". The stack is in the .crash.json file beside this log.");
        }
    }

    void Install(const SChar* appName, const SChar* directory)
    {
        g_path[0] = 0;
        if (directory && directory[0])
        {
            SChar name[128];
            SChar file[160];
            SStr_Copy(name, appName ? appName : S("app"));
            SStr_ToLowerAscii(name);
            if (SStr_Format(file, S("%s.crash.json"), name) >= 160 || !FileSystem::JoinPath(directory, file, g_path, FileSystem::MaxPathLength))
                g_path[0] = 0;
            else FileSystem::RemoveFile(g_path);
        }
        Internal::InstallHandlers();
        PrepareThread();
    }

    void NoteCommand(const SChar* const* words, u32 count)
    {
        SChar* out = Internal::g_notes.Command;
        constexpr u32 capacity = sizeof(Internal::g_notes.Command) / sizeof(SChar);
        u32 length = 0;
        for (u32 i = 0; words && i < count; ++i)
        {
            if (i && length + 1 < capacity) out[length++] = u' ';
            for (const SChar* c = words[i]; c && *c && length + 1 < capacity; ++c) out[length++] = *c;
        }
        out[length] = 0;
    }

    void NoteRegion(const void* base, u64 size, const char* what)
    {
        if (!size) return;
        SLockAcquire(&g_regionLock);
        for (Region& region : g_regions)
        {
            if (region.Size) continue;
            SAtomicStore(&region.Seq, region.Seq + 1);
            region.Base = (u64)(uintptr_t)base;
            region.What = what;
            region.Size = size;
            SAtomicStore(&region.Seq, region.Seq + 1);
            break;
        }
        SLockRelease(&g_regionLock);
    }

    void ForgetRegion(const void* base)
    {
        SLockAcquire(&g_regionLock);
        for (Region& region : g_regions)
        {
            if (!region.Size || region.Base != (u64)(uintptr_t)base) continue;
            SAtomicStore(&region.Seq, region.Seq + 1);
            region.Size = 0;
            SAtomicStore(&region.Seq, region.Seq + 1);
        }
        SLockRelease(&g_regionLock);
    }

    void ForgetOverlappingRegions(const void* base, u64 size)
    {
        if (!size) return;
        const u64 start = (u64)(uintptr_t)base;
        const u64 end = start + size;
        SLockAcquire(&g_regionLock);
        for (Region& region : g_regions)
        {
            if (!region.Size) continue;
            const u64 regionEnd = region.Base + region.Size;
            if (regionEnd <= start || region.Base >= end) continue;
            SAtomicStore(&region.Seq, region.Seq + 1);
            region.Size = 0;
            SAtomicStore(&region.Seq, region.Seq + 1);
        }
        SLockRelease(&g_regionLock);
    }

    bool Internal::Enter()
    {
        const u64 thread = SCurrentThreadId();
        if (SAtomicCompareExchange(&g_entered, 0, 1))
        {
            g_reporter = thread;
            return true;
        }
        if (g_reporter == thread) return false;
        for (;;) SEventWait(&g_never);
    }

    void Internal::Report(const Fault& fault)
    {
        Writer out = { g_report, sizeof(g_report) };
        const Notes& notes = g_notes;
        const u64 thread = SCurrentThreadId();

        Put(out, '{');
        MemberNumber(out, "version", 1);
        Member(out, "kind", fault.Kind);
        Member(out, "message", fault.Message);
        if (!fault.Message) Member(out, "message", fault.Text);
        Member(out, "expression", fault.Expression);
        if (fault.File)
        {
            Member(out, "file", fault.File);
            MemberNumber(out, "line", (u64)fault.Line);
        }
        if (fault.HasCode) MemberHex(out, "code", fault.Code);
        if (fault.HasAddress) MemberHex(out, "address", fault.Address);
        Member(out, "access", fault.Access);
        for (const Region& region : g_regions)
        {
            if (!fault.HasAddress) break;
            const u32 seq = SAtomicLoad(&region.Seq);
            if (seq & 1u) continue;
            const u64 base = region.Base;
            const u64 size = region.Size;
            const char* what = region.What;
            if (SAtomicLoad(&region.Seq) != seq) continue;
            if (!size || fault.Address < base || fault.Address - base >= size) continue;
            Member(out, "region", what);
            break;
        }
        Member(out, "thread", notes.UiThread && notes.UiThread == thread ? "ui" : "other");
        MemberHex(out, "threadId", thread);
        if (notes.UiThread)
        {
            MemberNumber(out, "frame", notes.Frame);
            Member(out, "phase", PhaseName(notes.Phase));
            if (notes.Phase == Phase::Build)
            {
                Member(out, "element", notes.Element);
                Member(out, "parent", notes.Parent);
            }
        }
        Member(out, "command", notes.Command);
        Frames(out, fault);
        Put(out, '}');
        Put(out, '\n');

        bool written = false;
        if (g_path[0])
        {
            FileSystem::File file = FileSystem::CreateForWrite(g_path);
            written = FileSystem::Write(file, out.Data, out.Length);
            FileSystem::Flush(file);
            FileSystem::Close(&file);
        }
        if (!written)
        {
#if S_PLATFORM_WINDOWS
            fwrite(out.Data, 1, out.Length, stderr);
            fflush(stderr);
#else
            u32 offset = 0;
            while (offset < out.Length)
            {
                const ssize_t n = ::write(STDERR_FILENO, out.Data + offset, out.Length - offset);
                if (n > 0) offset += (u32)n;
                else if (errno != EINTR) break;
            }
#endif
        }

        Writer summary = { g_summary, sizeof(g_summary) };
        Raw(summary, "[ERROR] ");
        Summarize(summary, fault);
        Put(summary, '\n');
        summary.Data[summary.Length] = 0;
        Log::Internal::WriteCrash(summary.Data, summary.Length);
    }

    S_NOINLINE void Internal::Die(Fault& fault)
    {
        if (!Enter()) Terminate();
        fault.FrameCount = CaptureStack(fault.Frames, MaxFrames);
        Report(fault);
        Terminate();
    }

    S_NOINLINE void Fail(const SChar* message, const char* expression, const char* file, int line)
    {
        Internal::Fault fault = {};
        fault.Message = message;
        fault.Expression = expression;
        fault.File = file;
        fault.Line = line;
        Internal::Die(fault);
    }
}
