#include "loopui/pch.h"
#include "loopui/core/perf_internal.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/divider.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/scroll_core.h"
#include "loopui/ui/components/primitives/scrollbar.h"
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI::TextInput
{
    struct Result::Data
    {
        TextCore::EditRenderData Edit = {};
        ValidationState Status = ValidationState::None;
        bool Password = false;
        bool Masked = false;
    };

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 9);
        TextCore::CaptureEditData(arena, &value, data.Edit, data.Masked);
        Json::ObjectSet(arena, &value, S("multiline"), Json::MakeBool(data.Edit.Frame.Multiline));
        Json::ObjectSet(arena, &value, S("password"), Json::MakeBool(data.Password));
        Json::ObjectSet(arena, &value, S("masked"), Json::MakeBool(data.Masked));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        return value;
    }

    namespace
    {
        constexpr u16 c_minFieldWidthDesign = 120;

        constexpr ComponentSize c_affixButtonSize = ComponentSize::Small;
        constexpr u16 c_affixDividerHeightDesign = 16;

        void RenderAffixText(const SChar* id, const SChar* text, u16 fontSize)
        {
            if (text && text[0])
            {
                Text(id, SString_FromCStr(GetArena(), text),
                    TextOptions{}.FontColor(Chrome::FieldAffixColor()).FontSize(fontSize).FlexShrink(0).TextWrap(TextWrap::NoWrap));
            }
        }

        ButtonOptions AffixButtonOptions(u16 fontSize)
        {
            return ButtonOptions{}
                .Ghost()
                .Size(c_affixButtonSize)
                .FontColor(Chrome::FieldAffixColor())
                .FontSize(fontSize)
                .FlexShrink(0)
                .AlignSelf(AlignSelf::Center)
                .KeyboardFocusable(false)
                .SuppressKeyboardFocusRing();
        }

        u16 AffordanceInset(ComponentSize size) { return ComponentPadding(size).Top; }
    }

    struct State
    {
        TextCore::State* Edit = nullptr;

        f32 ScrollX = 0.0f;
        ScrollCore::LinearState ScrollY = {};
        f32 LastContentWidth = 0.0f;
        TextCore::EditSession Session = {};
        u8 Revealed : 1 = false;

        struct BuildFrame
        {
            Element* Container = nullptr;
            Element* TextArea = nullptr;
            Element* Scrollbar = nullptr;
            const TextCore::Layout* Layout = nullptr;
            const SChar* FontFamily = nullptr;
            const SChar* Placeholder = nullptr;
            TextHighlightCallback Highlights = nullptr;
            void* HighlightsUserData = nullptr;
            f32 WrapWidth = 0.0f;
            u16 FontSize = 0;
            u16 StyleFlags = Renderer::TextStyle_None;
            u16 LineHeight = 0;
            u16 MinLines = 1;
            u16 MaxLines = 0;
            u8 Multiline : 1 = false;
            u8 FitToText : 1 = false;
            u8 Password : 1 = false;
            u8 Masked : 1 = false;
            u8 AutoFocus : 1 = false;
            u8 LeadingButtonClicked : 1 = false;
            u8 TrailingButtonClicked : 1 = false;
            u8 ClearClicked : 1 = false;
        };
        BuildFrame _Frame = {};
    };

    f32 ComputeHeightNoBorder(ComponentSize size, bool hasButtonAffordance)
    {
        f32 content = ComputeControlHeightNoBorder(size);
        if (hasButtonAffordance)
        {
            Padding padding = ComponentPadding(size);
            f32 tallest = max(ComputeControlHeight(c_affixButtonSize), (f32)Sp(c_affixDividerHeightDesign));
            content = max(content, tallest + (f32)padding.Top + (f32)padding.Bottom);
        }
        return content;
    }

    namespace
    {
        void DestroyState(State* state) { TextCore::ReleaseState(state->Edit); }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::TextInput::State");
    }

    State* MakeState(u32 initialCapacity)
    {
        State* state = g_statePool.Alloc();
        state->Edit = TextCore::MakeState(
            { .Editable = true, .InitialCapacity = initialCapacity,
                .BufferReserve = TextCore::FieldBufferReserve, .UndoBudgetBytes = TextCore::FieldUndoBudget });
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    SString Text(State* state)
    {
        if (!state) return {};
        return TextCore::GetText(state->Edit);
    }

    void SetText(State* state, const SChar* text, u32 length)
    {
        if (!state) return;
        TextCore::SetText(state->Edit, text, length);
    }

    void Clear(State* state)
    {
        if (!state) return;
        TextCore::Clear(state->Edit);
    }

    u64 Revision(const State* state)
    {
        return state ? TextCore::GetRevision(state->Edit) : 0;
    }

    void RequestFocus(State* state, bool selectAll)
    {
        if (state) TextCore::RequestEditFocus(&state->Session, selectAll);
    }

    bool IsFocused(const State* state) { return state && state->Session.WasKeyboardActive; }

    namespace
    {
        struct TextAreaResult : ElementResult
        {
            static constexpr const SChar* TypeName = S("textInputArea");
            struct Data { ElementID Owner = {}; };
            static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
        };

        void RenderTextArea(Element* element)
        {
            Element* owner = GetElement(element->DataAs<TextAreaResult>().Owner);
            if (!owner || !owner->Is<Result>()) return;
            TextCore::PaintEdit(owner->DataAs<Result>().Edit, element->Geometry.ContentRect);
        }

        Size FitToTextWidth(const TextCore::Layout* layout, u32 textLength, const SChar* placeholder, const SChar* fontFamily,
            u16 fontSize, u16 styleFlags)
        {
            f32 contentWidth = layout ? layout->ContentWidth : 0.0f;
            if (textLength == 0 && placeholder)
            {
                contentWidth =
                    (f32)Renderer::MeasureString(placeholder, (u32)SStr_Length(placeholder), fontFamily, fontSize, styleFlags).Width;
            }

            f32 width = ceilf(max(contentWidth, 0.0f)) + 2.0f;
            return SizePixels((u16)(width > (f32)UINT16_MAX ? (f32)UINT16_MAX : width));
        }

        u16 TextAreaHeight(const TextCore::Layout* layout, u16 lineHeight, u16 minLines, u16 maxLines)
        {
            u32 visibleLines = max(layout->LineCount, (u32)max(minLines, (u16)1));
            if (maxLines > 0) visibleLines = min(visibleLines, (u32)max(maxLines, minLines));
            return (u16)min((u32)lineHeight * visibleLines, (u32)UINT16_MAX);
        }

        f32 ComputeScrollX(const TextCore::Layout* layout, u32 cursor, f32 current, f32 viewportWidth, bool wraps)
        {
            if (!layout || viewportWidth <= 0.0f || wraps) return 0.0f;
            const TextCore::Caret caret = TextCore::CaretFromIndex(layout, cursor);
            return TextCore::ScrollCaretX(caret.X, current, layout->ContentWidth, viewportWidth);
        }

        f32 MaxScrollY(const TextCore::Layout* layout, f32 viewportHeight, bool multiline)
        {
            if (!multiline || !layout || viewportHeight <= 0.0f) return 0.0f;
            return max(0.0f, (f32)layout->LineCount * layout->LineHeight - viewportHeight);
        }

        f32 RevealCaretY(const TextCore::Layout* layout, u32 cursor, f32 offset, f32 viewportHeight, f32 maxScroll)
        {
            if (maxScroll <= 0.0f) return 0.0f;
            const TextCore::Caret caret = TextCore::CaretFromIndex(layout, cursor);
            const f32 caretTop = (f32)caret.LineIndex * layout->LineHeight;
            const f32 caretBottom = caretTop + layout->LineHeight;
            if (caretTop < offset) offset = caretTop;
            if (caretBottom > offset + viewportHeight) offset = caretBottom - viewportHeight;
            return min(max(offset, 0.0f), maxScroll);
        }

        constexpr SChar c_maskGlyph = (SChar)0x2022;

        const TextCore::Layout* ResolveDisplayLayout(State* state, bool masked, f32 wrapWidth, const SChar* fontFamily,
            u16 fontSize, u16 styleFlags)
        {
            if (!masked) return TextCore::ResolveLayout(state->Edit, GetArena(), wrapWidth, fontFamily, fontSize, styleFlags);
            const u32 length = TextCore::GetText(state->Edit).Data->Length;
            SChar* bullets = length ? SArena_PushArray<SChar>(GetArena(), length) : nullptr;
            for (u32 i = 0; i < length; ++i) bullets[i] = c_maskGlyph;
            return TextCore::LayoutOf(TextCore::AcquireLayout(
                { bullets, length, fontFamily, fontSize, styleFlags, 0.0f, nullptr, 0 }, GetArena()));
        }

    }

    Element& Begin(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!id);
        S_FAIL_IF(!state);

        bool password = options._Password;
        bool multiline = options._Multiline && !password;
        TextCore::BeginEditFrame(&state->Session, state->Edit, multiline, options._ReadOnly, password, options._MaxLength);
        bool masked = password && !state->Revealed;

        ComponentSize size = EffectiveComponentSize(options._Size);
        ComponentMetrics metrics = GetComponentMetrics(size);
        const SChar* fontFamily = options.Text.FontFamily;
        u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        u16 styleFlags = options.Text.StyleFlags.Or(Renderer::TextStyle_None);

        u16 lineHeight = Renderer::MeasureInlineLineHeight(fontFamily, fontSize, styleFlags);

        bool fitToText = options.Layout.Width.Set && options.Layout.Width.Value.Kind == SizeKind::Fit;

        f32 wrapWidth = (multiline && options._WrapText && !fitToText) ? state->LastContentWidth : 0.0f;

        state->_Frame.WrapWidth = wrapWidth;
        state->_Frame.Multiline = multiline;
        state->_Frame.FitToText = fitToText;
        state->_Frame.Password = password;
        state->_Frame.Masked = masked;
        state->_Frame.AutoFocus = options._AutoFocus;
        const SChar* placeholder = CopyFrameText(options._Placeholder);
        state->_Frame.Placeholder = placeholder;
        state->_Frame.LineHeight = lineHeight;
        state->_Frame.MinLines = options._MinLines;
        state->_Frame.MaxLines = options._MaxLines;

        ElementOptions defaults = Chrome::FieldFrame(size, options._Style, options._Status)
                                      .Width(SizeFill())
                                      .MinWidth(fitToText ? SizePixels(0) : SizePixels(Sp(c_minFieldWidthDesign)))
                                      .Height(SizeFit())
                                      .Row()
                                      .AlignItems(multiline ? AlignItems::Start : AlignItems::Center)
                                      .KeyboardActivatable();

        const bool disabled = options.Behavior.Disabled.Or(false);
        const bool revealButton = password && options._Revealable && !options._TrailingButton;
        const bool canClear = options._Clearable && !options._ReadOnly && !disabled && !revealButton && !options._TrailingButton;
        const SString liveText = TextCore::PeekText(state->Edit);
        const bool showClearButton = canClear && liveText.Data && liveText.Data->Length > 0;

        Icons::Icon trailingButton = options._TrailingButton;
        if (revealButton) trailingButton = state->Revealed ? IconId::Hide : IconId::View;
        else if (showClearButton) trailingButton = IconId::Clear;

        const Icons::Icon trailingLayoutIcon = trailingButton ? trailingButton : (canClear ? Icons::Icon(IconId::Clear) : Icons::Icon{});
        ButtonOptions affixButton = AffixButtonOptions(fontSize);
        if ((options._LeadingButton || trailingLayoutIcon) && !options.Layout.Padding)
        {
            u16 inset = AffordanceInset(size);
            Icons::Icon measured = trailingLayoutIcon ? trailingLayoutIcon : options._LeadingButton;
            Padding padding = metrics.Insets;

            if (!multiline && options._Style == FieldStyle::Outlined && !options.Layout.Height.Set)
            {
                const AffixFit fit = FitAffixButton(measured, fontSize, size, c_affixButtonSize);
                padding.Top = padding.Bottom = fit.FieldPadV;
                affixButton.Padding(fit.Button);
            }

            u16 glyphInset = (u16)(inset + ResolveIconButtonPadding(measured, affixButton).Left);
            padding.Left = options._LeadingButton ? inset : glyphInset;
            padding.Right = trailingButton ? inset : glyphInset;
            defaults.Layout.Padding = padding;
        }

        if (!options.Layout.Height.Set)
        {
            defaults.Layout.MinHeight = ControlMinHeight(size, options.Layout.Border.Or(ControlBorder()));
        }
        // Hover/press states on text inputs use interactive border transitions rather than fill washes over text.
        defaults.Behavior.SuppressHoverOverlay = true;
        defaults.Behavior.SuppressPressedOverlay = true;

        ElementOptions co = MergeElementOptions(options, defaults);
        co.Behavior.MouseClickable = co.Behavior.MouseClickable.Or(true);
        co.Behavior.Hoverable = co.Behavior.Hoverable.Or(true);
        co.Style.Cursor = Cursor::IBeam;

        Element& container = BeginContainer<Result>(id, co);

        const TextCore::Layout* layout = ResolveDisplayLayout(state, masked, wrapWidth, fontFamily, fontSize, styleFlags);
        state->_Frame.Layout = layout;

        IconOptions affixOpts = IconOptions{}.FontColor(Chrome::FieldAffixColor()).FontSize(fontSize).FlexShrink(0);

        state->_Frame.LeadingButtonClicked = false;
        if (options._LeadingButton)
        {
            state->_Frame.LeadingButtonClicked =
                IconButton(S("__text_input_leading_button"), options._LeadingButton, affixButton).Activated();
        }
        else if (options._LeadingIcon)
        {
            Icon(S("__leading_icon"), options._LeadingIcon, affixOpts);
        }

        RenderAffixText(S("__prefix"), options._Prefix, fontSize);

        Result::Data* renderData = &container.DataAs<Result>();
        *renderData = {};
        renderData->Edit.ReadOnly = options._ReadOnly;
        renderData->Edit.EditorIdentity = container.ID;
        renderData->Edit.Palette = TextCore::PaletteFor(options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::Text)));
        renderData->Status = options._Status;
        renderData->Password = password;
        renderData->Masked = masked;

        ElementOptions textAreaOpts = {};
        if (fitToText)
        {
            textAreaOpts.Layout.Width = FitToTextWidth(layout, layout->TextLength, options._Placeholder, fontFamily, fontSize, styleFlags);
        }
        else
        {
            textAreaOpts.Layout.Width = SizeFill();
            textAreaOpts.Layout.FlexGrow = 1;
        }
        const u16 textAreaHeight = TextAreaHeight(layout, lineHeight, options._MinLines, options._MaxLines);
        const f32 maxScrollY = MaxScrollY(layout, (f32)textAreaHeight, multiline);
        textAreaOpts.Layout.Height = SizePixels(textAreaHeight);
        textAreaOpts.Style.RenderBackground = RenderTextArea;
        if (maxScrollY > 0.0f) textAreaOpts.Layout.Overflow = Overflow::Scroll;
        Element& textArea = MakeElement<TextAreaResult>(S("__text_input_text_area"), textAreaOpts);
        textArea.DataAs<TextAreaResult>().Owner = container.ID;

        ConsumeScrollEvents(textArea.ID, ScrollAxes::Vertical, [&](const Event& evt, WheelDelta delta)
        {
            if (delta.Y != 0.0f) ScrollCore::ApplyDelta(&state->ScrollY, delta.Y, 0.0f, maxScrollY, !evt.IsPreciseScroll());
        });
        ScrollCore::ClampState(&state->ScrollY, 0.0f, maxScrollY);
        ReportScrollEnds(&textArea, state->ScrollY.Target <= 0.0f, state->ScrollY.Target >= maxScrollY, true, true);
        if (ScrollCore::Advance(&state->ScrollY, GetAnimationRate())) UI::RequestNextFrame(UI::FrameReason::Animation);

        state->_Frame.Scrollbar = nullptr;
        if (maxScrollY > 0.0f)
        {
            BeginParent(&textArea);
            const ScrollbarResult bar = Scrollbar(S("__text_input_scrollbar"), ScrollbarParams{
                                                                                    .ViewportExtent = (f32)textAreaHeight,
                                                                                    .ContentExtent = (f32)textAreaHeight + maxScrollY,
                                                                                    .ScrollPixels = ScrollCore::Displayed(state->ScrollY),
                                                                                });
            EndParent();
            if (bar.Changed) ScrollCore::SnapTo(&state->ScrollY, min(max(bar.ScrollPixels, 0.0f), maxScrollY));
            state->_Frame.Scrollbar = bar.Box;
        }

        RenderAffixText(S("__suffix"), options._Suffix, fontSize);

        if (options._TrailingIcon)
        {
            Icon(S("__trailing_icon"), options._TrailingIcon, affixOpts);
        }

        state->_Frame.TrailingButtonClicked = false;
        state->_Frame.ClearClicked = false;
        if (trailingButton)
        {
            BeginContainer(S("__text_input_trailing_cluster"), ElementOptions{}
                                                                   .Row()
                                                                   .Width(SizeFit())
                                                                   .Height(SizeFit())
                                                                   .Gap(AffordanceInset(size))
                                                                   .FlexShrink(0)
                                                                   .AlignItems(AlignItems::Center)
                                                                   .AlignSelf(AlignSelf::Center));
            {
                if (options._TrailingButtonDivider && !showClearButton)
                {
                    Divider(S("__text_input_trailing_divider"),
                        DividerOptions{}.Vertical().Height(SizePixels(Sp(c_affixDividerHeightDesign))).AlignSelf(AlignSelf::Center));
                }

                const SChar* buttonID = showClearButton ? S("__text_input_clear_button") : S("__text_input_trailing_button");
                bool clicked = IconButton(buttonID, trailingButton, affixButton).Activated();
                if (showClearButton) state->_Frame.ClearClicked = clicked;
                else if (!revealButton) state->_Frame.TrailingButtonClicked = clicked;
                else if (clicked)
                {
                    state->Revealed = !state->Revealed;
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }
            }
            EndContainer();
        }

        state->_Frame.Container = &container;
        state->_Frame.TextArea = &textArea;
        state->_Frame.FontFamily = fontFamily;
        state->_Frame.FontSize = fontSize;
        state->_Frame.StyleFlags = styleFlags;
        state->_Frame.Highlights = options._Highlights;
        state->_Frame.HighlightsUserData = options._HighlightsUserData;

        return container;
    }

    Result End(State* state)
    {
        S_FAIL_IF(!state);
        S_FAIL_IF(!state->_Frame.Container);
        S_FAIL_IF(!state->_Frame.TextArea);

        const State::BuildFrame frame = state->_Frame;
        state->_Frame = {};
        Element& container = *frame.Container;
        Element& textArea = *frame.TextArea;
        const SChar* fontFamily = frame.FontFamily;
        u16 fontSize = frame.FontSize;
        u16 styleFlags = frame.StyleFlags;
        bool multiline = frame.Multiline;
        TextCore::State* edit = state->Edit;

        ElementResult containerResult = EndContainer();
        const u32 prevPerfScope = Perf::SetScope(container.PerfPlace);

        f32 contentWidth = (f32)(textArea.Geometry.ContentRect.Right - textArea.Geometry.ContentRect.Left);
        f32 contentHeight = (f32)(textArea.Geometry.ContentRect.Bottom - textArea.Geometry.ContentRect.Top);
        state->LastContentWidth = contentWidth;

        const bool focusRequested = TextCore::ApplyFocusRequests(&state->Session, edit, container.ID, frame.AutoFocus);

        const bool masked = frame.Password && !state->Revealed;
        const SString currentText = TextCore::PeekText(edit);
        const u32 currentLength = currentText.Data ? currentText.Data->Length : 0;
        const bool layoutValid = masked == frame.Masked
            && (masked ? (frame.Layout && frame.Layout->TextLength == currentLength)
                       : TextCore::GetLayout(edit) == frame.Layout);
        const TextCore::Layout* layout = layoutValid
            ? frame.Layout
            : ResolveDisplayLayout(state, masked, frame.WrapWidth, fontFamily, fontSize, styleFlags);

        TextCore::EditView view = {};
        view.FocusTarget = container.ID;
        view.TextElement = &textArea;
        view.Layout = layout;
        view.TextRect = textArea.Geometry.ContentRect;
        view.ScrollX = state->ScrollX;
        view.ScrollOffsetY = ScrollCore::Displayed(state->ScrollY);
        view.ViewportHeight = contentHeight;
        view.SelectLineOnTripleClick = multiline;
        const bool caretAtStart = TextCore::GetCursor(edit) == 0 && TextCore::GetMark(edit) == 0;
        const TextCore::EditOutcome outcome = TextCore::ProcessEditInput(&state->Session, edit, containerResult, view);
        bool cleared = false;
        if (frame.ClearClicked && !TextCore::GetConfig(edit).ReadOnly)
        {
            TextCore::Clear(edit);
            TextCore::RequestEditFocus(&state->Session, false);
            UI::RequestNextFrame(UI::FrameReason::Input);
            cleared = true;
        }
        const bool changed = outcome.Changed || cleared;
        const bool backspaceAtStart = caretAtStart && containerResult.Edit.Valid
            && containerResult.Edit.Op == Input::EditOp::Delete && containerResult.Edit.DeltaX < 0;

        if (changed) layout = ResolveDisplayLayout(state, masked, frame.WrapWidth, fontFamily, fontSize, styleFlags);

        u32 cursor = TextCore::GetCursor(edit);

        if (frame.FitToText)
        {
            textArea.Layout.Width = FitToTextWidth(layout, layout->TextLength, frame.Placeholder, fontFamily, fontSize, styleFlags);
        }
        Perf::SetScope(prevPerfScope);
        u16 textAreaHeight = TextAreaHeight(layout, frame.LineHeight, frame.MinLines, frame.MaxLines);
        textArea.Layout.Height = SizePixels(textAreaHeight);
        contentHeight = (f32)textAreaHeight;

        bool wraps = (multiline && frame.WrapWidth > 0.0f) || frame.FitToText;
        state->ScrollX = ComputeScrollX(layout, cursor, state->ScrollX, contentWidth, wraps);

        const bool caretMoved = outcome.CaretMoved || focusRequested;
        const f32 maxScrollY = MaxScrollY(layout, contentHeight, multiline);
        if (caretMoved)
        {
            ScrollCore::SnapTo(&state->ScrollY, RevealCaretY(layout, cursor, ScrollCore::Displayed(state->ScrollY), contentHeight, maxScrollY));
        }
        ScrollCore::ClampState(&state->ScrollY, 0.0f, maxScrollY);
        const f32 scrollY = ScrollCore::Displayed(state->ScrollY);
        if (frame.Scrollbar)
        {
            ScrollbarParams& bar = frame.Scrollbar->DataAs<ScrollbarResult>().Params;
            bar.ViewportExtent = contentHeight;
            bar.ContentExtent = contentHeight + maxScrollY;
            bar.ScrollPixels = scrollY;
        }

        Result::Data* renderData = &container.DataAs<Result>();
        renderData->Masked = masked;
        TextCore::CommitEditFrame(&renderData->Edit, edit, layout, frame.Placeholder, state->ScrollX, 0, scrollY, state->Session, multiline);
        if (!masked && frame.Highlights)
        {
            TextCore::CollectEditHighlights(&renderData->Edit, edit, contentHeight, frame.Highlights, frame.HighlightsUserData);
        }

        Result result = MakeResult<Result>(containerResult);
        result.Changed = changed;
        result.Cleared = cleared;
        result.LeadingButtonClicked = frame.LeadingButtonClicked;
        result.TrailingButtonClicked = frame.TrailingButtonClicked;
        result.BackspaceAtStart = backspaceAtStart;
        result.Submitted = containerResult.Submitted
            && TextCore::SubmitSurfaces(TextCore::GetConfig(edit), containerResult.SubmitModifiers);
        result.SubmitModifiers = result.Submitted ? containerResult.SubmitModifiers : (u16)0;
        return result;
    }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        Begin(id, state, options);
        return End(state);
    }
}
