#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"

namespace Harness::Cli::GalleryApp
{
    namespace Pickers
    {
        struct TreeItem
        {
            u64 Id;
            u64 ParentId;
            const SChar* Name;
            bool HasChildren;
        };

        constexpr const SChar* c_targets[] = {
            S("Windows x64"), S("Windows ARM64"), S("macOS ARM64"), S("Linux x64"), S("Offscreen Harness"), S("Hot Reload"),
        };

        constexpr TreeItem c_treeItems[] = {
            { 1,  0,  S("src"),        true  },
            { 10, 1,  S("core"),       true  },
            { 11, 10, S("layout.cpp"), false },
            { 12, 10, S("render.cpp"), false },
            { 20, 1,  S("widgets"),    true  },
            { 21, 20, S("button.cpp"), false },
            { 22, 20, S("table.cpp"),  false },
        };
        constexpr u32 c_treeCount = sizeof(c_treeItems) / sizeof(c_treeItems[0]);

        SString TargetLabelAt(i64 idx, void*) { return SString_FromCStr(UI::GetArena(), c_targets[idx]); }
        SString TreeLabelAt(i64 idx, void*) { return SString_FromCStr(UI::GetArena(), c_treeItems[idx].Name); }

        struct State
        {
            UI::ComboBox::State* Combo = nullptr;
            i64 ComboSelected = 1;
            bool ComboDisabled = false;

            UI::MultiSelect::State* Multi = nullptr;
            bool MultiDisabled = false;

            UI::TreeSelect::State* Tree = nullptr;
            bool TreeLeafOnly = false;
            bool TreeDisabled = false;

            UI::Calendar::State* InlineCal = nullptr;
            UI::DatePicker::State* DatePick = nullptr;
            UI::DatePicker::State* RangePick = nullptr;
            UI::Calendar::Date CalDate = { 2026, 5, 14 };
            UI::Calendar::Date SingleDate = { 2026, 5, 14 };
            UI::Calendar::DateRange RangeVal = { { 2026, 5, 10 }, { 2026, 5, 18 } };
            i32 DateMode = 0;

            UI::TimePicker::State* TimePick = nullptr;
            UI::TimePicker::TimeOfDay TimeVal = { 14, 30 };
            bool Time12h = true;

            UI::ColorPicker::State* ColorPick = nullptr;
            Color ColorVal = Color(0x63, 0x66, 0xF1);
            bool ColorAlpha = true;
            bool ColorSwatches = true;
        };

        State* g = nullptr;

        void Initialize(SArena* permanentArena, GalleryHost*)
        {
            g = SArena_Push<State>(permanentArena);
            g->Combo = UI::ComboBox::MakeState();
            g->Multi = UI::MultiSelect::MakeState();
            UI::MultiSelect::SetSelected(g->Multi, 0, true);
            UI::MultiSelect::SetSelected(g->Multi, 2, true);
            g->Tree = UI::TreeSelect::MakeState();
            UI::TreeSelect::SetSelectedNodeID(g->Tree, 11);
            g->InlineCal = UI::Calendar::MakeState();
            g->DatePick = UI::DatePicker::MakeState();
            g->RangePick = UI::DatePicker::MakeState();
            g->TimePick = UI::TimePicker::MakeState();
            g->ColorPick = UI::ColorPicker::MakeState();
        }

