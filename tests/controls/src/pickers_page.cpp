#include "loopui/loopui.h"
#include "controls.h"

namespace Controls
{
    namespace
    {
        struct State
        {
            UI::ComboBox::State* ComboDefault = nullptr;
            UI::ComboBox::State* ComboBare = nullptr;
            UI::ComboBox::State* ComboDisabled = nullptr;
            i64 FruitDefault = 0;
            i64 FruitBare = 2;
            i64 FruitDisabled = 1;

            UI::Calendar::State* InlineCal = nullptr;
            UI::Calendar::State* MondayCal = nullptr;
            UI::Calendar::State* DisabledCal = nullptr;
            UI::Calendar::Date InlineDate = { 2024, 5, 17 };
            UI::Calendar::Date MondayDate = { 2024, 5, 13 };

            UI::DatePicker::State* DateEmpty = nullptr;
            UI::DatePicker::State* DateValue = nullptr;
            UI::DatePicker::State* DateLong = nullptr;
            UI::DatePicker::State* DateRange = nullptr;
            UI::DatePicker::State* DateBare = nullptr;
            UI::DatePicker::State* DateDisabled = nullptr;
            UI::Calendar::Date EmptyDateVal = {};
            UI::Calendar::Date RangedDateVal = { 2024, 5, 17 };
            UI::Calendar::Date LongDateVal = { 2024, 5, 17 };
            UI::Calendar::DateRange RangeVal = { { 2024, 5, 10 }, { 2024, 5, 18 } };
            UI::Calendar::Date BareDateVal = { 2024, 5, 22 };

            UI::TimePicker::State* TimeEmpty = nullptr;
            UI::TimePicker::State* Time24 = nullptr;
            UI::TimePicker::State* Time12 = nullptr;
            UI::TimePicker::State* TimeBare = nullptr;
            UI::TimePicker::State* TimeDisabled = nullptr;
            UI::TimePicker::TimeOfDay EmptyTimeVal = UI::TimePicker::NoTime;
            UI::TimePicker::TimeOfDay Time24Val = { 14, 30 };
            UI::TimePicker::TimeOfDay Time12Val = { 9, 15 };
            UI::TimePicker::TimeOfDay TimeBareVal = { 16, 45 };

            UI::ColorPicker::State* ColorPresets = nullptr;
            UI::ColorPicker::State* ColorAlpha = nullptr;
            UI::ColorPicker::State* ColorSwatch = nullptr;
            UI::ColorPicker::State* ColorBare = nullptr;
            UI::ColorPicker::State* ColorDisabled = nullptr;
            Color PresetsColor = Color(0x00, 0x90, 0xFF);
            Color AlphaColor = Color(0x00, 0x90, 0xFF, 0xCC);
            Color SwatchColor = Color(0xE5, 0x48, 0x4D);
            Color BareColor = Color(0x30, 0xA4, 0x6C);

            UI::MultiSelect::State* Multi = nullptr;
            UI::MultiSelect::State* MultiCount = nullptr;
            UI::MultiSelect::State* MultiBare = nullptr;
            UI::MultiSelect::State* MultiDisabled = nullptr;

            UI::TreeSelect::State* Tree = nullptr;
            UI::TreeSelect::State* TreeBare = nullptr;
            UI::TreeSelect::State* TreeDisabled = nullptr;
            bool TreeLeafOnly = false;
        };

        State* g = nullptr;

        constexpr const SChar* c_fruits[] = {
            S("Apple"), S("Apricot"), S("Banana"), S("Blackberry"), S("Blueberry"), S("Cherry"), S("Damson"), S("Elderberry"),
        };
        constexpr u32 c_fruitCount = sizeof(c_fruits) / sizeof(c_fruits[0]);

        constexpr const SChar* c_tags[] = {
            S("Design"), S("Engineering"), S("Product"), S("Marketing"), S("QA"), S("Security"), S("Docs"), S("Release"),
        };
        constexpr u32 c_tagCount = sizeof(c_tags) / sizeof(c_tags[0]);

