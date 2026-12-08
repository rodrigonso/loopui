#pragma once
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/text_core.h"

namespace UI::Internal
{
    bool PrepareLabel(TextResult::Data* data, SString string, const ElementOptionsData& options);
    Size32 MeasureLabel(LayoutNode* node, TextResult::Data* data, Constraints constraints);
    void DrawLabel(TextResult::Data* data, const Rect32& rect);

    struct TextSpans
    {
        const Renderer::Text::StyleSpan* Styles = nullptr;
        u32 StyleCount = 0;
        const Renderer::Text::PaintSpan* Paints = nullptr;
        u32 PaintCount = 0;
    };

    void InitText(TextResult::Data* data, SString frameString, const ElementOptionsData& options, const InheritedStyle* inherited);
    TextCore::Block PlaceTextBlock(TextResult::Data* data, const TextSpans& spans, const Rect32& content);
    Size32 MeasureTextBlock(LayoutNode* node, TextResult::Data* data, const TextSpans& spans, Constraints constraints);
    u32 DrawTextBlock(TextResult::Data* data, const TextSpans& spans, const Rect32& content, TextCore::LineUnderlay underlay,
        const void* context);
}