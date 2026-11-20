#pragma once
#include "loopui/ui/ui.h"

namespace UI
{
    // JustifyContent places a row's cells when MaxColWidth leaves room beside them,
    // and AlignItems places cells shorter than the tallest in their row.
    struct GridOptions : ElementOptions
    {
        S_UI_INHERITED_TEXT_BUILDERS(GridOptions)
        S_UI_BOX_BUILDERS(GridOptions)
        S_UI_PLACE_BUILDERS(GridOptions)
        S_UI_SURFACE_BUILDERS(GridOptions)
        S_UI_ARRANGE_BUILDERS(GridOptions)
        S_UI_INTERACTION_BUILDERS(GridOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_SIZE_BUILDERS

        // Minimum column width in pixels (auto-fit mode). The grid wraps
        // after as many columns as fit at this basis, and FlexGrow
        // distributes leftover row space evenly. Effective column count
        // is roughly floor((containerWidth + gap) / (MinColWidth + gap)),
        // with a minimum of 1 column.
        //
        // Ignored when `Columns` is non-zero.
        u16 _MinColWidth = 200;

        // Fixed column count. When non-zero, the grid lays out exactly
        // this many columns across the available width (degrading to
        // fewer on very narrow containers where the gap eats too much
        // space). Each child gets a SizePercent basis derived from
        // `Columns`; FlexGrow then distributes leftover row space so
        // cells fill the row exactly.
        //
        // 0 (default) means "use MinColWidth-based auto-fit".
        u8 _Columns = 0;

        // Cap on each cell's main-axis width in pixels, stamped as MaxWidth on cells that set none.
        // 0 (default) means no cap.
        u16 _MaxColWidth = 0;

        // When true, the last row is padded with invisible placeholders, so its cells keep the
        // width of the columns above instead of stretching to fill the row. Useful for matrix-style
        // layouts (e.g., per-core CPU graphs) where consistency across rows matters more than
        // edge-to-edge fill.
        bool _Uniform = false;

        GridOptions& MinColWidth(u16 v)
        {
            _MinColWidth = v;
            return *this;
        }
        GridOptions& Columns(u8 v)
        {
            _Columns = v;
            return *this;
        }
        GridOptions& MaxColWidth(u16 v)
        {
            _MaxColWidth = v;
            return *this;
        }
        GridOptions& Uniform(bool v = true)
        {
            _Uniform = v;
            return *this;
        }
    };

    struct GridResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("grid");
        struct Data
        {
            u16 MinColWidth = 0;
            u16 MaxColWidth = 0;
            u8 Columns = 0;
            bool Uniform = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& BeginGrid(const SChar* id, const GridOptions& options = {});
    GridResult EndGrid();
}