        const Color c_presets[] = {
            Color(0x00, 0x90, 0xFF), Color(0x30, 0xA4, 0x6C), Color(0xE5, 0x48, 0x4D), Color(0xF7, 0x6B, 0x15),
            Color(0x8E, 0x4E, 0xC6), Color(0xE9, 0x3D, 0x82), Color(0x00, 0xA2, 0xC7), Color(0xFF, 0xE6, 0x29),
            Color(0x11, 0x11, 0x13), Color(0x60, 0x64, 0x6C), Color(0xB9, 0xBB, 0xC6), Color(0xFF, 0xFF, 0xFF),
        };

        struct TreeItem
        {
            u64 Id;
            u64 ParentId;
            const SChar* Name;
            bool HasChildren;
        };

        constexpr TreeItem c_treeItems[] = {
            { 1, 0, S("Platform"), true },
            { 101, 1, S("Renderer"), false },
            { 102, 1, S("Windowing"), false },
            { 2, 0, S("Components"), true },
            { 201, 2, S("Pickers"), false },
            { 202, 2, S("Collections"), false },
            { 3, 0, S("CLI"), false },
        };
        constexpr u32 c_treeCount = sizeof(c_treeItems) / sizeof(c_treeItems[0]);

        const TreeItem* FindTreeItem(u64 id)
        {
            for (u32 i = 0; i < c_treeCount; i++)
                if (c_treeItems[i].Id == id) return &c_treeItems[i];
            return nullptr;
        }

        SString TagLabelAt(i64 idx, void*) { return SString_FromCStr(UI::GetArena(), c_tags[idx]); }
        SString TreeLabelAt(i64 idx, void*) { return SString_FromCStr(UI::GetArena(), c_treeItems[idx].Name); }

        void Combos()
        {
            BeginSection(S("combo_pickers"), S("Combo boxes"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                BuildCombo(S("combo_default"), S("combo_default_popup"), g->ComboDefault, c_fruits, c_fruitCount, &g->FruitDefault);
                BuildCombo(S("combo_bare"), S("combo_bare_popup"), g->ComboBare, c_fruits, c_fruitCount, &g->FruitBare,
                    UI::ComboBox::TriggerOptions{}.Bare());
                BuildCombo(S("combo_disabled"), S("combo_disabled_popup"), g->ComboDisabled, c_fruits, c_fruitCount, &g->FruitDisabled,
                    UI::ComboBox::TriggerOptions{}.Disabled());
            }
            UI::EndContainer();
            EndSection();
        }

        void Calendars()
        {
            BeginSection(S("calendars"), S("Calendars"));
            UI::BeginContainer(S("row"), RowOptions().AlignItems(UI::AlignItems::Start).FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::M)));
            {
                UI::BeginContainer(S("inline_col"), UI::ElementOptions{}.Column().Gap(UI::Sp(UI::Theme::Spacing::XS)));
                const UI::Calendar::Result cr = UI::Calendar::Build(S("inline_calendar"), g->InlineCal, g->InlineDate,
                    UI::Calendar::Options{}.Min({ 2024, 5, 6 }).Max({ 2024, 6, 20 }));
                if (cr.Changed) g->InlineDate = cr.Selected;
                SChar dateBuf[32];
                SStr_Format(dateBuf, S("%04d-%02u-%02u"), g->InlineDate.Year, (u32)g->InlineDate.Month, (u32)g->InlineDate.Day);
                UI::Text(S("calendar_value"), Label(dateBuf), SecondaryText());
                UI::EndContainer();

                const UI::Calendar::Result mr = UI::Calendar::Build(S("monday_calendar"), g->MondayCal, g->MondayDate,
                    UI::Calendar::Options{}.FirstDayOfWeek(UI::Calendar::Weekday::Monday));
                if (mr.Changed) g->MondayDate = mr.Selected;

                UI::Calendar::Build(S("disabled_calendar"), g->DisabledCal, UI::Calendar::Date{ 2024, 5, 17 }, UI::Calendar::Options{}.Disabled());
            }
            UI::EndContainer();
            EndSection();
        }

