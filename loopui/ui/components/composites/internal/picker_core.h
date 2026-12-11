#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/composites/overlays/overlay.h"

namespace UI::PickerCore
{
    ButtonOptions TriggerOptions(const ElementOptionsData& options, ComponentSize size, FieldStyle style, Size defaultWidth,
        ValidationState status);

    u16 FontSize(const ElementOptionsData& options);
    Color TextColor(const ElementOptionsData& options, const Element& trigger);

    void Label(SString text, u16 fontSize, Color color, const ElementOptions& options = {});
    void Placeholder(SString text, u16 fontSize);
    void TrailingIcon(IconId icon, u16 fontSize);
    bool ClearButton(u16 fontSize);

    Overlay::FlyoutParams FlyoutParams(const Element* trigger, Overlay::Anchor anchor);
    inline Overlay::FlyoutParams FlyoutParams(const ElementResult& trigger, Overlay::Anchor anchor) { return FlyoutParams(trigger.Box, anchor); }
    void BeginFlyout(const SChar* id, Overlay::FlyoutState* core, const Overlay::FlyoutParams& params, ComponentSize size, u16 padding);

    enum class Toggle : u8
    {
        None = 0,
        Opened,
        Closed,
    };

    Toggle TakeToggle(const ElementResult& trigger, Overlay::FlyoutState* core, bool disabled);
    bool TakeClear(const ElementResult& trigger, bool required, bool hasValue);

    enum class Ending : u8
    {
        None = 0,
        Commit,
        Cancel,
        Dismiss,
    };

    Ending ResolveEnding(const Overlay::FlyoutState* core, Toggle toggle, bool commit, bool cancel);

    template <typename TResult, typename TValue>
    TResult FinishResult(Element& trigger, const ElementResult& triggerResult, TValue value, bool changed, bool committed, bool open,
        ValidationState status)
    {
        trigger.DataAs<TResult>() = { value, open, status };
        TResult result = MakeResult<TResult>(triggerResult);
        result.Value = value;
        result.Changed = changed;
        result.Committed = committed;
        result.Open = open;
        return result;
    }
}
