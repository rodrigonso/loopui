#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/flyouts/flyout_core.h"

// The field the date, time and colour pickers share: a button in a field's frame that opens a
// flyout beside it. Internal to those pickers.
namespace UI::PickerField
{
    // The caller's options over the field frame, defaultWidth wide unless the caller set a width.
    // The frame paints the field; the Ghost button under it only makes it interactive.
    ButtonOptions TriggerOptions(const ElementOptions& options, ComponentSize size, FieldStyle style, Size defaultWidth);

    // The size and colour of the field's text, unless the caller set them.
    u16 FontSize(const ElementOptions& options);
    Color TextColor(const ElementOptions& options, const Element& trigger);

    // The field's text, taking the room the icon leaves.
    void Label(SString text, u16 fontSize, Color color);
    // The glyph that ends the field.
    void TrailingIcon(IconId icon, u16 fontSize);

    // The flyout's placement: beside the field, a small gap away and clear of the window's edges.
    FlyoutCore::Params FlyoutParams(const ElementResult& trigger, FlyoutCore::Anchor anchor);
    // Begins the flyout "<id>_flyout", padded by a Theme::Spacing step. End it with
    // FlyoutCore::EndBuild.
    void BeginFlyout(const SChar* id, FlyoutCore::State* core, const FlyoutCore::Params& params, ComponentSize size, u16 padding);

    // Captures the field's data and widens its button's result into the picker's.
    template <typename TResult, typename TValue>
    TResult FinishResult(Element& trigger, const ElementResult& triggerResult, TValue value, bool changed, bool open)
    {
        trigger.DataAs<TResult>() = { value, open };
        TResult result = MakeResult<TResult>(triggerResult);
        result.Value = value;
        result.Changed = changed;
        result.Open = open;
        return result;
    }
}
