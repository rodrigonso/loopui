#include "loopui/pch.h"
#include "loopui/ui/components/composites/internal/grid_core.h"
#include "loopui/ui/components/composites/internal/list_core.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/scrollbar.h"
#include "loopui/ui/components/internal/scroll_core.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/platform/renderer/renderer.h"

#include <string.h>

namespace UI::GridCore
{
    struct ColumnLayout
    {
        f32 ContentWidth = 0.0f;
        f32 VisualWidth = 0.0f;
        f32 MinContentWidth = 0.0f;
        f32 MinVisualWidth = 0.0f;
        f32 BoundaryX = 0.0f;
        f32 FlexWeight = 0.0f;
        ColumnSizeKind SizeKind = ColumnSizeKind::Flex;
    };

    struct ColumnRecord
    {
        u32 Key = 0;
        f32 FlexWeight = 0.0f;
        f32 PixelWidth = 0.0f;
        f32 MaxContentWidth = 0.0f;
        u8 FlexSet : 1 = false;
        u8 PixelSet : 1 = false;
    };

    struct State
    {
        SArena* Arena = nullptr; // column sizes and records, made on first use
        f32* FlexWeights = nullptr;
        f32* DragStartWeights = nullptr;
        f32* PixelWidths = nullptr;
        ColumnRecord* Unkeyed = nullptr;
        u32 FlexWeightsCapacity = 0;

        ColumnRecord* Keyed = nullptr;
        u32 KeyedCount = 0;
        u32 KeyedCapacity = 0;
        u32 LastColumnCount = 0;

        f32 LastOuterWidth = 0.0f;

        ListCore::State* List = nullptr;
        f32 ScrollX = 0.0f;
        f32 ViewportWidth = 0.0f;
        f32 ContentWidth = 0.0f;

        ColumnLayout* _FrameColumns = nullptr;
        ColumnRecord** _FrameRecords = nullptr;
        f32* _FrameMaxContentWidth = nullptr;
        u32 _FrameColumnCount = 0;
        f32 _FrameCellPadH = 0.0f;
        u8 _FrameFixedColumns : 1 = false;
        u32 _FrameFrozenCount = 0;
        f32 _FrameFrozenWidth = 0.0f;
        Color _FrameHeaderBackground = {};
        Color _FrameRowBackground = {};
        Params _FrameParams = {};

        i32 _FrameSortClickedColumn = -1;
        SortDirection _FrameSortClickedDirection = SortDirection::None;
        i32 _FrameReorderFrom = -1;
        i32 _FrameReorderTo = -1;
        u8 _FrameSortChanged : 1 = false;
        u8 _FrameHeaderRightClicked : 1 = false;
        u8 _FrameColumnsReordered : 1 = false;
        u8 _FrameHeaderBuilt : 1 = false;
        i32 _FrameHeaderColumn = -1;
        ElementID* _FrameResizeHandles = nullptr;
        f32* _FrameColumnShift = nullptr;
        ReorderCore::Model _FrameReorderModel = {};

        ReorderCore::State ColumnDrag = {};
        ElementID ColumnDragElemID = {};
        i32 ResizeDragCol = -1;
        f32 ResizeLeftStartWeight = 0.0f;
        f32 ResizeLeftStartVisualPx = 0.0f;
        f32 ResizeRightTotalStartVisualPx = 0.0f;
        f32 ResizeRightTotalStartWeight = 0.0f;
        f32 ResizeTotalGrowPx = 0.0f;
        f32 ResizeTotalWeight = 0.0f;
        f32 ResizeStartPixelWidthPx = 0.0f;
        i32 ResizeDragStartMouseX = 0;
    };

    namespace
    {
        void DestroyState(State* state) { SArena_Release(state->Arena); }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::GridCore::State");
    }

    static constexpr u16 c_resizeHandleDesign = 6;
    static constexpr u16 c_defaultMinColumnWidthDesign = 30;
    static constexpr f32 c_minFlexWeight = 0.01f;
    static constexpr f32 c_gridWidthPerFlexWeight = 100.0f;

    static void RenderHeaderColumnDividers(Element* element);

    State* MakeState() { return g_statePool.Alloc(); }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    static SArena* ColumnArena(State* state)
    {
        if (!state->Arena) state->Arena = SArena_Create({ .Name = "grid columns" });
        return state->Arena;
    }

    static f32 DesignToPx(f32 designPixels) { return (f32)Theme::FontSize() * designPixels / DesignFontSize; }

    static f32 PxToDesign(f32 pixels)
    {
        f32 fontSize = (f32)Theme::FontSize();
        return fontSize > 0.0f ? pixels * DesignFontSize / fontSize : pixels;
    }

    static f32 DefaultGridWidthDesign(const Column& col)
    {
        if (col.GridWidth > 0) return (f32)col.GridWidth;
        if (col.PixelWidth > 0) return (f32)col.PixelWidth;
        return max(col.FlexWeight, 0.1f) * c_gridWidthPerFlexWeight;
    }

    static u16 MinColumnWidthPx(const Column& col) { return col.MinWidth > 0 ? Sp(col.MinWidth) : Sp(c_defaultMinColumnWidthDesign); }

    static u16 FlexGrowWeight(f32 flexWeight) { return (u16)max(1.0f, flexWeight * 1000.0f); }

    static void ApplyColumnLayout(ElementOptions& opts, const ColumnLayout& layout)
    {
        if (layout.SizeKind == ColumnSizeKind::Flex)
        {
            opts.Layout.Width = SizePixels((u16)layout.MinVisualWidth);
            opts.Layout.FlexGrow = FlexGrowWeight(layout.FlexWeight);
            opts.Layout.FlexShrink = 0;
            opts.Layout.MinWidth = SizePixels((u16)layout.MinVisualWidth);
        }
        else
        {
            opts.Layout.Width = SizePixels((u16)layout.VisualWidth);
            opts.Layout.FlexGrow = 0;
            opts.Layout.FlexShrink = 0;
            opts.Layout.MinWidth = SizePixels((u16)layout.MinVisualWidth);
        }
    }

    u16 RowWidthPixels(const State* state)
    {
        f32 width = max(state->ContentWidth, state->ViewportWidth);
        return (u16)max(0.0f, min(width, 65535.0f));
    }

    static u32 VisibleColumnCount(const Params& params)
    {
        u32 visible = 0;
        for (u32 i = 0; i < params.ColumnCount; i++)
        {
            if (!params.Columns[i].Hidden) visible++;
        }
        return visible;
    }

    static i32 NextVisibleColumn(const Params& params, u32 afterCol)
    {
        for (u32 i = afterCol + 1; i < params.ColumnCount; i++)
        {
            if (!params.Columns[i].Hidden) return (i32)i;
        }
        return -1;
    }

    static bool IsFrozenColumn(const State* state, i32 col) { return col >= 0 && (u32)col < state->_FrameFrozenCount; }

    static u16 FrozenCellOffsetX(const State* state, i32 col)
    {
        f32 naturalX = (col > 0) ? state->_FrameColumns[col - 1].BoundaryX : 0.0f;
        return (u16)max(0.0f, min(state->ScrollX + naturalX, 65535.0f));
    }

    static void ResolveFrozenColumns(State* state, const Params& params)
    {
        state->_FrameFrozenCount = 0;
        state->_FrameFrozenWidth = 0.0f;
        if (!state->_FrameFixedColumns || params.FrozenColumnCount == 0 || params.ColumnCount == 0) return;

        u32 count = min(params.FrozenColumnCount, params.ColumnCount - 1);
        while (count > 0)
        {
            f32 width = state->_FrameColumns[count - 1].BoundaryX;
            if (state->ViewportWidth <= 0.0f || width < state->ViewportWidth)
            {
                state->_FrameFrozenCount = count;
                state->_FrameFrozenWidth = width;
                return;
            }
            count--;
        }
    }

    static void EmitFrozenSpacer(State* state)
    {
        if (state->_FrameFrozenCount == 0) return;
        MakeElement(S("__frozen_spacer"), ElementOptions{}.Width(SizePixels((u16)state->_FrameFrozenWidth)).Height(SizePixels(0)));
    }

