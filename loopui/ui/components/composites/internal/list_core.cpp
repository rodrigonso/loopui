#include "loopui/pch.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/composites/internal/list_core.h"
#include "loopui/ui/components/internal/scroll_core.h"
#include "loopui/ui/components/primitives/scrollbar.h"
#include "loopui/renderer/renderer.h"
#include "loopui/core/types/sarray.h"
#include "loopui/core/types/ssparseset.h"

#include <string.h>

namespace UI::ListCore
{
    namespace
    {
        struct ExtentIndex
        {
            SArena* Arena = nullptr;
            f64* Tree = nullptr;
            f32* Extents = nullptr;
            i64 ItemCount = 0;
            i64 Capacity = 0;
        };

        i64 NextPowerOfTwo(i64 value)
        {
            i64 result = 1;
            while (result < value) result <<= 1;
            return result;
        }

        f32 SanitizeExtent(f32 extent) { return (extent > 0.0f && isfinite(extent)) ? extent : 0.0f; }

        void ExtentEnsureCapacity(ExtentIndex* index, i64 needed)
        {
            if (needed <= index->Capacity) return;
            const i64 newCapacity = NextPowerOfTwo(max(16LL, needed));
            SArena* grown = SArena_Create({ .Name = "list extents" });
            f32* newExtents = SArena_PushArray<f32>(grown, (size_t)newCapacity);
            f64* newTree = SArena_PushArray<f64>(grown, (size_t)newCapacity + 1);
            SArena_Release(index->Arena);
            index->Arena = grown;
            index->Extents = newExtents;
            index->Tree = newTree;
            index->Capacity = newCapacity;
        }

        void ExtentRelease(ExtentIndex* index)
        {
            SArena_Release(index->Arena);
            *index = {};
        }

        void ExtentResize(ExtentIndex* index, i64 itemCount)
        {
            itemCount = max(0LL, itemCount);
            if (itemCount > 0) ExtentEnsureCapacity(index, itemCount);
            index->ItemCount = itemCount;
        }

        void ExtentSet(ExtentIndex* index, i64 i, f32 extent)
        {
            if (i >= 0 && i < index->ItemCount) index->Extents[i] = SanitizeExtent(extent);
        }

        void ExtentRebuild(ExtentIndex* index)
        {
            if (index->Capacity <= 0) return;
            memset(index->Tree, 0, sizeof(f64) * (size_t)(index->Capacity + 1));
            for (i64 i = 1; i <= index->ItemCount; i++) index->Tree[i] += (f64)index->Extents[i - 1];
            for (i64 i = 1; i <= index->Capacity; i++)
            {
                const i64 parent = i + (i & (-i));
                if (parent <= index->Capacity) index->Tree[parent] += index->Tree[i];
            }
        }

        void ExtentUpdate(ExtentIndex* index, i64 i, f32 extent)
        {
            extent = SanitizeExtent(extent);
            const f64 change = (f64)extent - (f64)index->Extents[i];
            if (change == 0.0) return;
            index->Extents[i] = extent;
            for (i64 node = i + 1; node <= index->Capacity; node += node & (-node)) index->Tree[node] += change;
        }

        f64 ExtentPrefixSum(const ExtentIndex* index, i64 count)
        {
            count = max(0LL, min(count, index->ItemCount));
            f64 sum = 0.0;
            for (i64 i = count; i > 0; i -= i & (-i)) sum += index->Tree[i];
            return sum;
        }

        f32 ExtentItemStart(const ExtentIndex* index, i64 i) { return (f32)ExtentPrefixSum(index, i); }
        f32 ExtentTotal(const ExtentIndex* index) { return (f32)ExtentPrefixSum(index, index->ItemCount); }

        i64 ExtentItemAtPixel(const ExtentIndex* index, f32 pixel)
        {
            if (index->ItemCount <= 0) return 0;
            const i64 n = index->ItemCount;
            const f64 target = max(0.0f, pixel);
            i64 pos = 0;
            f64 remaining = target;
            i64 step = 1;
            while (step * 2 <= n) step *= 2;
            for (; step > 0; step >>= 1)
            {
                const i64 next = pos + step;
                if (next <= n && index->Tree[next] <= remaining)
                {
                    pos = next;
                    remaining -= index->Tree[next];
                }
            }
            return min(pos, n - 1);
        }

        f32 ExtentScrollRowExtent(i64 i, void* ctx)
        {
            const auto* index = (const ExtentIndex*)ctx;
            return (i >= 0 && i < index->ItemCount) ? index->Extents[i] : 0.0f;
        }
        f32 ExtentScrollRowStart(i64 i, void* ctx) { return ExtentItemStart((const ExtentIndex*)ctx, i); }
        i64 ExtentScrollRowAtPixel(f32 pixel, void* ctx) { return ExtentItemAtPixel((const ExtentIndex*)ctx, pixel); }

        ScrollCore::Metrics ExtentScrollMetrics(const ExtentIndex* index, f32 viewportExtent)
        {
            ScrollCore::Metrics metrics = {};
            metrics.RowCount = index->ItemCount;
            metrics.ViewportExtent = viewportExtent;
            metrics.RowExtent = ExtentScrollRowExtent;
            metrics.RowStart = ExtentScrollRowStart;
            metrics.RowAtPixel = ExtentScrollRowAtPixel;
            metrics.Context = const_cast<ExtentIndex*>(index);
            return metrics;
        }

        constexpr i64 c_overscanRows = 2;
        constexpr i64 c_unmeasuredViewportRowCap = 64;

        struct VisibleRange
        {
            i64 First = 0;
            i64 Last = 0;
            f32 OffsetPixels = 0.0f;
        };

        struct GridRowData
        {
            f32 RowTop = 0.0f;
            f32 RowHeight = 0.0f;
            f32 SpacingBefore = 0.0f;
            i64 RowIndex = 0;
            u8 DividerBefore : 1 = false;
        };

        struct GridData
        {
            const GridRowData* Rows = nullptr;
            i64 RowCount = 0;
            f32 DividerThickness = 0.0f;
            Opt<Color> DividerColor = {};
            Color AlternatingRowColor = {};
        };

        struct GridResult : ElementResult
        {
            static constexpr const SChar* TypeName = S("listRowBackgrounds");
            using Data = GridData;
            static Json::Value CaptureData(const Data& data, SArena* arena)
            {
                Json::Value value = Json::MakeObject(arena, 1);
                Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber((f64)data.RowCount));
                return value;
            }
        };

        void RenderGrid(Element* element)
        {
            auto* data = &element->DataAs<GridResult>();
            if (!data || data->RowCount <= 0 || !data->Rows) return;

            f32 top = (f32)element->Geometry.ContentRect.Top;
            i32 left = element->Geometry.ContentRect.Left;
            i32 right = element->Geometry.ContentRect.Right;

            if (data->AlternatingRowColor.A > 0)
            {
                for (i64 row = 0; row < data->RowCount; row++)
                {
                    const GridRowData& item = data->Rows[row];
                    if (item.RowIndex % 2 == 0) continue;

                    Physical::Rect rowRect = {
                        left,
                        (i32)RoundToPixel(top + item.RowTop),
                        right,
                        (i32)RoundToPixel(top + item.RowTop + item.RowHeight),
                    };
                    Renderer::FillRect(rowRect, data->AlternatingRowColor);
                }
            }

            if (data->DividerThickness <= 0.0f) return;

            Color dividerColor = data->DividerColor.Or(Chrome::DividerColor());
            if (dividerColor.A == 0) return;

            for (i64 row = 0; row < data->RowCount; row++)
            {
                const GridRowData& item = data->Rows[row];
                if (!item.DividerBefore) continue;

                f32 lineTop = top + item.RowTop - item.SpacingBefore + (item.SpacingBefore - data->DividerThickness) / 2.0f;
                i32 y0 = (i32)RoundToPixel(lineTop);
                i32 y1 = (i32)RoundToPixel(lineTop + data->DividerThickness);
                if (y1 <= y0) y1 = y0 + 1;
                Renderer::FillRect({ left, y0, right, y1 }, dividerColor);
            }
        }

        struct MeasuredRow
        {
            u64 Key = 0;
            f32 Width = 0.0f;
            f32 Height = 0.0f;
            u32 BuiltFrame = 0;
        };

