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

        SString TargetLabelAt(i64 idx, void*) { return Label(c_targets[idx]); }
        SString TreeLabelAt(i64 idx, void*) { return Label(c_treeItems[idx].Name); }

        struct State
        {
            UI::ComboBox::State* Combo = nullptr;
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
            UI::ComboBox::State* DateModePicker = nullptr;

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
            g->DateModePicker = MakeChoice();
            g->Combo = MakeChoice(1);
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
            StoryHeader(S("Single-select dropdown trigger anchored to a keyboard-navigable popup menu."));

            BeginPlayground(S("cb_stage"));
            {
                const SChar* items[] = { S("Direct3D 12"), S("Vulkan"), S("Metal"), S("Software Fallback") };
                UI::BeginContainer(S("cb_wrap"), PreviewWidth(280));
                DropdownChoice(S("stage_cb"), items, g->Combo, UI::ComboBox::TriggerOptions{}.Disabled(g->ComboDisabled), S("stage_cb_pop"));
                UI::EndContainer();
                UI::Text(S("cb_val"), Label(items[UI::ComboBox::SelectedIndex(g->Combo)]), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            BeginProperties();
            {
                ToggleProperty(S("ctrl_cb_dis"), S("Disabled"), g->ComboDisabled);
            }
            EndPlayground();
        }

        void BuildMultiSelectPage()
        {
            StoryHeader(S("Filterable multi-option dropdown rendering selected items as removable chips."));

            BeginPlayground(S("ms_stage"));
            {
                const UI::MultiSelect::Params mp = { .ItemCount = 6, .LabelAt = TargetLabelAt, .ShowSelectAll = true };
                UI::BeginContainer(S("ms_wrap"), PreviewWidth(380));
                UI::MultiSelect::BuildTrigger(S("stage_ms"), g->Multi, mp,
                    UI::MultiSelect::Options{}
                        .Width(UI::SizeFill())
                        .Placeholder(Label(S("Select build targets...")))
                        .Clearable()
                        .MaxVisibleChips(3)
                        .Disabled(g->MultiDisabled));
                UI::MultiSelect::Begin(S("stage_ms_flyout"), g->Multi, UI::ListPopupOptions{}.Searchable());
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
            BeginProperties();
            {
                ToggleProperty(S("ctrl_ms_dis"), S("Disabled"), g->MultiDisabled);
            }
            EndPlayground();
        }

        void BuildTreeSelectPage()
        {
            StoryHeader(S("Hierarchical picker for choosing nested folders, routes, or taxonomy nodes."));

            BeginPlayground(S("ts_stage"));
            {
                UI::TreeSelect::Node nodes[c_treeCount] = {};
                for (u32 i = 0; i < c_treeCount; i++)
                    nodes[i] = { c_treeItems[i].Id, c_treeItems[i].ParentId, c_treeItems[i].HasChildren };
                const UI::TreeSelect::Params tp = { .Nodes = nodes, .NodeCount = c_treeCount, .LabelAt = TreeLabelAt };

                UI::BeginContainer(S("ts_wrap"), PreviewWidth(320));
                UI::TreeSelect::Build(S("stage_ts"), g->Tree, tp,
                    UI::TreeSelect::Options{}
                        .Width(UI::SizeFill())
                        .Placeholder(Label(S("Choose source file...")))
                        .ShowPath()
                        .Clearable()
                        .SelectParents(!g->TreeLeafOnly)
                        .Disabled(g->TreeDisabled), UI::ListPopupOptions{}.Searchable());
                UI::EndContainer();
            }
            BeginProperties();
            {
                ToggleProperty(S("ctrl_ts_leaf"), S("Leaf nodes only"), g->TreeLeafOnly);
                ToggleProperty(S("ctrl_ts_dis"), S("Disabled"), g->TreeDisabled);
            }
            EndPlayground();
        }

        void BuildDateCalendarPage()
        {
            StoryHeader(S("Inline month calendar, single date popup, and start-to-end date range picker."));

            BeginPlayground(S("cal_stage"), 300);
            {
                const auto mode = UI::ComboBox::SelectedIndex(g->DateModePicker);
                if (mode == 0)
                {
                    const UI::Calendar::Result r = UI::Calendar::Build(S("stage_cal"), g->InlineCal, g->CalDate);
                    if (r.Changed) g->CalDate = r.Selected;
                }
                else if (mode == 1)
                {
                    UI::BeginContainer(S("dp_w"), PreviewWidth(240));
                    UI::DatePicker::Build(S("stage_dp"), g->DatePick, &g->SingleDate,
                        UI::DatePicker::Options{}.Format(UI::DatePicker::Format::Long).Width(UI::SizeFill()));
                    UI::EndContainer();
                }
                else
                {
                    UI::BeginContainer(S("dr_w"), PreviewWidth(300));
                    UI::DatePicker::BuildRange(S("stage_drp"), g->RangePick, &g->RangeVal,
                        UI::DatePicker::Options{}.Width(UI::SizeFill()));
                    UI::EndContainer();
                }
            }
            BeginProperties();
            {
                const SChar* modes[] = { S("Inline Calendar"), S("Date Picker"), S("Date Range") };
                ChoiceProperty(S("ctrl_cal_mode"), S("Mode"), modes, g->DateModePicker);
            }
            EndPlayground();
        }

        void BuildTimePickerPage()
        {
            StoryHeader(S("Structured time picker supporting 12-hour and 24-hour clocks with configurable minute steps."));

            BeginPlayground(S("tp_stage"));
            {
                UI::BeginContainer(S("tp_wrap"), PreviewWidth(220));
                UI::TimePicker::Build(S("stage_tp"), g->TimePick, &g->TimeVal,
                    UI::TimePicker::Options{}.Width(UI::SizeFill()).Use12Hour(g->Time12h).MinuteStep(5));
                UI::EndContainer();
            }
            BeginProperties();
            {
                ToggleProperty(S("ctrl_tp_12"), S("12-hour clock"), g->Time12h);
            }
            EndPlayground();
        }

        void BuildColorPickerPage()
        {
            StoryHeader(S("Interactive HSV color picker with alpha channel, hex editing, and quick swatch presets."));

            BeginPlayground(S("cp_stage"));
            {
                const Color presets[] = {
                    Color(0x63, 0x66, 0xF1), Color(0x3B, 0x82, 0xF6), Color(0x10, 0xB9, 0x81),
                    Color(0xF5, 0x9E, 0x0B), Color(0xEF, 0x44, 0x44), Color(0xEC, 0x48, 0x99),
                };
                auto opts = UI::ColorPicker::Options{}.Width(UI::SizePixels(UI::Sp(200))).ShowAlpha(g->ColorAlpha);
                if (g->ColorSwatches) opts.Presets(presets, 6);
                UI::ColorPicker::Build(S("stage_cp"), g->ColorPick, &g->ColorVal, opts);
            }
            BeginProperties();
            {
                ToggleProperty(S("ctrl_cp_alpha"), S("Alpha channel"), g->ColorAlpha);
                ToggleProperty(S("ctrl_cp_sw"), S("Preset swatches"), g->ColorSwatches);
            }
            EndPlayground();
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
                default: S_FAIL(S("Unknown Pickers example"));
            }
        }

        void Shutdown()
        {
            UI::ComboBox::ReleaseState(g->DateModePicker);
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
