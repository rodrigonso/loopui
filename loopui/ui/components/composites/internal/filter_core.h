#pragma once
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/composites/collections/list_view.h"

namespace UI::FilterCore
{
    struct Metrics
    {
        Logical::Corners PanelCorners = {};
        u16 ExtraTop = 0;
        Size Height = {};
    };

    Metrics Measure(ComponentSize size, Logical::Corners corners);

    struct Session
    {
        u32 LastFrameBuilt = 0;
        u8 AppearanceApplied : 1 = false;
        u8 FocusRequested : 1 = false;
        u8 ReseedPending : 1 = false;
    };

    struct Params
    {
        Opt<ComponentSize> Size = {};
        const SChar* Placeholder = nullptr;
        Icons::Icon LeadingIcon = {};
        Icons::Icon LeadingButton = {};
        Metrics Bar = {};
        u8 ShowCloseButton : 1 = false;
        u8 Clearable : 1 = false;
        u8 AutoFocus : 1 = false;
        u8 SuppressKeyboardFocusRing : 1 = false;
        u8 CaptureTab : 1 = false;
        u8 ReseedOnOpen : 1 = true;
    };

    struct Navigation
    {
        Session* Source = nullptr;
        KeyboardOps Keyboard = {};
        bool Submitted = false;

        bool TakeReseed() const;
        void ApplyToList(ListView::State* list, ListView::Params& params, bool deferReseed = false) const;
    };

    struct Result
    {
        TextInput::Result Input = {};
        Navigation Nav = {};
        i8 TabDirection = 0;
    };

    Result Build(const SChar* id, TextInput::State* input, Session* session, const Params& params);
}
