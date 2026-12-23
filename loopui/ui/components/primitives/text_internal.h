#pragma once
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/text_core.h"

namespace UI::Internal
{
    bool PrepareLabel(TextResult::Data* data, SString string, const ElementText& text);
    Size32 MeasureLabel(LayoutNode* node, TextResult::Data* data, Constraints constraints);
    void DrawLabel(TextResult::Data* data, const Rect32& rect);

    void TextSliceOf(const TextResult::Data* data, const SChar** outText, u32* outLength);
    Rect32 VisibleClipRect(const Element* element);

    void InitText(TextResult::Data* data, SString frameString, const ElementOptionsData& options, const InheritedStyle* inherited);
    void InitRetainedText(TextResult::Data* data, TextCore::State* retained, const ElementOptionsData& options,
        const InheritedStyle* inherited);
    bool TryReuseTextBlockInPlace(TextResult::Data* slot, SString string, const ElementOptionsData& options,
        const InheritedStyle* inherited, const TextCore::FlattenedSpans& spans);
    TextCore::Block PlaceTextBlock(TextResult::Data* data, const TextCore::FlattenedSpans& spans, const Rect32& content,
        const Rect32* viewport = nullptr);
    Size32 MeasureTextBlock(LayoutNode* node, TextResult::Data* data, const TextCore::FlattenedSpans& spans, Constraints constraints);
    u32 DrawTextBlock(TextResult::Data* data, const TextCore::FlattenedSpans& spans, const Rect32& content, const Rect32& viewport,
        const TextCore::PaintLayers& layers = {});

    void ApplyTextInteractionBehavior(ElementBehaviorOptions* behavior, bool interactive);
    void ApplySelectableTextPointer(Element& element, TextCore::Selection* selection, const ElementResult& result,
        const TextResult::Data* data, const TextCore::Block& block, Point32 mouse);

    struct LinkPress
    {
        Opt<u32> Link = {};
        bool Selected = false;
    };

    Opt<u32> ApplyLinkedTextPointer(Element& element, LinkPress* press, TextCore::Selection* selection, const ElementResult& result,
        const TextResult::Data* data, const TextCore::Block& block, Point32 mouse, Opt<u32> hoveredLink);
    void HandleSelectableTextKeys(TextCore::Selection* selection, const ElementResult& result,
        const TextResult::Data* data, u32 textLength);

    inline i32 LinkStep(const KeyboardOp& op)
    {
        if (op.Kind != KeyboardOpKind::Navigate) return 0;
        const auto& nav = op.Navigate;
        if (nav.DeltaUnit != Input::Unit::Char && nav.DeltaUnit != Input::Unit::Word) return 0;
        return nav.DeltaX ? nav.DeltaX : nav.DeltaY;
    }
}