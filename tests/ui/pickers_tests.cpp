#include "tests/ui/support.h"
#include "loopui/ui/components/controls/calendar.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/pickers/color_picker.h"
#include "loopui/ui/components/composites/pickers/combo_box.h"
#include "loopui/ui/components/composites/pickers/date_picker.h"
#include "loopui/ui/components/composites/pickers/multi_select.h"
#include "loopui/ui/components/composites/pickers/time_picker.h"
#include "loopui/ui/components/composites/pickers/tree_select.h"
#include "loopui/ui/components/controls/text_editor.h"

namespace UiTests
{
    struct ComboBoxHiddenTriggerApp
    {
        static inline UI::ComboBox::State* Combo = nullptr;
        static inline u32 OpenFrames = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Combo = UI::ComboBox::MakeState();
            OpenFrames = 0;
        }

        static void Shutdown() { UI::ComboBox::ReleaseState(Combo); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            if (OpenFrames < 2)
            {
                UI::ComboBox::BuildTrigger(S("combo"), Combo, { .ItemCount = 3 },
                    UI::ComboBox::TriggerOptions{}.SelectedLabel(SString_Literal(frame, S("Apple"))));
            }
            if (UI::ComboBox::IsOpen(Combo)) OpenFrames++;
            UI::ComboBox::Begin(S("combo_popup"), Combo);
            if (UI::ComboBox::AcceptsContent(Combo))
            {
                for (i64 i = UI::ComboBox::FirstVisibleRow(Combo); i < UI::ComboBox::LastVisibleRow(Combo) && i < 3; i++)
                    UI::ComboBox::BuildItem(Combo, i, SString_Literal(frame, S("Fruit")));
            }
            UI::ComboBox::End(Combo);
        }
    };

    void ComboBox_RemovedTrigger_ClearsFilterAndCursor()
    {
        Session* app = OpenFor<ComboBoxHiddenTriggerApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        DO(engine, "click combo --wait");
        DO(engine, "step 4");
        DO(engine, "assert combo missing");
        CHECK(UI::ComboBox::FilteredCount(ComboBoxHiddenTriggerApp::Combo) == 0);
        CHECK(UI::ComboBox::ItemIndex(ComboBoxHiddenTriggerApp::Combo, 0) == -1);
        CHECK(UI::ComboBox::CursorIndex(ComboBoxHiddenTriggerApp::Combo) == -1);
        DO(engine, "query --type flyout");
        Close(app);
    }

    struct PickerRangeSelectionApp
    {
        static constexpr const SChar* c_fruits[] = { S("Apple"), S("Apricot"), S("Banana"), S("Blueberry"), S("Cherry") };
        static inline UI::ComboBox::State* Combo = nullptr;
        static inline UI::Calendar::State* RangeCal = nullptr;
        static inline UI::DatePicker::State* RangePicker = nullptr;
        static inline UI::DatePicker::State* ErrDate = nullptr;
        static inline UI::TimePicker::State* WarnTime = nullptr;
        static inline UI::ColorPicker::State* OkColor = nullptr;
        static inline UI::TextEditor::State* ErrEditor = nullptr;
        static inline UI::Calendar::DateRange CalRange = {};
        static inline UI::Calendar::DateRange PickerRange = {};
        static inline UI::Calendar::Date ErrDateVal = { 2024, 5, 17 };
        static inline UI::TimePicker::TimeOfDay WarnTimeVal = { 9, 30 };
        static inline Color OkColorVal = Color(0x0090FF);
        static inline bool RowDisabled = false;
        static inline bool ComboCleared = false;
        static inline i64 ComboLastFiltered = -1;

        static SString FruitAt(i64 index, void*) { return SString_FromCStr(UI::GetArena(), c_fruits[index]); }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Combo = UI::ComboBox::MakeState();
            UI::ComboBox::SetSelectedIndex(Combo, 2);
            RangeCal = UI::Calendar::MakeState();
            UI::Calendar::SetCursor(RangeCal, { 2024, 5, 10 });
            RangePicker = UI::DatePicker::MakeState();
            ErrDate = UI::DatePicker::MakeState();
            WarnTime = UI::TimePicker::MakeState();
            OkColor = UI::ColorPicker::MakeState();
            ErrEditor = UI::TextEditor::MakeState(256);
            CalRange = {};
            PickerRange = { { 2024, 5, 10 }, {} };
            ErrDateVal = { 2024, 5, 17 };
            WarnTimeVal = { 9, 30 };
            OkColorVal = Color(0x0090FF);
            RowDisabled = false;
            ComboCleared = false;
            ComboLastFiltered = -1;
        }

        static void Shutdown()
        {
            UI::ComboBox::ReleaseState(Combo);
            UI::Calendar::ReleaseState(RangeCal);
            UI::DatePicker::ReleaseState(RangePicker);
            UI::DatePicker::ReleaseState(ErrDate);
            UI::TimePicker::ReleaseState(WarnTime);
            UI::ColorPicker::ReleaseState(OkColor);
            UI::TextEditor::ReleaseState(ErrEditor);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(16)).Gap(10));
            {
                UI::BeginContainer(S("row"), UI::ElementOptions{}.Row().Gap(10).AlignItems(UI::AlignItems::Center).Disabled(RowDisabled));
                {
                    const i64 sel = UI::ComboBox::SelectedIndex(Combo);
                    const SString selLabel = sel >= 0 ? SString_FromCStr(frame, c_fruits[sel]) : SString{};
                    UI::ComboBox::Params cbParams = { .ItemCount = 5, .LabelAt = FruitAt };
                    UI::ComboBox::BuildTrigger(S("cb"), Combo, cbParams,
                        UI::ComboBox::TriggerOptions{}
                            .Width(UI::SizePixels(180))
                            .SelectedLabel(selLabel)
                            .Placeholder(SString_Literal(frame, S("Pick fruit")))
                            .Clearable()
                            .Status(UI::ValidationState::Error));
                    UI::ComboBox::Begin(S("cb_popup"), Combo,
                        UI::ListPopupOptions{}.MaxRows(5).Searchable().SearchPlaceholder(S("Filter fruits...")));
                    if (UI::ComboBox::AcceptsContent(Combo))
                    {
                        ComboLastFiltered = UI::ComboBox::FilteredCount(Combo);
                        for (i64 row = UI::ComboBox::FirstVisibleRow(Combo); row < UI::ComboBox::LastVisibleRow(Combo); ++row)
                        {
                            const i64 idx = UI::ComboBox::ItemIndex(Combo, row);
                            if (idx >= 0) UI::ComboBox::BuildItem(Combo, row, SString_FromCStr(frame, c_fruits[idx]));
                        }
                    }
                    const UI::ComboBox::Result cbRes = UI::ComboBox::End(Combo);
                    if (cbRes.Cleared) ComboCleared = true;

                    UI::DatePicker::BuildRange(S("dp_range"), RangePicker, &PickerRange,
                        UI::DatePicker::Options{}.Placeholder(SString_Literal(frame, S("Pick range"))).Status(UI::ValidationState::Success));
                    UI::DatePicker::Build(S("dp_err"), ErrDate, &ErrDateVal, UI::DatePicker::Options{}.Status(UI::ValidationState::Error));
                    UI::TimePicker::Build(S("tp_warn"), WarnTime, &WarnTimeVal, UI::TimePicker::Options{}.Status(UI::ValidationState::Warning));
                    UI::ColorPicker::Build(S("cp_ok"), OkColor, &OkColorVal, UI::ColorPicker::Options{}.Status(UI::ValidationState::Success));
                }
                UI::EndContainer();

                UI::BeginContainer(S("row2"), UI::ElementOptions{}.Row().Gap(12).AlignItems(UI::AlignItems::Start));
                {
                    UI::Calendar::BuildRange(S("range_cal"), RangeCal, &CalRange);
                    UI::TextEditor::Build(S("ed_err"), ErrEditor,
                        UI::TextEditor::Options{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(80)).Status(UI::ValidationState::Error));
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    static void CheckDateRangeNormalization()
    {
        const UI::Calendar::DateRange reversed = { { 2024, 5, 20 }, { 2024, 5, 10 } };
        const UI::Calendar::DateRange normalized = UI::Calendar::Normalize(reversed);
        CHECK(normalized.Start == (UI::Calendar::Date{ 2024, 5, 10 }) && normalized.End == (UI::Calendar::Date{ 2024, 5, 20 }));
        CHECK(UI::Calendar::IsComplete(normalized));
        CHECK(!UI::Calendar::IsComplete({ { 2024, 5, 10 }, {} }));
    }

    void ComboBox_ParentDisabled_ClosesPopupWithoutSelecting()
    {
        using App = PickerRangeSelectionApp;
        Session* app = OpenFor<App>({ 960, 640 });
        DO(app->Engine, "click cb --wait");
        DO(app->Engine, "type __cb_search blu --wait");
        App::RowDisabled = true;
        DO(app->Engine, "key enter --wait");
        DO(app->Engine, "assert cb expanded == false");
        DO(app->Engine, "assert cb selectedIndex == 2");
        DO(app->Engine, "assert cb state.keyboardFocus == none");
        CHECK(SString_IsEmpty(UI::ComboBox::SearchText(App::Combo)));
        Close(app);
    }

    static void CheckPickerValidation(Automation::Engine* engine)
    {
        DO(engine, "assert cb status == error");
        DO(engine, "assert dp_range status == success");
        DO(engine, "assert dp_err status == error");
        DO(engine, "assert tp_warn status == warning");
        DO(engine, "assert cp_ok status == success");
        DO(engine, "assert ed_err status == error");
    }

    static void CheckComboBoxSearchAndClear(Automation::Engine* engine)
    {
        DO(engine, "assert cb selectedIndex == 2");
        DO(engine, "click --in cb __clear --wait");
        DO(engine, "assert cb selectedIndex == -1");
        DO(engine, "assert cb expanded == false");
        CHECK(PickerRangeSelectionApp::ComboCleared);

        DO(engine, "click cb --wait");
        DO(engine, "assert cb expanded == true");
        DO(engine, "type __cb_search blu --wait");
        CHECK(PickerRangeSelectionApp::ComboLastFiltered == 1);
        CHECK(UI::ComboBox::FilteredCount(PickerRangeSelectionApp::Combo) == 1);
        CHECK(UI::ComboBox::ItemIndex(PickerRangeSelectionApp::Combo, 0) == 3);
        CHECK(UI::ComboBox::ItemIndex(PickerRangeSelectionApp::Combo, 1) == -1);
        DO(engine, "key enter --wait");
        DO(engine, "assert cb expanded == false");
        DO(engine, "assert cb selectedIndex == 3");
        CHECK(SString_IsEmpty(UI::ComboBox::SearchText(PickerRangeSelectionApp::Combo)));

        DO(engine, "click cb --wait");
        DO(engine, "key escape --wait");
        DO(engine, "key delete --wait");
        DO(engine, "assert cb selectedIndex == -1");

        DO(engine, "click cb --wait");
        DO(engine, "type __cb_search zzz --wait");
        DO(engine, "assert __cb_empty");
        CHECK(UI::ComboBox::FilteredCount(PickerRangeSelectionApp::Combo) == 0);
        CHECK(UI::ComboBox::ItemIndex(PickerRangeSelectionApp::Combo, 0) == -1);

        DO(engine, "pointer move 2,2");
        DO(engine, "pointer down 2,2");
        DO(engine, "pointer up 2,2");
        DO(engine, "wait");
        DO(engine, "assert cb expanded == false");
        CHECK(SString_IsEmpty(UI::ComboBox::SearchText(PickerRangeSelectionApp::Combo)));
        DO(engine, "click cb --wait");
        CHECK(UI::ComboBox::FilteredCount(PickerRangeSelectionApp::Combo) == 5);

        DO(engine, "prefer motion full");
        DO(engine, "type __cb_search zzz --wait");
        DO(engine, "assert __cb_empty");
        DO(engine, "pointer move 2,2");
        DO(engine, "pointer down 2,2");
        DO(engine, "pointer up 2,2");
        DO(engine, "step 1");
        CHECK(!SString_IsEmpty(UI::ComboBox::SearchText(PickerRangeSelectionApp::Combo)));
        UI::ComboBox::Open(PickerRangeSelectionApp::Combo);
        DO(engine, "wait");
        CHECK(SString_IsEmpty(UI::ComboBox::SearchText(PickerRangeSelectionApp::Combo)));
        CHECK(UI::ComboBox::FilteredCount(PickerRangeSelectionApp::Combo) == 5);
        DO(engine, "prefer motion reduced");
        DO(engine, "key escape --wait");
    }

    static void CheckDateRangeSelection(Automation::Engine* engine)
    {
        DO(engine, "click range_cal:20240518 --wait");
        CHECK(PickerRangeSelectionApp::CalRange.Start == (UI::Calendar::Date{ 2024, 5, 18 }) && !UI::Calendar::IsValid(PickerRangeSelectionApp::CalRange.End));
        DO(engine, "click range_cal:20240512 --wait");
        CHECK(PickerRangeSelectionApp::CalRange.Start == (UI::Calendar::Date{ 2024, 5, 12 }) && PickerRangeSelectionApp::CalRange.End == (UI::Calendar::Date{ 2024, 5, 18 }));
        DO(engine, "assert range_cal:20240512 selected == true");
        DO(engine, "assert range_cal:20240515 inRange == true");
        DO(engine, "assert range_cal:20240515 selected == false");
        DO(engine, "assert range_cal:20240518 selected == true");
        DO(engine, "assert range_cal:20240520 inRange == false");
        const auto* calendar = SingleResult(DO(engine, "query range_cal --interactive --depth 0"));
        CHECK(IsText(Json::Get(calendar, S("month")), S("2024-05")));
        CHECK(IsText(Json::Get(calendar, S("selected")), S("2024-05-12")));
        CHECK(IsText(Json::Get(calendar, S("selectedEnd")), S("2024-05-18")));

        DO(engine, "click range_cal:20240522 --wait");
        CHECK(PickerRangeSelectionApp::CalRange.Start == (UI::Calendar::Date{ 2024, 5, 22 }) && !UI::Calendar::IsValid(PickerRangeSelectionApp::CalRange.End));

        DO(engine, "click dp_range --wait");
        DO(engine, "assert dp_range expanded == true");
        DO(engine, "click dp_range_calendar:20240514 --wait");
        DO(engine, "assert dp_range expanded == false");
        DO(engine, "assert dp_range start == 2024-05-10");
        DO(engine, "assert dp_range end == 2024-05-14");
        const auto* range = SingleResult(DO(engine, "query dp_range --interactive --depth 0"));
        CHECK(IsText(Json::Get(range, S("start")), S("2024-05-10")));
        CHECK(IsText(Json::Get(range, S("end")), S("2024-05-14")));
        CHECK(!Json::AsBool(Json::Get(range, S("expanded")), true));
        DO(engine, "key delete --wait");
        DO(engine, "assert dp_range start == null");
        DO(engine, "assert dp_range end == null");
    }

    void Pickers_FilterAndRangeEdits_ResetSearchAndNormalizeDates()
    {
        CheckDateRangeNormalization();
        Session* app = OpenFor<PickerRangeSelectionApp>({ 960, 640 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");

        CheckPickerValidation(engine);
        CheckComboBoxSearchAndClear(engine);
        CheckDateRangeSelection(engine);
        Close(app);
    }

    struct PickerVirtualizationApp
    {
        static inline UI::MultiSelect::State* Multi;
        static inline UI::TreeSelect::State* Tree;
        static inline UI::TreeSelect::Node Nodes[70];
        static inline u64 Labels;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Multi = UI::MultiSelect::MakeState();
            Tree = UI::TreeSelect::MakeState();

            for (u64 id = 1; id <= 70; ++id) Nodes[70 - id] = { id, id - 1, id < 70 };
            UI::TreeSelect::ExpandAll(Tree);
        }

        static void Shutdown()
        {
            UI::MultiSelect::ReleaseState(Multi);
            UI::TreeSelect::ReleaseState(Tree);
        }

        static SString LabelAt(i64 i, void*)
        {
            ++Labels;
            return i == 0 ? SString_Literal(UI::GetArena(), S("Leaf")) : SString_Literal(UI::GetArena(), S("Entry"));
        }

        static void Build()
        {
            using namespace UI;
            Labels = 0;
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()));
            const auto popup = ListPopupOptions{}.MaxRows(5).Searchable();
            MultiSelect::Build(S("multi"), Multi, { .ItemCount = 10000, .LabelAt = LabelAt }, {}, popup);
            TreeSelect::Build(S("tree"), Tree, { .Nodes = Nodes, .NodeCount = 70, .LabelAt = LabelAt }, {}, popup);
            EndContainer();
        }
    };

    void Picker_VirtualizedRows_RequestOnlyVisibleLabels()
    {
        Session* app = OpenFor<PickerVirtualizationApp>();
        auto* engine = app->Engine;
        auto checkRange = [&](const SChar* query, bool scrolled) {
            const u64 first = QueryNumber(engine, query, { S("data"), S("firstVisibleRow") });
            const u64 last = QueryNumber(engine, query, { S("data"), S("lastVisibleRow") });
            CHECK((scrolled ? first > 0 : first == 0) && first < last && last < 70);
            CHECK(PickerVirtualizationApp::Labels == last - first);
        };
        DO(engine, "wait");
        DO(engine, "click multi --wait");
        checkRange(S("query __ms_list --fields data"), false);
        const auto popup = QueryBox(engine, S("multi_flyout"));
        const auto row = QueryBox(engine, S("__row:1"));
        CHECK(popup.Height == 2 * (row.X - popup.X) + 5 * row.Height + QueryBox(engine, S("__ms_search")).Height);
        DO(engine, "scroll __ms_list --by 0,500 --wait");
        checkRange(S("query __ms_list --fields data"), true);
        DO(engine, "key Escape --wait");
        DO(engine, "click tree --wait");
        checkRange(S("query __ts_tree --fields data"), false);
        CHECK(QueryBox(engine, S("tree_flyout")).Height == popup.Height);
        DO(engine, "type __ts_search Leaf --wait");
        DO(engine, "assert __ts_tree count == 70");

        auto* nodes = PickerVirtualizationApp::Nodes;
        const auto parent = nodes[1];
        nodes[1] = nodes[2];
        nodes[2] = parent;
        DO(engine, "step 2");
        DO(engine, "assert __ts_tree count == 70");
        DO(engine, "type __ts_search Missing --wait");
        DO(engine, "assert __ts_empty");
        UI::TreeSelect::ClearSearch(PickerVirtualizationApp::Tree);
        DO(engine, "step 2");
        DO(engine, "assert __ts_tree count == 70");
        Close(app);
    }

    struct PickerSelectionApp
    {
        static constexpr const SChar* c_fruits[5] = { S("Apple"), S("Apricot"), S("Banana"), S("Cherry"), S("Date") };
        static constexpr UI::TreeSelect::Node c_nodes[4] = {
            { 1, 0, true },
            { 2, 1, true },
            { 3, 2, false },
            { 4, 0, false },
        };
        static constexpr const SChar* c_nodeLabels[4] = { S("Engineering"), S("Platform"), S("UI"), S("Design") };

        static inline UI::MultiSelect::State* Multi = nullptr;
        static inline UI::TreeSelect::State* Tree = nullptr;
        static inline bool SelectParents = false;
        static inline bool ReleaseMidFrame = false;
        static inline bool Alive = true;

        static SString FruitAt(i64 i, void*) { return SString_FromCStr(UI::GetArena(), c_fruits[i]); }
        static SString NodeLabelAt(i64 i, void*) { return SString_FromCStr(UI::GetArena(), c_nodeLabels[i]); }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Multi = UI::MultiSelect::MakeState();
            Tree = UI::TreeSelect::MakeState();
            SelectParents = false;
            ReleaseMidFrame = false;
            Alive = true;
        }

        static void ReleaseAll()
        {
            if (!Alive) return;
            Alive = false;
            UI::MultiSelect::ReleaseState(Multi);
            Multi = nullptr;
            UI::TreeSelect::ReleaseState(Tree);
            Tree = nullptr;
        }

        static void Shutdown() { ReleaseAll(); }

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(16)).Gap(16));
            if (Alive)
            {
                MultiSelect::Params mp = { .ItemCount = 5, .LabelAt = FruitAt, .ShowSelectAll = true };
                MultiSelect::Build(S("fruits"), Multi, mp,
                    MultiSelect::Options{}
                        .Width(SizePixels(280))
                        .Placeholder(SString_Literal(arena, S("Pick fruits")))
                        .MaxVisibleChips(2)
                        .Clearable(), ListPopupOptions{}.Searchable());

                TreeSelect::Params tp = { .Nodes = c_nodes, .NodeCount = 4, .LabelAt = NodeLabelAt };
                TreeSelect::Build(S("org"), Tree, tp,
                    TreeSelect::Options{}
                        .Width(SizePixels(280))
                        .Placeholder(SString_Literal(arena, S("Pick team")))
                        .Clearable()
                        .ShowPath()
                        .SelectParents(SelectParents), ListPopupOptions{}.Searchable());

                if (ReleaseMidFrame) ReleaseAll();
            }
            EndContainer();
        }
    };

    void MultiSelect_DeselectAfterSelectAll_KeepsOtherItems()
    {
        constexpr i64 c_count = 200;
        Session* app = OpenFor<PickerSelectionApp>();
        UI::MultiSelect::State* multi = PickerSelectionApp::Multi;
        UI::MultiSelect::SelectAll(multi, c_count);
        for (i64 i = 0; i < c_count; i += 3) UI::MultiSelect::SetSelected(multi, i, false);
        i64 wrong = 0;
        for (i64 i = 0; i < c_count; ++i) wrong += UI::MultiSelect::IsSelected(multi, i) != (i % 3 != 0);
        CHECK(wrong == 0);
        Close(app);
    }

    void MultiSelectAndTreeSelect_FilteredSelection_UpdatesChipsAndRevealsLeaves()
    {
        Session* app = OpenFor<PickerSelectionApp>({ 700, 520 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");

        const u64 fruitsHeightEmpty = QueryBorderDim(engine, S("fruits"), S("height"));
        DO(engine, "click fruits --wait");
        DO(engine, "assert fruits expanded == true");
        const auto flyout = QueryBox(engine, S("fruits_flyout"));
        const auto row = QueryBox(engine, S("__row:1"));
        CHECK(flyout.Height == 2 * (row.X - flyout.X) + 5 * row.Height
            + QueryBox(engine, S("__ms_search")).Height + QueryBox(engine, S("__ms_actions")).Height);
        DO(engine, "click __row:1 --in fruits_flyout --wait");
        DO(engine, "click __row:3 --in fruits_flyout --wait");
        DO(engine, "click __row:4 --in fruits_flyout --wait");
        DO(engine, "assert fruits expanded == true");
        CHECK(UI::MultiSelect::SelectionCount(PickerSelectionApp::Multi) == 3);
        CHECK(UI::MultiSelect::IsSelected(PickerSelectionApp::Multi, 0));
        CHECK(UI::MultiSelect::IsSelected(PickerSelectionApp::Multi, 2));
        CHECK(UI::MultiSelect::IsSelected(PickerSelectionApp::Multi, 3));
        DO(engine, "assert __more label == \"+1\"");
        CHECK(QueryBorderDim(engine, S("fruits"), S("height")) == fruitsHeightEmpty);

        DO(engine, "type __ms_search Date --wait");
        CHECK(QueryBox(engine, S("fruits_flyout")).Height == flyout.Height);
        DO(engine, "key Enter --wait");
        CHECK(UI::MultiSelect::IsSelected(PickerSelectionApp::Multi, 4));
        CHECK(UI::MultiSelect::SelectionCount(PickerSelectionApp::Multi) == 4);

        DO(engine, "click __select_all --in fruits_flyout --wait");
        CHECK(UI::MultiSelect::SelectionCount(PickerSelectionApp::Multi) == 5);
        DO(engine, "key Escape --wait");
        DO(engine, "assert fruits expanded == false");
        CHECK(SString_IsEmpty(UI::MultiSelect::SearchText(PickerSelectionApp::Multi)));

        DO(engine, "click --path root/fruits/__chips/__chip:0/__remove --wait");
        CHECK(!UI::MultiSelect::IsSelected(PickerSelectionApp::Multi, 0));
        CHECK(UI::MultiSelect::SelectionCount(PickerSelectionApp::Multi) == 4);
        DO(engine, "assert fruits expanded == false");

        DO(engine, "click __clear --in fruits --wait");
        CHECK(UI::MultiSelect::SelectionCount(PickerSelectionApp::Multi) == 0);

        DO(engine, "click org --wait");
        DO(engine, "assert org expanded == true");
        DO(engine, "click __row:1 --in org_flyout --wait");
        DO(engine, "assert org expanded == true");
        CHECK(UI::TreeSelect::IsExpanded(PickerSelectionApp::Tree, 1));
        CHECK(UI::TreeSelect::SelectedNodeID(PickerSelectionApp::Tree) == 0);

        DO(engine, "type __ts_search UI --wait");
        DO(engine, "click __row:3 --in org_flyout --wait");
        CHECK(UI::TreeSelect::SelectedNodeID(PickerSelectionApp::Tree) == 3);
        DO(engine, "assert org expanded == false");
        DO(engine, "assert org selectedLabel == \"Engineering / Platform / UI\"");
        const u64 orgRight = QueryBorderDim(engine, S("org"), S("x"))
            + QueryBorderDim(engine, S("org"), S("width"));
        const u64 chevronRight = QueryNumber(engine, S("query --path root/org/__icon --fields geometry.border"), { S("geometry"), S("border"), S("x") })
            + QueryNumber(engine, S("query --path root/org/__icon --fields geometry.border"), { S("geometry"), S("border"), S("width") });
        CHECK(chevronRight <= orgRight);

        DO(engine, "click __clear --in org --wait");
        CHECK(UI::TreeSelect::SelectedNodeID(PickerSelectionApp::Tree) == 0);

        UI::MultiSelect::Open(PickerSelectionApp::Multi);
        UI::TreeSelect::Open(PickerSelectionApp::Tree);
        DO(engine, "step 2");
        PickerSelectionApp::ReleaseMidFrame = true;
        DO(engine, "step 3");
        CHECK(!PickerSelectionApp::Alive);

        Close(app);
    }
}
