#include "loopui/pch.h"
#include "loopui/ui/components/composites/overlays/overlay_internal.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI::Overlay
{
    Json::Value FlyoutResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        return value;
    }

    namespace
    {
        struct ScrimResult : ElementResult
        {
            static constexpr const SChar* TypeName = S("scrim");
            struct Data
            {
                ElementID PanelID = {};
            };
            static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
        };

        void FillRectIfValid(Rect32 rect, Color color)
        {
            if (rect.Right <= rect.Left || rect.Bottom <= rect.Top) return;
            Renderer::FillRect(rect, color);
        }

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

        void RenderScrim(Element* element)
        {
            const Color color = element->Style.BackgroundColor;
            if (color.A == 0) return;

            const Element* panel = GetElement(element->DataAs<ScrimResult>().PanelID);
            const bool coversCore = panel && panel->Style.Opacity >= 1.0f && panel->Style.BackgroundColor.A == 255
                                    && !(panel->Style.Material == Material::Frost && IsFrostEnabled());
            const Rect32 scrim = element->Geometry.BorderRect;
            if (!coversCore)
            {
                Renderer::FillRect(scrim, color);
                return;
            }

            const Rect32 panelRect = PanelPaintedRect(panel);
            const BorderRadius radius = panel->Style.BorderRadius;
            const f32 radiusScale = fabsf(panel->VisualTransform.ScaleX);
            const i32 left = (i32)ceilf((f32)max(radius.TopLeft, radius.BottomLeft) * radiusScale);
            const i32 top = (i32)ceilf((f32)max(radius.TopLeft, radius.TopRight) * radiusScale);
            const i32 right = (i32)ceilf((f32)max(radius.TopRight, radius.BottomRight) * radiusScale);
            const i32 bottom = (i32)ceilf((f32)max(radius.BottomLeft, radius.BottomRight) * radiusScale);
            const Rect32 core = { max(scrim.Left, panelRect.Left + left), max(scrim.Top, panelRect.Top + top),
                min(scrim.Right, panelRect.Right - right), min(scrim.Bottom, panelRect.Bottom - bottom) };
            if (core.Right <= core.Left || core.Bottom <= core.Top)
            {
                Renderer::FillRect(scrim, color);
                return;
            }

            FillRectIfValid({ scrim.Left, scrim.Top, scrim.Right, core.Top }, color);
            FillRectIfValid({ scrim.Left, core.Bottom, scrim.Right, scrim.Bottom }, color);
            FillRectIfValid({ scrim.Left, core.Top, core.Left, core.Bottom }, color);
            FillRectIfValid({ core.Right, core.Top, scrim.Right, core.Bottom }, color);
        }

        i32 ClampCoordinate(i32 value, i32 minimum, i32 maximum) { return max(minimum, min(value, maximum)); }
        i32 ClampPositiveI32(u32 value) { return (i32)min(value, (u32)INT32_MAX); }
        u16 ClampU16(i32 value) { return (u16)ClampCoordinate(value, 0, UINT16_MAX); }
        i16 ClampInset(i32 value) { return (i16)ClampCoordinate(value, 0, INT16_MAX); }

        void FinishClose(State* overlay)
        {
            overlay->IsOpen = false;
            overlay->PendingClose = false;
            overlay->NavFocusSettled = false;
            overlay->PanelID = 0;
        }
    }

    bool Open(State* state)
    {
        if (!state || (state->IsOpen && !state->PendingClose)) return false;
        const bool reopening = state->IsOpen;
        if (!reopening) Snap(&state->Presence, 0.0f);
        state->IsOpen = true;
        state->PendingClose = false;
        state->NavFocusSettled = false;
        if (reopening) state->PanelID = 0;
        UI::RequestNextFrame(UI::FrameReason::Animation);
        return reopening;
    }

    void Close(State* state)
    {
        if (!state || !state->IsOpen || state->PendingClose) return;
        state->PendingClose = true;
        ExitKeyboardNavRoot(state->PanelID);
        UI::RequestNextFrame(UI::FrameReason::Animation);
    }

    void Toggle(State* state)
    {
        if (!state) return;
        if (IsShowing(state)) Close(state);
        else Open(state);
    }

    void Reset(State* state)
    {
        if (!state) return;
        ExitKeyboardNavRoot(state->PanelID);
        state->IsOpen = false;
        state->PendingClose = false;
        state->NavFocusSettled = false;
        state->PanelID = 0;
        Snap(&state->Presence, 0.0f);
    }

    bool IsOpen(const State* state) { return state && state->IsOpen; }
    bool IsClosing(const State* state) { return state && state->IsOpen && state->PendingClose; }
    bool IsShowing(const State* state) { return state && state->IsOpen && !state->PendingClose; }

    void SetDefaultFocus(const State* state, ElementID elementID)
    {
        if (!state || !elementID.IsValid() || !state->IsOpen || state->PendingClose) return;

        Element* panel = GetElement(state->PanelID);
        if (!panel) return;
        if (panel->State.KeyboardFocusTargetState != KeyboardFocusState::None) return;

        SetKeyboardFocus(elementID, KeyboardFocusState::Hot);
    }

    namespace Internal
    {
        namespace
        {
            bool TickPresence(State* overlay, f32 enterMs, f32* presence)
            {
                const bool closing = overlay->PendingClose;
                *presence = Animate(&overlay->Presence, closing ? 0.0f : 1.0f, closing ? Motion::Exit : enterMs, Easing::EaseOut);
                if (!closing || !overlay->Presence.Finished) return false;
                FinishClose(overlay);
                UI::RequestNextFrame(UI::FrameReason::Animation);
                return true;
            }

            void TakeKeyboard(State* overlay, ElementID panelID)
            {
                if (!overlay->IsOpen || overlay->PendingClose || overlay->PanelID != 0) return;
                EnterKeyboardNavRoot(panelID);
                overlay->PanelID = panelID;
            }

            bool TrackKeyboard(State* overlay)
            {
                if (!overlay->IsOpen || overlay->PendingClose || overlay->PanelID == 0) return false;
                if (WasKeyboardNavRootCancelled(overlay->PanelID)) return true;
                if (IsKeyboardNavRootActive(overlay->PanelID))
                {
                    overlay->NavFocusSettled = true;
                    return false;
                }
                const KeyboardFocusInfo focus = GetKeyboardFocus();
                if (overlay->NavFocusSettled && (!focus.TargetID.IsValid() || focus.State == KeyboardFocusState::None)) EnterKeyboardNavRoot(overlay->PanelID);
                return false;
            }

            Element& MakeScrim(const SChar* id, bool scrim, f32 presence)
            {
                ElementOptions options = ElementOptions{}.Width(SizeFill()).Height(SizeFill()).Position(Position::Absolute).Clickable().RenderBackground(RenderScrim);
                if (scrim) options.BackgroundColor(Theme::GetColor(Theme::ColorToken::Scrim));
                Element& element = MakeElement<ScrimResult>(id, 0, options);
                element.Style.Opacity *= presence;
                return element;
            }
        }

        void ApplyPanelShell(ElementOptions* panel)
        {
            panel->Layout.Position = Position::Absolute;
            panel->Layout.Direction = FlexDirection::Column;
            panel->Layout.RowGap = (u16)0;
            panel->Layout.ColumnGap = {};
            panel->Layout.JustifyContent = {};
            panel->Layout.AlignItems = {};
            panel->Layout.AlignContent = {};
            panel->Layout.Overflow = {};
            panel->Layout.Wrap = {};
            panel->Layout.Reverse = {};
            panel->Behavior.KeyboardNavRootX = true;
            panel->Behavior.KeyboardNavRootY = true;
            panel->Behavior.MouseClickable = true;
        }

        bool BeginScrimPanel(const SChar* id, PanelState* state, const SChar* title, Opt<ComponentSize> size, bool scrim,
            bool dismissable, bool lightDismiss, f32* outPresence)
        {
            S_FAIL_IF(id == nullptr || state == nullptr);
            state->_FrameScrim = nullptr;
            state->_FrameTitle = title ? SString_FromCStr(GetArena(), title) : SString{};
            state->_FrameSize = EffectiveComponentSize(size);
            state->_FrameEmitted = false;
            state->_FrameClosed = false;
            state->_FrameDismissable = dismissable;
            state->_FrameLightDismiss = lightDismiss;

            if (!state->IsOpen) return false;
            if (TrackKeyboard(state)) Close(state);

            f32 presence = 0.0f;
            if (TickPresence(state, Motion::Dialog, &presence))
            {
                state->_FrameClosed = true;
                return false;
            }

            BeginFloatingLayer(Layer::Modal);
            state->_FrameEmitted = true;
            state->_FrameScrim = &MakeScrim(id, scrim, presence);
            if (outPresence) *outPresence = presence;
            return true;
        }

        void AttachPanel(PanelState* state, Element* panel)
        {
            if (state->_FrameScrim) state->_FrameScrim->DataAs<ScrimResult>().PanelID = panel->ID;
            panel->Behavior.KeyboardNavRootHoldsCancel = !state->_FrameDismissable;
            TakeKeyboard(state, panel->ID);
            state->Parts.Body = nullptr;
            state->Parts.BodyOpen = false;
            state->Parts.FooterOpen = false;
            state->Parts.HadFooter = state->Parts.HasFooter;
            state->Parts.HasFooter = false;
        }

        bool EndScrimPanel(PanelState* state, ElementResult* outBase)
        {
            if (!state->_FrameEmitted) return false;
            if (state->Parts.FooterOpen) EndFooter(&state->Parts);
            if (state->Parts.BodyOpen)
            {
                EndContainer();
                EndContainer();
                state->Parts.BodyOpen = false;
            }
            *outBase = EndContainer();
            if (ResultFromElement(state->_FrameScrim).Activated() && state->_FrameDismissable && state->_FrameLightDismiss) Close(state);
            EndFloatingLayer();
            return true;
        }

        ElementOptions BodyContent(const ElementOptions& options, u16 gap)
        {
            ElementOptions content = ElementOptions{}.Width(SizeFill()).Height(SizeFit()).FlexShrink(0).Column().Gap(gap);
            const ElementLayout& flow = options.Layout;
            content.Layout.Direction = flow.Direction.Or(content.Layout.Direction);
            content.Layout.RowGap = flow.RowGap.Or(content.Layout.RowGap);
            content.Layout.ColumnGap = flow.ColumnGap.Or(content.Layout.ColumnGap);
            content.Layout.JustifyContent = flow.JustifyContent;
            content.Layout.AlignItems = flow.AlignItems;
            content.Layout.AlignContent = flow.AlignContent;
            content.Layout.Wrap = flow.Wrap;
            content.Layout.Reverse = flow.Reverse;
            return content;
        }

        void BeginBody(PanelState::PartsState* parts, const ElementOptions& viewport, const ElementOptions& content)
        {
            parts->Body = &BeginContainer(S("__body"), viewport);
            BeginContainer(S("__content"), content);
            parts->BodyOpen = true;
        }

        bool BeginFooter(PanelState::PartsState* parts, const ElementOptions& options)
        {
            if (parts->FooterOpen) return false;
            if (parts->BodyOpen)
            {
                EndContainer();
                EndContainer();
                parts->BodyOpen = false;
            }
            BeginContainer(S("__footer"), options);
            parts->FooterOpen = true;
            parts->HasFooter = true;
            return true;
        }

        void EndFooter(PanelState::PartsState* parts)
        {
            if (!parts->FooterOpen) return;
            EndContainer();
            parts->FooterOpen = false;
        }

        Placement ResolvePlacement(const FlyoutParams& params, Size32 measured, Size32 window)
        {
            i32 windowW = max(1, ClampPositiveI32(window.Width));
            i32 windowH = max(1, ClampPositiveI32(window.Height));
            i32 insetX = min((i32)params.ViewportInset, (windowW - 1) / 2);
            i32 insetY = min((i32)params.ViewportInset, (windowH - 1) / 2);
            i32 viewportL = insetX;
            i32 viewportT = insetY;
            i32 viewportR = windowW - insetX;
            i32 viewportB = windowH - insetY;
            i32 viewportW = max(1, viewportR - viewportL);

            i32 minW = ClampCoordinate((i32)params.MinWidth, 1, min(viewportW, (i32)UINT16_MAX));
            i32 maxW = min(viewportW, (i32)UINT16_MAX);
            if (params.MaxWidth && *params.MaxWidth > 0) maxW = min(maxW, (i32)*params.MaxWidth);
            maxW = max(maxW, minW);

            i32 desiredW = params.Width ? (i32)*params.Width : ClampPositiveI32(measured.Width);
            desiredW = ClampCoordinate(desiredW, minW, maxW);

            i32 anchorL = params.AnchorRect.Left;
            i32 anchorR = max(params.AnchorRect.Right, anchorL);

            Placement result = {};
            result.MinWidth = ClampU16(minW);
            result.MaxWidth = ClampU16(maxW);
            if (params.Width) result.Width = ClampU16(desiredW);

            if (IsBesideAnchor(params.Anchor))
            {
                i32 rightStart = anchorR + (i32)params.Gap;
                i32 leftStart = anchorL - (i32)params.Gap - desiredW;
                bool fitsRight = (rightStart + desiredW) <= viewportR;
                bool fitsLeft = leftStart >= viewportL;
                bool placeRight = (params.Anchor == Anchor::Right) ? (fitsRight || !fitsLeft) : (!fitsLeft && fitsRight);

                i16 besideLeft = InsetAuto;
                i16 besideRight = InsetAuto;
                if (placeRight)
                {
                    besideLeft = ClampInset(ClampCoordinate(rightStart, viewportL, max(viewportL, viewportR - desiredW)));
                }
                else
                {
                    besideRight = ClampInset(windowW - ClampCoordinate(anchorL - (i32)params.Gap, viewportL + desiredW, viewportR));
                }

                i32 besideMaxH = ClampCoordinate(viewportB - viewportT, 1, UINT16_MAX);
                if (params.MaxHeight && *params.MaxHeight > 0) besideMaxH = min(besideMaxH, (i32)*params.MaxHeight);
                besideMaxH = max(1, besideMaxH);

                i32 besideH = ClampCoordinate(params.Height ? (i32)*params.Height : ClampPositiveI32(measured.Height), 1, besideMaxH);
                if (params.Height) result.Height = ClampU16(besideH);

                const i32 besideTop =
                    params.Centered ? params.AnchorRect.Top + (params.AnchorRect.Bottom - params.AnchorRect.Top) / 2 - besideH / 2 : params.AnchorRect.Top;
                result.MaxHeight = ClampU16(besideMaxH);
                result.PanelOffset = Inset(ClampInset(ClampCoordinate(besideTop, viewportT, max(viewportT, viewportB - besideH))), besideRight, InsetAuto, besideLeft);
                result.Side = placeRight ? Anchor::Right : Anchor::Left;
                return result;
            }

            bool alignLeading = (anchorL + desiredW <= viewportR) || (anchorR - desiredW < viewportL);

            i16 offsetLeft = InsetAuto;
            i16 offsetRight = InsetAuto;
            if (params.Centered)
            {
                offsetLeft = ClampInset(ClampCoordinate(anchorL + (anchorR - anchorL) / 2 - desiredW / 2, viewportL, max(viewportL, viewportR - desiredW)));
            }
            else if (alignLeading)
            {
                offsetLeft = ClampInset(ClampCoordinate(anchorL, viewportL, max(viewportL, viewportR - desiredW)));
            }
            else
            {
                offsetRight = ClampInset(windowW - ClampCoordinate(anchorR, viewportL + desiredW, viewportR));
            }

            i32 belowEdge = ClampCoordinate(params.AnchorRect.Bottom + (i32)params.Gap, viewportT, viewportB);
            i32 aboveEdge = ClampCoordinate(params.AnchorRect.Top - (i32)params.Gap, viewportT, viewportB);
            i32 spaceBelow = viewportB - belowEdge;
            i32 spaceAbove = aboveEdge - viewportT;

            const i32 needed = params.Height ? max(1, (i32)*params.Height) : ClampPositiveI32(measured.Height);
            const bool fitsBelow = spaceBelow >= needed;
            const bool fitsAbove = spaceAbove >= needed;
            bool openBelow;
            switch (params.Anchor)
            {
            case Anchor::Bottom:
                openBelow = fitsBelow || !fitsAbove;
                break;
            case Anchor::Top:
                openBelow = !fitsAbove && fitsBelow;
                break;
            default:
                openBelow =
                    params.Height ? (spaceBelow >= max(1, (i32)*params.Height)) || (spaceBelow >= spaceAbove) : spaceBelow >= spaceAbove;
                break;
            }

            i32 maxHeight = ClampCoordinate(openBelow ? spaceBelow : spaceAbove, 1, UINT16_MAX);
            if (params.MaxHeight && *params.MaxHeight > 0) maxHeight = min(maxHeight, (i32)*params.MaxHeight);
            maxHeight = max(1, maxHeight);

            result.MaxHeight = ClampU16(maxHeight);

            i16 offsetTop = InsetAuto;
            i16 offsetBottom = InsetAuto;
            if (params.Height)
            {
                i32 flyoutH = min(max(1, (i32)*params.Height), maxHeight);
                result.Height = ClampU16(flyoutH);
                offsetTop = ClampInset(ClampCoordinate(openBelow ? belowEdge : aboveEdge - flyoutH, viewportT, max(viewportT, viewportB - flyoutH)));
            }
            else if (openBelow)
            {
                offsetTop = ClampInset(min(belowEdge, viewportB - 1));
            }
            else
            {
                offsetBottom = ClampInset(windowH - max(viewportT + 1, aboveEdge));
            }

            result.PanelOffset = Inset(offsetTop, offsetRight, offsetBottom, offsetLeft);
            result.Side = openBelow ? Anchor::Bottom : Anchor::Top;
            return result;
        }
    }

    Element& BeginFlyout(const SChar* id, FlyoutState* state, const FlyoutParams& params, const FlyoutOptions& options, const ElementType& type)
    {
        state->_FrameResult = {};
        state->_FrameResult.IsOpen = state->IsOpen;
        state->_FrameBackdrop = nullptr;
        state->_FrameSink = nullptr;
        state->_FrameFlyoutEmitted = false;
        state->_FrameAcceptsContent = false;
        state->_FrameFreshOpen = false;
        state->_FrameDismissed = state->BackdropDismissed;
        state->_FrameCancelled = false;
        state->BackdropDismissed = false;

        if (state->IsOpen && !state->PendingClose && state->PanelID != 0 && !IsKeyboardNavRootActive(state->PanelID))
        {
            state->_FrameDismissed = true;
            state->_FrameCancelled = WasKeyboardNavRootCancelled(state->PanelID);
            Close(state);
        }

        if (!state->IsOpen)
        {
            Element& sink = MakeElement(id,
                ElementOptions{}.Width(SizePixels(0)).Height(SizePixels(0)).Position(Position::Absolute).Overflow(Overflow::Hidden), type);
            BeginParent(&sink);
            state->_FrameSink = &sink;
            return sink;
        }

        state->_FrameFlyoutEmitted = true;

        Layer flyoutLayer = GetCurrentFloatingLayer();
        if (flyoutLayer == Layer::Normal) flyoutLayer = Layer::Popup;
        BeginFloatingLayer(flyoutLayer);

        state->_FrameBackdrop =
            params.Backdrop
                ? &MakeElement(id, 0, ElementOptions{}.Width(SizeFill()).Height(SizeFill()).Position(Position::Absolute).Clickable())
                : nullptr;

        Size32 measured = {};
        if (const Element* surface = state->SurfaceID.IsValid() ? GetElement(state->SurfaceID) : nullptr)
        {
            measured = surface->Geometry.DesiredSize;
        }

        Internal::Placement placement = Internal::ResolvePlacement(params, measured, GetWindowSize());

        ElementOptions flyoutOptions = options;
        flyoutOptions.Layout.Position = Position::Absolute;
        flyoutOptions.Layout.Inset = placement.PanelOffset;
        flyoutOptions.Layout.Width = placement.Width ? SizePixels(*placement.Width) : SizeFit();
        flyoutOptions.Layout.MinWidth = SizePixels(placement.MinWidth);
        flyoutOptions.Layout.MaxWidth = SizePixels(placement.MaxWidth);
        flyoutOptions.Layout.Height = placement.Height ? SizePixels(*placement.Height) : SizeFit();
        flyoutOptions.Layout.MaxHeight = SizePixels(placement.MaxHeight);
        flyoutOptions.Behavior.KeyboardNavRootY = true;
        if (params.ScrollWhenConstrained) flyoutOptions.Layout.Overflow = options.Layout.Overflow.Or(Overflow::Auto);

        Element& flyout = BeginContainer(id, flyoutOptions, type);

        const bool freshOpen = state->IsOpen && state->PanelID == 0;
        const bool closed = TickOverlayAnim(&state->Presence, &flyout, false, state->PendingClose, Motion::Enter);
        if (closed)
        {
            FinishClose(state);
            state->SurfaceID = 0;
            state->_FrameResult.IsOpen = false;
            state->_FrameResult.Closed = true;
            return flyout;
        }

        if (!state->PendingClose)
        {
            if (freshOpen)
            {
                state->PanelID = flyout.ID;
                state->_FrameFreshOpen = true;
            }

            EnterKeyboardNavRoot(state->PanelID);
        }

        state->SurfaceID = flyout.ID;
        state->_FrameAcceptsContent = true;
        return flyout;
    }

    FlyoutResult EndFlyout(FlyoutState* state)
    {
        if (state->_FrameFlyoutEmitted)
        {
            static_cast<ElementResult&>(state->_FrameResult) = EndContainer();
            if (ResultFromElement(state->_FrameBackdrop).Activated() && state->IsOpen && !state->PendingClose)
            {
                state->BackdropDismissed = true;
                Close(state);
            }
            EndFloatingLayer();
        }
        else
        {
            EndParent();
            static_cast<ElementResult&>(state->_FrameResult) = ResultFromElement(state->_FrameSink);
        }

        if (Element* root = state->_FrameResult.Box; root && root->Is<FlyoutResult>())
        {
            root->DataAs<FlyoutResult>() = { state->IsOpen != 0 };
        }
        return state->_FrameResult;
    }

    bool AcceptsContent(const FlyoutState* state) { return state && state->_FrameAcceptsContent; }
    bool IsFreshOpen(const FlyoutState* state) { return state && state->_FrameFreshOpen; }
    bool WasDismissed(const FlyoutState* state) { return state && state->_FrameDismissed; }
    bool WasCancelled(const FlyoutState* state) { return state && state->_FrameCancelled; }

    Rect32 ScreenRect(const Element* element)
    {
        if (!element) return {};

        const Rect32& box = element->Geometry.BorderRect;
        const ScrollOffset scroll = element->Geometry.CumulativeScrollTransform;
        return {
            box.Left - scroll.TranslateX,
            box.Top - scroll.TranslateY,
            box.Right - scroll.TranslateX,
            box.Bottom - scroll.TranslateY,
        };
    }

    Rect32 PanelRect(const FlyoutState* state)
    {
        if (!state || !state->IsOpen) return {};
        const Element* surface = state->SurfaceID.IsValid() ? GetElement(state->SurfaceID) : nullptr;
        return surface ? surface->Geometry.BorderRect : Rect32{};
    }

    const SChar* SuffixedID(const SChar* id, const SChar* suffix)
    {
        const u32 length = SStr_Length(id) + SStr_Length(suffix) + 1;
        SChar* buffer = (SChar*)SArena_Alloc(GetArena(), (size_t)length * sizeof(SChar), alignof(SChar));
        SStr_Format(buffer, length, S("%s%s"), id, suffix);
        return buffer;
    }

    ElementOptions SurfaceDefaults(ComponentSize size)
    {
        return Chrome::Surface(Chrome::SurfaceRole::Floating).Size(size);
    }

    u16 DefaultMinWidth() { return Em(DefaultMinWidthEm); }
    u16 DefaultMaxWidth() { return Em(DefaultMaxWidthEm); }
}
