#include "loopui/pch.h"
#include "loopui/ui/components/text/text_internal.h"
#include "loopui/ui/components/text/text_editor.h"
#include "loopui/ui/components/scrollbar.h"
#include "loopui/ui/components/scroll_core.h"
#include "loopui/ui/components/text/text_core.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/input/input.h"
#include "loopui/runtime/runtime.h"

namespace UI::TextEditor
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 8);
        Json::ObjectSet(arena, &value, S("value"), CaptureString(arena, TextCore::PeekText(data.Content)));
        TextInternal::CaptureCaret(arena, &value, data.Frame);
        Json::ObjectSet(arena, &value, S("readOnly"), Json::MakeBool(data.ReadOnly));
        Json::ObjectSet(arena, &value, S("lineNumbers"), Json::MakeBool(data.LineNumbers));
        Json::ObjectSet(arena, &value, S("firstVisibleLine"), Json::MakeNumber(data.Frame.ScrollLine));
        Json::ObjectSet(arena, &value, S("scrollOffsetY"), Json::MakeNumber(data.Frame.ScrollOffsetY));
        return value;
    }

    namespace
    {
        constexpr u16 c_minThumbDesign = 24;
        constexpr u16 c_gutterGapDesign = 8;
    }

    struct State
    {
        TextCore::State* Edit = nullptr;

        ScrollCore::State Scroll = {};
        f32 ScrollX = 0.0f;
        f32 ViewportWidth = 0.0f;
        f32 ViewportHeight = 0.0f;
        TextInternal::EditSession Session = {};
        u8 SelectionRequested : 1 = false;
        u8 SelectionFocusRequested : 1 = false;
        u8 RevealSelectionRequested : 1 = false;
        u8 ScrollPastEnd : 1 = true;

        u32 RequestedSelectionStart = 0;
        u32 RequestedSelectionEnd = 0;
        RevealAlignment RequestedRevealAlignment = RevealAlignment::Nearest;
        f32 RevealViewportWidth = -1.0f;
        f32 RevealViewportHeight = -1.0f;
        Viewport FrameViewport = {};

        Element* _FrameOuter = nullptr;
        ElementResult _FrameContentResult = {};
        u8 _FrameChanged : 1 = false;
    };

    State* MakeState(SArena* arena, u32 initialCapacity)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->Edit = TextCore::MakeState(arena,
            { .Interaction = TextCore::Mode::Editable, .InitialCapacity = initialCapacity });
        state->RevealViewportWidth = -1.0f;
        state->RevealViewportHeight = -1.0f;
        state->FrameViewport = {};
        state->ScrollPastEnd = true;
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        TextCore::ReleaseState(state->Edit);
    }

    SString GetText(State* state) { return state ? TextCore::GetText(state->Edit) : SString{}; }

    void SetText(State* state, const SChar* text, u32 length)
    {
        if (!state) return;
        TextCore::SetText(state->Edit, text, length);
        state->Scroll = {};
        state->ScrollX = 0.0f;
        state->SelectionRequested = false;
        state->SelectionFocusRequested = false;
        state->RevealSelectionRequested = false;
        state->RevealViewportWidth = -1.0f;
        state->RevealViewportHeight = -1.0f;
        state->FrameViewport = {};
    }

    void Clear(State* state)
    {
        SetText(state, nullptr, 0);
    }

    Selection GetSelection(State* state)
    {
        if (!state) return {};
        const u32 cursor = TextCore::GetCursor(state->Edit);
        const u32 mark = TextCore::GetMark(state->Edit);
        return { min(cursor, mark), max(cursor, mark) };
    }

    void SelectRange(State* state, u32 start, u32 end, bool focus, RevealAlignment alignment)
    {
        if (!state) return;

        const u32 low = min(start, end);
        const u32 high = max(start, end);
        TextCore::SetSelection(state->Edit, low, high);

        const Selection selection = GetSelection(state);
        state->RequestedSelectionStart = selection.Start;
        state->RequestedSelectionEnd = selection.End;
        state->SelectionRequested = true;
        state->SelectionFocusRequested = focus;
        state->RevealSelectionRequested = true;
        state->RequestedRevealAlignment = alignment;
        state->RevealViewportWidth = -1.0f;
        state->RevealViewportHeight = -1.0f;
    }

    void RequestFocus(State* state, bool selectAll)
    {
        if (state) TextInternal::RequestEditFocus(&state->Session, selectAll);
    }

    bool IsFocused(State* state) { return state && state->Session.WasKeyboardActive; }

    namespace
    {
        struct ViewportResult : ElementResult
        {
            static constexpr const SChar* TypeName = S("textEditorViewport");
            struct Data { ElementID Owner = {}; };
            static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
        };

        Rect32 TextRect(const Rect32& content, f32 gutterWidth)
        {
            Rect32 rect = content;
            rect.Left = content.Left + (i32)gutterWidth;
            return rect;
        }

        ScrollCore::Metrics ScrollMetrics(const State* state)
        {
            const TextCore::Layout* layout = TextCore::GetLayout(state->Edit);
            ScrollCore::Metrics metrics = {};
            if (!layout) return metrics;

            metrics.RowCount = (i64)layout->LineCount;
            metrics.Stride = layout->LineHeight;
            metrics.ViewportExtent = state->ScrollPastEnd
                ? min(state->ViewportHeight, layout->LineHeight) : state->ViewportHeight;
            return metrics;
        }

        ScrollCore::Pt ScrollPt(const State* state)
        {
            const ScrollCore::Metrics metrics = ScrollMetrics(state);
            return ScrollCore::Displayed(metrics, state->Scroll);
        }

        f32 ScrollPixels(const State* state)
        {
            const ScrollCore::Metrics metrics = ScrollMetrics(state);
            return ScrollCore::ToPixels(metrics, ScrollCore::Displayed(metrics, state->Scroll));
        }

        f32 ScrollContentHeight(const State* state)
        {
            const TextCore::Layout* layout = TextCore::GetLayout(state->Edit);
            if (!layout) return 0.0f;

            const f32 document = (f32)layout->LineCount * layout->LineHeight;
            if (!state->ScrollPastEnd) return document;
            const f32 trailing = max(0.0f, state->ViewportHeight - layout->LineHeight);
            return document + trailing;
        }

        void RenderGutter(const Result::Data* d, const TextCore::Layout* layout, const Rect32& content)
        {
            Rect32 gutter = content;
            gutter.Right = content.Left + (i32)d->GutterWidth;

            Renderer::PushClipRect(gutter);
            Renderer::PushMatrix({ 1, 0, 0, 1, 0, -d->Frame.ScrollOffsetY });

            u32 firstLine = 0;
            u32 lastLine = 0;
            TextCore::VisibleLineRange(layout, content, d->Frame.ScrollLine, d->Frame.ScrollOffsetY, true, &firstLine, &lastLine);

            u16 gap = Sp(c_gutterGapDesign);
            for (u32 i = firstLine; i < lastLine; i++)
            {
                bool startsLogicalLine = i == 0 || layout->Lines[i - 1].HardBreak;
                if (startsLogicalLine)
                {
                    SChar text[16] = {};
                    SStr_Format(text, S("%u"), layout->Lines[i].ParagraphIndex + 1);
                    Rect32 row = TextCore::LineRect(content, i, d->Frame.ScrollLine, layout->LineHeight, true);
                    row.Left = gutter.Left;
                    row.Right = gutter.Right - (i32)gap;
                    Renderer::DrawString(SString_FromCStr(GetArena(), text), row, d->GutterColor, layout->FontFamily, layout->FontSize,
                        Renderer::TextAlign::TopRight, Renderer::TextOverflow::Visible, layout->StyleFlags);
                }
            }

            Renderer::PopMatrix();
            Renderer::PopClipRect();
        }

        void RenderEditor(Element* element)
        {
            Element* owner = GetElement(element->DataAs<ViewportResult>().Owner);
            if (!owner || !owner->Is<Result>()) return;
            Result::Data* d = &owner->DataAs<Result>();
            bool isKeyboardActive = TextInternal::IsEditorActive(d->EditorIdentity);
            TextCore::Frame frame = d->Frame;
            frame.Focused = isKeyboardActive;
            if (!frame.Layout) return;

            Rect32 content = element->Geometry.ContentRect;
            if (d->LineNumbers) RenderGutter(d, frame.Layout, content);
            TextCore::Paint(frame, TextRect(content, d->GutterWidth), d->Palette);
        }

        void SetScroll(State* state, ScrollCore::Pt pt)
        {
            const ScrollCore::Metrics metrics = ScrollMetrics(state);
            ScrollCore::SnapTo(metrics, &state->Scroll, pt);
        }

        void ScrollCaretIntoView(State* state, const TextCore::Layout* layout, u32 cursor, bool wraps, bool programmaticReveal, RevealAlignment alignment)
        {
            if (!layout || state->ViewportHeight <= 0.0f) return;

            TextCore::Caret caret = TextCore::CaretFromIndex(layout, cursor);

            const ScrollCore::Pt current = ScrollPt(state);
            const i64 caretLine = (i64)caret.LineIndex;
            const f32 lineHeight = layout->LineHeight;
            const f32 lineTopInView = (f32)(caretLine - current.Idx) * lineHeight - current.Off;

            if (programmaticReveal && alignment == RevealAlignment::Center)
            {
                const f32 targetPixels = (f32)caretLine * lineHeight - (state->ViewportHeight - lineHeight) * 0.5f;
                const ScrollCore::Metrics metrics = ScrollMetrics(state);
                ScrollCore::SnapToPixels(metrics, &state->Scroll, targetPixels);
            }
            else if (programmaticReveal && caretLine == (i64)layout->LineCount - 1)
            {
                SetScroll(state, { caretLine, 0.0f });
            }
            else if (lineTopInView < 0.0f)
            {
                SetScroll(state, { caretLine, 0.0f });
            }
            else if (lineTopInView + lineHeight > state->ViewportHeight)
            {
                SetScroll(state, { caretLine, lineHeight - state->ViewportHeight });
            }

            if (wraps || state->ViewportWidth <= 0.0f)
            {
                state->ScrollX = 0.0f;
                return;
            }

            state->ScrollX = TextInternal::ScrollCaretX(caret.X, state->ScrollX, layout->ContentWidth, state->ViewportWidth);
        }

    }

    Viewport GetViewport(State* state)
    {
        return state ? state->FrameViewport : Viewport{};
    }

    Element& BeginBuild(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!id);
        S_FAIL_IF(!state);
        const u64 frameTimeUs = Runtime::GetFrameTimeUs();

        TextInternal::BeginEditFrame(&state->Session);
        state->ScrollPastEnd = options._ScrollPastEnd;

        auto config = TextCore::GetConfig(state->Edit);
        config.Multiline = true;
        config.ReadOnly = options._ReadOnly;
        config.MaxLength = options._MaxLength;
        TextCore::SetConfig(state->Edit, config);

        ComponentSize specSize = EffectiveComponentSize(options._Size);
        ComponentMetrics metrics = GetComponentMetrics(specSize);
        const SChar* fontFamily = options.Text.FontFamily;
        u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        u16 styleFlags = options.Text.StyleFlags.Or(Renderer::TextStyle_None);

        ElementOptions defaults = Chrome::FieldFrame(specSize, FieldStyle::Outlined)
                                      .Width(SizeFill())
                                      .Height(SizeFill())
                                      .Row()
                                      .Overflow(Overflow::Hidden)
                                      .Padding(metrics.Insets);
        ElementOptions outerOpts = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);
        outerOpts.Behavior.MouseClickable = outerOpts.Behavior.MouseClickable.Or(true);

        outerOpts.Behavior.SuppressHoverOverlay = true;
        outerOpts.Behavior.SuppressPressedOverlay = true;
        Padding textPadding = outerOpts.Layout.Padding.Or(metrics.Insets);
        outerOpts.Layout.Padding = Padding(0);

        Element& outer = MakeElement<Result>(id, outerOpts);
        BeginParent(&outer);

        TextCore::ClampSelection(state->Edit);
        f32 wrapWidth = options._WrapText ? max(0.0f, state->ViewportWidth) : 0.0f;
        const TextCore::Layout* layout =
            TextCore::ResolveLayout(state->Edit, GetArena(), wrapWidth, fontFamily, fontSize, styleFlags);

        f32 gutterWidth = 0.0f;
        if (options._LineNumbers)
        {
            u32 digits = 1;
            for (u32 value = layout->ParagraphCount; value >= 10; value /= 10) digits++;

            SChar sample[16] = {};
            for (u32 i = 0; i < digits; i++) sample[i] = u'0';
            Size16 measured = Renderer::MeasureString(sample, digits, fontFamily, fontSize, styleFlags);
            gutterWidth = (f32)measured.Width + (f32)Sp(c_gutterGapDesign) * 2.0f;
        }

        Result::Data* renderData = &outer.DataAs<Result>();
        *renderData = {};
        renderData->ReadOnly = options._ReadOnly;

        const ScrollCore::Metrics scrollMetrics = ScrollMetrics(state);
        ScrollCore::ClampState(scrollMetrics, &state->Scroll);

        const f32 maxScrollX = options._WrapText ? 0.0f : max(0.0f, layout->ContentWidth - state->ViewportWidth);
        ScrollAxes scrollAxes = ScrollAxes::None;
        if (ScrollCore::ToPixels(scrollMetrics, ScrollCore::MaxPt(scrollMetrics)) > 0.0f) scrollAxes = ScrollAxes::Vertical;
        if (maxScrollX > 0.0f) scrollAxes = scrollAxes | ScrollAxes::Horizontal;

        ElementOptions contentOpts = {};
        contentOpts.Layout.Width = SizeFill();
        contentOpts.Layout.Height = SizeFill();
        contentOpts.Layout.FlexGrow = 1;
        contentOpts.Layout.Padding = textPadding;
        contentOpts.Layout.Overflow = scrollAxes != ScrollAxes::None ? Overflow::Scroll : Overflow::Hidden;
        contentOpts.Behavior.KeyboardActivatable = options.Behavior.KeyboardFocusable.Or(true);
        contentOpts.Behavior.SuppressKeyboardFocusRing = options.Behavior.SuppressKeyboardFocusRing;
        contentOpts.Behavior.MouseClickable = true;
        contentOpts.Behavior.Hoverable = true;
        contentOpts.Behavior.SuppressHoverOverlay = true;
        contentOpts.Behavior.SuppressPressedOverlay = true;
        contentOpts.Style.Cursor = Cursor::IBeam;
        contentOpts.Style.RenderBackground = RenderEditor;
        Element& content = MakeElement<ViewportResult>(S("__te_content"), contentOpts);
        content.DataAs<ViewportResult>().Owner = outer.ID;

        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            if (evt->Kind != EventKind::Scroll || evt->TargetID != content.ID) continue;

            const WheelDelta delta = ResolveWheelDelta(*evt, scrollAxes);
            if (delta.Y != 0.0f)
            {
                if (options._RowSnap)
                {
                    ScrollCore::ApplyDeltaByRows(scrollMetrics, &state->Scroll, delta.Y, true);
                }
                else
                {
                    ScrollCore::ApplyDelta(scrollMetrics, &state->Scroll, delta.Y, evt->ScrollUnit != ::Input::ScrollUnit::Pixel);
                }
            }
            if (delta.X != 0.0f)
            {
                state->ScrollX = max(0.0f, min(state->ScrollX + delta.X, maxScrollX));
                Runtime::RequestNextFrame(Runtime::FrameReason::Input);
            }
            ConsumeEvent(evt);
        }

        if (ScrollCore::Advance(&state->Scroll, GetAnimationRate())) Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
        ReportScrollEnds(&content, ScrollCore::Compare(state->Scroll.Target, {}) <= 0, ScrollCore::Compare(state->Scroll.Target, ScrollCore::MaxPt(scrollMetrics)) >= 0,
            state->ScrollX <= 0.0f, state->ScrollX >= maxScrollX);

        ElementResult contentResult = ResultFromElement(&content);

        TextInternal::ApplyFocusRequests(&state->Session, state->Edit, content.ID, options._AutoFocus);

        if (state->SelectionRequested)
        {
            TextCore::SetSelection(state->Edit, state->RequestedSelectionStart, state->RequestedSelectionEnd);
            if (state->SelectionFocusRequested)
            {
                SetKeyboardFocus(content.ID, KeyboardFocusState::Active);
                state->Session.LastActivityTimeUs = frameTimeUs;
            }
            state->SelectionRequested = false;
            state->SelectionFocusRequested = false;
        }

        const ScrollCore::Pt pt = ScrollPt(state);
        TextInternal::EditView view = {};
        view.FocusTarget = content.ID;
        view.TextElement = &content;
        view.Layout = layout;
        view.TextRect = TextRect(content.Geometry.ContentRect, gutterWidth);
        view.ScrollX = state->ScrollX;
        view.ScrollLine = (u32)pt.Idx;
        view.ScrollOffsetY = pt.Off;
        view.ViewportHeight = state->ViewportHeight;
        view.SelectLineOnTripleClick = true;
        const TextInternal::EditOutcome outcome = TextInternal::ProcessEditInput(&state->Session, state->Edit, contentResult, view);
        const bool changed = outcome.Changed;

        if (changed) layout = TextCore::ResolveLayout(state->Edit, GetArena(), wrapWidth, fontFamily, fontSize, styleFlags);
        u32 cursor = TextCore::GetCursor(state->Edit);
        u32 mark = TextCore::GetMark(state->Edit);

        if (outcome.CaretMoved || state->RevealSelectionRequested)
        {
            ScrollCaretIntoView(state, layout, cursor, options._WrapText, state->RevealSelectionRequested, state->RevealSelectionRequested ? state->RequestedRevealAlignment : RevealAlignment::Nearest);
            state->Session.LastActivityTimeUs = frameTimeUs;
        }

        renderData->EditorIdentity = content.ID;
        renderData->GutterColor = Theme::GetColor(Theme::ColorToken::TextSecondary);
        renderData->GutterWidth = gutterWidth;
        renderData->LineNumbers = options._LineNumbers;

        renderData->Frame.Layout = layout;
        TextCore::NotePainted(state->Edit);
        renderData->Content = state->Edit;
        renderData->Frame.Cursor = cursor;
        renderData->Frame.Mark = mark;
        renderData->Frame.Placeholder = CopyFrameText(options._Placeholder);
        renderData->Frame.ScrollX = state->ScrollX;
        {
            const ScrollCore::Pt framePt = ScrollPt(state);
            renderData->Frame.ScrollLine = (u32)max(0LL, framePt.Idx);
            renderData->Frame.ScrollOffsetY = framePt.Off;
            state->FrameViewport = {
                .FirstVisibleLine = renderData->Frame.ScrollLine,
                .ScrollOffsetY = renderData->Frame.ScrollOffsetY,
                .LineHeight = layout->LineHeight,
            };
        }
        renderData->Frame.LastActivityTimeUs = state->Session.LastActivityTimeUs;
        renderData->Frame.Multiline = true;

        renderData->Palette = TextInternal::PaletteFor(options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::Text)));

        Rect32 textBox = TextRect(content.Geometry.ContentRect, gutterWidth);
        state->ViewportWidth = (f32)(textBox.Right - textBox.Left);
        state->ViewportHeight = (f32)(textBox.Bottom - textBox.Top);

        if (state->RevealSelectionRequested)
        {
            const bool viewportMeasured = state->ViewportWidth > 0.0f && state->ViewportHeight > 0.0f;
            const bool viewportUnchanged = state->ViewportWidth == state->RevealViewportWidth && state->ViewportHeight == state->RevealViewportHeight;
            if (viewportMeasured && viewportUnchanged)
            {
                state->RevealSelectionRequested = false;
            }
            else if (!viewportUnchanged)
            {
                state->RevealViewportWidth = state->ViewportWidth;
                state->RevealViewportHeight = state->ViewportHeight;
                Runtime::RequestNextFrame(Runtime::FrameReason::Layout);
            }
        }

        ScrollbarResult scrollbarResult = Scrollbar(S("__te_scrollbar"), ScrollbarParams{
                                                                             .ViewportExtent = state->ViewportHeight,
                                                                             .ContentExtent = ScrollContentHeight(state),
                                                                             .ScrollPixels = ScrollPixels(state),
                                                                             .MinThumbDesign = c_minThumbDesign,
                                                                         });
        if (scrollbarResult.Changed)
        {
            const ScrollCore::Metrics updatedMetrics = ScrollMetrics(state);
            if (options._RowSnap)
            {
                ScrollCore::SnapTo(updatedMetrics, &state->Scroll,
                    ScrollCore::AlignToRow(updatedMetrics, ScrollCore::FromPixels(updatedMetrics, scrollbarResult.ScrollPixels)));
            }
            else
            {
                ScrollCore::SnapToPixels(updatedMetrics, &state->Scroll, scrollbarResult.ScrollPixels);
            }
            const ScrollCore::Pt updatedPt = ScrollPt(state);
            renderData->Frame.ScrollLine = (u32)max(0LL, updatedPt.Idx);
            renderData->Frame.ScrollOffsetY = updatedPt.Off;
            state->FrameViewport.FirstVisibleLine = renderData->Frame.ScrollLine;
            state->FrameViewport.ScrollOffsetY = renderData->Frame.ScrollOffsetY;
        }

        state->_FrameOuter = &outer;
        state->_FrameContentResult = contentResult;
        state->_FrameChanged = changed;

        return outer;
    }

    Result EndBuild(State* state)
    {
        S_FAIL_IF(!state);
        S_FAIL_IF(!state->_FrameOuter);

        Element& outer = *state->_FrameOuter;
        ElementResult contentResult = state->_FrameContentResult;
        bool changed = state->_FrameChanged;

        state->_FrameOuter = nullptr;

        EndParent();

        Result result = MakeResult<Result>(contentResult, &outer);
        result.Box = ResultFromElement(&outer).Box;
        result.Changed = changed;
        return result;
    }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        BeginBuild(id, state, options);
        return EndBuild(state);
    }
}
