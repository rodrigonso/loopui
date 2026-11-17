#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"

namespace UI
{
    // A compact, interactive pill: a tag, a filter, a choice. A Badge only labels; a chip is a tab
    // stop that activates, can be selected like a filter, and can carry its own remove button.
    // It shares the badge's shape, type scale and quiet fill so the two read as one family.
    struct ChipOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(ChipOptions)
        S_UI_PLACE_BUILDERS(ChipOptions)
        S_UI_SURFACE_BUILDERS(ChipOptions)
        S_UI_TEXT_BUILDERS(ChipOptions)
        S_UI_INTERACTION_BUILDERS(ChipOptions)
        S_UI_SIZE_BUILDERS(ChipOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        Icons::Icon _Icon = {};
        u8 _Removable : 1 = false;
        u8 _Selectable : 1 = false;

        ChipOptions& Icon(Icons::Icon i)
        {
            _Icon = i;
            return *this;
        }
        // A trailing remove button (id "__remove"); Backspace or Delete on the focused chip too.
        ChipOptions& Removable(bool v = true)
        {
            _Removable = v;
            return *this;
        }
        // A filter chip: activating it toggles the selection, which the caller owns and passes
        // back in. Selected chips take the accent tint. Selected(v) makes a filter chip as well.
        ChipOptions& Selectable(bool selected)
        {
            _Selectable = true;
            Behavior.Selected = selected;
            return *this;
        }
    };

    struct ChipResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("chip");
        struct Data
        {
            SString Label = {};
            Icons::Icon Icon = {};
            bool Selectable = false;
            bool Selected = false;
            bool Removable = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Removed : 1 = false;  // the remove button, or Backspace/Delete while the chip has focus
        u8 Toggled : 1 = false;  // a selectable chip was activated, so its selection flips
        u8 Selected : 1 = false; // a selectable chip's selection after this frame's activation
    };

    ChipResult Chip(const SChar* id, SString label, const ChipOptions& options = {});

    // How tall a chip of this size comes out, for a host that seats chips in a row of its own.
    u16 ChipHeight(ComponentSize size);
}
