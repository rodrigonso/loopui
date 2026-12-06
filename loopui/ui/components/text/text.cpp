#include "loopui/pch.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/text/text_core_internal.h"
#include "loopui/ui/components/text/text_internal.h"
#include "loopui/ui/components/component.h"
#include "loopui/platform/input/input.h"
#include "loopui/platform/renderer/glyph_atlas.h"
namespace UI
{
    namespace
    {
        constexpr f32 c_minWrapWidth = 0.001f;
        constexpr u32 c_labelRunMaxAge = 1;
        constexpr size_t c_labelRunGarbageFloor = 1024u * 1024u;
        constexpr size_t c_frameTextRetainBytes = 256u * 1024u;
        constexpr size_t c_frameTextTrimBytes = 1024u * 1024u;

        SArena* g_frameTextArena = nullptr;
        SArray<TextCore::State*> g_frameStates = {};
        SArray<TextCore::Run*> g_frameRuns = {};

        // The label cache: one state for the process, so it needs no arena of its own.
        TextCore::State g_labelState;
        TextCore::State* g_labels = nullptr;
        u32 g_labelCheckedFrame = 0;

        constexpr u32 c_maxInternedFontFamilies = 32;
        SArena* g_fontFamilyArena = nullptr;
        const SChar* g_fontFamilies[c_maxInternedFontFamilies] = {};
        u32 g_fontFamilyCount = 0;
        const SChar* g_lastFontFamilyIn = nullptr;
        const SChar* g_lastFontFamilyOut = nullptr;
        bool g_hooksRegistered = false;

        void EnsureHooksRegistered()
        {
            if (g_hooksRegistered) return;
            g_hooksRegistered = true;
            UI::Internal::RegisterFrameCleanup(TextInternal::ReleaseFrameResources);
            UI::Internal::RegisterProcessShutdown(TextInternal::Shutdown);
        }

        const SChar* InternFontFamily(const SChar* family)
        {
            if (!family || !family[0]) return nullptr;
            if (family == g_lastFontFamilyIn || family == g_lastFontFamilyOut) return g_lastFontFamilyOut;
            for (u32 i = 0; i < g_fontFamilyCount; ++i)
            {
                if (g_fontFamilies[i] == family || SStr_Compare(g_fontFamilies[i], family) == 0)
                {
                    g_lastFontFamilyIn = family;
                    g_lastFontFamilyOut = g_fontFamilies[i];
                    return g_lastFontFamilyOut;
                }
            }
            if (g_fontFamilyCount >= c_maxInternedFontFamilies) return CopyFrameText(family);
            EnsureHooksRegistered();
            if (!g_fontFamilyArena) g_fontFamilyArena = SArena_Create({ .Name = "font families", .Reserve = 64u * 1024u });
            const u32 length = SStr_Length(family);
            SChar* copy = (SChar*)SArena_Alloc(g_fontFamilyArena, ((size_t)length + 1) * sizeof(SChar), alignof(SChar));
            memcpy(copy, family, ((size_t)length + 1) * sizeof(SChar));
            g_fontFamilies[g_fontFamilyCount++] = copy;
            g_lastFontFamilyIn = family;
            g_lastFontFamilyOut = copy;
            return copy;
        }

        void EnsureFrameArrays()
        {
            TextCore::Internal::CheckThread();
            EnsureHooksRegistered();
            if (g_frameRuns.Arena) return;
            if (!g_frameTextArena)
            {
                g_frameTextArena = SArena_Create({ .Name = "frame text", .Trim = SArenaTrim::Adaptive, .RetainFloor = c_frameTextRetainBytes,
                    .TrimMinimum = c_frameTextTrimBytes });
            }
            g_frameStates = SArray_Make<TextCore::State*>(g_frameTextArena);
            g_frameRuns = SArray_Make<TextCore::Run*>(g_frameTextArena);
        }

