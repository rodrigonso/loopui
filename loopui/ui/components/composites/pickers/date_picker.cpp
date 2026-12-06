#include "loopui/pch.h"
#include "loopui/ui/components/composites/pickers/date_picker.h"
#include "loopui/ui/components/composites/pickers/picker_field.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/internal/component.h"

namespace UI::DatePicker
{
    namespace
    {
        constexpr f32 c_defaultWidthEm = 12.0f;
    }

    struct State
    {
        Overlay::FlyoutState Core = {};
        Calendar::State* Calendar = nullptr;
    };

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::Value date = Json::MakeNull();
        if (Calendar::IsValid(data.Value))
        {
            SChar buffer[16];
            Calendar::FormatDateIso(data.Value, buffer, 16);
            date = Json::MakeString(arena, buffer);
        }
        Json::ObjectSet(arena, &value, S("value"), date);
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        return value;
    }

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->Calendar = Calendar::MakeState(arena);
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        Overlay::Reset(&state->Core);
        Calendar::ReleaseState(state->Calendar);
    }

    bool IsOpen(const State* state) { return state && Overlay::IsOpen(&state->Core); }

    void Open(State* state)
    {
        if (!state || Overlay::IsShowing(&state->Core)) return;
        Overlay::Open(&state->Core);
        Calendar::RequestFocus(state->Calendar);
    }

    void Close(State* state)
    {
        if (!state) return;
        Overlay::Close(&state->Core);
    }

    namespace
    {
        Result BuildImpl(const SChar* id, State* state, Calendar::Date value, const Options& options)
        {
            S_FAIL_IF(!id || !id[0]);
            S_FAIL_IF(!state);

            const ComponentSize size = EffectiveComponentSize(options._Size);
            const bool disabled = options.Behavior.Disabled.Or(false);

            Calendar::Date chosen = Calendar::IsValid(value) ? value : Calendar::Date{};
            bool changed = false;
            bool committed = false;

            const ButtonOptions buttonOptions = PickerField::TriggerOptions(options, size, options._Style, SizePixels(Em(c_defaultWidthEm)));
            Element& trigger = BeginButton<Result>(id, buttonOptions);
            {
                const u16 fontSize = PickerField::FontSize(buttonOptions);
                if (Calendar::IsValid(chosen))
                {
                    SChar formatted[48];
                    if (options._Format == Format::Long) Calendar::FormatDateLong(chosen, formatted, 48);
                    else Calendar::FormatDateIso(chosen, formatted, 48);
                    PickerField::Label(SString_FromCStr(GetArena(), formatted), fontSize, PickerField::TextColor(buttonOptions, trigger));
                }
                else
                {
                    PickerField::Placeholder(options._Placeholder, fontSize);
                }
                PickerField::TrailingIcon(IconId::Calendar, fontSize);
            }
            const ElementResult triggerResult = EndButton();

            const PickerField::Toggle toggle = PickerField::TakeToggle(triggerResult, &state->Core, disabled);
            if (toggle == PickerField::Toggle::Opened)
            {
                Open(state);
                Calendar::Date start = Calendar::IsValid(chosen) ? chosen : Calendar::Today();
                if (Calendar::IsValid(options._Min) && Calendar::Compare(start, options._Min) < 0) start = options._Min;
                if (Calendar::IsValid(options._Max) && Calendar::Compare(start, options._Max) > 0) start = options._Max;
                Calendar::SetCursor(state->Calendar, start);
            }
            if (PickerField::TakeClear(triggerResult, options._Required, Calendar::IsValid(chosen)))
            {
                chosen = {};
                changed = committed = true;
            }

            PickerField::BeginFlyout(id, &state->Core, PickerField::FlyoutParams(triggerResult, options._Anchor), size, Theme::Spacing::M);
            bool pick = false;
            bool cancel = false;
            if (Overlay::AcceptsContent(&state->Core))
            {
                const Calendar::Result calendar = Calendar::Build(Overlay::SuffixedID(id, S("_calendar")), state->Calendar, chosen,
                    Calendar::Options{}.Min(options._Min).Max(options._Max).FirstDayOfWeek(options._FirstDayOfWeek).Size(size));
                if (calendar.Changed)
                {
                    chosen = calendar.Selected;
                    changed = pick = true;
                }
                cancel = calendar.Cancelled;
            }
            const PickerField::Ending ending = PickerField::ResolveEnding(&state->Core, toggle, pick, cancel);
            if (ending == PickerField::Ending::Commit) committed = true;
            if (ending != PickerField::Ending::None) Close(state);
            Overlay::EndFlyout(&state->Core);

            return PickerField::FinishResult<Result>(trigger, triggerResult, chosen, changed, committed, IsOpen(state));
        }
    }

    Result Build(const SChar* id, State* state, Calendar::Date* value, const Options& options)
    {
        Result result = BuildImpl(id, state, value ? *value : Calendar::Date{}, options);
        if (value && result.Changed) *value = result.Value;
        return result;
    }

    Result Build(const SChar* id, State* state, Calendar::Date value, const Options& options) { return BuildImpl(id, state, value, options); }
}