    static void ApplyFrozenCellLayout(ElementOptions& opts, const State* state, i32 col, Color opaqueBase)
    {
        if (!IsFrozenColumn(state, col)) return;

        opts.Layout.Position = Position::Absolute;
        opts.Layout.Inset = Inset(0, InsetAuto, InsetAuto, FrozenCellOffsetX(state, col));
        opts.Layout.Height = SizeFill();
        opts.Style.Layer = Layer::Raised;
        opts.Style.BackgroundColor = ListCore::CompositeOver(opaqueBase, opts.Style.BackgroundColor.Or(Color{}));
    }

    static void ApplyCellColumnLayout(ElementOptions& opts, const State* state, i32 col, Color opaqueBase)
    {
        if (col >= 0 && col < (i32)state->_FrameColumnCount && !state->_FrameParams.Columns[col].Hidden)
        {
            ApplyColumnLayout(opts, state->_FrameColumns[col]);
            ApplyFrozenCellLayout(opts, state, col, opaqueBase);
        }
        else
        {
            opts.Layout.Width = SizePixels(0);
            opts.Layout.MinWidth = SizePixels(0);
            opts.Layout.FlexGrow = 0;
            opts.Layout.FlexShrink = 0;
            opts.Layout.Padding = Padding(0);
            opts.Layout.Overflow = Overflow::Hidden;
            opts.Behavior.MouseClickable = false;
            opts.Behavior.Hoverable = false;
        }
    }

    static void TrackCellContentWidth(State* state, const Element* cell, i32 col)
    {
        if (col < 0 || col >= (i32)state->_FrameColumnCount || !state->_FrameMaxContentWidth) return;
        if (state->_FrameParams.Columns[col].Hidden) return;
        f32 contentW = (f32)cell->Geometry.MaxContentSize.Width;
        if (contentW > state->_FrameMaxContentWidth[col]) state->_FrameMaxContentWidth[col] = contentW;
    }

    static ColumnRecord* KeyedRecord(State* state, SArena* permanentArena, u32 key)
    {
        for (u32 i = 0; i < state->KeyedCount; i++)
        {
            if (state->Keyed[i].Key == key) return &state->Keyed[i];
        }

        if (state->KeyedCount == state->KeyedCapacity)
        {
            u32 newCap = max(state->KeyedCapacity * 2, (u32)16);
            auto* grown = SArena_PushArrayRaw<ColumnRecord>(permanentArena, newCap);
            for (u32 i = 0; i < newCap; i++) grown[i] = i < state->KeyedCount ? state->Keyed[i] : ColumnRecord{};
            state->Keyed = grown;
            state->KeyedCapacity = newCap;
        }

        ColumnRecord* record = &state->Keyed[state->KeyedCount++];
        record->Key = key;
        return record;
    }

    static void StoreFlexWeights(State* state, u32 count)
    {
        for (u32 i = 0; i < count; i++)
        {
            state->_FrameRecords[i]->FlexWeight = state->FlexWeights[i];
            state->_FrameRecords[i]->FlexSet = true;
        }
    }

    static void StorePixelWidths(State* state, u32 count)
    {
        for (u32 i = 0; i < count; i++)
        {
            state->_FrameRecords[i]->PixelWidth = state->PixelWidths[i];
            state->_FrameRecords[i]->PixelSet = true;
        }
    }
    static SortDirection NextSortDirection(i32 clickedCol, i32 currentCol, SortDirection currentDir)
    {
        if (clickedCol != currentCol) return SortDirection::Ascending;

        switch (currentDir)
        {
        case SortDirection::None:
            return SortDirection::Ascending;
        case SortDirection::Ascending:
            return SortDirection::Descending;
        case SortDirection::Descending:
            return SortDirection::None;
        }

        return SortDirection::Ascending;
    }

    static void EnsureFlexWeights(State* state, SArena* permanentArena, u32 columnCount)
    {
        if (columnCount <= state->FlexWeightsCapacity) return;
        u32 newCap = max(columnCount, (u32)16);
        f32* newWeights = SArena_PushArrayRaw<f32>(permanentArena, newCap);
        f32* newSnap = SArena_PushArrayRaw<f32>(permanentArena, newCap);
        f32* newPixelWidths = SArena_PushArrayRaw<f32>(permanentArena, newCap);
        auto* newUnkeyed = SArena_PushArrayRaw<ColumnRecord>(permanentArena, newCap);
        for (u32 i = 0; i < newCap; i++)
        {
            const bool kept = i < state->FlexWeightsCapacity;
            newWeights[i] = kept ? state->FlexWeights[i] : 0.0f;
            newSnap[i] = kept ? state->DragStartWeights[i] : 0.0f;
            newPixelWidths[i] = kept ? state->PixelWidths[i] : 0.0f;
            newUnkeyed[i] = kept ? state->Unkeyed[i] : ColumnRecord{};
        }
        state->FlexWeights = newWeights;
        state->DragStartWeights = newSnap;
        state->PixelWidths = newPixelWidths;
        state->Unkeyed = newUnkeyed;
        state->FlexWeightsCapacity = newCap;
    }

    static void PopulateColumnSizes(State* state, SArena* permanentArena, const Params& params)
    {
        u32 count = params.ColumnCount;
        if (count != state->LastColumnCount)
        {
            for (u32 i = 0; i < state->FlexWeightsCapacity; i++) state->Unkeyed[i] = {};
            state->LastColumnCount = count;
        }

        for (u32 i = 0; i < count; i++)
        {
            if (params.Columns[i].ColumnKey) KeyedRecord(state, permanentArena, params.Columns[i].ColumnKey);
        }

        for (u32 i = 0; i < count; i++)
        {
            const Column& col = params.Columns[i];
            ColumnRecord* record = col.ColumnKey ? KeyedRecord(state, permanentArena, col.ColumnKey) : &state->Unkeyed[i];
            state->_FrameRecords[i] = record;
            state->FlexWeights[i] = record->FlexSet ? record->FlexWeight : col.FlexWeight;
            state->PixelWidths[i] = record->PixelSet ? record->PixelWidth : DefaultGridWidthDesign(col);
        }
    }

    static void UpdateActiveResizeDrag(State* state, const Params& params, f32 cellPadH)
    {
        i32 col = state->ResizeDragCol;
        if (col < 0) return;

        if (state->_FrameFixedColumns)
        {
            if (!GetDragState().DragID.IsValid() || col >= (i32)params.ColumnCount || params.Columns[col].Hidden
                || params.Columns[col].SizeKind != ColumnSizeKind::Flex)
            {
                state->ResizeDragCol = -1;
                return;
            }

            i32 dx = GetMousePosition().X - state->ResizeDragStartMouseX;
            f32 newWidthPx = max((f32)MinColumnWidthPx(params.Columns[col]), state->ResizeStartPixelWidthPx + (f32)dx);
            state->PixelWidths[col] = PxToDesign(newWidthPx);
            StorePixelWidths(state, params.ColumnCount);
            return;
        }

        if (!GetDragState().DragID.IsValid() || col >= (i32)params.ColumnCount || params.Columns[col].Hidden
            || NextVisibleColumn(params, (u32)col) < 0 || params.Columns[col].SizeKind != ColumnSizeKind::Flex)
        {
            state->ResizeDragCol = -1;
            return;
        }

        f32 totalVisualPx = state->ResizeLeftStartVisualPx + state->ResizeRightTotalStartVisualPx;
        if (totalVisualPx <= 0.0f || state->ResizeRightTotalStartWeight <= 0.0f || state->ResizeTotalGrowPx <= 0.0f) return;

        i32 dx = GetMousePosition().X - state->ResizeDragStartMouseX;
        f32 newLeftVisual = state->ResizeLeftStartVisualPx + (f32)dx;

        u16 minLeft = MinColumnWidthPx(params.Columns[col]);
        f32 minLeftVisual = (f32)minLeft + cellPadH;
        f32 minRightTotal = 0.0f;
        for (u32 r = (u32)col + 1; r < params.ColumnCount; r++)
        {
            if (!params.Columns[r].Hidden && params.Columns[r].SizeKind == ColumnSizeKind::Flex)
            {
                minRightTotal += (f32)MinColumnWidthPx(params.Columns[r]) + cellPadH;
            }
        }
        newLeftVisual = max(minLeftVisual, min(newLeftVisual, totalVisualPx - minRightTotal));

        f32 leftWeight = state->ResizeTotalWeight * (newLeftVisual - minLeftVisual) / state->ResizeTotalGrowPx;
        state->FlexWeights[col] = max(c_minFlexWeight, leftWeight);

        f32 rightScale = (state->ResizeRightTotalStartWeight - (leftWeight - state->ResizeLeftStartWeight)) / state->ResizeRightTotalStartWeight;
        for (u32 r = (u32)col + 1; r < params.ColumnCount; r++)
        {
            if (!params.Columns[r].Hidden && params.Columns[r].SizeKind == ColumnSizeKind::Flex)
            {
                state->FlexWeights[r] = max(c_minFlexWeight, state->DragStartWeights[r] * rightScale);
            }
        }

        StoreFlexWeights(state, params.ColumnCount);
    }

