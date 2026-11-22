#include "loopui/pch.h"
#include "loopui/core/types/arena.h"
#include "loopui/platform/memory/memory.h"
#include "loopui/core/perf.h"

namespace
{
    inline constexpr size_t c_defaultReserveSize = (1ULL << 32);
    inline constexpr size_t c_smallReserveSize = (64ULL * 1024 * 1024);
    inline constexpr size_t c_defaultCommitGranularity = (64 * 1024);

#ifdef _DEBUG
    inline bool is_power_of_two(size_t n) { return n != 0 && (n & (n - 1)) == 0; }
#endif

    inline size_t align_forward(size_t ptr, size_t alignment)
    {
        size_t p = ptr;
        size_t a = alignment;
        size_t modulo = p & (a - 1);
        if (modulo != 0)
        {
            p += a - modulo;
        }
        return p;
    }

    size_t CommitTarget(size_t committed, size_t needed)
    {
        if (needed > c_defaultCommitGranularity) return align_forward(needed, c_defaultCommitGranularity);
        static const size_t s_page = Memory::PageSize();
        const size_t target = align_forward(needed > committed * 2 ? needed : committed * 2, s_page);
        return target < c_defaultCommitGranularity ? target : c_defaultCommitGranularity;
    }
    SArena CreateArenaWithReserve(size_t reserveSize)
    {
        SArena result{};
        result.Base = Memory::Reserve(reserveSize);
        if (!result.Base)
        {
            S_FAIL();
        }
        result.Reserved = reserveSize;
        result.Committed = 0;
        result.Used = 0;
        result.PeakUsed = 0;
        return result;
    }

    [[noreturn]] S_NOINLINE void FailOutOfReserve(const SArena* a, size_t size)
    {
        static SChar s_message[320];
        SStr_Format(s_message,
            S("An arena ran out of space: %llu bytes were asked for, with %llu of its %llu reserved bytes in use. A size this large "
              "is usually a negative or wrapped count; otherwise reset or release what the arena holds, or make it with "
              "SArena_MakeWithReserve."),
            (unsigned long long)size, (unsigned long long)a->Used, (unsigned long long)a->Reserved);
        S_FAIL(s_message);
        __builtin_unreachable();
    }
}

SArena SArena_Make() { return CreateArenaWithReserve(c_defaultReserveSize); }

SArena SArena_MakeSmall() { return CreateArenaWithReserve(c_smallReserveSize); }

SArena SArena_MakeWithReserve(size_t reserveBytes)
{
    S_FAIL_IF(reserveBytes == 0);
    return CreateArenaWithReserve(align_forward(reserveBytes, c_defaultCommitGranularity));
}

void* SArena_Alloc(SArena* a, size_t size, size_t alignment)
{
#ifdef _DEBUG
    S_FAIL_IF(!a || size == 0);
    S_FAIL_IF(!is_power_of_two(alignment), S("SArena_Alloc: alignment must be a power of two"));
#endif

    SLockAcquire(&a->Lock);

    size_t aligned_pos = align_forward(a->Used, alignment);

    if (aligned_pos > a->Reserved || size > a->Reserved - aligned_pos) FailOutOfReserve(a, size);
    size_t new_used = aligned_pos + size;

    if (new_used > a->Committed)
    {
        size_t commit_target = CommitTarget(a->Committed, new_used);

        if (commit_target > a->Reserved) FailOutOfReserve(a, size);

        S_FAIL_IF(commit_target <= a->Committed);

        size_t to_commit = commit_target - a->Committed;
        void* commit_ptr = (uint8_t*)a->Base + a->Committed;

        S_FAIL_IF(!Memory::Commit(commit_ptr, to_commit));
        Perf::AddCommitted((i64)to_commit);

        a->Committed = commit_target;
    }

    void* result = (uint8_t*)a->Base + aligned_pos;
    a->Used = new_used;
    if (new_used > a->PeakUsed) a->PeakUsed = new_used;
    SLockRelease(&a->Lock);
    return result;
}

void SArena_CommitWithoutUsing(SArena* a, size_t targetCommitBytes, size_t)
{
    S_FAIL_IF(!a || targetCommitBytes == 0);

    SLockAcquire(&a->Lock);

    if (targetCommitBytes > a->Committed)
    {
        size_t commit_target = CommitTarget(a->Committed, targetCommitBytes);

        S_FAIL_IF(commit_target > a->Reserved);

        size_t to_commit = commit_target - a->Committed;
        void* commit_ptr = (uint8_t*)a->Base + a->Committed;

        S_FAIL_IF(!Memory::Commit(commit_ptr, to_commit));
        Perf::AddCommitted((i64)to_commit);
        a->Committed = commit_target;
    }

    SLockRelease(&a->Lock);
}

u32 SArena_GetCommittedUnused(SArena* a)
{
    S_FAIL_IF(!a);
    u32 result = 0;
    SLockAcquire(&a->Lock);
    result = static_cast<u32>(a->Committed - a->Used);
    SLockRelease(&a->Lock);
    return result;
}

