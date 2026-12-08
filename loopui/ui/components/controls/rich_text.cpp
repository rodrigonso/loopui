#include "loopui/pch.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/ui/components/primitives/text_internal.h"
#include "loopui/platform/input/input.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    struct RichTextResult::Data
    {
        struct Mark
        {
            u32 Start = 0;
            u32 Length = 0;
            Opt<Color> Background = {};
            u16 CornerRadius = 0;
            u16 HorizontalPadding = 0;
            Opt<u32> LinkId = {};
            u32 Paint = UINT32_MAX;
        };

        TextResult::Data Text = {};
        Internal::TextSpans Spans = {};
        Renderer::Text::PaintSpan* Paints = nullptr;
        Mark* Backgrounds = nullptr;
        u32 BackgroundCount = 0;
        Mark* Links = nullptr;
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
        u32 TextLength(const RichTextResult::Data& data) { return data.Text.String.Data ? data.Text.String.Data->Length : 0; }

        void FlattenSpans(RichTextResult::Data* data, const RichTextSpan* spans, u32 spanCount, Color linkColor)
        {
            data->Spans = {};
            data->Paints = nullptr;
            data->Backgrounds = nullptr;
            data->BackgroundCount = 0;
            data->Links = nullptr;
            data->LinkCount = 0;
            const u32 length = TextLength(*data);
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

            SArena* arena = GetArena();
            const u32 pieces = unique - 1;
            auto* styles = SArena_PushArray<Renderer::Text::StyleSpan>(arena, pieces);
            auto* paints = SArena_PushArray<Renderer::Text::PaintSpan>(arena, pieces);
            auto* backgrounds = SArena_PushArray<RichTextResult::Data::Mark>(arena, pieces);
            auto* links = SArena_PushArray<RichTextResult::Data::Mark>(arena, pieces);
            u32 styleCount = 0;
            u32 paintCount = 0;
            u32 backgroundCount = 0;
            u32 linkCount = 0;
            for (u32 piece = 0; piece < pieces; piece++)
            {
                const u32 start = cuts[piece];
                const u32 end = cuts[piece + 1];
                RichTextResult::Data::Mark mark = { start, end - start };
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

                const u16 flags = styleFlags.Or(data->Text.StyleFlags);
                if (mark.LinkId && !color) color = linkColor;
                if (Renderer::Text::FontStyleFlags(flags) != Renderer::Text::FontStyleFlags(data->Text.StyleFlags) || fontFamily || fontSize)
                {
                    styles[styleCount++] = { start, end - start, Renderer::Text::FontStyleFlags(flags),
                        fontFamily ? CopyFrameText(fontFamily) : nullptr, fontSize };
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
                    RichTextResult::Data::Mark* previous = backgroundCount ? &backgrounds[backgroundCount - 1] : nullptr;
                    if (previous && previous->Start + previous->Length == start && previous->Background.Value == mark.Background.Value
                        && previous->CornerRadius == mark.CornerRadius && previous->HorizontalPadding == mark.HorizontalPadding)
                    {
                        previous->Length += end - start;
                    }
                    else backgrounds[backgroundCount++] = mark;
                }
            }

            data->Paints = paints;
            data->Spans = { styles, styleCount, paints, paintCount };
            data->Backgrounds = backgrounds;
            data->BackgroundCount = backgroundCount;
            data->Links = links;
            data->LinkCount = linkCount;
        }

        bool MarkBounds(const RichTextResult::Data::Mark& mark, const TextCore::Line& line, const TextCore::ShapedRange& range, f32 left,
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
            TextCore::SelectionText text = {};
            text.Text = data.Text.String.Data ? data.Text.String.Data->Base : nullptr;
            text.Length = TextLength(data);
            text.Layout = layout;
            text.Multiline = true;
            return text;
        }

        void DrawUnderlay(const void* context, const TextCore::Block& block, u32 lineIndex, const TextCore::ShapedRange& range)
        {
            const auto& data = *(const RichTextResult::Data*)context;
            for (u32 i = 0; i < data.BackgroundCount; i++)
            {
                const RichTextResult::Data::Mark& mark = data.Backgrounds[i];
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
            data->LineCount = Internal::DrawTextBlock(&data->Text, data->Spans, element->Geometry.ContentRect, DrawUnderlay, data);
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
    }

    Json::Value RichTextResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 9);
        const bool selection = data.Selectable && !data.Selection.IsEmpty();
        Json::ObjectSet(arena, &value, S("text"), CaptureString(arena, data.Text.String));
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

    RichTextResult RichText(const SChar* id, SString text, const RichTextSpan* spans, u32 spanCount, const RichTextOptions& options)
    {
        bool hasLinks = false;
        for (u32 i = 0; spans && i < spanCount && !hasLinks; i++) hasLinks = (bool)spans[i].LinkId;

        const bool selectable = options._Selectable;
        const bool disabled = options.Behavior.Disabled.Or(false);
        const bool interactive = !disabled && (selectable || hasLinks);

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

        auto& data = element.DataAs<RichTextResult>();
        Internal::InitText(&data.Text, CopyFrameString(text), options, IsComponentPart(id) ? nullptr : &GetInheritedStyle());
        const u32 length = TextLength(data);
        TextCore::Select(&data.Selection, data.Selection.Cursor, data.Selection.Mark, length);
        data.SelectionColor = Theme::GetColor(Theme::ColorToken::Selection);
        data.Selectable = selectable;
        data.HasLinks = hasLinks;
        data.InputSpanCount = spanCount;
        data.HoveredLink = {};
        FlattenSpans(&data, spans, spanCount, Theme::GetColor(Theme::ColorToken::Accent));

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

        if (data.HoveredLink)
        {
            for (u32 i = 0; i < data.LinkCount; i++)
            {
                const RichTextResult::Data::Mark& mark = data.Links[i];
                if (mark.LinkId.Value != data.HoveredLink.Value || mark.Paint == UINT32_MAX) continue;
                Renderer::Text::PaintSpan& paint = data.Paints[mark.Paint];
                paint.Decorations = (u16)(paint.Decorations.Or(Renderer::Text::DecorationStyleFlags(data.Text.StyleFlags))
                    | Renderer::TextStyle_Underline);
            }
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
