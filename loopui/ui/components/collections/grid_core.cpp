#include "loopui/pch.h"
#include "loopui/ui/components/collections/grid_core.h"
#include "loopui/ui/components/collections/list_core.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/scrollbar.h"
#include "loopui/ui/components/scroll_core.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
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

    struct ColumnOverrideMap
    {
        static constexpr u32 kMaxEntries = 64;
        u32 Keys[kMaxEntries] = {};
        f32 Values[kMaxEntries] = {};
        u32 Count = 0;
    };

    struct State
    {
        f32* FlexWeights = nullptr;
        f32* DragStartWeights = nullptr;
        f32* MaxContentWidth = nullptr;
        f32* PixelWidths = nullptr;
        u32 FlexWeightsCapacity = 0;

        ColumnOverrideMap FlexOverrides;
        ColumnOverrideMap PixelOverrides;
        u32 LastColumnCount = 0;

        f32 LastOuterWidth = 0.0f;

        f32 ScrollX = 0.0f;
        f32 ViewportWidth = 0.0f;
        f32 ContentWidth = 0.0f;

        ColumnLayout* _FrameColumns = nullptr;
        f32* _FrameMaxContentWidth = nullptr;
        u32 _FrameColumnCount = 0;
        f32 _FrameCellPadH = 0.0f;
        u8 _FrameFixedColumns : 1 = false;
        u32 _FrameFrozenCount = 0;
        f32 _FrameFrozenWidth = 0.0f;
        Color _FrameHeaderBackground = {};
        Params _FrameParams = {};

        i32 _FrameSortClickedColumn = -1;
        SortDirection _FrameSortClickedDirection = SortDirection::None;
        u8 _FrameSortChanged : 1 = false;
        u8 _FrameHeaderRightClicked : 1 = false;
        i32 _FrameHeaderColumn = -1;
        // Each column's resize handle this frame, or none; its dividers follow the handle's look.
        ElementID* _FrameResizeHandles = nullptr;

        i32 ResizeDragCol = -1;
        f32 ResizeLeftStartWeight = 0.0f;
        f32 ResizeLeftStartVisualPx = 0.0f;
        f32 ResizeRightTotalStartVisualPx = 0.0f;
        f32 ResizeRightTotalStartWeight = 0.0f;
        f32 ResizeStartPixelWidthPx = 0.0f;
        i32 ResizeDragStartMouseX = 0;
    };

    static constexpr u16 c_resizeHandleDesign = 6;
    static constexpr u16 c_defaultMinColumnWidthDesign = 30;
    static constexpr f32 kMinFlexWeight = 0.01f;
    static constexpr f32 c_gridWidthPerFlexWeight = 100.0f;

    static void RenderHeaderColumnDividers(Element* element);

    State* MakeState(SArena* arena) { return SArena_PushAndZeroStruct(arena, State); }

    void ReleaseState(State*) {}

    static f32 DesignToPx(f32 designPixels) { return (f32)Theme::FontSize() * designPixels / c_designFontSize; }

    // The inverse of DesignToPx, so a width the user produced by dragging is stored in a unit
    // that survives a font-size change. Grid-local: nothing else in the framework converts a
    // live measurement back into design pixels.
    static f32 PxToDesign(f32 pixels)
    {
        f32 fontSize = (f32)Theme::FontSize();
        return fontSize > 0.0f ? pixels * c_designFontSize / fontSize : pixels;
    }

    static f32 DefaultGridWidthDesign(const Column& col)
    {
        if (col.GridWidth > 0) return (f32)col.GridWidth;
        if (col.PixelWidth > 0) return (f32)col.PixelWidth;
        return max(col.FlexWeight, 0.1f) * c_gridWidthPerFlexWeight;
    }

    static u16 MinColumnWidthPx(const Column& col) { return col.MinWidth > 0 ? Sp(col.MinWidth) : Sp(c_defaultMinColumnWidthDesign); }

    // Scale a float column weight to the u16 FlexGrow the layout engine consumes
    // (1000× gives enough precision). ResolveColumnWidths must derive BoundaryX
    // from the very same integers, otherwise dividers drift off the cell edges.
    static u16 FlexGrowWeight(f32 flexWeight) { return (u16)max(1.0f, flexWeight * 1000.0f); }

    static void ApplyColumnLayout(ElementOptions& opts, const ColumnLayout& layout)
    {
        if (layout.SizeKind == ColumnSizeKind::Flex)
        {
            opts.Layout.Width = SizePixels(0);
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

    void EmitFrozenSpacer(State* state)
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
        if (col >= 0 && col < (i32)state->_FrameColumnCount)
        {
            ApplyColumnLayout(opts, state->_FrameColumns[col]);
            ApplyFrozenCellLayout(opts, state, col, opaqueBase);
        }
        else
        {
            opts.Layout.Width = SizePixels(0);
        }
    }

    static void TrackCellContentWidth(State* state, const Element* cell, i32 col)
    {
        if (col < 0 || col >= (i32)state->_FrameColumnCount || !state->_FrameMaxContentWidth) return;
        // Max-content, not ChildrenSize: cell content is routinely Fill-sized, and a Fill
        // child just echoes back the column width it was given. Asking for that would size
        // a column to whatever it happens to be, making auto-fit and Fit columns no-ops.
        f32 contentW = (f32)cell->Geometry.MaxContentSize.Width;
        if (contentW > state->_FrameMaxContentWidth[col]) state->_FrameMaxContentWidth[col] = contentW;
    }

    static f32* FindColumnOverride(ColumnOverrideMap* map, u32 key)
    {
        if (key == 0) return nullptr;
        for (u32 i = 0; i < map->Count; i++)
        {
            if (map->Keys[i] == key) return &map->Values[i];
        }
        return nullptr;
    }

    static void SetColumnOverride(ColumnOverrideMap* map, u32 key, f32 value)
    {
        if (key == 0) return;
        if (f32* existing = FindColumnOverride(map, key))
        {
            *existing = value;
            return;
        }

        if (map->Count < ColumnOverrideMap::kMaxEntries)
        {
            map->Keys[map->Count] = key;
            map->Values[map->Count] = value;
            map->Count++;
        }
    }

    static void SyncColumnOverrides(ColumnOverrideMap* map, const Params& params, const f32* values)
    {
        for (u32 i = 0; i < params.ColumnCount; i++)
        {
            SetColumnOverride(map, params.Columns[i].ColumnKey, values[i]);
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
        f32* newWeights = (f32*)SArena_Alloc(permanentArena, sizeof(f32) * newCap, alignof(f32));
        f32* newSnap = (f32*)SArena_Alloc(permanentArena, sizeof(f32) * newCap, alignof(f32));
        f32* newMaxContent = (f32*)SArena_Alloc(permanentArena, sizeof(f32) * newCap, alignof(f32));
        f32* newPixelWidths = (f32*)SArena_Alloc(permanentArena, sizeof(f32) * newCap, alignof(f32));
        if (state->FlexWeights && state->FlexWeightsCapacity > 0)
        {
            memcpy(newWeights, state->FlexWeights, sizeof(f32) * state->FlexWeightsCapacity);
            memcpy(newSnap, state->DragStartWeights, sizeof(f32) * state->FlexWeightsCapacity);
            memcpy(newMaxContent, state->MaxContentWidth, sizeof(f32) * state->FlexWeightsCapacity);
            memcpy(newPixelWidths, state->PixelWidths, sizeof(f32) * state->FlexWeightsCapacity);
        }
        for (u32 i = state->FlexWeightsCapacity; i < newCap; i++)
        {
            newWeights[i] = 0.0f;
            newSnap[i] = 0.0f;
            newMaxContent[i] = 0.0f;
            newPixelWidths[i] = 0.0f;
        }
        state->FlexWeights = newWeights;
        state->DragStartWeights = newSnap;
        state->MaxContentWidth = newMaxContent;
        state->PixelWidths = newPixelWidths;
        state->FlexWeightsCapacity = newCap;
    }

    static void PopulateColumnSizes(State* state, const Params& params)
    {
        u32 count = params.ColumnCount;
        for (u32 i = 0; i < count; i++)
        {
            const Column& col = params.Columns[i];
            f32* weight = FindColumnOverride(&state->FlexOverrides, col.ColumnKey);
            f32* pixels = FindColumnOverride(&state->PixelOverrides, col.ColumnKey);
            state->FlexWeights[i] = weight ? *weight : col.FlexWeight;
            state->PixelWidths[i] = pixels ? *pixels : DefaultGridWidthDesign(col);
        }

        if (count != state->LastColumnCount)
        {
            if (state->MaxContentWidth)
            {
                memset(state->MaxContentWidth, 0, sizeof(f32) * state->FlexWeightsCapacity);
            }
            state->LastColumnCount = count;
        }
    }

    static void UpdateActiveResizeDrag(State* state, const Params& params, f32 cellPadH)
    {
        i32 col = state->ResizeDragCol;
        if (col < 0) return;

        if (state->_FrameFixedColumns)
        {
            if (!GetDragState().DragID.IsValid() || col >= (i32)params.ColumnCount || params.Columns[col].SizeKind != ColumnSizeKind::Flex)
            {
                state->ResizeDragCol = -1;
                return;
            }

            i32 dx = GetMousePosition().X - state->ResizeDragStartMouseX;
            f32 newWidthPx = max((f32)MinColumnWidthPx(params.Columns[col]), state->ResizeStartPixelWidthPx + (f32)dx);
            state->PixelWidths[col] = PxToDesign(newWidthPx);
            SyncColumnOverrides(&state->PixelOverrides, params, state->PixelWidths);
            return;
        }

        if (!GetDragState().DragID.IsValid() || col + 1 >= (i32)params.ColumnCount || params.Columns[col].SizeKind != ColumnSizeKind::Flex)
        {
            state->ResizeDragCol = -1;
            return;
        }

        f32 totalVisualPx = state->ResizeLeftStartVisualPx + state->ResizeRightTotalStartVisualPx;
        if (totalVisualPx <= 0.0f || state->ResizeRightTotalStartWeight <= 0.0f) return;

        i32 dx = GetMousePosition().X - state->ResizeDragStartMouseX;
        f32 newLeftVisual = state->ResizeLeftStartVisualPx + (f32)dx;

        u16 minLeft = MinColumnWidthPx(params.Columns[col]);
        f32 minLeftVisual = (f32)minLeft + cellPadH;
        f32 minRightTotal = 0.0f;
        for (u32 r = (u32)col + 1; r < params.ColumnCount; r++)
        {
            if (params.Columns[r].SizeKind == ColumnSizeKind::Flex)
            {
                minRightTotal += (f32)MinColumnWidthPx(params.Columns[r]) + cellPadH;
            }
        }
        newLeftVisual = max(minLeftVisual, min(newLeftVisual, totalVisualPx - minRightTotal));

        f32 leftScale = newLeftVisual / state->ResizeLeftStartVisualPx;
        state->FlexWeights[col] = max(kMinFlexWeight, state->ResizeLeftStartWeight * leftScale);

        f32 rightScale = (totalVisualPx - newLeftVisual) / state->ResizeRightTotalStartVisualPx;
        for (u32 r = (u32)col + 1; r < params.ColumnCount; r++)
        {
            if (params.Columns[r].SizeKind == ColumnSizeKind::Flex)
            {
                state->FlexWeights[r] = max(kMinFlexWeight, state->DragStartWeights[r] * rightScale);
            }
        }

        SyncColumnOverrides(&state->FlexOverrides, params, state->FlexWeights);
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
                f32 contentW = (i < state->FlexWeightsCapacity && state->MaxContentWidth) ? state->MaxContentWidth[i] : 0.0f;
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

        // Distribute the free space exactly the way the layout engine does for
        // FlexGrow children: Bresenham-style error accumulation in child order
        // (see UI::Measure). Any other rounding — per-column floor plus a
        // largest-remainder pass, for instance — hands the leftover pixels to
        // different columns, so the running BoundaryX total slides off the real
        // cell edges and dividers/resize handles no longer line up with the
        // cell backgrounds.
        u32 freeSpace = (u32)max(0.0f, floorf(flexExtra));
        u64 growAccum = 0;
        for (u32 i = 0; i < count; i++)
        {
            if (fixedColumns || params.Columns[i].SizeKind != ColumnSizeKind::Flex) continue;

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
            layout.VisualWidth = layout.ContentWidth + cellPadH;
            layout.MinVisualWidth = layout.MinContentWidth + cellPadH;
            boundaryX += layout.VisualWidth;
            layout.BoundaryX = boundaryX;
        }

        state->ContentWidth = boundaryX;
    }

    void BeginFrame(State* state, ListCore::State* list, const Params& params, f32 outerWidth)
    {
        SArena* frameArena = GetArena();
        SArena* permArena = GetPermanentArena();
        EnsureFlexWeights(state, permArena, params.ColumnCount);

        if (outerWidth <= 0.0f) outerWidth = state->LastOuterWidth;
        state->LastOuterWidth = outerWidth;

        Padding pad = CollectionItemPadding();
        f32 cellPadH = (f32)pad.Left + (f32)pad.Right;
        f32 totalCellPadding = cellPadH * (f32)params.ColumnCount;
        f32 availableWidth = max(0.0f, outerWidth - totalCellPadding);

        Params frameParams = params;
        if (params.ColumnCount > 0)
        {
            auto* columnsCopy = (Column*)SArena_Alloc(frameArena, sizeof(Column) * params.ColumnCount, alignof(Column));
            memcpy(columnsCopy, params.Columns, sizeof(Column) * params.ColumnCount);
            frameParams.Columns = columnsCopy;
        }

        state->_FrameParams = frameParams;
        state->_FrameFixedColumns = (params.ColumnLayout == LayoutMode::Fixed);
        state->_FrameCellPadH = cellPadH;
        state->_FrameColumnCount = params.ColumnCount;
        state->_FrameColumns = params.ColumnCount > 0 ? (ColumnLayout*)SArena_Alloc(frameArena, sizeof(ColumnLayout) * params.ColumnCount, alignof(ColumnLayout)) : nullptr;

        PopulateColumnSizes(state, frameParams);
        UpdateActiveResizeDrag(state, frameParams, cellPadH);
        if (params.ColumnCount > 0) ResolveColumnWidths(state, frameParams, availableWidth, cellPadH);
        else state->ContentWidth = 0.0f;
        ResolveFrozenColumns(state, frameParams);

        state->_FrameMaxContentWidth = params.ColumnCount > 0 ? (f32*)SArena_Alloc(frameArena, sizeof(f32) * params.ColumnCount, alignof(f32)) : nullptr;
        if (state->_FrameMaxContentWidth) memset(state->_FrameMaxContentWidth, 0, sizeof(f32) * params.ColumnCount);
        state->_FrameResizeHandles = params.ColumnCount > 0 ? (ElementID*)SArena_Alloc(frameArena, sizeof(ElementID) * params.ColumnCount, alignof(ElementID)) : nullptr;
        if (state->_FrameResizeHandles) memset(state->_FrameResizeHandles, 0, sizeof(ElementID) * params.ColumnCount);

        state->_FrameHeaderColumn = -1;
        state->_FrameSortChanged = false;
        state->_FrameSortClickedColumn = -1;
        state->_FrameSortClickedDirection = SortDirection::None;
        state->_FrameHeaderRightClicked = false;
        state->ScrollX = ListCore::SettleHorizontal(list, FixedColumns(state) ? state->ContentWidth : 0.0f);
    }

    void EndFrame(State* state)
    {
        if (state->_FrameMaxContentWidth && state->MaxContentWidth)
        {
            u32 colCount = min(state->_FrameColumnCount, state->FlexWeightsCapacity);
            for (u32 i = 0; i < colCount; i++)
            {
                state->MaxContentWidth[i] = max(state->MaxContentWidth[i], state->_FrameMaxContentWidth[i]);
            }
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
            bool canResize = colDef.Resizable && colDef.SizeKind == ColumnSizeKind::Flex && (fixedColumns || params.Columns[col + 1].SizeKind == ColumnSizeKind::Flex);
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
                                                        .SetCursor(Cursor::SizeWE)
                                                        .Layer(Layer::Overlay));

            ElementResult handleResult = ResultFromElement(&handle);
            if (state->_FrameResizeHandles) state->_FrameResizeHandles[col] = handle.ID;

            if (handleResult.DragStarted() && !GetDragState(handle.ID).Cancelled)
            {
                state->ResizeDragCol = (i32)col;
                state->ResizeDragStartMouseX = GetMousePosition().X;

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
                    for (u32 r = col + 1; r < params.ColumnCount; r++)
                    {
                        if (params.Columns[r].SizeKind == ColumnSizeKind::Flex)
                        {
                            state->ResizeRightTotalStartVisualPx += state->_FrameColumns[r].VisualWidth;
                            state->ResizeRightTotalStartWeight += state->FlexWeights[r];
                        }
                    }

                    memcpy(state->DragStartWeights, state->FlexWeights, sizeof(f32) * params.ColumnCount);
                }
            }

            if (!handleResult.MouseDoubleClicked(MouseButton::Left)) continue;

            f32 targetContentPx = state->MaxContentWidth[col];
            if (targetContentPx <= 0.0f) continue;
            targetContentPx = max(targetContentPx, (f32)MinColumnWidthPx(params.Columns[col]));

            if (fixedColumns)
            {
                state->PixelWidths[col] = PxToDesign(targetContentPx);
                SyncColumnOverrides(&state->PixelOverrides, params, state->PixelWidths);
                Runtime::RequestNextFrame(Runtime::FrameReason::Layout);
                continue;
            }

            f32 totalFlexContentPx = 0.0f;
            f32 totalFlexWeight = 0.0f;
            for (u32 r = 0; r < params.ColumnCount; r++)
            {
                if (params.Columns[r].SizeKind == ColumnSizeKind::Flex)
                {
                    totalFlexContentPx += state->_FrameColumns[r].ContentWidth;
                    totalFlexWeight += state->FlexWeights[r];
                }
            }
            if (totalFlexContentPx <= 0.0f || totalFlexWeight <= 0.0f) continue;

            f32 targetWeight = (targetContentPx / totalFlexContentPx) * totalFlexWeight;
            f32 oldWeight = state->FlexWeights[col];
            f32 weightDelta = targetWeight - oldWeight;

            state->FlexWeights[col] = max(kMinFlexWeight, targetWeight);

            f32 otherFlexWeight = totalFlexWeight - oldWeight;
            if (otherFlexWeight > 0.0f)
            {
                for (u32 r = 0; r < params.ColumnCount; r++)
                {
                    if (r == col || params.Columns[r].SizeKind != ColumnSizeKind::Flex) continue;
                    f32 share = state->FlexWeights[r] / otherFlexWeight;
                    state->FlexWeights[r] = max(kMinFlexWeight, state->FlexWeights[r] - weightDelta * share);
                }
            }

            SyncColumnOverrides(&state->FlexOverrides, params, state->FlexWeights);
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
        if (result.MouseClicked(MouseButton::Right))
        {
            state->_FrameHeaderRightClicked = true;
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

        ElementOptions merged = MergeElementOptions(options, cellDefaults);
        ApplyCellColumnLayout(merged, state, (i32)col, state->_FrameHeaderBackground);

        Element& cell = MakeElement<CellResult>(KeyedID(S("__col_hdr"), col), merged);
        cell.DataAs<CellResult>() = { (i32)col, col < params.ColumnCount ? params.Columns[col].ColumnKey : 0, true };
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
        if (col >= 0 && col < (i32)params.ColumnCount && params.Columns[col].Sortable && cellResult.Activated())
        {
            state->_FrameSortChanged = true;
            state->_FrameSortClickedColumn = col;
            state->_FrameSortClickedDirection = NextSortDirection(col, params.SortColumnIndex, params.SortDirection);
        }

        if (cellResult.MouseClicked(MouseButton::Right))
        {
            state->_FrameHeaderRightClicked = true;
        }

        state->_FrameHeaderColumn = -1;
        return cellResult;
    }

    Element& BeginCell(State* state, i32 col, Color opaqueBase, const ElementOptions& options, bool horizontalContent)
    {
        Renderer::TextAlign align = (col >= 0 && col < (i32)state->_FrameColumnCount) ? state->_FrameParams.Columns[col].Alignment : Renderer::TextAlign::MiddleLeft;

        ElementOptions cellDefaults = {};
        cellDefaults.Layout.Height = SizeFill();
        cellDefaults.Layout.Padding = CollectionItemPadding();
        cellDefaults.Layout.JustifyContent = JustifyContent::Center;
        cellDefaults.Layout.AlignItems = (align == Renderer::TextAlign::MiddleRight || align == Renderer::TextAlign::TopRight || align == Renderer::TextAlign::BottomRight) ? AlignItems::End : (align == Renderer::TextAlign::Center || align == Renderer::TextAlign::TopCenter || align == Renderer::TextAlign::BottomCenter) ? AlignItems::Center : AlignItems::Start;
        cellDefaults.Text.Alignment = align;
        cellDefaults.Text.Overflow = Renderer::TextOverflow::Ellipsis;
        cellDefaults.Layout.Overflow = Overflow::Hidden;

        ElementOptions merged = MergeElementOptions(options, cellDefaults);
        if (horizontalContent)
        {
            merged.Layout.Direction = FlexDirection::Row;
            merged.Layout.AlignItems = AlignItems::Center;
            merged.Layout.JustifyContent = JustifyContent::Start;
        }
        ApplyCellColumnLayout(merged, state, col, opaqueBase);

        Element& cell = MakeElement<CellResult>(KeyedID(S("__cell"), (u64)col), merged);
        cell.DataAs<CellResult>() = { col,
            col >= 0 && (u32)col < state->_FrameColumnCount ? state->_FrameParams.Columns[col].ColumnKey : 0, false };
        BeginParent(&cell);
        return cell;
    }

    ElementResult EndCell(State* state, i32 col)
    {
        Element* cell = GetCurrentParent();
        TrackCellContentWidth(state, cell, col);
        EndParent();
        return ResultFromElement(cell);
    }

    void DrawColumnDividers(Rect32 bounds, State* state, f32 viewportShift)
    {
        if (!state || !state->_FrameColumns || state->_FrameColumnCount == 0) return;

        auto& params = state->_FrameParams;
        f32 thickness = params.ColumnDividerThickness;
        Color defaultColor = params.ColumnDividerColor.Or(Chrome::DividerColor());
        if (thickness <= 0.0f || defaultColor.A == 0) return;

        // Flex columns always end flush with the table's own border, so only the
        // interior boundaries get a divider. Fixed columns stop wherever their
        // widths land, so the trailing edge needs one too — it closes the grid
        // and marks the last column's resize handle.
        u32 dividerCount = state->_FrameFixedColumns ? state->_FrameColumnCount : state->_FrameColumnCount - 1;
        if (dividerCount == 0) return;

        // Re-resolve BoundaryX from actual post-layout width so dividers stay
        // aligned with FlexGrow cells even when the container width changes.
        // The element bounds already exclude the scrollbar (it's a sibling),
        // so we only subtract cell padding here. Fixed columns ignore the
        // available width entirely, so this is a no-op for them.
        f32 actualWidth = (f32)(bounds.Right - bounds.Left);
        f32 totalCellPadding = state->_FrameCellPadH * (f32)state->_FrameColumnCount;
        f32 availableWidth = max(0.0f, actualWidth - totalCellPadding);
        ResolveColumnWidths(state, params, availableWidth, state->_FrameCellPadH);

        const Color accent = Theme::GetColor(Theme::ColorToken::Accent);

        for (u32 i = 0; i < dividerCount; i++)
        {
            bool frozen = IsFrozenColumn(state, (i32)i);
            f32 boundaryX = state->_FrameColumns[i].BoundaryX;
            f32 screenX = frozen ? boundaryX : boundaryX - state->ScrollX;
            if (!frozen && screenX < state->_FrameFrozenWidth) continue;

            f32 localX = screenX + viewportShift;
            i32 x0 = bounds.Left + (i32)(localX - thickness / 2.0f + 0.5f);
            i32 x1 = bounds.Left + (i32)(localX + thickness / 2.0f + 0.5f);
            if (x1 <= x0) x1 = x0 + 1;
            if (x1 <= bounds.Left || x0 >= bounds.Right) continue;

            // The handle's divider shows a faint accent under the pointer and the full one in hand.
            Color color = defaultColor;
            const Element* handle = state->_FrameResizeHandles && state->_FrameResizeHandles[i].Value ? GetElement(state->_FrameResizeHandles[i]) : nullptr;
            const f32 engaged = handle ? handle->State.EngagedT() : 0.0f;
            if (engaged > 0.0f) color = Color::Lerp(defaultColor, accent.ScaleAlpha(0.4f + 0.6f * handle->State.ActiveT), engaged);
            Renderer::FillRect({ x0, bounds.Top, x1, bounds.Bottom }, color, 0, 0, 0, 0);
        }
    }

    f32 FrozenShadowFade(const State* state)
    {
        if (!state || state->_FrameFrozenCount == 0) return 0.0f;
        return ListCore::StickyShadowFade(state->ScrollX);
    }

    void DrawFrozenBoundaryShadow(Rect32 bounds, State* state, f32 viewportShift)
    {
        f32 fade = FrozenShadowFade(state);
        if (fade <= 0.0f) return;

        i32 x0 = bounds.Left + (i32)(state->_FrameFrozenWidth + viewportShift);
        i32 x1 = min(x0 + (i32)Sp(ListCore::c_stickyShadowWidthDesign), bounds.Right);
        ListCore::DrawStickyShadow({ x0, bounds.Top, x1, bounds.Bottom }, fade, 0.0f);
    }

    static void RenderHeaderColumnDividers(Element* element)
    {
        auto* state = element->DataAs<OverlayResult>().Grid;
        if (!state) return;
        DrawColumnDividers(element->Geometry.BorderRect, state, state->ScrollX);
        DrawFrozenBoundaryShadow(element->Geometry.BorderRect, state, state->ScrollX);
    }

    void RenderBodyColumnOverlays(Element* element)
    {
        auto* state = element->DataAs<OverlayResult>().Grid;
        if (!state) return;
        Rect32 bounds = element->Geometry.ContentRect;
        DrawColumnDividers(bounds, state);
        DrawFrozenBoundaryShadow(bounds, state, 0.0f);
    }

    void SetViewportWidth(State* state, f32 viewportWidth)
    {
        if (state) state->ViewportWidth = viewportWidth;
    }
    f32 FrozenWidth(const State* state) { return state ? state->_FrameFrozenWidth : 0.0f; }
    bool FixedColumns(const State* state) { return state ? state->_FrameFixedColumns : false; }
    u32 FrozenCount(const State* state) { return state ? state->_FrameFrozenCount : 0; }
    bool SortChanged(const State* state) { return state ? state->_FrameSortChanged : false; }
    i32 SortClickedColumn(const State* state) { return state ? state->_FrameSortClickedColumn : -1; }
    SortDirection SortClickedDirection(const State* state) { return state ? state->_FrameSortClickedDirection : SortDirection::None; }
    bool HeaderRightClicked(const State* state) { return state ? state->_FrameHeaderRightClicked : false; }
}