    static void ResolveColumnWidths(State* state, const Params& params, f32 availableContentWidth, f32 cellPadH)
    {
        u32 count = params.ColumnCount;
        bool fixedColumns = state->_FrameFixedColumns;

        f32 fixedTotal = 0.0f;
        f32 flexMinTotal = 0.0f;
        u32 totalGrowWeight = 0;
        for (u32 i = 0; i < count; i++)
        {
            const Column& col = params.Columns[i];
            ColumnLayout& layout = state->_FrameColumns[i];
            layout.SizeKind = col.SizeKind;
            layout.FlexWeight = state->FlexWeights[i];

            if (col.Hidden)
            {
                layout.SizeKind = ColumnSizeKind::Pixels;
                layout.ContentWidth = 0.0f;
                layout.MinContentWidth = 0.0f;
                continue;
            }

            if (fixedColumns && col.SizeKind == ColumnSizeKind::Flex)
            {
                layout.SizeKind = ColumnSizeKind::Pixels;
                layout.ContentWidth = floorf(max(DesignToPx(state->PixelWidths[i]), (f32)MinColumnWidthPx(col)));
                layout.MinContentWidth = layout.ContentWidth;
                fixedTotal += layout.ContentWidth;
            }
            else if (col.SizeKind == ColumnSizeKind::Pixels)
            {
                layout.ContentWidth = floorf((f32)Sp(col.PixelWidth));
                layout.MinContentWidth = layout.ContentWidth;
                fixedTotal += layout.ContentWidth;
            }
            else if (col.SizeKind == ColumnSizeKind::Fit)
            {
                f32 contentW = state->_FrameRecords[i]->MaxContentWidth;
                u16 minW = col.MinWidth > 0 ? Sp(col.MinWidth) : 0;
                layout.ContentWidth = floorf(max(contentW, (f32)minW));
                layout.MinContentWidth = (f32)minW;
                fixedTotal += layout.ContentWidth;
            }
            else
            {
                layout.MinContentWidth = (f32)MinColumnWidthPx(col);
                totalGrowWeight += FlexGrowWeight(state->FlexWeights[i]);
                flexMinTotal += layout.MinContentWidth;
            }
        }

        f32 flexSpace = max(0.0f, availableContentWidth - fixedTotal);
        f32 flexExtra = max(0.0f, flexSpace - flexMinTotal);

        u32 freeSpace = (u32)max(0.0f, floorf(flexExtra));
        u64 growAccum = 0;
        for (u32 i = 0; i < count; i++)
        {
            if (fixedColumns || params.Columns[i].Hidden || params.Columns[i].SizeKind != ColumnSizeKind::Flex) continue;

            ColumnLayout& layout = state->_FrameColumns[i];
            u32 growAmt = 0;
            if (freeSpace > 0 && totalGrowWeight > 0)
            {
                growAccum += (u64)freeSpace * FlexGrowWeight(layout.FlexWeight);
                growAmt = (u32)(growAccum / totalGrowWeight);
                growAccum -= (u64)growAmt * totalGrowWeight;
            }
            layout.ContentWidth = layout.MinContentWidth + (f32)growAmt;
        }

        f32 boundaryX = 0.0f;
        for (u32 i = 0; i < count; i++)
        {
            ColumnLayout& layout = state->_FrameColumns[i];
            if (params.Columns[i].Hidden)
            {
                layout.VisualWidth = 0.0f;
                layout.MinVisualWidth = 0.0f;
                layout.BoundaryX = boundaryX;
                continue;
            }
            layout.VisualWidth = layout.ContentWidth + cellPadH;
            layout.MinVisualWidth = layout.MinContentWidth + cellPadH;
            boundaryX += layout.VisualWidth;
            layout.BoundaryX = boundaryX;
        }

        state->ContentWidth = boundaryX;
    }

    static void UpdateColumnReorder(State* state, SArena* frameArena, const Params& params)
    {
        state->_FrameReorderModel = {};
        state->_FrameColumnShift = nullptr;
        state->_FrameColumnsReordered = false;
        state->_FrameReorderFrom = -1;
        state->_FrameReorderTo = -1;

        if (!params.AllowColumnReorder || params.ColumnCount < 2 || state->ResizeDragCol >= 0)
        {
            ReorderCore::Cancel(&state->ColumnDrag);
            state->ColumnDragElemID = {};
            return;
        }

        auto* items = SArena_PushArray<ReorderCore::Item>(frameArena, params.ColumnCount);
        const u32 frozenCount = min(params.FrozenColumnCount, params.ColumnCount);
        const auto isFrozen = [&](i32 col) { return col >= 0 && (u32)col < frozenCount; };
        const i32 sourceCol = state->ColumnDrag.SourceKey > 0 ? (i32)state->ColumnDrag.SourceKey - 1 : -1;
        const bool hasSource = state->ColumnDrag.Active() && sourceCol >= 0 && (u32)sourceCol < params.ColumnCount;
        const bool sourceFrozen = hasSource && isFrozen(sourceCol);
        for (u32 i = 0; i < params.ColumnCount; i++)
        {
            const bool hidden = params.Columns[i].Hidden;
            const f32 width = state->_FrameColumns[i].VisualWidth;
            const f32 start = state->_FrameColumns[i].BoundaryX - width;
            items[i] = {
                .Key = (u64)i + 1,
                .Start = start,
                .Extent = width,
                .Reorderable = !hidden,
                .DropTarget = !hidden && (!hasSource || isFrozen((i32)i) == sourceFrozen),
            };
        }
        state->_FrameReorderModel = { items, (i64)params.ColumnCount };
        ReorderCore::Sync(&state->ColumnDrag, state->_FrameReorderModel, true);

        if (state->ColumnDrag.Active())
        {
            const DragState drag = GetDragState(state->ColumnDragElemID);
            const bool stillDragging = drag.DragID.IsValid() && drag.DragID == state->ColumnDragElemID;
            ReorderCore::Input input = {};
            input.Pointer = (f32)GetMousePosition().X;
            input.Enabled = true;
            input.AllowDrop = true;
            input.Released = !stillDragging;
            input.Cancel = drag.Cancelled;
            const ReorderCore::Result res = ReorderCore::Update(&state->ColumnDrag, state->_FrameReorderModel, input);
            if (res.Reorder.Valid)
            {
                const i32 from = (i32)res.Reorder.SourceKey - 1;
                const i32 anchor = (i32)res.Reorder.AnchorKey - 1;
                const i32 insertion = anchor + (res.Reorder.After ? 1 : 0);
                const i32 to = insertion > from ? insertion - 1 : insertion;
                if (from >= 0 && to >= 0 && (u32)from < params.ColumnCount && (u32)to < params.ColumnCount && from != to
                    && isFrozen(from) == isFrozen(to))
                {
                    state->_FrameColumnsReordered = true;
                    state->_FrameReorderFrom = from;
                    state->_FrameReorderTo = to;
                }
                ReorderCore::Cancel(&state->ColumnDrag);
            }
            if (!state->ColumnDrag.Active()) state->ColumnDragElemID = {};
        }

        if (state->ColumnDrag.Arranged())
        {
            state->_FrameColumnShift = SArena_PushArray<f32>(frameArena, params.ColumnCount);
            ReorderCore::Displacements(state->ColumnDrag, state->_FrameReorderModel, state->_FrameColumnShift);
        }
    }