        TextCore::State* Labels()
        {
            TextCore::Internal::CheckThread();
            EnsureHooksRegistered();
            if (!g_labels)
            {
                memset(&g_labelState, 0, sizeof(g_labelState));
                g_labelState.ClearEpoch = 1;
                TextCore::SetConfig(&g_labelState, {});
                g_labels = &g_labelState;
            }
            const u32 frame = GetCurrentFrame();
            if (g_labelCheckedFrame != frame)
            {
                g_labelCheckedFrame = frame;
                const u32 metricsGen = Renderer::GlyphAtlas::GetMetricsGeneration();
                const u32 fontGen = Renderer::GetDefaultFontGeneration();
                if (g_labels->RetainedStorage && (g_labels->RunGeneration != metricsGen || g_labels->RunFontGeneration != fontGen))
                {
                    TextCore::ClearRuns(g_labels);
                }
            }
            return g_labels;
        }

        bool UsesLineLayout(const TextResult::Data* data) { return data->Wrapping == TextWrap::Wrap || data->HasHardBreak; }

        bool ContainsNewline(SString string)
        {
            if (!string.Data) return false;
            const SChar* base = string.Data->Base;
            for (u32 i = 0; i < string.Data->Length; i++)
            {
                if (base[i] == u'\n') return true;
            }
            return false;
        }

        const Renderer::InlineMetrics& FaceMetrics(TextResult::Data* data)
        {
            if (data->MetricsResolved) return data->Metrics;
            data->MetricsResolved = true;

            TextCore::Run* run = nullptr;
            if (!data->HasHardBreak && data->String.Data && data->String.Data->Length)
            {
                run = TextCore::Retain(Labels(), { data->String.Data->Base, data->String.Data->Length,
                    data->FontFamily, data->FontSize, data->StyleFlags, nullptr, 0 });
            }
            if (!run)
            {
                data->Metrics = Renderer::MeasureInlineFaceMetrics(data->FontFamily, data->FontSize, data->StyleFlags);
                return data->Metrics;
            }

            if (!run->HasWholeMetrics)
            {
                run->WholeMetrics = Renderer::MeasureInlineFaceMetrics(data->FontFamily, data->FontSize, data->StyleFlags);
                run->WholeMetrics.Natural.Width = run->WholeMetrics.LineBox.Width =
                    (u16)min(ceilf(TextCore::Measure(*run, 0, run->Request.Length)), (f32)UINT16_MAX);
                bool hasBreak = false;
                for (u32 i = 0; i < run->Request.Length; ++i)
                {
                    const SChar ch = run->Request.Text[i];
                    if (ch == u' ' || ch == u'\t' || ch == u'-' || ch == u'/' || ch >= 0x2000)
                    {
                        hasBreak = true;
                        break;
                    }
                }
                run->HasBreakOpportunity = hasBreak;
                const SChar last = run->Request.Length ? run->Request.Text[run->Request.Length - 1] : 0;
                run->HasTrailingSpace = last == u' ' || last == u'\t';
                run->HasWholeMetrics = true;
            }
            data->Metrics = run->WholeMetrics;
            data->LabelRun = run;
            data->LabelEpoch = Labels()->ClearEpoch;

            TextCore::Internal::AddRef(run);
            EnsureFrameArrays();
            SArray_Push(&g_frameRuns, run);
            return data->Metrics;
        }

        void InitData(TextResult::Data* data, SString frameString, const ElementOptions& options, const InheritedStyle* inherited)
        {
            static const InheritedStyle s_none = {};
            const InheritedStyle& from = inherited ? *inherited : s_none;
            const SChar* fontFamily = options.Text.FontFamily ? options.Text.FontFamily : from.FontFamily;
            *data = {};
            data->String = frameString;
            data->TextColor = options.Text.FontColor.Or(from.FontColor).Or(Theme::GetColor(Theme::ColorToken::Text));
            data->FontFamily = InternFontFamily(fontFamily);
            data->FontSize = options.Text.FontSize.Or(from.FontSize).Or(Theme::FontSize());
            data->StyleFlags = options.Text.StyleFlags.Or(from.StyleFlags).Or(Renderer::TextStyle_None);
            data->Align = options.Text.Alignment.Or(from.TextAlign).Or(Renderer::TextAlign::MiddleLeft);
            data->Overflow = options.Text.Overflow.Or(from.Overflow).Or(Renderer::TextOverflow::Hidden);
            data->Wrapping = options.Text.Wrapping.Or(from.Wrapping).Or(TextWrap::Wrap);
            data->HasHardBreak = ContainsNewline(frameString);
        }

