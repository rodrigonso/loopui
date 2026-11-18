#include "loopui/pch.h"
#include "loopui/ui/components/text/text_internal.h"
#include "loopui/ui/components/text/text_input.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/divider.h"
#include "loopui/ui/components/text/text_core.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/runtime/runtime.h"

namespace UI::TextInternal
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
}

namespace UI::TextInput
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 8);
        Json::ObjectSet(arena, &value, S("value"), CaptureString(arena, TextCore::PeekText(data.Content)));
        TextInternal::CaptureCaret(arena, &value, data.Frame);
        Json::ObjectSet(arena, &value, S("readOnly"), Json::MakeBool(data.ReadOnly));
        Json::ObjectSet(arena, &value, S("multiline"), Json::MakeBool(data.Frame.Multiline));
        Json::ObjectSet(arena, &value, S("password"), Json::MakeBool(data.Password));
        Json::ObjectSet(arena, &value, S("masked"), Json::MakeBool(data.Masked));
        return value;
    }

    namespace
    {
        // A field's floor width: enough to be recognisable and clickable when a layout gives it
        // nothing to fill. A measure, not a spacing value, so it keeps its own name.
        constexpr u16 c_minFieldWidthDesign = 120;

        constexpr ComponentSize c_affixButtonSize = ComponentSize::Small;
        constexpr u16 c_affixDividerHeightDesign = 16;

        ButtonOptions AffixButtonOptions(u16 fontSize)
        {
            return ButtonOptions{}
                .Ghost()
                .Size(c_affixButtonSize)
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
        SArena* Arena = nullptr; // the arena the state was made in, which also holds the mask once one is needed
        TextCore::State* Edit = nullptr;
        TextCore::State* Mask = nullptr; // a password's bullets, which the field lays out and draws instead

        f32 ScrollX = 0.0f;
        f32 ScrollY = 0.0f;
        f32 LastContentWidth = 0.0f; // measured in EndBuild, used by the next BeginBuild to wrap
        u64 LastActivityTimeUs = 0;
        u8 WasKeyboardActive : 1 = false;
        u8 AutoFocusApplied : 1 = false;
        u8 FocusRequested : 1 = false;
        u8 FocusSelectAll : 1 = false;
        u8 Revealed : 1 = false;
        u32 LastFrameBuilt = 0;

        // Set by BeginBuild for its EndBuild, which takes it.
        struct BuildFrame
        {
            Element* Container = nullptr;
            Element* TextArea = nullptr;
            const SChar* FontFamily = nullptr;
            const SChar* Placeholder = nullptr;
            f32 WrapWidth = 0.0f;
            u16 FontSize = 0;
            u16 StyleFlags = Renderer::TextStyle_None;
            u16 LineHeight = 0;
            u16 MinLines = 1;
            u16 MaxLines = 0;
            u8 Multiline : 1 = false;
            u8 FitToText : 1 = false;
            u8 Password : 1 = false;
            u8 LeadingButtonClicked : 1 = false;
            u8 TrailingButtonClicked : 1 = false;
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

    State* MakeState(SArena* arena, u32 initialCapacity)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->Edit = TextCore::MakeState(
            arena, { .Interaction = TextCore::Mode::Editable, .InitialCapacity = initialCapacity,
                .BufferReserve = TextCore::FieldBufferReserve, .UndoBudgetBytes = TextCore::FieldUndoBudget });
        state->Arena = arena;
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        TextCore::ReleaseState(state->Edit);
        TextCore::ReleaseState(state->Mask);
    }

    SString GetText(State* state)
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

    void RequestFocus(State* state, bool selectAll)
    {
        if (!state) return;
        state->FocusRequested = true;
        state->FocusSelectAll = selectAll;
    }

    bool IsFocused(const State* state) { return state && state->WasKeyboardActive; }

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
            Result::Data* d = &owner->DataAs<Result>();
            bool isKeyboardActive = TextInternal::IsEditorActive(d->EditorIdentity);
            TextCore::Frame frame = d->Frame;
            frame.Focused = isKeyboardActive;
            if (!frame.Layout) return;
            TextCore::Paint(frame, element->Geometry.ContentRect, d->Palette);
        }

        // Width of a field that tracks its own text. Falls back to the placeholder so an empty
        // field is still wide enough to read, and leaves room for the caret past the last glyph.
        Size FitToTextWidth(const TextCore::Layout* layout, u32 textLength, const SChar* placeholder, const SChar* fontFamily,
            u16 fontSize, u16 styleFlags)
        {
            f32 contentWidth = layout ? layout->ContentWidth : 0.0f;
            if (textLength == 0 && placeholder)
            {
                contentWidth =
                    (f32)Renderer::MeasureString(placeholder, (u32)SStr_Length(placeholder), fontFamily, fontSize, styleFlags).Width;
            }

            // Size::Value is u16; saturate rather than let a long line wrap the cast and collapse
            // the field. An out-of-range float-to-integer conversion is also undefined.
            f32 width = ceilf(max(contentWidth, 0.0f)) + 2.0f;
            return SizePixels((u16)(width > (f32)UINT16_MAX ? (f32)UINT16_MAX : width));
        }

        u16 TextAreaHeight(const TextCore::Layout* layout, u16 lineHeight, u16 minLines, u16 maxLines)
        {
            u32 visibleLines = max(layout->LineCount, (u32)max(minLines, (u16)1));
            if (maxLines > 0) visibleLines = min(visibleLines, (u32)max(maxLines, minLines));
            return (u16)min((u32)lineHeight * visibleLines, (u32)UINT16_MAX);
        }

        struct ScrollOffsets
        {
            f32 X;
            f32 Y;
        };

        ScrollOffsets ComputeScroll(const TextCore::Layout* layout, u32 cursor, ScrollOffsets current, f32 viewportWidth,
            f32 viewportHeight, bool multiline, bool wraps)
        {
            ScrollOffsets result = { 0.0f, 0.0f };
            if (!layout || viewportWidth <= 0.0f) return result;

            TextCore::Caret caret = TextCore::CaretFromIndex(layout, cursor);
            if (!wraps) result.X = TextInternal::ScrollCaretX(caret.X, current.X, layout->ContentWidth, viewportWidth);

            f32 contentHeight = (f32)layout->LineCount * layout->LineHeight;
            if (multiline && viewportHeight > 0.0f && contentHeight > viewportHeight)
            {
                f32 offset = current.Y;
                f32 caretTop = (f32)caret.LineIndex * layout->LineHeight;
                f32 caretBottom = caretTop + layout->LineHeight;
                if (caretTop < offset) offset = caretTop;
                if (caretBottom > offset + viewportHeight) offset = caretBottom - viewportHeight;
                offset = max(offset, 0.0f);
                offset = min(offset, contentHeight - viewportHeight);
                result.Y = max(offset, 0.0f);
            }

            return result;
        }

        constexpr SChar c_maskGlyph = (SChar)0x2022;

        // A password lays out, draws and hit-tests a bullet per code unit of its text, so caret and
        // selection indices mean the same in both.
        const TextCore::Layout* ResolveDisplayLayout(State* state, bool masked, f32 wrapWidth, const SChar* fontFamily,
            u16 fontSize, u16 styleFlags)
        {
            if (!masked) return TextCore::ResolveLayout(state->Edit, GetArena(), wrapWidth, fontFamily, fontSize, styleFlags);
            u32 length = TextCore::GetText(state->Edit).Data->Length;
            if (!state->Mask) state->Mask = TextCore::MakeState(state->Arena);
            if (TextCore::GetText(state->Mask).Data->Length != length)
            {
                SChar* bullets = (SChar*)SArena_Alloc(GetArena(), (size_t)max(length, 1u) * sizeof(SChar), alignof(SChar));
                for (u32 i = 0; i < length; ++i) bullets[i] = c_maskGlyph;
                TextCore::SetText(state->Mask, bullets, length);
            }
            return TextCore::ResolveLayout(state->Mask, GetArena(), 0.0f, fontFamily, fontSize, styleFlags);
        }

    } // namespace

    Element& BeginBuild(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!id);
        S_FAIL_IF(!state);

        // Detect re-appearance for AutoFocus: reset when the TextInput
        // wasn't rendered in the previous frame (e.g. parent was hidden).
        u32 currentFrame = GetCurrentFrame();
        if (state->LastFrameBuilt + 1 < currentFrame)
        {
            state->AutoFocusApplied = false;
            state->WasKeyboardActive = false;
        }
        state->LastFrameBuilt = currentFrame;

        bool password = options._Password;
        bool multiline = options._Multiline && !password;
        auto config = TextCore::GetConfig(state->Edit);
        config.Multiline = multiline;
        config.ReadOnly = options._ReadOnly;
        config.Masked = password;
        config.MaxLength = options._MaxLength;
        TextCore::SetConfig(state->Edit, config);
        bool masked = password && !state->Revealed;

        ComponentSize size = EffectiveComponentSize(options._Size);
        ComponentMetrics metrics = GetComponentMetrics(size);
        const SChar* fontFamily = options.Text.FontFamily;
        u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        u16 styleFlags = options.Text.StyleFlags.Or(Renderer::TextStyle_None);

        u16 lineHeight = Renderer::MeasureInlineLineHeight(fontFamily, fontSize, styleFlags);

        // A caller asking for SizeFit wants the field to track its text rather than fill its row,
        // so it opts out of the fill-width default and its minimum.
        bool fitToText = options.Layout.Width.Set && options.Layout.Width.Value.Kind == SizeKind::Fit;

        // The wrap width comes from the previous frame's measured content box: this frame's
        // geometry is not resolved until after Build returns. A field that fits its text never
        // wraps — its width is derived from the text, so wrapping to it would be self-referential
        // and the field could never grow past the width it started at.
        f32 wrapWidth = (multiline && options._WrapText && !fitToText) ? state->LastContentWidth : 0.0f;

        state->_Frame.WrapWidth = wrapWidth;
        state->_Frame.Multiline = multiline;
        state->_Frame.FitToText = fitToText;
        state->_Frame.Password = password;
        state->_Frame.Placeholder = options._Placeholder;
        state->_Frame.LineHeight = lineHeight;
        state->_Frame.MinLines = options._MinLines;
        state->_Frame.MaxLines = options._MaxLines;

        const TextCore::Layout* layout = ResolveDisplayLayout(state, masked, wrapWidth, fontFamily, fontSize, styleFlags);

        ElementOptions defaults = Chrome::FieldFrame(size, options._Style)
                                      .Width(SizeFill())
                                      .MinWidth(fitToText ? SizePixels(0) : SizePixels(Sp(c_minFieldWidthDesign)))
                                      .Height(SizeFit())
                                      .Horizontal()
                                      .AlignItems(multiline ? AlignItems::Start : AlignItems::Center)
                                      .KeyboardActivatable();

        // The reveal toggle fills the trailing button slot when the caller leaves it free.
        bool revealButton = password && options._Revealable && !options._TrailingButton;
        Icons::Icon trailingButton = options._TrailingButton;
        if (revealButton) trailingButton = state->Revealed ? IconId::Hide : IconId::View;

        ButtonOptions affixButton = AffixButtonOptions(fontSize);
        if ((options._LeadingButton || trailingButton) && !options.Layout.Padding)
        {
            u16 inset = AffordanceInset(size);
            Icons::Icon measured = trailingButton ? trailingButton : options._LeadingButton;
            Padding padding = metrics.Insets;

            // An outlined field sits in a row of controls, so its buttons fit inside the control height.
            if (!multiline && options._Style == FieldStyle::Outlined && !options.Layout.Height.Set)
            {
                const TextInternal::AffixFit fit = TextInternal::FitAffixButton(measured, fontSize, size, c_affixButtonSize);
                padding.Top = padding.Bottom = fit.FieldPadV;
                affixButton.Padding(fit.Button);
            }

            u16 glyphInset = (u16)(inset + ResolveIconButtonPadding(measured, affixButton).Left);
            padding.Left = options._LeadingButton ? inset : glyphInset;
            padding.Right = trailingButton ? inset : glyphInset;
            defaults.Layout.Padding = padding;
        }

        // A single-line field whose font is smaller than the ambient strut would otherwise come
        // out shorter than every control beside it. Skipped when the caller states a Height, and
        // measured against the border the field actually draws rather than the standard frame.
        if (!options.Layout.Height.Set)
        {
            defaults.Layout.MinHeight = ControlMinHeight(size, options.Layout.Border.Or(ControlBorder()));
        }

        ElementOptions co = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);
        co.Behavior.MouseClickable = co.Behavior.MouseClickable.Or(true);
        co.Behavior.Hoverable = co.Behavior.Hoverable.Or(true);
        co.Style.Cursor = Cursor::IBeam;

        Element& container = BeginContainer<Result>(id, co);

        TextCore::ClampSelection(state->Edit);

        // The text area absorbs a narrow row; a shrinking affix would clip its glyph instead.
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

        Result::Data* renderData = &container.DataAs<Result>();
        *renderData = {};
        renderData->ReadOnly = options._ReadOnly;
        renderData->Password = password;
        renderData->Masked = masked;
        renderData->EditorIdentity = container.ID;
        renderData->Frame.Layout = layout;
        TextCore::NotePainted(state->Edit);
        TextCore::NotePainted(state->Mask);
        renderData->Frame.Placeholder = options._Placeholder;
        renderData->Frame.Multiline = multiline;
        renderData->Palette = TextInternal::PaletteFor(options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::Text)));

        ElementOptions textAreaOpts = {};
        if (fitToText)
        {
            // The text area is a leaf, so a SizeFit container has nothing to measure unless the
            // area reports the text's own width. EndBuild re-does this after applying input, since
            // the keystroke for this frame has not landed yet.
            textAreaOpts.Layout.Width = FitToTextWidth(layout, layout->TextLength, options._Placeholder, fontFamily, fontSize, styleFlags);
        }
        else
        {
            textAreaOpts.Layout.Width = SizeFill();
            textAreaOpts.Layout.FlexGrow = 1;
        }
        textAreaOpts.Layout.Height = SizePixels(TextAreaHeight(layout, lineHeight, options._MinLines, options._MaxLines));
        textAreaOpts.Style.RenderBackground = RenderTextArea;
        Element& textArea = MakeElement<TextAreaResult>(S("__text_input_text_area"), textAreaOpts);
        textArea.DataAs<TextAreaResult>().Owner = container.ID;

        if (options._TrailingIcon)
        {
            Icon(S("__trailing_icon"), options._TrailingIcon, affixOpts);
        }

        state->_Frame.TrailingButtonClicked = false;
        if (trailingButton)
        {
            BeginContainer(S("__text_input_trailing_cluster"), ElementOptions{}
                                                                   .Horizontal()
                                                                   .Width(SizeFit())
                                                                   .Height(SizeFit())
                                                                   .Gap(AffordanceInset(size))
                                                                   .FlexShrink(0)
                                                                   .AlignItems(AlignItems::Center)
                                                                   .AlignSelf(AlignSelf::Center));
            {
                if (options._TrailingButtonDivider)
                {
                    Divider(S("__text_input_trailing_divider"),
                        DividerOptions{}.Vertical().Height(SizePixels(Sp(c_affixDividerHeightDesign))).AlignSelf(AlignSelf::Center));
                }

                bool clicked =
                    IconButton(S("__text_input_trailing_button"), trailingButton, affixButton).Activated();
                if (!revealButton) state->_Frame.TrailingButtonClicked = clicked;
                else if (clicked)
                {
                    // EndBuild draws the new state this frame; the button's own icon follows next frame.
                    state->Revealed = !state->Revealed;
                    Runtime::RequestNextFrame(Runtime::FrameReason::Input);
                }
            }
            EndContainer();
        }

        state->_Frame.Container = &container;
        state->_Frame.TextArea = &textArea;
        state->_Frame.FontFamily = fontFamily;
        state->_Frame.FontSize = fontSize;
        state->_Frame.StyleFlags = styleFlags;

        // AutoFocus (edge-triggered: fires once per appearance)
        if (options._AutoFocus && !state->AutoFocusApplied)
        {
            SetKeyboardFocus(container.ID, KeyboardFocusState::Active);
            state->AutoFocusApplied = true;
        }

        return container;
    }

    Result EndBuild(State* state)
    {
        S_FAIL_IF(!state);
        S_FAIL_IF(!state->_Frame.Container);
        S_FAIL_IF(!state->_Frame.TextArea);
        const u64 frameTimeUs = Runtime::GetFrameTimeUs();

        // Taken so an unbalanced EndBuild trips the guard above instead of popping a foreign container.
        const State::BuildFrame frame = state->_Frame;
        state->_Frame = {};
        Element& container = *frame.Container;
        Element& textArea = *frame.TextArea;
        const SChar* fontFamily = frame.FontFamily;
        u16 fontSize = frame.FontSize;
        u16 styleFlags = frame.StyleFlags;
        bool multiline = frame.Multiline;
        TextCore::State* edit = state->Edit;

        // The container owns the focus flags, so its result drives everything below.
        ElementResult containerResult = EndContainer();

        f32 contentWidth = (f32)(textArea.Geometry.ContentRect.Right - textArea.Geometry.ContentRect.Left);
        f32 contentHeight = (f32)(textArea.Geometry.ContentRect.Bottom - textArea.Geometry.ContentRect.Top);
        state->LastContentWidth = contentWidth;

        // On-demand programmatic focus (e.g. CTRL+F shortcut, type-to-search).
        if (state->FocusRequested)
        {
            SetKeyboardFocus(container.ID, KeyboardFocusState::Active);
            u32 length = TextCore::GetText(edit).Data->Length;
            TextCore::SetSelection(edit, length, state->FocusSelectAll ? 0 : length);
            state->LastActivityTimeUs = frameTimeUs;
            state->FocusRequested = false;
            state->FocusSelectAll = false;
        }

        if (containerResult.Flags & (LeftPressed | KeyboardPressed))
        {
            SetKeyboardFocus(container.ID, KeyboardFocusState::Active);
            state->LastActivityTimeUs = frameTimeUs;
        }

        // Read afresh, since the reveal button may have toggled it during the build.
        const bool masked = frame.Password && !state->Revealed;
        const TextCore::Layout* layout =
            ResolveDisplayLayout(state, masked, frame.WrapWidth, fontFamily, fontSize, styleFlags);

        bool changed = false;
        u32 previousCursor = TextCore::GetCursor(edit);
        u32 previousMark = TextCore::GetMark(edit);

        if (containerResult.Flags & (LeftPressed | LeftDragging | LeftDoubleClicked | LeftTripleClicked))
        {
            TextInternal::ProcessMouseInput(edit, containerResult, &textArea, layout, textArea.Geometry.ContentRect, state->ScrollX, 0,
                state->ScrollY, multiline);
        }

        if (containerResult.IsKeyboardActive())
        {
            TextCore::LineContext lines = {};
            lines.Layout = layout;
            lines.ViewportHeight = contentHeight;
            const bool insertLineBreak = containerResult.Submitted
                && !TextInternal::SubmitSurfaces(TextCore::GetConfig(edit), containerResult.Modifiers);
            changed = TextCore::ProcessKeyboard(edit, containerResult, lines, GetArena(), insertLineBreak);
        }

        bool isActive = TextInternal::IsEditorActive(container.ID);

        // The text may have changed above, so resolve the layout the renderer will use.
        layout = ResolveDisplayLayout(state, masked, frame.WrapWidth, fontFamily, fontSize, styleFlags);

        u32 cursor = TextCore::GetCursor(edit);
        u32 mark = TextCore::GetMark(edit);

        // Re-size to the text that will actually be drawn. BeginBuild ran before this frame's
        // keystroke was applied, and the layout pass runs after the build returns, so correcting
        // the width here lands in the same frame — otherwise the field trails the text by a frame
        // and the caret scroll jitters on every character.
        if (frame.FitToText)
        {
            textArea.Layout.Width = FitToTextWidth(layout, layout->TextLength, frame.Placeholder, fontFamily, fontSize, styleFlags);
        }
        u16 textAreaHeight = TextAreaHeight(layout, frame.LineHeight, frame.MinLines, frame.MaxLines);
        textArea.Layout.Height = SizePixels(textAreaHeight);
        contentHeight = (f32)textAreaHeight;

        // A fit-to-text field is never narrower than its text, so horizontal caret scrolling has
        // nothing to do — leaving it on only lets rounding nudge the text sideways as you type.
        bool wraps = (multiline && frame.WrapWidth > 0.0f) || frame.FitToText;
        ScrollOffsets current = { state->ScrollX, state->ScrollY };
        ScrollOffsets committedScroll = ComputeScroll(layout, cursor, current, contentWidth, contentHeight, multiline, wraps);
        state->ScrollX = committedScroll.X;
        state->ScrollY = committedScroll.Y;

        bool textActivity = !SString_IsEmpty(containerResult.Text);
        if (cursor != previousCursor || mark != previousMark || changed || textActivity)
        {
            state->LastActivityTimeUs = frameTimeUs;
        }
        if (isActive && !state->WasKeyboardActive)
        {
            state->LastActivityTimeUs = frameTimeUs;
        }
        state->WasKeyboardActive = isActive;

        Result::Data* renderData = &container.DataAs<Result>();
        renderData->Frame.Layout = layout;
        TextCore::NotePainted(state->Edit);
        TextCore::NotePainted(state->Mask);
        renderData->Masked = masked;
        renderData->Content = masked ? state->Mask : state->Edit;
        renderData->Frame.Cursor = cursor;
        renderData->Frame.Mark = mark;
        renderData->Frame.ScrollX = committedScroll.X;
        renderData->Frame.ScrollLine = 0;
        renderData->Frame.ScrollOffsetY = committedScroll.Y;
        renderData->Frame.LastActivityTimeUs = state->LastActivityTimeUs;

        Result result = MakeResult<Result>(containerResult);
        result.Changed = changed;
        result.LeadingButtonClicked = frame.LeadingButtonClicked;
        result.TrailingButtonClicked = frame.TrailingButtonClicked;
        result.Submitted = containerResult.Submitted
            && TextInternal::SubmitSurfaces(TextCore::GetConfig(edit), containerResult.Modifiers);
        return result;
    }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        BeginBuild(id, state, options);
        return EndBuild(state);
    }
}
