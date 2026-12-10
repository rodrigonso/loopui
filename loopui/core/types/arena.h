#pragma once
#include <cstddef>
#include <new>
#include <stdint.h>
#include <string.h>
#include <type_traits>
#include "loopui/core/compiler.h"
#include "loopui/core/types/basictypes.h"

enum class SArenaTrim : u8
{
    Keep,
    Adaptive,
    Decommit,
};

namespace SArenaFlag
{
    constexpr u32 NoPoison = 1u << 0;
    constexpr u32 Untracked = 1u << 1;
}

struct SArenaDesc
{
    const char* Name = nullptr; // Must outlive the arena.
    size_t Reserve = 0;         // 0 defaults to 1 GB.
    SArenaTrim Trim = SArenaTrim::Keep;
    size_t RetainFloor = 256 * 1024;
    size_t TrimMinimum = 1024 * 1024;
    const char* GuardResets = nullptr; // Debug only; must outlive the arena.
    u32 Flags = 0;
};

namespace SArenaInternal
{
    struct Header;
}

struct SArena
{
    void* Base = nullptr;
    size_t Reserved = 0;
    size_t Committed = 0;
    size_t Used = 0;
    size_t PeakUsed = 0;
    void* GuardBase = nullptr;
    u32 Id = 0;
    u32 Status = 0;
    u8 Flags = 0;
    SArenaTrim Trim = SArenaTrim::Keep;

    SArena(const SArena&) = delete;
    SArena& operator=(const SArena&) = delete;
    SArena(SArena&&) = delete;
    SArena& operator=(SArena&&) = delete;

private:
    SArena() = default;
    friend struct SArenaInternal::Header;
};

static_assert(sizeof(SArena) <= 64, "SArena fits in one cache line");

SArena* SArena_Create(const SArenaDesc& desc = {});
void SArena_Release(SArena* a);
void SArena_Reset(SArena* a);
void SArena_Trim(SArena* a, size_t keepCommittedBytes);

inline size_t SArena_Peak(const SArena* a) { return a->Used > a->PeakUsed ? a->Used : a->PeakUsed; }

namespace SArenaInternal
{
    void* AllocSlow(SArena* a, size_t size, size_t alignment);
    [[noreturn]] void FailCount(const SArena* a, size_t count, size_t size);
    constexpr u32 c_statusWriting = 1u << 16;
    constexpr u8 c_poisonByte = 0xCD;
#if defined(_DEBUG)
    void Enter(SArena* a, size_t alignment);
    void Leave(SArena* a);
#endif

    S_FORCEINLINE void* Alloc(SArena* a, size_t size, size_t alignment)
    {
#if defined(_DEBUG)
        Enter(a, alignment);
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
            result = AllocSlow(a, size, alignment);
        }
#if defined(_DEBUG)
        Leave(a);
#endif
        return result;
    }
}

S_FORCEINLINE void* SArena_AllocRaw(SArena* a, size_t size, size_t alignment = alignof(std::max_align_t))
{
    void* result = SArenaInternal::Alloc(a, size, alignment);
#if defined(_DEBUG)
    if (size && !(a->Flags & SArenaFlag::NoPoison)) memset(result, SArenaInternal::c_poisonByte, size);
#endif
    return result;
}

bool SArena_Extend(SArena* a, void* block, size_t oldSize, size_t newSize);

template <typename T, typename... Args>
T* SArena_Push(SArena* a, Args&&... args)
{
    static_assert(std::is_trivially_destructible_v<T>, "SArena does not run destructors");
    void* mem = SArenaInternal::Alloc(a, sizeof(T), alignof(T));
    memset(mem, 0, sizeof(T));
    if constexpr (sizeof...(Args) == 0)
        return new (mem) T;
    else
        return new (mem) T{ static_cast<Args&&>(args)... };
}

template <typename T>
T* SArena_PushArray(SArena* a, size_t count)
{
    static_assert(std::is_trivially_destructible_v<T>, "SArena does not run destructors");
    if (count > SIZE_MAX / sizeof(T)) SArenaInternal::FailCount(a, count, sizeof(T));
    void* mem = SArenaInternal::Alloc(a, count * sizeof(T), alignof(T));
    if (count) memset(mem, 0, count * sizeof(T));
    T* result = (T*)mem;
    if constexpr (!std::is_trivially_default_constructible_v<T>)
    {
        for (size_t i = 0; i < count; i++) new (result + i) T;
    }
    return result;
}

template <typename T>
T* SArena_PushArrayRaw(SArena* a, size_t count)
{
    static_assert(std::is_trivially_destructible_v<T>, "SArena does not run destructors");
    static_assert(std::is_trivially_copyable_v<T>, "SArena_PushArrayRaw requires a trivially copyable type");
    if (count > SIZE_MAX / sizeof(T)) SArenaInternal::FailCount(a, count, sizeof(T));
    return (T*)SArena_AllocRaw(a, count * sizeof(T), alignof(T));
}

template <typename T>
T* SArena_PushCopy(SArena* a, const T* source, size_t count)
{
    static_assert(std::is_trivially_destructible_v<T>, "SArena does not run destructors");
    static_assert(std::is_trivially_copyable_v<T>, "SArena_PushCopy requires a trivially copyable type");
    if (count > SIZE_MAX / sizeof(T)) SArenaInternal::FailCount(a, count, sizeof(T));
    T* result = (T*)SArenaInternal::Alloc(a, count * sizeof(T), alignof(T));
    if (count) memcpy(result, source, count * sizeof(T));
    return result;
}

struct SArenaMark
{
    SArena* Arena;
    size_t Used;
};

inline SArenaMark SArena_Mark(SArena* a) { return { a, a->Used }; }
void SArena_PopTo(SArenaMark mark);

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

// Pass the output arena so scratch never aliases it.
SArenaScope SArena_Scratch(const SArena* avoid = nullptr);

struct SArenaTail
{
    u8* Data;
    size_t Available;
};

SArenaTail SArena_BeginWrite(SArena* a, size_t minBytes);
void SArena_EndWrite(SArena* a, size_t bytesWritten);
inline bool SArena_IsWriting(const SArena* a) { return (a->Status & SArenaInternal::c_statusWriting) != 0; }

struct SArenaStats
{
    const char* Name;
    size_t Reserved;
    size_t Used;
    size_t Committed;
};

u32 SArena_LiveCount();
void SArena_ForEachLive(void (*visit)(const SArenaStats& stats, void* user), void* user);
