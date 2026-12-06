#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/renderer/text_shaper.h"

namespace UI::TextCore
{
    struct State;
    struct Run;
    struct PreparedRange;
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
            TextCore::State* Lines = nullptr;
            u32 LabelEpoch = 0;
            TextWrap Wrapping = TextWrap::Wrap;
            bool HasHardBreak = false;
            bool Truncated = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    TextResult Text(const SChar* id, SString string, const TextOptions& options = {});

    namespace Internal
    {
        bool PrepareLabel(TextResult::Data* data, SString string, const ElementOptions& options);
        Size32 MeasureLabel(LayoutNode* node, TextResult::Data* data, Constraints constraints);
        void DrawLabel(TextResult::Data* data, const Rect32& rect);
    }
}
