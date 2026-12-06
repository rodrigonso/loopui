#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "loopui/core/compiler.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/synchronization.h"

// ============================================================================================
// SArena: one contiguous reservation, committed on demand and bump-allocated. Memory is freed by
// lifetime (Reset, PopTo, Release), never one allocation at a time.
//
// An arena is used from one thread at a time, and debug builds fail when two meet in one;
// SSharedArena is the arena with a lock. SArena_Create puts the arena's header in front of its
// own reservation, so the arena is a pointer and SArena_Release frees all of it.
// ============================================================================================

enum class SArenaTrim : u8
{
    Keep,     // Reset keeps every committed page, for an arena that fills again at once.
    Adaptive, // Reset trims to the recent peak plus headroom, as a frame arena wants.
    Decommit, // Reset gives every page back.
};

namespace SArenaFlag
{
    constexpr u32 NoPoison = 1u << 0;  // Debug builds don't fill what PopTo and Reset free.
    constexpr u32 Untracked = 1u << 1; // Left out of SArena_CheckNoneLive, as a thread's scratch is.
}

struct SArenaDesc
{
    const char* Name = nullptr; // Names the arena in failures and leak reports. Must outlive it.
    size_t Reserve = 0;         // 0 reserves 1 GB. Reserving costs time with its size, so ask for more only when needed.
    SArenaTrim Trim = SArenaTrim::Keep;
    size_t RetainFloor = 256 * 1024;  // Adaptive: never trims below this.
    size_t TrimMinimum = 1024 * 1024; // Adaptive: doesn't trim for less than this.
    // Debug builds only: Reset decommits everything and moves the start, so a pointer kept past it
    // faults; the crash report describes such a fault with this text, which must outlive the arena.
    const char* GuardResets = nullptr;
    u32 Flags = 0;
};

struct SArenaRetentionState
{
    static constexpr u32 HistoryCapacity = 120;
    size_t PeakHistory[HistoryCapacity] = {};
    u32 HistoryIndex = 0;
    u32 HistoryCount = 0;
};

// Kept to one cache line, as structs embed arenas by value. What only slow paths read lives
// elsewhere: the name in the table of live arenas, a created arena's trim settings in its header
// page.
struct SArena
{
    void* Base;
    size_t Reserved;
    size_t Committed;
    size_t Used;
    size_t PeakUsed;           // Updated when Used goes down; SArena_Peak includes what is in use now.
    void* GuardBase = nullptr; // A guarded arena's first usable byte; Base moves on from it.
    u32 Id = 0;                // Tells this arena from a later one at the same address.
    u32 Status = 0;            // Internal: an open SArena_BeginWrite, and in debug builds a call in progress.
    u8 Flags = 0;              // SArenaFlag
    SArenaTrim Trim = SArenaTrim::Keep;
    u8 SelfHosted = 0; // Created: its header page comes before Base.
};

static_assert(sizeof(SArena) <= 64, "SArena fits in one cache line");

SArena* SArena_Create(const SArenaDesc& desc = {});
// Null is fine, and so is an arena made by value that was released already: its struct is zeroed.
// A created arena's pointer is gone once released, as its header was in the memory given back.
void SArena_Release(SArena* a);
void SArena_Reset(SArena* a);   // applies the arena's Trim
void SArena_Trim(SArena* a, size_t keepCommittedBytes);

inline size_t SArena_Peak(const SArena* a) { return a->Used > a->PeakUsed ? a->Used : a->PeakUsed; }

namespace SArenaInternal
{
    void* AllocSlow(SArena* a, size_t size, size_t alignment);
    [[noreturn]] void FailCount(const SArena* a, size_t count, size_t size);
    // SArena::Status: the low 16 bits count calls in progress (debug builds), this bit an open write.
    constexpr u32 c_statusWriting = 1u << 16;
#if defined(_DEBUG)
    void Enter(SArena* a, size_t alignment);
    void Leave(SArena* a);
#endif
}

// ---- Allocation. Zero bytes is allowed. Alignment applies to the address, so any power of two
// works.

S_FORCEINLINE void* SArena_AllocNoZero(SArena* a, size_t size, size_t alignment)
{
#if defined(_DEBUG)
    SArenaInternal::Enter(a, alignment);
#endif
    const uintptr_t base = (uintptr_t)a->Base;
    const size_t offset = (size_t)(((base + a->Used + alignment - 1) & ~(uintptr_t)(alignment - 1)) - base);
    void* result;
    if (offset <= a->Committed && size <= a->Committed - offset) [[likely]]
    {
        a->Used = offset + size;
        result = (void*)(base + offset);
    }
    else
    {
        result = SArenaInternal::AllocSlow(a, size, alignment);
    }
#if defined(_DEBUG)
    SArenaInternal::Leave(a);
#endif
    return result;
}

// Doesn't zero: use SArena_Push and SArena_PushArray for zeroed memory.
S_FORCEINLINE void* SArena_Alloc(SArena* a, size_t size, size_t alignment) { return SArena_AllocNoZero(a, size, alignment); }

