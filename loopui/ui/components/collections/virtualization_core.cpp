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

        void RebuildTree(State* state)
        {
            if (state->Capacity <= 0) return;
            memset(state->Tree, 0, sizeof(f64) * (size_t)(state->Capacity + 1));
            for (i64 i = 1; i <= state->ItemCount; i++) state->Tree[i] += (f64)state->Extents[i - 1];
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

        void EnsureCapacity(State* state, i64 needed)
        {
            if (needed <= state->Capacity) return;

            const i64 newCapacity = NextPowerOfTwo(max(16LL, needed));
            SArena* grown = SArena_Create({ .Name = "list extents" });
            f32* newExtents = SArena_PushArray<f32>(grown, (size_t)newCapacity);
            f64* newTree = SArena_PushArray<f64>(grown, (size_t)newCapacity + 1);

            SArena_Release(state->Arena);
            state->Arena = grown;
            state->Extents = newExtents;
            state->Tree = newTree;
            state->Capacity = newCapacity;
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

    void Resize(State* state, i64 itemCount)
    {
        if (!state) return;
        itemCount = max(0LL, itemCount);
        if (itemCount > 0) EnsureCapacity(state, itemCount);
        state->ItemCount = itemCount;
    }

    void SetExtent(State* state, i64 index, f32 extent)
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
