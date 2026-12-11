#include "loopui/loopui.h"
#include "gallery.h"

namespace Gallery
{
    namespace
    {
        constexpr UI::Calendar::Date c_day = { 2024, 5, 17 };
        constexpr UI::Calendar::Date c_firstDay = { 2024, 5, 6 };
        constexpr UI::Calendar::Date c_lastDay = { 2024, 6, 20 };

        const Color c_presets[] = {
            Color(0xE5484D), Color(0xF76B15), Color(0xFFC53D), Color(0x30A46C), Color(0x12A594), Color(0x0090FF),
            Color(0x3E63DD), Color(0x8E4EC6), Color(0xD6409F), Color(0x8B8D98), Color(0x1C2024), Color(0xFFFFFF),
        };
        constexpr u32 c_presetCount = sizeof(c_presets) / sizeof(c_presets[0]);

        struct State
        {
            UI::Calendar::State* Calendar = nullptr;
            UI::Calendar::State* MondayCalendar = nullptr;
            UI::Calendar::State* DisabledCalendar = nullptr;
            UI::Calendar::Date Day = {};
            UI::Calendar::Date MondayDay = {};

            UI::DatePicker::State* EmptyDate = nullptr;
            UI::DatePicker::State* IsoDate = nullptr;
            UI::DatePicker::State* LongDate = nullptr;
            UI::DatePicker::State* RangeDate = nullptr;
            UI::DatePicker::State* DisabledDate = nullptr;
            UI::Calendar::Date EmptyDateValue = {};
            UI::Calendar::Date IsoDateValue = {};
            UI::Calendar::Date LongDateValue = {};
            UI::Calendar::DateRange RangeDateValue = {};

            UI::TimePicker::State* Time24 = nullptr;
            UI::TimePicker::State* Time12 = nullptr;
            UI::TimePicker::State* DisabledTime = nullptr;
            UI::TimePicker::State* EmptyTime = nullptr;
            UI::TimePicker::TimeOfDay EmptyTimeValue = UI::TimePicker::NoTime;
            UI::TimePicker::TimeOfDay Time24Value = {};
            UI::TimePicker::TimeOfDay Time12Value = {};

            UI::ColorPicker::State* PresetColor = nullptr;
            UI::ColorPicker::State* AlphaColor = nullptr;
            UI::ColorPicker::State* SwatchColor = nullptr;
            UI::ColorPicker::State* DisabledColor = nullptr;
            Color ColorValue = {};
            Color AlphaColorValue = {};
            Color SwatchColorValue = {};
        };

        State* p = nullptr;

        Color MutedText() { return UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted); }

