#pragma once
#include "loopui/ui/ui.h"

// The open/close lifecycle Modal and Sheet share. An open overlay holds the keyboard through a nav
// root on its panel, from the first frame the panel shows until it starts to close, and is done
// once its close animation finishes.
namespace UI::OverlayInternal
{
    struct Lifecycle
    {
        u8 IsOpen : 1 = false;
        u8 PendingClose : 1 = false;
        u8 NavFocusSettled : 1 = false;
        ElementID PanelID = 0;
    };

    // Opens the overlay, or brings back one caught mid-close; returns whether it was brought back.
    // Either way the panel takes the keyboard on the next frame it shows.
    bool Open(Lifecycle* overlay);

    // Starts the close and gives the keyboard back. Repeated calls are a no-op.
    void Close(Lifecycle* overlay);

    // Enters the panel's nav root on the first frame it shows; later frames are a no-op.
    void TakeKeyboard(Lifecycle* overlay, ElementID panelID);

    // Whether the panel has lost the keyboard: Escape unwound the nav chain, or focus was taken
    // elsewhere. It counts only once the panel has held focus, so a fresh open whose chain is
    // still settling does not.
    bool LostKeyboard(Lifecycle* overlay);

    // Called once the close animation has finished.
    void FinishClose(Lifecycle* overlay);

    // Focuses `elementID` while the overlay is open, unless something in its panel already has
    // focus.
    void SetDefaultFocus(const Lifecycle* overlay, ElementID elementID);
}
