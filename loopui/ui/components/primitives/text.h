#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI::TextCore
{
    struct State;
    struct Run;
    struct PreparedRange;
    struct CachedLayout;
}

namespace UI
{
    struct TextResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("text");
        struct Data
        {
            Renderer::InlineMetrics Metrics = {};
            bool MetricsResolved = false;
            SString String = {};
            Color TextColor = {};
            const SChar* FontFamily = nullptr;
            u16 FontSize = 0;
            u16 StyleFlags = 0;
            Renderer::TextAlign Align = Renderer::TextAlign::MiddleLeft;
            Renderer::TextOverflow Overflow = Renderer::TextOverflow::Hidden;
            TextCore::Run* LabelRun = nullptr;
            TextCore::PreparedRange* Prepared = nullptr;
            TextCore::CachedLayout* BlockLayout = nullptr;
            TextCore::State* RetainedLines = nullptr;
            u32 LabelEpoch = 0;
            u32 BlockEpoch = 0;
            TextWrap Wrapping = TextWrap::Wrap;
            bool HasHardBreak = false;
            bool HasBreakOpportunity = false;
            bool HasTrailingSpace = false;
            bool Truncated = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    TextResult Text(const SChar* id, SString string, const TextOptions& options = {});
}
