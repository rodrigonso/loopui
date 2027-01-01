#include "loopui/pch.h"
#include "loopui/ui/components/composites/internal/grid_core.h"
#include "loopui/ui/components/composites/internal/list_core.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/internal/scroll_core.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/renderer/renderer.h"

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
        bool First = false;
        bool Last = false;
        Physical::Edges CellPadding = {};

        f32 PaddingWidth() const { return (f32)(CellPadding.Left + CellPadding.Right); }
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
        SArena* Arena = nullptr;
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
        f32 Scale = 0.0f;

        ListCore::State* List = nullptr;
        f32 ScrollX = 0.0f;
        f32 ViewportWidth = 0.0f;
        f32 ContentWidth = 0.0f;

        ColumnLayout* _FrameColumns = nullptr;
        ColumnRecord** _FrameRecords = nullptr;
        f32* _FrameMaxContentWidth = nullptr;
        u32 _FrameColumnCount = 0;
        u8 _FrameFixedColumns : 1 = false;
        u32 _FrameFrozenCount = 0;
        f32 _FrameFrozenWidth = 0.0f;
        Color _FrameHeaderBackground = {};
        Color _FrameRowBackground = {};
        Opt<Padding> _FrameEdgePadding = {};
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
    static constexpr f32 c_reorderHysteresis = 4.0f;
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

    static f32 DesignToPx(f32 designPixels) { return ToPhysical((f32)Theme::FontSize() * designPixels / DesignFontSize); }

    static f32 LogicalToDesign(f32 logical)
    {
        const f32 fontSize = (f32)Theme::FontSize();
        return fontSize > 0.0f ? logical * DesignFontSize / fontSize : logical;
    }

    static f32 PxToDesign(f32 pixels) { return LogicalToDesign(ToLogical(pixels)); }

    static f32 DefaultGridWidthDesign(const Column& col)
    {
        if (col.GridWidth.Value) return LogicalToDesign(ToLogical(col.GridWidth));
        if (col.PixelWidth.Value) return LogicalToDesign(ToLogical(col.PixelWidth));
        return max(col.FlexWeight, 0.1f) * c_gridWidthPerFlexWeight;
    }

    static u16 MinColumnWidthPx(const Column& col) { return (u16)PhysicalPixels(col.MinWidth.Value ? col.MinWidth : SizePixels(Sp(c_defaultMinColumnWidthDesign))); }

    static u16 FlexGrowWeight(f32 flexWeight) { return (u16)max(1.0f, flexWeight * 1000.0f); }

    static void ApplyColumnLayout(ElementOptions& opts, const ColumnLayout& layout)
    {
        if (layout.SizeKind == ColumnSizeKind::Flex)
        {
            opts.Layout.Width = SizePhysical((u32)layout.MinVisualWidth);
            opts.Layout.FlexGrow = FlexGrowWeight(layout.FlexWeight);
            opts.Layout.FlexShrink = 0;
            opts.Layout.MinWidth = SizePhysical((u32)layout.MinVisualWidth);
        }
        else
        {
            opts.Layout.Width = SizePhysical((u32)layout.VisualWidth);
            opts.Layout.FlexGrow = 0;
            opts.Layout.FlexShrink = 0;
            opts.Layout.MinWidth = SizePhysical((u32)layout.MinVisualWidth);
        }
    }

    static Size RowWidth(const State* state) { return SizePhysical((u32)max(0.0f, max(state->ContentWidth, state->ViewportWidth))); }

    static Physical::Edges EdgeCellPadding(const Params& params, const Element& outer, Physical::Edges base)
    {
        const Physical::Corners corners = InnerClipRadii(&outer);
        const Physical::Edges pad = outer.Layout.Padding;
        const u16 lineInset = ToPhysical(ComponentPadding(EffectiveComponentSize(params.ComponentSize)).Top) + ToPhysical(c_controlBorderWidth);
        auto side = [&](u16 top, u16 bottom, u16 inset) {
            const i32 required = max(Chrome::CornerClearance(top, lineInset + pad.Top), Chrome::CornerClearance(bottom, lineInset + pad.Bottom));
            return (u16)max((i32)base.Left, required - inset);
        };
        return { base.Top, side(corners.TopRight, corners.BottomRight, pad.Right), base.Bottom, side(corners.TopLeft, corners.BottomLeft, pad.Left) };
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

    static i32 FrozenCellOffsetX(const State* state, i32 col)
    {
        return (i32)(state->ScrollX + (col > 0 ? state->_FrameColumns[col - 1].BoundaryX : 0.0f));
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
        MakeElement(S("__frozen_spacer"), ElementOptions{}.Width(SizePhysical((u32)state->_FrameFrozenWidth)).Height(SizePixels(0)));
    }

    static void ApplyFrozenCellLayout(ElementOptions& opts, const State* state, i32 col, Color opaqueBase)
    {
        if (!IsFrozenColumn(state, col)) return;

        opts.Layout.Position = Position::Absolute;
        opts.Layout.Height = SizeFill();
        opts.Style.Layer = Layer::Raised;
        opts.Style.BackgroundColor = ListCore::CompositeOver(opaqueBase, opts.Style.BackgroundColor.Or(Color{}));
    }

    static void TakeEdgePadding(State* state, ElementOptions& row)
    {
        state->_FrameEdgePadding = row.Layout.Padding;
        if (row.Layout.Padding) row.Layout.Padding->Left = row.Layout.Padding->Right = 0;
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

    static void PlaceCell(Element& cell, const ElementOptions& opts, const State* state, i32 col)
    {
        if (col < 0 || col >= (i32)state->_FrameColumnCount || state->_FrameParams.Columns[col].Hidden) return;
        if (!opts.Layout.Padding)
        {
            const ColumnLayout& column = state->_FrameColumns[col];
            cell.Layout.Padding = column.CellPadding;
            if (column.First && state->_FrameEdgePadding) cell.Layout.Padding.Left = ToPhysical(state->_FrameEdgePadding->Left);
            if (column.Last && state->_FrameEdgePadding) cell.Layout.Padding.Right = ToPhysical(state->_FrameEdgePadding->Right);
        }
        if (IsFrozenColumn(state, col)) cell.Layout.Inset = Physical::Inset(0, InsetAuto, InsetAuto, FrozenCellOffsetX(state, col));
    }

    static void FollowScale(State* state)
    {
        const f32 ratio = Internal::TakeScaleChange(&state->Scale);
        if (ratio == 1.0f) return;
        state->LastOuterWidth *= ratio;
        state->ViewportWidth *= ratio;
        for (u32 i = 0; i < state->KeyedCount; i++) state->Keyed[i].MaxContentWidth = ceilf(state->Keyed[i].MaxContentWidth * ratio);
        for (u32 i = 0; i < state->FlexWeightsCapacity; i++) state->Unkeyed[i].MaxContentWidth = ceilf(state->Unkeyed[i].MaxContentWidth * ratio);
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

    static void PopulateColumnSizes(State* state, SArena* permanentArena, const Params& params, const Element& outer)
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

        const Physical::Edges base = ToPhysical(CollectionItemPadding());
        ColumnLayout* first = nullptr;
        ColumnLayout* last = nullptr;
        for (u32 i = 0; i < count; i++)
        {
            const Column& col = params.Columns[i];
            ColumnRecord* record = col.ColumnKey ? KeyedRecord(state, permanentArena, col.ColumnKey) : &state->Unkeyed[i];
            state->_FrameRecords[i] = record;
            state->FlexWeights[i] = record->FlexSet ? record->FlexWeight : col.FlexWeight;
            state->PixelWidths[i] = record->PixelSet ? record->PixelWidth : DefaultGridWidthDesign(col);
            if (col.Hidden) continue;
            last = &state->_FrameColumns[i];
            last->First = !first;
            last->Last = false;
            last->CellPadding = base;
            if (!first) first = last;
        }
        if (first)
        {
            const Physical::Edges edge = EdgeCellPadding(params, outer, base);
            first->CellPadding.Left = edge.Left;
            last->CellPadding.Right = edge.Right;
            last->Last = true;
        }
    }

    static void UpdateActiveResizeDrag(State* state, const Params& params)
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
        f32 minLeftVisual = (f32)minLeft + state->_FrameColumns[col].PaddingWidth();
        f32 minRightTotal = 0.0f;
        for (u32 r = (u32)col + 1; r < params.ColumnCount; r++)
        {
            if (!params.Columns[r].Hidden && params.Columns[r].SizeKind == ColumnSizeKind::Flex)
            {
                minRightTotal += (f32)MinColumnWidthPx(params.Columns[r]) + state->_FrameColumns[r].PaddingWidth();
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

    static void ResolveColumnWidths(State* state, const Params& params, f32 availableContentWidth)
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

            availableContentWidth -= layout.PaddingWidth();
            if (fixedColumns && col.SizeKind == ColumnSizeKind::Flex)
            {
                layout.SizeKind = ColumnSizeKind::Pixels;
                layout.ContentWidth = max(RoundToPixel(DesignToPx(state->PixelWidths[i])), (f32)MinColumnWidthPx(col));
                layout.MinContentWidth = layout.ContentWidth;
                fixedTotal += layout.ContentWidth;
            }
            else if (col.SizeKind == ColumnSizeKind::Pixels)
            {
                layout.ContentWidth = (f32)PhysicalPixels(col.PixelWidth);
                layout.MinContentWidth = layout.ContentWidth;
                fixedTotal += layout.ContentWidth;
            }
            else if (col.SizeKind == ColumnSizeKind::Fit)
            {
                layout.MinContentWidth = (f32)PhysicalPixels(col.MinWidth);
                layout.ContentWidth = max(state->_FrameRecords[i]->MaxContentWidth, layout.MinContentWidth);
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
            layout.VisualWidth = layout.ContentWidth + layout.PaddingWidth();
            layout.MinVisualWidth = layout.MinContentWidth + layout.PaddingWidth();
            boundaryX += layout.VisualWidth;
            layout.BoundaryX = boundaryX;
        }

        state->ContentWidth = boundaryX;
    }

    static void UpdateColumnReorder(State* state, i32 sourceCol, ElementID id)
    {
        const auto& params = state->_FrameParams;
        const auto drag = GetDragState(id);
        if (!params.AllowColumnReorder || params.ColumnCount < 2 || state->ResizeDragCol >= 0 || sourceCol < 0
            || (u32)sourceCol >= params.ColumnCount || params.Columns[sourceCol].Hidden || drag.Cancelled || !drag.SourceID.IsValid())
        {
            ReorderCore::Cancel(&state->ColumnDrag);
            state->ColumnDragElemID = {};
            return;
        }
        auto* frameArena = GetArena();
        auto* items = SArena_PushArrayRaw<ReorderCore::Item>(frameArena, params.ColumnCount);
        const auto isFrozen = [&](i32 col) { return (u32)col < params.FrozenColumnCount; };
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
                .DropTarget = !hidden && isFrozen((i32)i) == isFrozen(sourceCol),
            };
        }
        const ReorderCore::Model model = { items, (i64)params.ColumnCount };
        if (!state->ColumnDrag.Active())
        {
            if (!ReorderCore::Begin(&state->ColumnDrag, model, (u64)sourceCol + 1, (f32)drag.PressPosition.X)) return;
            state->ColumnDragElemID = drag.SourceID;
            if (!drag.Released)
            {
                UI::RequestNextFrame(UI::FrameReason::Input);
                return;
            }
        }
        const auto move = ReorderCore::Update(&state->ColumnDrag, model, { .Pointer = (f32)drag.Position.X, .Hysteresis = ToPhysical(c_reorderHysteresis), .Released = drag.Released });
        if (move.Valid)
        {
            const i32 insertion = (i32)move.AnchorKey - 1 + (move.After ? 1 : 0);
            const i32 to = insertion > sourceCol ? insertion - 1 : insertion;
            if (isFrozen(sourceCol) == isFrozen(to))
            {
                state->_FrameColumnsReordered = true;
                state->_FrameReorderFrom = sourceCol;
                state->_FrameReorderTo = to;
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
            ReorderCore::Cancel(&state->ColumnDrag);
        }
        if (!state->ColumnDrag.Active()) state->ColumnDragElemID = {};
        if (state->ColumnDrag.Arranged())
        {
            state->_FrameColumnShift = SArena_PushArray<f32>(frameArena, params.ColumnCount);
            ReorderCore::Displacements(state->ColumnDrag, model, state->_FrameColumnShift);
        }
    }

    void BeginFrame(State* state, ListCore::State* list, const Params& params, const Element& outer)
    {
        SArena* frameArena = GetArena();
        SArena* permArena = ColumnArena(state);
        EnsureFlexWeights(state, permArena, params.ColumnCount);
        FollowScale(state);

        f32 outerWidth = (f32)(outer.Geometry.ContentRect.Right - outer.Geometry.ContentRect.Left);
        if (outerWidth <= 0.0f) outerWidth = state->LastOuterWidth;
        state->LastOuterWidth = outerWidth;

        Params frameParams = params;
        if (params.ColumnCount > 0)
        {
            frameParams.Columns = SArena_PushCopy<Column>(frameArena, params.Columns, params.ColumnCount);
        }

        state->_FrameParams = frameParams;
        state->_FrameFixedColumns = (params.ColumnLayout == LayoutMode::Fixed);
        state->_FrameColumnCount = params.ColumnCount;
        state->_FrameColumns = params.ColumnCount > 0 ? SArena_PushArrayRaw<ColumnLayout>(frameArena, params.ColumnCount) : nullptr;
        state->_FrameRecords = params.ColumnCount > 0 ? SArena_PushArrayRaw<ColumnRecord*>(frameArena, params.ColumnCount) : nullptr;

        PopulateColumnSizes(state, permArena, frameParams, outer);
        UpdateActiveResizeDrag(state, frameParams);
        ResolveColumnWidths(state, frameParams, outerWidth);
        ResolveFrozenColumns(state, frameParams);
        state->_FrameColumnShift = nullptr;
        state->_FrameColumnsReordered = false;
        state->_FrameReorderFrom = state->_FrameReorderTo = -1;
        if (state->ColumnDrag.Active()) UpdateColumnReorder(state, (i32)state->ColumnDrag.SourceIndex, state->ColumnDragElemID);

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

            const u16 handleW = ToPhysical(Sp(c_resizeHandleDesign));
            f32 boundaryX = state->_FrameColumns[col].BoundaryX;
            if (IsFrozenColumn(state, (i32)col)) boundaryX += state->ScrollX;

            Element& handle = MakeElement(KeyedID(S("__col_resize"), col), ElementOptions{}
                                                        .Width(SizePhysical(handleW))
                                                        .Height(SizeFill())
                                                        .Position(Position::Absolute)
                                                        .Clickable()
                                                        .Draggable()
                                                        .Hoverable()
                                                        .SuppressInteractionOverlays()
                                                        .TouchAction(TouchAction::None)
                                                        .SetCursor(Cursor::SizeWE)
                                                        .Layer(Layer::Overlay));
            handle.Layout.Inset = Physical::Inset(0, InsetAuto, InsetAuto, (i32)max(0.0f, boundaryX - (f32)handleW / 2.0f));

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

        ElementOptions headerOpts = params.HeaderOptions.WithDefaults(headerDefaults);
        headerOpts.Layout.Width = SizeFill();
        headerOpts.Layout.Height = SizeFit();
        headerOpts.Layout.Direction = FlexDirection::Row;
        TakeEdgePadding(state, headerOpts);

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
                ElementOptions{}.Width(RowWidth(state)).Height(SizeFit()).Row());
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
            ListCore::ConsumeWheel(state->List, header->ID);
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
        cellDefaults.Layout.Height = ControlMinHeight(specSize);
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
        if (reorderable) cellDefaults.Behavior.TouchAction = TouchAction::None;

        ElementOptions merged = options.WithDefaults(cellDefaults);
        if (reorderable && options.Behavior.Draggable.Or(true)) merged.Draggable(DragMode::Threshold);
        ApplyCellColumnLayout(merged, state, (i32)col, state->_FrameHeaderBackground);
        const bool isDragged = state->ColumnDrag.Active() && state->ColumnDrag.SourceKey == (u64)col + 1;
        if (isDragged) merged.Style.Layer = Layer::Drag;

        Element& cell = MakeElement<CellResult>(KeyedID(S("__col_hdr"), col), merged);
        PlaceCell(cell, merged, state, (i32)col);
        cell.DataAs<CellResult>() = { (i32)col, col < params.ColumnCount ? params.Columns[col].ColumnKey : 0, true };
        if (state->_FrameColumnShift && col < params.ColumnCount) cell.VisualTransform.TranslateX = state->_FrameColumnShift[col];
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
        if (params.AllowColumnReorder && cellResult.DragStarted()) UpdateColumnReorder(state, col, cell->ID);
        if (col >= 0 && col < (i32)params.ColumnCount && !params.Columns[col].Hidden && params.Columns[col].Sortable && cellResult.Activated())
        {
            state->_FrameSortChanged = true;
            state->_FrameSortClickedColumn = col;
            state->_FrameSortClickedDirection = NextSortDirection(col, params.SortColumnIndex, params.SortDirection);
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        if (cellResult.MouseClicked(::Input::PointerButton::Right))
        {
            state->_FrameHeaderRightClicked = true;
        }

        state->_FrameHeaderColumn = -1;
        return cellResult;
    }

    Element& BeginRow(State* state, ListCore::State* list, const ListCore::Body& body, const RowParams& params, const ElementOptions& options)
    {
        const Size rowHeight = SizePhysical((u32)ListCore::RowHeight(list));
        ElementOptions merged = body.RowOptions(rowHeight, params.Selected, options);
        merged.Layout.Height = rowHeight;
        if (body.Columns)
        {
            TakeEdgePadding(state, merged);
            merged.Layout.Width = FixedColumns(state) ? RowWidth(state) : SizeFill();
            merged.Layout.Direction = FlexDirection::Row;
            merged.Layout.AlignItems = AlignItems::Stretch;
        }
        merged.Behavior.Hoverable = params.Selectable;
        merged.Behavior.MouseClickable = true;

        if (state && body.Columns && FrozenCount(state) > 0)
        {
            const Color rowBase = ListCore::OpaqueRowColor(params.OuterBackground, body.Style.AlternatingRows, params.Index);
            state->_FrameRowBackground = ListCore::CompositeOver(rowBase, merged.Style.BackgroundColor.Or(Color{}));
        }

        Element& row = MakeElement<Collections::RowResult>(KeyedID(S("__row"), params.Key), merged);
        row.DataAs<Collections::RowResult>() = { params.Key, params.Index, params.Selected != 0, params.Expanded != 0, params.Depth };
        BeginParent(&row);
        if (body.Columns) EmitFrozenSpacer(state);
        return row;
    }

    ElementResult EndRow()
    {
        Element* row = GetCurrentParent();
        S_FAIL_IF(!row->Is<Collections::RowResult>(), S("Grid: unmatched EndRow"));
        EndParent();
        return ResultFromElement(row);
    }

    Element& BeginCell(State* state, i32 col, const ElementOptions& options, bool horizontalContent)
    {
        S_FAIL_IF(!GetCurrentParent()->Is<Collections::RowResult>(), S("Grid: BeginCell requires an open row"));
        S_FAIL_IF(col < 0 || (u32)col >= state->_FrameColumnCount, S("Grid: invalid cell column"));
        Renderer::TextAlign align = state->_FrameParams.Columns[col].Alignment;

        ElementOptions cellDefaults = {};
        cellDefaults.Layout.Height = SizeFill();
        cellDefaults.Layout.JustifyContent = JustifyContent::Center;
        cellDefaults.Layout.AlignItems = (align == Renderer::TextAlign::MiddleRight || align == Renderer::TextAlign::TopRight || align == Renderer::TextAlign::BottomRight) ? AlignItems::End : (align == Renderer::TextAlign::Center || align == Renderer::TextAlign::TopCenter || align == Renderer::TextAlign::BottomCenter) ? AlignItems::Center : AlignItems::Start;
        cellDefaults.Text.Alignment = align;
        cellDefaults.Text.Overflow = Renderer::TextOverflow::Ellipsis;
        cellDefaults.Text.Wrapping = TextWrap::NoWrap;
        cellDefaults.Layout.Overflow = Overflow::Hidden;

        ElementOptions merged = options.WithDefaults(cellDefaults);
        if (horizontalContent)
        {
            merged.Layout.Direction = FlexDirection::Row;
            merged.Layout.AlignItems = AlignItems::Center;
            merged.Layout.JustifyContent = JustifyContent::Start;
        }
        ApplyCellColumnLayout(merged, state, col, state->_FrameRowBackground);

        Element& cell = MakeElement<CellResult>(KeyedID(S("__cell"), (u64)col), merged);
        PlaceCell(cell, merged, state, col);
        cell.DataAs<CellResult>() = { col,
            col >= 0 && (u32)col < state->_FrameColumnCount ? state->_FrameParams.Columns[col].ColumnKey : 0, false };
        BeginParent(&cell);
        Internal::ApplyInheritedStyle(cell, merged, true);
        return cell;
    }

    ElementResult EndCell(State* state)
    {
        Element* cell = GetCurrentParent();
        const auto& data = cell->DataAs<CellResult>();
        S_FAIL_IF(data.Header, S("Grid: expected EndHeaderCell"));
        TrackCellContentWidth(state, cell, data.ColumnIndex);
        if (cell->PushedInheritedStyle) PopInheritedStyle();
        EndParent();
        return ResultFromElement(cell);
    }

    static void DrawColumnDividers(Physical::Rect bounds, State* state, f32 viewportShift)
    {
        if (!state || !state->_FrameColumns || state->_FrameColumnCount == 0) return;

        auto& params = state->_FrameParams;
        const f32 thickness = ListCore::PixelExtent(params.ColumnDividerThickness);
        Color defaultColor = params.ColumnDividerColor.Or(Chrome::DividerColor());
        if (thickness <= 0.0f || defaultColor.A == 0) return;

        u32 dividerCount = state->_FrameFixedColumns ? state->_FrameColumnCount : state->_FrameColumnCount - 1;
        if (dividerCount == 0) return;

        ResolveColumnWidths(state, params, (f32)(bounds.Right - bounds.Left));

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
            i32 x0 = bounds.Left + (i32)RoundToPixel(localX - thickness / 2.0f);
            i32 x1 = bounds.Left + (i32)RoundToPixel(localX + thickness / 2.0f);
            if (x1 <= bounds.Left || x0 >= bounds.Right) continue;

            Color color = defaultColor;
            const Element* handle = state->_FrameResizeHandles && state->_FrameResizeHandles[i].Value ? GetElement(state->_FrameResizeHandles[i]) : nullptr;
            const f32 engaged = handle ? handle->State.EngagedT() : 0.0f;
            if (engaged > 0.0f) color = Color::Lerp(defaultColor, accent.ScaleAlpha(0.4f + 0.6f * handle->State.ActiveT), engaged);
            Renderer::FillRect({ x0, bounds.Top, x1, bounds.Bottom }, color);
        }
    }

    static f32 FrozenShadowFade(const State* state)
    {
        if (!state || state->_FrameFrozenCount == 0) return 0.0f;
        return ListCore::StickyShadowFade(state->ScrollX);
    }

    static void DrawFrozenBoundaryShadow(Physical::Rect bounds, State* state, f32 viewportShift)
    {
        f32 fade = FrozenShadowFade(state);
        if (fade <= 0.0f) return;

        i32 x0 = bounds.Left + (i32)(state->_FrameFrozenWidth + viewportShift);
        i32 x1 = min(x0 + ToPhysical(Sp(ListCore::StickyShadowWidthDesign)), bounds.Right);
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
        Physical::Rect bounds = element->Geometry.ContentRect;
        DrawColumnDividers(bounds, state, 0.0f);
        DrawFrozenBoundaryShadow(bounds, state, 0.0f);

        f32 fade = state->_FrameHeaderBuilt ? ListCore::StickyShadowFade(ListCore::ScrollPixels(state->List, FlexDirection::Column)) : 0.0f;
        if (fade <= 0.0f) return;
        i32 y1 = min(bounds.Top + ToPhysical(Sp(ListCore::StickyShadowWidthDesign)), bounds.Bottom);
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
                                           .Overflow((fitHeight && !fixedColumns) ? Overflow::Hidden : Overflow::Scroll);
        scrollOptions.Behavior = params.Focus;
        scrollOptions.Clickable();

        RevealContext* reveal = SArena_Push<RevealContext>(GetArena(), sel, params.Rows);

        ListCore::Options coreOptions = {};
        coreOptions.ScrollOptions = scrollOptions;
        if (hasColumns)
        {
            coreOptions.ScrollOptions.Style.RenderForeground = RenderBodyColumnOverlays;
            coreOptions.Type = &ElementTypeOf<OverlayResult>;
        }
        if (fixedColumns) coreOptions.RowWidth = RowWidth(state);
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
            SetKeyboardFocus(scroll.ID);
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
