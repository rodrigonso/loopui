#include "loopui/pch_core.h"
#include "loopui/core/crash_internal.h"
#include "loopui/core/types/synchronization.h"

#include <stdio.h>
#include <stdlib.h>

namespace Crash
{
    Internal::Notes Internal::g_notes = {};

    namespace
    {
        constexpr u32 c_maxRegions = 256;

        struct Region
        {
            u32 Seq;
            u64 Base;
            u64 Size;
            const char* What;
        };

        Region g_regions[c_maxRegions] = {};
        SLock g_regionLock = {};
        Internal::FailHandlerFn g_failHandler = nullptr;
    }

    void Internal::SetFailHandler(FailHandlerFn handler) { g_failHandler = handler; }

    const char* Internal::FindRegion(u64 address)
    {
        for (const Region& region : g_regions)
        {
            const u32 seq = SAtomicLoad(&region.Seq);
            if (seq & 1u) continue;
            const u64 base = region.Base;
            const u64 size = region.Size;
            const char* what = region.What;
            if (SAtomicLoad(&region.Seq) != seq) continue;
            if (!size || address < base || address - base >= size) continue;
            return what;
        }
        return nullptr;
    }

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

    S_NOINLINE void Fail(const SChar* message, const char* expression, const char* file, int line)
    {
        if (g_failHandler) g_failHandler(message, expression, file, line);
        fputs("Crash (fail)\n", stderr);
        fflush(stderr);
        abort();
    }
}
