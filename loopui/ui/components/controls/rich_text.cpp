#include "loopui/pch.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/ui/components/primitives/text_internal.h"
#include "loopui/platform/input/input.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    namespace
    {
        struct RichTextMark
        {
            u32 Start = 0;
            u32 Length = 0;
            Opt<Color> Background = {};
            u16 CornerRadius = 0;
            u16 HorizontalPadding = 0;
            Opt<u32> LinkId = {};
            u32 Paint = UINT32_MAX;
        };

        const SChar* CopyFontToArena(SArena* arena, const SChar* family)
        {
            if (!family || family[0] == u'\0') return nullptr;
            const u32 len = SStr_Length(family);
            SChar* copy = (SChar*)SArena_Alloc(arena, ((size_t)len + 1) * sizeof(SChar), alignof(SChar));
            memcpy(copy, family, ((size_t)len + 1) * sizeof(SChar));
            return copy;
        }

        void FlattenSpansIntoArena(SArena* arena, u32 length, u16 baseStyleFlags, Color linkColor, const RichTextSpan* spans, u32 spanCount,
            Internal::TextSpans* outSpans, RichTextMark** outBackgrounds, u32* outBackgroundCount, RichTextMark** outLinks,
            u32* outLinkCount, bool* outHasLinks)
        {
            *outSpans = {};
            *outBackgrounds = nullptr;
            *outBackgroundCount = 0;
            *outLinks = nullptr;
            *outLinkCount = 0;
            *outHasLinks = false;
            if (!spans || spanCount == 0 || length == 0) return;

            SArenaScope scratch = SArena_Scratch();
            u32* cuts = SArena_PushArray<u32>(scratch, spanCount * 2);
            u32 cutCount = 0;
            for (u32 i = 0; i < spanCount; i++)
            {
                const u32 start = min(spans[i].Start, length);
                const u32 end = start + min(spans[i].Length, length - start);
                if (end <= start) continue;
                cuts[cutCount++] = start;
                cuts[cutCount++] = end;
            }
            if (cutCount == 0) return;
            SArray_Sort(cuts, cutCount, [](u32 a, u32 b) { return a < b; });
            u32 unique = 1;
            for (u32 i = 1; i < cutCount; i++)
                if (cuts[i] != cuts[unique - 1]) cuts[unique++] = cuts[i];

            const u32 pieces = unique - 1;
            auto* styles = SArena_PushArray<Renderer::Text::StyleSpan>(arena, pieces);
            auto* paints = SArena_PushArray<Renderer::Text::PaintSpan>(arena, pieces);
            auto* backgrounds = SArena_PushArray<RichTextMark>(arena, pieces);
            auto* links = SArena_PushArray<RichTextMark>(arena, pieces);
            u32 styleCount = 0;
            u32 paintCount = 0;
            u32 backgroundCount = 0;
            u32 linkCount = 0;
            for (u32 piece = 0; piece < pieces; piece++)
            {
                const u32 start = cuts[piece];
                const u32 end = cuts[piece + 1];
                RichTextMark mark = { start, end - start };
                Opt<Color> color = {};
                Opt<u16> styleFlags = {};
                const SChar* fontFamily = nullptr;
                u16 fontSize = 0;
                bool covered = false;
                for (u32 i = 0; i < spanCount; i++)
                {
                    const RichTextSpan& span = spans[i];
                    const u32 spanStart = min(span.Start, length);
                    if (spanStart >= end || spanStart + min(span.Length, length - spanStart) <= start) continue;
                    covered = true;
                    if (span.TextColor) color = span.TextColor;
                    if (span.BackgroundColor) mark.Background = span.BackgroundColor;
                    if (span.StyleFlags) styleFlags = (u16)(styleFlags.Or(Renderer::TextStyle_None) | span.StyleFlags.Value);
                    if (span.FontFamily && span.FontFamily[0] != u'\0') fontFamily = span.FontFamily;
                    if (span.FontSize > 0) fontSize = span.FontSize;
                    if (span.CornerRadius > 0) mark.CornerRadius = span.CornerRadius;
                    if (span.HorizontalPadding > 0) mark.HorizontalPadding = span.HorizontalPadding;
                    if (span.LinkId) mark.LinkId = span.LinkId;
                }
                if (!covered) continue;

                const u16 flags = styleFlags.Or(baseStyleFlags);
                if (mark.LinkId && !color) color = linkColor;
                if (Renderer::Text::FontStyleFlags(flags) != Renderer::Text::FontStyleFlags(baseStyleFlags) || fontFamily || fontSize)
                {
                    styles[styleCount++] = { start, end - start, Renderer::Text::FontStyleFlags(flags),
                        CopyFontToArena(arena, fontFamily), fontSize };
                }
                if (color || styleFlags || mark.LinkId)
                {
                    mark.Paint = paintCount;
                    paints[paintCount++] = { start, end - start, color,
                        styleFlags ? Opt<u16>(Renderer::Text::DecorationStyleFlags(flags)) : Opt<u16>{} };
                }
                if (mark.LinkId) links[linkCount++] = mark;
                if (mark.Background)
                {
                    RichTextMark* previous = backgroundCount ? &backgrounds[backgroundCount - 1] : nullptr;
                    if (previous && previous->Start + previous->Length == start && previous->Background.Value == mark.Background.Value
                        && previous->CornerRadius == mark.CornerRadius && previous->HorizontalPadding == mark.HorizontalPadding)
                    {
                        previous->Length += end - start;
                    }
                    else backgrounds[backgroundCount++] = mark;
                }
            }

            *outSpans = { styles, styleCount, paints, paintCount };
            *outBackgrounds = backgrounds;
            *outBackgroundCount = backgroundCount;
            *outLinks = links;
            *outLinkCount = linkCount;
            *outHasLinks = linkCount > 0;
        }
    }

    struct RichTextState
    {
        TextCore::State* Core = nullptr;
        SArena SpanArena = {};
        RichTextSpan* InputSpans = nullptr;
        u32 InputSpanCount = 0;
        u32 TextLength = 0;
        u32 SpanRevision = 0;

        SArena FlatArena = {};
        u32 FlatRevision = 0;
        u16 FlatStyleFlags = 0;
        Color FlatLinkColor = {};
        Internal::TextSpans Flattened = {};
        RichTextMark* Backgrounds = nullptr;
        u32 BackgroundCount = 0;
        RichTextMark* Links = nullptr;
        u32 LinkCount = 0;
        u8 HasLinks : 1 = false;
        u8 FlatValid : 1 = false;
    };

    RichTextState* MakeRichTextState(SArena* arena)
    {
        S_FAIL_IF(!arena);
        RichTextState* state = SArena_PushAndZeroStruct(arena, RichTextState);
        TextCore::Config config = {};
        config.Multiline = true;
        config.Editable = false;
        config.ReadOnly = true;
        config.UndoBudgetBytes = 1;
        state->Core = TextCore::MakeState(arena, config);
        return state;
    }

    void ReleaseRichTextState(RichTextState* state)
    {
        if (!state) return;
        TextCore::ReleaseState(state->Core);
        if (state->SpanArena.Base) SArena_Release(&state->SpanArena);
        if (state->FlatArena.Base) SArena_Release(&state->FlatArena);
        *state = {};
    }

    void SetRichText(RichTextState* state, SString text, const RichTextSpan* spans, u32 spanCount)
    {
        S_FAIL_IF(!state || !state->Core);
        const SChar* base = text.Data ? text.Data->Base : nullptr;
        const u32 len = text.Data ? text.Data->Length : 0;
        TextCore::SetText(state->Core, base, len);
        state->TextLength = len;

        if (state->SpanArena.Base) SArena_Reset(&state->SpanArena);
        state->InputSpans = nullptr;
        state->InputSpanCount = 0;
        bool hasLinks = false;
        if (spans && spanCount > 0)
        {
            if (!state->SpanArena.Base) state->SpanArena = SArena_MakeWithReserve(16ull * 1024ull * 1024ull, "rich text state spans");
            auto* copied = SArena_PushArray<RichTextSpan>(&state->SpanArena, spanCount);
            for (u32 i = 0; i < spanCount; i++)
            {
                copied[i] = spans[i];
                copied[i].FontFamily = CopyFontToArena(&state->SpanArena, spans[i].FontFamily);
                if (spans[i].LinkId) hasLinks = true;
            }
            state->InputSpans = copied;
            state->InputSpanCount = spanCount;
        }
        state->HasLinks = hasLinks ? 1u : 0u;
        state->SpanRevision++;
        state->FlatValid = false;
    }

    struct RichTextResult::Data
    {
        TextResult::Data Text = {};
        Internal::TextSpans Spans = {};
        const RichTextMark* Backgrounds = nullptr;
        u32 BackgroundCount = 0;
        const RichTextMark* Links = nullptr;
        u32 LinkCount = 0;
        u32 InputSpanCount = 0;
        u32 LineCount = 0;
        Color SelectionColor = {};
        u8 Selectable : 1 = false;
        u8 HasLinks : 1 = false;

        TextCore::Selection Selection = {};
        Opt<u32> HoveredLink = {};
        Opt<u32> PressedLink = {};
        u8 DragMovedSelection : 1 = false;
    };

    namespace
    {
        void EnsureStateFlattened(RichTextState* state, u16 baseStyleFlags, Color linkColor)
        {
            if (state->FlatValid && state->FlatRevision == state->SpanRevision && state->FlatStyleFlags == baseStyleFlags
                && state->FlatLinkColor == linkColor)
            {
                return;
            }
            if (state->FlatArena.Base) SArena_Reset(&state->FlatArena);
            state->Flattened = {};
            state->Backgrounds = nullptr;
            state->BackgroundCount = 0;
            state->Links = nullptr;
            state->LinkCount = 0;
            bool hasLinks = false;
            if (state->InputSpans && state->InputSpanCount > 0 && state->TextLength > 0)
            {
                if (!state->FlatArena.Base) state->FlatArena = SArena_MakeWithReserve(16ull * 1024ull * 1024ull, "rich text flattened");
                FlattenSpansIntoArena(&state->FlatArena, state->TextLength, baseStyleFlags, linkColor, state->InputSpans,
                    state->InputSpanCount, &state->Flattened, &state->Backgrounds, &state->BackgroundCount, &state->Links,
                    &state->LinkCount, &hasLinks);
            }
            state->HasLinks = hasLinks ? 1u : 0u;
            state->FlatRevision = state->SpanRevision;
            state->FlatStyleFlags = baseStyleFlags;
            state->FlatLinkColor = linkColor;
            state->FlatValid = true;
        }

        u32 TextLength(const RichTextResult::Data& data)
        {
            const SChar* base = nullptr;
            u32 len = 0;
            Internal::TextSliceOf(&data.Text, &base, &len);
            return len;
        }

        bool MarkBounds(const RichTextMark& mark, const TextCore::Line& line, const TextCore::ShapedRange& range, f32 left,
            f32* outLeft, f32* outRight)
        {
            const u32 start = max(mark.Start, line.Start);
            const u32 end = min(mark.Start + mark.Length, line.Start + line.Length);
            if (end <= start) return false;
            const f32 x0 = left + TextCore::XFromIndex(range, start - line.Start);
            const f32 x1 = left + TextCore::XFromIndex(range, end - line.Start);
            *outLeft = min(x0, x1) - (f32)mark.HorizontalPadding;
            *outRight = max(x0, x1) + (f32)mark.HorizontalPadding;
            return true;
        }

        Opt<u32> LinkAt(const RichTextResult::Data& data, const TextCore::Block& block, Point32 point)
        {
            const TextCore::Layout* layout = block.Layout;
            if (!data.HasLinks || !layout || point.Y < block.Top || block.LineHeight <= 0.0f) return {};
            const u32 lineIndex = (u32)((f32)(point.Y - block.Top) / block.LineHeight);
            if (lineIndex >= layout->LineCount) return {};

            SArenaScope scratch = SArena_Scratch();
            TextCore::PreparedLines prepared = {};
            TextCore::PrepareLines(layout, lineIndex, lineIndex + 1, &prepared, scratch);
            TextCore::ShapedRange range = {};
            Opt<u32> hit = {};
            if (TextCore::GetShapedRange(layout, lineIndex, &prepared, &range))
            {
                const f32 left = TextCore::LineLeft(block, range);
                for (u32 i = 0; i < data.LinkCount && !hit; i++)
                {
                    f32 x0 = 0.0f;
                    f32 x1 = 0.0f;
                    if (MarkBounds(data.Links[i], layout->Lines[lineIndex], range, left, &x0, &x1)
                        && (f32)point.X >= x0 && (f32)point.X <= x1)
                    {
                        hit = data.Links[i].LinkId;
                    }
                }
            }
            TextCore::ReleasePreparedLines(&prepared);
            return hit;
        }

        TextCore::SelectionText SelectionTextOf(const RichTextResult::Data& data, const TextCore::Layout* layout)
        {
            const SChar* base = nullptr;
            u32 len = 0;
            Internal::TextSliceOf(&data.Text, &base, &len);
            TextCore::SelectionText text = {};
            text.Text = base;
            text.Length = len;
            text.Layout = layout;
            text.Multiline = true;
            return text;
        }

        void DrawUnderlay(const void* context, const TextCore::Block& block, u32 lineIndex, const TextCore::ShapedRange& range)
        {
            const auto& data = *(const RichTextResult::Data*)context;
            for (u32 i = 0; i < data.BackgroundCount; i++)
            {
                const RichTextMark& mark = data.Backgrounds[i];
                TextCore::FillLineRange(block, lineIndex, range, mark.Start, mark.Start + mark.Length, mark.Background.Value,
                    mark.CornerRadius, mark.HorizontalPadding);
            }
            if (data.Selectable && !data.Selection.IsEmpty())
                TextCore::FillLineRange(block, lineIndex, range, data.Selection.Low(), data.Selection.High(), data.SelectionColor);
        }

        Size32 MeasureRichText(LayoutNode* node, Constraints constraints)
        {
            auto* data = &AsElement(node)->DataAs<RichTextResult>();
            return Internal::MeasureTextBlock(node, &data->Text, data->Spans, constraints);
        }

        void RenderRichText(Element* element)
        {
            DefaultRenderBackground(element);
            auto* data = &element->DataAs<RichTextResult>();
            data->LineCount = Internal::DrawTextBlock(&data->Text, data->Spans, element->Geometry.ContentRect,
                Internal::VisibleClipRect(element), DrawUnderlay, data);
        }

        void ProcessPointer(Element& element, RichTextResult::Data* data, RichTextResult* result)
        {
            const Rect32 content = element.Geometry.ContentRect;
            const auto flags = result->Flags;
            const bool pointer = (flags & (LeftPressed | LeftDragging | LeftClicked | LeftDoubleClicked | LeftTripleClicked)) != 0;
            if (content.Right <= content.Left || content.Bottom <= content.Top || (!element.State.IsHot && !pointer)) return;

            const TextCore::Block block = Internal::PlaceTextBlock(&data->Text, data->Spans, content);
            if (!block.Layout || block.Layout->LineCount == 0) return;
            const Point32 mouse = GetMousePositionInScrollSpace(&element);
            data->HoveredLink = LinkAt(*data, block, mouse);

            if (flags & LeftPressed)
            {
                data->PressedLink = data->HoveredLink;
                data->DragMovedSelection = false;
            }
            if (data->Selectable && (flags & (LeftPressed | LeftDragging | LeftDoubleClicked | LeftTripleClicked)))
            {
                if (flags & (LeftPressed | LeftDoubleClicked | LeftTripleClicked)) SetKeyboardFocus(element.ID, KeyboardFocusState::Active);
                TextCore::ApplyPointer(&data->Selection, *result, SelectionTextOf(*data, block.Layout), TextCore::IndexAt(block, mouse),
                    true);
                const bool wordOrLine = (flags & (LeftDoubleClicked | LeftTripleClicked)) != 0;
                const bool dragged = (flags & LeftDragging) && !(flags & LeftPressed) && !data->Selection.IsEmpty();
                if (wordOrLine || dragged) data->DragMovedSelection = true;
            }
            if (flags & LeftClicked)
            {
                if (!data->DragMovedSelection && data->PressedLink && data->HoveredLink && data->HoveredLink.Value == data->PressedLink.Value)
                    result->ClickedLink = data->PressedLink;
                data->PressedLink = {};
            }
        }

        RichTextResult FinishRichText(Element& element, RichTextResult::Data& data, const RichTextOptions& options, bool interactive,
            bool selectable, bool disabled)
        {
            const u32 length = TextLength(data);
            TextCore::Select(&data.Selection, data.Selection.Cursor, data.Selection.Mark, length);
            data.SelectionColor = Theme::GetColor(Theme::ColorToken::Selection);
            data.Selectable = selectable;
            data.HoveredLink = {};

            RichTextResult result = MakeResult<RichTextResult>(ResultFromElement(&element));
            if (interactive) ProcessPointer(element, &data, &result);

            if (selectable && !disabled)
            {
                if (result.Cancelled) data.Selection.Mark = data.Selection.Cursor;
                if (result.IsKeyboardActive() && result.Edit.Valid)
                {
                    if (result.Edit.Op == Input::EditOp::SelectAll) TextCore::Select(&data.Selection, length, 0, length);
                    else if (result.Edit.Op == Input::EditOp::Copy) TextCore::CopySelection(data.Selection, SelectionTextOf(data, nullptr));
                }
            }

            if (data.HoveredLink && data.Spans.PaintCount > 0)
            {
                auto* paints = SArena_PushArray<Renderer::Text::PaintSpan>(GetArena(), data.Spans.PaintCount);
                memcpy(paints, data.Spans.Paints, (size_t)data.Spans.PaintCount * sizeof(Renderer::Text::PaintSpan));
                for (u32 i = 0; i < data.LinkCount; i++)
                {
                    const RichTextMark& mark = data.Links[i];
                    if (mark.LinkId.Value != data.HoveredLink.Value || mark.Paint == UINT32_MAX) continue;
                    Renderer::Text::PaintSpan& paint = paints[mark.Paint];
                    paint.Decorations = (u16)(paint.Decorations.Or(Renderer::Text::DecorationStyleFlags(data.Text.StyleFlags))
                        | Renderer::TextStyle_Underline);
                }
                data.Spans.Paints = paints;
            }

            if (!options.Style.Cursor && !disabled)
            {
                if (data.HoveredLink) element.Style.Cursor = Cursor::Hand;
                else if (selectable) element.Style.Cursor = Cursor::IBeam;
            }

            result.HoveredLink = data.HoveredLink;
            result.SelectionStart = selectable ? data.Selection.Low() : 0;
            result.SelectionEnd = selectable ? data.Selection.High() : 0;
            return result;
        }
    }

    Json::Value RichTextResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 9);
        const bool selection = data.Selectable && !data.Selection.IsEmpty();
        const SChar* base = nullptr;
        u32 len = 0;
        Internal::TextSliceOf(&data.Text, &base, &len);
        Json::ObjectSet(arena, &value, S("text"), base ? Json::MakeString(arena, base) : Json::MakeString(arena, S("")));
        Json::ObjectSet(arena, &value, S("spanCount"), Json::MakeNumber(data.InputSpanCount));
        Json::ObjectSet(arena, &value, S("lineCount"), Json::MakeNumber(data.LineCount));
        Json::ObjectSet(arena, &value, S("selectable"), Json::MakeBool(data.Selectable));
        Json::ObjectSet(arena, &value, S("selectionStart"), selection ? Json::MakeNumber(data.Selection.Low()) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("selectionEnd"), selection ? Json::MakeNumber(data.Selection.High()) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("hoveredLink"), data.HoveredLink ? Json::MakeNumber(data.HoveredLink.Value) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("wrap"), Json::MakeBool(data.Text.Wrapping == TextWrap::Wrap));
        Json::ObjectSet(arena, &value, S("truncated"), Json::MakeBool(data.Text.Truncated));
        return value;
    }

    namespace
    {
        Element& BeginRichTextElement(const SChar* id, const RichTextOptions& options, bool hasLinks, bool* outInteractive)
        {
            const bool selectable = options._Selectable;
            const bool disabled = options.Behavior.Disabled.Or(false);
            const bool interactive = !disabled && (selectable || hasLinks);
            *outInteractive = interactive;

            ElementOptions resolved(options);
            if (interactive)
            {
                resolved.Behavior.Hoverable = resolved.Behavior.Hoverable.Or(true);
                resolved.Behavior.MouseClickable = resolved.Behavior.MouseClickable.Or(true);
                resolved.Behavior.SuppressHoverOverlay = true;
                resolved.Behavior.SuppressPressedOverlay = true;
                if (selectable)
                {
                    resolved.Behavior.KeyboardFocusable = resolved.Behavior.KeyboardFocusable.Or(true);
                    resolved.Behavior.KeyboardActivatable = resolved.Behavior.KeyboardActivatable.Or(true);
                }
            }

            Element& element = MakeElement<RichTextResult>(id, resolved);
            element.Style.RenderBackground = RenderRichText;
            element.Measure = MeasureRichText;
            element.ContentMinHeightIsNatural = 1;
            return element;
        }

        u16 ResolveBaseStyleFlags(const RichTextOptions& options, const InheritedStyle* inherited)
        {
            static const InheritedStyle s_none = {};
            const InheritedStyle& from = inherited ? *inherited : s_none;
            return options.Text.StyleFlags.Or(from.StyleFlags).Or(Renderer::TextStyle_None);
        }
    }

    RichTextResult RichText(const SChar* id, SString text, const RichTextSpan* spans, u32 spanCount, const RichTextOptions& options)
    {
        bool hasLinks = false;
        for (u32 i = 0; spans && i < spanCount && !hasLinks; i++) hasLinks = (bool)spans[i].LinkId;

        bool interactive = false;
        Element& element = BeginRichTextElement(id, options, hasLinks, &interactive);
        const InheritedStyle* inherited = IsComponentPart(id) ? nullptr : &GetInheritedStyle();
        const u16 baseStyleFlags = ResolveBaseStyleFlags(options, inherited);
        const Color linkColor = Theme::GetColor(Theme::ColorToken::Accent);
        const u32 textLen = text.Data ? text.Data->Length : 0;

        auto& data = element.DataAs<RichTextResult>();
        RichTextMark* backgrounds = nullptr;
        RichTextMark* links = nullptr;
        bool flatHasLinks = false;
        FlattenSpansIntoArena(GetArena(), textLen, baseStyleFlags, linkColor, spans, spanCount, &data.Spans, &backgrounds,
            &data.BackgroundCount, &links, &data.LinkCount, &flatHasLinks);
        data.Backgrounds = backgrounds;
        data.Links = links;
        data.HasLinks = flatHasLinks ? 1u : 0u;
        data.InputSpanCount = spanCount;

        if (!Internal::TryReuseTextBlockInPlace(&data.Text, text, options, inherited, data.Spans))
        {
            Internal::InitText(&data.Text, CopyFrameString(text), options, inherited);
        }

        return FinishRichText(element, data, options, interactive, options._Selectable, options.Behavior.Disabled.Or(false));
    }

    RichTextResult RichText(const SChar* id, RichTextState* state, const RichTextOptions& options)
    {
        S_FAIL_IF(!state || !state->Core);
        const InheritedStyle* inherited = IsComponentPart(id) ? nullptr : &GetInheritedStyle();
        EnsureStateFlattened(state, ResolveBaseStyleFlags(options, inherited), Theme::GetColor(Theme::ColorToken::Accent));

        bool interactive = false;
        Element& element = BeginRichTextElement(id, options, state->HasLinks != 0, &interactive);

        auto& data = element.DataAs<RichTextResult>();
        data.Spans = state->Flattened;
        data.Backgrounds = state->Backgrounds;
        data.BackgroundCount = state->BackgroundCount;
        data.Links = state->Links;
        data.LinkCount = state->LinkCount;
        data.HasLinks = state->HasLinks;
        data.InputSpanCount = state->InputSpanCount;

        Internal::InitRetainedText(&data.Text, state->Core, options, inherited);
        return FinishRichText(element, data, options, interactive, options._Selectable, options.Behavior.Disabled.Or(false));
    }
}
