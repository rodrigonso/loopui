#include "loopui/pch.h"
#include "loopui/ui/components/collections/virtualization_core.h"

#include <string.h>

namespace UI::VirtualizationCore
{
    struct State
    {
        SArena* Arena = nullptr;

        f64* Tree = nullptr;
        f32* Extents = nullptr;

        i64 ItemCount = 0;
        i64 HighWater = 0;
        i64 Capacity = 0;
    };

    namespace
    {
        i64 NextPowerOfTwo(i64 value)
        {
            i64 result = 1;
            while (result < value) result <<= 1;
            return result;
        }

        f32 SanitizeExtent(f32 extent) { return (extent > 0.0f && isfinite(extent)) ? extent : 0.0f; }

        void BITAdd(State* state, i64 index, f64 delta)
        {
            for (i64 i = index + 1; i <= state->Capacity; i += i & (-i)) state->Tree[i] += delta;
        }

        void RebuildTree(State* state)
        {
            if (state->Capacity <= 0) return;
            memset(state->Tree, 0, sizeof(f64) * (size_t)(state->Capacity + 1));
            for (i64 i = 1; i <= state->HighWater; i++) state->Tree[i] += (f64)state->Extents[i - 1];
            for (i64 i = 1; i <= state->Capacity; i++)
            {
                const i64 parent = i + (i & (-i));
                if (parent <= state->Capacity) state->Tree[parent] += state->Tree[i];
            }
        }

        f64 BITPrefixSum(const State* state, i64 count)
        {
            count = max(0LL, min(count, state->ItemCount));
            f64 sum = 0.0;
            for (i64 i = count; i > 0; i -= i & (-i)) sum += state->Tree[i];
            return sum;
        }

        // The tree is rebuilt at the new size, in a new arena, from the extents.
        void EnsureCapacity(State* state, i64 needed)
        {
            if (needed <= state->Capacity) return;

            const i64 newCapacity = NextPowerOfTwo(max(16LL, needed));
            SArena* grown = SArena_Create({ .Name = "list extents" });
            f32* newExtents = SArena_PushArray<f32>(grown, (size_t)newCapacity);
            f64* newTree = SArena_PushArray<f64>(grown, (size_t)newCapacity + 1);

            if (state->HighWater > 0)
            {
                memcpy(newExtents, state->Extents, sizeof(f32) * (size_t)state->HighWater);
            }

            SArena_Release(state->Arena);
            state->Arena = grown;
            state->Extents = newExtents;
            state->Tree = newTree;
            state->Capacity = newCapacity;
            if (state->HighWater > 0) RebuildTree(state);
        }

        f32 GetExtent(const State* state, i64 index)
        {
            if (!state || index < 0 || index >= state->ItemCount) return 0.0f;
            return state->Extents[index];
        }
    }

    State* MakeState(SArena* arena)
    {
        State* state = SArena_Push<State>(arena);
        *state = {};
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        SArena_Release(state->Arena);
        *state = {};
    }

    void SyncCount(State* state, i64 itemCount, f32 defaultExtent)
    {
        if (!state) return;
        itemCount = max(0LL, itemCount);

        if (itemCount < state->HighWater)
        {
            const i64 removed = state->HighWater - itemCount;
            if (removed > state->Capacity / 4)
            {
                memset(state->Extents + itemCount, 0, sizeof(f32) * (size_t)removed);
                state->HighWater = itemCount;
                RebuildTree(state);
            }
            else
            {
                for (i64 index = itemCount; index < state->HighWater; index++)
                {
                    if (state->Extents[index] != 0.0f)
                    {
                        BITAdd(state, index, -(f64)state->Extents[index]);
                        state->Extents[index] = 0.0f;
                    }
                }
                state->HighWater = itemCount;
            }
        }
        else if (itemCount > state->HighWater)
        {
            EnsureCapacity(state, itemCount);

            const f32 clampedDefault = SanitizeExtent(defaultExtent);
            const i64 added = itemCount - state->HighWater;
            if (clampedDefault == 0.0f)
            {
                memset(state->Extents + state->HighWater, 0, sizeof(f32) * (size_t)added);
                state->HighWater = itemCount;
            }
            else if (state->HighWater == 0 || added > state->Capacity / 4)
            {
                for (i64 index = state->HighWater; index < itemCount; index++) state->Extents[index] = clampedDefault;
                state->HighWater = itemCount;
                RebuildTree(state);
            }
            else
            {
                for (i64 index = state->HighWater; index < itemCount; index++)
                {
                    state->Extents[index] = clampedDefault;
                    BITAdd(state, index, (f64)clampedDefault);
                }
                state->HighWater = itemCount;
            }
        }

        state->ItemCount = itemCount;
    }

    void SetExtent(State* state, i64 index, f32 extent)
    {
        if (!state || index < 0 || index >= state->ItemCount) return;

        const f32 clamped = SanitizeExtent(extent);
        const f64 delta = (f64)clamped - (f64)state->Extents[index];
        if (delta == 0.0) return;
        BITAdd(state, index, delta);
        state->Extents[index] = clamped;
    }

    void SetExtentRaw(State* state, i64 index, f32 extent)
    {
        if (!state || index < 0 || index >= state->ItemCount) return;
        state->Extents[index] = SanitizeExtent(extent);
    }

    void Rebuild(State* state)
    {
        if (state) RebuildTree(state);
    }

    f32 ItemStart(const State* state, i64 index) { return state ? (f32)BITPrefixSum(state, index) : 0.0f; }

    f32 ContentExtent(const State* state) { return state ? (f32)BITPrefixSum(state, state->ItemCount) : 0.0f; }

    i64 ItemAtPixel(const State* state, f32 pixel)
    {
        if (!state || state->ItemCount <= 0) return 0;

        const i64 n = state->ItemCount;
        const f64 target = max(0.0f, pixel);

        i64 pos = 0;
        f64 remaining = target;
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
        metrics.RowCount = state ? state->ItemCount : 0;
        metrics.ViewportExtent = viewportExtent;
        metrics.RowExtent = ScrollRowExtent;
        metrics.RowStart = ScrollRowStart;
        metrics.RowAtPixel = ScrollRowAtPixel;
        metrics.Context = (void*)state;
        return metrics;
    }
}
