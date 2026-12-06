#include "loopui/pch.h"
#include "loopui/ui/components/internal/text_edit.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI::TextEdit
{
    AffixFit FitAffixButton(Icons::Icon icon, u16 fontSize, ComponentSize fieldSize, ComponentSize buttonSize)
    {
        const Renderer::InlineMetrics metrics = Renderer::MeasureIcon(icon, fontSize);
        const u16 controlHeight = (u16)(ComputeControlHeightNoBorder(fieldSize) + (f32)c_controlBorderFrame + 0.5f);
        const u16 button = (u16)(metrics.LineBox.Height + c_controlBorderFrame);
        const u16 room = controlHeight > button + c_controlBorderFrame ? (u16)(controlHeight - button - c_controlBorderFrame) : (u16)0;

        AffixFit fit = {};
        fit.FieldPadV = min(Sp(Theme::Spacing::XXS), (u16)(room / 2u));
        const u16 contentBox =
            controlHeight > c_controlBorderFrame + 2u * fit.FieldPadV ? (u16)(controlHeight - c_controlBorderFrame - 2u * fit.FieldPadV) : (u16)0;
        fit.Button = FitAffixPadding(metrics.Natural.Width, metrics.LineBox.Height, ComponentPadding(buttonSize).Top, contentBox);
        return fit;
    }

    bool SubmitSurfaces(const TextCore::Config& config, u16 modifiers)
    {
        return !config.Multiline || config.Interaction != TextCore::Mode::Editable || config.ReadOnly
            || (modifiers & (::Input::Modifier::Control | ::Input::Modifier::Super));
    }

    bool IsEditorActive(ElementID identity)
    {
        const KeyboardFocusInfo focus = GetKeyboardFocus();
        return focus.TargetID == identity && focus.State == KeyboardFocusState::Active;
    }

    TextCore::Palette PaletteFor(Color text)
    {
        return { text, Theme::GetColor(Theme::ColorToken::TextMuted),
            Theme::GetColor(Theme::ColorToken::Selection), Theme::GetColor(Theme::ColorToken::Text) };
    }

    void CaptureCaret(SArena* arena, Json::Value* value, const TextCore::Frame& frame)
    {
        const bool selection = frame.Cursor != frame.Mark;
        Json::ObjectSet(arena, value, S("caret"), Json::MakeNumber(frame.Cursor));
        Json::ObjectSet(arena, value, S("selectionStart"), selection ? Json::MakeNumber(min(frame.Cursor, frame.Mark)) : Json::MakeNull());
        Json::ObjectSet(arena, value, S("selectionEnd"), selection ? Json::MakeNumber(max(frame.Cursor, frame.Mark)) : Json::MakeNull());
    }

    f32 ScrollCaretX(f32 caretX, f32 scrollX, f32 contentWidth, f32 viewportWidth)
    {
        if (viewportWidth <= 0.0f || contentWidth <= viewportWidth) return 0.0f;
        const f32 margin = min(viewportWidth * 0.1f, 20.0f);
        if (caretX - scrollX < margin) scrollX = caretX - margin;
        if (caretX - scrollX > viewportWidth - margin) scrollX = caretX - viewportWidth + margin;
        return max(0.0f, min(scrollX, contentWidth - viewportWidth));
    }

    void ProcessMouseInput(TextCore::State* edit, const ElementResult& result, Element* element, const TextCore::Layout* layout,
        const Rect32& content, f32 scrollX, u32 scrollLine, f32 scrollOffsetY, bool selectLineOnTripleClick)
    {
        if (!layout) return;
        const auto hitTest = [&]() -> u32
        {
            const Point32 mouse = GetMousePositionInScrollSpace(element);
            const f32 relativeX = max((f32)(mouse.X - content.Left) + scrollX, 0.0f);
            const f32 relativeY = (f32)(mouse.Y - content.Top) + scrollOffsetY;
            if (layout->LineCount == 0 || layout->LineHeight <= 0.0f) return 0;
            i64 line = (i64)scrollLine + (i64)floorf(relativeY / layout->LineHeight);
            line = max((i64)0, min(line, (i64)layout->LineCount - 1));
            return TextCore::IndexFromLineX(layout, (u32)line, relativeX);
        };
        if (result.MouseTripleClicked(::Input::PointerButton::Left))
        {
            if (selectLineOnTripleClick)
            {
                const u32 line = TextCore::LineIndexFromIndex(layout, hitTest());
                TextCore::SetSelection(edit, TextCore::LineEnd(layout, line), TextCore::LineStart(layout, line));
            }
            else TextCore::SelectAll(edit);
        }
        else if (result.MouseDoubleClicked(::Input::PointerButton::Left))
            TextCore::SelectWordAt(edit, hitTest());
        else if (result.Flags & LeftPressed)
            TextCore::PlaceCursor(edit, hitTest(), (result.Modifiers & ::Input::Modifier::Shift) != 0);

        if ((result.Flags & LeftDragging) && !(result.Flags & LeftPressed))
            TextCore::PlaceCursor(edit, hitTest(), true);
    }

    void BeginEditFrame(EditSession* session)
    {
        const u32 frame = GetCurrentFrame();
        if (session->LastFrameBuilt + 1 < frame)
        {
            session->AutoFocusApplied = false;
            session->WasKeyboardActive = false;
        }
        session->LastFrameBuilt = frame;
    }

    void RequestEditFocus(EditSession* session, bool selectAll)
    {
        session->FocusRequested = true;
        session->FocusSelectAll = selectAll;
    }

    bool ApplyFocusRequests(EditSession* session, TextCore::State* edit, ElementID target, bool autoFocus)
    {
        const bool requested = session->FocusRequested;
        if (requested)
        {
            SetKeyboardFocus(target, KeyboardFocusState::Active);
            const u32 length = TextCore::GetText(edit).Data->Length;
            TextCore::SetSelection(edit, length, session->FocusSelectAll ? 0 : length);
            session->LastActivityTimeUs = UI::GetFrameTimeUs();
            session->FocusRequested = false;
            session->FocusSelectAll = false;
        }
        if (autoFocus && !session->AutoFocusApplied)
        {
            SetKeyboardFocus(target, KeyboardFocusState::Active);
            session->AutoFocusApplied = true;
        }
        return requested;
    }

    EditOutcome ProcessEditInput(EditSession* session, TextCore::State* edit, const ElementResult& result, const EditView& view)
    {
        const u64 now = UI::GetFrameTimeUs();
        if (result.Flags & (LeftPressed | KeyboardPressed))
        {
            SetKeyboardFocus(view.FocusTarget, KeyboardFocusState::Active);
            session->LastActivityTimeUs = now;
        }

        const u32 previousCursor = TextCore::GetCursor(edit);
        const u32 previousMark = TextCore::GetMark(edit);
        EditOutcome outcome = {};

        if (result.Flags & (LeftPressed | LeftDragging | LeftDoubleClicked | LeftTripleClicked))
        {
            ProcessMouseInput(edit, result, view.TextElement, view.Layout, view.TextRect, view.ScrollX, view.ScrollLine, view.ScrollOffsetY,
                view.SelectLineOnTripleClick);
        }

        if (result.IsKeyboardActive())
        {
            TextCore::LineContext lines = {};
            lines.Layout = view.Layout;
            lines.ViewportHeight = view.ViewportHeight;
            const bool insertLineBreak = result.Submitted && !SubmitSurfaces(TextCore::GetConfig(edit), result.SubmitModifiers);
            outcome.Changed = TextCore::ProcessKeyboard(edit, result, lines, GetArena(), insertLineBreak);
        }

        outcome.CaretMoved = outcome.Changed || TextCore::GetCursor(edit) != previousCursor || TextCore::GetMark(edit) != previousMark;
        const bool active = IsEditorActive(view.FocusTarget);
        if (outcome.CaretMoved || !SString_IsEmpty(result.Text) || (active && !session->WasKeyboardActive))
        {
            session->LastActivityTimeUs = now;
        }
        session->WasKeyboardActive = active;
        return outcome;
    }
}
