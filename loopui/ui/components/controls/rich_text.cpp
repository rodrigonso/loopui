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
        Renderer::FontSpec FlatBaseFace = {};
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
            auto* copied = SArena_PushArray<Span>(state->SpanArena, spanCount);
            for (u32 i = 0; i < spanCount; i++)
            {
                copied[i] = spans[i];
                copied[i].FontFamily = TextCore::InternFontFamily(spans[i].FontFamily);
                copied[i].DecorationThickness = Renderer::SanitizeDecorationThickness(spans[i].DecorationThickness);
            }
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
        void EnsureStateFlattened(State* state, const Renderer::FontSpec& baseFace, Color linkColor)
        {
            if (state->FlatValid && state->FlatRevision == state->SpanRevision && state->FlatBaseFace == baseFace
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
                TextCore::FlattenSpans(state->FlatArena, 0, state->TextLength, baseFace, linkColor, state->InputSpans,
                    state->InputSpanCount, true, &state->Flattened);
            }
            state->FlatRevision = state->SpanRevision;
            state->FlatBaseFace = baseFace;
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

        bool LinkBounds(const TextCore::LinkMark& mark, const TextCore::Line& line, const TextCore::VisibleLine& visible,
            f32* outLeft, f32* outRight)
        {
            const u32 start = max(mark.Start, line.Start);
            const u32 end = min(mark.Start + mark.Length, line.Start + visible.Range.Length);
            if (end <= start) return false;
            const f32 x0 = visible.Left + TextCore::XFromIndex(visible.Range, start - line.Start);
            const f32 x1 = visible.Left + TextCore::XFromIndex(visible.Range, end - line.Start);
            *outLeft = min(x0, x1) - (f32)mark.HorizontalPadding;
            *outRight = max(x0, x1) + (f32)mark.HorizontalPadding;
            return true;
        }

        Opt<u32> LinkAt(const Result::Data& data, const TextCore::Block& block, Point32 point)
        {
            const TextCore::Layout* layout = block.Layout;
            if (data.Spans.LinkCount == 0 || !layout || point.Y < block.Top || block.LineHeight <= 0.0f) return {};
            const u32 lineIndex = (u32)((f32)(point.Y - block.Top) / block.LineHeight);
            if (lineIndex >= block.LineCount) return {};

            const SArenaTemp scratch = SArena_BeginScratch();
            TextCore::PreparedLines prepared = {};
            TextCore::PrepareLines(layout, lineIndex, lineIndex + 1, &prepared, scratch.Arena, block.Overflow, block.EllipsizedLine);
            TextCore::ShapedRange range = {};
            Opt<u32> hit = {};
            if (TextCore::GetShapedRange(layout, lineIndex, &prepared, &range))
            {
                const TextCore::VisibleLine visible = TextCore::ResolveVisibleLine(block, lineIndex, range);
                for (u32 i = 0; i < data.Spans.LinkCount && !hit; i++)
                {
                    f32 x0 = 0.0f;
                    f32 x1 = 0.0f;
                    if (LinkBounds(data.Spans.Links[i], layout->Lines[lineIndex], visible, &x0, &x1)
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
                Internal::ApplySelectableTextPointer(element, &data->Selection, *result, &data->Text, block, mouse);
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
            if (data.Text.Overflow == Renderer::TextOverflow::Ellipsis)
            {
                if (!options.Layout.MinWidth) element.Layout.MinWidth = SizePixels(0);
                if (!options.Layout.Overflow) element.Layout.Overflow = Overflow::Hidden;
            }
            const u32 length = TextLength(data);
            if (!selectable) data.Selection = {};
            else TextCore::Select(&data.Selection, data.Selection.Cursor, data.Selection.Mark, length);
            data.SelectionColor = Theme::GetColor(Theme::ColorToken::Selection);
            data.Selectable = selectable;
            data.HoveredLink = {};

            Result result = MakeResult<Result>(ResultFromElement(&element));
            if (interactive) ProcessPointer(element, &data, &result);

            if (selectable && !disabled) Internal::HandleSelectableTextKeys(&data.Selection, result, &data.Text, length);

            const bool hasLinks = data.Spans.LinkCount > 0;
            if (!disabled && hasLinks && result.KeyboardFocus != KeyboardFocusState::None)
            {
                if (data.FocusedLinkIndex < 0 || (u32)data.FocusedLinkIndex >= data.Spans.LinkCount) data.FocusedLinkIndex = 0;
                for (const KeyboardOp& op : TakeKeyboardInput(result.Box))
                {
                    if (op.Kind == KeyboardOpKind::Navigate)
                    {
                        const i32 dir = op.Navigate.DeltaX != 0 ? op.Navigate.DeltaX : op.Navigate.DeltaY;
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
                    else if ((op.Kind == KeyboardOpKind::Submit || op.Kind == KeyboardOpKind::Space) && !result.ClickedLink)
                    {
                        result.ClickedLink = data.Spans.Links[data.FocusedLinkIndex].LinkId;
                    }
                }
                data.FocusedLink = data.Spans.Links[data.FocusedLinkIndex].LinkId;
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
                    paint.Decorations = (u8)(paint.Decorations.Or(data.Text.Decorations) | Renderer::TextDecoration_Underline);
                }
                data.Spans.Paints = paints;
            }

            if (!options.Style.Cursor && !disabled)
            {
                const Cursor cursor = data.HoveredLink ? Cursor::Hand : (selectable ? Cursor::IBeam : Cursor::Arrow);
                Internal::SetElementCursor(element, cursor);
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
        Json::ObjectSet(arena, &value, S("maxLines"), Json::MakeNumber(data.Text.MaxLines));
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
            Internal::ApplyTextInteractionBehavior(&resolved.Behavior, interactive, selectable || hasLinks);

            Element& element = MakeElement<Result>(id, resolved);
            element.Style.RenderBackground = RenderRichText;
            element.Measure = MeasureRichText;
            element.ContentMinHeightIsNatural = 1;
            return element;
        }

        Renderer::FontSpec ResolveBaseFace(const Options& options, const InheritedStyle* inherited)
        {
            const ElementText merged = inherited ? options.Text.WithDefaults(inherited->Text) : options.Text;
            Renderer::FontSpec face = merged.ToFontSpec(0);
            face.Family = nullptr;
            return face;
        }
    }

    Result Build(const SChar* id, SString text, const Span* spans, u32 spanCount, const Options& options)
    {
        bool hasLinks = false;
        for (u32 i = 0; spans && i < spanCount && !hasLinks; i++) hasLinks = (bool)spans[i].LinkId;

        bool interactive = false;
        Element& element = BeginRichTextElement(id, options, hasLinks, &interactive);
        const InheritedStyle* inherited = IsComponentPart(id) ? nullptr : &GetInheritedStyle();
        const Renderer::FontSpec baseFace = ResolveBaseFace(options, inherited);
        const Color linkColor = Theme::GetColor(Theme::ColorToken::Accent);
        const u32 textLen = text.Data ? text.Data->Length : 0;

        auto& data = element.DataAs<Result>();
        data.Spans = {};
        if (spans && spanCount > 0 && textLen > 0)
            TextCore::FlattenSpans(GetArena(), 0, textLen, baseFace, linkColor, spans, spanCount, true, &data.Spans);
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
        EnsureStateFlattened(state, ResolveBaseFace(options, inherited), Theme::GetColor(Theme::ColorToken::Accent));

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
