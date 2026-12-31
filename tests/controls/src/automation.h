#pragma once
#include "controls.h"

namespace Controls
{
    struct PermissionDialog
    {
        UI::Modal::State* Dialog = nullptr;
        u64 RequestId = 0;

        void Build(const Host::AutomationRequest& request)
        {
            if (RequestId != request.Id)
            {
                UI::Modal::Reset(Dialog);
                RequestId = request.Id;
                if (request.Id) UI::Modal::Open(Dialog);
            }
            if (!request.Id) return;

            SChar message[FileSystem::MaxPathLength + 256];
            SStr_Format(message, S("This program can read the UI, take screenshots and act on your behalf. "
                "Access ends on detach, when you stop sharing or after 10 minutes of inactivity.\n\nPID %llu\n%s"),
                (unsigned long long)request.ProcessId, request.Executable);
            const UI::Modal::Button buttons[] = { UI::Modal::Button{}.Label(S("Deny")),
                UI::Modal::Button{}.Label(S("Allow control")).Variant(UI::Button::Variant::Primary) };
            const auto result = UI::Modal::Build(UI::KeyedID(S("attach_request"), request.Id), Dialog,
                UI::Modal::Options{}.Title(S("Allow this program to control the window?")).Message(message).LightDismiss(false).Buttons(buttons, 2));
            const bool cancelled = result.Box && UI::WasFocusScopeCancelled(result.Box->ID);
            if (result.Closed || cancelled) Host::RespondToAutomationRequest(request.Id, !cancelled && result.ButtonIndex == 1);
        }
    };

    struct DriverFeedback
    {
        const SChar* Action = nullptr;
        u64 ActionUntil = 0;
        u64 PressedUntil = 0;

        static bool CanShowInput(const Host::AutomationState& driver)
        {
            using Host::AutomationActivity;
            return driver.Authorized && (driver.Activity == AutomationActivity::Idle || driver.Activity == AutomationActivity::Acting);
        }

        void OnAction(const Host::AutomationAction& action)
        {
            using Kind = Host::AutomationActionKind;
            switch (action.Kind)
            {
            case Kind::Click:
                Action = S("Click");
                if (action.Click.Count == 2) Action = S("Double click");
                if (action.Click.Count == 3) Action = S("Triple click");
                break;
            case Kind::Hover: Action = S("Hover"); break;
            case Kind::Drag: Action = S("Drag"); break;
            case Kind::Type: Action = S("Typing"); break;
            case Kind::Key: Action = S("Key press"); break;
            case Kind::Scroll:
            case Kind::ScrollIntoView: Action = S("Scroll"); break;
            case Kind::Magnify: Action = S("Zoom"); break;
            default: return;
            }
            ActionUntil = 0;
        }
    };

    inline void BuildSharingStatus(const Host::AutomationState& driver, DriverFeedback& feedback)
    {
        using Host::AutomationActivity;
        if (!DriverFeedback::CanShowInput(driver)) feedback = {};
        if (!driver.Authorized) return;
        const SChar* status = driver.Connected ? S("Connected") : S("Sharing");
        auto badge = UI::Badge::Options{}.Small();
        const u64 now = UI::GetFrameTimeUs();
        if (feedback.Action && !feedback.ActionUntil) feedback.ActionUntil = now + 600000;
        if (now < feedback.ActionUntil)
        {
            status = feedback.Action;
            badge.Accent();
            UI::RequestFrameAfter(feedback.ActionUntil - now);
        }
        else if (driver.Activity == AutomationActivity::Acting) { status = S("Driving"); badge.Accent(); }
        else if (driver.Activity == AutomationActivity::Yielding) { status = S("Your turn"); badge.Success(); }
        else if (driver.Activity == AutomationActivity::Observing) { status = S("Observing"); badge.Warning(); }

        if (UI::Button::Build(S("stop_sharing"), Label(S("Stop sharing")), UI::Button::Options{}.Small().Outline()).Activated())
            Host::RevokeAutomation();
        UI::Badge::Build(S("driver_status"), Label(status), badge);
    }

    inline void BuildDriverPointer(const Host::AutomationState& driver, DriverFeedback& feedback)
    {
        if (!driver.HasPointer || !DriverFeedback::CanShowInput(driver)) return;

        const u64 now = UI::GetFrameTimeUs();
        if (driver.PointerButtons) feedback.PressedUntil = now + 150000;
        const bool pressed = now < feedback.PressedUntil;
        if (pressed) UI::RequestFrameAfter(feedback.PressedUntil - now);

        const Physical::Point at = driver.PointerPosition;
        const auto diameter = UI::SizePixels(UI::Sp(pressed ? 20 : 14));
        const i32 radius = UI::ToPhysical((i32)diameter.Value) / 2;
        const Color accent = UI::Theme::GetColor(UI::Theme::ColorToken::Accent);
        UI::BeginFloatingLayer(UI::Layer::Debug);
        auto& pointer = UI::MakeElement(S("driver_pointer"), UI::ElementOptions{}
            .Position(UI::Position::Absolute)
            .Width(diameter).Height(diameter)
            .BorderRadius(UI::BorderRadius((u16)(diameter.Value / 2))).Border(UI::Border(2)).BorderColor(accent)
            .BackgroundColor(accent.ScaleAlpha(pressed ? 0.65f : 0.15f)));
        pointer.Layout.Inset = Physical::Inset(at.Y - radius, UI::InsetAuto, UI::InsetAuto, at.X - radius);
        UI::EndFloatingLayer();
    }
}
