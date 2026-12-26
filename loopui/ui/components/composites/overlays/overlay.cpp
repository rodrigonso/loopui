#include "loopui/pch.h"
#include "loopui/core/utils.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/components/composites/overlays/overlay_internal.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/renderer/renderer.h"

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
            cx += transform.TranslateX;
            cy += transform.TranslateY;
            return { (i32)ceilf(cx - halfW), (i32)ceilf(cy - halfH), (i32)floorf(cx + halfW), (i32)floorf(cy + halfH) };
        }

        void RenderScrim(Element* element)
        {
            const Color color = element->Style.BackgroundColor;
            if (color.A == 0) return;

            const Element* panel = GetElement(element->DataAs<ScrimResult>().PanelID);
            const bool coversCore = panel && panel->Style.Opacity >= 1.0f && panel->Style.BackgroundColor.A == 255 && !panel->Style.Backdrop;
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

        struct FlyoutFrame
        {
            Internal::Scope Build = {};
            FlyoutResult Result = {};
            Element* Backdrop = nullptr;
            Element* Sink = nullptr;
            u8 FlyoutEmitted : 1 = false;
            u8 AcceptsContent : 1 = false;
            u8 FreshOpen : 1 = false;
            u8 Dismissed : 1 = false;
            u8 Cancelled : 1 = false;
        };

        template <typename StateT, typename FrameT>
        struct FrameTable
        {
            struct Node { const StateT* Key; FrameT Data; Node* Next; };
            const Element* Root = nullptr;
            SArena* Arena = nullptr;
            u32 ArenaId = 0;
            u32 Frame = 0;
            size_t LastArenaUsed = 0;
            Node* Head = nullptr;

            void Sync()
            {
                const Element* root = GetRootElement();
                SArena* arena = GetArena();
                const u32 arenaId = arena ? arena->Id : 0;
                const u32 frame = GetCurrentFrame();
                if (Root != root || Arena != arena || ArenaId != arenaId || Frame != frame || (arena && arena->Used < LastArenaUsed))
                {
                    Root = root;
                    Arena = arena;
                    ArenaId = arenaId;
                    Frame = frame;
                    LastArenaUsed = 0;
                    Head = nullptr;
                }
            }

            FrameT* Find(const StateT* key)
            {
                if (!key) return nullptr;
                Sync();
                for (Node* n = Head; n; n = n->Next)
                    if (n->Key == key) return &n->Data;
                return nullptr;
            }

            FrameT* Reset(const StateT* key)
            {
                Sync();
                for (Node* n = Head; n; n = n->Next)
                    if (n->Key == key)
                    {
                        S_FAIL_IF(n->Data.Build.Active, S("Overlay: Begin called twice without End"));
                        n->Data = {};
                        return &n->Data;
                    }
                SArena* arena = GetArena();
                Node* n = SArena_Push<Node>(arena);
                n->Key = key;
                n->Next = Head;
                Head = n;
                LastArenaUsed = arena->Used;
                return &n->Data;
            }
        };

        thread_local FrameTable<FlyoutState, FlyoutFrame> tls_flyoutFrames;
        thread_local FrameTable<PanelState, Internal::PanelFrame> tls_panelFrames;

        void FinishClose(State* overlay)
        {
            overlay->IsOpen = false;
            overlay->PendingClose = false;
            overlay->PanelID = {};
        }

        bool StepOpenPresence(State* state, f32 enterMs, f32 durationScale)
        {
            if (Internal::AdvancePresence(state->Presence, !state->PendingClose, enterMs, durationScale)) return true;
            FinishClose(state);
            UI::RequestNextFrame(UI::FrameReason::Animation);
            return false;
        }
    }

    void Open(State* state)
    {
        if (!state || (state->IsOpen && !state->PendingClose)) return;
        const bool reopening = state->IsOpen;
        if (!reopening) Animation::Snap(&state->Presence, 0.0f);
        state->IsOpen = true;
        state->PendingClose = false;
        if (reopening) state->PanelID = {};
        UI::RequestNextFrame(UI::FrameReason::Animation);
    }

    void Close(State* state)
    {
        if (!state || !state->IsOpen || state->PendingClose) return;
        state->PendingClose = true;
        PopFocusScope(state->PanelID);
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
        PopFocusScope(state->PanelID);
        FinishClose(state);
        Animation::Snap(&state->Presence, 0.0f);
    }

    bool IsOpen(const State* state) { return state && state->IsOpen; }
    bool IsClosing(const State* state) { return state && state->IsOpen && state->PendingClose; }
    bool IsShowing(const State* state) { return state && state->IsOpen && !state->PendingClose; }

    void SetDefaultFocus(const State* state, ElementID elementID)
    {
        if (!state || !elementID.IsValid() || !state->IsOpen || state->PendingClose) return;
        if (!IsFocusScopeActive(state->PanelID)) return;
        if (GetKeyboardFocus().State != KeyboardFocusState::None) return;

        SetKeyboardFocus(elementID);
    }

    void ApplyPresence(Element* panel, f32 presence)
    {
        if (!panel) return;
        const f32 scale = Motion::EnterScale + (1.0f - Motion::EnterScale) * presence;
        panel->Style.Opacity *= presence;
        panel->VisualTransform.ScaleX = scale;
        panel->VisualTransform.ScaleY = scale;
    }

    bool StepPresence(State* state, f32* outPresence, f32 enterMs)
    {
        if (!state || !state->IsOpen)
        {
            if (outPresence) *outPresence = 0.0f;
            return false;
        }
        const bool alive = StepOpenPresence(state, enterMs, 1.0f);
        if (outPresence) *outPresence = state->Presence.Value;
        return alive;
    }

    namespace Internal
    {
        namespace
        {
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
            panel->Behavior.HideScrollbar = {};
            panel->Behavior.ScrollChaining = {};
            panel->Behavior.ArrowNav = ArrowNav::Both;
            panel->Behavior.FocusScope = true;
            panel->Behavior.MouseClickable = true;
        }

        void Scope::Push()
        {
            Previous = UI::Internal::g_Context->OverlayScope;
            UI::Internal::g_Context->OverlayScope = this;
            Active = true;
        }

        void Scope::Pop()
        {
            S_FAIL_IF(!Active || UI::Internal::g_Context->OverlayScope != this, S("Overlay: unmatched or out-of-order End"));
            UI::Internal::g_Context->OverlayScope = Previous;
            Active = false;
        }

        bool AcceptsContent(const PanelState* state)
        {
            const PanelFrame* frame = GetPanelFrame(state);
            return frame && frame->AcceptsContent();
        }

        PanelFrame* GetPanelFrame(const PanelState* state) { return tls_panelFrames.Find(state); }

        PanelFrame* BeginScrimPanel(const SChar* id, PanelState* state, const SChar* title, Opt<ComponentSize> size, bool scrim,
            bool dismissable, bool lightDismiss, f32* outPresence)
        {
            S_FAIL_IF(id == nullptr || state == nullptr);
            PanelFrame* frame = tls_panelFrames.Reset(state);
            frame->Build.Push();
            frame->Title = title ? SString_FromCStr(GetArena(), title) : SString{};
            frame->Size = EffectiveComponentSize(size);
            frame->Dismissable = dismissable;
            frame->LightDismiss = lightDismiss;

            if (!state->IsOpen) return nullptr;
            if (!state->PendingClose && state->PanelID.IsValid() && WasFocusScopeCancelled(state->PanelID)) Close(state);

            f32 presence = 0.0f;
            if (!StepPresence(state, &presence, Motion::Dialog))
            {
                frame->Closed = true;
                return nullptr;
            }

            BeginFloatingLayer(Layer::Modal);
            frame->Emitted = true;
            frame->Scrim = &MakeScrim(id, scrim, presence);
            if (outPresence) *outPresence = presence;
            return frame;
        }

        void AttachPanel(PanelState* state, PanelFrame* frame, Element* panel)
        {
            if (frame->Scrim) frame->Scrim->DataAs<ScrimResult>().PanelID = panel->ID;
            if (state->IsOpen && !state->PendingClose)
            {
                PushFocusScope(panel->ID, { .HoldsCancel = !frame->Dismissable });
                state->PanelID = panel->ID;
            }
            frame->BodyOpen = false;
            frame->FooterOpen = false;
            frame->HasFooter = false;
        }

        bool EndScrimPanel(PanelState* state, ElementResult* outBase)
        {
            PanelFrame* frame = tls_panelFrames.Find(state);
            S_FAIL_IF(!frame, S("Panel: End without Begin"));
            frame->Build.Pop();
            if (!frame->Emitted) return false;
            S_FAIL_IF(frame->FooterOpen, S("Panel: missing EndFooter"));
            if (frame->BodyOpen)
            {
                EndContainer();
                EndContainer();
                frame->BodyOpen = false;
            }
            state->HadFooter = frame->HasFooter;
            *outBase = EndContainer();
            if (ResultFromElement(frame->Scrim).Activated() && frame->Dismissable && frame->LightDismiss) Close(state);
            EndFloatingLayer();
            return true;
        }

        ElementOptions BodyViewport(const ElementOptionsData& options)
        {
            ElementOptions body = ElementOptions{}.Width(SizeFill()).Column().Overflow(options.Layout.Overflow.Or(Overflow::Auto));
            body.Behavior.HideScrollbar = options.Behavior.HideScrollbar;
            body.Behavior.ScrollChaining = options.Behavior.ScrollChaining;
            return body;
        }

        ElementOptions BodyContent(const ElementOptionsData& options, u16 gap)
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

        void BeginBody(PanelFrame* frame, const ElementOptions& viewport, const ElementOptions& content)
        {
            BeginContainer(S("__body"), viewport);
            BeginContainer(S("__content"), content);
            frame->BodyOpen = true;
        }

        Element& BeginFooter(PanelFrame* frame, const ElementOptions& options)
        {
            S_FAIL_IF(frame->HasFooter, S("Panel: only one footer is allowed"));
            if (frame->BodyOpen)
            {
                EndContainer();
                EndContainer();
                frame->BodyOpen = false;
            }
            frame->FooterOpen = true;
            frame->HasFooter = true;
            return BeginContainer(S("__footer"), options);
        }

        void EndFooter(PanelFrame* frame)
        {
            S_FAIL_IF(!frame || !frame->FooterOpen, S("Panel: EndFooter without BeginFooter"));
            EndContainer();
            frame->FooterOpen = false;
        }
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

        i32 needed = params.Height ? max(1, (i32)*params.Height) : ClampPositiveI32(measured.Height);
        if (params.MaxHeight && *params.MaxHeight > 0) needed = min(needed, (i32)*params.MaxHeight);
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

    Placement ResolvePlacement(const FlyoutParams& params, Size32 measured) { return ResolvePlacement(params, measured, GetWindowSize()); }

    Element& BeginFlyout(const SChar* id, FlyoutState* state, const FlyoutParams& params, const FlyoutOptions& options, const ElementType& type)
    {
        return Internal::BeginFlyout(id, state, params, options, type, 1.0f);
    }

    Element& Internal::BeginFlyout(const SChar* id, FlyoutState* state, const FlyoutParams& params, const FlyoutOptions& options,
        const ElementType& type, f32 durationScale)
    {
        FlyoutFrame* frame = tls_flyoutFrames.Reset(state);
        frame->Build.Push();
        frame->Result.IsOpen = state->IsOpen;
        frame->Dismissed = state->BackdropDismissed;
        state->BackdropDismissed = false;

        if (state->IsOpen && !state->PendingClose && state->PanelID.IsValid() && !IsFocusScopeActive(state->PanelID))
        {
            frame->Dismissed = true;
            frame->Cancelled = WasFocusScopeCancelled(state->PanelID);
            Close(state);
        }

        if (!state->IsOpen)
        {
            Element& sink = MakeElement(id,
                ElementOptions{}.Width(SizePixels(0)).Height(SizePixels(0)).Position(Position::Absolute).Overflow(Overflow::Hidden), type);
            BeginParent(&sink);
            frame->Sink = &sink;
            return sink;
        }

        frame->FlyoutEmitted = true;

        Layer flyoutLayer = GetCurrentFloatingLayer();
        if (flyoutLayer == Layer::Normal) flyoutLayer = Layer::Popup;
        BeginFloatingLayer(flyoutLayer);

        frame->Backdrop =
            params.Backdrop
                ? &MakeElement(id, 0, ElementOptions{}.Width(SizeFill()).Height(SizeFill()).Position(Position::Absolute).Clickable())
                : nullptr;

        Size32 measured = {};
        if (const Element* surface = GetElement(state->SurfaceID))
        {
            measured = surface->Geometry.DesiredSize;
            measured.Height += surface->Geometry.OverflowSize.Height;
        }

        Placement placement = ResolvePlacement(params, measured);

        ElementOptions flyoutOptions = options;
        flyoutOptions.Layout.Position = Position::Absolute;
        flyoutOptions.Layout.Inset = placement.PanelOffset;
        flyoutOptions.Layout.Width = placement.Width ? SizePixels(*placement.Width) : SizeFit();
        flyoutOptions.Layout.MinWidth = SizePixels(placement.MinWidth);
        flyoutOptions.Layout.MaxWidth = SizePixels(placement.MaxWidth);
        flyoutOptions.Layout.Height = placement.Height ? SizePixels(*placement.Height) : SizeFit();
        flyoutOptions.Layout.MaxHeight = SizePixels(placement.MaxHeight);
        flyoutOptions.Behavior.ArrowNav = ArrowNav::Vertical;
        flyoutOptions.Behavior.FocusScope = true;
        if (params.ScrollWhenConstrained) flyoutOptions.Layout.Overflow = options.Layout.Overflow.Or(Overflow::Auto);

        Element& flyout = BeginContainer(id, flyoutOptions, type);

        const bool freshOpen = !state->PanelID.IsValid();
        const bool alive = StepOpenPresence(state, Motion::Enter, durationScale);
        ApplyPresence(&flyout, state->Presence.Value);
        if (!alive)
        {
            state->SurfaceID = {};
            frame->Result.IsOpen = false;
            frame->Result.Closed = true;
            return flyout;
        }

        if (!state->PendingClose && freshOpen)
        {
            state->PanelID = flyout.ID;
            frame->FreshOpen = true;
            PushFocusScope(state->PanelID, params.Focus);
        }

        state->SurfaceID = flyout.ID;
        frame->AcceptsContent = true;
        return flyout;
    }

    FlyoutResult EndFlyout(FlyoutState* state)
    {
        FlyoutFrame* frame = tls_flyoutFrames.Find(state);
        S_FAIL_IF(!frame, S("Flyout: End without Begin"));
        frame->Build.Pop();

        if (frame->FlyoutEmitted)
        {
            static_cast<ElementResult&>(frame->Result) = EndContainer();
            if (ResultFromElement(frame->Backdrop).Activated() && state->IsOpen && !state->PendingClose)
            {
                state->BackdropDismissed = true;
                Close(state);
            }
            EndFloatingLayer();
        }
        else
        {
            EndParent();
            static_cast<ElementResult&>(frame->Result) = ResultFromElement(frame->Sink);
        }

        if (Element* root = frame->Result.Box; root && root->Is<FlyoutResult>())
        {
            root->DataAs<FlyoutResult>() = { state->IsOpen != 0 };
        }
        return frame->Result;
    }

    bool AcceptsContent(const FlyoutState* state)
    {
        const FlyoutFrame* frame = tls_flyoutFrames.Find(state);
        return frame && frame->Build.Active && frame->AcceptsContent;
    }
    bool IsFreshOpen(const FlyoutState* state)
    {
        const FlyoutFrame* frame = tls_flyoutFrames.Find(state);
        return frame && frame->FreshOpen;
    }
    bool WasDismissed(const FlyoutState* state)
    {
        const FlyoutFrame* frame = tls_flyoutFrames.Find(state);
        return frame && frame->Dismissed;
    }
    bool WasCancelled(const FlyoutState* state)
    {
        const FlyoutFrame* frame = tls_flyoutFrames.Find(state);
        return frame && frame->Cancelled;
    }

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
        const Element* surface = GetElement(state->SurfaceID);
        return surface ? surface->Geometry.BorderRect : Rect32{};
    }

    const SChar* SuffixedID(const SChar* id, const SChar* suffix)
    {
        const u32 length = SStr_Length(id) + SStr_Length(suffix) + 1;
        SChar* buffer = SArena_PushArrayRaw<SChar>(GetArena(), length);
        SStr_Format(buffer, length, S("%s%s"), id, suffix);
        return buffer;
    }

    ElementOptions SurfaceDefaults(Opt<ComponentSize> size)
    {
        return Chrome::Panel(EffectiveComponentSize(size)).Material().BoxShadow(Theme::Shadow(Theme::Elevation::Floating));
    }

    u16 DefaultMinWidth() { return Em(DefaultMinWidthEm); }
    u16 DefaultMaxWidth() { return Em(DefaultMaxWidthEm); }

    bool Internal::PointerOver(const Element* element)
    {
        return element && PointInRect(GetMousePositionInScrollSpace(element), element->Geometry.BorderRect);
    }
}

