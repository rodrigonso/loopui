#include "loopui/pch.h"
#include "loopui/ui/components/collections/virtualization_core.h"

#include <string.h>

namespace UI::VirtualizationCore
{
    struct State
    {
        SArena Arena = {};

        // 1-indexed Fenwick tree over Extents.
        f32* Tree = nullptr;
        f32* Extents = nullptr;
        Quality* Qualities = nullptr;

        i64 ItemCount = 0;
        i64 HighWater = 0;
        i64 Capacity = 0;
    };

    namespace
    {
        u32 NextPowerOfTwo(u32 value)
        {
            u32 result = 1;
            while (result < value && result < (1u << 31)) result <<= 1;
            return result;
        }

        f32 SanitizeExtent(f32 extent) { return (extent > 0.0f && isfinite(extent)) ? extent : 0.0f; }

        void BITAdd(State* state, i64 index, f32 delta)
        {
            for (i64 i = index + 1; i <= state->Capacity; i += i & (-i)) state->Tree[i] += delta;
        }

        f32 BITPrefixSum(const State* state, i64 count)
        {
            count = max(0LL, min(count, state->ItemCount));
            f32 sum = 0.0f;
            for (i64 i = count; i > 0; i -= i & (-i)) sum += state->Tree[i];
            return sum;
        }

        void EnsureCapacity(State* state, i64 needed)
        {
            if (needed <= state->Capacity) return;

            const i64 newCapacity = (i64)NextPowerOfTwo((u32)max(16LL, needed));
            SArena grown = SArena_MakeSmall();

            f32* newExtents = (f32*)SArena_Alloc(&grown, sizeof(f32) * (size_t)newCapacity, alignof(f32));
            Quality* newQualities = (Quality*)SArena_Alloc(&grown, sizeof(Quality) * (size_t)newCapacity, alignof(Quality));
            f32* newTree = (f32*)SArena_Alloc(&grown, sizeof(f32) * (size_t)(newCapacity + 1), alignof(f32));

            memset(newExtents, 0, sizeof(f32) * (size_t)newCapacity);
            memset(newQualities, 0, sizeof(Quality) * (size_t)newCapacity);
            memset(newTree, 0, sizeof(f32) * (size_t)(newCapacity + 1));

            if (state->HighWater > 0)
            {
                memcpy(newExtents, state->Extents, sizeof(f32) * (size_t)state->HighWater);
                memcpy(newQualities, state->Qualities, sizeof(Quality) * (size_t)state->HighWater);

                for (i64 i = 1; i <= state->HighWater; i++) newTree[i] += newExtents[i - 1];
                for (i64 i = 1; i <= newCapacity; i++)
                {
                    const i64 parent = i + (i & (-i));
                    if (parent <= newCapacity) newTree[parent] += newTree[i];
                }
            }

            if (state->Arena.Base) SArena_Release(&state->Arena);
            state->Arena = grown;
            state->Extents = newExtents;
            state->Qualities = newQualities;
            state->Tree = newTree;
            state->Capacity = newCapacity;
        }
    }

    State* MakeState(SArena* arena) { return SArena_PushAndZeroStruct(arena, State); }

    void ReleaseState(State* state)
    {
        if (!state) return;
        Reset(state);
    }

    void Reset(State* state)
    {
        if (!state) return;
        if (state->Arena.Base) SArena_Release(&state->Arena);
        state->Tree = nullptr;
        state->Extents = nullptr;
        state->Qualities = nullptr;
        state->ItemCount = 0;
        state->HighWater = 0;
        state->Capacity = 0;
    }

    Range SyncCount(State* state, i64 itemCount, f32 defaultExtent)
    {
        if (!state) return {};
        itemCount = max(0LL, itemCount);

        Range freshlyInitialized = {};
        if (itemCount > state->HighWater)
        {
            EnsureCapacity(state, itemCount);

            const f32 clampedDefault = SanitizeExtent(defaultExtent);
            freshlyInitialized = { state->HighWater, itemCount };
            for (i64 index = state->HighWater; index < itemCount; index++)
            {
                state->Extents[index] = clampedDefault;
                state->Qualities[index] = Quality::Estimated;
                if (clampedDefault != 0.0f) BITAdd(state, index, clampedDefault);
            }
            state->HighWater = itemCount;
        }

        state->ItemCount = itemCount;
        return freshlyInitialized;
    }

    i64 ItemCount(const State* state) { return state ? state->ItemCount : 0; }

    bool SetExtent(State* state, i64 index, f32 extent, Quality quality)
    {
        if (!state || index < 0 || index >= state->ItemCount) return false;

        const f32 clamped = SanitizeExtent(extent);
        if (state->Extents[index] == clamped && state->Qualities[index] == quality) return false;

        const f32 delta = clamped - state->Extents[index];
        if (delta != 0.0f) BITAdd(state, index, delta);
        state->Extents[index] = clamped;
        state->Qualities[index] = quality;
        return true;
    }

