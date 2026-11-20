#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Perf
{
    enum class Counter : u32
    {
        Frames,
        Requested,
        RequestedInput,
        RequestedAnimation,
        RequestedLayout,
        RequestedWindow,
        ElementsBuilt,
        ElementsCreated,
        ElementsRetired,
        LayoutComputed,
        LayoutCached,
        TextRequests,
        TextShaped,
        TextCacheResets,
        GlyphsRasterized,
        DrawCalls,
        DrawInstances,
        DrawPathTriangles,
        Count,
    };

    enum class ElementCounter : u32
    {
        Built,
        Created,
        LayoutComputed,
        TextRequests,
        TextShaped,
        Count,
    };

    struct ElementCounts
    {
        u64 Key;
        const SChar* Id;
        u32 Counts[(u32)ElementCounter::Count];
    };

    struct ElementTable
    {
        const ElementCounts* Entries;
        u32 Count;
        bool Truncated;
    };

    constexpr u32 NoElement = 0xFFFFFFFFu;

    struct FrameTiming
    {
        f32 CpuMs;
        f32 BuildMs;
        f32 LayoutMs;
        f32 RenderMs;
        f32 GpuMs;
    };

    namespace Internal
    {
        // Set only on the thread that turned counting on, so no other thread counts.
        inline thread_local bool t_enabled = false;
        extern u64 g_counters[(u32)Counter::Count];
        extern u32 g_scope;
        void CountScoped(Counter counter, ElementCounter elementCounter);
        void ElementBuilt(u32* place, u64 key, const SChar* id, bool created);
        u32 EnterLayout(u32 place);
    }

    void Enable(bool enabled);
    inline bool IsEnabled() { return Internal::t_enabled; }

    void Reset();

    inline void Count(Counter counter, u64 n = 1)
    {
        if (Internal::t_enabled) Internal::g_counters[(u32)counter] += n;
    }
    inline void CountText(Counter counter)
    {
        if (Internal::t_enabled)
            Internal::CountScoped(counter, counter == Counter::TextShaped ? ElementCounter::TextShaped : ElementCounter::TextRequests);
    }
    u64 Get(Counter counter);

    inline void ElementBuilt(u32* place, u64 key, const SChar* id, bool created)
    {
        if (Internal::t_enabled) Internal::ElementBuilt(place, key, id, created);
    }
    inline u32 EnterLayout(u32 place) { return Internal::t_enabled ? Internal::EnterLayout(place) : NoElement; }
    inline void SetScope(u32 place)
    {
        if (Internal::t_enabled) Internal::g_scope = place;
    }

    ElementTable GetElements();
    const ElementCounts* FindElement(u64 key);

    void RecordUiPhases(f32 layoutMs, f32 renderMs);
    void EndFrame(f32 cpuMs, f32 buildMs, f32 gpuMs, u64 frameArenaPeak);
    u64 GetFrameArenaPeak();
    u32 GetTimings(FrameTiming* out, u32 capacity);

    void AddCommitted(i64 bytes);
    u64 GetCommitted();
    u64 GetCommittedAtReset();
    void ExcludeArena(const SArena* arena);
    void IncludeArena(const SArena* arena);
}