    void BeginFrame(State* state, ListCore::State* list, const Params& params, f32 outerWidth)
    {
        SArena* frameArena = GetArena();
        SArena* permArena = ColumnArena(state);
        EnsureFlexWeights(state, permArena, params.ColumnCount);

        if (outerWidth <= 0.0f) outerWidth = state->LastOuterWidth;
        state->LastOuterWidth = outerWidth;

        Padding pad = CollectionItemPadding();
        f32 cellPadH = (f32)pad.Left + (f32)pad.Right;
        f32 totalCellPadding = cellPadH * (f32)VisibleColumnCount(params);
        f32 availableWidth = max(0.0f, outerWidth - totalCellPadding);

        Params frameParams = params;
        if (params.ColumnCount > 0)
        {
            frameParams.Columns = SArena_PushCopy<Column>(frameArena, params.Columns, params.ColumnCount);
        }

        state->_FrameParams = frameParams;
        state->_FrameFixedColumns = (params.ColumnLayout == LayoutMode::Fixed);
        state->_FrameCellPadH = cellPadH;
        state->_FrameColumnCount = params.ColumnCount;
        state->_FrameColumns = params.ColumnCount > 0 ? SArena_PushArrayRaw<ColumnLayout>(frameArena, params.ColumnCount) : nullptr;
        state->_FrameRecords = params.ColumnCount > 0 ? SArena_PushArrayRaw<ColumnRecord*>(frameArena, params.ColumnCount) : nullptr;

        PopulateColumnSizes(state, permArena, frameParams);
        UpdateActiveResizeDrag(state, frameParams, cellPadH);
        if (params.ColumnCount > 0) ResolveColumnWidths(state, frameParams, availableWidth, cellPadH);
        else state->ContentWidth = 0.0f;
        ResolveFrozenColumns(state, frameParams);
        UpdateColumnReorder(state, frameArena, frameParams);

        state->_FrameMaxContentWidth = params.ColumnCount > 0 ? SArena_PushArray<f32>(frameArena, params.ColumnCount) : nullptr;
        state->_FrameResizeHandles = params.ColumnCount > 0 ? SArena_PushArray<ElementID>(frameArena, params.ColumnCount) : nullptr;

        state->_FrameHeaderColumn = -1;
        state->_FrameSortChanged = false;
        state->_FrameSortClickedColumn = -1;
        state->_FrameSortClickedDirection = SortDirection::None;
        state->_FrameHeaderRightClicked = false;
        state->_FrameHeaderBuilt = false;
        state->List = list;
        state->ScrollX = ListCore::SettleHorizontal(list, FixedColumns(state) ? state->ContentWidth : 0.0f);
    }

    void SkipFrame(State* state)
    {
        state->_FrameColumns = nullptr;
        state->_FrameRecords = nullptr;
        state->_FrameMaxContentWidth = nullptr;
        state->_FrameResizeHandles = nullptr;
        state->_FrameColumnShift = nullptr;
        state->_FrameReorderModel = {};
        state->_FrameColumnCount = 0;
        state->_FrameFixedColumns = false;
        state->_FrameFrozenCount = 0;
        state->_FrameFrozenWidth = 0.0f;
        state->_FrameParams = {};
        state->_FrameHeaderColumn = -1;
        state->_FrameSortChanged = false;
        state->_FrameSortClickedColumn = -1;
        state->_FrameSortClickedDirection = SortDirection::None;
        state->_FrameHeaderRightClicked = false;
        state->_FrameColumnsReordered = false;
        state->_FrameReorderFrom = -1;
        state->_FrameReorderTo = -1;
        ReorderCore::Cancel(&state->ColumnDrag);
        state->ColumnDragElemID = {};
        state->_FrameHeaderBuilt = false;
        state->ContentWidth = 0.0f;
    }

    void EndFrame(State* state)
    {
        if (!state->_FrameMaxContentWidth) return;
        for (u32 i = 0; i < state->_FrameColumnCount; i++)
        {
            ColumnRecord* record = state->_FrameRecords[i];
            record->MaxContentWidth = max(record->MaxContentWidth, state->_FrameMaxContentWidth[i]);
        }
    }

    static void EmitResizeHandles(State* state)
    {
        auto& params = state->_FrameParams;
        if (params.ColumnCount == 0) return;
        bool fixedColumns = state->_FrameFixedColumns;

        u32 handleCount = fixedColumns ? params.ColumnCount : params.ColumnCount - 1;
        for (u32 col = 0; col < handleCount; col++)
        {
            const Column& colDef = params.Columns[col];
            if (colDef.Hidden) continue;
            const i32 nextVis = fixedColumns ? -1 : NextVisibleColumn(params, col);
            bool canResize = colDef.Resizable && colDef.SizeKind == ColumnSizeKind::Flex
                             && (fixedColumns || (nextVis >= 0 && params.Columns[nextVis].SizeKind == ColumnSizeKind::Flex));
            if (!canResize) continue;

            u16 handleW = Sp(c_resizeHandleDesign);
            f32 boundaryX = state->_FrameColumns[col].BoundaryX;
            if (IsFrozenColumn(state, (i32)col)) boundaryX += state->ScrollX;
            u16 handleOffset = (u16)max(0.0f, boundaryX - (f32)handleW / 2.0f);

            Element& handle = MakeElement(KeyedID(S("__col_resize"), col), ElementOptions{}
                                                        .Width(SizePixels(handleW))
                                                        .Height(SizeFill())
                                                        .Position(Position::Absolute)
                                                        .Inset(Inset(0, InsetAuto, InsetAuto, handleOffset))
                                                        .Clickable()
                                                        .Draggable()
                                                        .Hoverable()
                                                        .SuppressInteractionOverlays()
                                                        .TouchAction(TouchAction::None)
                                                        .SetCursor(Cursor::SizeWE)
                                                        .Layer(Layer::Overlay));

            ElementResult handleResult = ResultFromElement(&handle);
            if (state->_FrameResizeHandles) state->_FrameResizeHandles[col] = handle.ID;

            if (handleResult.DragStarted() && !GetDragState(handle.ID).Cancelled)
            {
                state->ResizeDragCol = (i32)col;
                state->ResizeDragStartMouseX = GetDragState(handle.ID).PressPosition.X;

                if (fixedColumns)
                {
                    state->ResizeStartPixelWidthPx = state->_FrameColumns[col].ContentWidth;
                }
                else
                {
                    state->ResizeLeftStartWeight = state->FlexWeights[col];
                    state->ResizeLeftStartVisualPx = state->_FrameColumns[col].VisualWidth;
                    state->ResizeRightTotalStartVisualPx = 0.0f;
                    state->ResizeRightTotalStartWeight = 0.0f;
                    state->ResizeTotalGrowPx = 0.0f;
                    state->ResizeTotalWeight = 0.0f;
                    for (u32 r = 0; r < params.ColumnCount; r++)
                    {
                        if (params.Columns[r].Hidden || params.Columns[r].SizeKind != ColumnSizeKind::Flex) continue;
                        state->ResizeTotalGrowPx += state->_FrameColumns[r].ContentWidth - state->_FrameColumns[r].MinContentWidth;
                        state->ResizeTotalWeight += state->FlexWeights[r];
                        if (r <= col) continue;
                        state->ResizeRightTotalStartVisualPx += state->_FrameColumns[r].VisualWidth;
                        state->ResizeRightTotalStartWeight += state->FlexWeights[r];
                    }

                    memcpy(state->DragStartWeights, state->FlexWeights, sizeof(f32) * params.ColumnCount);
                }
            }

            if (!handleResult.MouseDoubleClicked(::Input::PointerButton::Left)) continue;

            f32 targetContentPx = state->_FrameRecords[col]->MaxContentWidth;
            if (targetContentPx <= 0.0f) continue;
            targetContentPx = max(targetContentPx, (f32)MinColumnWidthPx(params.Columns[col]));

            if (fixedColumns)
            {
                state->PixelWidths[col] = PxToDesign(targetContentPx);
                StorePixelWidths(state, params.ColumnCount);
                UI::RequestNextFrame(UI::FrameReason::Layout);
                continue;
            }

            f32 totalGrowPx = 0.0f;
            f32 totalFlexWeight = 0.0f;
            for (u32 r = 0; r < params.ColumnCount; r++)
            {
                if (!params.Columns[r].Hidden && params.Columns[r].SizeKind == ColumnSizeKind::Flex)
                {
                    totalGrowPx += state->_FrameColumns[r].ContentWidth - state->_FrameColumns[r].MinContentWidth;
                    totalFlexWeight += state->FlexWeights[r];
                }
            }
            if (totalGrowPx <= 0.0f || totalFlexWeight <= 0.0f) continue;

            f32 targetWeight = ((targetContentPx - state->_FrameColumns[col].MinContentWidth) / totalGrowPx) * totalFlexWeight;
            f32 oldWeight = state->FlexWeights[col];
            f32 weightDelta = targetWeight - oldWeight;

            state->FlexWeights[col] = max(c_minFlexWeight, targetWeight);

            f32 otherFlexWeight = totalFlexWeight - oldWeight;
            if (otherFlexWeight > 0.0f)
            {
                for (u32 r = 0; r < params.ColumnCount; r++)
                {
                    if (r == col || params.Columns[r].Hidden || params.Columns[r].SizeKind != ColumnSizeKind::Flex) continue;
                    f32 share = state->FlexWeights[r] / otherFlexWeight;
                    state->FlexWeights[r] = max(c_minFlexWeight, state->FlexWeights[r] - weightDelta * share);
                }
            }

            StoreFlexWeights(state, params.ColumnCount);
        }
    }

