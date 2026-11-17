#include "loopui/pch.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/collections/list_core.h"
#include "loopui/ui/components/scroll_core.h"
#include "loopui/ui/components/scrollbar.h"
#include "loopui/platform/renderer/renderer.h"

#include <string.h>

namespace UI::ListCore
{
    namespace
    {
        constexpr i64 kOverscanRows = 2;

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

        u32 NextPowerOfTwo(u32 value)
        {
            u32 result = 1;
            while (result < value && result < (1u << 31)) result <<= 1;
            return result;
        }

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

                    Rect32 rowRect = {
                        left,
                        (i32)(top + item.RowTop + 0.5f),
                        right,
                        (i32)(top + item.RowTop + item.RowHeight + 0.5f),
                    };
                    Renderer::FillRect(rowRect, data->AlternatingRowColor, 0, 0, 0, 0);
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
                i32 y0 = (i32)(lineTop + 0.5f);
                i32 y1 = (i32)(lineTop + data->DividerThickness + 0.5f);
                if (y1 <= y0) y1 = y0 + 1;
                Renderer::FillRect({ left, y0, right, y1 }, dividerColor, 0, 0, 0, 0);
            }
        }
    }

    struct Selection
    {
        u64* IDs = nullptr;
        u8* Occupied = nullptr;
        u32 Capacity = 0;
        u32 Count = 0;
        u32 Revision = 0;
        SArena OwnedArena = {};
    };

    struct State
    {
        ScrollCore::State Scroll = {};
        f32 ScrollPixels = 0.0f;
        ScrollCore::LinearState ScrollXState = {};
        f32 ScrollX = 0.0f;
        f32 ContentWidth = 0.0f;
        f32 ViewportWidth = 0.0f;
        f32 ViewportHeight = 0.0f;
        f32 RowHeight = 0.0f;
        f32 DividerHeight = 0.0f;
        f32 Stride = 0.0f;
        i64 ItemCount = 0;
        i64 VisibleRows = 0;
        u8 Indexed : 1 = false;
        u8 RowSnap : 1 = false;

        // Row extent, start and pixel lookup for an indexed list are VirtualizationCore's job;
        // see Options::Reconcile for how a host can keep this current itself.
        RowMetricsResolver ResolveRowMetricsFn = nullptr;
        void* RowMetricsContext = nullptr;
        f32 RowDividerThickness = 0.0f;
        VirtualizationCore::State* VCore = nullptr;

        Element* _FrameScroll = nullptr;
        Element* _FrameWrapper = nullptr;
        i64 _FrameFirstVisible = 0;
        i64 _FrameLastVisible = 0;
        i64* _FrameBuildRows = nullptr;
        i64 _FrameBuildCount = 0;
        f32 _FrameViewportAssumed = 0.0f;
        // The frame of the last EndBuild. Only a list built in the frame before has a laid-out viewport.
        u32 _BuiltFrame = 0;
        u8 _HorizontalSettled : 1 = false;
    };

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->VCore = VirtualizationCore::MakeState(arena);
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        VirtualizationCore::ReleaseState(state->VCore);
    }

    VirtualizationCore::State* Virtualization(State* state) { return state ? state->VCore : nullptr; }

    Selection* MakeSelection(SArena* arena, u32 initialCapacity)
    {
        Selection* selection = SArena_PushAndZeroStruct(arena, Selection);
        selection->OwnedArena = SArena_MakeSmall();
        selection->Capacity = NextPowerOfTwo(max(2u, initialCapacity));
        selection->IDs = (u64*)SArena_Alloc(&selection->OwnedArena, sizeof(u64) * selection->Capacity, alignof(u64));
        selection->Occupied = (u8*)SArena_Alloc(&selection->OwnedArena, sizeof(u8) * selection->Capacity, alignof(u8));
        memset(selection->Occupied, 0, sizeof(u8) * selection->Capacity);
        return selection;
    }

    void ReleaseSelection(Selection* selection)
    {
        if (!selection || !selection->OwnedArena.Base) return;
        SArena_Release(&selection->OwnedArena);
        selection->IDs = nullptr;
        selection->Occupied = nullptr;
        selection->Capacity = 0;
        selection->Count = 0;
        selection->Revision++;
    }

    namespace
    {
        u32 SelectionProbe(const Selection* selection, u64 id)
        {
            u64 hash = id ^ (id >> 32);
            hash *= 0x9E3779B97F4A7C15ull;
            hash ^= hash >> 32;

            u32 mask = selection->Capacity - 1;
            u32 index = (u32)hash & mask;
            for (u32 probe = 0; probe < selection->Capacity; probe++)
            {
                u32 slot = (index + probe) & mask;
                if (!selection->Occupied[slot] || selection->IDs[slot] == id) return slot;
            }
            return UINT32_MAX;
        }

        void GrowSelection(Selection* selection)
        {
            Selection grown = {};
            grown.OwnedArena = SArena_MakeSmall();
            grown.Capacity = selection->Capacity * 2;
            grown.IDs = (u64*)SArena_Alloc(&grown.OwnedArena, sizeof(u64) * grown.Capacity, alignof(u64));
            grown.Occupied = (u8*)SArena_Alloc(&grown.OwnedArena, sizeof(u8) * grown.Capacity, alignof(u8));
            memset(grown.Occupied, 0, sizeof(u8) * grown.Capacity);

            for (u32 index = 0; index < selection->Capacity; index++)
            {
                if (!selection->Occupied[index]) continue;
                u32 slot = SelectionProbe(&grown, selection->IDs[index]);
                grown.IDs[slot] = selection->IDs[index];
                grown.Occupied[slot] = 1;
                grown.Count++;
            }

            SArena_Release(&selection->OwnedArena);
            grown.Revision = selection->Revision;
            *selection = grown;
        }

    }

    bool SelectionContains(const Selection* selection, u64 id)
    {
        if (!selection || !selection->Occupied || selection->Capacity == 0) return false;
        u32 slot = SelectionProbe(selection, id);
        return slot != UINT32_MAX && selection->Occupied[slot] && selection->IDs[slot] == id;
    }

    u32 SelectionCount(const Selection* selection) { return selection ? selection->Count : 0; }
    u32 SelectionRevision(const Selection* selection) { return selection ? selection->Revision : 0; }

    void SelectionAdd(Selection* selection, u64 id)
    {
        if (!selection) return;
        if (selection->Count >= selection->Capacity * 3 / 4) GrowSelection(selection);

        u32 slot = SelectionProbe(selection, id);
        if (slot == UINT32_MAX || selection->Occupied[slot]) return;
        selection->IDs[slot] = id;
        selection->Occupied[slot] = 1;
        selection->Count++;
        selection->Revision++;
    }

    void SelectionRemove(Selection* selection, u64 id)
    {
        if (!selection || !selection->Occupied || selection->Capacity == 0) return;
        u32 slot = SelectionProbe(selection, id);
        if (slot == UINT32_MAX || !selection->Occupied[slot] || selection->IDs[slot] != id) return;

        selection->Occupied[slot] = 0;
        selection->Count--;
        selection->Revision++;

        u32 mask = selection->Capacity - 1;
        u32 next = (slot + 1) & mask;
        while (selection->Occupied[next])
        {
            u64 displacedID = selection->IDs[next];
            selection->Occupied[next] = 0;
            selection->Count--;
            SelectionAdd(selection, displacedID);
            next = (next + 1) & mask;
        }
    }

    void SelectionToggle(Selection* selection, u64 id)
    {
        if (SelectionContains(selection, id)) SelectionRemove(selection, id);
        else SelectionAdd(selection, id);
    }

    void SelectionClear(Selection* selection)
    {
        if (!selection || !selection->Occupied || selection->Count == 0) return;
        memset(selection->Occupied, 0, sizeof(u8) * selection->Capacity);
        selection->Count = 0;
        selection->Revision++;
    }

    void SelectionRetain(Selection* selection, const u64* ids, const u8* keep, i64 count, SArena* scratch)
    {
        if (!selection || selection->Count == 0) return;

        // Mark each selected slot whose id appears; marks also make duplicate ids count once.
        u8* marks = (u8*)SArena_Alloc(scratch, selection->Capacity, alignof(u8));
        memset(marks, 0, selection->Capacity);
        u32 found = 0;
        for (i64 i = 0; ids && i < count && found < selection->Count; ++i)
        {
            const u64 id = ids[i];
            if (!id || (keep && !keep[i])) continue;
            const u32 slot = SelectionProbe(selection, id);
            if (slot == UINT32_MAX || !selection->Occupied[slot] || selection->IDs[slot] != id || marks[slot]) continue;
            marks[slot] = 1;
            found++;
        }
        if (found == selection->Count) return;

        u64* kept = found > 0 ? (u64*)SArena_Alloc(scratch, sizeof(u64) * found, alignof(u64)) : nullptr;
        u32 keptCount = 0;
        for (u32 slot = 0; slot < selection->Capacity; ++slot)
        {
            if (selection->Occupied[slot] && marks[slot]) kept[keptCount++] = selection->IDs[slot];
        }
        SelectionClear(selection);
        for (u32 i = 0; i < keptCount; ++i) SelectionAdd(selection, kept[i]);
    }

    f32 TotalContentHeight(i64 itemCount, f32 rowHeight, f32 dividerHeight)
    {
        if (itemCount <= 0 || rowHeight <= 0.0f) return 0.0f;
        return (f32)itemCount * rowHeight + (f32)(itemCount - 1) * dividerHeight;
    }

    f32 ContentHeight(const State* state)
    {
        if (!state) return 0.0f;
        if (!state->Indexed) return TotalContentHeight(state->ItemCount, state->RowHeight, state->DividerHeight);
        return VirtualizationCore::ContentExtent(state->VCore);
    }

    namespace
    {
        RowMetrics NormalizeRowMetrics(RowMetrics metrics, f32 dividerThickness)
        {
            metrics.Height = (f32)(u16)min(max(0.0f, metrics.Height), (f32)UINT16_MAX);
            metrics.SpacingBefore = max(0.0f, metrics.SpacingBefore);
            if (metrics.DividerBefore)
            {
                metrics.SpacingBefore = max(metrics.SpacingBefore, max(0.0f, dividerThickness));
            }
            metrics.SpacingBefore = (f32)(u16)min(metrics.SpacingBefore, (f32)UINT16_MAX);
            return metrics;
        }

        RowMetrics ResolveIndexedMetrics(const State* state, i64 rowIndex)
        {
            if (!state->ResolveRowMetricsFn || rowIndex < 0 || rowIndex >= state->ItemCount) return {};
            return NormalizeRowMetrics(state->ResolveRowMetricsFn(rowIndex, state->RowMetricsContext), state->RowDividerThickness);
        }

        f32 ResolveIndexedExtent(const State* state, i64 rowIndex)
        {
            const RowMetrics metrics = ResolveIndexedMetrics(state, rowIndex);
            return metrics.SpacingBefore + metrics.Height;
        }

        bool RefreshIndexedRange(State* state, i64 first, i64 last)
        {
            if (!state->ResolveRowMetricsFn) return false;
            first = max(0LL, first);
            last = min(state->ItemCount, last);

            bool changed = false;
            for (i64 row = first; row < last; row++)
            {
                const f32 extent = ResolveIndexedExtent(state, row);
                if (VirtualizationCore::SetExtent(state->VCore, row, extent, VirtualizationCore::Quality::Exact)) changed = true;
            }
            return changed;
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
            row.SpacingBefore = rowIndex > 0 ? state->DividerHeight : 0.0f;
            row.DividerBefore = rowIndex > 0 && state->DividerHeight > 0.0f;
            return row;
        }

        f32 ColdViewportExtent() { return (f32)GetWindowSize().Height; }

        // Until its first layout a list scrolls as if it filled the window.
        f32 EffectiveViewportHeight(const State* state)
        {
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
                metrics = VirtualizationCore::MakeScrollMetrics(state->VCore, metrics.ViewportExtent);
            }
            else
            {
                metrics.Stride = state->Stride;
                metrics.LastRowTrim = state->DividerHeight;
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

        f32 MaxScrollX(const State* state) { return max(0.0f, state->ContentWidth - state->ViewportWidth); }

        void AdvanceHorizontalScroll(State* state)
        {
            if (ScrollCore::Advance(&state->ScrollXState, GetAnimationRate())) Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
            ScrollCore::ClampState(&state->ScrollXState, 0.0f, MaxScrollX(state));
            state->ScrollX = floorf(max(0.0f, ScrollCore::Displayed(state->ScrollXState)));
        }

        i64 RowAtPixel(const State* state, f32 pixel)
        {
            if (state->ItemCount <= 0) return 0;
            if (state->Indexed) return VirtualizationCore::ItemAtPixel(state->VCore, pixel);
            if (state->Stride <= 0.0f || pixel <= 0.0f) return 0;
            return min(state->ItemCount - 1, (i64)(pixel / state->Stride));
        }

        // The visible rows plus those the projection moves into view: rows within the shift's
        // reach of the viewport, the dragged span where it now shows, and the pinned row.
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

            state->_FrameBuildRows = (i64*)SArena_Alloc(GetArena(), sizeof(i64) * (size_t)capacity, alignof(i64));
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

    VisibleRange ResolveVisibleRange(const ScrollCore::Metrics& metrics, ScrollCore::Pt pt)
    {
        VisibleRange result = {};
        const i64 rowCount = metrics.RowCount;
        if (rowCount <= 0) return result;

        if (metrics.ViewportExtent <= 0.0f || (metrics.Stride <= 0.0f && !metrics.RowExtent))
        {
            result.Last = min(rowCount, c_unmeasuredViewportRowCap);
            result.VisibleRows = result.Last;
            return result;
        }

        const ScrollCore::Pt anchored = ScrollCore::Clamp(metrics, pt);
        result.First = anchored.Idx;
        result.OffsetPixels = anchored.Off;

        if (metrics.Stride > 0.0f)
        {
            result.VisibleRows = (i64)(metrics.ViewportExtent / metrics.Stride);
            result.Last = min(rowCount, result.First + result.VisibleRows + kOverscanRows);
            return result;
        }

        i64 lastTouched = anchored.Idx;
        f32 covered = -anchored.Off;
        for (i64 row = anchored.Idx; row < rowCount && covered < metrics.ViewportExtent; row++)
        {
            lastTouched = row;
            covered += ScrollCore::RowExtentAt(metrics, row);
        }
        result.VisibleRows = max(0LL, lastTouched - result.First + 1);
        result.Last = min(rowCount, lastTouched + 1 + kOverscanRows);
        return result;
    }

    f32 MeasureRow(const RowMetrics& metrics, f32 dividerThickness)
    {
        RowMetrics normalized = NormalizeRowMetrics(metrics, dividerThickness);
        return normalized.SpacingBefore + normalized.Height;
    }

    i64 NavigateIndex(i64 currentIndex, i64 itemCount, i64 visibleRows, const Input::NavigateInfo& nav, bool* handled)
    {
        if (handled) *handled = false;
        if (itemCount <= 0 || !nav.Valid) return currentIndex;

        i64 next = currentIndex < 0 ? 0 : currentIndex;
        bool moved = false;
        if (nav.DeltaY != 0 && nav.DeltaUnit == Input::Unit::Char)
        {
            next += nav.DeltaY;
            moved = true;
        }
        else if (nav.DeltaY != 0 && nav.DeltaUnit == Input::Unit::Page)
        {
            next += nav.DeltaY * max(1LL, visibleRows - 1);
            moved = true;
        }
        else if (nav.DeltaUnit == Input::Unit::Document)
        {
            i8 direction = nav.DeltaY != 0 ? nav.DeltaY : nav.DeltaX;
            next = direction < 0 ? 0 : itemCount - 1;
            moved = true;
        }
        else if (nav.DeltaUnit == Input::Unit::Line && nav.DeltaX != 0)
        {
            next = nav.DeltaX < 0 ? 0 : itemCount - 1;
            moved = true;
        }

        if (handled) *handled = moved;
        return moved ? max(0LL, min(next, itemCount - 1)) : currentIndex;
    }

    f32 SettleHorizontal(State* state, f32 contentWidth)
    {
        if (!state) return 0.0f;
        state->ContentWidth = contentWidth;
        AdvanceHorizontalScroll(state);
        state->_HorizontalSettled = true;
        return state->ScrollX;
    }

    f32 ScrollPixels(const State* state, Direction axis)
    {
        if (!state) return 0.0f;
        return axis == Direction::Horizontal ? state->ScrollX : state->ScrollPixels;
    }

    void RefreshExtents(State* state)
    {
        if (state) RefreshMetrics(state);
    }

    f32 MaxScroll(const State* state, Direction axis)
    {
        if (!state) return 0.0f;
        if (axis == Direction::Horizontal) return MaxScrollX(state);
        return max(0.0f, ContentHeight(state) - EffectiveViewportHeight(state));
    }

    void ScrollBy(State* state, Direction axis, f32 deltaPixels, bool animate, bool byRows)
    {
        if (!state || deltaPixels == 0.0f) return;

        if (axis == Direction::Horizontal)
        {
            if (ScrollCore::ApplyDelta(&state->ScrollXState, deltaPixels, 0.0f, MaxScrollX(state), animate) != 0.0f)
            {
                Runtime::RequestNextFrame(Runtime::FrameReason::Input);
            }
            return;
        }

        const ScrollCore::Metrics metrics = MakeMetrics(state);
        if (byRows && state->RowSnap) ScrollCore::ApplyDeltaByRows(metrics, &state->Scroll, deltaPixels, animate);
        else ScrollCore::ApplyDelta(metrics, &state->Scroll, deltaPixels, animate);
        SyncScrollPixels(state, metrics);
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

    bool Navigate(State* state, i64 itemCount, const Input::NavigateInfo& nav, i64* index)
    {
        if (!state || !index || itemCount <= 0 || !nav.Valid) return false;

        bool moved = false;
        i64 next = NavigateIndex(*index, itemCount, state->VisibleRows, nav, &moved);
        if (!moved) return false;
        state->ItemCount = itemCount;
        *index = next;
        EnsureRowVisible(state, next);
        return true;
    }

    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options)
    {
        state->_FrameScroll = nullptr;
        state->_FrameWrapper = nullptr;
        if (!state->_HorizontalSettled) AdvanceHorizontalScroll(state);
        state->_HorizontalSettled = false;
        state->Indexed = params.ResolveRowMetrics != nullptr;
        state->RowSnap = params.RowSnap;
        if (state->Indexed)
        {
            state->ItemCount = max(0LL, params.ItemCount);
            state->ResolveRowMetricsFn = params.ResolveRowMetrics;
            state->RowMetricsContext = params.RowMetricsContext;
            state->RowDividerThickness = params.DividerThickness;
            state->RowHeight = 0.0f;
            state->DividerHeight = 0.0f;
            state->Stride = 0.0f;

            const VirtualizationCore::Range fresh = VirtualizationCore::SyncCount(state->VCore, state->ItemCount, params.RowHeight);
            if (options.Reconcile)
            {
                RefreshIndexedRange(state, fresh.First, fresh.Last);
            }
            else
            {
                RefreshIndexedRange(state, 0, state->ItemCount);
            }
        }
        else
        {
            state->ItemCount = max(0LL, params.ItemCount);
            state->RowHeight = params.RowHeight;
            state->DividerHeight = (f32)(u16)(2.0f * params.DividerSpacing + params.DividerThickness);
            state->Stride = state->RowHeight + state->DividerHeight;
        }

        ScrollCore::Metrics metrics = RefreshMetrics(state);
        state->_FrameViewportAssumed = metrics.ViewportExtent;
        VisibleRange initialRange = ResolveVisibleRange(metrics, ScrollCore::Displayed(metrics, state->Scroll));
        state->VisibleRows = initialRange.VisibleRows;

        ElementOptions defaults = ElementOptions{}.Width(SizeFill()).Height(SizeFill()).FlexGrow(1).Vertical().Overflow(Overflow::Scroll).Clickable();
        ElementOptions scrollOptions = MergeElementOptions(options.ScrollOptions, defaults);
        scrollOptions.Layout.Direction = Direction::Vertical;
        scrollOptions.Behavior.MouseClickable = true;

        Element& scroll = MakeElement(id, scrollOptions, *options.Type);
        BeginParent(&scroll);
        state->_FrameScroll = &scroll;

        for (Event* event = nullptr; NextEvent(&event);)
        {
            if (options.HandleEvent && options.HandleEvent(state, event, options.EventContext))
            {
                ConsumeEvent(event);
                continue;
            }

            if (event->Kind == EventKind::Scroll && event->TargetID == scroll.ID)
            {
                ScrollAxes axes = ScrollAxes::Vertical;
                if (MaxScroll(state, Direction::Horizontal) > 0.0f) axes = axes | ScrollAxes::Horizontal;

                const WheelDelta delta = ResolveWheelDelta(*event, axes);
                const bool animate = event->ScrollUnit != ::Input::ScrollUnit::Pixel;
                const bool byRows = event->ScrollUnit == ::Input::ScrollUnit::Line;

                ScrollBy(state, Direction::Horizontal, delta.X, animate);
                ScrollBy(state, Direction::Vertical, delta.Y, animate, byRows);
                ConsumeEvent(event);
            }
        }

        if (state->Indexed && options.Reconcile)
        {
            metrics = RefreshMetrics(state);
            const VisibleRange provisional = ResolveVisibleRange(metrics, ScrollCore::Displayed(metrics, state->Scroll));

            const bool changed = options.Reconcile(state, provisional.First, provisional.Last, options.ReconcileContext);
            if (changed) metrics = RefreshMetrics(state);
        }

        if (options.BeforeResolve)
        {
            options.BeforeResolve(state, options.BeforeResolveContext);
        }

        if (ScrollCore::Advance(&state->Scroll, GetAnimationRate())) Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
        metrics = RefreshMetrics(state);

        const Projection projection = options.Project ? options.Project(state, options.ProjectContext) : Projection{};

        VisibleRange resolvedRange = ResolveVisibleRange(metrics, ScrollCore::Displayed(metrics, state->Scroll));
        state->VisibleRows = resolvedRange.VisibleRows;
        state->_FrameFirstVisible = resolvedRange.First;
        state->_FrameLastVisible = resolvedRange.Last;
        state->_FrameBuildRows = nullptr;
        state->_FrameBuildCount = resolvedRange.Last - resolvedRange.First;
        if (options.Project) SelectProjectedRows(state, projection, resolvedRange, metrics.ViewportExtent);
        if (scroll.Is<Result>())
        {
            scroll.DataAs<Result>() = { state->ItemCount, resolvedRange.First, resolvedRange.Last };        }

        scroll.Scroll.TargetY = resolvedRange.OffsetPixels;
        scroll.Scroll.PositionY = resolvedRange.OffsetPixels;
        scroll.Scroll.Transform.TranslateY = (i32)resolvedRange.OffsetPixels;

        ApplyHorizontalScroll(&scroll, state->ScrollX);

        bool needsDividers = state->Indexed ? params.DividerThickness > 0.0f : state->DividerHeight > 0.0f;
        if (params.AlternatingRows || needsDividers || options.Project)
        {
            GridData frameData = {};
            GridData* renderData = &frameData;
            i64 renderedCount = state->_FrameBuildCount;
            GridRowData* rows = renderedCount > 0 ? (GridRowData*)SArena_Alloc(GetArena(), sizeof(GridRowData) * (size_t)renderedCount, alignof(GridRowData)) : nullptr;
            const f32 sliceStart = ScrollCore::ToPixels(metrics, { resolvedRange.First, 0 });
            for (i64 row = 0; row < renderedCount; row++)
            {
                i64 rowIndex = BuildRowIndex(state, row);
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
            renderData->DividerThickness = params.DividerThickness;
            renderData->DividerColor = params.DividerColor;
            renderData->AlternatingRowColor = params.AlternatingRows ? Theme::GetColor(Theme::ColorToken::SurfaceMuted) : Color{};

            ElementOptions wrapperOptions = ElementOptions{}.Width(options.RowWidth.Or(SizeFill())).Height(SizeFit()).Vertical().Gap((u16)state->DividerHeight);
            if (options.Project)
            {
                const f32 sliceEnd = resolvedRange.Last == state->ItemCount ? ContentHeight(state) : ScrollCore::ToPixels(metrics, { resolvedRange.Last, 0 });
                wrapperOptions.Layout.Height = SizePixels((u16)min(sliceEnd - sliceStart, (f32)UINT16_MAX));
            }
            wrapperOptions.Style.RenderBackground = RenderGrid;
            state->_FrameWrapper = &MakeElement<GridResult>(S("__list_core_content"), wrapperOptions);
            state->_FrameWrapper->DataAs<GridResult>() = frameData;
            BeginParent(state->_FrameWrapper);
        }

        return scroll;
    }

    ElementResult EndBuild(State* state, const SChar* scrollbarID, const SChar* horizontalScrollbarID)
    {
        if (state->_FrameWrapper) EndParent();

        Element* scroll = state->_FrameScroll;
        EndParent();
        ElementResult contentResult = ResultFromElement(scroll);

        // The scroll element's geometry comes from the last layout. A list missing from it, built
        // for the first time or again after an absence, has a new element with no size yet: keep the
        // viewport it last had rather than collapse to zero, and measure it next frame.
        const u32 frame = GetCurrentFrame();
        const bool laidOut = state->_BuiltFrame != 0 && state->_BuiltFrame + 1 == frame;
        state->_BuiltFrame = frame;
        if (laidOut)
        {
            state->ViewportWidth = (f32)(scroll->Geometry.ContentRect.Right - scroll->Geometry.ContentRect.Left);
            state->ViewportHeight = (f32)(scroll->Geometry.ContentRect.Bottom - scroll->Geometry.ContentRect.Top);
        }

        if (!laidOut || state->ViewportHeight != state->_FrameViewportAssumed) Runtime::RequestNextFrame(Runtime::FrameReason::Layout);

        if (horizontalScrollbarID && state->ContentWidth > 0.0f)
        {
            ScrollbarResult scrollbar = Scrollbar(horizontalScrollbarID, ScrollbarParams{
                                                                             .ViewportExtent = state->ViewportWidth,
                                                                             .ContentExtent = state->ContentWidth,
                                                                             .ScrollPixels = state->ScrollX,
                                                                             .Orientation = Direction::Horizontal,
                                                                         });

            if (scrollbar.Changed) ScrollBy(state, Direction::Horizontal, scrollbar.ScrollPixels - state->ScrollX, false);
        }

        if (scrollbarID)
        {
            ScrollbarResult scrollbar = Scrollbar(scrollbarID, ScrollbarParams{ .ViewportExtent = state->ViewportHeight,
                                                                   .ContentExtent = ContentHeight(state),
                                                                   .ScrollPixels = ScrollPixels(state, Direction::Vertical) });

            if (scrollbar.Changed)
            {
                const ScrollCore::Metrics metrics = MakeMetrics(state);
                ScrollCore::SnapToPixels(metrics, &state->Scroll, scrollbar.ScrollPixels);
                SyncScrollPixels(state, metrics);
                Runtime::RequestNextFrame(Runtime::FrameReason::Input);
            }
        }

        return contentResult;
    }

    i64 FirstVisibleRow(const State* state) { return state ? state->_FrameFirstVisible : 0; }
    i64 LastVisibleRow(const State* state) { return state ? state->_FrameLastVisible : 0; }
    i64 BuildRowCount(const State* state) { return state ? state->_FrameBuildCount : 0; }

    i64 BuildRowIndex(const State* state, i64 buildIndex)
    {
        if (!state || buildIndex < 0 || buildIndex >= state->_FrameBuildCount) return -1;
        return state->_FrameBuildRows ? state->_FrameBuildRows[buildIndex] : state->_FrameFirstVisible + buildIndex;
    }

    f32 RowHeight(const State* state) { return state ? state->RowHeight : 0.0f; }
    f32 ViewportExtent(const State* state, Direction axis)
    {
        if (!state) return 0.0f;
        return axis == Direction::Horizontal ? state->ViewportWidth : state->ViewportHeight;
    }
    f32 RowHeightAt(const State* state, i64 rowIndex) { return ResolveRowLayout(state, rowIndex).Height; }
    f32 RowSpacingBefore(const State* state, i64 rowIndex) { return ResolveRowLayout(state, rowIndex).SpacingBefore; }

    f32 RowStart(const State* state, i64 rowIndex)
    {
        if (!state || rowIndex < 0 || rowIndex >= state->ItemCount) return 0;
        const f32 start = state->Indexed ? VirtualizationCore::ItemStart(state->VCore, rowIndex) : (f32)rowIndex * state->Stride;
        return start + ResolveRowLayout(state, rowIndex).BodyOffset;
    }

    void PositionRow(State* state, Element* row, i64 rowIndex)
    {
        const f32 sliceStart = RowStart(state, state->_FrameFirstVisible) - ResolveRowLayout(state, state->_FrameFirstVisible).BodyOffset;
        PositionRowAt(row, RowStart(state, rowIndex), sliceStart);
    }

    void PositionRowAt(Element* row, f32 rowStart, f32 sliceStart)
    {
        const f32 top = rowStart - sliceStart;
        row->Layout.Position = Position::Absolute;
        row->Layout.Margin.Top = row->Layout.Margin.Bottom = 0;
        row->Layout.Offset.Top = (u16)max(0.0f, min(top, (f32)UINT16_MAX - 1));
        row->VisualTransform.TranslateY = (i32)(top - (f32)row->Layout.Offset.Top);
    }

    i64 RowIndexAtViewportY(const State* state, f32 viewportY)
    {
        if (!state || state->ItemCount <= 0) return -1;

        const ScrollCore::Metrics metrics = MakeMetrics(state);
        ScrollCore::Pt pt = ScrollCore::Displayed(metrics, state->Scroll);
        pt.Off += viewportY;
        // Content positions may extend past the last legal viewport origin.
        return ScrollCore::Normalize(metrics, pt).Idx;
    }

    i64 RowIndexOffsetBy(const State* state, i64 fromRow, f32 deltaPixels)
    {
        if (!state || state->ItemCount <= 0) return -1;
        fromRow = max(0LL, min(fromRow, state->ItemCount - 1));

        const ScrollCore::Metrics metrics = MakeMetrics(state);
        const ScrollCore::Pt from = { fromRow, ResolveRowLayout(state, fromRow).BodyOffset + deltaPixels };
        return ScrollCore::Normalize(metrics, from).Idx;
    }

    Element* ScrollElement(const State* state) { return state ? state->_FrameScroll : nullptr; }

    ElementOptions SurfaceDefaults(Direction direction)
    {
        ElementOptions options = Chrome::Surface(Chrome::SurfaceRole::Panel).Overflow(Overflow::Hidden).Height(SizeFill());
        options.Layout.Direction = direction;
        return options;
    }

    static constexpr u16 c_stickyShadowFadeDesign = 24;
    static constexpr f32 kStickyShadowStrength = 0.85f;

    void ApplyHorizontalScroll(Element* element, f32 scrollX)
    {
        element->Scroll.TargetX = scrollX;
        element->Scroll.PositionX = scrollX;
        element->Scroll.Transform.TranslateX = (i32)scrollX;
    }

    f32 StickyShadowFade(f32 scrollPx)
    {
        if (scrollPx <= 0.0f) return 0.0f;
        return min(1.0f, scrollPx / (f32)Sp(c_stickyShadowFadeDesign));
    }

    void DrawStickyShadow(Rect32 rect, f32 fade, f32 angleDegrees)
    {
        if (fade <= 0.0f || rect.Right <= rect.Left || rect.Bottom <= rect.Top) return;

        Color themeShadow = Theme::Shadow(Theme::Elevation::Raised).ShadowColor;
        f32 peakAlpha = (f32)themeShadow.A * kStickyShadowStrength * fade;
        if (peakAlpha > 255.0f) peakAlpha = 255.0f;

        Color shadow = Color(themeShadow.R, themeShadow.G, themeShadow.B, (u8)peakAlpha);
        if (shadow.A == 0) return;

        Renderer::GradientStyle gradient = {};
        gradient.StartColor = shadow;
        gradient.EndColor = shadow.WithOpacity(0.0f);
        gradient.AngleDegrees = angleDegrees;
        Renderer::FillGradient(rect, gradient, 0, 0, 0, 0);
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

        // The stripe is a wash, so the backdrop a frozen cell needs is the row colour with that
        // wash composited into it — not the wash alone, which is very nearly transparent.
        if (alternatingRows && rowIndex % 2 != 0)
        {
            base = CompositeOver(base, Theme::GetColor(Theme::ColorToken::SurfaceMuted));
        }
        return base;
    }
}
