#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

struct SArena;

// Work counters, read by the automation harness's perf command. They are off unless a harness
// turns them on, and then count the work done on the thread that did: frames, elements built and
// laid out, text shaped, glyphs rasterized, draw calls recorded. A count depends only on what the
// app did, so a test can assert one. Frame timings are kept beside them to report, never to assert:
// they vary between machines and runs.
//
// Off, each count is one branch. Counting state is process-wide; the harness runs one app per
// process.
namespace Perf
{
    enum class Counter : u32
    {
        Frames,
        // Frames that asked for another, in all and by reason.
        Requested,
        RequestedInput,
        RequestedAnimation,
        RequestedLayout,
        RequestedWindow,
        ElementsBuilt,
        // Built with no state from the frame before: new, or back after a frame away.
        ElementsCreated,
        ElementsRetired,
        // Layout sizing an element against an offer, and answering a repeated offer from its cache.
        LayoutComputed,
        LayoutCached,
        // Text the UI asked the renderer to shape, which its own caches did not have.
        TextRequests,
        // Requests the renderer's shape cache did not have either, shaped from scratch.
        TextShaped,
        TextCacheResets,
        GlyphsRasterized,
        DrawCalls,
        DrawInstances,
        DrawPathTriangles,
        Count,
    };

    // What is counted for each element as well, against its id.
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
        // The element's id value.
        u64 Key;
        // A copy of its id text, which outlives the element.
        const SChar* Id;
        u32 Counts[(u32)ElementCounter::Count];
    };

    // The per-element counts, in the order the elements were first counted. Truncated when it filled
    // up and stopped taking new elements.
    struct ElementTable
    {
        const ElementCounts* Entries;
        u32 Count;
        bool Truncated;
    };

    // An element's place in the table, which it keeps from ElementBuilt for layout and render to name it
    // by. NoElement when it has none.
    constexpr u32 NoElement = 0xFFFFFFFFu;

    // Milliseconds one frame took, on the CPU and the GPU.
    struct FrameTiming
    {
        // The whole frame, less the time spent blocked on the GPU or the compositor.
        f32 CpuMs;
        // The app's build.
        f32 BuildMs;
        // Layout's measure and arrange.
        f32 LayoutMs;
        // Recording the frame's draws.
        f32 RenderMs;
        // The GPU's time for a recent frame; 0 until the first result comes back.
        f32 GpuMs;
    };

    namespace Internal
    {
        // Set only on the thread that turned counting on, so no other thread counts.
        inline thread_local bool t_enabled = false;
        extern u64 g_counters[(u32)Counter::Count];
        // The place of the element whose work is being done: built, laid out or drawn.
        extern u32 g_scope;
        void CountScoped(Counter counter, ElementCounter elementCounter);
        void ElementBuilt(u32* place, u64 key, const SChar* id, bool created);
        u32 EnterLayout(u32 place);
    }

    // Turns counting on for the calling thread, or off.
    void Enable(bool enabled);
    inline bool IsEnabled() { return Internal::t_enabled; }

    // Zeroes every count and timing, so what follows is counted from here.
    void Reset();

    inline void Count(Counter counter, u64 n = 1)
    {
        if (Internal::t_enabled) Internal::g_counters[(u32)counter] += n;
    }
    // Counts text work, against the element in scope too.
    inline void CountText(Counter counter)
    {
        if (Internal::t_enabled)
            Internal::CountScoped(counter, counter == Counter::TextShaped ? ElementCounter::TextShaped : ElementCounter::TextRequests);
    }
    u64 Get(Counter counter);

    // An element built, by its id value and id text, which is copied; it is in scope until another one
    // is. place is where the element keeps its place in the table: any value will do at first, and this
    // sets it, so that layout and render can name the element by it for the rest of the frame.
    inline void ElementBuilt(u32* place, u64 key, const SChar* id, bool created)
    {
        if (Internal::t_enabled) Internal::ElementBuilt(place, key, id, created);
    }
    // Layout computing the element at a place, which puts it in scope. Returns the place to restore once done.
    inline u32 EnterLayout(u32 place) { return Internal::t_enabled ? Internal::EnterLayout(place) : NoElement; }
    // Puts the element at a place in scope, or none for NoElement.
    inline void SetScope(u32 place)
    {
        if (Internal::t_enabled) Internal::g_scope = place;
    }

    ElementTable GetElements();
    const ElementCounts* FindElement(u64 key);

    // The UI's layout and render times for the frame under way, kept for EndFrame.
    void RecordUiPhases(f32 layoutMs, f32 renderMs);
    // A finished frame: counts it, keeps its times with the UI's as one sample, and the most frame
    // memory it used.
    void EndFrame(f32 cpuMs, f32 buildMs, f32 gpuMs, u64 frameArenaPeak);
    u64 GetFrameArenaPeak();
    // The kept samples, oldest first: the last few thousand frames at most.
    u32 GetTimings(FrameTiming* out, u32 capacity);

    // Bytes committed to arenas by the whole process, less what these counters and the arenas left
    // out use. Counted on every thread, whether or not counting is on.
    void AddCommitted(i64 bytes);
    u64 GetCommitted();
    // GetCommitted when the counts were last reset.
    u64 GetCommittedAtReset();
    // Leaves an arena out of GetCommitted, or puts it back: one that belongs to whoever reads the
    // counts rather than to the app. A few at most.
    void ExcludeArena(const SArena* arena);
    void IncludeArena(const SArena* arena);
}
