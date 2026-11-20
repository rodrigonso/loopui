#pragma once
#include "loopui/ui/ui.h"
#include "loopui/platform/icons/icons.h"

namespace UI
{
    using IconId = Icons::Id;

    // An icon is a glyph: it has a colour and a size, and none of the rest of a run of text.
    struct IconOptions : ElementOptions
    {
        S_UI_NO_FACE_BUILDERS
        S_UI_NO_PARAGRAPH_BUILDERS
        S_UI_BOX_BUILDERS(IconOptions)
        S_UI_PLACE_BUILDERS(IconOptions)
        S_UI_SURFACE_BUILDERS(IconOptions)
        S_UI_GLYPH_BUILDERS(IconOptions)
        S_UI_INTERACTION_BUILDERS(IconOptions)
        S_UI_NO_FLOW_BUILDERS
        S_UI_NO_SIZE_BUILDERS

        IconOptions() = default;
        explicit IconOptions(const ElementOptions& options) { static_cast<ElementOptions&>(*this) = options; }
    };

    struct IconResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("icon");
        struct Data
        {
            Icons::Icon Icon = {};
            Color IconColor = {};
            u16 FontSize = 0;
            // Data lasts from frame to frame, so the metrics do too, until the icon, its size or
            // the fonts it was measured with change.
            Renderer::InlineMetrics Metrics = {};
            u32 MetricsGeneration = 0;
            u32 FontGeneration = 0;
            bool MetricsResolved = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    IconResult Icon(const SChar* id, Icons::Icon icon, const IconOptions& options = {});
}