    static void EmitHeaderDividerOverlay(State* state)
    {
        if (!state->_FrameColumns || state->_FrameColumnCount == 0) return;
        auto& params = state->_FrameParams;
        bool hasDividers = params.ColumnDividerThickness > 0.0f && (state->_FrameFixedColumns || state->_FrameColumnCount > 1);
        if (!hasDividers && state->_FrameFrozenCount == 0) return;

        Element& overlay = MakeElement<OverlayResult>(S("__col_hdr_coldiv"), ElementOptions{}
                                               .Width(SizeFill())
                                               .Height(SizeFill())
                                               .Position(Position::Absolute)
                                               .Inset(Inset(0, InsetAuto, InsetAuto, 0))
                                               .RenderBackground(RenderHeaderColumnDividers)
                                               .Layer(Layer::Overlay));
        overlay.DataAs<OverlayResult>().Grid = state;
    }

    void EmitDefaultHeader(State* state)
    {
        SArena* frameArena = GetArena();
        auto& params = state->_FrameParams;

        BeginHeader(state);
        {
            for (u32 col = 0; col < params.ColumnCount; col++)
            {
                const Column& colDef = params.Columns[col];
                if (colDef.Hidden) continue;
                bool isSorted = (params.SortColumnIndex == (i32)col && params.SortDirection != SortDirection::None);

                BeginHeaderCell(state, col, colDef.HeaderCellOptions);
                {
                    if (colDef.Header)
                    {
                        u32 headerLen = (u32)SStr_Length(colDef.Header);
                        SString headerStr = SString_Make(frameArena, headerLen + 1, colDef.Header, headerLen);

                        TextOptions textOpts = {};
                        textOpts.Layout.Width = SizeFill();
                        textOpts.Layout.FlexGrow = 1;
                        textOpts.Text.FontColor = Theme::GetColor(Theme::ColorToken::TextSecondary);
                        textOpts.Text.Alignment = colDef.Alignment;
                        textOpts.Text.Overflow = Renderer::TextOverflow::Ellipsis;

                        Text(S("__label"), headerStr, TextOptions(textOpts).TextWrap(textOpts.Text.Wrapping.Or(TextWrap::NoWrap)));
                    }

                    if (isSorted)
                    {
                        IconId sortIcon = (params.SortDirection == SortDirection::Ascending) ? IconId::ChevronUp : IconId::ChevronDown;
                        Icon(S("__sort"), sortIcon,
                            IconOptions{}.FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary)).FontSize(Em(Theme::Type::Caption)));
                    }
                }
                EndHeaderCell(state);
            }
        }
        EndHeader(state);
    }

    Element& BeginHeader(State* state)
    {
        auto& params = state->_FrameParams;
        bool fixedColumns = state->_FrameFixedColumns;

        ElementOptions headerDefaults = {};
        headerDefaults.Layout.Width = SizeFill();
        headerDefaults.Layout.Height = SizeFit();
        headerDefaults.Layout.Direction = FlexDirection::Row;
        headerDefaults.Style.BackgroundColor = Theme::GetColor(Theme::ColorToken::Background);
        headerDefaults.Layout.Border = Border(0, 0, c_controlBorderWidth, 0);
        headerDefaults.Style.BorderColor = Chrome::DividerColor();

        ElementOptions headerOpts = MergeElementOptions(params.HeaderOptions, headerDefaults);
        headerOpts.Layout.Width = SizeFill();
        headerOpts.Layout.Height = SizeFit();
        headerOpts.Layout.Direction = FlexDirection::Row;

        if (fixedColumns)
        {
            headerOpts.Layout.Overflow = Overflow::Scroll;
        }

        Element& header = MakeElement(S("__col_header"), headerOpts);
        BeginParent(&header);
        state->_FrameHeaderBackground = ListCore::CompositeOver(
            params.OpaqueBaseColor.A ? params.OpaqueBaseColor : Theme::GetColor(Theme::ColorToken::Background), header.Style.BackgroundColor);

        if (fixedColumns)
        {
            ListCore::ApplyHorizontalScroll(&header, state->ScrollX);

            Element& headerRow = MakeElement(S("__col_header_row"),
                ElementOptions{}.Width(SizePixels(RowWidthPixels(state))).Height(SizeFit()).Row());
            BeginParent(&headerRow);

            EmitFrozenSpacer(state);
        }

        state->_FrameHeaderColumn = -1;
        state->_FrameHeaderBuilt = true;
        return header;
    }

    ElementResult EndHeader(State* state)
    {
        EmitResizeHandles(state);
        EmitHeaderDividerOverlay(state);

        if (state->_FrameFixedColumns)
        {
            EndParent();
        }
        Element* header = GetCurrentParent();
        EndParent();
        ElementResult result = ResultFromElement(header);
        if (result.MouseClicked(::Input::PointerButton::Right))
        {
            state->_FrameHeaderRightClicked = true;
        }

        if (state->_FrameFixedColumns)
        {
            const f32 maxX = ListCore::MaxScroll(state->List, FlexDirection::Row);
            const f32 maxY = ListCore::MaxScroll(state->List, FlexDirection::Column);
            ScrollAxes axes = ScrollAxes::Vertical;
            if (maxX > 0.0f) axes = axes | ScrollAxes::Horizontal;
            ConsumeScrollEvents(header->ID, axes, [&](const Event& evt, WheelDelta delta)
            {
                const bool animate = !evt.IsPreciseScroll();
                const bool byRows = !evt.IsPreciseScroll();
                ListCore::ScrollBy(state->List, FlexDirection::Row, delta.X, animate);
                ListCore::ScrollBy(state->List, FlexDirection::Column, delta.Y, animate, byRows);
            });
            const f32 scrollX = ListCore::ScrollPixels(state->List, FlexDirection::Row);
            const f32 scrollY = ListCore::ScrollPixels(state->List, FlexDirection::Column);
            ReportScrollEnds(header, scrollY <= 0.0f, scrollY >= maxY - 0.5f, scrollX <= 0.0f, scrollX >= maxX - 0.5f);
        }

        return result;
    }

    Element& BeginHeaderCell(State* state, u32 col, const ElementOptions& options)
    {
        auto& params = state->_FrameParams;
        ComponentSize specSize = EffectiveComponentSize(params.ComponentSize);

        ElementOptions cellDefaults = {};
        cellDefaults.Layout.Height = SizePixels((u16)ComputeControlHeight(specSize));
        cellDefaults.Layout.Padding = CollectionItemPadding();
        cellDefaults.Layout.Direction = FlexDirection::Row;
        cellDefaults.Layout.AlignItems = AlignItems::Center;
        cellDefaults.Layout.ColumnGap = ComponentGap(specSize);
        cellDefaults.Layout.Overflow = Overflow::Hidden;
        cellDefaults.Style.BorderRadius = BorderRadius(0);
        cellDefaults.Text.FontColor = Theme::GetColor(Theme::ColorToken::TextSecondary);
        cellDefaults.Text.FontSize = (u16)Theme::FontSize();
        cellDefaults.Behavior.Hoverable = true;
        cellDefaults.Behavior.MouseClickable = true;
        if (col < params.ColumnCount && params.Columns[col].Sortable)
        {
            cellDefaults.Style.Cursor = Cursor::Hand;
        }
        const bool reorderable = params.AllowColumnReorder && col < params.ColumnCount && !params.Columns[col].Hidden;
        if (reorderable)
        {
            cellDefaults.Behavior.Draggable = true;
            cellDefaults.Behavior.TouchAction = TouchAction::None;
        }

        ElementOptions merged = MergeElementOptions(options, cellDefaults);
        ApplyCellColumnLayout(merged, state, (i32)col, state->_FrameHeaderBackground);
        const bool isDragged = state->ColumnDrag.Active() && state->ColumnDrag.SourceKey == (u64)col + 1;
        if (isDragged) merged.Style.Layer = Layer::Drag;

        Element& cell = MakeElement<CellResult>(KeyedID(S("__col_hdr"), col), merged);
        cell.DataAs<CellResult>() = { (i32)col, col < params.ColumnCount ? params.Columns[col].ColumnKey : 0, true };
        if (state->_FrameColumnShift && col < params.ColumnCount)
        {
            cell.VisualTransform.TranslateX = state->_FrameColumnShift[col];
        }
        BeginParent(&cell);

        state->_FrameHeaderColumn = (i32)col;
        return cell;
    }

    ElementResult EndHeaderCell(State* state)
    {
        i32 col = state->_FrameHeaderColumn;
        Element* cell = GetCurrentParent();

        TrackCellContentWidth(state, cell, col);
        EndParent();

        ElementResult cellResult = ResultFromElement(cell);

        auto& params = state->_FrameParams;
        if (params.AllowColumnReorder && col >= 0 && col < (i32)params.ColumnCount && !params.Columns[col].Hidden && state->ResizeDragCol < 0
            && cellResult.DragStarted())
        {
            const DragState drag = GetDragState(cell->ID);
            if (!drag.Cancelled && ReorderCore::Begin(&state->ColumnDrag, state->_FrameReorderModel, (u64)col + 1, (f32)drag.PressPosition.X))
            {
                state->ColumnDragElemID = cell->ID;
            }
        }
        if (col >= 0 && col < (i32)params.ColumnCount && !params.Columns[col].Hidden && params.Columns[col].Sortable
            && !state->ColumnDrag.Active() && !cellResult.DragEnded() && cellResult.Activated())
        {
            state->_FrameSortChanged = true;
            state->_FrameSortClickedColumn = col;
            state->_FrameSortClickedDirection = NextSortDirection(col, params.SortColumnIndex, params.SortDirection);
        }

        if (cellResult.MouseClicked(::Input::PointerButton::Right))
        {
            state->_FrameHeaderRightClicked = true;
        }

        state->_FrameHeaderColumn = -1;
        return cellResult;
    }

    Element& BeginRow(State* state, ListCore::State* list, const RowParams& params, const ElementOptions& options)
    {
        const f32 rowHeight = ListCore::RowHeight(list);
        ElementOptions defaults = {};
        defaults.Style.BorderRadius = BorderRadius(CornerRadiusForHeight(rowHeight));
        if (!params.HasColumns)
        {
            defaults.Layout.Width = SizeFill();
            defaults.Layout.Padding = CollectionRowPadding();
            defaults.Layout.Direction = FlexDirection::Row;
            defaults.Layout.AlignItems = AlignItems::Center;
        }
        if (params.Selected)
        {
            defaults.Style.BackgroundColor = Theme::GetColor(Theme::ColorToken::Selection);
            defaults.Behavior.Selected = true;
        }

        ElementOptions merged = MergeElementOptions(options, defaults);
        merged.Layout.Height = SizePixels((u16)max(0.0f, rowHeight));
        if (params.HasColumns)
        {
            merged.Layout.Width = FixedColumns(state) ? SizePixels(RowWidthPixels(state)) : SizeFill();
            merged.Layout.Direction = FlexDirection::Row;
            merged.Layout.AlignItems = AlignItems::Stretch;
            if (!options.Layout.Padding) merged.Layout.Padding = Padding{};
        }
        merged.Behavior.Hoverable = params.Selectable;
        merged.Behavior.MouseClickable = true;

        if (state && params.HasColumns && FrozenCount(state) > 0)
        {
            const Color rowBase = ListCore::OpaqueRowColor(params.OuterBackground, params.AlternatingRows, params.Index);
            state->_FrameRowBackground = ListCore::CompositeOver(rowBase, merged.Style.BackgroundColor.Or(Color{}));
        }

        Element& row = MakeElement<Collections::RowResult>(KeyedID(S("__row"), params.Key), merged);
        row.DataAs<Collections::RowResult>() = { params.Key, params.Index, params.Selected, params.Expanded, params.Depth };
        BeginParent(&row);
        if (params.HasColumns) EmitFrozenSpacer(state);
        return row;
    }

    ElementResult EndRow()
    {
        Element* row = GetCurrentParent();
        EndParent();
        return ResultFromElement(row);
    }

    Element& BeginCell(State* state, i32 col, const ElementOptions& options, bool horizontalContent)
    {
        Renderer::TextAlign align = (col >= 0 && col < (i32)state->_FrameColumnCount) ? state->_FrameParams.Columns[col].Alignment : Renderer::TextAlign::MiddleLeft;

        ElementOptions cellDefaults = {};
        cellDefaults.Layout.Height = SizeFill();
        cellDefaults.Layout.Padding = CollectionItemPadding();
        cellDefaults.Layout.JustifyContent = JustifyContent::Center;
        cellDefaults.Layout.AlignItems = (align == Renderer::TextAlign::MiddleRight || align == Renderer::TextAlign::TopRight || align == Renderer::TextAlign::BottomRight) ? AlignItems::End : (align == Renderer::TextAlign::Center || align == Renderer::TextAlign::TopCenter || align == Renderer::TextAlign::BottomCenter) ? AlignItems::Center : AlignItems::Start;
        cellDefaults.Text.Alignment = align;
        cellDefaults.Text.Overflow = Renderer::TextOverflow::Ellipsis;
        cellDefaults.Text.Wrapping = TextWrap::NoWrap;
        cellDefaults.Layout.Overflow = Overflow::Hidden;

        ElementOptions merged = MergeElementOptions(options, cellDefaults);
        if (horizontalContent)
        {
            merged.Layout.Direction = FlexDirection::Row;
            merged.Layout.AlignItems = AlignItems::Center;
            merged.Layout.JustifyContent = JustifyContent::Start;
        }
        ApplyCellColumnLayout(merged, state, col, state->_FrameRowBackground);

        Element& cell = MakeElement<CellResult>(KeyedID(S("__cell"), (u64)col), merged);
        cell.DataAs<CellResult>() = { col,
            col >= 0 && (u32)col < state->_FrameColumnCount ? state->_FrameParams.Columns[col].ColumnKey : 0, false };
        BeginParent(&cell);
        // The column's alignment, one line and the ellipsis reach the text built in the cell.
        Internal::ApplyInheritedStyle(cell, merged, true);
        return cell;
    }

    ElementResult EndCell(State* state, i32 col)
    {
        Element* cell = GetCurrentParent();
        TrackCellContentWidth(state, cell, col);
        if (cell->PushedInheritedStyle) PopInheritedStyle();
        EndParent();
        return ResultFromElement(cell);
    }

    static void DrawColumnDividers(Rect32 bounds, State* state, f32 viewportShift)
    {
        if (!state || !state->_FrameColumns || state->_FrameColumnCount == 0) return;

        auto& params = state->_FrameParams;
        f32 thickness = params.ColumnDividerThickness;
        Color defaultColor = params.ColumnDividerColor.Or(Chrome::DividerColor());
        if (thickness <= 0.0f || defaultColor.A == 0) return;

        u32 dividerCount = state->_FrameFixedColumns ? state->_FrameColumnCount : state->_FrameColumnCount - 1;
        if (dividerCount == 0) return;

        f32 actualWidth = (f32)(bounds.Right - bounds.Left);
        f32 totalCellPadding = state->_FrameCellPadH * (f32)VisibleColumnCount(params);
        f32 availableWidth = max(0.0f, actualWidth - totalCellPadding);
        ResolveColumnWidths(state, params, availableWidth, state->_FrameCellPadH);

        const Color accent = Theme::GetColor(Theme::ColorToken::Accent);

        for (u32 i = 0; i < dividerCount; i++)
        {
            if (params.Columns[i].Hidden) continue;
            if (!state->_FrameFixedColumns && NextVisibleColumn(params, i) < 0) continue;
            bool frozen = IsFrozenColumn(state, (i32)i);
            f32 boundaryX = state->_FrameColumns[i].BoundaryX;
            f32 screenX = frozen ? boundaryX : boundaryX - state->ScrollX;
            if (!frozen && screenX < state->_FrameFrozenWidth) continue;

            f32 localX = screenX + viewportShift;
            i32 x0 = bounds.Left + (i32)(localX - thickness / 2.0f + 0.5f);
            i32 x1 = bounds.Left + (i32)(localX + thickness / 2.0f + 0.5f);
            if (x1 <= x0) x1 = x0 + 1;
            if (x1 <= bounds.Left || x0 >= bounds.Right) continue;

            Color color = defaultColor;
            const Element* handle = state->_FrameResizeHandles && state->_FrameResizeHandles[i].Value ? GetElement(state->_FrameResizeHandles[i]) : nullptr;
            const f32 engaged = handle ? handle->State.EngagedT() : 0.0f;
            if (engaged > 0.0f) color = Color::Lerp(defaultColor, accent.ScaleAlpha(0.4f + 0.6f * handle->State.ActiveT), engaged);
            Renderer::FillRect({ x0, bounds.Top, x1, bounds.Bottom }, color, 0, 0, 0, 0);
        }
    }

    static f32 FrozenShadowFade(const State* state)
    {
        if (!state || state->_FrameFrozenCount == 0) return 0.0f;
        return ListCore::StickyShadowFade(state->ScrollX);
    }

    static void DrawFrozenBoundaryShadow(Rect32 bounds, State* state, f32 viewportShift)
    {
        f32 fade = FrozenShadowFade(state);
        if (fade <= 0.0f) return;

        i32 x0 = bounds.Left + (i32)(state->_FrameFrozenWidth + viewportShift);
        i32 x1 = min(x0 + (i32)Sp(ListCore::StickyShadowWidthDesign), bounds.Right);
        ListCore::DrawStickyShadow({ x0, bounds.Top, x1, bounds.Bottom }, fade, 0.0f);
    }

    static void RenderHeaderColumnDividers(Element* element)
    {
        auto* state = element->DataAs<OverlayResult>().Grid;
        if (!state) return;
        DrawColumnDividers(element->Geometry.BorderRect, state, state->ScrollX);
        DrawFrozenBoundaryShadow(element->Geometry.BorderRect, state, state->ScrollX);
    }

    static void RenderBodyColumnOverlays(Element* element)
    {
        auto* state = element->DataAs<OverlayResult>().Grid;
        if (!state) return;
        Rect32 bounds = element->Geometry.ContentRect;
        DrawColumnDividers(bounds, state, 0.0f);
        DrawFrozenBoundaryShadow(bounds, state, 0.0f);

        f32 fade = state->_FrameHeaderBuilt ? ListCore::StickyShadowFade(ListCore::ScrollPixels(state->List, FlexDirection::Column)) : 0.0f;
        if (fade <= 0.0f) return;
        i32 y1 = min(bounds.Top + (i32)Sp(ListCore::StickyShadowWidthDesign), bounds.Bottom);
        i32 xSplit = min(bounds.Left + (i32)state->_FrameFrozenWidth, bounds.Right);
        ListCore::DrawStickyShadow({ xSplit, bounds.Top, bounds.Right, y1 }, fade, 90.0f);
        ListCore::DrawStickyShadow({ bounds.Left, bounds.Top, xSplit, y1 }, fade * (1.0f - FrozenShadowFade(state)), 90.0f);
    }

    namespace
    {
        struct RevealContext
        {
            SelectionCore::State* Sel = nullptr;
            SelectionCore::Rows Rows = {};
        };

        void RevealPending(ListCore::State* core, void* context)
        {
            const RevealContext* reveal = (const RevealContext*)context;
            SelectionCore::RevealPending(reveal->Sel, reveal->Rows, core);
        }
    }

    void BeginBody(State* state, ListCore::State* core, SelectionCore::State* sel, const BodyParams& params, bool* focusRequested)
    {
        const bool hasColumns = params.HasColumns;
        const bool fitHeight = params.FitHeight;
        const bool fixedColumns = hasColumns && FixedColumns(state);

        if (hasColumns)
        {
            Element& body = MakeElement(params.WrapperID ? params.WrapperID : S("__grid_body"),
                ElementOptions{}
                    .Width(SizeFill())
                    .Height(fitHeight ? SizeFit() : SizeFill())
                    .FlexGrow(fitHeight ? (u16)0 : (u16)1)
                    .Row()
                    .Overflow(Overflow::Hidden));
            BeginParent(&body);
        }

        ElementOptions scrollOptions = ElementOptions{}
                                           .Width(SizeFill())
                                           .Height(fitHeight ? SizeFit() : SizeFill())
                                           .FlexGrow(fitHeight ? (u16)0 : (u16)1)
                                           .Column()
                                           .Overflow((fitHeight && !fixedColumns) ? Overflow::Hidden : Overflow::Scroll)
                                           .KeyboardActivatable(params.KeyboardFocusable)
                                           .SuppressKeyboardFocusRing(params.SuppressKeyboardFocusRing)
                                           .Clickable();
        if (params.BodyPadding) scrollOptions.Layout.Padding = *params.BodyPadding;

        RevealContext* reveal = SArena_Push<RevealContext>(GetArena(), sel, params.Rows);

        ListCore::Options coreOptions = {};
        coreOptions.ScrollOptions = scrollOptions;
        if (hasColumns)
        {
            coreOptions.ScrollOptions.Style.RenderForeground = RenderBodyColumnOverlays;
            coreOptions.Type = &ElementTypeOf<OverlayResult>;
        }
        if (fixedColumns) coreOptions.RowWidth = SizePixels(RowWidthPixels(state));
        coreOptions.HandleKeyboard = params.HandleKeyboard;
        coreOptions.KeyboardContext = params.KeyboardContext;
        coreOptions.BeforeResolve = RevealPending;
        coreOptions.BeforeResolveContext = reveal;

        Element& scroll = ListCore::Begin(S("__tv_scroll_content"), core, params.ListParams, coreOptions);
        if (hasColumns) scroll.DataAs<OverlayResult>().Grid = state;

        SelectionCore::UpdateDrag(sel, params.Rows, core, scroll, params.MultiSelect);

        if (focusRequested && *focusRequested)
        {
            *focusRequested = false;
            SetKeyboardFocus(scroll.ID, KeyboardFocusState::Active);
        }
    }

    ElementResult EndBody(State* state, ListCore::State* core, SelectionCore::State* sel, bool wrapped, const SChar* hScrollbarID)
    {
        EndFrame(state);
        ElementResult coreResult = ListCore::End(core, S("__tv_scrollbar"),
            (wrapped && FixedColumns(state)) ? hScrollbarID : nullptr);
        if (state) state->ViewportWidth = ListCore::ViewportExtent(core, FlexDirection::Row);
        if (wrapped) EndParent();
        SelectionCore::ClearOnEmptyClick(sel, coreResult);
        return coreResult;
    }

    bool FixedColumns(const State* state) { return state ? state->_FrameFixedColumns : false; }
    u32 FrozenCount(const State* state) { return state ? state->_FrameFrozenCount : 0; }

    HeaderEvent CaptureHeaderEvent(const State* state)
    {
        if (!state) return {};
        return { state->_FrameSortClickedColumn, state->_FrameSortClickedDirection, state->_FrameReorderFrom, state->_FrameReorderTo,
            state->_FrameSortChanged, state->_FrameHeaderRightClicked, state->_FrameColumnsReordered };
    }
}

