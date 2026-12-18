#include "loopui/pch_core.h"
#include "loopui/core/crash_internal.h"
#include "loopui/core/types/arena_internal.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/core/memory/memory_internal.h"

#include <atomic>

namespace SArenaInternal
{
    struct RetentionState
    {
        size_t PeakHistory[SArena_AdaptiveHistoryFrames] = {};
        u32 HistoryIndex = 0;
        u32 HistoryCount = 0;
    };

    struct Header
    {
        SArena Arena;
        size_t RetainFloor = 0;
        size_t TrimMinimum = 0;
        RetentionState Retention;

        static SArena* ConstructPlain(void* at) { return new (at) SArena(); }
    };

    static_assert(sizeof(Header) <= 4096, "An arena's header fits in its first page");
    static_assert(offsetof(Header, Arena) == 0, "SArena sits at offset 0 of its reservation");
}

namespace
{
    std::atomic<i64> g_committed{0};
    // VirtualAlloc reserve scales with size (~5 us/GB on Windows), so default modestly.
    constexpr size_t c_defaultReserveSize = 1ULL << 30;
    constexpr size_t c_commitGranularity = 64 * 1024;

    inline size_t AlignForward(size_t value, size_t alignment) { return (value + alignment - 1) & ~(alignment - 1); }

    size_t PageSize()
    {
        static const size_t s_page = Memory::PageSize();
        return s_page;
    }

    u8* UsableStart(const SArena* a) { return (u8*)(a->GuardBase ? a->GuardBase : a->Base); }
    u8* ReservationOf(const SArena* a) { return (u8*)a; }
    size_t HeaderBytesOf(const SArena* a) { return (size_t)(UsableStart(a) - (u8*)a); }
    size_t ReservationBytesOf(const SArena* a) { return PageSize() + (size_t)((u8*)a->Base - UsableStart(a)) + a->Reserved; }
    size_t TotalCommittedOf(const SArena* a)
    {
        return a->GuardBase ? PageSize() + a->Committed : AlignForward(HeaderBytesOf(a) + a->Committed, PageSize());
    }
    SArenaInternal::Header* HeaderOf(const SArena* a) { return (SArenaInternal::Header*)ReservationOf(a); }

    const char* LookupName(const SArena* a);
    const char* NameOf(const SArena* a)
    {
        const char* name = LookupName(a);
        return name ? name : "unnamed";
    }

    size_t CommitTarget(size_t committed, size_t needed)
    {
        if (needed > c_commitGranularity) return AlignForward(needed, c_commitGranularity);
        const size_t target = AlignForward(needed > committed * 2 ? needed : committed * 2, PageSize());
        return target < c_commitGranularity ? target : c_commitGranularity;
    }

    [[noreturn]] S_NOINLINE void FailOutOfReserve(const SArena* a, size_t size)
    {
        static SChar s_message[400];
        if (const char* name = LookupName(a))
        {
            SStr_Format(s_message,
                S("The arena '%hs' ran out of space: %llu bytes were asked for, with %llu of its %llu reserved bytes in use. A size this "
                  "large is usually a negative or wrapped count; otherwise reset or release what the arena holds, or reserve more."),
                name, (unsigned long long)size, (unsigned long long)a->Used, (unsigned long long)a->Reserved);
        }
        else
        {
            SStr_Format(s_message,
                S("An arena ran out of space: %llu bytes were asked for, with %llu of its %llu reserved bytes in use. A size this large "
                  "is usually a negative or wrapped count; otherwise reset or release what the arena holds, or reserve more."),
                (unsigned long long)size, (unsigned long long)a->Used, (unsigned long long)a->Reserved);
        }
        S_FAIL(s_message);
    }

    [[noreturn]] S_NOINLINE void FailArena(const SArena* a, const SChar* what)
    {
        static SChar s_message[400];
        SStr_Format(s_message, S("Arena '%hs': %s"), NameOf(a), what);
        S_FAIL(s_message);
    }

