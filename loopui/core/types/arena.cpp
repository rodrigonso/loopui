#include "loopui/pch.h"
#include "loopui/core/types/arena.h"
#include "loopui/platform/memory/memory.h"
#include "loopui/core/perf.h"

namespace
{
    constexpr size_t c_defaultReserveSize = 1ULL << 32;
    constexpr size_t c_smallReserveSize = 64ULL << 20;
    constexpr size_t c_createdReserveSize = 64ULL << 30;
    constexpr size_t c_commitGranularity = 64 * 1024;

    static_assert(sizeof(SArena) + sizeof(SArenaRetentionState) <= 4096, "A created arena's header fits in its first page");

    inline size_t AlignForward(size_t value, size_t alignment) { return (value + alignment - 1) & ~(alignment - 1); }

    size_t PageSize()
    {
        static const size_t s_page = Memory::PageSize();
        return s_page;
    }

    const char* NameOf(const SArena* a) { return a && a->Name ? a->Name : "unnamed"; }

    // A page at a time, at least doubling, up to 64 KB; then in 64 KB steps.
    size_t CommitTarget(size_t committed, size_t needed)
    {
        if (needed > c_commitGranularity) return AlignForward(needed, c_commitGranularity);
        const size_t target = AlignForward(needed > committed * 2 ? needed : committed * 2, PageSize());
        return target < c_commitGranularity ? target : c_commitGranularity;
    }