        const TextCore::Layout* ResolveLines(TextResult::Data* data, f32 wrapWidth)
        {
            if (!data->Lines)
            {
                EnsureFrameArrays();
                data->Lines = TextCore::Internal::MakeTransientState(g_frameTextArena);
                data->Lines->RunSource = Labels();
                SArray_Push(&g_frameStates, data->Lines);
                TextCore::SetText(data->Lines, data->String.Data ? data->String.Data->Base : nullptr,
                    data->String.Data ? data->String.Data->Length : 0);
            }
            return TextCore::ResolveLayout(data->Lines, GetArena(), wrapWidth, data->FontFamily, data->FontSize, data->StyleFlags);
        }

        f32 WrapWidthFor(const TextResult::Data* data, Constraints constraints)
        {
            if (data->Wrapping == TextWrap::NoWrap || constraints.MaxWidth == SizeUnbounded) return 0.0f;
            return max((f32)constraints.MaxWidth, c_minWrapWidth);
        }

        Renderer::TextAlign LineAlignOf(Renderer::TextAlign align)
        {
            switch (align)
            {
            case Renderer::TextAlign::TopCenter:
            case Renderer::TextAlign::Center:
            case Renderer::TextAlign::BottomCenter: return Renderer::TextAlign::Center;
            case Renderer::TextAlign::TopRight:
            case Renderer::TextAlign::MiddleRight:
            case Renderer::TextAlign::BottomRight:  return Renderer::TextAlign::MiddleRight;
            default:                                return Renderer::TextAlign::MiddleLeft;
            }
        }

        bool FitsSingleLine(const TextResult::Data* data, const Renderer::InlineMetrics& metrics, u32 maxWidth, bool minContent)
        {
            if (data->HasHardBreak || data->Lines) return false;
            if (data->LabelRun && (data->LabelRun->HasTrailingSpace || (minContent && data->LabelRun->HasBreakOpportunity))) return false;
            return maxWidth == SizeUnbounded || metrics.Natural.Width <= maxWidth;
        }

