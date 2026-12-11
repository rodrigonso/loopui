#include "loopui/pch.h"
#include "loopui/ui/components/primitives/grid.h"
#include "loopui/ui/components/internal/component.h"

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
        Internal::ApplyInheritedStyle(element, opts);
        return element;
    }

    GridResult EndGrid()
    {
        Element* grid = GetCurrentParent();
        auto* data = &grid->DataAs<GridResult>();

        const bool fixedCols = (data->Columns > 0);
        const i32 prevWidth = grid->Geometry.ContentRect.Right - grid->Geometry.ContentRect.Left;
        Size cellBasis;
        if (fixedCols)
        {
            if (prevWidth > 0)
            {
                const i32 totalGap = (i32)grid->Layout.Gap * (i32)(data->Columns - 1);
                const i32 trackWidth = max(1, (prevWidth - totalGap) / (i32)data->Columns);
                cellBasis = SizePixels((u16)min(trackWidth, (i32)UINT16_MAX));
            }
            else
            {
                u16 pct = (u16)(100 / data->Columns);
                if (pct > 1) pct = (u16)(pct - 1);
                cellBasis = SizePercent(pct);
                UI::RequestNextFrame(UI::FrameReason::Layout);
            }
        }
        else
        {
            cellBasis = SizePixels(data->MinColWidth);
        }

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

            child->Layout.Width = cellBasis;

            if (child->Layout.FlexGrow == 0)
            {
                child->Layout.FlexGrow = 1;
            }

            if (child->Layout.Overflow == Overflow::Visible)
            {
                child->Layout.Overflow = Overflow::Hidden;
            }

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