    struct LiveEntry
    {
        uintptr_t Key;
        size_t Bytes;
        const char* Name;
        const SArena* Header;
        u32 Flags;
        u32 Id;
    };

    struct Registry
    {
        LiveEntry* Entries;
        size_t TableBytes;
        u32 Capacity;
        u32 Count;
        u32 Tracked;
        u32 PeakTracked;
    };

    Registry g_registry = {};
    SLock g_registryLock = {};
    u32 g_nextArenaId = 0;

    u32 HomeSlot(uintptr_t key, u32 mask) { return (u32)((((u64)key >> 12) * 0x9E3779B97F4A7C15ull) >> 32) & mask; }

    void Rehash(u32 capacity)
    {
        const size_t bytes = AlignForward((size_t)capacity * sizeof(LiveEntry), PageSize());
        auto* entries = (LiveEntry*)Memory::Reserve(bytes);
        S_FAIL_IF(!entries || !Memory::Commit(entries, bytes), S("Could not allocate the table of live arenas"));
        const u32 mask = capacity - 1;
        for (u32 i = 0; i < g_registry.Capacity; i++)
        {
            const LiveEntry& entry = g_registry.Entries[i];
            if (!entry.Key) continue;
            u32 slot = HomeSlot(entry.Key, mask);
            while (entries[slot].Key) slot = (slot + 1) & mask;
            entries[slot] = entry;
        }
        if (g_registry.Entries) Memory::Release(g_registry.Entries, g_registry.TableBytes);
        g_registry.Entries = entries;
        g_registry.TableBytes = bytes;
        g_registry.Capacity = capacity;
    }

    void Register(const SArena* a, const char* name)
    {
        const uintptr_t key = (uintptr_t)ReservationOf(a);
        SLockAcquire(&g_registryLock);
        if ((g_registry.Count + 1) * 2 > g_registry.Capacity) Rehash(g_registry.Capacity ? g_registry.Capacity * 2 : 256);
        const u32 mask = g_registry.Capacity - 1;
        u32 slot = HomeSlot(key, mask);
        while (g_registry.Entries[slot].Key) slot = (slot + 1) & mask;
        g_registry.Entries[slot] = { key, ReservationBytesOf(a), name, a, a->Flags, a->Id };
        g_registry.Count++;
        if (!(a->Flags & SArenaFlag::Untracked) && ++g_registry.Tracked > g_registry.PeakTracked) g_registry.PeakTracked = g_registry.Tracked;
        SLockRelease(&g_registryLock);
    }

    const char* LookupName(const SArena* a)
    {
        if (!a || !a->Base) return nullptr;
        const uintptr_t key = (uintptr_t)ReservationOf(a);
        const char* name = nullptr;
        SLockAcquire(&g_registryLock);
        if (g_registry.Capacity)
        {
            const u32 mask = g_registry.Capacity - 1;
            u32 slot = HomeSlot(key, mask);
            while (g_registry.Entries[slot].Key && g_registry.Entries[slot].Key != key) slot = (slot + 1) & mask;
            if (g_registry.Entries[slot].Key == key && g_registry.Entries[slot].Id == a->Id) name = g_registry.Entries[slot].Name;
        }
        SLockRelease(&g_registryLock);
        return name;
    }