        void RenderText(Element* element)
        {
            DefaultRenderBackground(element);
            auto* d = &element->DataAs<TextResult>();
            const Rect32& content = element->Geometry.ContentRect;
            if (!UsesLineLayout(d)) return TextInternal::DrawLabel(d, content);

            const Renderer::InlineMetrics& face = FaceMetrics(d);
            const u32 lineHeight = face.LineBox.Height;
            if (lineHeight == 0) return;

            const i32 contentWidth = max(0, content.Right - content.Left);
            if (FitsSingleLine(d, face, (u32)contentWidth, false))
            {
                const auto overflow = d->Wrapping == TextWrap::Wrap && d->Overflow == Renderer::TextOverflow::Ellipsis
                    ? Renderer::TextOverflow::Hidden : d->Overflow;
                d->Truncated = d->Overflow != Renderer::TextOverflow::Visible && (i32)lineHeight > max(0, content.Bottom - content.Top);
                if (d->LabelRun)
                {
                    if (!d->Prepared) d->Prepared = TextCore::Internal::PrepareWhole(d->LabelRun, overflow);
                    TextCore::Draw(d->Prepared, content, d->TextColor, d->Align, overflow);
                }
                return;
            }

            const f32 wrapWidth = d->Wrapping == TextWrap::Wrap ? max((f32)contentWidth, c_minWrapWidth) : 0.0f;
            const TextCore::Layout* layout = ResolveLines(d, wrapWidth);
            if (!layout || layout->LineCount == 0) return;
            const i32 blockHeight = (i32)(layout->LineCount * lineHeight);
            const i32 slack = (content.Bottom - content.Top) - blockHeight;
            i32 top = content.Top;
            switch (BaselineAnchorOf(d->Align))
            {
            case BaselineAnchor::Center: top += slack / 2; break;
            case BaselineAnchor::Bottom: top += slack; break;
            case BaselineAnchor::Top: break;
            }

            const Renderer::TextAlign lineAlign = LineAlignOf(d->Align);
            const auto overflow = d->Wrapping == TextWrap::Wrap && d->Overflow == Renderer::TextOverflow::Ellipsis
                ? Renderer::TextOverflow::Hidden : d->Overflow;

            const bool clip = d->Overflow != Renderer::TextOverflow::Visible;
            d->Truncated = clip
                && (blockHeight > content.Bottom - content.Top
                    || (d->Wrapping == TextWrap::NoWrap && TextCore::UnwrappedContentWidth(layout) > (f32)contentWidth));
            if (clip) Renderer::PushClipRect(content);

            u32 firstLine = 0;
            u32 lastLine = layout->LineCount;
            if (clip)
            {
                const f32 first = ((f32)content.Top - (f32)top) / (f32)lineHeight;
                const f32 last = ((f32)content.Bottom - (f32)top) / (f32)lineHeight;
                firstLine = (u32)max(0, min((i32)floorf(first), (i32)layout->LineCount));
                lastLine = (u32)max((i32)firstLine, min((i32)ceilf(last), (i32)layout->LineCount));
            }

            SArenaScope scratch = SArena_Scratch();
            TextCore::PreparedLines prepared = {};
            TextCore::PrepareLines(layout, firstLine, lastLine, &prepared, scratch, overflow);

            for (u32 i = firstLine; i < lastLine; i++)
            {
                const TextCore::Line& line = layout->Lines[i];
                if (line.Length == 0) continue;

                Rect32 lineRect = content;
                lineRect.Top = top + (i32)(i * lineHeight);
                lineRect.Bottom = lineRect.Top + (i32)lineHeight;

                TextCore::ShapedRange range = {};
                if (TextCore::GetShapedRange(layout, i, &prepared, &range))
                {
                    TextCore::Draw(range, lineRect, d->TextColor, lineAlign, overflow);
                }
            }

            TextCore::ReleasePreparedLines(&prepared);
            if (clip) Renderer::PopClipRect();
        }

        Size32 MeasureText(LayoutNode* node, Constraints constraints)
        {
            auto* data = &AsElement(node)->DataAs<TextResult>();
            if (!UsesLineLayout(data)) return TextInternal::MeasureLabel(node, data, constraints);

            const Renderer::InlineMetrics& metrics = FaceMetrics(data);
            if (FitsSingleLine(data, metrics, constraints.MaxWidth, constraints.MinContent))
            {
                SetContentMaxSize(node, { metrics.Natural.Width, metrics.LineBox.Height });
                SetContentBaseline(node, metrics.Baseline, metrics.LineBox.Height, BaselineAnchorOf(data->Align));
                if (constraints.MinContent) return { (u32)metrics.Natural.Width, (u32)metrics.LineBox.Height };
                return { min((u32)metrics.Natural.Width, constraints.MaxWidth), min((u32)metrics.LineBox.Height, constraints.MaxHeight) };
            }

            const f32 wrapWidth = WrapWidthFor(data, constraints);
            const TextCore::Layout* layout = ResolveLines(data, wrapWidth);
            SetContentMaxSize(node, { (u32)ceilf(TextCore::UnwrappedContentWidth(layout)), layout->ParagraphCount * metrics.LineBox.Height });
            SetContentBaseline(node, metrics.Baseline, layout->LineCount * metrics.LineBox.Height, BaselineAnchorOf(data->Align));

            const u32 width = (u32)ceilf(layout->ContentWidth);
            const u32 height = layout->LineCount * metrics.LineBox.Height;
            const Size32 result = { constraints.MinContent ? width : min(width, constraints.MaxWidth),
                constraints.MinContent ? height : min(height, constraints.MaxHeight) };
            return result;
        }
    }

