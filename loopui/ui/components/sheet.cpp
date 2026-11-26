#include "loopui/pch.h"
#include "loopui/ui/components/sheet.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/overlay_internal.h"
#include "loopui/ui/animations.h"
#include "loopui/runtime/runtime.h"

namespace UI::Sheet
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        constexpr const SChar* sides[] = { S("right"), S("left"), S("bottom") };
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        Json::ObjectSet(arena, &value, S("side"), Json::MakeString(arena, sides[(u8)data.Side]));
        Json::ObjectSet(arena, &value, S("title"), CaptureString(arena, data.Title));
        return value;
    }

    struct State : OverlayInternal::Lifecycle
    {
        OverlayInternal::Parts Parts = {};

        Element* _FrameScrim = nullptr;
        SString _FrameTitle = {};
        ComponentSize _FrameSize = ComponentSize::Medium;
        Sheet::Side _FrameSide = Sheet::Side::Right;
        u8 _FrameEmitted : 1 = false;
        u8 _FrameClosed : 1 = false;
        u8 _FrameDismissable : 1 = false;
        u8 _FrameLightDismiss : 1 = false;
    };
    namespace
    {
        constexpr u16 c_defaultWidthDesign = 400;
        constexpr u16 c_defaultHeightDesign = 320;

        u16 AppBarBottom()
        {
            u32 count = 0;
            const Rect32* areas = Internal::GetDragAreas(&count);
            i32 bottom = 0;
            for (u32 i = 0; i < count; i++)
            {
                if (areas[i].Top <= 0 && areas[i].Bottom > bottom) bottom = areas[i].Bottom;
            }
            return (u16)clamp(bottom, 0, (i32)UINT16_MAX);
        }

        ElementOptions ResolvePanelOptions(const Options& options, ComponentSize size, Size32 window)
        {
            const u16 top = options._Side == Sheet::Side::Bottom ? 0 : AppBarBottom();
            const u16 sideHeight = (u16)((i32)window.Height > top ? (i32)window.Height - top : 0);
            ElementOptions defaults = Chrome::Surface(Chrome::SurfaceRole::Dialog).Column().Padding(Padding(0)).Gap(0).Size(size);
            const u16 w = defaults.Layout.Border ? defaults.Layout.Border->Left : 0;
            const u16 r = defaults.Style.BorderRadius ? defaults.Style.BorderRadius->TopLeft : 0;
            switch (options._Side)
            {
            case Sheet::Side::Left:
                defaults.Border(Border(0, w, 0, 0)).BorderRadius(BorderRadius(0, r, r, 0));
                defaults.Width(SizePixels(Sp(c_defaultWidthDesign))).MaxWidth(SizePercent(90)).Height(SizePixels(sideHeight));
                defaults.Inset(Inset(top, InsetAuto, InsetAuto, 0));
                break;
            case Sheet::Side::Bottom:
                defaults.Border(Border(w, 0, 0, 0)).BorderRadius(BorderRadius(r, r, 0, 0));
                defaults.Height(SizePixels(Sp(c_defaultHeightDesign))).MaxHeight(SizePercent(90)).Width(SizeFill());
                defaults.Inset(Inset(InsetAuto, InsetAuto, 0, 0));
                break;
            default:
                defaults.Border(Border(0, 0, 0, w)).BorderRadius(BorderRadius(r, 0, 0, r));
                defaults.Width(SizePixels(Sp(c_defaultWidthDesign))).MaxWidth(SizePercent(90)).Height(SizePixels(sideHeight));
                defaults.Inset(Inset(top, 0, InsetAuto, InsetAuto));
                break;
            }

            ElementOptions resolved = MergeElementOptions(options, defaults);
            resolved.Layout.Direction = FlexDirection::Column;
            resolved.Layout.RowGap = (u16)0;
            resolved.Layout.ColumnGap = {};
            resolved.Layout.JustifyContent = {};
            resolved.Layout.AlignItems = {};
            resolved.Layout.AlignContent = {};
            resolved.Layout.Overflow = {};
            resolved.Layout.Wrap = {};
            resolved.Layout.Reverse = {};
            resolved.Behavior.HideScrollbar = {};
            resolved.Layout.Position = Position::Absolute;
            resolved.Layout.Inset = defaults.Layout.Inset;
            OverlayInternal::ApplyPanelBehavior(&resolved);
            resolved.Behavior.SuppressHoverOverlay = true;
            resolved.Behavior.SuppressPressedOverlay = true;
            return resolved;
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

    namespace
    {
        i32 SlideExtent(const State* state, Sheet::Side side, Size32 window)
        {
            const bool bottom = side == Sheet::Side::Bottom;
            i32 extent = bottom ? (i32)window.Height : (i32)window.Width;
            if (const Element* last = state->PanelID.IsValid() ? GetElement(state->PanelID) : nullptr)
            {
                const Rect32 rect = last->Geometry.BorderRect;
                const i32 measured = bottom ? rect.Bottom - rect.Top : rect.Right - rect.Left;
                if (measured > 0) extent = measured;
            }
            return extent;
        }

        void BuildHeader(State* state)
        {
            const bool hasTitle = !SString_IsEmpty(state->_FrameTitle);
            if (!hasTitle && !state->_FrameDismissable) return;

            BeginContainer(S("__header"), ElementOptions{}
                                              .Width(SizeFill())
                                              .Height(SizeFit())
                                              .Row()
                                              .AlignItems(AlignItems::Center)
                                              .JustifyContent(JustifyContent::End)
                                              .Gap(Sp(Theme::Spacing::M))
                                              .FlexShrink(0)
                                              .Padding(Padding(Sp(Theme::Spacing::L), Sp(Theme::Spacing::L), Sp(Theme::Spacing::L), Sp(Theme::Spacing::XL)))
                                              .Border(Border(0, 0, c_controlBorderWidth, 0))
                                              .BorderColor(Chrome::DividerColor()));
            if (hasTitle)
            {
                Text(S("__title"), state->_FrameTitle,
                    TextOptions{}
                        .Width(SizeFill())
                        .FontSize(Em(Theme::Type::Title))
                        .FontColor(Theme::GetColor(Theme::ColorToken::Text))
                        .TextWrap(TextWrap::Wrap));
            }
            if (state->_FrameDismissable && IconButton(S("__close"), Icons::Id::Close, ButtonOptions{}.Ghost()).Activated())
            {
                Close(state);
            }
            EndContainer();
        }
    }

    bool BeginBuild(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(id == nullptr || state == nullptr);
        state->_FrameScrim = nullptr;
        state->_FrameTitle = options._Title ? SString_FromCStr(GetArena(), options._Title) : SString{};
        state->_FrameSize = EffectiveComponentSize(options._Size);
        state->_FrameSide = options._Side;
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

        const Size32 window = GetWindowSize();
        const i32 extent = SlideExtent(state, options._Side, window);

        BeginFloatingLayer(Layer::Modal);
        state->_FrameEmitted = true;
        Element& scrim = OverlayInternal::MakeScrim(id, options._Scrim, presence);
        state->_FrameScrim = &scrim;

        const ComponentSize size = state->_FrameSize;
        Element& panel = BeginContainer<Result>(id, ResolvePanelOptions(options, size, window));
        const i32 slide = (i32)((1.0f - presence) * extent + 0.5f);
        switch (options._Side)
        {
        case Sheet::Side::Left: panel.VisualTransform.TranslateX = -slide; break;
        case Sheet::Side::Bottom: panel.VisualTransform.TranslateY = slide; break;
        default: panel.VisualTransform.TranslateX = slide; break;
        }
        OverlayInternal::LinkScrim(&scrim, panel);
        OverlayInternal::HoldCancel(&panel, options._Dismissable);
        OverlayInternal::TakeKeyboard(state, panel.ID);
        OverlayInternal::BeginParts(&state->Parts);
        BuildHeader(state);

        ElementOptions body = ElementOptions{}
                                  .Width(SizeFill())
                                  .Height(SizeFill())
                                  .Column()
                                  .Overflow(options.Layout.Overflow.Or(Overflow::Auto))
                                  .Padding(Padding(Sp(Theme::Spacing::XL)));
        body.Behavior.HideScrollbar = options.Behavior.HideScrollbar;
        ElementOptions content = OverlayInternal::BodyContent(options, ComponentGap(size));
        content.MinHeight(SizePercent(100));
        OverlayInternal::BeginBody(&state->Parts, body, content);
        return true;
    }

    void BeginFooter(State* state, const ElementOptions& options)
    {
        if (!state->_FrameEmitted || state->Parts.FooterOpen) return;
        const ComponentSize size = state->_FrameSize;
        const ElementOptions defaults = ElementOptions{}
                                            .Width(SizeFill())
                                            .Height(SizeFit())
                                            .Row()
                                            .JustifyContent(JustifyContent::End)
                                            .AlignItems(AlignItems::Center)
                                            .Gap(ComponentGap(size))
                                            .FlexShrink(0)
                                            .Padding(Padding(Sp(Theme::Spacing::L), Sp(Theme::Spacing::XL)))
                                            .Border(Border(c_controlBorderWidth, 0, 0, 0))
                                            .BorderColor(Chrome::DividerColor());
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

        base.Box->DataAs<Result>() = { state->IsOpen != 0, state->_FrameSide, state->_FrameTitle };
        return MakeResult<Result>(base);
    }
}