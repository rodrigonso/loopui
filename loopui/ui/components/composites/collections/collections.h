#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI::Collections
{
    using LabelFn = SString (*)(i64 index, void* context);

    struct RowOptions
    {
        Opt<UI::Padding> Padding = {};
        Opt<UI::BorderRadius> BorderRadius = {};
    };

    struct BodyStyle
    {
        RowOptions Row = {};
        f32 DividerSpacing = 0.0f;
        f32 DividerThickness = 0.0f;
        Opt<Color> DividerColor = {};
        bool AlternatingRows = false;
    };

    template <typename Derived, u32 Caps = OptionCap::Control>
    struct ViewOptions : OptionsBase<Derived, Caps>
    {
        BodyStyle _Body = {};
        bool _Bare = false;

        Derived& Bare(bool v = true) { _Bare = v; return static_cast<Derived&>(*this); }
        Derived& Row(RowOptions row) { _Body.Row = row; return static_cast<Derived&>(*this); }
        Derived& Divider(f32 thickness, Opt<Color> color = {})
        {
            _Body.DividerThickness = thickness;
            _Body.DividerColor = color;
            return static_cast<Derived&>(*this);
        }
        Derived& AlternatingRows(bool v = true) { _Body.AlternatingRows = v; return static_cast<Derived&>(*this); }
    };

    template <typename Derived>
    struct GridOptions : ViewOptions<Derived>
    {
        ElementOptions _Header = {};
        f32 _ColumnDividerThickness = 0.0f;
        Opt<Color> _ColumnDividerColor = {};

        Derived& Header(const ElementOptions& header) { _Header = header; return static_cast<Derived&>(*this); }
        Derived& DividerSpacing(f32 spacing) { this->_Body.DividerSpacing = spacing; return static_cast<Derived&>(*this); }
        Derived& ColumnDivider(f32 thickness, Opt<Color> color = {})
        {
            _ColumnDividerThickness = thickness;
            _ColumnDividerColor = color;
            return static_cast<Derived&>(*this);
        }
    };

    struct ReorderMove
    {
        u64 SourceKey = 0;
        u64 LastSourceKey = 0;
        u64 AnchorKey = 0;
        u8 After : 1 = false;
        u8 Valid : 1 = false;
    };

    enum class ColumnSizeKind : u8
    {
        Flex = 0,
        Pixels,
        Fit
    };

    enum class ColumnLayoutMode : u8
    {
        Flex = 0,
        Fixed
    };

    enum class SortDirection : u8
    {
        None = 0,
        Ascending,
        Descending
    };

    struct Column
    {
        const SChar* Header = nullptr;
        f32 FlexWeight = 1.0f;
        Size PixelWidth = {};
        Size GridWidth = {};
        Size MinWidth = {};
        u32 ColumnKey = 0;
        ColumnSizeKind SizeKind = ColumnSizeKind::Flex;
        Renderer::TextAlign Alignment = Renderer::TextAlign::MiddleLeft;
        u8 Resizable : 1 = true;
        u8 Sortable : 1 = false;
        u8 Hidden : 1 = false;
        ElementOptions HeaderCellOptions = {};
    };

    struct ViewData
    {
        i64 Count = 0;
        i64 FirstVisibleRow = 0;
        i64 LastVisibleRow = 0;
        u64 CursorKey = 0;
        i64 SelectionCount = 0;
    };
}
