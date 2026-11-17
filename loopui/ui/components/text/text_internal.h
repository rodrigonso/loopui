#pragma once
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/text/text_core.h"
#include "loopui/platform/icons/icons.h"

namespace UI::TextInternal
{
    // An outlined single-line field sits in a row of controls, so icon buttons set into it fit
    // inside the control height rather than stretch the frame: the field gives up its vertical
    // insets, down to nothing on the smallest size, and the buttons take whatever padding is left.
    struct AffixFit
    {
        u16 FieldPadV; // the field's top and bottom padding
        Padding Button;
    };
    AffixFit FitAffixButton(Icons::Icon icon, u16 fontSize, ComponentSize fieldSize, ComponentSize buttonSize);

    // A single-line label its owner measures and draws as part of itself, saving the Text element
    // it would otherwise build. `string` must live for the frame. False when the string needs line
    // layout, which only a Text element does.
    bool PrepareLabel(TextResult::Data* data, SString string, const ElementOptions& options);
    Size32 MeasureLabel(LayoutNode* node, TextResult::Data* data, Constraints constraints);
    void DrawLabel(TextResult::Data* data, const Rect32& rect);

    // Release the frame's references on label runs and its wrapped layout states before discarding
    // UI frame data. Label runs themselves outlive the frame; ones unused for a frame are evicted here.
    void ReleaseFrameResources();
    // Release everything text keeps between frames, which every context in the process shares.
    // Called once, at process shutdown.
    void Shutdown();
    bool SubmitSurfaces(const TextCore::Config& config, u16 modifiers);
    bool IsEditorActive(ElementID identity);
    TextCore::Palette PaletteFor(Color text);
    // Writes a field's caret, selectionStart and selectionEnd to its captured data.
    void CaptureCaret(SArena* arena, Json::Value* value, const TextCore::Frame& frame);
    f32 ScrollCaretX(f32 caretX, f32 scrollX, f32 contentWidth, f32 viewportWidth);
    void ProcessMouseInput(TextCore::State* state, const ElementResult& result, Element* element, const TextCore::Layout* layout, const Rect32& content, f32 scrollX, u32 scrollLine, f32 scrollOffsetY, bool selectLineOnTripleClick);
}