template <typename T> T* SArena_Push(SArena* a) { return (T*)memset(SArena_AllocNoZero(a, sizeof(T), alignof(T)), 0, sizeof(T)); }

// A count that would overflow fails, naming the arena, rather than allocating a short block.
template <typename T> T* SArena_PushArrayNoZero(SArena* a, size_t count)
{
    if (count > SIZE_MAX / sizeof(T)) SArenaInternal::FailCount(a, count, sizeof(T));
    return (T*)SArena_AllocNoZero(a, count * sizeof(T), alignof(T));
}

template <typename T> T* SArena_PushArray(SArena* a, size_t count)
{
    T* result = SArena_PushArrayNoZero<T>(a, count);
    memset(result, 0, count * sizeof(T));
    return result;
}

template <typename T> T* SArena_PushCopy(SArena* a, const T* source, size_t count)
{
    T* result = SArena_PushArrayNoZero<T>(a, count);
    if (count) memcpy(result, source, count * sizeof(T));
    return result;
}

#define SArena_PushStruct(arena, s) (s*)SArena_Alloc(arena, sizeof(s), alignof(s))
#define SArena_PushAndZeroStruct(arena, s) (s*)memset(SArena_Alloc(arena, sizeof(s), alignof(s)), 0, sizeof(s))

// Grows or shrinks the arena's most recent allocation in place. False, changing nothing, when
// `block` isn't the most recent allocation or the reservation can't hold `newSize`.
bool SArena_Extend(SArena* a, void* block, size_t oldSize, size_t newSize);

// ---- Marks.

struct SArenaMark
{
    SArena* Arena;
    size_t Used;
};

inline SArenaMark SArena_Mark(SArena* a) { return { a, a->Used }; }

// Frees everything allocated since the mark. Debug builds fill it, and fail for a mark that is
// above what the arena holds: something freed below it in the meantime.
void SArena_PopTo(SArenaMark mark);

// Pops to where the arena was when the scope began, on every way out of it.
struct SArenaScope
{
    SArenaMark Mark;
    explicit SArenaScope(SArena* a) : Mark(SArena_Mark(a)) {}
    ~SArenaScope() { SArena_PopTo(Mark); }
    SArenaScope(const SArenaScope&) = delete;
    SArenaScope& operator=(const SArenaScope&) = delete;
    SArena* Arena() const { return Mark.Arena; }
    operator SArena*() const { return Mark.Arena; }
};

// One of the thread's two scratch arenas, inside a scope. Pass the arena results go to, so the
// scratch is never the same one: `SArenaScope scratch = SArena_Scratch(outArena);`
SArenaScope SArena_Scratch(const SArena* avoid = nullptr);

// ---- Writing into the tail, for a stream of unknown length that must end up contiguous. Nothing
// else may allocate from the arena between BeginWrite and EndWrite; debug builds check.

struct SArenaTail
{
    u8* Data;
    size_t Available; // at least minBytes, more when that much is committed already
};

SArenaTail SArena_BeginWrite(SArena* a, size_t minBytes);
void SArena_EndWrite(SArena* a, size_t bytesWritten);
inline bool SArena_IsWriting(const SArena* a) { return (a->Status & SArenaInternal::c_statusWriting) != 0; }

// ---- An arena with a lock, for the few filled from several threads at once.

struct SSharedArena
{
    SArena* Arena = nullptr;
    SLock Lock = {};
};

SSharedArena SSharedArena_Make(const SArenaDesc& desc = {});
void SSharedArena_Release(SSharedArena* s); // Clears s; a copy of it would still hold the released arena.
void* SSharedArena_Alloc(SSharedArena* s, size_t size, size_t alignment);

// ---- Accounting. Every arena, made or created, is tracked until it is released.

struct SArenaStats
{
    const char* Name;
    size_t Reserved;
    size_t Used;      // Only for an arena from SArena_Create; 0 otherwise.
    size_t Committed; // Likewise.
};

u32 SArena_LiveCount(); // Untracked arenas aren't counted.
// The most arenas live at once since the last call, which resets it to those live now: how many a
// piece of work held at its peak.
u32 SArena_TakePeakLiveCount();
void SArena_ForEachLive(void (*visit)(const SArenaStats& stats, void* user), void* user);
void SArena_CheckNoneLive(); // Fails, naming them, when tracked arenas are still live.
u32 SArena_LastCreatedId();
void SArena_CheckModuleReleased(const void* moduleBase, u64 moduleSize, u32 createdAfterId);
void SArena_AddCommitted(i64 bytes);
i64 SArena_TotalCommitted();

// ---- Older forms, made by value. They are tracked; name them so a leak report can say which.

SArena SArena_Make(const char* name = nullptr);      // 4 GB
SArena SArena_MakeSmall(const char* name = nullptr); // 64 MB
SArena SArena_MakeWithReserve(size_t reserveBytes, const char* name = nullptr);

void SArena_GuardResets(SArena* a, const char* what);
void SArena_Restore(SArena* a, size_t pos);
void SArena_ResetAndDecommit(SArena* a);