namespace UI::SelectionCore
{
    namespace
    {
        constexpr u16 c_dragScrollStepDesign = 15;

        u64 IDAt(const Rows& rows, i64 index) { return index >= 0 && index < rows.Count ? rows.IDAt(rows.Context, index) : 0; }
        i64 IndexOf(const Rows& rows, u64 id) { return id ? rows.IndexOf(rows.Context, id) : -1; }

        bool Shifted(u16 modifiers) { return (modifiers & ::Input::Modifier::Shift) != 0; }

        void SetAdd(State* state, u64 id)
        {
            if (IdTableSet(&state->Table, id, 1)) state->Revision++;
        }

        void SetToggle(State* state, u64 id)
        {
            if (!IdTableRemove(&state->Table, id)) IdTableSet(&state->Table, id, 1);
            state->Revision++;
        }

        void SetClear(State* state)
        {
            if (state->Table.Count == 0) return;
            IdTableClear(&state->Table);
            state->Revision++;
        }

        void SelectSingle(State* state, const Rows& rows, i64 index)
        {
            const u64 id = IDAt(rows, index);
            SetClear(state);
            if (id) SetAdd(state, id);
            state->Cursor = id;
            state->Anchor = id;
        }

        void SelectRange(State* state, const Rows& rows, i64 from, i64 to)
        {
            SetClear(state);
            const i64 lo = max(0LL, min(from, to));
            const i64 hi = min(max(from, to), rows.Count - 1);
            for (i64 i = lo; i <= hi; ++i)
            {
                if (const u64 id = IDAt(rows, i)) SetAdd(state, id);
            }
        }

