#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI::Collections
{
    using LabelFn = SString (*)(i64 index, void* context);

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
        u16 PixelWidth = 0;
        u16 GridWidth = 0;
        u16 MinWidth = 0;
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
