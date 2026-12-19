#pragma once
#include "loopui/ui/ui.h"
#include "loopui/renderer/icons/icons.h"

namespace UI
{
    using IconId = Icons::Id;

    struct IconOptions : OptionsBase<IconOptions, OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Glyph | OptionCap::Interaction>
    {
        IconOptions() = default;
        explicit IconOptions(const ElementOptionsData& options) : OptionsBase(options) {}
    };

    struct IconResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("icon");
        struct Data
        {
            Icons::Icon Icon = {};
            Color IconColor = {};
            u16 FontSize = 0;
            Renderer::InlineMetrics Metrics = {};
            u32 MetricsGeneration = 0;
            u32 FontGeneration = 0;
            u32 CatalogGeneration = 0;
            bool MetricsResolved = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    IconResult Icon(const SChar* id, Icons::Icon icon, const IconOptions& options = {});
}
