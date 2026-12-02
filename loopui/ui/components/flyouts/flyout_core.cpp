#include "loopui/pch.h"
#include "loopui/ui/components/flyouts/flyout_core.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/overlay_internal.h"

namespace UI::FlyoutCore
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        return value;
    }

    struct State : OverlayInternal::Lifecycle
    {
        ElementID SurfaceID = 0;
        u8 BackdropDismissed : 1 = false;

        Result _FrameResult = {};
        Element* _FrameBackdrop = nullptr;
        Element* _FrameSink = nullptr;
        u8 _FrameFlyoutEmitted : 1 = false;
        u8 _FrameAcceptsContent : 1 = false;
        u8 _FrameFreshOpen : 1 = false;
        u8 _FrameDismissed : 1 = false;
        u8 _FrameCancelled : 1 = false;
    };

    namespace
    {
        i32 ClampCoordinate(i32 value, i32 minimum, i32 maximum) { return max(minimum, min(value, maximum)); }
        i32 ClampPositiveI32(u32 value) { return (i32)min(value, (u32)INT32_MAX); }
        u16 ClampU16(i32 value) { return (u16)ClampCoordinate(value, 0, UINT16_MAX); }
        i16 ClampInset(i32 value) { return (i16)ClampCoordinate(value, 0, INT16_MAX); }
    }

    Internal::Placement Internal::ResolvePlacement(const Params& params, Size32 measured, Size32 window)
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

    State* MakeState(SArena* arena) { return SArena_PushAndZeroStruct(arena, State); }

    void ReleaseState(State* state)
    {
        if (state) OverlayInternal::Reset(state);
    }

    bool IsOpen(const State* state) { return state && state->IsOpen; }

    bool IsClosing(const State* state) { return state && state->IsOpen && state->PendingClose; }

    bool IsShowing(const State* state) { return state && state->IsOpen && !state->PendingClose; }

    void Open(State* state)
    {
        if (state) OverlayInternal::Open(state);
    }

    void Close(State* state)
    {
        if (state) OverlayInternal::Close(state);
    }

    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options, const ElementType& type)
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
                ? &MakeElement(KeyedID(id, 0), ElementOptions{}.Width(SizeFill()).Height(SizeFill()).Position(Position::Absolute).Clickable())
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
        Element& flyoutSurface = flyout;

        const bool freshOpen = state->IsOpen && state->PanelID == 0;
        const bool closed = TickOverlayAnim(&state->Presence, &flyoutSurface, false, state->PendingClose, Motion::Enter);
        if (closed)
        {
            OverlayInternal::FinishClose(state);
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

        state->SurfaceID = flyoutSurface.ID;

        state->_FrameAcceptsContent = true;
        return flyout;
    }

    Result EndBuild(State* state)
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

        if (Element* root = state->_FrameResult.Box; root && root->Is<Result>())
        {
            root->DataAs<Result>() = { state->IsOpen != 0 };
        }
        return state->_FrameResult;
    }

    bool AcceptsContent(const State* state) { return state && state->_FrameAcceptsContent; }

    bool IsFreshOpen(const State* state) { return state && state->_FrameFreshOpen; }

    bool WasDismissed(const State* state) { return state && state->_FrameDismissed; }

    bool WasCancelled(const State* state) { return state && state->_FrameCancelled; }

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

    Rect32 PanelRect(const State* state)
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

    u16 DefaultMinWidth() { return Em(c_defaultMinWidthEm); }

    u16 DefaultMaxWidth() { return Em(c_defaultMaxWidthEm); }
}
