#include "loopui/pch.h"
#include "loopui/ui/components/flyouts/date_picker.h"
#include "loopui/ui/components/flyouts/picker_field.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/component.h"

namespace UI::DatePicker
{
    namespace
    {
        // Wide enough for "September 30, 2024" at the body size, with the icon.
        constexpr f32 c_defaultWidthEm = 12.0f;
    } // namespace

    struct State
    {
        FlyoutCore::State* Core = nullptr;
        Calendar::State* Calendar = nullptr;
    };

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::Value date = Json::MakeNull();
        if (IsValid(data.Value))
        {
            SChar buffer[16];
            FormatDateIso(data.Value, buffer, 16);
            date = Json::MakeString(arena, buffer);
        }
        Json::ObjectSet(arena, &value, S("value"), date);
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        return value;
    }

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->Core = FlyoutCore::MakeState(arena);
        state->Calendar = Calendar::MakeState(arena);
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        FlyoutCore::ReleaseState(state->Core);
        Calendar::ReleaseState(state->Calendar);
    }

    bool IsOpen(const State* state) { return state && FlyoutCore::IsOpen(state->Core); }

    void Open(State* state)
    {
        if (!state || IsOpen(state)) return;
        FlyoutCore::Open(state->Core);
        Calendar::RequestFocus(state->Calendar);
    }

    void Close(State* state)
    {
        if (!state) return;
        FlyoutCore::Close(state->Core);
    }

    namespace
    {
        Result BuildImpl(const SChar* id, State* state, Date value, const Options& options)
        {
            S_FAIL_IF(!id || !id[0]);
            S_FAIL_IF(!state);

            const ComponentSize size = EffectiveComponentSize(options._Size);
            const bool disabled = options.Behavior.Disabled.Or(false);
            if (disabled) Close(state);

            Date chosen = IsValid(value) ? value : Date{};
            bool changed = false;

            const ButtonOptions buttonOptions = PickerField::TriggerOptions(options, size, options._Style, SizePixels(Em(c_defaultWidthEm)));
            Element& trigger = BeginButton<Result>(id, buttonOptions);
            {
                const u16 fontSize = PickerField::FontSize(buttonOptions);
                if (IsValid(chosen))
                {
                    SChar formatted[48];
                    if (options._Format == Format::Long) FormatDateLong(chosen, formatted, 48);
                    else FormatDateIso(chosen, formatted, 48);
                    PickerField::Label(SString_FromCStr(GetArena(), formatted), fontSize, PickerField::TextColor(buttonOptions, trigger));
                }
                else
                {
                    PickerField::Label(CopyFrameString(options._Placeholder), fontSize, Theme::GetColor(Theme::ColorToken::TextMuted));
                }
                PickerField::TrailingIcon(IconId::Calendar, fontSize);
            }
            const ElementResult triggerResult = EndButton();

            if (triggerResult.Activated() && !disabled)
            {
                if (IsOpen(state))
                {
                    Close(state);
                }
                else
                {
                    Open(state);
                    Date start = IsValid(chosen) ? chosen : Today();
                    if (IsValid(options._Min) && Compare(start, options._Min) < 0) start = options._Min;
                    if (IsValid(options._Max) && Compare(start, options._Max) > 0) start = options._Max;
                    Calendar::SetCursor(state->Calendar, start);
                }
            }

            // The calendar sets the width, so the panel fits it rather than the field.
            PickerField::BeginFlyout(id, state->Core, PickerField::FlyoutParams(triggerResult, options._Anchor), size, Theme::Spacing::M);
            if (FlyoutCore::AcceptsContent(state->Core))
            {
                const Calendar::Result calendar = Calendar::Build(FlyoutCore::SuffixedID(id, S("_calendar")), state->Calendar, chosen,
                    Calendar::Options{}.Min(options._Min).Max(options._Max).FirstDayOfWeek(options._FirstDayOfWeek).Size(size));
                if (calendar.Changed)
                {
                    chosen = calendar.Selected;
                    changed = true;
                    Close(state);
                }
                else if (calendar.Cancelled)
                {
                    Close(state);
                }
            }
            FlyoutCore::EndBuild(state->Core);

            return PickerField::FinishResult<Result>(trigger, triggerResult, chosen, changed, IsOpen(state));
        }
    } // namespace

    Result Build(const SChar* id, State* state, Date* value, const Options& options)
    {
        Result result = BuildImpl(id, state, value ? *value : Date{}, options);
        if (value && result.Changed) *value = result.Value;
        return result;
    }

    Result Build(const SChar* id, State* state, Date value, const Options& options) { return BuildImpl(id, state, value, options); }
}
