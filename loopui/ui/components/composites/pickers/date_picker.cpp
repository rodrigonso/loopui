#include "loopui/pch.h"
#include "loopui/ui/components/composites/pickers/date_picker.h"
#include "loopui/ui/components/composites/internal/picker_core.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"

namespace UI::DatePicker
{
    namespace
    {
        constexpr f32 c_defaultWidthEm = 12.0f;
        constexpr f32 c_defaultRangeWidthEm = 18.0f;

        Json::Value CaptureIsoDate(SArena* arena, Calendar::Date date)
        {
            if (!Calendar::IsValid(date)) return Json::MakeNull();
            SChar buffer[16];
            Calendar::FormatDateIso(date, buffer, 16);
            return Json::MakeString(arena, buffer);
        }

        void FormatSingleDate(Calendar::Date date, Format format, SChar* buffer, u32 capacity)
        {
            if (format == Format::Long) Calendar::FormatDateLong(date, buffer, capacity);
            else Calendar::FormatDateIso(date, buffer, capacity);
        }
    }

    struct State
    {
        Overlay::FlyoutState Core = {};
        Calendar::State* Calendar = nullptr;
        Calendar::DateRange Original = {};
        u8 NeedsSeed : 1 = false;
        u8 CanRevert : 1 = false;
    };

    namespace
    {
        void SeedCalendarCursor(State* state, Calendar::Date anchor, const Options& options)
        {
            Calendar::Date start = Calendar::IsValid(anchor) ? anchor : Calendar::Today();
            if (Calendar::IsValid(options._Min) && Calendar::Compare(start, options._Min) < 0) start = options._Min;
            if (Calendar::IsValid(options._Max) && Calendar::Compare(start, options._Max) > 0) start = options._Max;
            Calendar::SetCursor(state->Calendar, start);
        }

        bool IsHalfPicked(Calendar::DateRange range) { return Calendar::IsValid(range.Start) && !Calendar::IsValid(range.End); }

        void SeedOriginal(State*, Calendar::Date) {}
        void SeedOriginal(State* state, Calendar::DateRange value)
        {
            if (!IsOpen(state) || !state->NeedsSeed) return;
            if (!state->CanRevert || !IsHalfPicked(value)) state->Original = value;
            state->NeedsSeed = false;
            state->CanRevert = true;
        }

        bool RevertHalfPicked(State*, Calendar::Date*) { return false; }
        bool RevertHalfPicked(State* state, Calendar::DateRange* chosen)
        {
            if (!state->CanRevert || Overlay::IsShowing(&state->Core)) return false;
            state->CanRevert = false;
            if (!IsHalfPicked(*chosen)) return false;
            *chosen = state->Original;
            return true;
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("value"), CaptureIsoDate(arena, data.Value));
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        return value;
    }

