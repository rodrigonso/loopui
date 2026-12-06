#pragma once
#include "loopui/ui/ui.h"

namespace UI
{
    struct GridOptions : OptionsBase<GridOptions, OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Arrange | OptionCap::InheritedText | OptionCap::Interaction>
    {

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
