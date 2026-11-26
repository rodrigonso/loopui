#pragma once
#include "loopui/ui/ui.h"

namespace UI
{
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

        u16 _MinColWidth = 200;

        u8 _Columns = 0;

        u16 _MaxColWidth = 0;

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
        static constexpr const SChar* TypeName = LOOPUI_S("grid");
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
