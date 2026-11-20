#pragma once
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/text/text_core.h"
#include "loopui/platform/icons/icons.h"

namespace UI::TextInternal
{
    struct AffixFit
    {
        u16 FieldPadV;
        Padding Button;
    };
    AffixFit FitAffixButton(Icons::Icon icon, u16 fontSize, ComponentSize fieldSize, ComponentSize buttonSize);

    bool PrepareLabel(TextResult::Data* data, SString string, const ElementOptions& options);
    Size32 MeasureLabel(LayoutNode* node, TextResult::Data* data, Constraints constraints);
    void DrawLabel(TextResult::Data* data, const Rect32& rect);

    // Release the frame's references on label runs and its wrapped layout states before discarding
    // UI frame data. Label runs themselves outlive the frame; ones unused for a frame are evicted here.
    void ReleaseFrameResources();
    void Shutdown();
    bool SubmitSurfaces(const TextCore::Config& config, u16 modifiers);
    bool IsEditorActive(ElementID identity);
    TextCore::Palette PaletteFor(Color text);
    void CaptureCaret(SArena* arena, Json::Value* value, const TextCore::Frame& frame);
    f32 ScrollCaretX(f32 caretX, f32 scrollX, f32 contentWidth, f32 viewportWidth);
    void ProcessMouseInput(TextCore::State* state, const ElementResult& result, Element* element, const TextCore::Layout* layout, const Rect32& content, f32 scrollX, u32 scrollLine, f32 scrollOffsetY, bool selectLineOnTripleClick);
}