    Metric GetMetric(const State* state, i64 index)
    {
        if (!state || index < 0 || index >= state->ItemCount) return {};
        return { state->Extents[index], state->Qualities[index] };
    }

    f32 GetExtent(const State* state, i64 index)
    {
        if (!state || index < 0 || index >= state->ItemCount) return 0.0f;
        return state->Extents[index];
    }

    f32 RangeExtent(const State* state, i64 first, i64 last)
    {
        if (!state) return 0.0f;
        first = max(0LL, min(first, state->ItemCount));
        last = max(first, min(last, state->ItemCount));
        return BITPrefixSum(state, last) - BITPrefixSum(state, first);
    }

    f32 ItemStart(const State* state, i64 index) { return state ? BITPrefixSum(state, index) : 0.0f; }

    f32 ContentExtent(const State* state) { return state ? BITPrefixSum(state, state->ItemCount) : 0.0f; }

    i64 ItemAtPixel(const State* state, f32 pixel)
    {
        if (!state || state->ItemCount <= 0) return 0;

        const i64 n = state->ItemCount;
        const f32 target = max(0.0f, pixel);

        i64 pos = 0;
        f32 remaining = target;
        i64 step = 1;
        while (step * 2 <= n) step *= 2;
        for (; step > 0; step >>= 1)
        {
            const i64 next = pos + step;
            if (next <= n && state->Tree[next] <= remaining)
            {
                pos = next;
                remaining -= state->Tree[next];
            }
        }
        return min(pos, n - 1);
    }

    namespace
    {
        f32 ScrollRowExtent(i64 index, void* context) { return GetExtent((const State*)context, index); }
        f32 ScrollRowStart(i64 index, void* context) { return ItemStart((const State*)context, index); }
        i64 ScrollRowAtPixel(f32 pixel, void* context) { return ItemAtPixel((const State*)context, pixel); }
    }

    ScrollCore::Metrics MakeScrollMetrics(const State* state, f32 viewportExtent)
    {
        ScrollCore::Metrics metrics = {};
        metrics.RowCount = ItemCount(state);
        metrics.ViewportExtent = viewportExtent;
        metrics.RowExtent = ScrollRowExtent;
        metrics.RowStart = ScrollRowStart;
        metrics.RowAtPixel = ScrollRowAtPixel;
        metrics.Context = (void*)state;
        return metrics;
    }

    namespace
    {
        // ItemAtPixel includes an item whose start equals the exclusive edge.
        i64 LastItemBefore(const State* state, f32 exclusivePixel)
        {
            i64 index = ItemAtPixel(state, exclusivePixel);
            if (index > 0 && ItemStart(state, index) >= exclusivePixel) index--;
            return index;
        }
    }

    Resolved Resolve(const State* state, ScrollCore::Pt pt, f32 viewportExtent, f32 overdrawPixels)
    {
        Resolved result;
        const i64 count = state ? state->ItemCount : 0;
        if (count <= 0) return result;

        if (viewportExtent <= 0.0f || ContentExtent(state) <= 0.0f)
        {
            const Window capped = { 0, min(count, c_unmeasuredViewportItemCap), 0.0f };
            result.Visible = capped;
            result.Build = capped;
            return result;
        }

        const ScrollCore::Metrics metrics = MakeScrollMetrics(state, viewportExtent);
        const ScrollCore::Pt anchored = ScrollCore::Clamp(metrics, pt);
        const f32 anchorPixel = ScrollCore::ToPixels(metrics, anchored);

        result.Visible.First = anchored.Idx;
        result.Visible.OffsetPixels = anchored.Off;
        result.Visible.Last = min(count, LastItemBefore(state, anchorPixel + viewportExtent) + 1);
        if (result.Visible.Last <= result.Visible.First) result.Visible.Last = min(count, result.Visible.First + 1);

        if (overdrawPixels > 0.0f)
        {
            const f32 buildTop = max(0.0f, anchorPixel - overdrawPixels);
            result.Build.First = ItemAtPixel(state, buildTop);
            result.Build.Last = min(count, LastItemBefore(state, anchorPixel + viewportExtent + overdrawPixels) + 1);
            if (result.Build.Last <= result.Build.First) result.Build.Last = min(count, result.Build.First + 1);
        }
        else
        {
            result.Build.First = result.Visible.First;
            result.Build.Last = result.Visible.Last;
        }
        result.Build.OffsetPixels = ItemStart(state, result.Build.First);

        return result;
    }
}