namespace UI::HoverIntent
{
    void Reset(State* state)
    {
        state->Origin = state->Position;
        state->Progress = 0;
        state->DeadlineUs = 0;
    }

    bool Track(State* state)
    {
        const Point32 previous = state->Position;
        state->Position = GetMousePosition();
        if (!state->DeadlineUs)
        {
            state->Origin = previous;
            return previous.X != state->Position.X || previous.Y != state->Position.Y;
        }
        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            if (evt->Kind == EventKind::PointerDown)
            {
                Reset(state);
                return true;
            }
            if (evt->Kind == EventKind::InputReset || evt->Kind == EventKind::Key || evt->Kind == EventKind::Text)
            {
                Reset(state);
                return false;
            }
        }
        return true;
    }

    bool Wait(State* state, u64 delayUs)
    {
        const u64 now = GetFrameTimeUs();
        if (!state->DeadlineUs) state->DeadlineUs = now + delayUs;
        if (now >= state->DeadlineUs) return false;
        RequestFrameAfter(state->DeadlineUs - now);
        return true;
    }

    bool ShouldDefer(State* state, Rect32 panel, Axis axis)
    {
        constexpr u64 c_maxDelayUs = 250000;
        if (panel.Left >= panel.Right || panel.Top >= panel.Bottom) return false;

        Point32 origin = state->Origin;
        Point32 point = state->Position;
        if (axis == Axis::Vertical)
        {
            origin = { origin.Y, origin.X };
            point = { point.Y, point.X };
            panel = { panel.Top, panel.Left, panel.Bottom, panel.Right };
        }
        const i32 edge = clamp(origin.X, panel.Left, panel.Right);
        if (edge == origin.X) return false;
        const f64 dx = (f64)point.X - origin.X;
        const f64 t = dx / ((f64)edge - origin.X);
        const f64 progress = edge > origin.X ? dx : -dx;
        const f64 tolerance = Sp(2);
        if (t <= 0.0 || t > 1.0 || progress + tolerance < state->Progress) return false;

        const f64 top = origin.Y + t * ((f64)panel.Top - origin.Y);
        const f64 bottom = origin.Y + t * ((f64)panel.Bottom - origin.Y);
        if (point.Y < top - tolerance || point.Y > bottom + tolerance) return false;

        if (progress > state->Progress) state->Progress = progress;
        return Wait(state, c_maxDelayUs);
    }
}