    Json::Value RangeResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("start"), CaptureIsoDate(arena, data.Value.Start));
        Json::ObjectSet(arena, &value, S("end"), CaptureIsoDate(arena, data.Value.End));
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        return value;
    }

    namespace
    {
        void DestroyState(State* state)
        {
            Overlay::Reset(&state->Core);
            Calendar::ReleaseState(state->Calendar);
        }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::DatePicker::State");
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->Calendar = Calendar::MakeState();
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    bool IsOpen(const State* state) { return state && Overlay::IsOpen(&state->Core); }

    void Open(State* state)
    {
        if (!state || Overlay::IsShowing(&state->Core)) return;
        Overlay::Open(&state->Core);
        state->NeedsSeed = true;
        Calendar::RequestFocus(state->Calendar);
    }

    void Close(State* state)
    {
        if (!state) return;
        Overlay::Close(&state->Core);
    }

    namespace
    {
        template <typename TResult, typename TValue, typename FormatFn, typename FlyoutFn>
        TResult BuildPicker(const SChar* id, State* state, TValue value, Calendar::Date anchor, bool hasValue, f32 defaultWidthEm,
            const Options& options, FormatFn formatTrigger, FlyoutFn buildCalendar)
        {
            S_FAIL_IF(!id || !id[0]);
            S_FAIL_IF(!state);

            const ComponentSize size = EffectiveComponentSize(options._Size);
            TValue chosen = value;
            bool changed = false;
            bool committed = false;

            const Button::Options buttonOptions =
                PickerCore::TriggerOptions(options, size, options._Style, SizePixels(Em(defaultWidthEm)), options._Status);
            Element& trigger = Button::Begin<TResult>(id, buttonOptions);
            {
                const u16 fontSize = PickerCore::FontSize(buttonOptions);
                if (hasValue)
                {
                    PickerCore::Label(formatTrigger(chosen, options._Format), fontSize, PickerCore::TextColor(buttonOptions, trigger));
                }
                else
                {
                    PickerCore::Placeholder(options._Placeholder, fontSize);
                }
                PickerCore::TrailingIcon(IconId::Calendar, fontSize);
            }
            const ElementResult triggerResult = Button::End<TResult>();

            const PickerCore::Toggle toggle = PickerCore::TakeToggle(triggerResult, &state->Core);
            if (toggle == PickerCore::Toggle::Opened)
            {
                Open(state);
                SeedCalendarCursor(state, anchor, options);
            }
            SeedOriginal(state, value);
            const bool closing = Overlay::IsClosing(&state->Core);
            if (PickerCore::TakeClear(triggerResult, options._Required, hasValue))
            {
                chosen = {};
                changed = committed = true;
            }

            PickerCore::BeginFlyout(id, &state->Core, PickerCore::FlyoutParams(triggerResult, options._Anchor), size, Theme::Spacing::M);
            bool commitPick = false;
            if (Overlay::AcceptsContent(&state->Core))
            {
                TValue picked = chosen;
                bool pickedAny = false;
                bool complete = false;
                buildCalendar(Overlay::SuffixedID(id, S("_calendar")), state->Calendar, &picked, size, &pickedAny, &complete);
                if (pickedAny && !closing)
                {
                    chosen = picked;
                    changed = true;
                    commitPick = complete;
                }
            }
            const PickerCore::Ending ending = PickerCore::ResolveEnding(&state->Core, toggle, commitPick);
            if (ending == PickerCore::Ending::Commit) committed = true;
            if (ending != PickerCore::Ending::None) Close(state);
            Overlay::EndFlyout(&state->Core);
            if (RevertHalfPicked(state, &chosen)) changed = chosen != value;

            return PickerCore::FinishResult<TResult>(trigger, triggerResult, chosen, changed, committed, IsOpen(state), options._Status);
        }

        Result BuildImpl(const SChar* id, State* state, Calendar::Date value, const Options& options)
        {
            const Calendar::Date initial = Calendar::IsValid(value) ? value : Calendar::Date{};
            return BuildPicker<Result>(
                id, state, initial, initial, Calendar::IsValid(initial), c_defaultWidthEm, options,
                [](Calendar::Date date, Format format) {
                    SChar formatted[48];
                    FormatSingleDate(date, format, formatted, 48);
                    return SString_FromCStr(GetArena(), formatted);
                },
                [&](const SChar* calId, Calendar::State* calState, Calendar::Date* chosen, ComponentSize size, bool* changed, bool* commit) {
                    const Calendar::Result cal = Calendar::Build(calId, calState, *chosen,
                        Calendar::Options{}.Min(options._Min).Max(options._Max).FirstDayOfWeek(options._FirstDayOfWeek).Size(size));
                    if (cal.Changed)
                    {
                        *chosen = cal.Selected;
                        *changed = *commit = true;
                    }
                });
        }

        RangeResult BuildRangeImpl(const SChar* id, State* state, Calendar::DateRange value, const Options& options)
        {
            const Calendar::DateRange initial = Calendar::Normalize({
                Calendar::IsValid(value.Start) ? value.Start : Calendar::Date{},
                Calendar::IsValid(value.End) ? value.End : Calendar::Date{},
            });
            return BuildPicker<RangeResult>(
                id, state, initial, initial.Start, Calendar::IsValid(initial.Start), c_defaultRangeWidthEm, options,
                [](Calendar::DateRange range, Format format) {
                    SChar startText[48], endText[48], combined[112];
                    FormatSingleDate(range.Start, format, startText, 48);
                    if (Calendar::IsValid(range.End))
                    {
                        FormatSingleDate(range.End, format, endText, 48);
                        SStr_Format(combined, 112, S("%s - %s"), startText, endText);
                    }
                    else
                    {
                        SStr_Format(combined, 112, S("%s - ..."), startText);
                    }
                    return SString_FromCStr(GetArena(), combined);
                },
                [&](const SChar* calId, Calendar::State* calState, Calendar::DateRange* chosen, ComponentSize size, bool* changed,
                    bool* commit) {
                    const Calendar::RangeResult cal = Calendar::BuildRange(calId, calState, *chosen,
                        Calendar::Options{}.Min(options._Min).Max(options._Max).FirstDayOfWeek(options._FirstDayOfWeek).Size(size));
                    if (cal.Changed)
                    {
                        *chosen = cal.Range;
                        *changed = true;
                        *commit = cal.Complete;
                    }
                });
        }
    }

    Result Build(const SChar* id, State* state, Calendar::Date* value, const Options& options)
    {
        Result result = BuildImpl(id, state, value ? *value : Calendar::Date{}, options);
        if (value && result.Changed) *value = result.Value;
        return result;
    }

    Result Build(const SChar* id, State* state, Calendar::Date value, const Options& options) { return BuildImpl(id, state, value, options); }

    RangeResult BuildRange(const SChar* id, State* state, Calendar::DateRange* value, const Options& options)
    {
        RangeResult result = BuildRangeImpl(id, state, value ? *value : Calendar::DateRange{}, options);
        if (value && result.Changed) *value = result.Value;
        return result;
    }

    RangeResult BuildRange(const SChar* id, State* state, Calendar::DateRange value, const Options& options)
    {
        return BuildRangeImpl(id, state, value, options);
    }
}
