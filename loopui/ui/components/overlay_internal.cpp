#include "loopui/pch.h"
#include "loopui/ui/components/overlay_internal.h"
#include "loopui/runtime/runtime.h"

namespace UI::OverlayInternal
{
    bool Open(Lifecycle* overlay)
    {
        if (overlay->IsOpen && !overlay->PendingClose) return false;
        const bool reopening = overlay->IsOpen;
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

    void TakeKeyboard(Lifecycle* overlay, ElementID panelID)
    {
        if (!overlay->IsOpen || overlay->PendingClose || overlay->PanelID != 0) return;
        EnterKeyboardNavRoot(panelID);
        overlay->PanelID = panelID;
    }

    bool LostKeyboard(Lifecycle* overlay)
    {
        if (!overlay->IsOpen || overlay->PendingClose || overlay->PanelID == 0) return false;
        if (overlay->NavFocusSettled) return !IsKeyboardNavRootActive(overlay->PanelID);
        if (IsKeyboardNavRootActive(overlay->PanelID)) overlay->NavFocusSettled = true;
        return false;
    }

    void FinishClose(Lifecycle* overlay)
    {
        overlay->IsOpen = false;
        overlay->PendingClose = false;
        overlay->NavFocusSettled = false;
        overlay->PanelID = 0;
    }

    void SetDefaultFocus(const Lifecycle* overlay, ElementID elementID)
    {
        if (!elementID.IsValid() || !overlay->IsOpen || overlay->PendingClose) return;

        Element* panel = GetElement(overlay->PanelID);
        if (!panel) return;
        if (panel->State.KeyboardFocusTargetState != KeyboardFocusState::None) return;

        SetKeyboardFocus(elementID, KeyboardFocusState::Hot);
    }
}
