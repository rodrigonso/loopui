#pragma once
#include "loopui/ui/components/composites/overlays/overlay.h"

namespace UI::Overlay::Internal
{
    struct PanelFrame
    {
        Element* Scrim = nullptr;
        SString Title = {};
        ComponentSize Size = ComponentSize::Medium;
        Edges Inset = {};
        u16 Gap = 0;
        u8 Side = 0;
        u8 Emitted : 1 = false;
        u8 Closed : 1 = false;
        u8 Dismissable : 1 = false;
        u8 LightDismiss : 1 = false;
        u8 BodyOpen : 1 = false;
        u8 FooterOpen : 1 = false;
        u8 HasFooter : 1 = false;
    };

    void ApplyPanelShell(ElementOptions* panel);
    void BeginBody(PanelFrame* frame, const ElementOptions& viewport, const ElementOptions& content);
    ElementOptions BodyContent(const ElementOptionsData& options, u16 gap);
    bool BeginFooter(PanelFrame* frame, const ElementOptions& options);
    void EndFooter(PanelFrame* frame);

    PanelFrame* GetPanelFrame(const PanelState* state);
    PanelFrame* BeginScrimPanel(const SChar* id, PanelState* state, const SChar* title, Opt<ComponentSize> size, bool scrim,
        bool dismissable, bool lightDismiss, f32* outPresence);
    void AttachPanel(PanelState* state, PanelFrame* frame, Element* panel);
    bool EndScrimPanel(PanelState* state, ElementResult* outBase);
}
