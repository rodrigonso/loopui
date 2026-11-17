#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/ui/components/scroll_core.h"

// Retained variable extents and viewport resolution for one-dimensional content.
namespace UI::VirtualizationCore
{
    enum class Quality : u8
    {
        Estimated = 0,
        Exact
    };

    struct Metric
    {
        f32 Extent = 0.0f;
        Quality MetricQuality = Quality::Estimated;
    };

    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    void Reset(State* state);

    struct Range
    {
        i64 First = 0;
        i64 Last = 0; // exclusive
    };

    // Returns the newly initialized range. Truncated metrics remain available if regrown.
    Range SyncCount(State* state, i64 itemCount, f32 defaultExtent);

    i64 ItemCount(const State* state);

    // Returns whether the extent or quality changed.
    bool SetExtent(State* state, i64 index, f32 extent, Quality quality = Quality::Exact);

    Metric GetMetric(const State* state, i64 index);
    f32 GetExtent(const State* state, i64 index);

    f32 RangeExtent(const State* state, i64 first, i64 last);
    f32 ItemStart(const State* state, i64 index);
    f32 ContentExtent(const State* state);
    i64 ItemAtPixel(const State* state, f32 pixel);

    ScrollCore::Metrics MakeScrollMetrics(const State* state, f32 viewportExtent);

    struct Window
    {
        i64 First = 0;
        i64 Last = 0; // exclusive
        // Visible: offset into First. Build: absolute start of First.
        f32 OffsetPixels = 0.0f;
    };

    struct Resolved
    {
        Window Visible = {};
        Window Build = {};
    };

    constexpr i64 c_unmeasuredViewportItemCap = 64;

    // Resolves visible and overdraw windows around an item-plus-offset scroll anchor.
    Resolved Resolve(const State* state, ScrollCore::Pt pt, f32 viewportExtent, f32 overdrawPixels = 0.0f);
}