    [[noreturn]] S_NOINLINE void FailOutOfReserve(const SArena* a, size_t size)
    {
        static SChar s_message[400];
        if (a->Name)
        {
            SStr_Format(s_message,
                S("The arena '%hs' ran out of space: %llu bytes were asked for, with %llu of its %llu reserved bytes in use. A size this "
                  "large is usually a negative or wrapped count; otherwise reset or release what the arena holds, or reserve more."),
                a->Name, (unsigned long long)size, (unsigned long long)a->Used, (unsigned long long)a->Reserved);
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

    // ---- Every live arena, by the address of its reservation.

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

    void Register(const SArena* a, const SArena* header)
    {
        SLockAcquire(&g_registryLock);
        if ((g_registry.Count + 1) * 2 > g_registry.Capacity) Rehash(g_registry.Capacity ? g_registry.Capacity * 2 : 256);
        const u32 mask = g_registry.Capacity - 1;
        u32 slot = HomeSlot((uintptr_t)a->Reservation, mask);
        while (g_registry.Entries[slot].Key) slot = (slot + 1) & mask;
        g_registry.Entries[slot] = { (uintptr_t)a->Reservation, a->ReservationBytes, a->Name, header, a->Flags, a->Id };
        g_registry.Count++;
        if (!(a->Flags & SArenaFlag::Untracked)) g_registry.Tracked++;
        SLockRelease(&g_registryLock);
    }

    // False for an arena that isn't live, including a stale copy of one whose address a later
    // arena now has: its id doesn't match.
    bool Unregister(const void* reservation, u32 id)
    {
        const uintptr_t key = (uintptr_t)reservation;
        bool found = false;
        SLockAcquire(&g_registryLock);
        if (key && g_registry.Capacity)
        {
            const u32 mask = g_registry.Capacity - 1;
            u32 hole = HomeSlot(key, mask);
            while (g_registry.Entries[hole].Key && g_registry.Entries[hole].Key != key) hole = (hole + 1) & mask;
            found = g_registry.Entries[hole].Key == key && g_registry.Entries[hole].Id == id;
            if (found)
            {
                if (!(g_registry.Entries[hole].Flags & SArenaFlag::Untracked)) g_registry.Tracked--;
                g_registry.Count--;
                // Backward-shift deletion: an entry after the hole moves into it unless its home
                // lies cyclically within (hole, next].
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

    // ---- Making and committing.

    SArena MakeArena(size_t reserve, const char* name, u32 flags, bool selfHosted)
    {
        const size_t header = selfHosted ? PageSize() : 0;
        u8* reservation = (u8*)Memory::Reserve(header + reserve);
        S_FAIL_IF(!reservation, S("Could not reserve address space for an arena"));
        if (header)
        {
            S_FAIL_IF(!Memory::Commit(reservation, header), S("Could not commit an arena's header"));
            Perf::AddCommitted((i64)header);
        }

        SArena a = {};
        a.Base = reservation + header;
        a.Reserved = reserve;
        a.Reservation = reservation;
        a.ReservationBytes = header + reserve;
        a.Name = name;
        a.Flags = flags;
        a.SelfHosted = selfHosted ? 1 : 0;
        a.Id = SAtomicFetchAdd(&g_nextArenaId, 1) + 1;
        return a;
    }

    void CommitTo(SArena* a, size_t target)
    {
        if (target <= a->Committed) return;
        if (target > a->Reserved) target = a->Reserved;
        const size_t bytes = target - a->Committed;
        if (!Memory::Commit((u8*)a->Base + a->Committed, bytes)) FailArena(a, S("the system could not commit more memory"));
        Perf::AddCommitted((i64)bytes);
        a->Committed = target;
    }

    // Commits enough for `needed` bytes from the start, by the usual steps, within the reservation.
    void CommitFor(SArena* a, size_t needed)
    {
        if (needed > a->Committed) CommitTo(a, CommitTarget(a->Committed, needed));
    }

    void DecommitAboveHeld(SArena* a, size_t retainBytes)
    {
        const size_t keep = AlignForward(a->Used > retainBytes ? a->Used : retainBytes, c_commitGranularity);
        if (keep >= a->Committed) return;
        const size_t bytes = a->Committed - keep;
        Memory::Decommit((u8*)a->Base + keep, bytes);
        Perf::AddCommitted(-(i64)bytes);
        a->Committed = keep;
    }

    void RecordPeak(SArena* a)
    {
        if (a->Used > a->PeakUsed) a->PeakUsed = a->Used;
    }

    void Poison(const SArena* a, size_t from, size_t to)
    {
#if defined(_DEBUG)
        constexpr u8 c_poison = 0xCD;
        if (to > from && !(a->Flags & SArenaFlag::NoPoison)) memset((u8*)a->Base + from, c_poison, to - from);
#else
        (void)a;
        (void)from;
        (void)to;
#endif
    }

    // Empties the arena. A guarded one gives every page back and starts further on, so a pointer
    // kept from before faults; it wraps to the start after a quarter of its reservation.
    void ClearHeld(SArena* a)
    {
        if (a->GuardBase && a->Committed)
        {
            Memory::Decommit(a->Base, a->Committed);
            Perf::AddCommitted(-(i64)a->Committed);
            size_t behind = (size_t)((u8*)a->Base - (u8*)a->GuardBase) + a->Committed;
            if (behind > a->GuardReserved / 4) behind = 0;
            a->Base = (u8*)a->GuardBase + behind;
            a->Reserved = a->GuardReserved - behind;
            a->Committed = 0;
        }
        else if (a->SelfHosted)
        {
            Poison(a, 0, a->Used);
        }
        a->Used = 0;
    }

    // Keeps commit for the largest of the recent peaks plus a quarter, trimming only when that
    // frees half the commit and at least `minimumTrimBytes`.
    void Retain(SArena* a, SArenaRetentionState* state, size_t peak, size_t minimumRetainedBytes, size_t minimumTrimBytes)
    {
        state->PeakHistory[state->HistoryIndex] = peak;
        state->HistoryIndex = (state->HistoryIndex + 1) % SArenaRetentionState::HistoryCapacity;
        if (state->HistoryCount < SArenaRetentionState::HistoryCapacity) state->HistoryCount++;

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

    // What an empty arena keeps, by its Trim. `peak` is the most it held since it was last empty.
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
            a->PeakUsed = 0;
            if (a->Retention) Retain(a, a->Retention, peak, a->RetainFloor, a->TrimMinimum);
            break;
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
        a->GuardReserved = a->Reserved;
        Crash::NoteRegion(a->GuardBase, a->GuardReserved, what);
    }

    // In debug builds, marks the arena in use for the length of a call, so two threads in one at
    // once fail.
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

// ---- Internals the inline fast path calls.

void* SArenaInternal::AllocSlow(SArena* a, size_t size, size_t alignment)
{
    if (!a->Base) FailArena(a, S("it was never made, or has been released"));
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
    if (a->Writing) FailArena(a, S("it was used between SArena_BeginWrite and SArena_EndWrite"));
    if (SAtomicExchange(&a->InUse, 1) != 0)
    {
        FailArena(a, S("two threads used it at once. An arena is for one thread at a time; one that several threads fill is an "
                       "SSharedArena."));
    }
}

void SArenaInternal::Leave(SArena* a) { SAtomicStore(&a->InUse, 0); }
#endif

// ---- Made arenas.

SArena* SArena_Create(const SArenaDesc& desc)
{
    const size_t reserve = desc.Reserve ? AlignForward(desc.Reserve, c_commitGranularity) : c_createdReserveSize;
    const SArena made = MakeArena(reserve, desc.Name, desc.Flags, true);
    SArena* a = (SArena*)made.Reservation;
    *a = made;
    a->Trim = desc.Trim;
    a->RetainFloor = desc.RetainFloor;
    a->TrimMinimum = desc.TrimMinimum;
    if (desc.Trim == SArenaTrim::Adaptive) a->Retention = new (a + 1) SArenaRetentionState();
#if defined(_DEBUG)
    if (desc.GuardResets) Guard(a, desc.GuardResets);
#endif
    Register(a, a);
    return a;
}

void SArena_Release(SArena* a)
{
    if (!a || !a->Base) return;
    // A created arena's header is in the memory about to be released.
    const SArena copy = *a;
    if (!Unregister(copy.Reservation, copy.Id))
    {
        // Released already, perhaps through a copy: unmapping again could free what now lives there.
#if defined(_DEBUG)
        FailArena(&copy, S("SArena_Release was given an arena that isn't live: it was released already, perhaps through a copy"));
#else
        return;
#endif
    }
    if (copy.GuardBase) Crash::ForgetRegion(copy.GuardBase);
    Perf::AddCommitted(-(i64)(copy.Committed + (copy.SelfHosted ? PageSize() : 0)));
    Memory::Release(copy.Reservation, copy.ReservationBytes);
    if (!copy.SelfHosted) *a = {};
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

void SArena_PopTo(SArenaMark mark)
{
    SArena* a = mark.Arena;
    Use use(a);
#if defined(_DEBUG)
    if (mark.Used > a->Used) FailArena(a, S("SArena_PopTo was given a mark above what the arena holds: it was emptied below the mark since"));
#endif
    if (mark.Used >= a->Used) return;
    RecordPeak(a);
    Poison(a, mark.Used, a->Used);
    a->Used = mark.Used;
    if (a->Used == 0) ApplyTrim(a, a->PeakUsed);
}

SArenaScope SArena_Scratch(const SArena* avoid)
{
    const u32 index = t_scratch.Arenas[0] && t_scratch.Arenas[0] == avoid ? 1 : 0;
    SArena*& arena = t_scratch.Arenas[index];
    if (!arena) arena = SArena_Create({ .Name = "thread scratch", .Trim = SArenaTrim::Adaptive, .Flags = SArenaFlag::Untracked });
    return SArenaScope(arena);
}

SArenaTail SArena_BeginWrite(SArena* a, size_t minBytes)
{
    Use use(a);
    if (minBytes > a->Reserved - a->Used) FailOutOfReserve(a, minBytes);
    CommitFor(a, a->Used + minBytes);
    a->Writing = 1;
    return { (u8*)a->Base + a->Used, a->Committed - a->Used };
}

void SArena_EndWrite(SArena* a, size_t bytesWritten)
{
    if (!a->Writing) FailArena(a, S("SArena_EndWrite was called without SArena_BeginWrite"));
    a->Writing = 0;
    Use use(a);
    if (bytesWritten > a->Committed - a->Used) FailArena(a, S("SArena_EndWrite was given more bytes than SArena_BeginWrite made available"));
    a->Used += bytesWritten;
}

// ---- Shared.

SSharedArena SSharedArena_Make(const SArenaDesc& desc) { return { SArena_Create(desc), {} }; }

void SSharedArena_Release(SSharedArena* s)
{
    if (!s) return;
    SArena_Release(s->Arena);
    s->Arena = nullptr;
}

void* SSharedArena_Alloc(SSharedArena* s, size_t size, size_t alignment)
{
    SLockAcquire(&s->Lock);
    void* result = SArena_AllocNoZero(s->Arena, size, alignment);
    SLockRelease(&s->Lock);
    return result;
}

// ---- Accounting.

u32 SArena_LiveCount()
{
    SLockAcquire(&g_registryLock);
    const u32 count = g_registry.Tracked;
    SLockRelease(&g_registryLock);
    return count;
}

void SArena_ForEachLive(void (*visit)(const SArenaStats& stats, void* user), void* user)
{
    SLockAcquire(&g_registryLock);
    for (u32 i = 0; i < g_registry.Capacity; i++)
    {
        const LiveEntry& entry = g_registry.Entries[i];
        if (!entry.Key || (entry.Flags & SArenaFlag::Untracked)) continue;
        SArenaStats stats = { entry.Name, entry.Bytes, 0, 0 };
        if (entry.Header)
        {
            stats.Used = entry.Header->Used;
            stats.Committed = entry.Header->Committed;
        }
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
    if (!s_report.Total) return;

    static SChar s_message[800];
    SStr_Format(s_message, S("%u arenas are still live: %s%s. Release each with SArena_Release."), s_report.Total, s_report.Text,
        s_report.Total > 8 ? S(", ...") : S(""));
    S_FAIL(s_message);
}

// ---- Arenas made by value.

SArena SArena_Make()
{
    SArena a = MakeArena(c_defaultReserveSize, nullptr, 0, false);
    Register(&a, nullptr);
    return a;
}

SArena SArena_MakeSmall()
{
    SArena a = MakeArena(c_smallReserveSize, nullptr, 0, false);
    Register(&a, nullptr);
    return a;
}

SArena SArena_MakeWithReserve(size_t reserveBytes)
{
    S_FAIL_IF(reserveBytes == 0);
    SArena a = MakeArena(AlignForward(reserveBytes, c_commitGranularity), nullptr, 0, false);
    Register(&a, nullptr);
    return a;
}

void SArena_GuardResets(SArena* a, const char* what)
{
    S_FAIL_IF(!a || !a->Base || a->GuardBase, S("SArena_GuardResets takes an arena that is not guarded yet"));
    Use use(a);
    Guard(a, what);
}

void SArena_Restore(SArena* a, size_t pos)
{
    if (!a) return;
    Use use(a);
    if (pos > a->Used) return;
    RecordPeak(a);
    a->Used = pos;
}

void SArena_ResetAndDecommit(SArena* a)
{
    if (!a) return;
    Use use(a);
    a->Used = 0;
    a->PeakUsed = 0;
    DecommitAboveHeld(a, 0);
}

void SArena_ResetWithRetention(SArena* a, SArenaRetentionState* state, size_t minimumRetainedBytes, size_t minimumTrimBytes)
{
    if (!a || !state) return;
    Use use(a);
    RecordPeak(a);
    const size_t peak = a->PeakUsed;
    a->PeakUsed = 0;
    ClearHeld(a);
    Retain(a, state, peak, minimumRetainedBytes, minimumTrimBytes);
}

void SArena_DecommitAbove(SArena* a, size_t retainBytes) { SArena_Trim(a, retainBytes); }

void SArena_CommitWithoutUsing(SArena* a, size_t targetCommitBytes, size_t)
{
    S_FAIL_IF(!a || targetCommitBytes == 0);
    Use use(a);
    if (targetCommitBytes > a->Reserved) FailOutOfReserve(a, targetCommitBytes - a->Used);
    CommitFor(a, targetCommitBytes);
}

u32 SArena_GetCommittedUnused(SArena* a)
{
    S_FAIL_IF(!a);
    Use use(a);
    const size_t unused = a->Committed - a->Used;
    return unused > UINT32_MAX ? UINT32_MAX : (u32)unused;
}

void SArena_AddBytesUsed(SArena* a, size_t used)
{
    S_FAIL_IF(!a);
    Use use(a);
    S_FAIL_IF(used > a->Committed - a->Used, S("SArena_AddBytesUsed: would exceed committed range"));
    a->Used += used;
}
