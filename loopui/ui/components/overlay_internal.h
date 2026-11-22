#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/animations.h"

namespace UI::OverlayInternal
{
    struct Lifecycle
    {
        u8 IsOpen : 1 = false;
        u8 PendingClose : 1 = false;
        u8 NavFocusSettled : 1 = false;
        ElementID PanelID = 0;
        AnimFloat Presence = {};
    };

    bool Open(Lifecycle* overlay);
    void Close(Lifecycle* overlay);
    void Reset(Lifecycle* overlay);
    bool IsClosing(const Lifecycle* overlay);
    void FinishClose(Lifecycle* overlay);

    bool TickPresence(Lifecycle* overlay, f32 enterMs, f32* presence);

    void TakeKeyboard(Lifecycle* overlay, ElementID panelID);
    bool TrackKeyboard(Lifecycle* overlay);
    void SetDefaultFocus(const Lifecycle* overlay, ElementID elementID);

    void ApplyPanelBehavior(ElementOptions* panel);
    void HoldCancel(Element* panel, bool dismissable);
    Element& MakeScrim(const SChar* id, bool scrim, f32 presence);
    void LinkScrim(Element* scrim, const Element& panel);

    struct Parts
    {
        Element* Body = nullptr;
        u8 BodyOpen : 1 = false;
        u8 FooterOpen : 1 = false;
        u8 HadFooter : 1 = false;
        u8 HasFooter : 1 = false;
    };

    void BeginParts(Parts* parts);
    void BeginBody(Parts* parts, const ElementOptions& viewport, const ElementOptions& content);
    ElementOptions BodyContent(const ElementOptions& options, u16 gap);
    bool BeginFooter(Parts* parts, const ElementOptions& options);
    void EndFooter(Parts* parts);
    void EndParts(Parts* parts);
}
