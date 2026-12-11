#include "loopui/pch.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/scrollbar.h"
#include "loopui/ui/components/internal/scroll_core.h"
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/input/input.h"

namespace UI::TextEditor
{
    static_assert(BufferReserve == TextCore::DocumentBufferReserve);

    struct Result::Data
    {
        TextCore::EditRenderData Edit = {};
        Color GutterColor = {};
        f32 GutterWidth = 0.0f;
        u16 GutterRightPad = 0;
        ValidationState Status = ValidationState::None;
        bool LineNumbers = false;
    };

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 9);
        TextCore::CaptureEditData(arena, &value, data.Edit);
        Json::ObjectSet(arena, &value, S("lineNumbers"), Json::MakeBool(data.LineNumbers));
        Json::ObjectSet(arena, &value, S("firstVisibleLine"), Json::MakeNumber(data.Edit.Frame.ScrollLine));
        Json::ObjectSet(arena, &value, S("scrollOffsetY"), Json::MakeNumber(data.Edit.Frame.ScrollOffsetY));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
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
        TextCore::EditSession Session = {};
        u8 SelectionRequested : 1 = false;
        u8 SelectionFocusRequested : 1 = false;
        u8 RevealSelectionRequested : 1 = false;
        u8 ScrollPastEnd : 1 = true;

        u32 RequestedSelectionStart = 0;
        u32 RequestedSelectionEnd = 0;
        RevealAlignment RequestedRevealAlignment = RevealAlignment::Nearest;
        f32 RevealViewportWidth = -1.0f;
        f32 RevealViewportHeight = -1.0f;
        ViewportInfo FrameViewport = {};

        Element* _FrameOuter = nullptr;
        ElementResult _FrameContentResult = {};
        u8 _FrameChanged : 1 = false;
    };

    namespace
    {
        void DestroyState(State* state) { TextCore::ReleaseState(state->Edit); }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::TextEditor::State");
    }

    State* MakeState(u32 initialCapacity)
    {
        State* state = g_statePool.Alloc();
        state->Edit = TextCore::MakeState(
            { .Editable = true, .InitialCapacity = initialCapacity });
        state->RevealViewportWidth = -1.0f;
        state->RevealViewportHeight = -1.0f;
        state->FrameViewport = {};
        state->ScrollPastEnd = true;
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    SString Text(State* state) { return state ? TextCore::GetText(state->Edit) : SString{}; }

    void SetText(State* state, const SChar* text, u32 length)
    {
        if (!state) return;
        TextCore::SetText(state->Edit, text, length);
        TextCore::SetSelection(state->Edit, 0, 0);
        state->Scroll = {};
        state->ScrollX = 0.0f;
        state->SelectionRequested = false;
        state->SelectionFocusRequested = false;
        state->RevealSelectionRequested = false;
        state->RevealViewportWidth = -1.0f;
        state->RevealViewportHeight = -1.0f;
        state->FrameViewport = {};
    }

    bool ReplaceRange(State* state, u32 start, u32 end, const SChar* text, u32 length)
    {
        if (!state) return false;
        return TextCore::ReplaceRange(state->Edit, start, end, text, length);
    }

    void Clear(State* state)
    {
        SetText(state, nullptr, 0);
    }

    namespace
    {
        bool IsWordChar(SChar c)
        {
            return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || c == u'_';
        }

        bool MatchesAt(const SChar* buf, u32 len, u32 at, const SChar* query, u32 queryLen, const FindOptions& options)
        {
            if (at + queryLen > len) return false;
            if (!SStr_EqualsCounted(buf + at, queryLen, query, queryLen, options.CaseSensitive)) return false;
            if (options.WholeWord)
            {
                if (at > 0 && IsWordChar(buf[at - 1])) return false;
                if (at + queryLen < len && IsWordChar(buf[at + queryLen])) return false;
            }
            return true;
        }
    }

    Match FindNext(const State* state, const SChar* query, u32 queryLength, u32 fromOffset, const FindOptions& options)
    {
        if (!state || !query || queryLength == 0) return {};
        const SString text = TextCore::PeekText(state->Edit);
        const u32 len = text.Data ? text.Data->Length : 0;
        if (queryLength > len) return {};
        const SChar* buf = SString_Cstr(text);
        const u32 maxStart = len - queryLength;
        const u32 start = min(fromOffset, len);

        for (u32 i = start; i <= maxStart; ++i)
        {
            if (MatchesAt(buf, len, i, query, queryLength, options)) return { i, i + queryLength, true };
        }
        if (options.WrapAround)
        {
            const u32 wrapEnd = min(start, maxStart + 1);
            for (u32 i = 0; i < wrapEnd; ++i)
            {
                if (MatchesAt(buf, len, i, query, queryLength, options)) return { i, i + queryLength, true };
            }
        }
        return {};
    }

    Match FindPrevious(const State* state, const SChar* query, u32 queryLength, u32 fromOffset, const FindOptions& options)
    {
        if (!state || !query || queryLength == 0) return {};
        const SString text = TextCore::PeekText(state->Edit);
        const u32 len = text.Data ? text.Data->Length : 0;
        if (queryLength > len) return {};
        const SChar* buf = SString_Cstr(text);
        const u32 maxStart = len - queryLength;
        const u32 limit = min(fromOffset, len);

        if (limit >= queryLength)
        {
            const u32 first = min(limit - queryLength, maxStart);
            for (u32 i = first + 1; i > 0; --i)
            {
                const u32 at = i - 1;
                if (MatchesAt(buf, len, at, query, queryLength, options)) return { at, at + queryLength, true };
            }
        }
        if (options.WrapAround)
        {
            const u32 stop = limit >= queryLength ? min(limit - queryLength, maxStart) + 1 : 0;
            for (u32 i = maxStart + 1; i > stop; --i)
            {
                const u32 at = i - 1;
                if (MatchesAt(buf, len, at, query, queryLength, options)) return { at, at + queryLength, true };
            }
        }
        return {};
    }

    u32 CountMatches(const State* state, const SChar* query, u32 queryLength, const FindOptions& options)
    {
        if (!state || !query || queryLength == 0) return 0;
        FindOptions noWrap = options;
        noWrap.WrapAround = false;
        u32 count = 0;
        u32 pos = 0;
        while (true)
        {
            const Match m = FindNext(state, query, queryLength, pos, noWrap);
            if (!m.Found) break;
            count++;
            pos = m.End;
        }
        return count;
    }

    u32 ReplaceAll(State* state, const SChar* query, u32 queryLength, const SChar* replacement, u32 replacementLength,
        const FindOptions& options)
    {
        if (!state || !query || queryLength == 0 || (replacementLength > 0 && !replacement)) return 0;
        const SString text = TextCore::PeekText(state->Edit);
        const u32 len = text.Data ? text.Data->Length : 0;
        if (queryLength > len) return 0;
        const SChar* buf = SString_Cstr(text);

        FindOptions noWrap = options;
        noWrap.WrapAround = false;

        u32 count = 0;
        u32 firstStart = 0;
        u32 lastEnd = 0;
        for (u32 pos = 0;;)
        {
            const Match m = FindNext(state, query, queryLength, pos, noWrap);
            if (!m.Found) break;
            if (count == 0) firstStart = m.Start;
            lastEnd = m.End;
            count++;
            pos = m.End;
        }
        if (count == 0) return 0;

        const u64 spanLen = (u64)(lastEnd - firstStart);
        const u64 outLen64 = spanLen - (u64)count * queryLength + (u64)count * replacementLength;
        if (outLen64 > UINT32_MAX) return 0;
        const u32 outLen = (u32)outLen64;

        const SArenaTemp scratch = SArena_BeginScratch();
        SChar* out = outLen > 0 ? SArena_PushArray<SChar>(scratch.Arena, outLen) : nullptr;
        u32 write = 0;
        u32 cursor = firstStart;
        for (u32 n = 0; n < count; ++n)
        {
            const Match m = FindNext(state, query, queryLength, cursor, noWrap);
            if (m.Start > cursor)
            {
                const u32 gap = m.Start - cursor;
                memcpy(out + write, buf + cursor, gap * sizeof(SChar));
                write += gap;
            }
            if (replacementLength > 0)
            {
                memcpy(out + write, replacement, replacementLength * sizeof(SChar));
                write += replacementLength;
            }
            cursor = m.End;
        }
        const bool ok = ReplaceRange(state, firstStart, lastEnd, out, outLen);
        SArena_EndScratch(scratch);
        return ok ? count : 0;
    }

    u64 Revision(const State* state)
    {
        return state ? TextCore::GetRevision(state->Edit) : 0;
    }

    SelectionRange Selection(const State* state)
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

        const SelectionRange selection = Selection(state);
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
        if (state) TextCore::RequestEditFocus(&state->Session, selectAll);
    }

    bool IsFocused(const State* state) { return state && state->Session.WasKeyboardActive; }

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

        void RenderGutter(const Result::Data* d, const Rect32& content)
        {
            const TextCore::Layout* layout = d->Edit.Frame.Layout;
            Rect32 gutter = content;
            gutter.Right = content.Left + (i32)d->GutterWidth;

            Renderer::PushClipRect(gutter);
            Renderer::PushMatrix({ 1, 0, 0, 1, 0, -d->Edit.Frame.ScrollOffsetY });

            const TextCore::Block block = TextCore::FrameBlock(d->Edit.Frame, content);
            u32 firstLine = 0;
            u32 lastLine = 0;
            TextCore::VisibleLines(block, &firstLine, &lastLine);

            for (u32 i = firstLine; i < lastLine; i++)
            {
                bool startsLogicalLine = i == 0 || layout->Lines[i - 1].HardBreak;
                if (startsLogicalLine)
                {
                    SChar text[16] = {};
                    SStr_Format(text, S("%u"), layout->Lines[i].ParagraphIndex + 1);
                    Rect32 row = TextCore::LineRect(block, i);
                    row.Left = gutter.Left;
                    row.Right = gutter.Right - (i32)d->GutterRightPad;
                    Renderer::DrawString(SString_FromCStr(GetArena(), text), row, d->GutterColor, layout->Font,
                        Renderer::TextAlign::MiddleRight, Renderer::TextOverflow::Visible);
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
            if (!d->Edit.Frame.Layout) return;

            Rect32 content = element->Geometry.ContentRect;
            Rect32 fullWidth = element->Geometry.PaddingRect;
            Rect32 bandBounds = { fullWidth.Left, content.Top, fullWidth.Right, content.Bottom };
            TextCore::PaintLineBands(d->Edit, bandBounds, content);
            if (d->LineNumbers) RenderGutter(d, content);
            TextCore::PaintEditContent(d->Edit, TextRect(content, d->GutterWidth));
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

            state->ScrollX = TextCore::ScrollCaretX(caret.X, state->ScrollX, layout->ContentWidth, state->ViewportWidth);
        }

    }

    ViewportInfo Viewport(const State* state)
    {
        return state ? state->FrameViewport : ViewportInfo{};
    }

    Element& Begin(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!id);
        S_FAIL_IF(!state);
        const u64 frameTimeUs = UI::GetFrameTimeUs();

        TextCore::BeginEditFrame(&state->Session, state->Edit, true, options._ReadOnly, false, options._MaxLength);
        state->ScrollPastEnd = options._ScrollPastEnd;

        ComponentSize specSize = EffectiveComponentSize(options._Size);
        ComponentMetrics metrics = GetComponentMetrics(specSize);
        const ElementText mergedText = IsComponentPart(id) ? options.Text : options.Text.WithDefaults(GetInheritedStyle().Text);
        const Renderer::FontSpec font = mergedText.ToFontSpec((u16)Theme::FontSize());
        const u8 decorations = options.Text.ResolvedDecorations();
        f32 lineHeightOverride = 0.0f;
        const UI::LineHeight resolvedLineHeight = mergedText.ResolvedLineHeight();
        if (resolvedLineHeight.IsSet())
        {
            const f32 naturalLineHeight = Renderer::MeasureFontMetrics(font).LineHeight;
            lineHeightOverride = max(1.0f, ceilf(resolvedLineHeight.Resolve(naturalLineHeight, (f32)font.Size)));
        }

        ElementOptions defaults = Chrome::FieldFrame(specSize, FieldStyle::Outlined, options._Status)
                                      .Width(SizeFill())
                                      .Height(SizeFill())
                                      .Row()
                                      .Overflow(Overflow::Hidden)
                                      .Padding(metrics.Insets);
        ElementOptions outerOpts = MergeElementOptions(options, defaults);
        outerOpts.Behavior.MouseClickable = outerOpts.Behavior.MouseClickable.Or(true);
        outerOpts.Behavior.Hoverable = outerOpts.Behavior.Hoverable.Or(true);

        outerOpts.Behavior.SuppressHoverOverlay = true;
        outerOpts.Behavior.SuppressPressedOverlay = true;
        Padding textPadding = outerOpts.Layout.Padding.Or(metrics.Insets);
        outerOpts.Layout.Padding = Padding(0);

        Element& outer = MakeElement<Result>(id, outerOpts);
        BeginParent(&outer);

        f32 wrapWidth = options._WrapText ? max(0.0f, state->ViewportWidth) : 0.0f;
        const TextCore::Layout* layout = TextCore::ResolveLayout(state->Edit, GetArena(), wrapWidth, font, nullptr, 0, lineHeightOverride);

        f32 gutterWidth = 0.0f;
        const u16 defaultGutterPad = Sp(c_gutterGapDesign);
        const u16 gutterLeftPad = options._GutterLeftPad.Or(defaultGutterPad);
        const u16 gutterRightPad = options._GutterRightPad.Or(defaultGutterPad);
        if (options._LineNumbers)
        {
            u32 digits = 1;
            for (u32 value = layout->ParagraphCount; value >= 10; value /= 10) digits++;
            const u32 minDigits = min(max(1u, options._GutterMinDigits), 15u);
            if (digits < minDigits) digits = minDigits;

            SChar sample[16] = {};
            for (u32 i = 0; i < digits; i++) sample[i] = u'0';
            Size16 measured = Renderer::MeasureString(sample, digits, font);
            gutterWidth = (f32)gutterLeftPad + (f32)measured.Width + (f32)gutterRightPad;
        }

        Result::Data* renderData = &outer.DataAs<Result>();
        *renderData = {};
        renderData->Edit.ReadOnly = options._ReadOnly;
        renderData->Edit.Decorations = decorations;
        renderData->Edit.DecorationColor = options.Text.DecorationColorOpt();
        renderData->Edit.DecorationThickness = options.Text.ResolvedDecorationThickness();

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

        ConsumeScrollEvents(content.ID, scrollAxes, [&](const Event& evt, WheelDelta delta)
        {
            if (delta.Y != 0.0f) ScrollCore::ApplyWheel(scrollMetrics, &state->Scroll, delta.Y, evt.IsPreciseScroll(), options._RowSnap);
            if (delta.X != 0.0f)
            {
                state->ScrollX = max(0.0f, min(state->ScrollX + delta.X, maxScrollX));
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
        });

        if (ScrollCore::Advance(&state->Scroll, GetAnimationRate())) UI::RequestNextFrame(UI::FrameReason::Animation);
        ReportScrollEnds(&content, ScrollCore::Compare(state->Scroll.Target, {}) <= 0, ScrollCore::Compare(state->Scroll.Target, ScrollCore::MaxPt(scrollMetrics)) >= 0,
            state->ScrollX <= 0.0f, state->ScrollX >= maxScrollX);

        ElementResult contentResult = ResultFromElement(&content);

        TextCore::ApplyFocusRequests(&state->Session, state->Edit, content.ID, options._AutoFocus);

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
        TextCore::EditView view = {};
        view.FocusTarget = content.ID;
        view.TextElement = &content;
        view.Layout = layout;
        view.TextRect = TextRect(content.Geometry.ContentRect, gutterWidth);
        view.ScrollX = state->ScrollX;
        view.ScrollLine = (u32)pt.Idx;
        view.ScrollOffsetY = pt.Off;
        view.ViewportHeight = state->ViewportHeight;
        view.SelectLineOnTripleClick = true;
        const TextCore::EditOutcome outcome = TextCore::ProcessEditInput(&state->Session, state->Edit, contentResult, view);
        if (!options.Style.BorderColor && options._Status == ValidationState::None && !options.Behavior.Disabled.Or(false) && state->Session.WasKeyboardActive)
        {
            outer.Style.BorderColor = Theme::GetColor(Theme::ColorToken::BorderFocus);
        }
        const bool changed = outcome.Changed;

        if (changed) layout = TextCore::ResolveLayout(state->Edit, GetArena(), wrapWidth, font, nullptr, 0, lineHeightOverride);
        u32 cursor = TextCore::GetCursor(state->Edit);

        if (outcome.CaretMoved || state->RevealSelectionRequested)
        {
            ScrollCaretIntoView(state, layout, cursor, options._WrapText, state->RevealSelectionRequested, state->RevealSelectionRequested ? state->RequestedRevealAlignment : RevealAlignment::Nearest);
            state->Session.LastActivityTimeUs = frameTimeUs;
        }

        renderData->Edit.EditorIdentity = content.ID;
        renderData->Edit.Palette = TextCore::PaletteFor(mergedText.FontColor.Or(Theme::GetColor(Theme::ColorToken::Text)));
        renderData->GutterColor = Theme::GetColor(Theme::ColorToken::TextSecondary);
        renderData->GutterWidth = gutterWidth;
        renderData->GutterRightPad = gutterRightPad;
        renderData->Status = options._Status;
        renderData->LineNumbers = options._LineNumbers;

        const ScrollCore::Pt framePt = ScrollPt(state);
        const u32 scrollLine = (u32)max(0LL, framePt.Idx);
        TextCore::CommitEditFrame(&renderData->Edit, state->Edit, layout, CopyFrameText(options._Placeholder), state->ScrollX,
            scrollLine, framePt.Off, state->Session, true);
        state->FrameViewport = {
            .FirstVisibleLine = scrollLine,
            .ScrollOffsetY = framePt.Off,
            .LineHeight = layout->LineHeight,
        };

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
                UI::RequestNextFrame(UI::FrameReason::Layout);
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
            renderData->Edit.Frame.ScrollLine = (u32)max(0LL, updatedPt.Idx);
            renderData->Edit.Frame.ScrollOffsetY = updatedPt.Off;
            state->FrameViewport.FirstVisibleLine = renderData->Edit.Frame.ScrollLine;
            state->FrameViewport.ScrollOffsetY = renderData->Edit.Frame.ScrollOffsetY;
        }

        if (options._Highlights)
        {
            TextCore::CollectEditHighlights(&renderData->Edit, state->Edit, state->ViewportHeight,
                options._Highlights, options._HighlightsUserData);
        }

        state->_FrameOuter = &outer;
        state->_FrameContentResult = contentResult;
        state->_FrameChanged = changed;

        return outer;
    }

    Result End(State* state)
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
        Begin(id, state, options);
        return End(state);
    }

    struct FindBarResult::Data
    {
        u32 MatchCount = 0;
        u32 CurrentMatch = 0;
        u8 Open : 1 = false;
        u8 ShowReplace : 1 = false;
        u8 CaseSensitive : 1 = false;
        u8 WholeWord : 1 = false;
    };

    Json::Value FindBarResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        Json::ObjectSet(arena, &value, S("showReplace"), Json::MakeBool(data.ShowReplace));
        Json::ObjectSet(arena, &value, S("caseSensitive"), Json::MakeBool(data.CaseSensitive));
        Json::ObjectSet(arena, &value, S("wholeWord"), Json::MakeBool(data.WholeWord));
        Json::ObjectSet(arena, &value, S("matchCount"), Json::MakeNumber(data.MatchCount));
        Json::ObjectSet(arena, &value, S("currentMatch"), Json::MakeNumber(data.CurrentMatch));
        return value;
    }

    struct FindBarState
    {
        TextInput::State* Query = nullptr;
        TextInput::State* Replace = nullptr;
        u8 Open : 1 = false;
        u8 ShowReplace : 1 = false;
        u8 CaseSensitive : 1 = false;
        u8 WholeWord : 1 = false;
    };

    namespace
    {
        void DestroyFindBarState(FindBarState* bar)
        {
            TextInput::ReleaseState(bar->Query);
            TextInput::ReleaseState(bar->Replace);
        }

        UI::Internal::StatePool<FindBarState, DestroyFindBarState> g_findBarPool("UI::TextEditor::FindBarState");
    }

    FindBarState* MakeFindBarState()
    {
        FindBarState* bar = g_findBarPool.Alloc();
        bar->Query = TextInput::MakeState(128);
        bar->Replace = TextInput::MakeState(128);
        return bar;
    }

    void ReleaseFindBarState(FindBarState* bar) { g_findBarPool.Free(bar); }

    void OpenFindBar(FindBarState* bar, bool showReplace)
    {
        if (!bar) return;
        bar->Open = true;
        bar->ShowReplace = showReplace;
        TextInput::RequestFocus(bar->Query, true);
    }

    void CloseFindBar(FindBarState* bar)
    {
        if (!bar) return;
        bar->Open = false;
    }

    bool IsFindBarOpen(const FindBarState* bar) { return bar && bar->Open; }

    SString FindBarQuery(const FindBarState* bar) { return bar && bar->Query ? TextInput::Text(bar->Query) : SString{}; }

    namespace
    {
        void CountAndLocateMatch(State* editor, SString query, const FindOptions& findOpts, u32* outTotal, u32* outCurrent)
        {
            *outTotal = 0;
            *outCurrent = 0;
            if (!editor || SString_IsEmpty(query)) return;

            const SelectionRange sel = Selection(editor);
            const u32 selStart = min(sel.Start, sel.End);
            const u32 selEnd = max(sel.Start, sel.End);

            FindOptions noWrap = findOpts;
            noWrap.WrapAround = false;
            u32 offset = 0;
            u32 total = 0;
            u32 current = 0;
            while (true)
            {
                const Match m = FindNext(editor, query.Data->Base, query.Data->Length, offset, noWrap);
                if (!m.Found) break;
                total++;
                if (current == 0 && m.Start == selStart && m.End == selEnd) current = total;
                offset = m.End > offset ? m.End : offset + 1;
            }
            *outTotal = total;
            *outCurrent = current;
        }

        bool NavigateMatch(State* editor, SString query, const FindOptions& findOpts, bool forward, bool fromSelectionStart)
        {
            if (!editor || SString_IsEmpty(query)) return false;
            const SelectionRange sel = Selection(editor);
            const u32 selStart = min(sel.Start, sel.End);
            const u32 selEnd = max(sel.Start, sel.End);
            const Match m = forward
                ? FindNext(editor, query.Data->Base, query.Data->Length, fromSelectionStart ? selStart : selEnd, findOpts)
                : FindPrevious(editor, query.Data->Base, query.Data->Length, selStart, findOpts);
            if (!m.Found) return false;
            SelectRange(editor, m.Start, m.End, false, RevealAlignment::Center);
            return true;
        }
    }

    FindBarResult BuildFindBar(const SChar* id, State* editor, FindBarState* bar, const FindBarOptions& options)
    {
        S_FAIL_IF(!editor);
        S_FAIL_IF(!bar);
        if (!bar->Open) return {};

        const ComponentSize size = options._Size.Or(ComponentSize::Small);
        const u16 gap = Sp(Theme::Spacing::XS);
        const ElementOptions defaults = Chrome::Surface(Chrome::SurfaceRole::Panel)
                                            .Column()
                                            .Width(SizeFill())
                                            .Height(SizeFit())
                                            .Padding(Padding(Sp(Theme::Spacing::S)))
                                            .Gap(gap);
        Element& root = BeginContainer<FindBarResult>(id, MergeElementOptions(options, defaults));

        bool navigated = false;
        bool replaced = false;
        bool closed = false;
        bool requestNext = false;
        bool requestPrev = false;
        bool requestReplaceOne = false;
        bool requestReplaceAll = false;
        bool queryOrOptsChanged = false;

        FindOptions findOpts = {};
        findOpts.CaseSensitive = bar->CaseSensitive;
        findOpts.WholeWord = bar->WholeWord;
        findOpts.WrapAround = true;

        // Find row.
        BeginContainer(S("__find_row"), ElementOptions{}.Row().Width(SizeFill()).Height(SizeFit()).AlignItems(AlignItems::Center).Gap(gap));

        if (options._AllowReplace)
        {
            const Icons::Id chevron = bar->ShowReplace ? Icons::Id::ChevronDown : Icons::Id::ChevronRight;
            if (IconButton(S("__toggle_replace"), chevron, ButtonOptions{}.Ghost().Size(size)).Activated())
            {
                bar->ShowReplace = !bar->ShowReplace;
            }
        }

        const TextInput::Result queryResult = TextInput::Build(S("__find_query"), bar->Query,
            TextInput::Options{}
                .Placeholder(S("Find"))
                .LeadingIcon(Icons::Id::Search)
                .Clearable()
                .Width(SizeFill())
                .Size(size));
        if (queryResult.Changed || queryResult.Cleared) queryOrOptsChanged = true;
        if (queryResult.Cancelled) closed = true;
        else if (queryResult.Submitted)
        {
            if (queryResult.SubmitModifiers & ::Input::Modifier::Shift) requestPrev = true;
            else requestNext = true;
        }

        const ButtonOptions caseBtnOpts = bar->CaseSensitive ? ButtonOptions{}.Primary().Size(size) : ButtonOptions{}.Ghost().Size(size);
        if (Button(S("__find_case"), SString_Literal(GetArena(), S("Aa")), caseBtnOpts).Activated())
        {
            bar->CaseSensitive = !bar->CaseSensitive;
            findOpts.CaseSensitive = bar->CaseSensitive;
            queryOrOptsChanged = true;
        }

        const ButtonOptions wordBtnOpts = bar->WholeWord ? ButtonOptions{}.Primary().Size(size) : ButtonOptions{}.Ghost().Size(size);
        if (Button(S("__find_word"), SString_Literal(GetArena(), S("W")), wordBtnOpts).Activated())
        {
            bar->WholeWord = !bar->WholeWord;
            findOpts.WholeWord = bar->WholeWord;
            queryOrOptsChanged = true;
        }

        const SString query = TextInput::Text(bar->Query);
        if (queryOrOptsChanged && !SString_IsEmpty(query) && !closed && !requestNext && !requestPrev)
        {
            if (NavigateMatch(editor, query, findOpts, true, true)) navigated = true;
        }

        u32 matchCount = 0;
        u32 currentMatch = 0;
        CountAndLocateMatch(editor, query, findOpts, &matchCount, &currentMatch);

        SString statusText = {};
        if (!SString_IsEmpty(query))
        {
            if (matchCount == 0)
            {
                statusText = SString_Literal(GetArena(), S("No matches"));
            }
            else
            {
                SChar buf[48] = {};
                if (currentMatch > 0) SStr_Format(buf, S("%u of %u"), currentMatch, matchCount);
                else SStr_Format(buf, matchCount == 1 ? S("%u match") : S("%u matches"), matchCount);
                statusText = SString_FromCStr(GetArena(), buf);
            }
        }
        Text(S("__find_count"), statusText,
            TextOptions{}
                .FontColor(Theme::GetColor(Theme::ColorToken::TextMuted))
                .FontSize(Em(Theme::Type::Caption))
                .FlexShrink(0));

        if (IconButton(S("__find_prev"), Icons::Id::ChevronUp, ButtonOptions{}.Ghost().Size(size).Disabled(matchCount == 0)).Activated())
        {
            requestPrev = true;
        }
        if (IconButton(S("__find_next"), Icons::Id::ChevronDown, ButtonOptions{}.Ghost().Size(size).Disabled(matchCount == 0)).Activated())
        {
            requestNext = true;
        }
        if (IconButton(S("__find_close"), Icons::Id::Close, ButtonOptions{}.Ghost().Size(size)).Activated())
        {
            closed = true;
        }

        EndContainer();

        // Replace row (when enabled and expanded).
        if (options._AllowReplace && bar->ShowReplace)
        {
            BeginContainer(S("__replace_row"), ElementOptions{}.Row().Width(SizeFill()).Height(SizeFit()).AlignItems(AlignItems::Center).Gap(gap));

            const TextInput::Result replaceResult = TextInput::Build(S("__replace_input"), bar->Replace,
                TextInput::Options{}.Placeholder(S("Replace")).Width(SizeFill()).Size(size));
            if (replaceResult.Cancelled) closed = true;
            else if (replaceResult.Submitted) requestReplaceOne = true;

            if (Button(S("__replace_one"), SString_Literal(GetArena(), S("Replace")), ButtonOptions{}.Secondary().Size(size).Disabled(matchCount == 0)).Activated())
            {
                requestReplaceOne = true;
            }
            if (Button(S("__replace_all"), SString_Literal(GetArena(), S("All")), ButtonOptions{}.Secondary().Size(size).Disabled(matchCount == 0)).Activated())
            {
                requestReplaceAll = true;
            }

            EndContainer();
        }

        // Execute requested find/replace/close action.
        const SString rep = TextInput::Text(bar->Replace);
        const SChar* repData = rep.Data ? rep.Data->Base : S("");
        const u32 repLen = rep.Data ? rep.Data->Length : 0;

        bool postEmittedMutation = false;
        if (closed)
        {
            bar->Open = false;
            RequestFocus(editor, false);
            postEmittedMutation = true;
        }
        else if (requestReplaceAll && !SString_IsEmpty(query))
        {
            if (ReplaceAll(editor, query.Data->Base, query.Data->Length, repData, repLen, findOpts) > 0)
            {
                replaced = true;
                postEmittedMutation = true;
            }
        }
        else if (requestReplaceOne && !SString_IsEmpty(query))
        {
            const SelectionRange sel = Selection(editor);
            const u32 selStart = min(sel.Start, sel.End);
            const u32 selEnd = max(sel.Start, sel.End);
            FindOptions noWrap = findOpts;
            noWrap.WrapAround = false;
            const Match atSel = FindNext(editor, query.Data->Base, query.Data->Length, selStart, noWrap);
            if (atSel.Found && atSel.Start == selStart && atSel.End == selEnd)
            {
                if (ReplaceRange(editor, selStart, selEnd, repData, repLen))
                {
                    replaced = true;
                    const Match next = FindNext(editor, query.Data->Base, query.Data->Length, selStart + repLen, findOpts);
                    if (next.Found)
                    {
                        SelectRange(editor, next.Start, next.End, false, RevealAlignment::Center);
                        navigated = true;
                    }
                    postEmittedMutation = true;
                }
            }
            else if (NavigateMatch(editor, query, findOpts, true, true))
            {
                navigated = true;
                postEmittedMutation = true;
            }
        }
        else if (requestNext)
        {
            if (NavigateMatch(editor, query, findOpts, true, false))
            {
                navigated = true;
                postEmittedMutation = true;
            }
        }
        else if (requestPrev)
        {
            if (NavigateMatch(editor, query, findOpts, false, false))
            {
                navigated = true;
                postEmittedMutation = true;
            }
        }

        if (postEmittedMutation)
        {
            CountAndLocateMatch(editor, query, findOpts, &matchCount, &currentMatch);
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        root.DataAs<FindBarResult>() = {
            .MatchCount = matchCount,
            .CurrentMatch = currentMatch,
            .Open = bar->Open,
            .ShowReplace = (u8)(options._AllowReplace && bar->ShowReplace),
            .CaseSensitive = bar->CaseSensitive,
            .WholeWord = bar->WholeWord,
        };

        FindBarResult result = MakeResult<FindBarResult>(EndContainer());
        result.MatchCount = matchCount;
        result.CurrentMatch = currentMatch;
        result.Open = bar->Open;
        result.Navigated = navigated;
        result.Replaced = replaced;
        result.Closed = closed;
        return result;
    }
}
