#pragma once
#include "loopui/ui/components/composites/collections/filterable_list_view.h"

namespace UI::FilterableListView::Internal
{
    struct FilterSession
    {
        u32 LastFrameBuilt = 0;
        u8 AppearanceApplied : 1 = false;
        u8 FocusRequested : 1 = false;
        u8 ReseedPending : 1 = false;
    };

    struct FilterBarParams
    {
        Opt<ComponentSize> Size = {};
        const SChar* Placeholder = nullptr;
        Icons::Icon LeadingIcon = {};
        Icons::Icon LeadingButton = {};
        BorderRadius Radius = {};
        u8 ShowCloseButton : 1 = false;
        u8 AutoFocus : 1 = false;
        u8 SuppressKeyboardFocusRing : 1 = false;
        u8 CaptureTab : 1 = false;
    };

    struct FilterBarResult
    {
        TextInput::Result Input = {};
        Input::NavigateInfo Navigate = {};
    };

    FilterBarResult BuildFilterBar(const SChar* id, TextInput::State* input, FilterSession* session, const FilterBarParams& params);
    bool ApplyPendingCursorReseed(FilterSession* session, ListView::State* list, const ListView::Model& rows, bool defer);
}
