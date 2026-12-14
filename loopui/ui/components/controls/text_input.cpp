#include "loopui/pch.h"
#include "loopui/core/perf_internal.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/controls/text_input_internal.h"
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

        Button::Options AffixButtonOptions(u16 fontSize)
        {
            return Button::Options{}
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

    namespace
    {
        enum class Phase : u8
        {
            Leading,
            LeadingOpen,
            Body,
            TrailingOpen,
            Trailing,
            Finished,
        };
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
            Renderer::FontSpec Font = {};
            const SChar* Placeholder = nullptr;
            const SChar* Prefix = nullptr;
            const SChar* Suffix = nullptr;
            TextHighlightCallback Highlights = nullptr;
            void* HighlightsUserData = nullptr;
            Icons::Icon TrailingIcon = {};
            Icons::Icon TrailingButton = {};
            Color TextColor = {};
            Opt<Color> DecorationColor = {};
            f32 DecorationThickness = 0.0f;
            f32 WrapWidth = 0.0f;
            Opt<Padding> AffixButtonPadding = {};
            u16 FontSize = 0;
            u16 LineHeight = 0;
            u16 MinLines = 1;
            u16 MaxLines = 0;
            ComponentSize Size = ComponentSize::Medium;
            ValidationState Status = ValidationState::None;
            u8 Decorations = 0;
            Phase Step = Phase::Leading;
            u8 Multiline : 1 = false;
            u8 FitToText : 1 = false;
            u8 Password : 1 = false;
            u8 Masked : 1 = false;
            u8 ReadOnly : 1 = false;
            u8 AutoFocus : 1 = false;
            u8 RevealButton : 1 = false;
            u8 ShowClearButton : 1 = false;
            u8 TrailingButtonDivider : 1 = false;
            u8 LeadingButtonClicked : 1 = false;
            u8 TrailingButtonClicked : 1 = false;
            u8 ClearClicked : 1 = false;
        };
        static_assert(sizeof(BuildFrame) <= 256);
        BuildFrame* Frame = nullptr;
    };

    f32 ComputeHeightNoBorder(ComponentSize size, bool)
    {
        return ComputeControlHeightNoBorder(size);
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

        Size FitToTextWidth(const TextCore::Layout* layout, u32 textLength, const SChar* placeholder, Renderer::FontSpec font)
        {
            f32 contentWidth = layout ? layout->ContentWidth : 0.0f;
            if (textLength == 0 && placeholder)
            {
                contentWidth = (f32)Renderer::MeasureString(placeholder, (u32)SStr_Length(placeholder), font).Width;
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

        const TextCore::Layout* ResolveDisplayLayout(State* state, bool masked, f32 wrapWidth, Renderer::FontSpec font)
        {
            if (!masked) return TextCore::ResolveLayout(state->Edit, GetArena(), wrapWidth, font);
            const u32 length = TextCore::GetText(state->Edit).Data->Length;
            SChar* bullets = length ? SArena_PushArray<SChar>(GetArena(), length) : nullptr;
            for (u32 i = 0; i < length; ++i) bullets[i] = c_maskGlyph;
            return TextCore::LayoutOf(TextCore::AcquireLayout(
                { bullets, length, font, 0.0f, nullptr, 0 }, GetArena()));
        }

    }

    namespace
    {
        void EmitBody(State* state)
        {
            State::BuildFrame& frame = *state->Frame;
            Element& container = *frame.Container;
            const bool password = frame.Password;
            const bool masked = frame.Masked;
            const bool multiline = frame.Multiline;
            const bool fitToText = frame.FitToText;
            const u16 fontSize = frame.FontSize;
            const u16 lineHeight = frame.LineHeight;
            const Renderer::FontSpec font = frame.Font;
            const TextCore::Layout* layout = frame.Layout;

            RenderAffixText(S("__prefix"), frame.Prefix, fontSize);

            Result::Data* renderData = &container.DataAs<Result>();
            *renderData = {};
            renderData->Edit.ReadOnly = frame.ReadOnly;
            renderData->Edit.Decorations = frame.Decorations;
            renderData->Edit.DecorationColor = frame.DecorationColor;
            renderData->Edit.DecorationThickness = frame.DecorationThickness;
            renderData->Edit.EditorIdentity = container.ID;
            renderData->Edit.Palette = TextCore::PaletteFor(frame.TextColor);
            renderData->Status = frame.Status;
            renderData->Password = password;
            renderData->Masked = masked;

            ElementOptions textAreaOpts = {};
            if (fitToText)
            {
                textAreaOpts.Layout.Width = FitToTextWidth(layout, layout->TextLength, frame.Placeholder, font);
            }
            else
            {
                textAreaOpts.Layout.Width = SizeFill();
                textAreaOpts.Layout.FlexGrow = 1;
            }
            const u16 textAreaHeight = TextAreaHeight(layout, lineHeight, frame.MinLines, frame.MaxLines);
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

            frame.Scrollbar = nullptr;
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
                frame.Scrollbar = bar.Box;
            }

            RenderAffixText(S("__suffix"), frame.Suffix, fontSize);
            frame.TextArea = &textArea;
            frame.Step = Phase::Body;
        }

        void EmitTrailing(State* state)
        {
            State::BuildFrame& frame = *state->Frame;
            const ComponentSize size = frame.Size;
            const u16 fontSize = frame.FontSize;
            const bool showClearButton = frame.ShowClearButton;
            const bool revealButton = frame.RevealButton;
            const Icons::Icon trailingButton = frame.TrailingButton;

            if (frame.TrailingIcon)
            {
                Icon(S("__trailing_icon"), frame.TrailingIcon,
                    IconOptions{}.FontColor(Chrome::FieldAffixColor()).FontSize(fontSize).FlexShrink(0));
            }

            frame.TrailingButtonClicked = false;
            frame.ClearClicked = false;
            if (trailingButton)
            {
                Button::Options affixButton = AffixButtonOptions(fontSize);
                if (frame.AffixButtonPadding) affixButton.Padding(frame.AffixButtonPadding.Value);
                BeginContainer(S("__text_input_trailing_cluster"), ElementOptions{}
                                                                       .Row()
                                                                       .Width(SizeFit())
                                                                       .Height(SizeFit())
                                                                       .Gap(AffordanceInset(size))
                                                                       .FlexShrink(0)
                                                                       .AlignItems(AlignItems::Center)
                                                                       .AlignSelf(AlignSelf::Center));
                {
                    if (frame.TrailingButtonDivider && !showClearButton)
                    {
                        Divider(S("__text_input_trailing_divider"),
                            DividerOptions{}.Vertical().Height(SizePixels(Sp(c_affixDividerHeightDesign))).AlignSelf(AlignSelf::Center));
                    }

                    const SChar* buttonID = showClearButton ? S("__text_input_clear_button") : S("__text_input_trailing_button");
                    bool clicked = Button::BuildIcon(buttonID, trailingButton, affixButton).Activated();
                    if (showClearButton) frame.ClearClicked = clicked;
                    else if (!revealButton) frame.TrailingButtonClicked = clicked;
                    else if (clicked)
                    {
                        state->Revealed = !state->Revealed;
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }
                }
                EndContainer();
            }
        }

        Element& BeginRegion(State* state, const SChar* id, Phase expected)
        {
            S_FAIL_IF(!state || !state->Frame || !state->Frame->Container, S("TextInput: no active field"));
            State::BuildFrame& frame = *state->Frame;
            S_FAIL_IF(frame.Step != expected || GetCurrentParent() != frame.Container,
                S("TextInput: open leading then trailing content directly inside the field, once each"));
            ElementOptions region = ElementOptions{}
                                        .Row()
                                        .Width(SizeFit())
                                        .Height(SizeFit())
                                        .FlexShrink(0)
                                        .AlignItems(AlignItems::Center)
                                        .Gap(AffordanceInset(frame.Size))
                                        .FontSize(frame.FontSize)
                                        .FontColor(Chrome::FieldAffixColor());
            return BeginContainer(id, region);
        }

        void EndRegion(State* state, Phase open)
        {
            S_FAIL_IF(!state || !state->Frame || state->Frame->Step != open, S("TextInput: region End without a matching Begin"));
            EndContainer();
            S_FAIL_IF(GetCurrentParent() != state->Frame->Container, S("TextInput: unbalanced scope inside a region"));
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
        const ElementText mergedText = IsComponentPart(id) ? options.Text : options.Text.WithDefaults(GetInheritedStyle().Text);
        const u16 fontSize = mergedText.FontSize.Or((u16)Theme::FontSize());
        const Renderer::FontSpec font = mergedText.ToFontSpec(fontSize);
        const u8 decorations = options.Text.ResolvedDecorations();

        u16 lineHeight = Renderer::MeasureInlineLineHeight(font);

        bool fitToText = options.Layout.Width.Set && options.Layout.Width.Value.Kind == SizeKind::Fit;

        f32 wrapWidth = (multiline && options._WrapText && !fitToText) ? state->LastContentWidth : 0.0f;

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
        Opt<Padding> affixButtonPadding = {};
        if ((options._LeadingButton || trailingLayoutIcon) && !options.Layout.Padding)
        {
            u16 inset = AffordanceInset(size);
            Icons::Icon measured = trailingLayoutIcon ? trailingLayoutIcon : options._LeadingButton;
            Padding padding = metrics.Insets;
            Button::Options affixButton = AffixButtonOptions(fontSize);

            if (!multiline && !options.Layout.Height.Set)
            {
                const AffixFit fit = FitAffixButton(measured, fontSize, size, c_affixButtonSize);
                padding.Top = padding.Bottom = fit.FieldPadV;
                affixButton.Padding(fit.Button);
                affixButtonPadding = fit.Button;
            }

            u16 glyphInset = (u16)(inset + Button::ResolveIconPadding(measured, affixButton).Left);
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

        State::BuildFrame& frame = *SArena_Push<State::BuildFrame>(GetArena());
        state->Frame = &frame;
        frame.Container = &container;
        frame.Font = font;
        if (frame.Font.Family) frame.Font.Family = CopyFrameText(frame.Font.Family);
        frame.Layout = ResolveDisplayLayout(state, masked, wrapWidth, frame.Font);
        frame.Placeholder = CopyFrameText(options._Placeholder);
        frame.Prefix = CopyFrameText(options._Prefix);
        frame.Suffix = CopyFrameText(options._Suffix);
        frame.Highlights = options._Highlights;
        frame.HighlightsUserData = options._HighlightsUserData;
        frame.TrailingIcon = options._TrailingIcon;
        frame.TrailingButton = trailingButton;
        frame.TextColor = mergedText.FontColor.Or(Theme::GetColor(Theme::ColorToken::Text));
        frame.DecorationColor = options.Text.DecorationColorOpt();
        frame.DecorationThickness = options.Text.ResolvedDecorationThickness();
        frame.WrapWidth = wrapWidth;
        frame.AffixButtonPadding = affixButtonPadding;
        frame.FontSize = fontSize;
        frame.LineHeight = lineHeight;
        frame.MinLines = options._MinLines;
        frame.MaxLines = options._MaxLines;
        frame.Size = size;
        frame.Status = options._Status;
        frame.Decorations = decorations;
        frame.Step = Phase::Leading;
        frame.Multiline = multiline;
        frame.FitToText = fitToText;
        frame.Password = password;
        frame.Masked = masked;
        frame.ReadOnly = options._ReadOnly;
        frame.AutoFocus = options._AutoFocus;
        frame.RevealButton = revealButton;
        frame.ShowClearButton = showClearButton;
        frame.TrailingButtonDivider = options._TrailingButtonDivider;

        if (options._LeadingButton)
        {
            Button::Options affixButton = AffixButtonOptions(fontSize);
            if (affixButtonPadding) affixButton.Padding(affixButtonPadding.Value);
            frame.LeadingButtonClicked =
                Button::BuildIcon(S("__text_input_leading_button"), options._LeadingButton, affixButton).Activated();
        }
        else if (options._LeadingIcon)
        {
            Icon(S("__leading_icon"), options._LeadingIcon,
                IconOptions{}.FontColor(Chrome::FieldAffixColor()).FontSize(fontSize).FlexShrink(0));
        }

        return container;
    }

    void FinishContent(State* state)
    {
        S_FAIL_IF(!state || !state->Frame || !state->Frame->Container, S("TextInput: no active field"));
        State::BuildFrame& frame = *state->Frame;
        S_FAIL_IF(frame.Step == Phase::LeadingOpen || frame.Step == Phase::TrailingOpen, S("TextInput: missing EndLeading or EndTrailing"));
        S_FAIL_IF(GetCurrentParent() != frame.Container, S("TextInput: unbalanced scope inside the field"));
        if (frame.Step == Phase::Finished) return;
        if (frame.Step == Phase::Leading) EmitBody(state);
        EmitTrailing(state);
        frame.Step = Phase::Finished;
    }

    Element& BeginLeading(State* state)
    {
        Element& region = BeginRegion(state, S("__leading"), Phase::Leading);
        state->Frame->Step = Phase::LeadingOpen;
        return region;
    }

    void EndLeading(State* state)
    {
        EndRegion(state, Phase::LeadingOpen);
        EmitBody(state);
    }

    Element& BeginTrailing(State* state)
    {
        if (state && state->Frame && state->Frame->Container && state->Frame->Step == Phase::Leading) EmitBody(state);
        Element& region = BeginRegion(state, S("__trailing"), Phase::Body);
        state->Frame->Step = Phase::TrailingOpen;
        return region;
    }

    void EndTrailing(State* state)
    {
        EndRegion(state, Phase::TrailingOpen);
        state->Frame->Step = Phase::Trailing;
    }

    Result End(State* state)
    {
        FinishContent(state);
        S_FAIL_IF(!state->Frame->TextArea);

        const State::BuildFrame& frame = *state->Frame;
        state->Frame = nullptr;
        Element& container = *frame.Container;
        Element& textArea = *frame.TextArea;
        const Renderer::FontSpec font = frame.Font;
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
            : ResolveDisplayLayout(state, masked, frame.WrapWidth, font);

        TextCore::EditView view = {};
        view.FocusTarget = container.ID;
        view.TextElement = &textArea;
        view.Layout = layout;
        view.TextRect = textArea.Geometry.ContentRect;
        view.ScrollX = state->ScrollX;
        view.ScrollOffsetY = ScrollCore::Displayed(state->ScrollY);
        view.ViewportHeight = contentHeight;
        view.SelectLineOnTripleClick = multiline;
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
        bool submitted = false;
        bool cancelled = false;
        u16 submitModifiers = 0;
        for (const KeyboardOp& op : containerResult.Keyboard)
        {
            if (op.Kind == KeyboardOpKind::Submit && TextCore::SubmitSurfaces(TextCore::GetConfig(edit), op.Modifiers))
            {
                submitted = true;
                submitModifiers = op.Modifiers;
            }
            else if (op.Kind == KeyboardOpKind::Cancel) cancelled = true;
        }

        if (changed) layout = ResolveDisplayLayout(state, masked, frame.WrapWidth, font);

        u32 cursor = TextCore::GetCursor(edit);

        if (frame.FitToText)
        {
            textArea.Layout.Width = FitToTextWidth(layout, layout->TextLength, frame.Placeholder, font);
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
        result.BackspaceAtStart = outcome.BackspaceAtStart;
        result.Submitted = submitted;
        result.SubmitModifiers = submitModifiers;
        result.Cancelled = cancelled;
        return result;
    }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        Begin(id, state, options);
        return End(state);
    }
}
