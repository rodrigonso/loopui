#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/platform/icons/icons.h"

namespace UI::TextEdit
{
    struct AffixFit
    {
        u16 FieldPadV;
        Padding Button;
    };
    AffixFit FitAffixButton(Icons::Icon icon, u16 fontSize, ComponentSize fieldSize, ComponentSize buttonSize);

    bool SubmitSurfaces(const TextCore::Config& config, u16 modifiers);
    bool IsEditorActive(ElementID identity);
    TextCore::Palette PaletteFor(Color text);
    void CaptureCaret(SArena* arena, Json::Value* value, const TextCore::Frame& frame);
    f32 ScrollCaretX(f32 caretX, f32 scrollX, f32 contentWidth, f32 viewportWidth);
    void ProcessMouseInput(TextCore::State* state, const ElementResult& result, Element* element, const TextCore::Layout* layout,
        const Rect32& content, f32 scrollX, u32 scrollLine, f32 scrollOffsetY, bool selectLineOnTripleClick);

    struct EditSession
    {
        u64 LastActivityTimeUs = 0;
        u32 LastFrameBuilt = 0;
        u8 WasKeyboardActive : 1 = false;
        u8 AutoFocusApplied : 1 = false;
        u8 FocusRequested : 1 = false;
        u8 FocusSelectAll : 1 = false;
    };
    void BeginEditFrame(EditSession* session);
    void RequestEditFocus(EditSession* session, bool selectAll);
    bool ApplyFocusRequests(EditSession* session, TextCore::State* edit, ElementID target, bool autoFocus);

    struct EditView
    {
        ElementID FocusTarget = {};
        Element* TextElement = nullptr;
        const TextCore::Layout* Layout = nullptr;
        Rect32 TextRect = {};
        f32 ScrollX = 0.0f;
        u32 ScrollLine = 0;
        f32 ScrollOffsetY = 0.0f;
        f32 ViewportHeight = 0.0f;
        bool SelectLineOnTripleClick = false;
    };
    struct EditOutcome
    {
        bool Changed = false;
        bool CaretMoved = false;
    };
    EditOutcome ProcessEditInput(EditSession* session, TextCore::State* edit, const ElementResult& result, const EditView& view);
}
