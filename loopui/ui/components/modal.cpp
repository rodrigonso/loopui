#include "loopui/pch.h"
#include "loopui/ui/components/modal.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/overlay_internal.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI::Modal
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        return value;
    }

    struct State : OverlayInternal::Lifecycle
    {
        u8 SkipNextOpenAnim : 1 = false;
        u8 ResumeOpenAnim : 1 = false;
        OverlayAnim Anim = {};

        Element* _FrameBackdropElement = nullptr;
        BackdropOptions _FrameBackdropDefaults = {};
        ElementOptions _FrameHeaderDefaults = {};
        ElementOptions _FrameBodyDefaults = {};
        ElementOptions _FrameFooterDefaults = {};
        ComponentSize _FrameSize = ComponentSize::Medium;
        UI::Size _FramePartWidth = SizeFill();
        u8 _FrameClosed : 1 = false;
    };

    State* MakeState(SArena* arena) { return SArena_PushAndZeroStruct(arena, State); }

    void ReleaseState(State* state) { (void)state; }

    bool IsOpen(State* state)
    {
        if (!state) return false;
        return state->IsOpen;
    }

    bool IsClosing(State* state) { return state && state->IsOpen && state->PendingClose; }

    f32 OpenProgress(State* state)
    {
        if (!IsOpen(state) || state->PendingClose) return 0.0f;
        return state->Anim.Opacity.Value;
    }

    f32 CloseProgress(State* state)
    {
        if (!IsClosing(state)) return 0.0f;
        return 1.0f - state->Anim.Opacity.Value;
    }

    namespace
    {
        struct BackdropResult : ElementResult
        {
            static constexpr const SChar* TypeName = S("modalBackdrop");
            struct Data { ElementID PanelID = {}; };
            static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
        };

        void FillRectIfValid(Rect32 rect, Color color)
        {
            if (rect.Right <= rect.Left || rect.Bottom <= rect.Top) return;
            Renderer::FillRect(rect, color);
        }

        // The panel paints where its visual transform puts it (scaled about its center, then
        // offset), which can leave part of its layout rect bare once a caller animates it.
        // Rounded inward so only pixels the panel fully covers are left out of the scrim.
        Rect32 PanelPaintedRect(const Element* panel)
        {
            Rect32 rect = panel->Geometry.BorderRect;
            const Transform32& transform = panel->VisualTransform;
            if (transform.IsIdentity()) return rect;

            f32 cx = (f32)(rect.Left + rect.Right) / 2.0f;
            f32 cy = (f32)(rect.Top + rect.Bottom) / 2.0f;
            f32 halfW = (f32)(rect.Right - rect.Left) / 2.0f * fabsf(transform.ScaleX);
            f32 halfH = (f32)(rect.Bottom - rect.Top) / 2.0f * fabsf(transform.ScaleY);
            cx += (f32)transform.TranslateX;
            cy += (f32)transform.TranslateY;
            return { (i32)ceilf(cx - halfW), (i32)ceilf(cy - halfH), (i32)floorf(cx + halfW), (i32)floorf(cy + halfH) };
        }

        void RenderModalBackdrop(Element* element)
        {
            Color bgColor = element->Style.BackgroundColor;
            if (bgColor.A == 0) return;

            Element* panel = GetElement(element->DataAs<BackdropResult>().PanelID);
            bool canSkipCoveredCore = panel && panel->Style.Opacity >= 1.0f && panel->Style.BackgroundColor.A == 255
                                      && !(panel->Style.Material == Material::Frost && IsFrostEnabled());

            if (!canSkipCoveredCore)
            {
                Renderer::FillRect(element->Geometry.BorderRect, bgColor);
                return;
            }

            Rect32 backdrop = element->Geometry.BorderRect;
            Rect32 panelRect = PanelPaintedRect(panel);
            BorderRadius cr = panel->Style.BorderRadius;
            f32 radiusScale = fabsf(panel->VisualTransform.ScaleX);

            i32 leftInset = (i32)ceilf((f32)max(cr.TopLeft, cr.BottomLeft) * radiusScale);
            i32 topInset = (i32)ceilf((f32)max(cr.TopLeft, cr.TopRight) * radiusScale);
            i32 rightInset = (i32)ceilf((f32)max(cr.TopRight, cr.BottomRight) * radiusScale);
            i32 bottomInset = (i32)ceilf((f32)max(cr.BottomLeft, cr.BottomRight) * radiusScale);

            Rect32 coveredCore = { max(backdrop.Left, panelRect.Left + leftInset), max(backdrop.Top, panelRect.Top + topInset),
                min(backdrop.Right, panelRect.Right - rightInset), min(backdrop.Bottom, panelRect.Bottom - bottomInset) };

            if (coveredCore.Right <= coveredCore.Left || coveredCore.Bottom <= coveredCore.Top)
            {
                Renderer::FillRect(backdrop, bgColor);
                return;
            }

            FillRectIfValid({ backdrop.Left, backdrop.Top, backdrop.Right, coveredCore.Top }, bgColor);
            FillRectIfValid({ backdrop.Left, coveredCore.Bottom, backdrop.Right, backdrop.Bottom }, bgColor);
            FillRectIfValid({ backdrop.Left, coveredCore.Top, coveredCore.Left, coveredCore.Bottom }, bgColor);
            FillRectIfValid({ coveredCore.Right, coveredCore.Top, backdrop.Right, coveredCore.Bottom }, bgColor);
        }
    } // namespace

    void Open(State* state)
    {
        // Caught mid-close, it grows back from where it is.
        if (state && OverlayInternal::Open(state)) state->ResumeOpenAnim = true;
    }

    void Close(State* state)
    {
        if (state) OverlayInternal::Close(state);
    }

    void Reset(State* state)
    {
        if (!state) return;
        ExitKeyboardNavRoot(state->PanelID);
        *state = {};
    }

    void Reenter(State* state)
    {
        if (!state || !state->IsOpen) return;
        state->PendingClose = false;
        state->NavFocusSettled = false;
        state->PanelID = 0;
        state->SkipNextOpenAnim = true;
    }

    bool HasKeyboardFocus(State* state)
    {
        if (!state) return false;
        return IsKeyboardNavRootActive(state->PanelID);
    }

    void SetDefaultFocus(State* state, ElementID elementID)
    {
        if (state) OverlayInternal::SetDefaultFocus(state, elementID);
    }

    namespace
    {
        constexpr u16 c_defaultPanelWidthDesign = 420;

        // How far the panel sits below the top of the window. A modal is positioned against
        // the viewport rather than built out of the spacing scale, so this is its own number.
        constexpr u16 c_defaultTopOffsetDesign = 100;

        ElementOptions ResolveModalPanelOptions(const ElementOptions& overrides, ComponentSize size)
        {
            ComponentMetrics metrics = GetComponentMetrics(size);
            Padding padding = metrics.Insets;
            u16 pad = max(padding.Left, padding.Top);
            ElementOptions defaults = Chrome::Surface(Chrome::SurfaceRole::Dialog)
                                          .Width(SizePixels(Sp(c_defaultPanelWidthDesign)))
                                          .MaxWidth(SizePercent(90))
                                          .Height(SizeFit())
                                          .Padding(Padding(pad))
                                          .Margin(Margin(MarginAuto))
                                          .Inset(Inset(Sp(c_defaultTopOffsetDesign), InsetAuto, InsetAuto, InsetAuto))
                                          .Position(Position::Absolute)
                                          .Gap(metrics.Gap)
                                          .Size(size);
            ElementOptions o = MergeElementOptions(overrides, defaults);
            o.Behavior.KeyboardNavRootX = true;
            o.Behavior.KeyboardNavRootY = true;
            o.Behavior.MouseClickable = true;

            return o;
        }
    } // namespace

    Element& BeginBuild(const SChar* id, State* state, const Options& options)
    {
        state->_FrameBackdropElement = nullptr;
        state->_FrameBackdropDefaults = options.Backdrop;
        state->_FrameHeaderDefaults = options.Header;
        state->_FrameBodyDefaults = options.Body;
        state->_FrameFooterDefaults = options.Footer;
        state->_FrameSize = EffectiveComponentSize(options._Size);
        state->_FrameClosed = false;
        // The parts fill the panel's width, unless the panel is given an alignment for them: as
        // `align-items` does on the web, anything but stretch leaves each part its own width.
        const bool aligned = options.Layout.AlignItems && options.Layout.AlignItems.Value != UI::AlignItems::Stretch;
        state->_FramePartWidth = aligned ? SizeFit() : SizeFill();

        // Escape unwinding the nav chain, or focus taken elsewhere, closes the modal.
        if (OverlayInternal::LostKeyboard(state)) Close(state);

        BeginFloatingLayer(Layer::Modal);

        // Full-screen backdrop. Width/Height/Position are always forced —
        // a backdrop that isn't fullscreen-absolute would defeat its purpose.
        // All other styling (color, border, opacity, ...) flows through
        // Options.Backdrop unchanged.
        ElementOptions backdropOpts = static_cast<const ElementOptions&>(options.Backdrop);
        if (options._Scrim && !backdropOpts.Style.BackgroundColor) backdropOpts.Style.BackgroundColor = Theme::GetColor(Theme::ColorToken::Scrim);
        backdropOpts.Layout.Width = SizeFill();
        backdropOpts.Layout.Height = SizeFill();
        backdropOpts.Layout.Position = Position::Absolute;
        if (!backdropOpts.Style.RenderBackground)
        {
            backdropOpts.Style.RenderBackground = RenderModalBackdrop;
        }
        backdropOpts.Behavior.MouseClickable = true;

        Element& backdrop = MakeElement<BackdropResult>(KeyedID(id, 0), backdropOpts);
        state->_FrameBackdropElement = &backdrop;

        ElementOptions resolved = ResolveModalPanelOptions(static_cast<const ElementOptions&>(options), state->_FrameSize);
        Element& panel = BeginContainer<Result>(id, resolved);
        backdrop.DataAs<BackdropResult>().PanelID = panel.ID;
        Element& panelSurface = panel;

        // Open/close animation: panel + backdrop fade and scale together.
        // PendingClose is set via Close(); when both anims run to
        // completion we finalize the close so the panel stops being emitted
        // next frame.
        bool freshOpen = state->IsOpen && state->PanelID == 0;
        bool wantClose = state->PendingClose;
        bool skipOpenAnim = freshOpen && state->SkipNextOpenAnim;
        if (skipOpenAnim)
        {
            Snap(&state->Anim.Opacity, 1.0f);
            Snap(&state->Anim.Scale, 1.0f);
        }
        bool closeFinished = TickOverlayAnim(&state->Anim, &panelSurface, freshOpen && !skipOpenAnim && !state->ResumeOpenAnim, wantClose, Motion::Dialog);
        state->SkipNextOpenAnim = false;
        state->ResumeOpenAnim = false;

        // A backdrop with a fill fades with the panel's open and close.
        if (state->_FrameBackdropElement && state->_FrameBackdropElement->Style.BackgroundColor.A > 0)
        {
            state->_FrameBackdropElement->Style.Opacity *= state->Anim.Opacity.Value;
        }

        if (closeFinished)
        {
            OverlayInternal::FinishClose(state);
            state->_FrameClosed = true;
        }

        // Enter the nav chain on the first frame the modal opens (edge-triggered).
        OverlayInternal::TakeKeyboard(state, panel.ID);

        panel.DataAs<Result>() = { state->IsOpen != 0 };
        return panel;
    }

    Result EndBuild(State* state)
    {
        ElementResult baseResult = EndContainer();

        if (state->_FrameBackdropElement)
        {
            ElementResult backdropResult = ResultFromElement(state->_FrameBackdropElement);
            if (backdropResult.Activated() && state->_FrameBackdropDefaults._LightDismiss)
            {
                Close(state);
            }
        }

        EndFloatingLayer();

        baseResult.Box->DataAs<Result>() = { state->IsOpen != 0 };
        Result result = MakeResult<Result>(baseResult);
        result.Closed = state->_FrameClosed;

        return result;
    }

    Element& BeginHeader(State* state, const ElementOptions& options)
    {
        ElementOptions themeDefaults = ElementOptions{}.Width(state->_FramePartWidth).Height(SizeFit()).Row().AlignItems(AlignItems::Center);

        ElementOptions perCallMergedWithDefaults = MergeElementOptions(options, state->_FrameHeaderDefaults);
        return BeginContainer(S("__header"), MergeElementOptions(perCallMergedWithDefaults, themeDefaults));
    }

    ElementResult EndHeader() { return EndContainer(); }

    Element& BeginBody(State* state, const ElementOptions& options)
    {
        ComponentSize specSize = state->_FrameSize;
        ElementOptions themeDefaults = ElementOptions{}.Width(state->_FramePartWidth).Height(SizeFit()).Gap(ComponentGap(specSize));

        ElementOptions perCallMergedWithDefaults = MergeElementOptions(options, state->_FrameBodyDefaults);
        return BeginContainer(S("__body"), MergeElementOptions(perCallMergedWithDefaults, themeDefaults));
    }

    ElementResult EndBody() { return EndContainer(); }

    Element& BeginFooter(State* state, const ElementOptions& options)
    {
        ComponentSize specSize = state->_FrameSize;
        ElementOptions themeDefaults = ElementOptions{}
                                           .Width(state->_FramePartWidth)
                                           .Height(SizeFit())
                                           .Gap(ComponentGap(specSize))
                                           .Row()
                                           .JustifyContent(JustifyContent::End)
                                           .AlignItems(AlignItems::Center);

        ElementOptions perCallMergedWithDefaults = MergeElementOptions(options, state->_FrameFooterDefaults);
        return BeginContainer(S("__footer"), MergeElementOptions(perCallMergedWithDefaults, themeDefaults));
    }

    ElementResult EndFooter() { return EndContainer(); }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        BeginBuild(id, state, options);

        i32 clickedButton = -1;

        if (options._Title)
        {
            BeginHeader(state);
            {
                Text(S("__title"), SString_FromCStr(GetArena(), options._Title),
                    TextOptions{}.FontSize(Em(Theme::Type::Title)).FontColor(Theme::GetColor(Theme::ColorToken::Text)).TextWrap(TextWrap::NoWrap));
            }
            EndHeader();
        }

        if (options._Message)
        {
            BeginBody(state);
            {
                Text(S("__message"), SString_FromCStr(GetArena(), options._Message),
                    TextOptions{}.FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary)).TextWrap(TextWrap::NoWrap));
            }
            EndBody();
        }

        if (options._Buttons && options._ButtonCount > 0)
        {
            BeginFooter(state);
            for (i32 i = 0; i < options._ButtonCount; i++)
            {
                const Button& button = options._Buttons[i];
                SString label = button._Label ? SString_FromCStr(GetArena(), button._Label) : SString{};

                if (UI::Button(KeyedID(S("__button"), (u64)i), label, UI::ButtonOptions{}.Variant(button._Variant)).Activated())
                {
                    clickedButton = i;
                    Close(state);
                }
            }
            EndFooter();
        }

        Result result = EndBuild(state);
        result.ButtonIndex = clickedButton;
        if (clickedButton >= 0) result.Closed = true;
        return result;
    }
}