void SArena_AddBytesUsed(SArena* a, size_t used)
{
    S_FAIL_IF(!a);
    SLockAcquire(&a->Lock);
    S_FAIL_IF(a->Used + used > a->Committed, S("SArena_AddBytesUsed: would exceed committed range"));
    a->Used += used;
    if (a->Used > a->PeakUsed) a->PeakUsed = a->Used;
    SLockRelease(&a->Lock);
}

void SArena_Reset(SArena* a)
{
    if (!a) return;
    SLockAcquire(&a->Lock);
    a->Used = 0;
    if (a->GuardBase && a->Committed)
    {
        Memory::Decommit(a->Base, a->Committed);
        Perf::AddCommitted(-(i64)a->Committed);
        size_t behind = (size_t)((uint8_t*)a->Base - (uint8_t*)a->GuardBase) + a->Committed;
        if (behind > a->GuardReserved / 4) behind = 0;
        a->Base = (uint8_t*)a->GuardBase + behind;
        a->Reserved = a->GuardReserved - behind;
        a->Committed = 0;
    }
    SLockRelease(&a->Lock);
}

void SArena_GuardResets(SArena* a, const char* what)
{
    S_FAIL_IF(!a || !a->Base || a->GuardBase, S("SArena_GuardResets takes an arena that is not guarded yet"));
    SLockAcquire(&a->Lock);
    a->GuardBase = a->Base;
    a->GuardReserved = a->Reserved;
    SLockRelease(&a->Lock);
    Crash::NoteRegion(a->GuardBase, a->GuardReserved, what);
}

size_t SArena_TakePeakUsed(SArena* a)
{
    if (!a) return 0;
    SLockAcquire(&a->Lock);
    const size_t result = a->PeakUsed;
    a->PeakUsed = 0;
    SLockRelease(&a->Lock);
    return result;
}

void SArena_ResetWithRetention(SArena* a, SArenaRetentionState* state, size_t minimumRetainedBytes, size_t minimumTrimBytes)
{
    if (!a || !state) return;

    const size_t framePeak = SArena_TakePeakUsed(a);
    state->PeakHistory[state->HistoryIndex] = framePeak;
    state->HistoryIndex = (state->HistoryIndex + 1) % SArenaRetentionState::HistoryCapacity;
    if (state->HistoryCount < SArenaRetentionState::HistoryCapacity)
    {
        state->HistoryCount++;
    }

    size_t recentPeak = 0;
    for (u32 i = 0; i < state->HistoryCount; i++)
    {
        if (state->PeakHistory[i] > recentPeak)
        {
            recentPeak = state->PeakHistory[i];
        }
    }

    const size_t headroom = recentPeak / 4 + c_defaultCommitGranularity;
    size_t retainBytes = recentPeak <= SIZE_MAX - headroom ? recentPeak + headroom : a->Reserved;
    if (retainBytes < minimumRetainedBytes) retainBytes = minimumRetainedBytes;
    if (retainBytes > a->Reserved) retainBytes = a->Reserved;

    SArena_Reset(a);

    SLockAcquire(&a->Lock);
    const size_t committed = a->Committed;
    SLockRelease(&a->Lock);

    const bool exceedsRatio = retainBytes == 0 || committed / 2 >= retainBytes;
    const bool exceedsAbsolute = committed > retainBytes && committed - retainBytes >= minimumTrimBytes;
    if (exceedsRatio && exceedsAbsolute)
    {
        SArena_DecommitAbove(a, retainBytes);
    }
}

void SArena_Restore(SArena* a, size_t pos)
{
    if (!a) return;
    SLockAcquire(&a->Lock);
    if (pos <= a->Used)
    {
        a->Used = pos;
    }
    SLockRelease(&a->Lock);
}

void SArena_ResetAndDecommit(SArena* a)
{
    if (!a) return;
    SLockAcquire(&a->Lock);
    if (a->Committed > 0)
    {
        Memory::Decommit(a->Base, a->Committed);
        Perf::AddCommitted(-(i64)a->Committed);
        a->Committed = 0;
        a->Used = 0;
        a->PeakUsed = 0;
    }
    SLockRelease(&a->Lock);
}

void SArena_DecommitAbove(SArena* a, size_t retainBytes)
{
    if (!a) return;
    SLockAcquire(&a->Lock);

    size_t keep = a->Used > retainBytes ? a->Used : retainBytes;
    size_t keepAligned = align_forward(keep, c_defaultCommitGranularity);

    if (keepAligned < a->Committed)
    {
        size_t toDecommit = a->Committed - keepAligned;
        void* decommitPtr = (uint8_t*)a->Base + keepAligned;
        Memory::Decommit(decommitPtr, toDecommit);
        Perf::AddCommitted(-(i64)toDecommit);
        a->Committed = keepAligned;
    }

    SLockRelease(&a->Lock);
}

void SArena_Release(SArena* a)
{
    if (!a || !a->Base) return;
    if (a->GuardBase)
    {
        Crash::ForgetRegion(a->GuardBase);
        a->Base = a->GuardBase;
        a->Reserved = a->GuardReserved;
    }
    Memory::Release(a->Base, a->Reserved);
    Perf::AddCommitted(-(i64)a->Committed);
    *a = {};
}
