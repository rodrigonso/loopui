#include "loopui/pch.h"
#include "loopui/ui/components/modal.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/overlay_internal.h"

namespace UI::Modal
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        Json::ObjectSet(arena, &value, S("title"), CaptureString(arena, data.Title));
        return value;
    }

    struct State : OverlayInternal::Lifecycle
    {
        OverlayInternal::Parts Parts = {};

        Element* _FrameScrim = nullptr;
        SString _FrameTitle = {};
        ComponentSize _FrameSize = ComponentSize::Medium;
        Edges _FrameInset = {};
        u16 _FrameGap = 0;
        u8 _FrameEmitted : 1 = false;
        u8 _FrameClosed : 1 = false;
        u8 _FrameDismissable : 1 = false;
        u8 _FrameLightDismiss : 1 = false;
    };

    namespace
    {
        constexpr u16 c_defaultPanelWidthDesign = 420;
        constexpr u16 c_defaultTopOffsetDesign = 100;

        ElementOptions ResolvePanelOptions(const Options& options, ComponentSize size, Size32 window)
        {
            const u16 top = (u16)min((i32)Sp(c_defaultTopOffsetDesign), (i32)window.Height / 8);
            const u16 maxHeight = (u16)max(1, (i32)window.Height - 2 * (i32)top);
            ElementOptions defaults = Chrome::Surface(Chrome::SurfaceRole::Dialog)
                                          .Width(SizePixels(Sp(c_defaultPanelWidthDesign)))
                                          .MaxWidth(SizePercent(90))
                                          .Height(SizeFit())
                                          .MaxHeight(SizePixels(maxHeight))
                                          .Margin(Margin(MarginAuto))
                                          .Inset(Inset(top, InsetAuto, InsetAuto, InsetAuto))
                                          .Size(size);
            ElementOptions resolved = MergeElementOptions(options, defaults);
            resolved.Layout.Position = Position::Absolute;
            resolved.Layout.Direction = FlexDirection::Column;
            resolved.Layout.Padding = Padding(0);
            resolved.Layout.RowGap = (u16)0;
            resolved.Layout.ColumnGap = {};
            resolved.Layout.JustifyContent = {};
            resolved.Layout.AlignItems = {};
            resolved.Layout.AlignContent = {};
            resolved.Layout.Overflow = {};
            resolved.Layout.Wrap = {};
            resolved.Layout.Reverse = {};
            OverlayInternal::ApplyPanelBehavior(&resolved);
            return resolved;
        }

        ElementOptions BodyOptions(const State* state, const Options& options, bool header)
        {
            const Edges inset = state->_FrameInset;
            const u16 top = header ? state->_FrameGap : inset.Top;
            const u16 bottom = state->Parts.HadFooter ? state->_FrameGap : inset.Bottom;
            ElementOptions body = ElementOptions{}
                                      .Width(SizeFill())
                                      .Height(SizeFit())
                                      .FlexShrink(1)
                                      .Column()
                                      .Overflow(options.Layout.Overflow.Or(Overflow::Auto))
                                      .Padding(Padding(top, inset.Right, bottom, inset.Left));
            body.Behavior.HideScrollbar = options.Behavior.HideScrollbar;
            return body;
        }
    }

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        *state = {};
        return state;
    }

    void ReleaseState(State* state)
    {
        if (state) OverlayInternal::Reset(state);
    }

    bool IsOpen(const State* state) { return state && state->IsOpen; }

    bool IsClosing(const State* state) { return state && OverlayInternal::IsClosing(state); }

    void Open(State* state)
    {
        if (state) OverlayInternal::Open(state);
    }

    void Close(State* state)
    {
        if (state) OverlayInternal::Close(state);
    }

    void Reset(State* state)
    {
        if (state) OverlayInternal::Reset(state);
    }

    void SetDefaultFocus(State* state, ElementID elementID)
    {
        if (state) OverlayInternal::SetDefaultFocus(state, elementID);
    }

    bool BeginBuild(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(id == nullptr || state == nullptr);
        state->_FrameScrim = nullptr;
        state->_FrameTitle = options._Title ? SString_FromCStr(GetArena(), options._Title) : SString{};
        state->_FrameSize = EffectiveComponentSize(options._Size);
        state->_FrameEmitted = false;
        state->_FrameClosed = false;
        state->_FrameDismissable = options._Dismissable;
        state->_FrameLightDismiss = options._LightDismiss;

        if (!state->IsOpen) return false;
        if (OverlayInternal::TrackKeyboard(state)) Close(state);

        f32 presence = 0.0f;
        if (OverlayInternal::TickPresence(state, Motion::Dialog, &presence))
        {
            state->_FrameClosed = true;
            return false;
        }

        const ComponentMetrics metrics = GetComponentMetrics(state->_FrameSize);
        state->_FrameInset = options.Layout.Padding.Or(Padding(max(metrics.Insets.Left, metrics.Insets.Top)));
        state->_FrameGap = metrics.Gap;

        BeginFloatingLayer(Layer::Modal);
        state->_FrameEmitted = true;
        Element& scrim = OverlayInternal::MakeScrim(id, options._Scrim, presence);
        state->_FrameScrim = &scrim;

        Element& panel = BeginContainer<Result>(id, ResolvePanelOptions(options, state->_FrameSize, GetWindowSize()));
        ApplyOverlayPresence(&panel, presence);
        OverlayInternal::HoldCancel(&panel, options._Dismissable);
        OverlayInternal::LinkScrim(&scrim, panel);
        OverlayInternal::TakeKeyboard(state, panel.ID);
        OverlayInternal::BeginParts(&state->Parts);

        const bool header = !SString_IsEmpty(state->_FrameTitle);
        if (header)
        {
            const Edges inset = state->_FrameInset;
            BeginContainer(S("__header"), ElementOptions{}
                                              .Width(SizeFill())
                                              .Height(SizeFit())
                                              .FlexShrink(0)
                                              .Row()
                                              .AlignItems(AlignItems::Center)
                                              .Padding(Padding(inset.Top, inset.Right, 0, inset.Left)));
            Text(S("__title"), state->_FrameTitle,
                TextOptions{}.Width(SizeFill()).FontSize(Em(Theme::Type::Title)).FontColor(Theme::GetColor(Theme::ColorToken::Text)).TextWrap(TextWrap::Wrap));
            EndContainer();
        }
        OverlayInternal::BeginBody(&state->Parts, BodyOptions(state, options, header), OverlayInternal::BodyContent(options, ComponentGap(state->_FrameSize)));
        return true;
    }

    void BeginFooter(State* state, const ElementOptions& options)
    {
        if (!state->_FrameEmitted || state->Parts.FooterOpen) return;
        const Edges inset = state->_FrameInset;
        const ElementOptions defaults = ElementOptions{}
                                            .Width(SizeFill())
                                            .Height(SizeFit())
                                            .FlexShrink(0)
                                            .Row()
                                            .JustifyContent(JustifyContent::End)
                                            .AlignItems(AlignItems::Center)
                                            .Gap(ComponentGap(state->_FrameSize))
                                            .Padding(Padding(0, inset.Right, inset.Bottom, inset.Left));
        OverlayInternal::BeginFooter(&state->Parts, MergeElementOptions(options, defaults));
    }

    void EndFooter(State* state) { OverlayInternal::EndFooter(&state->Parts); }

    Result EndBuild(State* state)
    {
        if (!state->_FrameEmitted)
        {
            Result closed = {};
            closed.Closed = state->_FrameClosed;
            return closed;
        }

        OverlayInternal::EndParts(&state->Parts);
        ElementResult base = EndContainer();
        const bool scrimClicked = ResultFromElement(state->_FrameScrim).Activated();
        if (scrimClicked && state->_FrameDismissable && state->_FrameLightDismiss) Close(state);
        EndFloatingLayer();

        base.Box->DataAs<Result>() = { state->IsOpen != 0, state->_FrameTitle };
        return MakeResult<Result>(base);
    }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        i32 clickedButton = -1;
        if (BeginBuild(id, state, options))
        {
            if (options._Message)
            {
                const TextOptions defaults = TextOptions{}
                                                 .Width(SizeFill())
                                                 .FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary))
                                                 .TextWrap(TextWrap::Wrap)
                                                 .TextAlign(Renderer::TextAlign::TopLeft);
                Text(S("__message"), SString_FromCStr(GetArena(), options._Message), MergeTextOptions(options._MessageText, defaults));
            }

            if (options._Buttons && options._ButtonCount > 0)
            {
                BeginFooter(state);
                for (i32 i = 0; i < options._ButtonCount; i++)
                {
                    const Button& button = options._Buttons[i];
                    const SString label = button._Label ? SString_FromCStr(GetArena(), button._Label) : SString{};
                    if (UI::Button(KeyedID(S("__button"), (u64)i), label, ButtonOptions{}.Variant(button._Variant)).Activated())
                    {
                        clickedButton = i;
                        Close(state);
                    }
                }
                EndFooter(state);
            }
        }

        Result result = EndBuild(state);
        result.ButtonIndex = clickedButton;
        if (clickedButton >= 0) result.Closed = true;
        return result;
    }
}