    bool Unregister(const void* reservation)
    {
        const uintptr_t key = (uintptr_t)reservation;
        bool found = false;
        SLockAcquire(&g_registryLock);
        if (key && g_registry.Capacity)
        {
            const u32 mask = g_registry.Capacity - 1;
            u32 hole = HomeSlot(key, mask);
            while (g_registry.Entries[hole].Key && g_registry.Entries[hole].Key != key) hole = (hole + 1) & mask;
            found = g_registry.Entries[hole].Key == key;
            if (found)
            {
                if (!(g_registry.Entries[hole].Flags & SArenaFlag::Untracked)) g_registry.Tracked--;
                g_registry.Count--;
                // Backward-shift deletion: keep entries whose home lies cyclically in (hole, next].
                for (u32 next = (hole + 1) & mask; g_registry.Entries[next].Key; next = (next + 1) & mask)
                {
                    const u32 home = HomeSlot(g_registry.Entries[next].Key, mask);
                    const bool between = hole <= next ? (hole < home && home <= next) : (hole < home || home <= next);
                    if (between) continue;
                    g_registry.Entries[hole] = g_registry.Entries[next];
                    hole = next;
                }
                g_registry.Entries[hole] = {};
            }
        }
        SLockRelease(&g_registryLock);
        return found;
    }

    void CommitFor(SArena* a, size_t needed)
    {
        if (needed <= a->Committed) return;
        if (a->GuardBase)
        {
            size_t target = CommitTarget(a->Committed, needed);
            if (target > a->Reserved) target = a->Reserved;
            const size_t bytes = target - a->Committed;
            if (!Memory::Commit((u8*)a->Base + a->Committed, bytes)) FailArena(a, S("the system could not commit more memory"));
            SArena_AddCommitted((i64)bytes);
            a->Committed = target;
            return;
        }
        const size_t headerBytes = HeaderBytesOf(a);
        const size_t totalCommitted = TotalCommittedOf(a);
        const size_t maxTotal = PageSize() + a->Reserved;
        size_t totalTarget = CommitTarget(totalCommitted, headerBytes + needed);
        if (totalTarget > maxTotal) totalTarget = maxTotal;
        if (totalTarget > totalCommitted)
        {
            const size_t bytes = totalTarget - totalCommitted;
            if (!Memory::Commit((u8*)a + totalCommitted, bytes)) FailArena(a, S("the system could not commit more memory"));
            SArena_AddCommitted((i64)bytes);
        }
        const size_t usable = totalTarget - headerBytes;
        a->Committed = usable < a->Reserved ? usable : a->Reserved;
    }

    void DecommitAboveHeld(SArena* a, size_t retainBytes)
    {
        const size_t want = a->Used > retainBytes ? a->Used : retainBytes;
        if (a->GuardBase)
        {
            const size_t keep = AlignForward(want, c_commitGranularity);
            if (keep >= a->Committed) return;
            const size_t bytes = a->Committed - keep;
            Memory::Decommit((u8*)a->Base + keep, bytes);
            SArena_AddCommitted(-(i64)bytes);
            a->Committed = keep;
            return;
        }
        const size_t headerBytes = HeaderBytesOf(a);
        const size_t totalCommitted = TotalCommittedOf(a);
        const size_t keepTotal = want == 0 ? PageSize() : AlignForward(headerBytes + want, c_commitGranularity);
        if (keepTotal >= totalCommitted) return;
        const size_t bytes = totalCommitted - keepTotal;
        Memory::Decommit((u8*)a + keepTotal, bytes);
        SArena_AddCommitted(-(i64)bytes);
        const size_t usable = keepTotal - headerBytes;
        a->Committed = usable < a->Reserved ? usable : a->Reserved;
    }

    void RecordPeak(SArena* a)
    {
        if (a->Used > a->PeakUsed) a->PeakUsed = a->Used;
    }

    void Poison(const SArena* a, size_t from, size_t to)
    {
#if defined(_DEBUG)
        if (to > from && !(a->Flags & SArenaFlag::NoPoison)) memset((u8*)a->Base + from, SArenaInternal::c_poisonByte, to - from);
#else
        (void)a;
        (void)from;
        (void)to;
#endif
    }

    void ClearHeld(SArena* a)
    {
        if (a->GuardBase && a->Committed)
        {
            Memory::Decommit(a->Base, a->Committed);
            SArena_AddCommitted(-(i64)a->Committed);
            const size_t ahead = (size_t)((u8*)a->Base - (u8*)a->GuardBase);
            const size_t span = ahead + a->Reserved;
            size_t behind = ahead + a->Committed;
            if (behind > span / 4) behind = 0;
            a->Base = (u8*)a->GuardBase + behind;
            a->Reserved = span - behind;
            a->Committed = 0;
        }
        else
        {
            Poison(a, 0, a->Used);
        }
        a->Used = 0;
    }