        i64 AnchorIndex(State* state, const Rows& rows, u64 fallback)
        {
            i64 anchor = IndexOf(rows, state->Anchor);
            if (anchor >= 0) return anchor;
            state->Anchor = fallback;
            return IndexOf(rows, fallback);
        }
    }

    void Release(State* state)
    {
        if (!state) return;
        IdTableRelease(&state->Table);
        state->Revision++;
    }

    bool Contains(const State* state, u64 id) { return state && id && IdTableGet(&state->Table, id) != 0; }

    i64 Count(const State* state) { return state ? (i64)state->Table.Count : 0; }

    u32 Revision(const State* state) { return state ? state->Revision : 0; }

    void Clear(State* state) { SelectOnly(state, 0); }

    void SelectOnly(State* state, u64 id)
    {
        SetClear(state);
        if (id) SetAdd(state, id);
        state->Cursor = id;
        state->Anchor = id;
        state->DragAnchor = 0;
        state->DragSelecting = false;
    }

    void SelectAll(State* state, const Rows& rows)
    {
        SetClear(state);
        state->DragAnchor = 0;
        state->DragSelecting = false;
        u64 first = 0;
        bool cursorFound = false;
        for (i64 i = 0; i < rows.Count; ++i)
        {
            const u64 id = IDAt(rows, i);
            if (!id) continue;
            if (!first) first = id;
            cursorFound = cursorFound || id == state->Cursor;
            SetAdd(state, id);
        }
        if (!cursorFound) state->Cursor = first;
        state->Anchor = state->Cursor;
    }

