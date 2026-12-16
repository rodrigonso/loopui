#include "loopui/pch.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/types/arena_internal.h"
#include "loopui/core/types/synchronization.h"
#include <atomic>

namespace
{
    using Perf::ElementCounts;
    using Perf::FrameTiming;
    using Perf::NoElement;

    constexpr u32 c_initialIndexCapacity = 4096;
    constexpr u32 c_maxIndexCapacity = 1u << 18;
    constexpr u32 c_timingCapacity = 4096;

    struct State
    {
        bool Initialized = false;
        SArena* EntryArena = nullptr;
        ElementCounts* Entries = nullptr;
        u32 Count = 0;
        bool Truncated = false;
        SArena* IndexArenas[2] = {};
        u32 IndexArena = 0;
        u32* Index = nullptr;
        u32 IndexCapacity = 0;
        SArena* IdArena = nullptr;

        u64 FrameArenaPeak = 0;
        u64 ShaderTextureBytes = 0;
        u64 ShaderTextureBytesPeak = 0;

        f32 PendingLayoutMs = 0;
        f32 PendingRenderMs = 0;
        FrameTiming Timings[c_timingCapacity] = {};
        u32 TimingNext = 0;
        u32 TimingCount = 0;

        u64 CommittedAtReset = 0;
    };

    State g_state;

    constexpr u32 c_maxExcluded = 32;
    const SArena* g_excluded[c_maxExcluded] = {};
    u32 g_excludedCount = 0;

    inline u64 Mix(u64 key)
    {
        key ^= key >> 33;
        key *= 0xff51afd7ed558ccdULL;
        key ^= key >> 33;
        return key;
    }

    u32* Probe(u64 key)
    {
        const u32 mask = g_state.IndexCapacity - 1;
        for (u32 at = (u32)Mix(key) & mask;; at = (at + 1) & mask)
        {
            u32* slot = &g_state.Index[at];
            if (*slot == 0 || g_state.Entries[*slot - 1].Key == key) return slot;
        }
    }

    void BuildIndex(u32 capacity)
    {
        g_state.IndexArena ^= 1;
        SArena* arena = g_state.IndexArenas[g_state.IndexArena];
        SArena_Reset(arena);
        g_state.Index = SArena_PushArray<u32>(arena, capacity);
        g_state.IndexCapacity = capacity;
        for (u32 i = 0; i < g_state.Count; i++) *Probe(g_state.Entries[i].Key) = i + 1;
    }

    void EnsureInitialized()
    {
        if (g_state.Initialized) return;
        g_state.Initialized = true;
        // They last the process, so they are left out of the live-arena check.
        for (SArena** arena : { &g_state.EntryArena, &g_state.IndexArenas[0], &g_state.IndexArenas[1], &g_state.IdArena })
        {
            *arena = SArena_Create({ .Name = "perf", .Flags = SArenaFlag::Untracked });
            Perf::ExcludeArena(*arena);
        }
        BuildIndex(c_initialIndexCapacity);
    }

    const SChar* CopyId(const SChar* id)
    {
        if (!id) return nullptr;
        u32 length = SStr_Length(id);
        SChar* copy = SArena_PushArrayRaw<SChar>(g_state.IdArena, (size_t)length + 1);
        SStr_CopyRaw(copy, id, length);
        copy[length] = 0;
        return copy;
    }

    u32 Place(u32 known, u64 key, const SChar* id)
    {
        if (known < g_state.Count && g_state.Entries[known].Key == key) return known;
        if (key == 0) return NoElement;

        u32* indexSlot = Probe(key);
        if (*indexSlot) return *indexSlot - 1;
        if ((g_state.Count + 1) * 2 > g_state.IndexCapacity)
        {
            if (g_state.IndexCapacity >= c_maxIndexCapacity)
            {
                g_state.Truncated = true;
                return NoElement;
            }
            BuildIndex(g_state.IndexCapacity * 2);
            indexSlot = Probe(key);
        }
        ElementCounts* entry = SArena_Push<ElementCounts>(g_state.EntryArena);
        if (g_state.Count == 0) g_state.Entries = entry;
        S_FAIL_IF(entry != g_state.Entries + g_state.Count);
        entry->Key = key;
        entry->Id = CopyId(id);
        *indexSlot = ++g_state.Count;
        return g_state.Count - 1;
    }
}

namespace Perf::Internal
{
    std::atomic<u64> g_enabledThread{ 0 };
    u64 g_counters[(u32)Counter::Count] = {};
    u32 g_scope = NoElement;

    S_FORCEINLINE bool EnabledOnThisThread()
    {
        const u64 owner = g_enabledThread.load(std::memory_order_relaxed);
        return owner != 0 && owner == SCurrentThreadId();
    }

    void CountScoped(Counter counter, ElementCounter elementCounter)
    {
        g_counters[(u32)counter]++;
        if (g_scope < g_state.Count) g_state.Entries[g_scope].Counts[(u32)elementCounter]++;
    }
}

void Perf::Enable(bool enabled)
{
    if (enabled)
    {
        EnsureInitialized();
        Internal::g_enabledThread.store(SCurrentThreadId(), std::memory_order_relaxed);
    }
    else if (Internal::g_enabledThread.load(std::memory_order_relaxed) == SCurrentThreadId())
    {
        Internal::g_enabledThread.store(0, std::memory_order_relaxed);
    }
}

bool Perf::IsEnabled() { return Internal::EnabledOnThisThread(); }

void Perf::Count(Counter counter, u64 n)
{
    if (Internal::EnabledOnThisThread()) Internal::g_counters[(u32)counter] += n;
}

void Perf::CountText(Counter counter)
{
    if (Internal::EnabledOnThisThread())
        Internal::CountScoped(counter, counter == Counter::TextShaped ? ElementCounter::TextShaped : ElementCounter::TextRequests);
}