    void Retain(SArena* a, SArenaInternal::RetentionState* state, size_t peak, size_t minimumRetainedBytes, size_t minimumTrimBytes)
    {
        state->PeakHistory[state->HistoryIndex] = peak;
        state->HistoryIndex = (state->HistoryIndex + 1) % SArena_AdaptiveHistoryFrames;
        if (state->HistoryCount < SArena_AdaptiveHistoryFrames) state->HistoryCount++;

        size_t recentPeak = 0;
        for (u32 i = 0; i < state->HistoryCount; i++)
        {
            if (state->PeakHistory[i] > recentPeak) recentPeak = state->PeakHistory[i];
        }

        const size_t headroom = recentPeak / 4 + c_commitGranularity;
        size_t retainBytes = recentPeak <= SIZE_MAX - headroom ? recentPeak + headroom : a->Reserved;
        if (retainBytes < minimumRetainedBytes) retainBytes = minimumRetainedBytes;
        if (retainBytes > a->Reserved) retainBytes = a->Reserved;

        const size_t committed = a->Committed;
        if (committed / 2 >= retainBytes && committed - retainBytes >= minimumTrimBytes) DecommitAboveHeld(a, retainBytes);
    }

    void ApplyTrim(SArena* a, size_t peak)
    {
        switch (a->Trim)
        {
        case SArenaTrim::Keep:
            break;
        case SArenaTrim::Decommit:
            a->PeakUsed = 0;
            DecommitAboveHeld(a, 0);
            break;
        case SArenaTrim::Adaptive:
        {
            a->PeakUsed = 0;
            SArenaInternal::Header* header = HeaderOf(a);
            Retain(a, &header->Retention, peak, header->RetainFloor, header->TrimMinimum);
            break;
        }
        }
    }

    void ResetHeld(SArena* a)
    {
        RecordPeak(a);
        const size_t peak = a->PeakUsed;
        ClearHeld(a);
        ApplyTrim(a, peak);
    }

    void Guard(SArena* a, const char* what)
    {
        a->GuardBase = a->Base;
        Crash::NoteRegion(a->GuardBase, a->Reserved, what);
    }

    struct Use
    {
#if defined(_DEBUG)
        SArena* A;
        explicit Use(SArena* a) : A(a) { SArenaInternal::Enter(a, 1); }
        ~Use() { SArenaInternal::Leave(A); }
#else
        explicit Use(SArena*) {}
#endif
    };

    struct ThreadScratch
    {
        SArena* Arenas[2] = {};
        ~ThreadScratch()
        {
            for (SArena*& arena : Arenas)
            {
                SArena_Release(arena);
                arena = nullptr;
            }
        }
    };

    thread_local ThreadScratch t_scratch;
}

void* SArenaInternal::AllocSlow(SArena* a, size_t size, size_t alignment)
{
    if (!a->Base) FailArena(a, S("it was never created, or has been released"));
    const uintptr_t base = (uintptr_t)a->Base;
    const uintptr_t at = (base + a->Used + alignment - 1) & ~(uintptr_t)(alignment - 1);
    const size_t offset = (size_t)(at - base);
    if (at < base || offset > a->Reserved || size > a->Reserved - offset) FailOutOfReserve(a, size);
    CommitFor(a, offset + size);
    a->Used = offset + size;
    return (void*)at;
}

void SArenaInternal::FailCount(const SArena* a, size_t count, size_t size)
{
    static SChar s_message[300];
    SStr_Format(s_message,
        S("Arena '%hs' was asked for %llu items of %llu bytes, more than memory can hold. A count this large is usually negative or "
          "wrapped."),
        NameOf(a), (unsigned long long)count, (unsigned long long)size);
    S_FAIL(s_message);
}

