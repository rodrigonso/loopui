#pragma once
#include "loopui/ui/ui.h"

namespace UI::OverlayInternal
{
    struct Lifecycle
    {
        u8 IsOpen : 1 = false;
        u8 PendingClose : 1 = false;
        u8 NavFocusSettled : 1 = false;
        ElementID PanelID = 0;
    };

    bool Open(Lifecycle* overlay);

    void Close(Lifecycle* overlay);

    void TakeKeyboard(Lifecycle* overlay, ElementID panelID);

    bool LostKeyboard(Lifecycle* overlay);

    void FinishClose(Lifecycle* overlay);

    void SetDefaultFocus(const Lifecycle* overlay, ElementID elementID);
}