        void BuildComboPage()
        {
            StoryHeader(S("PICKERS"), S("ComboBox"),
                S("Single-select dropdown trigger anchored to a keyboard-navigable popup menu."));

            BeginStage(S("cb_stage"));
            {
                const SChar* items[] = { S("Direct3D 12"), S("Vulkan"), S("Metal"), S("Software Fallback") };
                constexpr u32 count = 4;
                const auto labelAt = [](i64 idx, void* ctx) { return SString_FromCStr(UI::GetArena(), ((const SChar* const*)ctx)[idx]); };
                UI::BeginContainer(S("cb_wrap"), UI::ElementOptions{}.Width(UI::SizePixels(UI::Sp(280))));
                UI::ComboBox::SetSelectedIndex(g->Combo, g->ComboSelected);
                UI::ComboBox::BuildTrigger(S("stage_cb"), g->Combo,
                    { .ItemCount = count, .LabelAt = labelAt, .LabelContext = (void*)items },
                    UI::ComboBox::TriggerOptions{}
                        .Width(UI::SizeFill())
                        .Placeholder(Label(S("Select renderer...")))
                        .SelectedLabel(Label(items[g->ComboSelected]))
                        .Disabled(g->ComboDisabled));
                UI::ComboBox::Begin(S("stage_cb_pop"), g->Combo);
                if (UI::ComboBox::AcceptsContent(g->Combo))
                {
                    const i64 last = UI::ComboBox::LastVisibleRow(g->Combo);
                    for (i64 i = UI::ComboBox::FirstVisibleRow(g->Combo); i < last && i < (i64)count; i++)
                        UI::ComboBox::BuildItem(g->Combo, i, Label(items[i]));
                }
                const UI::ComboBox::Result res = UI::ComboBox::End(g->Combo);
                if (res.SelectionChanged && res.SelectedIndex >= 0) g->ComboSelected = res.SelectedIndex;
                UI::EndContainer();
                UI::Text(S("cb_val"), Label(items[g->ComboSelected]), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            EndStage();

            BeginControls();
            {
                if (UI::Toggle::Build(S("ctrl_cb_dis"), g->ComboDisabled, Label(S("Disabled"))).Toggled) g->ComboDisabled = !g->ComboDisabled;
            }
            EndControls();
        }

        void BuildMultiSelectPage()
        {
            StoryHeader(S("PICKERS"), S("MultiSelect"),
                S("Filterable multi-option dropdown rendering selected items as removable chips."));

            BeginStage(S("ms_stage"));
            {
                const UI::MultiSelect::Params mp = { .ItemCount = 6, .LabelAt = TargetLabelAt };
                UI::BeginContainer(S("ms_wrap"), UI::ElementOptions{}.Width(UI::SizePixels(UI::Sp(380))));
                UI::MultiSelect::BuildTrigger(S("stage_ms"), g->Multi, mp,
                    UI::MultiSelect::Options{}
                        .Width(UI::SizeFill())
                        .Placeholder(Label(S("Select build targets...")))
                        .Searchable()
                        .ShowSelectAll()
                        .Clearable()
                        .MaxVisibleChips(3)
                        .Disabled(g->MultiDisabled));
                UI::MultiSelect::Begin(S("stage_ms_flyout"), g->Multi);
                if (UI::MultiSelect::AcceptsContent(g->Multi))
                {
                    for (i64 row = UI::MultiSelect::FirstVisibleRow(g->Multi); row < UI::MultiSelect::LastVisibleRow(g->Multi); ++row)
                    {
                        UI::MultiSelect::BeginItem(g->Multi, row);
                        UI::Icon(S("target_icon"), UI::IconId::Code);
                        UI::Text(S("target_label"), TargetLabelAt(UI::MultiSelect::ItemIndex(g->Multi, row), nullptr));
                        UI::MultiSelect::EndItem(g->Multi);
                    }
                }
                UI::MultiSelect::End(g->Multi);
                UI::EndContainer();
            }
            EndStage();

            BeginControls();
            {
                if (UI::Toggle::Build(S("ctrl_ms_dis"), g->MultiDisabled, Label(S("Disabled"))).Toggled) g->MultiDisabled = !g->MultiDisabled;
            }
            EndControls();
        }

        void BuildTreeSelectPage()
        {
            StoryHeader(S("PICKERS"), S("TreeSelect"),
                S("Hierarchical picker for choosing nested folders, routes, or taxonomy nodes."));

            BeginStage(S("ts_stage"));
            {
                UI::TreeSelect::Node nodes[c_treeCount] = {};
                for (u32 i = 0; i < c_treeCount; i++)
                    nodes[i] = { c_treeItems[i].Id, c_treeItems[i].ParentId, c_treeItems[i].HasChildren };
                const UI::TreeSelect::Params tp = { .Nodes = nodes, .NodeCount = c_treeCount, .LabelAt = TreeLabelAt };

                UI::BeginContainer(S("ts_wrap"), UI::ElementOptions{}.Width(UI::SizePixels(UI::Sp(320))));
                UI::TreeSelect::Build(S("stage_ts"), g->Tree, tp,
                    UI::TreeSelect::Options{}
                        .Width(UI::SizeFill())
                        .Placeholder(Label(S("Choose source file...")))
                        .Searchable()
                        .ShowPath()
                        .Clearable()
                        .SelectParents(!g->TreeLeafOnly)
                        .Disabled(g->TreeDisabled));
                UI::EndContainer();
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    if (UI::Toggle::Build(S("ctrl_ts_leaf"), g->TreeLeafOnly, Label(S("Leaf nodes only"))).Toggled) g->TreeLeafOnly = !g->TreeLeafOnly;
                    if (UI::Toggle::Build(S("ctrl_ts_dis"), g->TreeDisabled, Label(S("Disabled"))).Toggled) g->TreeDisabled = !g->TreeDisabled;
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildDateCalendarPage()
        {
            StoryHeader(S("PICKERS"), S("Date & Calendar"),
                S("Inline month calendar, single date popup, and start-to-end date range picker."));

            BeginStage(S("cal_stage"), 300);
            {
                if (g->DateMode == 0)
                {
                    const UI::Calendar::Result r = UI::Calendar::Build(S("stage_cal"), g->InlineCal, g->CalDate);
                    if (r.Changed) g->CalDate = r.Selected;
                }
                else if (g->DateMode == 1)
                {
                    UI::BeginContainer(S("dp_w"), UI::ElementOptions{}.Width(UI::SizePixels(UI::Sp(240))));
                    UI::DatePicker::Build(S("stage_dp"), g->DatePick, &g->SingleDate,
                        UI::DatePicker::Options{}.Format(UI::DatePicker::Format::Long).Width(UI::SizeFill()));
                    UI::EndContainer();
                }
                else
                {
                    UI::BeginContainer(S("dr_w"), UI::ElementOptions{}.Width(UI::SizePixels(UI::Sp(300))));
                    UI::DatePicker::BuildRange(S("stage_drp"), g->RangePick, &g->RangeVal,
                        UI::DatePicker::Options{}.Width(UI::SizeFill()));
                    UI::EndContainer();
                }
            }
            EndStage();

            BeginControls();
            {
                const SChar* modes[] = { S("Inline Calendar"), S("Date Picker"), S("Date Range") };
                const i32 pm = Segmented(S("ctrl_cal_mode"), modes, g->DateMode);
                if (pm >= 0) g->DateMode = pm;
            }
            EndControls();
        }

        void BuildTimePickerPage()
        {
            StoryHeader(S("PICKERS"), S("Time Picker"),
                S("Structured time picker supporting 12-hour and 24-hour clocks with configurable minute steps."));

            BeginStage(S("tp_stage"));
            {
                UI::BeginContainer(S("tp_wrap"), UI::ElementOptions{}.Width(UI::SizePixels(UI::Sp(220))));
                UI::TimePicker::Build(S("stage_tp"), g->TimePick, &g->TimeVal,
                    UI::TimePicker::Options{}.Width(UI::SizeFill()).Use12Hour(g->Time12h).MinuteStep(5));
                UI::EndContainer();
            }
            EndStage();

            BeginControls();
            {
                if (UI::Toggle::Build(S("ctrl_tp_12"), g->Time12h, Label(S("12-hour clock"))).Toggled) g->Time12h = !g->Time12h;
            }
            EndControls();
        }

        void BuildColorPickerPage()
        {
            StoryHeader(S("PICKERS"), S("Color Picker"),
                S("Interactive HSV color picker with alpha channel, hex editing, and quick swatch presets."));

            BeginStage(S("cp_stage"));
            {
                const Color presets[] = {
                    Color(0x63, 0x66, 0xF1), Color(0x3B, 0x82, 0xF6), Color(0x10, 0xB9, 0x81),
                    Color(0xF5, 0x9E, 0x0B), Color(0xEF, 0x44, 0x44), Color(0xEC, 0x48, 0x99),
                };
                UI::ColorPicker::Options opts = UI::ColorPicker::Options{}.Width(UI::SizePixels(UI::Sp(200)));
                if (g->ColorAlpha) opts = opts.ShowAlpha();
                if (g->ColorSwatches) opts = opts.Presets(presets, 6);
                UI::ColorPicker::Build(S("stage_cp"), g->ColorPick, &g->ColorVal, opts);
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    if (UI::Toggle::Build(S("ctrl_cp_alpha"), g->ColorAlpha, Label(S("Alpha channel"))).Toggled) g->ColorAlpha = !g->ColorAlpha;
                    if (UI::Toggle::Build(S("ctrl_cp_sw"), g->ColorSwatches, Label(S("Preset swatches"))).Toggled) g->ColorSwatches = !g->ColorSwatches;
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildPage(PageId page)
        {
            switch (page)
            {
                case PageId::ComboBox: BuildComboPage(); break;
                case PageId::MultiSelect: BuildMultiSelectPage(); break;
                case PageId::TreeSelect: BuildTreeSelectPage(); break;
                case PageId::DateCalendar: BuildDateCalendarPage(); break;
                case PageId::TimePicker: BuildTimePickerPage(); break;
                case PageId::ColorPicker: BuildColorPickerPage(); break;
                default: BuildComboPage(); break;
            }
        }

        void Shutdown()
        {
            UI::ComboBox::ReleaseState(g->Combo);
            UI::MultiSelect::ReleaseState(g->Multi);
            UI::TreeSelect::ReleaseState(g->Tree);
            UI::Calendar::ReleaseState(g->InlineCal);
            UI::DatePicker::ReleaseState(g->DatePick);
            UI::DatePicker::ReleaseState(g->RangePick);
            UI::TimePicker::ReleaseState(g->TimePick);
            UI::ColorPicker::ReleaseState(g->ColorPick);
        }
    }

    const DomainModule PickersModule = {
        .Initialize = Pickers::Initialize,
        .BuildPage = Pickers::BuildPage,
        .Shutdown = Pickers::Shutdown,
    };
}
