#pragma once
#include "loopui/ui/components/composites/overlays/overlay.h"

namespace UI::Overlay::Internal
{
    struct Placement
    {
        Inset PanelOffset = {};
        Opt<u16> Width = {};
        u16 MinWidth = 1;
        u16 MaxWidth = 1;
        Opt<u16> Height = {};
        u16 MaxHeight = 1;
        Overlay::Anchor Side = Overlay::Anchor::Bottom;
    };

    Placement ResolvePlacement(const FlyoutParams& params, Size32 measured, Size32 window);

    void ApplyPanelShell(ElementOptions* panel);
    void BeginBody(PanelState::PartsState* parts, const ElementOptions& viewport, const ElementOptions& content);
    ElementOptions BodyContent(const ElementOptions& options, u16 gap);
    bool BeginFooter(PanelState::PartsState* parts, const ElementOptions& options);
    void EndFooter(PanelState::PartsState* parts);

    bool BeginScrimPanel(const SChar* id, PanelState* state, const SChar* title, Opt<ComponentSize> size, bool scrim,
        bool dismissable, bool lightDismiss, f32* outPresence);
    void AttachPanel(PanelState* state, Element* panel);
    bool EndScrimPanel(PanelState* state, ElementResult* outBase);
}
