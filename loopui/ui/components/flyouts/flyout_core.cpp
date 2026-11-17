#include "loopui/pch.h"
#include "loopui/ui/components/flyouts/flyout_core.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"

namespace UI::FlyoutCore
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        return value;
    }

    struct State
    {
        u8 Open : 1 = false;
        u8 PendingClose : 1 = false;
        ElementID FlyoutID = 0;
        ElementID SurfaceID = 0;
        OverlayAnim Anim = {};

        Result _FrameResult = {};
        Element* _FrameBackdrop = nullptr;
        Element* _FrameSink = nullptr;
        u8 _FrameFlyoutEmitted : 1 = false;
        u8 _FrameAcceptsContent : 1 = false;
        u8 _FrameFreshOpen : 1 = false;
    };

    namespace
    {
        i32 ClampCoordinate(i32 value, i32 minimum, i32 maximum) { return max(minimum, min(value, maximum)); }
    } // namespace

    Internal::Placement Internal::ResolvePlacement(const Params& params, Size32 measured, Size32 window)
    {
        i32 windowW = max(1, (i32)window.Width);
        i32 windowH = max(1, (i32)window.Height);
        i32 insetX = min((i32)params.ViewportInset, (windowW - 1) / 2);
        i32 insetY = min((i32)params.ViewportInset, (windowH - 1) / 2);
        i32 viewportL = insetX;
        i32 viewportT = insetY;
        i32 viewportR = windowW - insetX;
        i32 viewportB = windowH - insetY;
        i32 viewportW = max(1, viewportR - viewportL);

        i32 minW = ClampCoordinate((i32)params.MinWidth, 1, viewportW);
        i32 maxW = viewportW;
        if (params.MaxWidth && *params.MaxWidth > 0) maxW = min(maxW, (i32)*params.MaxWidth);
        maxW = max(maxW, minW);

        // A content-sized panel places against what it measured last frame, which is
        // nothing until it has been built once.
        i32 desiredW = params.Width ? (i32)*params.Width : (i32)measured.Width;
        desiredW = ClampCoordinate(desiredW, minW, maxW);

        i32 anchorL = params.AnchorRect.Left;
        i32 anchorR = max(params.AnchorRect.Right, anchorL);

        Placement result = {};
        result.MinWidth = (u16)minW;
        result.MaxWidth = (u16)maxW;
        if (params.Width) result.Width = (u16)desiredW;

        if (IsBesideAnchor(params.Anchor))
        {
            i32 rightStart = anchorR + (i32)params.Gap;
            i32 leftStart = anchorL - (i32)params.Gap - desiredW;
            bool fitsRight = (rightStart + desiredW) <= viewportR;
            bool fitsLeft = leftStart >= viewportL;
            bool placeRight = (params.Anchor == Anchor::Right) ? (fitsRight || !fitsLeft) : (!fitsLeft && fitsRight);

            u16 besideLeft = OffsetAuto;
            u16 besideRight = OffsetAuto;
            if (placeRight)
            {
                besideLeft = (u16)ClampCoordinate(rightStart, viewportL, max(viewportL, viewportR - desiredW));
            }
            else
            {
                besideRight = (u16)(windowW - ClampCoordinate(anchorL - (i32)params.Gap, viewportL + desiredW, viewportR));
            }

            i32 besideMaxH = max(1, viewportB - viewportT);
            if (params.MaxHeight && *params.MaxHeight > 0) besideMaxH = min(besideMaxH, (i32)*params.MaxHeight);
            besideMaxH = max(1, besideMaxH);

            i32 besideH = ClampCoordinate(params.Height ? (i32)*params.Height : (i32)measured.Height, 1, besideMaxH);
            if (params.Height) result.Height = (u16)besideH;

            result.MaxHeight = (u16)besideMaxH;
            result.PanelOffset = Offset(besideLeft,
                (u16)ClampCoordinate(params.AnchorRect.Top, viewportT, max(viewportT, viewportB - besideH)), besideRight, OffsetAuto);
            return result;
        }

        // Run from the anchor's leading edge, flip to hang off its trailing edge when that
        // would overshoot, and clamp when neither side fits. Flipping is what keeps a menu
        // near the right edge off the cursor rather than merely on-screen.
        bool alignLeading = (anchorL + desiredW <= viewportR) || (anchorR - desiredW < viewportL);

        u16 offsetLeft = OffsetAuto;
        u16 offsetRight = OffsetAuto;
        if (alignLeading)
        {
            offsetLeft = (u16)ClampCoordinate(anchorL, viewportL, max(viewportL, viewportR - desiredW));
        }
        else
        {
            offsetRight = (u16)(windowW - ClampCoordinate(anchorR, viewportL + desiredW, viewportR));
        }

        i32 belowEdge = ClampCoordinate(params.AnchorRect.Bottom + (i32)params.Gap, viewportT, viewportB);
        i32 aboveEdge = ClampCoordinate(params.AnchorRect.Top - (i32)params.Gap, viewportT, viewportB);
        i32 spaceBelow = viewportB - belowEdge;
        i32 spaceAbove = aboveEdge - viewportT;

        bool openBelow;
        switch (params.Anchor)
        {
        case Anchor::Bottom:
            openBelow = true;
            break;
        case Anchor::Top:
            openBelow = false;
            break;
        default:
            openBelow =
                params.Height ? (spaceBelow >= max(1, (i32)*params.Height)) || (spaceBelow >= spaceAbove) : spaceBelow >= spaceAbove;
            break;
        }

        i32 maxHeight = max(1, openBelow ? spaceBelow : spaceAbove);
        if (params.MaxHeight && *params.MaxHeight > 0) maxHeight = min(maxHeight, (i32)*params.MaxHeight);
        maxHeight = max(1, maxHeight);

        result.MaxHeight = (u16)maxHeight;

        u16 offsetTop = OffsetAuto;
        u16 offsetBottom = OffsetAuto;
        if (params.Height)
        {
            i32 flyoutH = min(max(1, (i32)*params.Height), maxHeight);
            result.Height = (u16)flyoutH;
            offsetTop = (u16)ClampCoordinate(openBelow ? belowEdge : aboveEdge - flyoutH, viewportT, max(viewportT, viewportB - flyoutH));
        }
        else if (openBelow)
        {
            offsetTop = (u16)min(belowEdge, viewportB - 1);
        }
        else
        {
            offsetBottom = (u16)(windowH - max(viewportT + 1, aboveEdge));
        }

        result.PanelOffset = Offset(offsetLeft, offsetTop, offsetRight, offsetBottom);
        return result;
    }

    State* MakeState(SArena* arena) { return SArena_PushAndZeroStruct(arena, State); }

    void ReleaseState(State* state) { (void)state; }

    bool IsOpen(const State* state) { return state && state->Open; }

    bool IsClosing(const State* state) { return state && state->Open && state->PendingClose; }

    void Open(State* state)
    {
        if (!state || state->Open) return;
        state->Open = true;
        state->PendingClose = false;
    }

    void Close(State* state)
    {
        if (!state || !state->Open) return;
        state->PendingClose = true;
        ExitKeyboardNavRoot(state->FlyoutID);
        // A light-dismiss lands in EndBuild, after this frame's exit tick, so ask for the next.
        Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
    }

    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options, const ElementType& type)
    {
        state->_FrameResult = {};
        state->_FrameResult.IsOpen = state->Open || state->PendingClose;
        state->_FrameBackdrop = nullptr;
        state->_FrameSink = nullptr;
        state->_FrameFlyoutEmitted = false;
        state->_FrameAcceptsContent = false;
        state->_FrameFreshOpen = false;

        if (state->Open && !state->PendingClose && state->FlyoutID != 0 && !IsKeyboardNavRootActive(state->FlyoutID))
        {
            Close(state);
        }

        if (!state->Open && !state->PendingClose)
        {
            // Callers build their content unconditionally — that is the point of an
            // immediate-mode API — so give it somewhere to land. One zero-sized, clipped,
            // out-of-flow node is the difference between a closed panel being invisible and
            // its rows appearing inline in the caller's layout.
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
        flyoutOptions.Layout.Offset = placement.PanelOffset;
        flyoutOptions.Layout.Width = placement.Width ? SizePixels(*placement.Width) : SizeFit();
        flyoutOptions.Layout.MinWidth = SizePixels(placement.MinWidth);
        flyoutOptions.Layout.MaxWidth = SizePixels(placement.MaxWidth);
        flyoutOptions.Layout.Height = placement.Height ? SizePixels(*placement.Height) : SizeFit();
        flyoutOptions.Layout.MaxHeight = SizePixels(placement.MaxHeight);
        flyoutOptions.Behavior.KeyboardNavRootY = true;
        if (params.ScrollWhenConstrained) flyoutOptions.Layout.Overflow = options.Layout.Overflow.Or(Overflow::Auto);

        Element& flyout = BeginContainer(id, flyoutOptions, type);
        Element& flyoutSurface = flyout;

        bool freshOpen = state->Open && state->FlyoutID == 0;
        if (TickOverlayAnim(&state->Anim, &flyoutSurface, freshOpen, state->PendingClose, Motion::Enter))
        {
            state->Open = false;
            state->PendingClose = false;
            state->FlyoutID = 0;
            state->SurfaceID = 0;
            state->_FrameResult.IsOpen = false;
            state->_FrameResult.Closed = true;
            return flyout;
        }

        if (!state->PendingClose)
        {
            if (freshOpen)
            {
                state->FlyoutID = flyout.ID;
                state->_FrameFreshOpen = true;
            }

            // Re-asserted every frame, because the check at the top of Begin closes the panel the
            // moment its nav root stops being the active one. Entering the root, rather than
            // setting a focus target inside it, leaves focus with anything nested inside. Re-entry
            // is idempotent and preserves the suspended parent focus.
            EnterKeyboardNavRoot(state->FlyoutID);
        }

        // The panel carries the placement spec, so it is the node whose measured width feeds
        // next frame's layout.
        state->SurfaceID = flyoutSurface.ID;

        state->_FrameAcceptsContent = true;
        return flyout;
    }

    Result EndBuild(State* state)
    {
        if (state->_FrameFlyoutEmitted)
        {
            static_cast<ElementResult&>(state->_FrameResult) = EndContainer();
            if (ResultFromElement(state->_FrameBackdrop).Activated()) Close(state);
            EndFloatingLayer();
        }
        else
        {
            EndParent(); // the sink
            // A closed flyout still emitted the sink, so Result always reports a real element.
            static_cast<ElementResult&>(state->_FrameResult) = ResultFromElement(state->_FrameSink);
        }

        if (Element* root = state->_FrameResult.Box; root && root->Is<Result>())
        {
            root->DataAs<Result>() = { state->Open != 0 };
        }
        return state->_FrameResult;
    }

    bool AcceptsContent(const State* state) { return state && state->_FrameAcceptsContent; }

    bool IsFreshOpen(const State* state) { return state && state->_FrameFreshOpen; }

    Rect32 ScreenRect(const Element* element)
    {
        if (!element) return {};

        const Rect32& box = element->Geometry.BorderRect;
        const Transform32& scroll = element->Geometry.CumulativeScrollTransform;
        return {
            box.Left - scroll.TranslateX,
            box.Top - scroll.TranslateY,
            box.Right - scroll.TranslateX,
            box.Bottom - scroll.TranslateY,
        };
    }

    Rect32 PanelRect(const State* state)
    {
        if (!state || !state->Open) return {};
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
