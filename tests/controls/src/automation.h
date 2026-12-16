#pragma once
#include "controls.h"

namespace Controls
{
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

        // Keep a one-frame press visible without prolonging the actual gesture.
        const u64 now = UI::GetFrameTimeUs();
        if (driver.PointerButtons) feedback.PressedUntil = now + 150000;
        const bool pressed = now < feedback.PressedUntil;
        if (pressed) UI::RequestFrameAfter(feedback.PressedUntil - now);

        const Point32 at = driver.PointerPosition;
        const u16 radius = UI::Sp(pressed ? 10 : 7);
        const Color accent = UI::Theme::GetColor(UI::Theme::ColorToken::Accent);
        UI::BeginFloatingLayer(UI::Layer::Debug);
        UI::MakeElement(S("driver_pointer"), UI::ElementOptions{}
            .Position(UI::Position::Absolute)
            .Inset(UI::Inset(at.Y - radius, UI::InsetAuto, UI::InsetAuto, at.X - radius))
            .Width(UI::SizePixels(2 * radius)).Height(UI::SizePixels(2 * radius))
            .BorderRadius(UI::BorderRadius(radius)).Border(UI::Border(2)).BorderColor(accent)
            .BackgroundColor(accent.ScaleAlpha(pressed ? 0.65f : 0.15f)));
        UI::EndFloatingLayer();
    }
}