#if defined(_DEBUG)
void SArenaInternal::Enter(SArena* a, size_t alignment)
{
    S_FAIL_IF(!a, S("An arena call was given a null arena"));
    if (!alignment || (alignment & (alignment - 1))) FailArena(a, S("alignment must be a power of two"));
    const u32 status = SAtomicFetchAdd(&a->Status, 1);
    if (status & SArenaInternal::c_statusWriting) FailArena(a, S("it was used between SArena_BeginWrite and SArena_EndWrite"));
    if (status & 0xFFFFu) FailArena(a, S("two threads used it at once. An arena is for one thread at a time."));
}

void SArenaInternal::Leave(SArena* a) { SAtomicFetchAdd(&a->Status, ~0u); }
#endif

SArena* SArena_Create(const SArenaDesc& desc)
{
    const size_t reserve = desc.Reserve ? AlignForward(desc.Reserve, c_commitGranularity) : c_defaultReserveSize;
    const size_t page = PageSize();
    u8* reservation = (u8*)Memory::Reserve(page + reserve);
    S_FAIL_IF(!reservation, S("Could not reserve address space for an arena"));
    S_FAIL_IF(!Memory::Commit(reservation, page), S("Could not commit an arena's header"));
    SArena_AddCommitted((i64)page);

#if defined(_DEBUG)
    const bool guarded = desc.GuardResets != nullptr;
#else
    const bool guarded = false;
#endif
    const bool adaptive = desc.Trim == SArenaTrim::Adaptive;
    SArena* a = nullptr;
    if (adaptive)
    {
        SArenaInternal::Header* header = new (reservation) SArenaInternal::Header();
        header->RetainFloor = desc.RetainFloor;
        header->TrimMinimum = desc.TrimMinimum;
        a = &header->Arena;
    }
    else
    {
        a = SArenaInternal::Header::ConstructPlain(reservation);
    }

    const size_t headerBytes =
        guarded ? page : AlignForward(adaptive ? sizeof(SArenaInternal::Header) : sizeof(SArena), 64);
    a->Base = reservation + headerBytes;
    a->Reserved = reserve;
    a->Committed = guarded ? 0 : page - headerBytes;
    a->Flags = (u8)desc.Flags;
    a->Trim = desc.Trim;
    a->Id = SAtomicFetchAdd(&g_nextArenaId, 1) + 1;
#if defined(_DEBUG)
    if (guarded) Guard(a, desc.GuardResets);
#endif
    Register(a, desc.Name);
    return a;
}

void SArena_Release(SArena* a)
{
    if (!a) return;
    // Validate before dereferencing 'a' so stale pointers fail cleanly instead of faulting.
    if (!Unregister(a))
    {
#if defined(_DEBUG)
        S_FAIL(S("SArena_Release was given an arena that isn't live"));
#else
        return;
#endif
    }
    // Header lives inside the reservation about to be unmapped; read fields first.
    u8* reservation = (u8*)a;
    const size_t totalBytes = ReservationBytesOf(a);
    const size_t totalCommitted = TotalCommittedOf(a);
    void* guardBase = a->GuardBase;
    if (guardBase) Crash::ForgetRegion(guardBase);
    SArena_AddCommitted(-(i64)totalCommitted);
    Memory::Release(reservation, totalBytes);
}

void SArena_Reset(SArena* a)
{
    if (!a) return;
    Use use(a);
    ResetHeld(a);
}

void SArena_Trim(SArena* a, size_t keepCommittedBytes)
{
    if (!a) return;
    Use use(a);
    DecommitAboveHeld(a, keepCommittedBytes);
}