        void BeginItem(const SChar* id, const SChar* caption)
        {
            UI::BeginContainer(id, UI::ElementOptions{}.Column().Width(UI::SizeFit()).Gap(UI::Sp(UI::Theme::Spacing::XS)));
            UI::Text(S("caption"), Label(caption), UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Caption)).FontColor(MutedText()));
        }

        void EndItem() { UI::EndContainer(); }

        void Calendars()
        {
            BeginSection(S("calendars"), S("Calendar"));
            UI::BeginContainer(S("row"), RowOptions().AlignItems(UI::AlignItems::Start).Gap(UI::Sp(UI::Theme::Spacing::XXL)));
            {
                BeginItem(S("ranged"), S("May 6 to June 20"));
                UI::Calendar::Build(S("inline_calendar"), p->Calendar, &p->Day, UI::Calendar::Options{}.Min(c_firstDay).Max(c_lastDay));
                SChar picked[16];
                UI::Calendar::FormatDateIso(p->Day, picked, 16);
                UI::Text(S("calendar_value"), Label(picked), UI::TextOptions{}.FontColor(MutedText()));
                EndItem();

                BeginItem(S("monday"), S("Weeks from Monday"));
                UI::Calendar::Build(S("monday_calendar"), p->MondayCalendar, &p->MondayDay,
                    UI::Calendar::Options{}.FirstDayOfWeek(UI::Calendar::Weekday::Monday));
                EndItem();

                BeginItem(S("off"), S("Disabled"));
                UI::Calendar::Build(S("disabled_calendar"), p->DisabledCalendar, c_day, UI::Calendar::Options{}.Disabled());
                EndItem();
            }
            UI::EndContainer();
            EndSection();
        }

        void DatePickers()
        {
            BeginSection(S("date_pickers"), S("Date pickers"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                UI::DatePicker::Build(S("date_empty"), p->EmptyDate, &p->EmptyDateValue,
                    UI::DatePicker::Options{}.Placeholder(Label(S("Pick a date"))));
                UI::DatePicker::Build(S("date_value"), p->IsoDate, &p->IsoDateValue,
                    UI::DatePicker::Options{}.Min(c_firstDay).Max(c_lastDay));
                UI::DatePicker::Build(S("date_long"), p->LongDate, &p->LongDateValue,
                    UI::DatePicker::Options{}.Format(UI::DatePicker::Format::Long).FirstDayOfWeek(UI::Calendar::Weekday::Monday));
                UI::DatePicker::BuildRange(S("date_range"), p->RangeDate, &p->RangeDateValue,
                    UI::DatePicker::Options{}.Placeholder(Label(S("Pick a range"))));
                UI::DatePicker::Build(S("date_disabled"), p->DisabledDate, c_day, UI::DatePicker::Options{}.Disabled());
            }
            UI::EndContainer();
            EndSection();
        }

        void TimePickers()
        {
            BeginSection(S("time_pickers"), S("Time pickers"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                UI::TimePicker::Build(S("time_empty"), p->EmptyTime, &p->EmptyTimeValue, UI::TimePicker::Options{}.Placeholder(Label(S("Pick a time"))));
                UI::TimePicker::Build(S("time_24"), p->Time24, &p->Time24Value, UI::TimePicker::Options{}.MinuteStep(5));
                UI::TimePicker::Build(S("time_12"), p->Time12, &p->Time12Value, UI::TimePicker::Options{}.Use12Hour());
                UI::TimePicker::Build(S("time_disabled"), p->DisabledTime, UI::TimePicker::TimeOfDay{ 8, 0 }, UI::TimePicker::Options{}.Disabled());
            }
            UI::EndContainer();
            EndSection();
        }

        void ColorPickers()
        {
            BeginSection(S("color_pickers"), S("Colour pickers"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                UI::ColorPicker::Build(S("color_presets"), p->PresetColor, &p->ColorValue, UI::ColorPicker::Options{}.Presets(c_presets, c_presetCount));
                UI::ColorPicker::Build(S("color_alpha"), p->AlphaColor, &p->AlphaColorValue,
                    UI::ColorPicker::Options{}.ShowAlpha().Presets(c_presets, c_presetCount));
                UI::ColorPicker::Build(S("color_swatch"), p->SwatchColor, &p->SwatchColorValue, UI::ColorPicker::Options{}.SwatchOnly());
                UI::ColorPicker::Build(S("color_disabled"), p->DisabledColor, Color(0x8E4EC6), UI::ColorPicker::Options{}.Disabled());
            }
            UI::EndContainer();
            EndSection();
        }

        void Initialize(SArena* permanentArena)
        {
            p = SArena_Push<State>(permanentArena);
            p->Calendar = UI::Calendar::MakeState();
            p->MondayCalendar = UI::Calendar::MakeState();
            p->DisabledCalendar = UI::Calendar::MakeState();
            p->Day = c_day;
            p->MondayDay = c_day;

            p->EmptyDate = UI::DatePicker::MakeState();
            p->IsoDate = UI::DatePicker::MakeState();
            p->LongDate = UI::DatePicker::MakeState();
            p->RangeDate = UI::DatePicker::MakeState();
            p->DisabledDate = UI::DatePicker::MakeState();
            p->IsoDateValue = c_day;
            p->LongDateValue = c_day;
            p->RangeDateValue = { { 2024, 5, 10 }, { 2024, 5, 17 } };

            p->Time24 = UI::TimePicker::MakeState();
            p->Time12 = UI::TimePicker::MakeState();
            p->DisabledTime = UI::TimePicker::MakeState();
            p->EmptyTime = UI::TimePicker::MakeState();
            p->Time24Value = { 14, 30 };
            p->Time12Value = { 9, 15 };

            p->PresetColor = UI::ColorPicker::MakeState();
            p->AlphaColor = UI::ColorPicker::MakeState();
            p->SwatchColor = UI::ColorPicker::MakeState();
            p->DisabledColor = UI::ColorPicker::MakeState();
            p->ColorValue = Color(0x0090FF);
            p->AlphaColorValue = Color(0x30, 0xA4, 0x6C, 0x99);
            p->SwatchColorValue = Color(0xF76B15);
        }

        void Build()
        {
            Calendars();
            DatePickers();
            TimePickers();
            ColorPickers();
        }

        void BuildLayers() {}

        void Shutdown()
        {
            UI::Calendar::ReleaseState(p->Calendar);
            UI::Calendar::ReleaseState(p->MondayCalendar);
            UI::Calendar::ReleaseState(p->DisabledCalendar);
            UI::DatePicker::ReleaseState(p->EmptyDate);
            UI::DatePicker::ReleaseState(p->IsoDate);
            UI::DatePicker::ReleaseState(p->LongDate);
            UI::DatePicker::ReleaseState(p->RangeDate);
            UI::DatePicker::ReleaseState(p->DisabledDate);
            UI::TimePicker::ReleaseState(p->Time24);
            UI::TimePicker::ReleaseState(p->Time12);
            UI::TimePicker::ReleaseState(p->DisabledTime);
            UI::TimePicker::ReleaseState(p->EmptyTime);
            UI::ColorPicker::ReleaseState(p->PresetColor);
            UI::ColorPicker::ReleaseState(p->AlphaColor);
            UI::ColorPicker::ReleaseState(p->SwatchColor);
            UI::ColorPicker::ReleaseState(p->DisabledColor);
        }
    }

    const Page PickersPage = { S("Pickers"), Initialize, Build, BuildLayers, Shutdown };
}
