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
        AnimFloat Presence = {}; // 0 off screen, 1 in place

        Element* _FrameBackdrop = nullptr;
        SString _FrameTitle = {};
        ComponentSize _FrameSize = ComponentSize::Medium;
        Sheet::Side _FrameSide = Sheet::Side::Right;
        u8 _FrameEmitted : 1 = false;
        u8 _FrameBodyOpen : 1 = false;
        u8 _FrameFooterOpen : 1 = false;
        u8 _FrameClosed : 1 = false;
        u8 _FrameDismissable : 1 = false;
    };

    namespace
    {
        constexpr u16 c_defaultWidthDesign = 400;
        constexpr u16 c_defaultHeightDesign = 320;

        // Side sheets stop below the app bar, so the window's title and caption controls stay
        // visible and in reach while the sheet is open.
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

        // Flush against its edge, so only the inner edge has a border and rounded corners.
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
            // The panel stacks the header, the body and the footer; the caller's flow is the body's.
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
            resolved.Behavior.KeyboardNavRootX = true;
            resolved.Behavior.KeyboardNavRootY = true;
            resolved.Behavior.MouseClickable = true;
            resolved.Behavior.SuppressHoverOverlay = true;
            resolved.Behavior.SuppressPressedOverlay = true;
            return resolved;
        }
    } // namespace

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        *state = {};
        return state;
    }

    void ReleaseState(State* state) { (void)state; }

    bool IsOpen(const State* state) { return state && state->IsOpen; }

    // Caught mid-close, it slides back from where it is.
    void Open(State* state)
    {
        if (state) OverlayInternal::Open(state);
    }

    void Close(State* state)
    {
        if (state) OverlayInternal::Close(state);
    }

    void SetDefaultFocus(State* state, ElementID elementID)
    {
        if (state) OverlayInternal::SetDefaultFocus(state, elementID);
    }

    namespace
    {
        // How far the panel travels to leave the window: its last measured size along the slide,
        // or the whole window before it has been measured.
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

        void EndBody(State* state)
        {
            if (!state->_FrameBodyOpen) return;
            EndContainer();
            state->_FrameBodyOpen = false;
        }
    } // namespace

    bool BeginBuild(const SChar* id, State* state, const Options& options)
    {
        state->_FrameBackdrop = nullptr;
        state->_FrameTitle = options._Title ? SString_FromCStr(GetArena(), options._Title) : SString{};
        state->_FrameSize = EffectiveComponentSize(options._Size);
        state->_FrameSide = options._Side;
        state->_FrameEmitted = false;
        state->_FrameBodyOpen = false;
        state->_FrameFooterOpen = false;
        state->_FrameClosed = false;
        state->_FrameDismissable = options._Dismissable;

        if (!state->IsOpen) return false;

        // Escape unwinds the nav chain, and focus can be taken elsewhere: either way the sheet
        // has lost the keyboard. One that can't be dismissed takes it back.
        if (OverlayInternal::LostKeyboard(state))
        {
            if (options._Dismissable) Close(state);
            else EnterKeyboardNavRoot(state->PanelID);
        }

        if (!state->Presence.Initialized) Snap(&state->Presence, 0.0f);
        const f32 presence =
            Animate(&state->Presence, state->PendingClose ? 0.0f : 1.0f, state->PendingClose ? Motion::Exit : Motion::Dialog);

        if (state->PendingClose && state->Presence.Finished && presence <= 0.0f)
        {
            OverlayInternal::FinishClose(state);
            state->_FrameClosed = true;
            return false;
        }

        const Size32 window = GetWindowSize();
        const i32 extent = SlideExtent(state, options._Side, window);

        BeginFloatingLayer(Layer::Modal);
        state->_FrameEmitted = true;

        Element& backdrop = MakeElement(KeyedID(id, 0), ElementOptions{}
                                                            .Width(SizeFill())
                                                            .Height(SizeFill())
                                                            .Position(Position::Absolute)
                                                            .Clickable()
                                                            .BackgroundColor(Theme::GetColor(Theme::ColorToken::Scrim)));
        backdrop.Style.Opacity = presence;
        state->_FrameBackdrop = &backdrop;

        const ComponentSize size = state->_FrameSize;
        Element& panel = BeginContainer<Result>(id, ResolvePanelOptions(options, size, window));
        const i32 slide = (i32)((1.0f - presence) * extent + 0.5f);
        switch (options._Side)
        {
        case Sheet::Side::Left: panel.VisualTransform.TranslateX = -slide; break;
        case Sheet::Side::Bottom: panel.VisualTransform.TranslateY = slide; break;
        default: panel.VisualTransform.TranslateX = slide; break;
        }

        OverlayInternal::TakeKeyboard(state, panel.ID);
        BuildHeader(state);

        ElementOptions body = ElementOptions{}
                                  .Width(SizeFill())
                                  .Height(SizeFill())
                                  .Column()
                                  .Overflow(Overflow::Auto)
                                  .Padding(Padding(Sp(Theme::Spacing::XL)))
                                  .Gap(ComponentGap(size));
        const ElementLayout& flow = options.Layout;
        body.Layout.Direction = flow.Direction.Or(body.Layout.Direction);
        body.Layout.RowGap = flow.RowGap.Or(body.Layout.RowGap);
        body.Layout.ColumnGap = flow.ColumnGap.Or(body.Layout.ColumnGap);
        body.Layout.JustifyContent = flow.JustifyContent;
        body.Layout.AlignItems = flow.AlignItems;
        body.Layout.AlignContent = flow.AlignContent;
        body.Layout.Overflow = flow.Overflow.Or(body.Layout.Overflow);
        body.Layout.Wrap = flow.Wrap;
        body.Layout.Reverse = flow.Reverse;
        body.Behavior.HideScrollbar = options.Behavior.HideScrollbar;
        BeginContainer(S("__body"), body);
        state->_FrameBodyOpen = true;
        return true;
    }

    void BeginFooter(State* state, const ElementOptions& options)
    {
        if (!state->_FrameEmitted || state->_FrameFooterOpen) return;
        EndBody(state);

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
        BeginContainer(S("__footer"), MergeElementOptions(options, defaults));
        state->_FrameFooterOpen = true;
    }

    void EndFooter(State* state)
    {
        if (!state->_FrameFooterOpen) return;
        EndContainer();
        state->_FrameFooterOpen = false;
    }

    Result EndBuild(State* state)
    {
        if (!state->_FrameEmitted)
        {
            Result closed = {};
            closed.Closed = state->_FrameClosed;
            return closed;
        }

        EndFooter(state);
        EndBody(state);
        ElementResult base = EndContainer();

        if (state->_FrameDismissable && ResultFromElement(state->_FrameBackdrop).Activated()) Close(state);

        EndFloatingLayer();

        base.Box->DataAs<Result>() = { state->IsOpen != 0, state->_FrameSide, state->_FrameTitle };
        return MakeResult<Result>(base);
    }
}