        struct MeasuredResult : ElementResult
        {
            static constexpr const SChar* TypeName = S("measuredRows");
            struct Data
            {
                f32 ViewportWidth = 0.0f;
                f32 ViewportHeight = 0.0f;
            };
            static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
        };

        void CheckMeasuredViewport(Element* element)
        {
            const auto& placed = element->DataAs<MeasuredResult>();
            const Physical::Rect& viewport = VisualParentOf(element)->Geometry.ContentRect;
            if (placed.ViewportWidth != (f32)(viewport.Right - viewport.Left) || placed.ViewportHeight != (f32)(viewport.Bottom - viewport.Top))
                UI::RequestNextFrame(UI::FrameReason::Layout);
        }
    }

    struct State
    {
        ScrollCore::State Scroll = {};
        f32 ScrollPixels = 0.0f;
        ScrollCore::LinearState ScrollXState = {};
        f32 ScrollX = 0.0f;
        f32 ContentWidth = 0.0f;
        f32 ViewportWidth = 0.0f;
        f32 ViewportHeight = 0.0f;
        f32 LastBuiltContentHeight = -1.0f;
        f32 MeasuredContentHeight = -1.0f;
        f32 RowHeight = 0.0f;
        f32 RowGap = 0.0f;
        f32 Scale = 0.0f;
        f32 Stride = 0.0f;
        i64 ItemCount = 0;
        u8 Indexed : 1 = false;
        u8 Measured : 1 = false;
        u8 FollowEnd : 1 = true;
        u8 RowSnap : 1 = false;

        RowMetricsResolver ResolveRowMetricsFn = nullptr;
        void* RowMetricsContext = nullptr;
        f32 RowDividerThickness = 0.0f;
        f32 MinRowHeight = 0.0f;
        u64 RowMetricsRevision = 0;
        ExtentIndex Extents = {};
        SArray<MeasuredRow> MeasuredRows = {};
        f32 PaddingTop = 0.0f;
        f32 PaddingBottom = 0.0f;
        u64 AlignedKey = 0;
        ScrollAlignment Aligned = ScrollAlignment::Start;
        u64 HoldKey = 0;
        RowKeyResolver RowKeyAtFn = nullptr;
        void* RowKeyContext = nullptr;

        ElementID _ScrollHandlerID = {};
        f32 _RenderedScrollY = 0.0f;
        f32 _RenderedScrollX = 0.0f;
        i32 _RenderedTranslateY = 0;
        i32 _RenderedTranslateX = 0;
        f32 _PendingRevealY = 0.0f;
        f32 _PendingRevealX = 0.0f;
        u8 _HasPendingRevealY : 1 = false;
        u8 _HasPendingRevealX : 1 = false;

        Element* _FrameScroll = nullptr;
        Element* _FrameWrapper = nullptr;
        i64 _FrameFirstVisible = 0;
        i64 _FrameLastVisible = 0;
        i64* _FrameBuildRows = nullptr;
        u32 _FrameBuildRowsFrame = 0;
        i64 _FrameBuildCount = 0;
        f32 _FrameViewportOverride = 0.0f;
        f32 _FrameViewportAssumed = 0.0f;
        i64 _FrameHeldRow = 0;
        f32 _FrameHeldTop = 0.0f;
        f32 _FrameBuiltBottom = 0.0f;
        u32 _BuiltFrame = 0;
        u8 _HorizontalSettled : 1 = false;
        u8 _FrameNeedsMeasure : 1 = false;
    };

    namespace
    {
        void DestroyState(State* state)
        {
            if (state->_ScrollHandlerID.IsValid()) Internal::UnregisterScrollRectHandler(state->_ScrollHandlerID);
            ExtentRelease(&state->Extents);
            SArray_ReleaseOwned(&state->MeasuredRows);
        }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::ListCore::State");
    }

    State* MakeState() { return g_statePool.Alloc(); }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    namespace
    {
        f32 TotalContentHeight(i64 itemCount, f32 rowHeight, f32 rowGap)
        {
            if (itemCount <= 0 || rowHeight <= 0.0f) return 0.0f;
            return (f32)itemCount * rowHeight + (f32)(itemCount - 1) * rowGap;
        }
    }

    f32 PixelExtent(f32 logical) { return logical > 0.0f ? max(1.0f, RoundToPixel(ToPhysical(logical))) : 0.0f; }

    f32 ContentHeight(const State* state)
    {
        if (!state) return 0.0f;
        if (!state->Indexed) return TotalContentHeight(state->ItemCount, state->RowHeight, state->RowGap);
        return ExtentTotal(&state->Extents);
    }

    namespace
    {
        RowMetrics NormalizeRowMetrics(RowMetrics metrics, f32 dividerThickness)
        {
            metrics.Height = PixelExtent(metrics.Height);
            metrics.SpacingBefore = PixelExtent(metrics.SpacingBefore);
            if (metrics.DividerBefore) metrics.SpacingBefore = max(metrics.SpacingBefore, PixelExtent(dividerThickness));
            return metrics;
        }

        RowMetrics ResolveIndexedMetrics(const State* state, i64 rowIndex)
        {
            if (!state->ResolveRowMetricsFn || rowIndex < 0 || rowIndex >= state->ItemCount) return {};
            return NormalizeRowMetrics(state->ResolveRowMetricsFn(rowIndex, state->RowMetricsContext), state->RowDividerThickness);
        }

        void RefreshIndexedExtents(State* state)
        {
            ExtentResize(&state->Extents, state->ItemCount);
            state->MinRowHeight = UINT16_MAX;
            for (i64 row = 0; row < state->ItemCount; row++)
            {
                const RowMetrics metrics = ResolveIndexedMetrics(state, row);
                state->MinRowHeight = min(state->MinRowHeight, metrics.Height);
                ExtentSet(&state->Extents, row, metrics.SpacingBefore + metrics.Height);
            }
            ExtentRebuild(&state->Extents);
        }

        f32 SpaceAbove(const State* state, i64 row) { return row == 0 ? state->PaddingTop : 0.0f; }
        f32 SpaceBelow(const State* state, i64 row) { return row + 1 == state->ItemCount ? state->PaddingBottom : state->RowGap; }
        f32 MeasuredExtent(const State* state, i64 row)
        {
            return SpaceAbove(state, row) + state->MeasuredRows.Data[row].Height + SpaceBelow(state, row);
        }

        struct RowLayout
        {
            f32 BodyOffset = 0.0f;
            f32 Height = 0.0f;
            f32 SpacingBefore = 0.0f;
            u8 DividerBefore : 1 = false;
        };

        RowLayout ResolveRowLayout(const State* state, i64 rowIndex)
        {
            RowLayout row = {};
            if (!state || rowIndex < 0 || rowIndex >= state->ItemCount) return row;

            if (state->Measured)
            {
                row.BodyOffset = SpaceAbove(state, rowIndex);
                row.Height = state->MeasuredRows.Data[rowIndex].Height;
                return row;
            }

            if (state->Indexed)
            {
                const RowMetrics metrics = ResolveIndexedMetrics(state, rowIndex);
                row.BodyOffset = metrics.SpacingBefore;
                row.Height = metrics.Height;
                row.SpacingBefore = metrics.SpacingBefore;
                row.DividerBefore = metrics.DividerBefore;
                return row;
            }

            row.BodyOffset = 0.0f;
            row.Height = state->RowHeight;
            row.SpacingBefore = rowIndex > 0 ? state->RowGap : 0.0f;
            row.DividerBefore = row.SpacingBefore > 0.0f;
            return row;
        }

        f32 ColdViewportExtent() { return (f32)GetWindowPixels().Height; }

        f32 EffectiveViewportHeight(const State* state)
        {
            if (state->_FrameViewportOverride > 0.0f) return state->_FrameViewportOverride;
            return state->ViewportHeight > 0.0f ? state->ViewportHeight : ColdViewportExtent();
        }

        ScrollCore::Metrics MakeMetrics(const State* state)
        {
            ScrollCore::Metrics metrics = {};
            if (!state) return metrics;

            metrics.RowCount = max(0LL, state->ItemCount);
            metrics.ViewportExtent = EffectiveViewportHeight(state);
            if (state->Indexed)
            {
                metrics = ExtentScrollMetrics(&state->Extents, metrics.ViewportExtent);
            }
            else
            {
                metrics.Stride = state->Stride;
                metrics.LastRowTrim = state->RowGap;
            }
            return metrics;
        }

        void SyncScrollPixels(State* state, const ScrollCore::Metrics& metrics)
        {
            state->ScrollPixels = ScrollCore::ToPixels(metrics, ScrollCore::Displayed(metrics, state->Scroll));
        }

        ScrollCore::Metrics RefreshMetrics(State* state)
        {
            ScrollCore::Metrics metrics = MakeMetrics(state);
            ScrollCore::ClampState(metrics, &state->Scroll);
            SyncScrollPixels(state, metrics);
            return metrics;
        }

        bool TargetsEnd(const State* state, const ScrollCore::Metrics& metrics)
        {
            return ScrollCore::Distance(metrics, state->Scroll.Target, ScrollCore::MaxPt(metrics)) < 0.5f;
        }

        void FollowScale(State* state)
        {
            const f32 ratio = Internal::TakeScaleChange(&state->Scale);
            if (ratio == 1.0f) return;
            ScrollCore::Rescale(&state->Scroll, ratio);
            ScrollCore::Rescale(&state->ScrollXState, ratio);
            f32* const lengths[] = { &state->ContentWidth, &state->ViewportWidth, &state->ViewportHeight, &state->PaddingTop,
                &state->_RenderedScrollX, &state->_RenderedScrollY, &state->_PendingRevealX, &state->_PendingRevealY };
            for (f32* length : lengths) *length *= ratio;
            state->_RenderedTranslateX = (i32)RoundToPixel(state->_RenderedTranslateX * ratio);
            state->_RenderedTranslateY = (i32)RoundToPixel(state->_RenderedTranslateY * ratio);
            state->RowMetricsRevision = 0;
            for (u32 row = 0; row < state->MeasuredRows.Count; ++row)
            {
                state->MeasuredRows.Data[row].Height *= ratio;
                state->MeasuredRows.Data[row].Width = 0.0f;
            }
            for (i64 row = 0; row < state->Extents.ItemCount; ++row) state->Extents.Extents[row] *= ratio;
            ExtentRebuild(&state->Extents);
        }

        void SyncMeasuredRows(State* state, const Params& params)
        {
            const auto keyAt = [&](i64 row) { return params.RowKeyAt(row, params.RowKeyContext); };
            const i64 count = max(0LL, params.ItemCount);
            auto& rows = state->MeasuredRows;
            const i64 oldCount = rows.Count;
            const f32 oldPaddingTop = state->PaddingTop;
            const f32 rowGap = ToPhysical(params.RowGap);
            const bool sameGap = state->RowGap == rowGap;
            state->ItemCount = count;
            state->RowGap = rowGap;
            state->PaddingTop = ToPhysical(params.PaddingTop);
            state->PaddingBottom = ToPhysical(params.PaddingBottom);
            if (count == oldCount && count == 0) return;
            if (count == oldCount && sameGap && keyAt(0) == rows.Data[0].Key && keyAt(count - 1) == rows.Data[count - 1].Key)
            {
                ExtentUpdate(&state->Extents, 0, MeasuredExtent(state, 0));
                ExtentUpdate(&state->Extents, count - 1, MeasuredExtent(state, count - 1));
                return;
            }

            const SArenaTemp scratch = SArena_BeginScratch();
            MeasuredRow* synced = SArena_PushArray<MeasuredRow>(scratch.Arena, (size_t)count);
            for (i64 row = 0; row < count; ++row) synced[row].Key = keyAt(row);

            const i64 shared = min(count, oldCount);
            i64 head = 0, tail = 0;
            while (head < shared && synced[head].Key == rows.Data[head].Key) ++head;
            while (tail < shared - head && synced[count - 1 - tail].Key == rows.Data[oldCount - 1 - tail].Key) ++tail;

            auto moved = SSparseSet_MakeInArena<i64>(scratch.Arena, (u32)(oldCount - head - tail));
            for (i64 row = head; row < oldCount - tail; ++row) *SSparseSet_GetOrCreate(&moved, rows.Data[row].Key) = row;

            const ScrollCore::Pt top = ScrollCore::Displayed(ExtentScrollMetrics(&state->Extents, EffectiveViewportHeight(state)), state->Scroll);
            i64 kept = -1, keptOld = oldCount;
            for (i64 row = 0; row < count; ++row)
            {
                i64 old = row < head ? row : row - count + oldCount;
                if (row >= head && row < count - tail)
                {
                    const i64* found = SSparseSet_Find(&moved, synced[row].Key);
                    old = found ? *found : -1;
                }
                if (old < 0)
                {
                    synced[row].Height = PixelExtent(params.RowHeight);
                    continue;
                }
                synced[row] = rows.Data[old];
                if (old >= top.Idx && old < keptOld)
                {
                    kept = row;
                    keptOld = old;
                }
            }
            f32 keptTop = (keptOld == 0 ? oldPaddingTop : 0.0f) - top.Off;
            for (i64 row = top.Idx; kept >= 0 && row < keptOld; ++row) keptTop += state->Extents.Extents[row];

            if (!rows.OwnedArena) rows = SArray_MakeOwned<MeasuredRow>(64, "measured rows");
            SArray_Reserve(&rows, (u32)count);
            memcpy(rows.Data, synced, sizeof(MeasuredRow) * (size_t)count);
            rows.Count = (u32)count;
            ExtentResize(&state->Extents, count);
            for (i64 row = 0; row < count; ++row) ExtentSet(&state->Extents, row, MeasuredExtent(state, row));
            ExtentRebuild(&state->Extents);
            SArena_EndScratch(scratch);

            if (kept >= 0) state->Scroll.Target = ScrollCore::Normalize(MakeMetrics(state), { kept, state->Scroll.Debt + SpaceAbove(state, kept) - keptTop });
        }

        i64 AlignedRow(const State* state)
        {
            i64 row = -1;
            FindMeasuredRow(state, state->AlignedKey, &row);
            return row;
        }

        ScrollCore::Pt AlignedPt(const State* state, i64 row)
        {
            const ScrollCore::Metrics metrics = MakeMetrics(state);
            const f32 top = SpaceAbove(state, row);
            const f32 bottom = top + state->MeasuredRows.Data[row].Height;
            const f32 inner = max(0.0f, EffectiveViewportHeight(state) - state->PaddingTop - state->PaddingBottom);
            const f32 current = ScrollCore::Distance(metrics, { row, 0.0f }, state->Scroll.Target);
            const f32 offset = Internal::RevealScrollOffset(current, top - state->PaddingTop, bottom - state->PaddingTop, inner, state->Aligned);
            return ScrollCore::Clamp(metrics, { row, offset });
        }

        i64 BeginMeasuredRows(State* state, const ScrollCore::Metrics& metrics, ScrollCore::Pt top)
        {
            const f32 viewport = EffectiveViewportHeight(state);
            const f32* heights = state->Extents.Extents;
            const MeasuredRow* rows = state->MeasuredRows.Data;
            const auto unmeasured = [&](i64 row) { return rows[row].Width != state->ViewportWidth; };

            state->_FrameHeldRow = -1;
            f32 rowTop = -top.Off, assumed = 0.0f;
            for (i64 row = top.Idx; row < state->ItemCount && rowTop < viewport; rowTop += heights[row++])
            {
                if (unmeasured(row)) assumed += heights[row];
                if (state->_FrameHeldRow >= 0 || rows[row].BuiltFrame == 0 || rows[row].BuiltFrame != state->_BuiltFrame) continue;
                state->_FrameHeldRow = row;
                state->_FrameHeldTop = rowTop;
            }
            if (state->_FrameHeldRow < 0)
            {
                state->_FrameHeldRow = top.Idx;
                state->_FrameHeldTop = -top.Off;
            }
            state->_FrameBuiltBottom = state->_FrameHeldTop;

            const f32 halfViewport = viewport * 0.5f;
            const f32 tailRoom = state->FollowEnd ? 0.0f : max(0.0f, ScrollCore::Distance(metrics, top, ScrollCore::MaxPt(metrics)));
            const f32 reserve = max(assumed, max(0.0f, halfViewport - tailRoom));
            i64 first = max(0LL, top.Idx - 1);
            f32 above = top.Off;
            for (i64 row = top.Idx - 1; row >= 0 && above < max(halfViewport, reserve); --row)
            {
                if (unmeasured(row) || above < reserve) first = row;
                above += heights[row];
            }
            return first;
        }

        f32 SettleMeasuredRows(State* state)
        {
            const ScrollCore::Metrics metrics = MakeMetrics(state);
            const i64 aligned = AlignedRow(state);
            bool aligning = false;
            if (aligned >= 0)
            {
                const ScrollCore::Pt target = AlignedPt(state, aligned);
                aligning = state->_FrameNeedsMeasure || state->Scroll.Debt != 0.0f || ScrollCore::Compare(target, state->Scroll.Target) != 0;
                if (aligning) UI::RequestNextFrame(UI::FrameReason::Layout);
                state->Scroll.Target = target;
            }
            else if (state->FollowEnd) state->Scroll.Target = ScrollCore::MaxPt(metrics);
            else state->Scroll.Target = ScrollCore::Normalize(metrics, { state->_FrameHeldRow, state->Scroll.Debt - state->_FrameHeldTop });
            if (!aligning) state->AlignedKey = 0;
            RefreshMetrics(state);
            state->FollowEnd = TargetsEnd(state, metrics);

            if (state->ItemCount <= 0) return 0.0f;
            const ScrollCore::Pt top = ScrollCore::Displayed(metrics, state->Scroll);
            if (top.Idx < state->_FrameFirstVisible) UI::RequestNextFrame(UI::FrameReason::Layout);
            return ScrollCore::Distance(metrics, { state->_FrameFirstVisible, 0.0f }, top);
        }

        void PlaceSlice(Element* scroll, Element* wrapper, f32 offset)
        {
            const f32 scrollOffset = max(0.0f, offset);
            scroll->Scroll.TargetY = scroll->Scroll.PositionY = scrollOffset;
            scroll->Scroll.Transform.Y = (i32)roundf(scrollOffset);
            if (!wrapper) return;
            const f32 gap = roundf(max(0.0f, -offset));
            const u16 marginTop = (u16)min(gap, (f32)UINT16_MAX);
            wrapper->Layout.Margin.Top = marginTop;
            wrapper->VisualTransform.TranslateY = gap - (f32)marginTop;
        }

        f32 MaxScrollX(const State* state) { return max(0.0f, state->ContentWidth - state->ViewportWidth); }

        void ScrollHorizontal(State* state, f32 delta, bool animate)
        {
            if (ScrollCore::ApplyDelta(&state->ScrollXState, delta, 0.0f, MaxScrollX(state), animate) != 0.0f)
                UI::RequestNextFrame(UI::FrameReason::Input);
        }

        void AdvanceHorizontalScroll(State* state)
        {
            ScrollCore::Advance(&state->ScrollXState);
            ScrollCore::ClampState(&state->ScrollXState, 0.0f, MaxScrollX(state));
            state->ScrollX = floorf(max(0.0f, ScrollCore::Displayed(state->ScrollXState)));
        }

        bool RevealRect(void* context, Physical::Rect rectInContent, ScrollAlignment alignment, Physical::Point* scrolled)
        {
            State* state = (State*)context;
            const f32 maxY = MaxScroll(state, FlexDirection::Column);
            const f32 curY = state->_RenderedScrollY;
            const f32 viewTop = (f32)(rectInContent.Top - state->_RenderedTranslateY);
            const f32 viewBottom = (f32)(rectInContent.Bottom - state->_RenderedTranslateY);
            const f32 inner = max(0.0f, EffectiveViewportHeight(state) - state->PaddingTop - state->PaddingBottom);
            const f32 desiredY = Internal::RevealScrollOffset(curY, curY + viewTop - state->PaddingTop,
                curY + viewBottom - state->PaddingTop, inner, alignment);
            const f32 clampedY = max(0.0f, min(maxY, desiredY));
            const f32 deltaY = clampedY - curY;

            const f32 maxX = MaxScrollX(state);
            const f32 curX = state->_RenderedScrollX;
            const f32 viewLeft = (f32)(rectInContent.Left - state->_RenderedTranslateX);
            const f32 viewRight = (f32)(rectInContent.Right - state->_RenderedTranslateX);
            const f32 desiredX = Internal::RevealScrollOffset(curX, curX + viewLeft, curX + viewRight,
                state->ViewportWidth, ScrollAlignment::Nearest);
            const f32 clampedX = max(0.0f, min(maxX, desiredX));
            const f32 deltaX = clampedX - curX;

            if (fabsf(deltaY) > 0.5f || alignment != ScrollAlignment::Nearest || state->AlignedKey != 0)
            {
                state->AlignedKey = 0;
                state->_PendingRevealY = clampedY;
                state->_HasPendingRevealY = true;
                if (fabsf(deltaY) > 0.5f || state->Scroll.Debt != 0.0f) UI::RequestNextFrame(UI::FrameReason::Input);
            }
            if (fabsf(deltaX) > 0.5f)
            {
                state->_PendingRevealX = clampedX;
                state->_HasPendingRevealX = true;
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
            if (scrolled)
            {
                scrolled->X = state->_RenderedTranslateX + (i32)roundf(deltaX);
                scrolled->Y = state->_RenderedTranslateY + (i32)roundf(deltaY);
            }
            return maxY > 0.0f;
        }

        i64 RowAtPixel(const State* state, f32 pixel)
        {
            if (state->ItemCount <= 0) return 0;
            if (state->Indexed) return ExtentItemAtPixel(&state->Extents, pixel);
            if (state->Stride <= 0.0f || pixel <= 0.0f) return 0;
            return min(state->ItemCount - 1, (i64)(pixel / state->Stride));
        }

        void SelectProjectedRows(State* state, const Projection& projection, const VisibleRange& visible, f32 viewportExtent)
        {
            const i64 count = state->ItemCount;
            if (count <= 0) return;

            const ReorderCore::Arrangement& arrangement = projection.Arrangement;
            const f32 top = state->ScrollPixels;
            const f32 bottom = top + viewportExtent;
            const f32 reach = fabsf(arrangement.Shift);

            struct Span
            {
                i64 First = 0;
                i64 Last = 0;
            };
            Span spans[4] = {
                { visible.First, visible.Last },
                { RowAtPixel(state, top - reach), RowAtPixel(state, bottom + reach) + 1 },
                {},
                { projection.Pinned, projection.Pinned + 1 },
            };
            if (arrangement.First >= 0)
            {
                spans[2] = { max(arrangement.First, RowAtPixel(state, top - arrangement.Offset)), min(arrangement.Last + 1, RowAtPixel(state, bottom - arrangement.Offset) + 1) };
            }

            i64 capacity = 0;
            for (Span& span : spans)
            {
                span.First = max(0LL, span.First);
                span.Last = min(count, span.Last);
                if (span.Last > span.First) capacity += span.Last - span.First;
            }
            state->_FrameBuildCount = 0;
            if (capacity == 0) return;
            for (i32 i = 1; i < 4; ++i)
            {
                for (i32 j = i; j > 0 && spans[j].First < spans[j - 1].First; --j)
                {
                    const Span swap = spans[j];
                    spans[j] = spans[j - 1];
                    spans[j - 1] = swap;
                }
            }

            state->_FrameBuildRows = SArena_PushArrayRaw<i64>(GetArena(), (size_t)capacity);
            state->_FrameBuildRowsFrame = GetCurrentFrame();
            i64 next = 0;
            for (const Span& span : spans)
            {
                for (i64 row = max(next, span.First); row < span.Last; ++row)
                {
                    const f32 rowTop = RowStart(state, row) + ReorderCore::DisplacementAt(arrangement, row);
                    const bool shown = rowTop < bottom && rowTop + RowHeightAt(state, row) > top;
                    if (shown || row == projection.Pinned || (row >= visible.First && row < visible.Last)) state->_FrameBuildRows[state->_FrameBuildCount++] = row;
                }
                next = max(next, span.Last);
            }
        }
    }

    namespace
    {
        VisibleRange ResolveVisibleRange(const ScrollCore::Metrics& metrics, ScrollCore::Pt pt)
        {
            VisibleRange result = {};
            const i64 rowCount = metrics.RowCount;
            if (rowCount <= 0) return result;

            if (metrics.ViewportExtent <= 0.0f || (metrics.Stride <= 0.0f && !metrics.RowExtent))
            {
                result.Last = min(rowCount, c_unmeasuredViewportRowCap);
                return result;
            }

            const ScrollCore::Pt anchored = ScrollCore::Clamp(metrics, pt);
            result.First = anchored.Idx;
            result.OffsetPixels = anchored.Off;

            if (metrics.Stride > 0.0f)
            {
                result.Last = min(rowCount, result.First + (i64)(metrics.ViewportExtent / metrics.Stride) + c_overscanRows);
                return result;
            }

            i64 lastTouched = anchored.Idx;
            f32 covered = -anchored.Off;
            for (i64 row = anchored.Idx; row < rowCount && covered < metrics.ViewportExtent; row++)
            {
                lastTouched = row;
                covered += ScrollCore::RowExtentAt(metrics, row);
            }
            result.Last = min(rowCount, lastTouched + 1 + c_overscanRows);
            return result;
        }
    }

    f32 MeasureRow(const RowMetrics& metrics, f32 dividerThickness)
    {
        RowMetrics normalized = NormalizeRowMetrics(metrics, dividerThickness);
        return normalized.SpacingBefore + normalized.Height;
    }

    f32 SettleHorizontal(State* state, f32 contentWidth)
    {
        if (!state) return 0.0f;
        FollowScale(state);
        state->ContentWidth = contentWidth;
        AdvanceHorizontalScroll(state);
        state->_HorizontalSettled = true;
        return state->ScrollX;
    }

    f32 ScrollPixels(const State* state, FlexDirection axis)
    {
        if (!state) return 0.0f;
        return axis == FlexDirection::Row ? state->ScrollX : state->ScrollPixels;
    }

    f32 MaxScroll(const State* state, FlexDirection axis)
    {
        if (!state) return 0.0f;
        if (axis == FlexDirection::Row) return MaxScrollX(state);
        return max(0.0f, ContentHeight(state) - EffectiveViewportHeight(state));
    }

    bool ScrollVertical(State* state, f32 delta, bool animate, bool rowSnap)
    {
        if (!state || delta == 0.0f) return false;
        state->AlignedKey = 0;
        const ScrollCore::Metrics metrics = MakeMetrics(state);
        const f32 applied = ScrollCore::ApplyDelta(metrics, &state->Scroll, delta, animate, rowSnap);
        if (state->Measured) state->FollowEnd = TargetsEnd(state, metrics);
        SyncScrollPixels(state, metrics);
        return applied != 0.0f;
    }

    void ConsumeWheel(State* state, ElementID target)
    {
        ScrollAxes axes = ScrollAxes::Vertical;
        if (MaxScrollX(state) > 0.0f) axes = axes | ScrollAxes::Horizontal;
        ConsumeScrollEvents(target, axes, [&](const Event& event, WheelDelta delta)
        {
            const bool animate = !event.IsPreciseScroll();
            ScrollHorizontal(state, delta.X, animate);
            ScrollVertical(state, delta.Y, animate, state->RowSnap);
        });
    }

    void EnsureRowVisible(State* state, i64 rowIndex)
    {
        if (!state || rowIndex < 0 || rowIndex >= state->ItemCount) return;

        const ScrollCore::Metrics metrics = MakeMetrics(state);
        const ScrollCore::Pt current = ScrollCore::Displayed(metrics, state->Scroll);
        const RowLayout row = ResolveRowLayout(state, rowIndex);

        if (rowIndex < current.Idx || (rowIndex == current.Idx && current.Off > row.BodyOffset))
        {
            ScrollCore::SnapTo(metrics, &state->Scroll, { rowIndex, row.BodyOffset });
            SyncScrollPixels(state, metrics);
            return;
        }

        bool below = false;
        f32 covered = -current.Off;
        for (i64 walk = current.Idx; walk < rowIndex; walk++)
        {
            covered += ScrollCore::RowExtentAt(metrics, walk);
            if (covered >= state->ViewportHeight)
            {
                below = true;
                break;
            }
        }
        if (!below) below = covered + row.BodyOffset + row.Height > state->ViewportHeight;
        if (!below) return;

        ScrollCore::SnapTo(metrics, &state->Scroll, { rowIndex, row.BodyOffset + row.Height - state->ViewportHeight });
        SyncScrollPixels(state, metrics);
    }

    namespace
    {
        struct NavRows
        {
            i64 Count = 0;
            RowFilter Selectable = nullptr;
            const void* Context = nullptr;
        };

        bool IsNavigable(const NavRows& rows, i64 index)
        {
            return index >= 0 && index < rows.Count && (!rows.Selectable || rows.Selectable(rows.Context, index));
        }

        i64 FindNavigable(const NavRows& rows, i64 start, i64 direction)
        {
            for (i64 index = start; index >= 0 && index < rows.Count; index += direction)
            {
                if (IsNavigable(rows, index)) return index;
            }
            return -1;
        }

        i64 NearestNavigable(const NavRows& rows, i64 start, i64 direction)
        {
            const i64 found = FindNavigable(rows, start, direction);
            return found >= 0 ? found : FindNavigable(rows, start - direction, -direction);
        }

        i64 EdgeRow(const NavRows& rows, i64 direction) { return direction < 0 ? FindNavigable(rows, 0, 1) : FindNavigable(rows, rows.Count - 1, -1); }

        i64 RowIndexOffsetBy(const State* state, i64 fromRow, f32 deltaPixels)
        {
            if (!state || state->ItemCount <= 0) return -1;
            fromRow = max(0LL, min(fromRow, state->ItemCount - 1));

            const ScrollCore::Metrics metrics = MakeMetrics(state);
            const ScrollCore::Pt from = { fromRow, ResolveRowLayout(state, fromRow).BodyOffset + deltaPixels };
            return ScrollCore::Normalize(metrics, from).Idx;
        }

        i64 PageTarget(const State* state, const NavRows& rows, i64 current, i64 direction)
        {
            if (current < 0) return EdgeRow(rows, -direction);
            const f32 pagePixels = max(1.0f, ViewportExtent(state, FlexDirection::Column) - RowHeightAt(state, current));
            i64 target = RowIndexOffsetBy(state, current, (f32)direction * pagePixels);
            target = direction > 0 ? max(current + 1, target) : min(current - 1, target);
            const i64 result = NearestNavigable(rows, target, direction);
            const bool moved = result >= 0 && (direction > 0 ? result > current : result < current);
            return moved ? result : current;
        }
    }

    bool Navigate(State* state, const Input::NavigateInfo& nav, i64* index, RowFilter selectable, const void* context)
    {
        if (!state || !index || !nav.Valid || state->ItemCount <= 0) return false;

        const NavRows rows = { state->ItemCount, selectable, context };
        const i64 current = *index;
        const i64 step = nav.DeltaY < 0 ? -1 : 1;
        i64 next = current;
        switch (nav.DeltaUnit)
        {
        case Input::Unit::Char:
            if (nav.DeltaY == 0) return false;
            next = current >= 0 ? FindNavigable(rows, current + step, step) : EdgeRow(rows, -step);
            break;
        case Input::Unit::Page:
            if (nav.DeltaY == 0) return false;
            next = PageTarget(state, rows, current, step);
            break;
        case Input::Unit::Document:
            next = EdgeRow(rows, (nav.DeltaY != 0 ? nav.DeltaY : nav.DeltaX) < 0 ? -1 : 1);
            break;
        case Input::Unit::Line:
            if (nav.DeltaX == 0) return false;
            next = EdgeRow(rows, nav.DeltaX < 0 ? -1 : 1);
            break;
        default:
            return false;
        }

        if (next >= 0 && next != current)
        {
            *index = next;
            EnsureRowVisible(state, next);
        }
        return true;
    }

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options)
    {
        const auto& style = params.Style;
        state->_FrameScroll = nullptr;
        state->_FrameWrapper = nullptr;
        FollowScale(state);
        if (!state->_HorizontalSettled) AdvanceHorizontalScroll(state);
        state->_HorizontalSettled = false;
        state->Measured = params.RowKeyAt != nullptr;
        state->Indexed = state->Measured || params.ResolveRowMetrics != nullptr;
        state->RowSnap = params.RowSnap;
        bool needsDividers = style.DividerThickness > 0.0f;
        if (state->Measured)
        {
            state->RowKeyAtFn = params.RowKeyAt;
            state->RowKeyContext = params.RowKeyContext;
            SyncMeasuredRows(state, params);
        }
        else if (state->Indexed)
        {
            const i64 itemCount = max(0LL, params.ItemCount);
            const bool unchanged = params.RowMetricsRevision != 0 && params.RowMetricsRevision == state->RowMetricsRevision
                && itemCount == state->ItemCount && params.ResolveRowMetrics == state->ResolveRowMetricsFn
                && params.RowMetricsContext == state->RowMetricsContext && style.DividerThickness == state->RowDividerThickness;
            state->ItemCount = itemCount;
            state->ResolveRowMetricsFn = params.ResolveRowMetrics;
            state->RowMetricsContext = params.RowMetricsContext;
            state->RowDividerThickness = style.DividerThickness;
            state->RowMetricsRevision = params.RowMetricsRevision;
            state->RowHeight = 0.0f;
            state->RowGap = 0.0f;
            state->Stride = 0.0f;

            if (!unchanged)
            {
                RefreshIndexedExtents(state);
            }
        }
        else
        {
            state->RowMetricsRevision = 0;
            state->ItemCount = max(0LL, params.ItemCount);
            state->RowHeight = PixelExtent(params.RowHeight);
            const f32 dividerHeight = 2.0f * PixelExtent(style.DividerSpacing) + PixelExtent(style.DividerThickness);
            needsDividers = dividerHeight > 0.0f;
            state->RowGap = (f32)ToPhysical(params.RowGap) + dividerHeight;
            state->Stride = state->RowHeight + state->RowGap;
        }

        const f32 contentHeight = ContentHeight(state);
        f32 viewportCap = ColdViewportExtent();
        if (options.Region)
        {
            auto& layout = GetCurrentParent()->Layout;
            options.Region->FitRows(ToLogical(state->Indexed ? state->MinRowHeight : state->RowHeight));
            layout.Padding = ToPhysical(options.Region->Insets);
            if (params.FitHeight)
            {
                const f32 chrome = (f32)(layout.Padding.Top + layout.Padding.Bottom + layout.Border.Top + layout.Border.Bottom);
                layout.Height = SizePhysical((u32)(chrome + contentHeight));
                if (layout.MaxHeight.Kind == SizeKind::PhysicalPixels && layout.MaxHeight.Value > chrome)
                    viewportCap = min(viewportCap, layout.MaxHeight.Value - chrome);
            }
        }

        ElementOptions defaults = ElementOptions{}.Width(SizeFill()).Height(SizeFill()).FlexGrow(1).Column().Overflow(Overflow::Scroll).Clickable();
        ElementOptions scrollOptions = options.ScrollOptions.WithDefaults(defaults);
        scrollOptions.Layout.Direction = FlexDirection::Column;
        scrollOptions.Behavior.MouseClickable = true;

        Element& scroll = MakeElement(id, scrollOptions, *options.Type);
        BeginParent(&scroll);
        state->_FrameScroll = &scroll;
        if (state->_ScrollHandlerID != scroll.ID && state->_ScrollHandlerID.IsValid())
            Internal::UnregisterScrollRectHandler(state->_ScrollHandlerID);
        state->_ScrollHandlerID = scroll.ID;
        Internal::RegisterScrollRectHandler(scroll.ID, RevealRect, state);

        const u32 frame = GetCurrentFrame();
        const bool laidOut = state->_BuiltFrame != 0 && state->_BuiltFrame + 1 == frame;
        if (laidOut)
        {
            state->ViewportWidth = (f32)(scroll.Geometry.ContentRect.Right - scroll.Geometry.ContentRect.Left);
            state->ViewportHeight = (f32)(scroll.Geometry.ContentRect.Bottom - scroll.Geometry.ContentRect.Top);
            state->MeasuredContentHeight = state->LastBuiltContentHeight;
        }
        state->LastBuiltContentHeight = contentHeight;

        state->_FrameViewportOverride = 0.0f;
        const bool fitResized = params.FitHeight && contentHeight != state->MeasuredContentHeight;
        if (fitResized) state->_FrameViewportOverride = min(contentHeight, viewportCap);
        state->_FrameNeedsMeasure = !laidOut || fitResized;

        if (options.BeforeScroll)
        {
            options.BeforeScroll(state, options.BeforeScrollContext);
        }

        if (state->Measured && state->FollowEnd) state->Scroll.Target = ScrollCore::MaxPt(MakeMetrics(state));
        ScrollCore::Metrics metrics = RefreshMetrics(state);
        state->_FrameViewportAssumed = metrics.ViewportExtent;

        if (options.HandleKeyboard) options.HandleKeyboard(state, &scroll, options.KeyboardContext);

        ConsumeWheel(state, scroll.ID);

        if (options.BeforeResolve)
        {
            options.BeforeResolve(state, options.BeforeResolveContext);
        }
        if (state->_HasPendingRevealY)
        {
            state->AlignedKey = 0;
            ScrollCore::SnapToPixels(metrics, &state->Scroll, state->_PendingRevealY);
            SyncScrollPixels(state, metrics);
            state->_HasPendingRevealY = false;
        }
        if (state->_HasPendingRevealX)
        {
            ScrollHorizontal(state, state->_PendingRevealX - state->ScrollX, false);
            AdvanceHorizontalScroll(state);
            state->_HasPendingRevealX = false;
        }
        if (state->Measured) state->FollowEnd = TargetsEnd(state, metrics);
        if (!state->FollowEnd) state->HoldKey = 0;

        ScrollCore::Advance(&state->Scroll);
        metrics = RefreshMetrics(state);

        const Projection projection = options.Project ? options.Project(state, options.ProjectContext) : Projection{};

        const ScrollCore::Pt top = ScrollCore::Displayed(metrics, state->Scroll);
        VisibleRange resolvedRange = {};
        if (state->Measured) resolvedRange.First = resolvedRange.Last = BeginMeasuredRows(state, metrics, top);
        else resolvedRange = ResolveVisibleRange(metrics, top);
        state->_FrameFirstVisible = resolvedRange.First;
        state->_FrameLastVisible = resolvedRange.Last;
        state->_FrameBuildRows = nullptr;
        state->_FrameBuildCount = resolvedRange.Last - resolvedRange.First;
        if (options.Project) SelectProjectedRows(state, projection, resolvedRange, metrics.ViewportExtent);
        if (scroll.Is<Result>())
        {
            scroll.DataAs<Result>() = { state->ItemCount, resolvedRange.First, resolvedRange.Last };
        }

        if (!state->Measured) PlaceSlice(&scroll, nullptr, resolvedRange.OffsetPixels);

        ApplyHorizontalScroll(&scroll, state->ScrollX);
        const f32 targetY = ScrollCore::ToPixels(metrics, state->Scroll.Target);
        const f32 maxY = MaxScroll(state, FlexDirection::Column);
        const f32 maxX = MaxScrollX(state);
        ReportScrollEnds(&scroll, targetY <= 0.0f, targetY >= maxY - 0.5f, state->ScrollXState.Target <= 0.0f, state->ScrollXState.Target >= maxX - 0.5f);

        if (state->Measured)
        {
            ElementOptions wrapperOptions = ElementOptions{}.Width(SizeFill()).Height(SizeFit()).Column();
            wrapperOptions.Style.RenderBackground = CheckMeasuredViewport;
            state->_FrameWrapper = &MakeElement<MeasuredResult>(S("__list_core_content"), wrapperOptions);
            state->_FrameWrapper->DataAs<MeasuredResult>() = { state->ViewportWidth, state->ViewportHeight };
            BeginParent(state->_FrameWrapper);
        }
        else if (style.AlternatingRows || needsDividers || options.Project)
        {
            GridData frameData = {};
            GridData* renderData = &frameData;
            i64 renderedCount = state->_FrameBuildCount;
            GridRowData* rows = renderedCount > 0 ? SArena_PushArrayRaw<GridRowData>(GetArena(), (size_t)renderedCount) : nullptr;
            const f32 sliceStart = ScrollCore::ToPixels(metrics, { resolvedRange.First, 0 });
            for (i64 row = 0; row < renderedCount; row++)
            {
                i64 rowIndex = VisibleRowIndex(state, row);
                RowLayout layout = ResolveRowLayout(state, rowIndex);
                GridRowData& paint = rows[row];
                paint.RowIndex = rowIndex;
                paint.RowTop = RowStart(state, rowIndex) - sliceStart + ReorderCore::DisplacementAt(projection.Arrangement, rowIndex);
                paint.RowHeight = layout.Height;
                paint.SpacingBefore = layout.SpacingBefore;
                bool spacingVisible = paint.RowTop >= layout.SpacingBefore;
                paint.DividerBefore = layout.DividerBefore && spacingVisible;
            }
            renderData->Rows = rows;
            renderData->RowCount = renderedCount;
            renderData->DividerThickness = PixelExtent(style.DividerThickness);
            renderData->DividerColor = style.DividerColor;
            renderData->AlternatingRowColor = style.AlternatingRows ? Theme::GetColor(Theme::ColorToken::SurfaceSubtle) : Color{};

            ElementOptions wrapperOptions = ElementOptions{}.Width(options.RowWidth.Or(SizeFill())).Height(SizeFit()).Column();
            if (options.Project)
            {
                const f32 sliceEnd = resolvedRange.Last == state->ItemCount ? ContentHeight(state) : ScrollCore::ToPixels(metrics, { resolvedRange.Last, 0 });
                wrapperOptions.Layout.Height = SizePhysical((u32)max(0.0f, sliceEnd - sliceStart));
            }
            wrapperOptions.Style.RenderBackground = RenderGrid;
            state->_FrameWrapper = &MakeElement<GridResult>(S("__list_core_content"), wrapperOptions);
            state->_FrameWrapper->DataAs<GridResult>() = frameData;
            state->_FrameWrapper->Layout.Gap = (u16)state->RowGap;
            BeginParent(state->_FrameWrapper);
        }

        return scroll;
    }

    ElementResult End(State* state, const SChar* scrollbarID, const SChar* horizontalScrollbarID)
    {
        if (state->_FrameWrapper) EndParent();

        Element* scroll = state->_FrameScroll;
        EndParent();
        if (state->Measured)
        {
            PlaceSlice(scroll, state->_FrameWrapper, SettleMeasuredRows(state));
            if (scroll->Is<Result>()) scroll->DataAs<Result>().LastVisibleRow = state->_FrameLastVisible;
        }
        state->_RenderedScrollY = state->ScrollPixels;
        state->_RenderedScrollX = state->ScrollX;
        state->_RenderedTranslateY = scroll->Scroll.Transform.Y;
        state->_RenderedTranslateX = scroll->Scroll.Transform.X;
        ElementResult contentResult = ResultFromElement(scroll);

        state->_BuiltFrame = GetCurrentFrame();
        if (state->_FrameNeedsMeasure || EffectiveViewportHeight(state) != state->_FrameViewportAssumed)
        {
            UI::RequestNextFrame(UI::FrameReason::Layout);
        }

        if (horizontalScrollbarID && state->ContentWidth > 0.0f)
        {
            ScrollbarResult scrollbar = Scrollbar(horizontalScrollbarID, ScrollbarParams{
                                                                             .ViewportExtent = state->ViewportWidth,
                                                                             .ContentExtent = state->ContentWidth,
                                                                             .ScrollPixels = state->ScrollX,
                                                                             .Orientation = FlexDirection::Row,
                                                                         });

            if (scrollbar.Changed) ScrollHorizontal(state, scrollbar.ScrollPixels - state->ScrollX, false);
        }

        if (scrollbarID)
        {
            ScrollbarResult scrollbar = Scrollbar(scrollbarID, ScrollbarParams{ .ViewportExtent = EffectiveViewportHeight(state),
                                                                   .ContentExtent = ContentHeight(state),
                                                                   .ScrollPixels = ScrollPixels(state, FlexDirection::Column) });

            if (scrollbar.Changed)
            {
                const ScrollCore::Metrics metrics = MakeMetrics(state);
                state->AlignedKey = 0;
                ScrollCore::SnapToPixels(metrics, &state->Scroll, scrollbar.ScrollPixels);
                state->FollowEnd = TargetsEnd(state, metrics);
                SyncScrollPixels(state, metrics);
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
        }

        return contentResult;
    }

    i64 FirstVisibleRow(const State* state) { return state ? state->_FrameFirstVisible : 0; }
    i64 LastVisibleRow(const State* state) { return state ? state->_FrameLastVisible : 0; }
    i64 VisibleRowCount(const State* state) { return state ? state->_FrameBuildCount : 0; }

    i64 VisibleRowIndex(const State* state, i64 buildIndex)
    {
        if (!state || buildIndex < 0 || buildIndex >= state->_FrameBuildCount) return -1;
        const bool projected = state->_FrameBuildRows && state->_FrameBuildRowsFrame == GetCurrentFrame();
        return projected ? state->_FrameBuildRows[buildIndex] : state->_FrameFirstVisible + buildIndex;
    }

    f32 RowHeight(const State* state) { return state ? state->RowHeight : 0.0f; }
    f32 ViewportExtent(const State* state, FlexDirection axis)
    {
        if (!state) return 0.0f;
        return axis == FlexDirection::Row ? state->ViewportWidth : state->ViewportHeight;
    }
    f32 RowHeightAt(const State* state, i64 rowIndex) { return ResolveRowLayout(state, rowIndex).Height; }
    f32 RowSpacingBefore(const State* state, i64 rowIndex) { return ResolveRowLayout(state, rowIndex).SpacingBefore; }

    f32 RowStart(const State* state, i64 rowIndex)
    {
        if (!state || rowIndex < 0 || rowIndex >= state->ItemCount) return 0;
        const f32 start = state->Indexed ? ExtentItemStart(&state->Extents, rowIndex) : (f32)rowIndex * state->Stride;
        return start + ResolveRowLayout(state, rowIndex).BodyOffset;
    }

    i64 RowAtScroll(const State* state)
    {
        if (!state || state->ItemCount <= 0) return -1;
        return RowAtPixel(state, state->ScrollPixels);
    }

    void AnchorScrollTo(State* state, f32 displayedPixels)
    {
        if (!state || state->ItemCount <= 0) return;
        const ScrollCore::Metrics metrics = MakeMetrics(state);
        const f32 oldDebt = state->Scroll.Debt;
        const f32 maxScroll = MaxScroll(state, FlexDirection::Column);
        const f32 clampedDisplayed = max(0.0f, min(displayedPixels, maxScroll));
        const ScrollCore::Pt targetPt = ScrollCore::FromPixels(metrics, clampedDisplayed + oldDebt);
        const f32 clampedTarget = ScrollCore::ToPixels(metrics, targetPt);
        state->Scroll.Target = targetPt;
        state->Scroll.Debt = clampedTarget - clampedDisplayed;
        SyncScrollPixels(state, metrics);
    }

    void PositionRow(State* state, Element* row, i64 rowIndex)
    {
        const f32 sliceStart = RowStart(state, state->_FrameFirstVisible) - ResolveRowLayout(state, state->_FrameFirstVisible).BodyOffset;
        const f32 top = RowStart(state, rowIndex) - sliceStart;
        row->Layout.Position = Position::Absolute;
        row->Layout.Margin.Top = row->Layout.Margin.Bottom = 0;
        row->Layout.Inset.Top = (i32)floorf(max(0.0f, top));
        row->VisualTransform.TranslateY = top - (f32)row->Layout.Inset.Top;
    }

    bool NextMeasuredRow(State* state, i64* rowIndex)
    {
        const i64 next = state->_FrameLastVisible;
        const bool toEnd = state->FollowEnd && state->Scroll.Debt == 0.0f;
        if (next >= state->ItemCount) return false;
        if (!toEnd && next > state->_FrameHeldRow
            && state->_FrameBuiltBottom - state->Extents.Extents[next - 1] >= EffectiveViewportHeight(state)) return false;

        MeasuredRow& row = state->MeasuredRows.Data[next];
        const u64 key = state->RowKeyAtFn(next, state->RowKeyContext);
        if (row.Key != key) row = { .Key = key, .Height = row.Height };
        *rowIndex = next;
        state->_FrameLastVisible++;
        state->_FrameBuildCount++;
        return true;
    }

    void MeasureBuiltRow(State* state, Element* element, i64 rowIndex)
    {
        const f32 above = SpaceAbove(state, rowIndex);
        const f32 below = SpaceBelow(state, rowIndex);
        element->Layout.Margin.Top += (u16)above;
        element->Layout.Margin.Bottom += (u16)below;
        if (state->ViewportWidth > 0.0f)
        {
            const u32 width = (u32)state->ViewportWidth;
            LayoutMeasure(element, { .MinWidth = width, .MaxWidth = width, .TightWidth = true }, GetArena());
            MeasuredRow& row = state->MeasuredRows.Data[rowIndex];
            const f32 height = (f32)element->Geometry.DesiredSize.Height - above - below;
            if (row.Key == state->HoldKey && row.Height != height)
            {
                state->FollowEnd = false;
                state->HoldKey = 0;
            }
            row.Height = height;
            ExtentUpdate(&state->Extents, rowIndex, MeasuredExtent(state, rowIndex));
            row.Width = state->ViewportWidth;
            row.BuiltFrame = GetCurrentFrame();
        }
        if (rowIndex >= state->_FrameHeldRow) state->_FrameBuiltBottom += state->Extents.Extents[rowIndex];
    }

    u64 MeasuredRowKey(const State* state, i64 rowIndex) { return state->MeasuredRows.Data[rowIndex].Key; }

    void FindMeasuredRow(const State* state, u64 key, i64* row)
    {
        const auto& rows = state->MeasuredRows;
        if (key && *row >= 0 && *row < rows.Count && rows.Data[*row].Key == key) return;
        *row = -1;
        if (!key) return;
        for (u32 i = 0; i < rows.Count && *row < 0; ++i)
            if (rows.Data[i].Key == key) *row = i;
    }

    namespace
    {
        void GlideTo(State* state, ScrollCore::Pt target)
        {
            const ScrollCore::Metrics metrics = MakeMetrics(state);
            const f32 distance = ScrollCore::Distance(metrics, ScrollCore::Displayed(metrics, state->Scroll), target);
            state->Scroll = { target, max(-metrics.ViewportExtent, min(distance, metrics.ViewportExtent)) };
            UI::RequestNextFrame(UI::FrameReason::Input);
        }
    }

    void ScrollToEnd(State* state)
    {
        state->AlignedKey = 0;
        GlideTo(state, ScrollCore::MaxPt(MakeMetrics(state)));
        state->FollowEnd = true;
    }

    void ScrollToRow(State* state, u64 key, ScrollAlignment alignment)
    {
        state->AlignedKey = key;
        state->Aligned = alignment;
        const i64 row = AlignedRow(state);
        if (row >= 0) GlideTo(state, AlignedPt(state, row));
    }

    void HoldRow(State* state, u64 key) { state->HoldKey = key; }

    bool FollowsEnd(const State* state) { return state->FollowEnd; }

    i64 RowIndexAtViewportY(const State* state, f32 viewportY)
    {
        if (!state || state->ItemCount <= 0) return -1;

        const ScrollCore::Metrics metrics = MakeMetrics(state);
        ScrollCore::Pt pt = ScrollCore::Displayed(metrics, state->Scroll);
        pt.Off += viewportY;
        return ScrollCore::Normalize(metrics, pt).Idx;
    }

    Element* ScrollElement(const State* state) { return state ? state->_FrameScroll : nullptr; }

    ElementOptions Surface(const ElementOptionsData& options, bool bare, bool columns)
    {
        ElementOptions defaults = bare ? ElementOptions{} : Chrome::Panel(options._Size);
        defaults.Overflow(Overflow::Hidden).Height(SizeFill()).Clickable().KeyboardActivatable();
        defaults.Layout.Direction = columns ? FlexDirection::Column : FlexDirection::Row;
        return options.WithDefaults(defaults);
    }

    ElementOptions Embedded(ComponentSize size, bool fitHeight, bool suppressFocus, bool focusable)
    {
        const auto options = ElementOptions{}.Size(size).Width(SizeFill()).Height(fitHeight ? SizeFit() : SizeFill())
            .FlexGrow(fitHeight ? (u16)0 : (u16)1).KeyboardFocusable(focusable).SuppressKeyboardFocusRing(suppressFocus);
        return Surface(options, true);
    }

    Body ResolveBody(ElementOptions& surface, const Collections::BodyStyle& style, bool bare, bool columns)
    {
        Body body = { .Style = style, .Columns = columns };
        if (columns) return body;
        auto& layout = surface.Layout;
        if (bare && !layout.Padding) layout.Padding = Padding{};
        body.Region = Chrome::InsetRegion(surface);
        layout.Padding = Padding{};
        return body;
    }

    ElementOptions Body::RowOptions(f32 height, bool selected, const ElementOptions& options) const
    {
        ElementOptions row = {};
        if (!Columns) row.Width(SizeFill()).Row().AlignItems(AlignItems::Center);
        row.Layout.Padding = Style.Row.Padding;
        row.Style.BorderRadius = Style.Row.BorderRadius;
        if (selected)
        {
            row.Style.BackgroundColor = Theme::GetColor(Theme::ColorToken::Selection);
            row.Behavior.Selected = true;
        }
        row = options.WithDefaults(row);
        if (!row.Style.BorderRadius) row.Style.BorderRadius = Columns ? BorderRadius{} : BorderRadius(Region.RowRadius(height));
        if (!Columns && !row.Layout.Padding) row.Layout.Padding = Chrome::RowPadding(*row.Style.BorderRadius, height);
        return row;
    }

    static constexpr u16 c_stickyShadowFadeDesign = 24;
    static constexpr f32 c_stickyShadowStrength = 0.85f;

    void ApplyHorizontalScroll(Element* element, f32 scrollX)
    {
        element->Scroll.Jump(0, scrollX);
    }

    f32 StickyShadowFade(f32 scrollPx)
    {
        if (scrollPx <= 0.0f) return 0.0f;
        return min(1.0f, scrollPx / ToPhysical((f32)Sp(c_stickyShadowFadeDesign)));
    }

    void DrawStickyShadow(Physical::Rect rect, f32 fade, f32 angleDegrees)
    {
        if (fade <= 0.0f || rect.Right <= rect.Left || rect.Bottom <= rect.Top) return;

        const Theme::ElevationShadow& raised = Theme::Shadow(Theme::Elevation::Raised);
        Color themeShadow = raised.Ambient.ShadowColor.A > 0 ? raised.Ambient.ShadowColor : raised.Key.ShadowColor;
        f32 peakAlpha = (f32)themeShadow.A * c_stickyShadowStrength * fade;
        if (peakAlpha > 255.0f) peakAlpha = 255.0f;

        Color shadow = Color(themeShadow.R, themeShadow.G, themeShadow.B, (u8)peakAlpha);
        if (shadow.A == 0) return;

        Renderer::GradientStyle gradient = {};
        gradient.StartColor = shadow;
        gradient.EndColor = shadow.WithOpacity(0.0f);
        gradient.AngleDegrees = angleDegrees;
        Renderer::FillGradient(rect, gradient);
    }

    Color CompositeOver(Color base, Color overlay)
    {
        if (overlay.A == 0) return base;
        if (overlay.A == 255) return overlay;
        return Color::Lerp(base, Color(overlay.R, overlay.G, overlay.B, 255), (f32)overlay.A / 255.0f);
    }

    Color OpaqueRowColor(Color outerBackground, bool alternatingRows, i64 rowIndex)
    {
        Color base = outerBackground.A == 255 ? outerBackground : CompositeOver(Theme::GetColor(Theme::ColorToken::Background), outerBackground);

        if (alternatingRows && rowIndex % 2 != 0)
        {
            base = CompositeOver(base, Theme::GetColor(Theme::ColorToken::SurfaceSubtle));
        }
        return base;
    }
}
