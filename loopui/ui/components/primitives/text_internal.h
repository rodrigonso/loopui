#pragma once
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/text_core.h"

namespace UI::Internal
{
    bool PrepareLabel(TextResult::Data* data, SString string, const ElementText& text);
    Physical::Size MeasureLabel(LayoutNode* node, TextResult::Data* data, Constraints constraints);
    void DrawLabel(TextResult::Data* data, const Physical::Rect& rect);

    void TextSliceOf(const TextResult::Data* data, const SChar** outText, u32* outLength);
    Physical::Rect VisibleClipRect(const Element* element);

    void InitText(TextResult::Data* data, SString frameString, const ElementOptionsData& options, const InheritedStyle* inherited);
    void InitRetainedText(TextResult::Data* data, TextCore::State* retained, const ElementOptionsData& options,
        const InheritedStyle* inherited);
    bool TryReuseTextBlockInPlace(TextResult::Data* slot, SString string, const ElementOptionsData& options,
        const InheritedStyle* inherited, const TextCore::FlattenedSpans& spans);
    TextCore::Block PlaceTextBlock(TextResult::Data* data, const TextCore::FlattenedSpans& spans, const Physical::Rect& content,
        const Physical::Rect* viewport = nullptr);
    Physical::Size MeasureTextBlock(LayoutNode* node, TextResult::Data* data, const TextCore::FlattenedSpans& spans, Constraints constraints);
    u32 DrawTextBlock(TextResult::Data* data, const TextCore::FlattenedSpans& spans, const Physical::Rect& content, const Physical::Rect& viewport,
        const TextCore::PaintLayers& layers = {});

    void ApplyTextInteractionBehavior(ElementBehaviorOptions* behavior, bool interactive);
    void ApplySelectableTextPointer(Element& element, TextCore::Selection* selection, const ElementResult& result,
        const TextResult::Data* data, const TextCore::Block& block, Physical::Point mouse);

    struct LinkPress
    {
        Opt<u32> Link = {};
        bool Selected = false;
    };

    Opt<u32> ApplyLinkedTextPointer(Element& element, LinkPress* press, TextCore::Selection* selection, const ElementResult& result,
        const TextResult::Data* data, const TextCore::Block& block, Physical::Point mouse, Opt<u32> hoveredLink);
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