void Perf::ElementBuilt(u32* place, u64 key, const SChar* id, bool created)
{
    if (!Internal::EnabledOnThisThread()) return;
    Internal::g_counters[(u32)Counter::ElementsBuilt]++;
    Internal::g_counters[(u32)Counter::ElementsCreated] += created;
    const u32 slot = *place = Place(*place, key, id);
    if (slot == NoElement) return;
    u32* counts = g_state.Entries[slot].Counts;
    counts[(u32)ElementCounter::Built]++;
    counts[(u32)ElementCounter::Created] += created;
}

u32 Perf::EnterLayout(u32 place)
{
    if (!Internal::EnabledOnThisThread()) return NoElement;
    const u32 previous = Internal::g_scope;
    Internal::g_scope = place;
    if (place < g_state.Count) g_state.Entries[place].Counts[(u32)ElementCounter::LayoutComputed]++;
    return previous;
}

u32 Perf::SetScope(u32 place)
{
    if (!Internal::EnabledOnThisThread()) return NoElement;
    const u32 previous = Internal::g_scope;
    Internal::g_scope = place;
    return previous;
}

void Perf::Reset()
{
    EnsureInitialized();
    memset(Internal::g_counters, 0, sizeof(Internal::g_counters));
    Internal::g_scope = NoElement;

    SArena_Reset(g_state.IdArena);
    SArena_Reset(g_state.EntryArena);
    memset(g_state.Index, 0, sizeof(u32) * g_state.IndexCapacity);
    g_state.Count = 0;
    g_state.Truncated = false;

    g_state.FrameArenaPeak = 0;
    // Reset the measurement interval, not the renderer's texture pool.
    g_state.ShaderTextureBytesPeak = g_state.ShaderTextureBytes;
    g_state.PendingLayoutMs = 0;
    g_state.PendingRenderMs = 0;
    g_state.TimingNext = 0;
    g_state.TimingCount = 0;
    g_state.CommittedAtReset = GetCommitted();
}

u64 Perf::Get(Counter counter) { return Internal::g_counters[(u32)counter]; }

Perf::ElementTable Perf::GetElements()
{
    return { g_state.Entries, g_state.Count, g_state.Truncated };
}

const Perf::ElementCounts* Perf::FindElement(u64 key)
{
    if (key == 0 || !g_state.Index) return nullptr;
    const u32 entry = *Probe(key);
    return entry ? &g_state.Entries[entry - 1] : nullptr;
}

u64 Perf::GetFrameArenaPeak() { return g_state.FrameArenaPeak; }

void Perf::ShaderSurfaceCreated(u64 bytes)
{
    g_state.ShaderTextureBytes += bytes;
    if (!Internal::EnabledOnThisThread()) return;
    Internal::g_counters[(u32)Counter::ShaderSurfaceCreates]++;
    if (g_state.ShaderTextureBytes > g_state.ShaderTextureBytesPeak)
        g_state.ShaderTextureBytesPeak = g_state.ShaderTextureBytes;
}

void Perf::ShaderSurfaceReleased(u64 bytes)
{
    S_FAIL_IF(bytes > g_state.ShaderTextureBytes);
    g_state.ShaderTextureBytes -= bytes;
    Count(Counter::ShaderSurfaceReleases);
}

u64 Perf::GetShaderTextureBytes() { return g_state.ShaderTextureBytes; }
u64 Perf::GetShaderTextureBytesPeak() { return g_state.ShaderTextureBytesPeak; }

void Perf::RecordUiPhases(f32 layoutMs, f32 renderMs)
{
    if (!Internal::EnabledOnThisThread()) return;
    g_state.PendingLayoutMs = layoutMs;
    g_state.PendingRenderMs = renderMs;
}

void Perf::EndFrame(f32 cpuMs, f32 buildMs, f32 gpuMs, u64 frameArenaPeak)
{
    if (!Internal::EnabledOnThisThread()) return;
    Internal::g_counters[(u32)Counter::Frames]++;
    if (frameArenaPeak > g_state.FrameArenaPeak) g_state.FrameArenaPeak = frameArenaPeak;
    g_state.Timings[g_state.TimingNext] = { cpuMs, buildMs, g_state.PendingLayoutMs, g_state.PendingRenderMs, gpuMs };
    g_state.PendingLayoutMs = 0;
    g_state.PendingRenderMs = 0;
    g_state.TimingNext = (g_state.TimingNext + 1) % c_timingCapacity;
    if (g_state.TimingCount < c_timingCapacity) g_state.TimingCount++;
}

u32 Perf::GetTimings(FrameTiming* out, u32 capacity)
{
    const u32 count = g_state.TimingCount < capacity ? g_state.TimingCount : capacity;
    const u32 first = g_state.TimingNext + c_timingCapacity - count;
    for (u32 i = 0; i < count; i++) out[i] = g_state.Timings[(first + i) % c_timingCapacity];
    return count;
}

u64 Perf::GetCommitted()
{
    i64 committed = SArena_TotalCommitted();
    for (u32 i = 0; i < g_excludedCount; ++i) committed -= (i64)SArena_CommittedBytes(g_excluded[i]);
    return committed > 0 ? (u64)committed : 0;
}

u64 Perf::GetCommittedAtReset() { return g_state.CommittedAtReset; }

void Perf::ExcludeArena(const SArena* arena)
{
    if (g_excludedCount < c_maxExcluded) g_excluded[g_excludedCount++] = arena;
}

void Perf::IncludeArena(const SArena* arena)
{
    for (u32 i = 0; i < g_excludedCount; ++i)
    {
        if (g_excluded[i] != arena) continue;
        g_excluded[i] = g_excluded[--g_excludedCount];
        return;
    }
}