bool SArena_Extend(SArena* a, void* block, size_t oldSize, size_t newSize)
{
    Use use(a);
    if (!block || (u8*)block < (u8*)a->Base) return false;
    const size_t offset = (size_t)((u8*)block - (u8*)a->Base);
    if (offset > a->Used || a->Used - offset != oldSize) return false;
    if (newSize > a->Reserved - offset) return false;
    const size_t used = offset + newSize;
    if (used < a->Used)
    {
        RecordPeak(a);
        Poison(a, used, a->Used);
    }
    CommitFor(a, used);
    a->Used = used;
    return true;
}

void SArena_EndTemp(SArenaTemp temp)
{
    SArena* a = temp.Arena;
    Use use(a);
#if defined(_DEBUG)
    if (temp.Used > a->Used) FailArena(a, S("SArena_EndTemp was given a mark above what the arena holds: it was emptied below the mark since"));
#endif
    if (temp.Used >= a->Used) return;
    RecordPeak(a);
    Poison(a, temp.Used, a->Used);
    a->Used = temp.Used;
    if (a->Used == 0) ApplyTrim(a, a->PeakUsed);
}

SArenaTemp SArena_BeginScratch(const SArena* avoid)
{
    const u32 index = t_scratch.Arenas[0] && t_scratch.Arenas[0] == avoid ? 1 : 0;
    SArena*& arena = t_scratch.Arenas[index];
    if (!arena) arena = SArena_Create({ .Name = "thread scratch", .Reserve = 16ULL << 30, .Trim = SArenaTrim::Adaptive, .Flags = SArenaFlag::Untracked });
    return SArena_BeginTemp(arena);
}

SArenaTail SArena_BeginWrite(SArena* a, size_t minBytes)
{
    Use use(a);
    if (minBytes > a->Reserved - a->Used) FailOutOfReserve(a, minBytes);
    CommitFor(a, a->Used + minBytes);
    if (!SArena_IsWriting(a)) SAtomicFetchAdd(&a->Status, SArenaInternal::c_statusWriting);
    return { (u8*)a->Base + a->Used, a->Committed - a->Used };
}

void SArena_EndWrite(SArena* a, size_t bytesWritten)
{
    if (!SArena_IsWriting(a)) FailArena(a, S("SArena_EndWrite was called without SArena_BeginWrite"));
    SAtomicFetchAdd(&a->Status, 0u - SArenaInternal::c_statusWriting);
    Use use(a);
    if (bytesWritten > a->Committed - a->Used) FailArena(a, S("SArena_EndWrite was given more bytes than SArena_BeginWrite made available"));
    a->Used += bytesWritten;
}

u32 SArena_LiveCount()
{
    SLockAcquire(&g_registryLock);
    const u32 count = g_registry.Tracked;
    SLockRelease(&g_registryLock);
    return count;
}

u32 SArena_TakePeakLiveCount()
{
    SLockAcquire(&g_registryLock);
    const u32 peak = g_registry.PeakTracked;
    g_registry.PeakTracked = g_registry.Tracked;
    SLockRelease(&g_registryLock);
    return peak;
}

void SArena_ForEachLive(void (*visit)(const SArenaStats& stats, void* user), void* user)
{
    SLockAcquire(&g_registryLock);
    for (u32 i = 0; i < g_registry.Capacity; i++)
    {
        const LiveEntry& entry = g_registry.Entries[i];
        if (!entry.Key || (entry.Flags & SArenaFlag::Untracked)) continue;
        SArenaStats stats = { entry.Name, entry.Bytes, entry.Header->Used, entry.Header->Committed };
        visit(stats, user);
    }
    SLockRelease(&g_registryLock);
}