    bool TextInternal::PrepareLabel(TextResult::Data* data, SString string, const ElementOptions& options)
    {
        InitData(data, string, options, nullptr);
        return !UsesLineLayout(data);
    }

    Size32 TextInternal::MeasureLabel(LayoutNode* node, TextResult::Data* data, Constraints constraints)
    {
        const Renderer::InlineMetrics& metrics = FaceMetrics(data);
        SetContentMaxSize(node, Size32{ metrics.Natural.Width, metrics.Natural.Height });
        return InlineLayoutSize(node, metrics, constraints, BaselineAnchorOf(data->Align));
    }

    void TextInternal::DrawLabel(TextResult::Data* data, const Rect32& rect)
    {
        const Renderer::InlineMetrics& metrics = FaceMetrics(data);
        data->Truncated = data->Overflow != Renderer::TextOverflow::Visible && (i32)metrics.Natural.Width > max(0, rect.Right - rect.Left);
        if (data->LabelRun && !data->Prepared)
        {
            data->Prepared = TextCore::Internal::PrepareWhole(data->LabelRun, data->Overflow);
        }
        TextCore::Draw(data->Prepared, rect, data->TextColor, data->Align, data->Overflow);
    }

    void TextInternal::ReleaseFrameResources()
    {
        TextCore::Internal::CheckThread();
        for (u32 i = 0; i < g_frameRuns.Count; i++)
            TextCore::Internal::ReleaseRun(g_frameRuns.Data[i]);
        for (u32 i = 0; i < g_frameStates.Count; i++)
            TextCore::ReleaseState(g_frameStates.Data[i]);
        g_frameRuns = {};
        g_frameStates = {};
        TextCore::Internal::TrimRuns(g_labels, c_labelRunMaxAge, c_labelRunGarbageFloor);
        SArena_Reset(g_frameTextArena);
    }

    void TextInternal::Shutdown()
    {
        // The process is shutting down after its UI threads: this thread takes text over, then lets go.
        TextCore::Internal::ForgetThread();
        ReleaseFrameResources();
        TextCore::ReleaseState(g_labels);
        g_labels = nullptr;
        g_labelCheckedFrame = 0;
        SArena_Release(g_frameTextArena);
        g_frameTextArena = nullptr;
        SArena_Release(g_fontFamilyArena);
        g_fontFamilyArena = nullptr;
        g_fontFamilyCount = 0;
        g_lastFontFamilyIn = nullptr;
        g_lastFontFamilyOut = nullptr;
        TextCore::Internal::ReleaseStoragePool();
        TextCore::Internal::ForgetThread();
        g_hooksRegistered = false;
    }

    bool TextInternal::SubmitSurfaces(const TextCore::Config& config, u16 modifiers)
    {
        return !config.Multiline || config.Interaction != TextCore::Mode::Editable || config.ReadOnly
            || (modifiers & (::Input::Modifier::Control | ::Input::Modifier::Super));
    }

    bool TextInternal::IsEditorActive(ElementID identity)
    {
        const KeyboardFocusInfo focus = GetKeyboardFocus();
        return focus.TargetID == identity && focus.State == KeyboardFocusState::Active;
    }

    TextCore::Palette TextInternal::PaletteFor(Color text)
    {
        return { text, Theme::GetColor(Theme::ColorToken::TextMuted),
            Theme::GetColor(Theme::ColorToken::Selection), Theme::GetColor(Theme::ColorToken::Text) };
    }

