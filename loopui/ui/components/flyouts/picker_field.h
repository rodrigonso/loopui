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

    void Label(SString text, u16 fontSize, Color color, const ElementOptions& options = {});
    void Placeholder(SString text, u16 fontSize);
    void TrailingIcon(IconId icon, u16 fontSize);

    FlyoutCore::Params FlyoutParams(const Element* trigger, FlyoutCore::Anchor anchor);
    inline FlyoutCore::Params FlyoutParams(const ElementResult& trigger, FlyoutCore::Anchor anchor) { return FlyoutParams(trigger.Box, anchor); }
    void BeginFlyout(const SChar* id, FlyoutCore::State* core, const FlyoutCore::Params& params, ComponentSize size, u16 padding);

    enum class Toggle : u8
    {
        None = 0,
        Opened,
        Closed,
    };

    Toggle TakeToggle(const ElementResult& trigger, FlyoutCore::State* core, bool disabled);
    bool TakeClear(const ElementResult& trigger, bool required, bool hasValue);

    enum class Ending : u8
    {
        None = 0,
        Commit,
        Cancel,
        Dismiss,
    };

    Ending ResolveEnding(const FlyoutCore::State* core, Toggle toggle, bool commit, bool cancel);

    template <typename TResult, typename TValue>
    TResult FinishResult(Element& trigger, const ElementResult& triggerResult, TValue value, bool changed, bool committed, bool open)
    {
        trigger.DataAs<TResult>() = { value, open };
        TResult result = MakeResult<TResult>(triggerResult);
        result.Value = value;
        result.Changed = changed;
        result.Committed = committed;
        result.Open = open;
        return result;
    }
}
