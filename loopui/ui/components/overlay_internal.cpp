#include "loopui/pch.h"
#include "loopui/ui/components/overlay_internal.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/container.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/runtime/runtime.h"

namespace UI::OverlayInternal
{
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

        void Retake(Lifecycle* overlay)
        {
            Element* panel = GetElement(overlay->PanelID);
            if (!panel) return;
            const bool suspended = panel->State.ParentKeyboardFocusSuspended;
            const ElementID target = panel->State.SuspendedKeyboardFocusTargetID;
            const KeyboardFocusState targetState = panel->State.SuspendedKeyboardFocusTargetState;
            EnterKeyboardNavRoot(overlay->PanelID);
            if (!suspended) return;
            panel->State.ParentKeyboardFocusSuspended = true;
            panel->State.SuspendedKeyboardFocusTargetID = target;
            panel->State.SuspendedKeyboardFocusTargetState = targetState;
        }
    }

    bool Open(Lifecycle* overlay)
    {
        if (overlay->IsOpen && !overlay->PendingClose) return false;
        const bool reopening = overlay->IsOpen;
        if (!reopening) Snap(&overlay->Presence, 0.0f);
        overlay->IsOpen = true;
        overlay->PendingClose = false;
        overlay->NavFocusSettled = false;
        if (reopening) overlay->PanelID = 0;
        Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
        return reopening;
    }

    void Close(Lifecycle* overlay)
    {
        if (!overlay->IsOpen || overlay->PendingClose) return;
        overlay->PendingClose = true;
        ExitKeyboardNavRoot(overlay->PanelID);
        Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
    }

    void Reset(Lifecycle* overlay)
    {
        ExitKeyboardNavRoot(overlay->PanelID);
        overlay->IsOpen = false;
        overlay->PendingClose = false;
        overlay->NavFocusSettled = false;
        overlay->PanelID = 0;
        Snap(&overlay->Presence, 0.0f);
    }

    bool IsClosing(const Lifecycle* overlay) { return overlay->IsOpen && overlay->PendingClose; }

    void FinishClose(Lifecycle* overlay)
    {
        overlay->IsOpen = false;
        overlay->PendingClose = false;
        overlay->NavFocusSettled = false;
        overlay->PanelID = 0;
    }

    bool TickPresence(Lifecycle* overlay, f32 enterMs, f32* presence)
    {
        const bool closing = overlay->PendingClose;
        *presence = Animate(&overlay->Presence, closing ? 0.0f : 1.0f, closing ? Motion::Exit : enterMs, Easing::EaseOut);
        if (!closing || !overlay->Presence.Finished) return false;
        FinishClose(overlay);
        Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
        return true;
    }

    void TakeKeyboard(Lifecycle* overlay, ElementID panelID)
    {
        if (!overlay->IsOpen || overlay->PendingClose || overlay->PanelID != 0) return;
        EnterKeyboardNavRoot(panelID);
        overlay->PanelID = panelID;
    }

    bool TrackKeyboard(Lifecycle* overlay)
    {
        if (!overlay->IsOpen || overlay->PendingClose || overlay->PanelID == 0) return false;
        if (WasKeyboardNavRootCancelled(overlay->PanelID)) return true;
        if (IsKeyboardNavRootActive(overlay->PanelID))
        {
            overlay->NavFocusSettled = true;
            return false;
        }
        const KeyboardFocusInfo focus = GetKeyboardFocus();
        if (overlay->NavFocusSettled && (!focus.TargetID.IsValid() || focus.State == KeyboardFocusState::None)) Retake(overlay);
        return false;
    }

    void SetDefaultFocus(const Lifecycle* overlay, ElementID elementID)
    {
        if (!elementID.IsValid() || !overlay->IsOpen || overlay->PendingClose) return;

        Element* panel = GetElement(overlay->PanelID);
        if (!panel) return;
        if (panel->State.KeyboardFocusTargetState != KeyboardFocusState::None) return;

        SetKeyboardFocus(elementID, KeyboardFocusState::Hot);
    }

    void ApplyPanelBehavior(ElementOptions* panel)
    {
        panel->Behavior.KeyboardNavRootX = true;
        panel->Behavior.KeyboardNavRootY = true;
        panel->Behavior.MouseClickable = true;
    }

    void HoldCancel(Element* panel, bool dismissable) { panel->Behavior.KeyboardNavRootHoldsCancel = !dismissable; }

    Element& MakeScrim(const SChar* id, bool scrim, f32 presence)
    {
        ElementOptions options = ElementOptions{}.Width(SizeFill()).Height(SizeFill()).Position(Position::Absolute).Clickable().RenderBackground(RenderScrim);
        if (scrim) options.BackgroundColor(Theme::GetColor(Theme::ColorToken::Scrim));
        Element& element = MakeElement<ScrimResult>(KeyedID(id, 0), options);
        element.Style.Opacity *= presence;
        return element;
    }

    void LinkScrim(Element* scrim, const Element& panel)
    {
        if (scrim) scrim->DataAs<ScrimResult>().PanelID = panel.ID;
    }

    void BeginParts(Parts* parts)
    {
        parts->Body = nullptr;
        parts->BodyOpen = false;
        parts->FooterOpen = false;
        parts->HadFooter = parts->HasFooter;
        parts->HasFooter = false;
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

    void BeginBody(Parts* parts, const ElementOptions& viewport, const ElementOptions& content)
    {
        parts->Body = &BeginContainer(S("__body"), viewport);
        BeginContainer(S("__content"), content);
        parts->BodyOpen = true;
    }

    bool BeginFooter(Parts* parts, const ElementOptions& options)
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

    void EndFooter(Parts* parts)
    {
        if (!parts->FooterOpen) return;
        EndContainer();
        parts->FooterOpen = false;
    }

    void EndParts(Parts* parts)
    {
        EndFooter(parts);
        if (!parts->BodyOpen) return;
        EndContainer();
        EndContainer();
        parts->BodyOpen = false;
    }
}