    void Retain(State* state, const u64* ids, const u8* keep, i64 count, SArena* scratch)
    {
        if (!state || state->Table.Count == 0) return;
        const IdTable& table = state->Table;

        u8* marks = SArena_PushArray<u8>(scratch, table.Capacity);
        u32 found = 0;
        for (i64 i = 0; ids && i < count && found < table.Count; ++i)
        {
            const u64 id = ids[i];
            if (!id || (keep && !keep[i])) continue;
            const u32 slot = Internal::IdTableProbe(&table, id);
            if (!table.Values[slot] || marks[slot]) continue;
            marks[slot] = 1;
            found++;
        }
        if (found == table.Count) return;

        u64* kept = SArena_PushArrayRaw<u64>(scratch, found);
        u32 keptCount = 0;
        for (u32 slot = 0; slot < table.Capacity; ++slot)
        {
            if (table.Values[slot] && marks[slot]) kept[keptCount++] = table.IDs[slot];
        }
        SetClear(state);
        for (u32 i = 0; i < keptCount; ++i) SetAdd(state, kept[i]);
    }

    void Click(State* state, const Rows& rows, i64 index, u16 modifiers, bool multiSelect)
    {
        const u64 id = IDAt(rows, index);
        if (!id) return;
        if (multiSelect && ::Input::HasMultiSelectModifier(modifiers))
        {
            SetToggle(state, id);
            state->Cursor = id;
            state->Anchor = id;
        }
        else if (multiSelect && Shifted(modifiers))
        {
            SelectRange(state, rows, AnchorIndex(state, rows, id), index);
            state->Cursor = id;
        }
        else
        {
            SelectSingle(state, rows, index);
        }
    }

    void PressRow(State* state, const Rows& rows, i64 index, u16 modifiers, bool multiSelect)
    {
        const u64 id = IDAt(rows, index);
        if (!multiSelect || !id || ::Input::HasMultiSelectModifier(modifiers) || Shifted(modifiers)) return;
        state->DragSelecting = true;
        state->DragAnchor = id;
        state->Anchor = id;
    }

    void HandleRowResult(State* state, const Rows& rows, i64 index, const ElementResult& result, bool multiSelect)
    {
        if (result.Activated()) Click(state, rows, index, result.Modifiers, multiSelect);
        if (result.Activating()) PressRow(state, rows, index, result.Modifiers, multiSelect);
    }

    void CursorMoved(State* state, const Rows& rows, u64 previousCursor, u16 modifiers, bool multiSelect)
    {
        if (multiSelect && Shifted(modifiers))
        {
            const i64 anchor = AnchorIndex(state, rows, previousCursor);
            const i64 cursor = IndexOf(rows, state->Cursor);
            if (anchor >= 0 && cursor >= 0) SelectRange(state, rows, anchor, cursor);
        }
        else if (!multiSelect || !::Input::HasMultiSelectModifier(modifiers))
        {
            const i64 cursor = IndexOf(rows, state->Cursor);
            if (cursor >= 0) SelectSingle(state, rows, cursor);
        }
    }

    void UpdateDrag(State* state, const Rows& rows, ListCore::State* core, const Element& scroll, bool multiSelect)
    {
        if (!state->DragSelecting || !multiSelect) return;
        if (!scroll.State.IsKeyboardActive() || !IsMouseButtonDown(::Input::PointerButton::Left))
        {
            state->DragSelecting = false;
            return;
        }
        if (rows.Count <= 0) return;

        const f32 viewportHeight = ListCore::ViewportExtent(core, FlexDirection::Column);
        const f32 mouseY = (f32)(GetMousePosition().Y - scroll.Geometry.ContentRect.Top);
        const i64 hover = max(0LL, min(ListCore::RowIndexAtViewportY(core, mouseY), rows.Count - 1));

        const i64 anchor = IndexOf(rows, state->DragAnchor);
        const u64 hoverID = IDAt(rows, hover);
        if (hoverID != state->DragAnchor)
        {
            if (anchor >= 0) SelectRange(state, rows, anchor, hover);
            if (hoverID) state->Cursor = hoverID;
        }
        else if (anchor >= 0)
        {
            SelectSingle(state, rows, anchor);
        }

        const f32 edgeZone = ListCore::RowHeight(core);
        const f32 step = (f32)Sp(c_dragScrollStepDesign);
        if (mouseY < edgeZone) ListCore::ScrollBy(core, FlexDirection::Column, -step, true);
        else if (mouseY > viewportHeight - edgeZone) ListCore::ScrollBy(core, FlexDirection::Column, step, true);
    }

    void ClearOnEmptyClick(State* state, const ElementResult& bodyResult)
    {
        if (!state->Cursor && Count(state) == 0) return;
        const bool plainClick = bodyResult.Activated() && !::Input::HasMultiSelectModifier(bodyResult.Modifiers) && !Shifted(bodyResult.Modifiers);
        if (bodyResult.Cancelled || plainClick) Clear(state);
    }

    void RequestReveal(State* state, u64 id)
    {
        state->Reveal = id;
        state->RevealBuilds = 3;
        UI::RequestNextFrame(UI::FrameReason::Input);
    }

    void RevealPending(State* state, const Rows& rows, ListCore::State* core)
    {
        if (!state->Reveal) return;
        const i64 row = IndexOf(rows, state->Reveal);
        if (row >= 0 && ListCore::ViewportExtent(core, FlexDirection::Column) > 0.0f)
        {
            ListCore::EnsureRowVisible(core, row);
            state->Reveal = 0;
            return;
        }
        if (--state->RevealBuilds == 0) state->Reveal = 0;
        else UI::RequestNextFrame(UI::FrameReason::Input);
    }
}
