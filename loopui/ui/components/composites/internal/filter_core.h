#pragma once
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/composites/collections/list_view.h"

namespace UI::FilterCore
{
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
        BorderRadius Radius = {};
        u8 ShowCloseButton : 1 = false;
        u8 Clearable : 1 = false;
        u8 AutoFocus : 1 = false;
        u8 SuppressKeyboardFocusRing : 1 = false;
        u8 CaptureTab : 1 = false;
    };

    struct Result
    {
        TextInput::Result Input = {};
        Input::NavigateInfo Navigate = {};
        i8 TabDirection = 0;
    };

    Result Build(const SChar* id, TextInput::State* input, Session* session, const Params& params);
    bool ApplyPendingCursorReseed(Session* session, ListView::State* list, const ListView::Model& rows, bool defer);
}
