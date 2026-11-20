#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/flyouts/flyout_core.h"

namespace UI::PickerField
{
    ButtonOptions TriggerOptions(const ElementOptions& options, ComponentSize size, FieldStyle style, Size defaultWidth);

    u16 FontSize(const ElementOptions& options);
    Color TextColor(const ElementOptions& options, const Element& trigger);

    void Label(SString text, u16 fontSize, Color color);
    void TrailingIcon(IconId icon, u16 fontSize);

    FlyoutCore::Params FlyoutParams(const ElementResult& trigger, FlyoutCore::Anchor anchor);
    void BeginFlyout(const SChar* id, FlyoutCore::State* core, const FlyoutCore::Params& params, ComponentSize size, u16 padding);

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
