#include "loopui/pch.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/ui/components/primitives/text_internal.h"
#include "loopui/platform/input/input.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI::RichText
{
    namespace
    {
        TextCore::SpanInput ToSpanInput(const Span& span)
        {
            return {
                span.Start,
                span.Length,
                span.TextColor,
                span.BackgroundColor,
                span.DecorationColor,
                span.StyleFlags,
                TextCore::InternFontFamily(span.FontFamily),
                span.FontSize,
                span.CornerRadius,
                span.HorizontalPadding,
                span.LinkId,
            };
        }

        TextCore::Config CoreConfig()
        {
            TextCore::Config config = {};
            config.Multiline = true;
            config.Editable = false;
            config.ReadOnly = true;
            config.UndoBudgetBytes = 1;
            return config;
        }
    }

    struct State
    {
        TextCore::State* Core = nullptr;
        SArena* SpanArena = nullptr;
        TextCore::SpanInput* InputSpans = nullptr;
        u32 InputSpanCount = 0;
        u32 TextLength = 0;
        u32 SpanRevision = 0;
        u32 BuiltFrame = 0;

        SArena* FlatArena = nullptr;
        u32 FlatRevision = 0;
        u16 FlatStyleFlags = 0;
        Color FlatLinkColor = {};
        TextCore::FlattenedSpans Flattened = {};
        u8 FlatValid : 1 = false;
    };

    namespace
    {
        void DestroyState(State* state)
        {
            TextCore::ReleaseState(state->Core);
            SArena_Release(state->FlatArena);
            SArena_Release(state->SpanArena);
            state->FlatArena = nullptr;
            state->SpanArena = nullptr;
        }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::RichText::State");
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->Core = TextCore::MakeState(CoreConfig());
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    void Set(State* state, SString text, const Span* spans, u32 spanCount)
    {
        S_FAIL_IF(!state || !state->Core);
        if (UI::Internal::IsFrameDataActive() && state->BuiltFrame == UI::GetCurrentFrame())
        {
            TextCore::State* oldCore = state->Core;
            state->Core = TextCore::MakeState(CoreConfig());
            TextCore::ReleaseState(oldCore);
            UI::Internal::DeferArenaRelease(state->FlatArena);
            state->Flattened = {};
            state->BuiltFrame = 0;
        }
        const SChar* base = text.Data ? text.Data->Base : nullptr;
        const u32 len = text.Data ? text.Data->Length : 0;
        TextCore::SetText(state->Core, base, len);
        state->TextLength = len;

        SArena_Reset(state->SpanArena);
        state->InputSpans = nullptr;
        state->InputSpanCount = 0;
        if (spans && spanCount > 0)
        {
            if (!state->SpanArena) state->SpanArena = SArena_Create({ .Name = "rich text state spans", .Reserve = 16ull << 20 });
            auto* copied = SArena_PushArray<TextCore::SpanInput>(state->SpanArena, spanCount);
            for (u32 i = 0; i < spanCount; i++) copied[i] = ToSpanInput(spans[i]);
            state->InputSpans = copied;
            state->InputSpanCount = spanCount;
        }
        state->SpanRevision++;
        state->FlatValid = false;
    }

    struct Result::Data
    {
        TextResult::Data Text = {};
        TextCore::FlattenedSpans Spans = {};
        u32 InputSpanCount = 0;
        u32 LineCount = 0;
        Color SelectionColor = {};
        u8 Selectable : 1 = false;

        TextCore::Selection Selection = {};
        Opt<u32> HoveredLink = {};
        Opt<u32> PressedLink = {};
        Opt<u32> FocusedLink = {};
        i32 FocusedLinkIndex = -1;
        u8 DragMovedSelection : 1 = false;
    };

    namespace
    {
        void EnsureStateFlattened(State* state, u16 baseStyleFlags, Color linkColor)
        {
            if (state->FlatValid && state->FlatRevision == state->SpanRevision && state->FlatStyleFlags == baseStyleFlags
                && state->FlatLinkColor == linkColor)
            {
                return;
            }
            if (UI::Internal::IsFrameDataActive() && state->BuiltFrame == UI::GetCurrentFrame())
                UI::Internal::DeferArenaRelease(state->FlatArena);
            else
                SArena_Reset(state->FlatArena);
            state->Flattened = {};
            if (state->InputSpans && state->InputSpanCount > 0 && state->TextLength > 0)
            {
                if (!state->FlatArena) state->FlatArena = SArena_Create({ .Name = "rich text flattened", .Reserve = 16ull << 20 });
                TextCore::FlattenSpans(state->FlatArena, 0, state->TextLength, baseStyleFlags, linkColor, state->InputSpans,
                    state->InputSpanCount, true, &state->Flattened);
            }
            state->FlatRevision = state->SpanRevision;
            state->FlatStyleFlags = baseStyleFlags;
            state->FlatLinkColor = linkColor;
            state->FlatValid = true;
        }

        u32 TextLength(const Result::Data& data)
        {
            const SChar* base = nullptr;
            u32 len = 0;
            Internal::TextSliceOf(&data.Text, &base, &len);
            return len;
        }

        bool LinkBounds(const TextCore::LinkMark& mark, const TextCore::Line& line, const TextCore::ShapedRange& range, f32 left,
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

        Opt<u32> LinkAt(const Result::Data& data, const TextCore::Block& block, Point32 point)
        {
            const TextCore::Layout* layout = block.Layout;
            if (data.Spans.LinkCount == 0 || !layout || point.Y < block.Top || block.LineHeight <= 0.0f) return {};
            const u32 lineIndex = (u32)((f32)(point.Y - block.Top) / block.LineHeight);
            if (lineIndex >= layout->LineCount) return {};

            const SArenaTemp scratch = SArena_BeginScratch();
            TextCore::PreparedLines prepared = {};
            TextCore::PrepareLines(layout, lineIndex, lineIndex + 1, &prepared, scratch.Arena);
            TextCore::ShapedRange range = {};
            Opt<u32> hit = {};
            if (TextCore::GetShapedRange(layout, lineIndex, &prepared, &range))
            {
                const f32 left = TextCore::LineLeft(block, range);
                for (u32 i = 0; i < data.Spans.LinkCount && !hit; i++)
                {
                    f32 x0 = 0.0f;
                    f32 x1 = 0.0f;
                    if (LinkBounds(data.Spans.Links[i], layout->Lines[lineIndex], range, left, &x0, &x1)
                        && (f32)point.X >= x0 && (f32)point.X <= x1)
                    {
                        hit = data.Spans.Links[i].LinkId;
                    }
                }
            }
            TextCore::ReleasePreparedLines(&prepared);
            SArena_EndScratch(scratch);
            return hit;
        }

        TextCore::SelectionText SelectionTextOf(const Result::Data& data, const TextCore::Layout* layout)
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

        Size32 MeasureRichText(LayoutNode* node, Constraints constraints)
        {
            auto* data = &AsElement(node)->DataAs<Result>();
            return Internal::MeasureTextBlock(node, &data->Text, data->Spans, constraints);
        }

        void RenderRichText(Element* element)
        {
            DefaultRenderBackground(element);
            auto* data = &element->DataAs<Result>();
            TextCore::PaintLayers layers = {};
            layers.Paints = data->Spans.Paints;
            layers.PaintCount = data->Spans.PaintCount;
            layers.Backgrounds = data->Spans.Backgrounds;
            layers.BackgroundCount = data->Spans.BackgroundCount;
            if (data->Selectable && !data->Selection.IsEmpty())
            {
                layers.SelectionStart = data->Selection.Low();
                layers.SelectionEnd = data->Selection.High();
                layers.SelectionColor = data->SelectionColor;
            }
            data->LineCount = Internal::DrawTextBlock(&data->Text, data->Spans, element->Geometry.ContentRect,
                Internal::VisibleClipRect(element), layers);
        }

        void ProcessPointer(Element& element, Result::Data* data, Result* result)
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

        Result FinishRichText(Element& element, Result::Data& data, const Options& options, bool interactive,
            bool selectable, bool disabled)
        {
            const u32 length = TextLength(data);
            TextCore::Select(&data.Selection, data.Selection.Cursor, data.Selection.Mark, length);
            data.SelectionColor = Theme::GetColor(Theme::ColorToken::Selection);
            data.Selectable = selectable;
            data.HoveredLink = {};

            Result result = MakeResult<Result>(ResultFromElement(&element));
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

            const bool hasLinks = data.Spans.LinkCount > 0;
            if (!disabled && hasLinks && result.KeyboardFocus != KeyboardFocusState::None)
            {
                if (data.FocusedLinkIndex < 0 || (u32)data.FocusedLinkIndex >= data.Spans.LinkCount) data.FocusedLinkIndex = 0;
                if (result.Navigate.Valid)
                {
                    const i32 dir = result.Navigate.DeltaX != 0 ? result.Navigate.DeltaX : result.Navigate.DeltaY;
                    if (dir != 0)
                    {
                        const u32 curId = data.Spans.Links[data.FocusedLinkIndex].LinkId;
                        const u32 count = data.Spans.LinkCount;
                        for (u32 step = 1; step <= count; ++step)
                        {
                            const i32 next = (i32)(((i32)data.FocusedLinkIndex + (dir > 0 ? (i32)step : -(i32)step) + (i32)count * 2) % (i32)count);
                            if (data.Spans.Links[next].LinkId != curId)
                            {
                                data.FocusedLinkIndex = next;
                                break;
                            }
                        }
                    }
                }
                data.FocusedLink = data.Spans.Links[data.FocusedLinkIndex].LinkId;
                if ((result.Submitted || result.SpacePressed) && !result.ClickedLink)
                {
                    result.ClickedLink = data.FocusedLink;
                }
            }
            else
            {
                data.FocusedLink = {};
                if (result.KeyboardFocus == KeyboardFocusState::None) data.FocusedLinkIndex = -1;
            }

            if ((data.HoveredLink || data.FocusedLink) && data.Spans.PaintCount > 0)
            {
                auto* paints = SArena_PushArray<Renderer::Text::PaintSpan>(GetArena(), data.Spans.PaintCount);
                memcpy(paints, data.Spans.Paints, (size_t)data.Spans.PaintCount * sizeof(Renderer::Text::PaintSpan));
                for (u32 i = 0; i < data.Spans.LinkCount; i++)
                {
                    const TextCore::LinkMark& mark = data.Spans.Links[i];
                    const bool matchHover = data.HoveredLink && mark.LinkId == data.HoveredLink.Value;
                    const bool matchFocus = data.FocusedLink && mark.LinkId == data.FocusedLink.Value;
                    if ((!matchHover && !matchFocus) || mark.PaintIndex == UINT32_MAX) continue;
                    Renderer::Text::PaintSpan& paint = paints[mark.PaintIndex];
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

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 10);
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
        Json::ObjectSet(arena, &value, S("focusedLink"), data.FocusedLink ? Json::MakeNumber(data.FocusedLink.Value) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("wrap"), Json::MakeBool(data.Text.Wrapping == TextWrap::Wrap));
        Json::ObjectSet(arena, &value, S("truncated"), Json::MakeBool(data.Text.Truncated));
        return value;
    }

    namespace
    {
        Element& BeginRichTextElement(const SChar* id, const Options& options, bool hasLinks, bool* outInteractive)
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
                if (selectable || hasLinks)
                {
                    resolved.Behavior.KeyboardFocusable = resolved.Behavior.KeyboardFocusable.Or(true);
                    resolved.Behavior.KeyboardActivatable = resolved.Behavior.KeyboardActivatable.Or(true);
                }
            }

            Element& element = MakeElement<Result>(id, resolved);
            element.Style.RenderBackground = RenderRichText;
            element.Measure = MeasureRichText;
            element.ContentMinHeightIsNatural = 1;
            return element;
        }

        u16 ResolveBaseStyleFlags(const Options& options, const InheritedStyle* inherited)
        {
            static const InheritedStyle s_none = {};
            const InheritedStyle& from = inherited ? *inherited : s_none;
            return options.Text.StyleFlags.Or(from.StyleFlags).Or(Renderer::TextStyle_None);
        }
    }

    Result Build(const SChar* id, SString text, const Span* spans, u32 spanCount, const Options& options)
    {
        bool hasLinks = false;
        for (u32 i = 0; spans && i < spanCount && !hasLinks; i++) hasLinks = (bool)spans[i].LinkId;

        bool interactive = false;
        Element& element = BeginRichTextElement(id, options, hasLinks, &interactive);
        const InheritedStyle* inherited = IsComponentPart(id) ? nullptr : &GetInheritedStyle();
        const u16 baseStyleFlags = ResolveBaseStyleFlags(options, inherited);
        const Color linkColor = Theme::GetColor(Theme::ColorToken::Accent);
        const u32 textLen = text.Data ? text.Data->Length : 0;

        auto& data = element.DataAs<Result>();
        data.Spans = {};
        if (spans && spanCount > 0 && textLen > 0)
        {
            const SArenaTemp scratch = SArena_BeginScratch();
            auto* input = SArena_PushArray<TextCore::SpanInput>(scratch.Arena, spanCount);
            for (u32 i = 0; i < spanCount; i++) input[i] = ToSpanInput(spans[i]);
            TextCore::FlattenSpans(GetArena(), 0, textLen, baseStyleFlags, linkColor, input, spanCount, true, &data.Spans);
            SArena_EndScratch(scratch);
        }
        data.InputSpanCount = spanCount;

        if (!Internal::TryReuseTextBlockInPlace(&data.Text, text, options, inherited, data.Spans))
        {
            Internal::InitText(&data.Text, CopyFrameString(text), options, inherited);
        }

        return FinishRichText(element, data, options, interactive, options._Selectable, options.Behavior.Disabled.Or(false));
    }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!state || !state->Core);
        const InheritedStyle* inherited = IsComponentPart(id) ? nullptr : &GetInheritedStyle();
        EnsureStateFlattened(state, ResolveBaseStyleFlags(options, inherited), Theme::GetColor(Theme::ColorToken::Accent));

        bool interactive = false;
        Element& element = BeginRichTextElement(id, options, state->Flattened.LinkCount > 0, &interactive);

        auto& data = element.DataAs<Result>();
        data.Spans = state->Flattened;
        data.InputSpanCount = state->InputSpanCount;

        state->BuiltFrame = UI::GetCurrentFrame();
        Internal::InitRetainedText(&data.Text, state->Core, options, inherited);
        return FinishRichText(element, data, options, interactive, options._Selectable, options.Behavior.Disabled.Or(false));
    }
}