void SArena_CheckNoneLive()
{
    struct Report
    {
        SChar Text[600];
        u32 Listed;
        u32 Total;
    };
    static Report s_report;
    s_report = {};
    SArena_ForEachLive(
        [](const SArenaStats& stats, void* user)
        {
            auto* report = (Report*)user;
            if (report->Listed++ < 8)
            {
                SChar entry[96];
                SStr_Format(entry, S("%s'%hs' (%llu MB reserved)"), report->Listed > 1 ? S(", ") : S(""), stats.Name ? stats.Name : "unnamed",
                    (unsigned long long)(stats.Reserved >> 20));
                SStr_Append(report->Text, entry);
            }
            report->Total++;
        },
        &s_report);
    if (s_report.Total)
    {
        static SChar s_message[800];
        SStr_Format(s_message, S("%u arenas are still live: %s%s. Release each with SArena_Release."), s_report.Total, s_report.Text,
            s_report.Total > 8 ? S(", ...") : S(""));
        S_FAIL(s_message);
    }

    for (const SArena* arena : t_scratch.Arenas)
    {
        if (arena && arena->Used > 0)
        {
            static SChar s_scratchMessage[256];
            SStr_Format(s_scratchMessage,
                S("Thread scratch arena still holds %llu bytes. Pair every SArena_BeginScratch with SArena_EndScratch."),
                (unsigned long long)arena->Used);
            S_FAIL(s_scratchMessage);
        }
    }
}

u32 SArena_LastCreatedId() { return SAtomicLoad(&g_nextArenaId); }

void SArena_CheckModuleReleased(const void* moduleBase, u64 moduleSize, u32 createdAfterId)
{
    const u64 start = (u64)(uintptr_t)moduleBase;
    static SChar s_list[600];
    s_list[0] = 0;
    u32 listed = 0;
    u32 total = 0;

    SLockAcquire(&g_registryLock);
    for (u32 i = 0; i < g_registry.Capacity; i++)
    {
        const LiveEntry& entry = g_registry.Entries[i];
        if (!entry.Key || (entry.Flags & SArenaFlag::Untracked)) continue;
        bool leaked = false;
        if (entry.Name && moduleBase && moduleSize)
        {
            const u64 addr = (u64)(uintptr_t)entry.Name;
            leaked = addr >= start && addr - start < moduleSize;
        }
        else if (!entry.Name && entry.Id > createdAfterId)
        {
            leaked = true;
        }
        if (!leaked) continue;
        if (listed++ < 8)
        {
            SChar item[96];
            SStr_Format(item, S("%s'%hs' (%llu MB reserved)"), listed > 1 ? S(", ") : S(""), entry.Name ? entry.Name : "unnamed",
                (unsigned long long)(entry.Bytes >> 20));
            SStr_Append(s_list, item);
        }
        total++;
    }
    SLockRelease(&g_registryLock);

    if (!total) return;

    static SChar s_message[800];
    SStr_Format(s_message,
        S("%u %s created by the app %s still live on hot reload: %s%s. Release app-owned arenas in App::Shutdown() with SArena_Release."),
        total, total == 1 ? S("arena") : S("arenas"), total == 1 ? S("is") : S("are"), s_list, total > 8 ? S(", ...") : S(""));
    S_FAIL(s_message);
}

void SArena_GuardResets(SArena* a, const char* what)
{
    S_FAIL_IF(!a || !a->Base || a->GuardBase, S("SArena_GuardResets takes an arena that is not guarded yet"));
    S_FAIL_IF(a->Used != 0, S("SArena_GuardResets requires an empty arena"));
    Use use(a);
    const size_t page = PageSize();
    const size_t totalCommitted = TotalCommittedOf(a);
    if (totalCommitted > page)
    {
        Memory::Decommit((u8*)a + page, totalCommitted - page);
        SArena_AddCommitted(-(i64)(totalCommitted - page));
    }
    a->Base = (u8*)a + page;
    a->Committed = 0;
    Guard(a, what);
}

void SArena_AddCommitted(i64 bytes) { g_committed.fetch_add(bytes, std::memory_order_relaxed); }

i64 SArena_TotalCommitted() { return g_committed.load(std::memory_order_relaxed); }

size_t SArena_CommittedBytes(const SArena* a) { return a ? TotalCommittedOf(a) : 0; }