    void TextInternal::CaptureCaret(SArena* arena, Json::Value* value, const TextCore::Frame& frame)
    {
        const bool selection = frame.Cursor != frame.Mark;
        Json::ObjectSet(arena, value, S("caret"), Json::MakeNumber(frame.Cursor));
        Json::ObjectSet(arena, value, S("selectionStart"), selection ? Json::MakeNumber(min(frame.Cursor, frame.Mark)) : Json::MakeNull());
        Json::ObjectSet(arena, value, S("selectionEnd"), selection ? Json::MakeNumber(max(frame.Cursor, frame.Mark)) : Json::MakeNull());
    }

    f32 TextInternal::ScrollCaretX(f32 caretX, f32 scrollX, f32 contentWidth, f32 viewportWidth)
    {
        if (viewportWidth <= 0.0f || contentWidth <= viewportWidth) return 0.0f;
        const f32 margin = min(viewportWidth * 0.1f, 20.0f);
        if (caretX - scrollX < margin) scrollX = caretX - margin;
        if (caretX - scrollX > viewportWidth - margin) scrollX = caretX - viewportWidth + margin;
        return max(0.0f, min(scrollX, contentWidth - viewportWidth));
    }

    void TextInternal::ProcessMouseInput(TextCore::State* edit, const ElementResult& result, Element* element, const TextCore::Layout* layout,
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

    void TextInternal::BeginEditFrame(EditSession* session)
    {
        const u32 frame = GetCurrentFrame();
        if (session->LastFrameBuilt + 1 < frame)
        {
            session->AutoFocusApplied = false;
            session->WasKeyboardActive = false;
        }
        session->LastFrameBuilt = frame;
    }

    void TextInternal::RequestEditFocus(EditSession* session, bool selectAll)
    {
        session->FocusRequested = true;
        session->FocusSelectAll = selectAll;
    }

    bool TextInternal::ApplyFocusRequests(EditSession* session, TextCore::State* edit, ElementID target, bool autoFocus)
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

    TextInternal::EditOutcome TextInternal::ProcessEditInput(EditSession* session, TextCore::State* edit, const ElementResult& result, const EditView& view)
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

    Json::Value TextResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 9);
        Json::ObjectSet(arena, &value, S("text"), CaptureString(arena, data.String));
        Json::ObjectSet(arena, &value, S("fontFamily"), data.FontFamily ? Json::MakeString(arena, data.FontFamily) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("fontSize"), Json::MakeNumber(data.FontSize));
        Json::ObjectSet(arena, &value, S("color"), CaptureColor(arena, data.TextColor));
        constexpr const SChar* styles[] = { S("bold"), S("italic"), S("underline"), S("doubleUnderline"), S("strikethrough") };
        Json::Value style = Json::MakeArray(arena, 5);
        for (u32 i = 0; i < 5; ++i)
        {
            if (data.StyleFlags & (1u << i)) Json::ArrayPush(arena, &style, Json::MakeString(arena, styles[i]));
        }
        Json::ObjectSet(arena, &value, S("style"), style);
        constexpr const SChar* alignments[] = { S("middleLeft"), S("topLeft"), S("topCenter"), S("topRight"), S("center"),
            S("middleRight"), S("bottomLeft"), S("bottomCenter"), S("bottomRight") };
        Json::ObjectSet(arena, &value, S("alignment"), Json::MakeString(arena, alignments[(u8)data.Align]));
        constexpr const SChar* overflows[] = { S("hidden"), S("visible"), S("ellipsis") };
        Json::ObjectSet(arena, &value, S("overflow"), Json::MakeString(arena, overflows[(u8)data.Overflow]));
        Json::ObjectSet(arena, &value, S("wrap"), Json::MakeBool(data.Wrapping == TextWrap::Wrap));
        Json::ObjectSet(arena, &value, S("truncated"), Json::MakeBool(data.Truncated));
        return value;
    }

    namespace
    {
        void TryReuseCachedLabel(const TextResult::Data& prev, TextResult::Data* frameData)
        {
            if (frameData->MetricsResolved || frameData->HasHardBreak || !prev.LabelRun) return;
            TextCore::State* labels = Labels();
            const u32 textLen = frameData->String.Data ? frameData->String.Data->Length : 0;
            const SChar* textBase = textLen ? frameData->String.Data->Base : nullptr;
            if (prev.LabelEpoch != labels->ClearEpoch || !prev.LabelRun->HasWholeMetrics
                || prev.FontFamily != frameData->FontFamily || prev.FontSize != frameData->FontSize
                || prev.StyleFlags != frameData->StyleFlags || prev.LabelRun->Request.Length != textLen
                || (textLen && memcmp(prev.LabelRun->Request.Text, textBase, (size_t)textLen * sizeof(SChar)) != 0))
            {
                return;
            }
            TextCore::Internal::TouchRun(labels, prev.LabelRun);
            frameData->Metrics = prev.LabelRun->WholeMetrics;
            frameData->MetricsResolved = true;
            frameData->LabelRun = prev.LabelRun;
            frameData->LabelEpoch = prev.LabelEpoch;
            if (prev.Overflow == frameData->Overflow) frameData->Prepared = prev.Prepared;
        }
    }

    TextResult Text(const SChar* id, SString string, const TextOptions& options)
    {
        TextResult::Data frameData;
        auto* data = &frameData;
        InitData(data, CopyFrameString(string), options, IsComponentPart(id) ? nullptr : &GetInheritedStyle());

        ElementOptions elementOptions = options;
        elementOptions.Style.RenderBackground = RenderText;
        elementOptions.Style.MeasureContent = MeasureText;

        elementOptions.Layout.Width = elementOptions.Layout.Width.Or(SizeFit());
        elementOptions.Layout.Height = elementOptions.Layout.Height.Or(SizeFit());

        const bool wraps = data->Wrapping == TextWrap::Wrap;
        const bool shrinkWidth = data->Overflow == Renderer::TextOverflow::Ellipsis;
        const bool floorWidth = elementOptions.Layout.Width->Kind == SizeKind::Fill && !elementOptions.Layout.MinWidth && !shrinkWidth && !wraps;
        const bool floorHeight = elementOptions.Layout.Height->Kind == SizeKind::Fill && !elementOptions.Layout.MinHeight && !wraps;
        if (floorWidth || floorHeight)
        {
            Edges pad = elementOptions.Layout.Padding.Or(Padding(0));
            Edges bd = elementOptions.Layout.Border.Or(Border(0));

            Size16 textSize = FaceMetrics(data).LineBox;
            if (UsesLineLayout(data))
            {
                const TextCore::Layout* hard = ResolveLines(data, 0.0f);
                textSize.Width = (u16)min((u32)ceilf(hard->ContentWidth), (u32)UINT16_MAX);
                textSize.Height = (u16)min(hard->LineCount * textSize.Height, (u32)UINT16_MAX);
            }

            if (floorWidth) elementOptions.Layout.MinWidth = SizePixels((u16)(textSize.Width + pad.Left + pad.Right + bd.Left + bd.Right));
            if (floorHeight)
                elementOptions.Layout.MinHeight = SizePixels((u16)(textSize.Height + pad.Top + pad.Bottom + bd.Top + bd.Bottom));
        }

        if (shrinkWidth)
        {
            if (!elementOptions.Layout.MinWidth)
            {
                elementOptions.Layout.MinWidth = SizePixels(0);
            }
            if (!elementOptions.Layout.Overflow)
            {
                elementOptions.Layout.Overflow = Overflow::Hidden;
            }
        }

        Element& element = MakeElement<TextResult>(id, elementOptions);
        element.ContentMinHeightIsNatural = 1;
        TextResult::Data& slot = element.DataAs<TextResult>();
        TryReuseCachedLabel(slot, &frameData);
        slot = frameData;
        return MakeResult<TextResult>(ResultFromElement(&element));
    }
}