        void DatePickers()
        {
            BeginSection(S("date_pickers"), S("Date pickers"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                UI::DatePicker::Build(S("date_empty"), g->DateEmpty, &g->EmptyDateVal,
                    UI::DatePicker::Options{}.Placeholder(Label(S("Select date"))).Width(UI::SizePixels(UI::Sp(170))));
                UI::DatePicker::Build(S("date_value"), g->DateValue, &g->RangedDateVal,
                    UI::DatePicker::Options{}.Min({ 2024, 5, 6 }).Max({ 2024, 6, 20 }).Width(UI::SizePixels(UI::Sp(170))));
                UI::DatePicker::Build(S("date_long"), g->DateLong, &g->LongDateVal,
                    UI::DatePicker::Options{}.Format(UI::DatePicker::Format::Long).Width(UI::SizePixels(UI::Sp(190))));
                UI::DatePicker::BuildRange(S("date_range"), g->DateRange, &g->RangeVal,
                    UI::DatePicker::Options{}.Width(UI::SizePixels(UI::Sp(250))));
                UI::DatePicker::Build(S("date_bare"), g->DateBare, &g->BareDateVal,
                    UI::DatePicker::Options{}.Bare().Width(UI::SizePixels(UI::Sp(160))));
                UI::DatePicker::Build(S("date_disabled"), g->DateDisabled, UI::Calendar::Date{ 2024, 5, 17 },
                    UI::DatePicker::Options{}.Disabled().Width(UI::SizePixels(UI::Sp(160))));
            }
            UI::EndContainer();
            EndSection();
        }

        void TimePickers()
        {
            BeginSection(S("time_pickers"), S("Time pickers"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                UI::TimePicker::Build(S("time_empty"), g->TimeEmpty, &g->EmptyTimeVal,
                    UI::TimePicker::Options{}.Placeholder(Label(S("Select time"))).Width(UI::SizePixels(UI::Sp(150))));
                UI::TimePicker::Build(S("time_24"), g->Time24, &g->Time24Val,
                    UI::TimePicker::Options{}.Use12Hour(false).MinuteStep(5).Width(UI::SizePixels(UI::Sp(140))));
                UI::TimePicker::Build(S("time_12"), g->Time12, &g->Time12Val,
                    UI::TimePicker::Options{}.Use12Hour(true).Width(UI::SizePixels(UI::Sp(150))));
                UI::TimePicker::Build(S("time_bare"), g->TimeBare, &g->TimeBareVal,
                    UI::TimePicker::Options{}.Bare().Width(UI::SizePixels(UI::Sp(140))));
                UI::TimePicker::Build(S("time_disabled"), g->TimeDisabled, UI::TimePicker::TimeOfDay{ 8, 0 },
                    UI::TimePicker::Options{}.Disabled().Width(UI::SizePixels(UI::Sp(140))));
            }
            UI::EndContainer();
            EndSection();
        }

        void ColorPickers()
        {
            BeginSection(S("color_pickers"), S("Color pickers"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                UI::ColorPicker::Build(S("color_presets"), g->ColorPresets, &g->PresetsColor,
                    UI::ColorPicker::Options{}.Presets(c_presets, 12).Width(UI::SizePixels(UI::Sp(150))));
                UI::ColorPicker::Build(S("color_alpha"), g->ColorAlpha, &g->AlphaColor,
                    UI::ColorPicker::Options{}.ShowAlpha().Width(UI::SizePixels(UI::Sp(160))));
                UI::ColorPicker::Build(S("color_swatch"), g->ColorSwatch, &g->SwatchColor, UI::ColorPicker::Options{}.SwatchOnly());
                UI::ColorPicker::Build(S("color_bare"), g->ColorBare, &g->BareColor,
                    UI::ColorPicker::Options{}.Bare().Width(UI::SizePixels(UI::Sp(140))));
                UI::ColorPicker::Build(S("color_disabled"), g->ColorDisabled, Color(0x8E, 0x4E, 0xC6),
                    UI::ColorPicker::Options{}.Disabled().Width(UI::SizePixels(UI::Sp(140))));
            }
            UI::EndContainer();
            EndSection();
        }

        void MultiAndTreePickers()
        {
            BeginSection(S("multi_pickers"), S("MultiSelect and TreeSelect"));
            const UI::MultiSelect::Params mp = { .ItemCount = c_tagCount, .LabelAt = TagLabelAt };
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                UI::MultiSelect::Build(S("multi_select"), g->Multi, { .ItemCount = c_tagCount, .LabelAt = TagLabelAt, .ShowSelectAll = true },
                    UI::MultiSelect::Options{}
                        .Placeholder(Label(S("Select tags")))
                        .Clearable()
                        .MaxVisibleChips(2)
                        .Width(UI::SizePixels(UI::Sp(240))), UI::ListPopupOptions{}.Searchable());
                UI::MultiSelect::Build(S("multi_select_count"), g->MultiCount, mp,
                    UI::MultiSelect::Options{}.MaxVisibleChips(0).Clearable().Width(UI::SizePixels(UI::Sp(180))));
                UI::MultiSelect::Build(S("multi_select_bare"), g->MultiBare, mp,
                    UI::MultiSelect::Options{}.Bare().Width(UI::SizePixels(UI::Sp(170))));
                UI::MultiSelect::Build(S("multi_select_disabled"), g->MultiDisabled, mp,
                    UI::MultiSelect::Options{}.Disabled().Width(UI::SizePixels(UI::Sp(180))));
            }
            UI::EndContainer();

            UI::TreeSelect::Node nodes[c_treeCount] = {};
            for (u32 i = 0; i < c_treeCount; i++)
                nodes[i] = { c_treeItems[i].Id, c_treeItems[i].ParentId, c_treeItems[i].HasChildren };
            const UI::TreeSelect::Params tp = { .Nodes = nodes, .NodeCount = c_treeCount, .LabelAt = TreeLabelAt };

            UI::BeginContainer(S("tree_row"), WrapRowOptions());
            {
                UI::TreeSelect::Build(S("tree_select"), g->Tree, tp,
                    UI::TreeSelect::Options{}
                        .Placeholder(Label(S("Select node")))
                        .ShowPath()
                        .Clearable()
                        .SelectParents(!g->TreeLeafOnly)
                        .Width(UI::SizePixels(UI::Sp(240))), UI::ListPopupOptions{}.Searchable());
                if (UI::Toggle::Build(S("tree_leaf_only"), g->TreeLeafOnly, Label(S("Leaf only"))).Toggled) g->TreeLeafOnly = !g->TreeLeafOnly;
                const TreeItem* chosen = FindTreeItem(UI::TreeSelect::SelectedNodeID(g->Tree));
                UI::Text(S("tree_select_value"), Label(chosen ? chosen->Name : S("None")), SecondaryText());
                UI::TreeSelect::Build(S("tree_select_bare"), g->TreeBare, tp,
                    UI::TreeSelect::Options{}.Bare().Width(UI::SizePixels(UI::Sp(170))));
                UI::TreeSelect::Build(S("tree_select_disabled"), g->TreeDisabled, tp,
                    UI::TreeSelect::Options{}.Disabled().Width(UI::SizePixels(UI::Sp(170))));
            }
            UI::EndContainer();
            EndSection();
        }

        void Initialize(SArena* permanentArena)
        {
            g = SArena_Push<State>(permanentArena);
            g->ComboDefault = UI::ComboBox::MakeState();
            g->ComboBare = UI::ComboBox::MakeState();
            g->ComboDisabled = UI::ComboBox::MakeState();

            g->InlineCal = UI::Calendar::MakeState();
            g->MondayCal = UI::Calendar::MakeState();
            g->DisabledCal = UI::Calendar::MakeState();

            g->DateEmpty = UI::DatePicker::MakeState();
            g->DateValue = UI::DatePicker::MakeState();
            g->DateLong = UI::DatePicker::MakeState();
            g->DateRange = UI::DatePicker::MakeState();
            g->DateBare = UI::DatePicker::MakeState();
            g->DateDisabled = UI::DatePicker::MakeState();

            g->TimeEmpty = UI::TimePicker::MakeState();
            g->Time24 = UI::TimePicker::MakeState();
            g->Time12 = UI::TimePicker::MakeState();
            g->TimeBare = UI::TimePicker::MakeState();
            g->TimeDisabled = UI::TimePicker::MakeState();

            g->ColorPresets = UI::ColorPicker::MakeState();
            g->ColorAlpha = UI::ColorPicker::MakeState();
            g->ColorSwatch = UI::ColorPicker::MakeState();
            g->ColorBare = UI::ColorPicker::MakeState();
            g->ColorDisabled = UI::ColorPicker::MakeState();

            g->Multi = UI::MultiSelect::MakeState();
            g->MultiCount = UI::MultiSelect::MakeState();
            g->MultiBare = UI::MultiSelect::MakeState();
            g->MultiDisabled = UI::MultiSelect::MakeState();
            UI::MultiSelect::SetSelected(g->Multi, 0, true);
            UI::MultiSelect::SetSelected(g->Multi, 2, true);
            UI::MultiSelect::SetSelected(g->MultiCount, 0, true);
            UI::MultiSelect::SetSelected(g->MultiCount, 1, true);
            UI::MultiSelect::SetSelected(g->MultiCount, 2, true);
            UI::MultiSelect::SetSelected(g->MultiBare, 1, true);
            UI::MultiSelect::SetSelected(g->MultiDisabled, 0, true);

            g->Tree = UI::TreeSelect::MakeState();
            g->TreeBare = UI::TreeSelect::MakeState();
            g->TreeDisabled = UI::TreeSelect::MakeState();
            UI::TreeSelect::SetSelectedNodeID(g->Tree, 101);
            UI::TreeSelect::SetSelectedNodeID(g->TreeBare, 201);
            UI::TreeSelect::SetSelectedNodeID(g->TreeDisabled, 101);
        }

        void Build()
        {
            Combos();
            Calendars();
            DatePickers();
            TimePickers();
            ColorPickers();
            MultiAndTreePickers();
        }

        void BuildLayers() {}

        void Shutdown()
        {
            UI::ComboBox::ReleaseState(g->ComboDefault);
            UI::ComboBox::ReleaseState(g->ComboBare);
            UI::ComboBox::ReleaseState(g->ComboDisabled);
            UI::Calendar::ReleaseState(g->InlineCal);
            UI::Calendar::ReleaseState(g->MondayCal);
            UI::Calendar::ReleaseState(g->DisabledCal);
            UI::DatePicker::ReleaseState(g->DateEmpty);
            UI::DatePicker::ReleaseState(g->DateValue);
            UI::DatePicker::ReleaseState(g->DateLong);
            UI::DatePicker::ReleaseState(g->DateRange);
            UI::DatePicker::ReleaseState(g->DateBare);
            UI::DatePicker::ReleaseState(g->DateDisabled);
            UI::TimePicker::ReleaseState(g->TimeEmpty);
            UI::TimePicker::ReleaseState(g->Time24);
            UI::TimePicker::ReleaseState(g->Time12);
            UI::TimePicker::ReleaseState(g->TimeBare);
            UI::TimePicker::ReleaseState(g->TimeDisabled);
            UI::ColorPicker::ReleaseState(g->ColorPresets);
            UI::ColorPicker::ReleaseState(g->ColorAlpha);
            UI::ColorPicker::ReleaseState(g->ColorSwatch);
            UI::ColorPicker::ReleaseState(g->ColorBare);
            UI::ColorPicker::ReleaseState(g->ColorDisabled);
            UI::MultiSelect::ReleaseState(g->Multi);
            UI::MultiSelect::ReleaseState(g->MultiCount);
            UI::MultiSelect::ReleaseState(g->MultiBare);
            UI::MultiSelect::ReleaseState(g->MultiDisabled);
            UI::TreeSelect::ReleaseState(g->Tree);
            UI::TreeSelect::ReleaseState(g->TreeBare);
            UI::TreeSelect::ReleaseState(g->TreeDisabled);
        }
    }

    const Page PickersPage = { S("Pickers"), Initialize, Build, BuildLayers, Shutdown };
}
