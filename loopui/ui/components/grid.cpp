#include "loopui/pch.h"
#include "loopui/ui/components/grid.h"
#include "loopui/ui/components/component.h"

namespace UI
{
    Json::Value GridResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("minColWidth"), Json::MakeNumber(data.MinColWidth));
        Json::ObjectSet(arena, &value, S("maxColWidth"), Json::MakeNumber(data.MaxColWidth));
        Json::ObjectSet(arena, &value, S("columns"), Json::MakeNumber(data.Columns));
        Json::ObjectSet(arena, &value, S("uniform"), Json::MakeBool(data.Uniform));
        return value;
    }

    Element& BeginGrid(const SChar* id, const GridOptions& options)
    {
        // Direction and Wrap are forced: the sizing EndGrid stamps on the cells assumes a
        // horizontal main axis.
        ElementOptions opts = options;
        if (!options.Layout.AlignContent) opts.Layout.AlignContent = AlignContent::Start;
        if (!options.Layout.RowGap) opts.Layout.RowGap = options.Layout.ColumnGap.Or((u16)0);
        if (!options.Layout.Overflow) opts.Layout.Overflow = Overflow::Auto;
        opts.Layout.Direction = FlexDirection::Row;
        opts.Layout.Wrap = true;

        Element& element = MakeElement<GridResult>(id, opts);

        auto* data = &element.DataAs<GridResult>();
        data->MinColWidth = options._MinColWidth;
        data->MaxColWidth = options._MaxColWidth;
        data->Columns = options._Columns;
        data->Uniform = options._Uniform;

        BeginParent(&element);
        // A grid holds the caller's content, which takes its size and text style as a container's does.
        Internal::ApplyInheritedStyle(element, opts);
        return element;
    }

    GridResult EndGrid()
    {
        Element* grid = GetCurrentParent();
        auto* data = &grid->DataAs<GridResult>();

        // Resolve the per-cell main-axis basis once for the whole grid.
        // In Columns mode we use a SizePercent slightly under 100/N so the
        // row gap doesn't push past 100% and trigger an unintended wrap;
        // FlexGrow then distributes the slack so cells fill the row
        // exactly. In auto-fit mode the basis is the pixel MinColWidth.
        const bool fixedCols = (data->Columns > 0);
        Size cellBasis;
        if (fixedCols)
        {
            u16 pct = (u16)(100 / data->Columns);
            if (pct > 1) pct = (u16)(pct - 1);
            cellBasis = SizePercent(pct);
        }
        else
        {
            cellBasis = SizePixels(data->MinColWidth);
        }

        // In Uniform mode, pad the last partial row with invisible
        // placeholders so every row has the same cell count. This ensures
        // FlexGrow distributes space identically across all rows, giving
        // the last row's real cells the same width as full-row cells.
        // Uses previous-frame ContentRect width (Element persists in the
        // pool; Geometry is not cleared in MakeElement). First frame
        // (width==0) skips padding; self-corrects on frame 2.
        if (data->Uniform)
        {
            i32 childCount = 0;
            for (Element* c = FirstChildOf(grid); c; c = NextSiblingOf(c))
            {
                if (c->Layout.Position != Position::Absolute) childCount++;
            }

            i32 cols = 0;
            if (fixedCols)
            {
                cols = data->Columns;
            }
            else
            {
                i32 prevWidth = grid->Geometry.ContentRect.Right - grid->Geometry.ContentRect.Left;
                u16 gap = grid->Layout.Gap;
                if (prevWidth > 0 && data->MinColWidth > 0) cols = max(1, (i32)(prevWidth + gap) / (i32)(data->MinColWidth + gap));
            }

            i32 remainder = (cols > 0 && childCount > 0) ? (childCount % cols) : 0;
            if (remainder != 0)
            {
                i32 placeholders = cols - remainder;
                for (i32 i = 0; i < placeholders; i++)
                {
                    MakeElement(KeyedID(S("__placeholder"), (u64)i), ElementOptions{});
                }
            }
        }

        for (Element* child = FirstChildOf(grid); child != nullptr; child = NextSiblingOf(child))
        {
            if (child->Layout.Position == Position::Absolute) continue;

            // Width: Grid is authoritative about main-axis sizing. We
            // can't reliably distinguish caller-set from default after
            // MakeElement (.Or() defaults erase the .Set signal for
            // Width), so any heuristic would silently break when a
            // sub-component's Options sets a non-default Width. Stamp
            // unconditionally; callers wanting an escape hatch use
            // Position::Absolute (handled above).
            child->Layout.Width = cellBasis;

            // 0 is the resolved default, so it is read as not set by the caller.
            if (child->Layout.FlexGrow == 0)
            {
                child->Layout.FlexGrow = 1;
            }

            // Overflow: the shrink path in the layout engine only engages
            // when Overflow != Visible (see ui.cpp). MakeElement resolves
            // Overflow to a concrete value, so we can't recover caller
            // intent from .Set; instead override the framework default
            // (Visible) and honor any explicit non-Visible choice.
            if (child->Layout.Overflow == Overflow::Visible)
            {
                child->Layout.Overflow = Overflow::Hidden;
            }

            // MaxColWidth: cap post-grow cell width when requested.
            // The resolved unset state is {0, Pixels} (the layout engine
            // ignores pixel maxima of 0) — only stamp the cap when the
            // caller hasn't set MaxWidth themselves.
            if (data->MaxColWidth > 0 && child->Layout.MaxWidth.Kind == SizeKind::Pixels && child->Layout.MaxWidth.Value == 0)
            {
                child->Layout.MaxWidth = SizePixels(data->MaxColWidth);
            }
        }

        if (grid->PushedInheritedStyle) PopInheritedStyle();
        EndParent();
        return MakeResult<GridResult>(ResultFromElement(grid));
    }
}
