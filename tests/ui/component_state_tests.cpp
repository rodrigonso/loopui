#include "tests/ui/support.h"
#include "loopui/platform/http/http.h"
#include "loopui/ui/components/controls/accordion.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/components/controls/calendar.h"
#include "loopui/ui/components/composites/collections/table_view.h"
#include "loopui/ui/components/composites/collections/tree_view.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/pickers/color_picker.h"
#include "loopui/ui/components/composites/pickers/combo_box.h"
#include "loopui/ui/components/composites/pickers/date_picker.h"
#include "loopui/ui/components/composites/pickers/time_picker.h"
#include "loopui/ui/components/composites/overlays/dropdown_menu.h"
#include "loopui/ui/components/composites/overlays/menu_bar.h"
#include "loopui/ui/components/composites/overlays/modal.h"
#include "loopui/ui/components/composites/tabs/tabs.h"
#include "loopui/ui/components/composites/fields/tag_input.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/composites/overlays/toast.h"
#include "loopui/ui/input/actions.h"
#include <type_traits>

namespace UiTests
{
    struct ComponentStateMutationApp
    {
        enum class Phase : u8 { Steady, ReleaseInBuild, Recreate, ReleaseInEnd };
        static inline Phase Current = Phase::Steady;
        static inline UI::TextInput::State* Input = nullptr;
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline UI::RichText::State* Rich = nullptr;
        static inline UI::TableView::State* Table = nullptr;
        static inline UI::TreeView::State* Tree = nullptr;
        static inline UI::Toast::State* Toasts = nullptr;
        static inline UI::TagInput::State* Tags = nullptr;
        static inline UI::Modal::State* Dialog = nullptr;
        static inline UI::DropdownMenu::State* Menu = nullptr;
        static inline UI::Tabs::State* Strip = nullptr;
        static inline bool MutateAfterBuild = false;

        static void CreateAll()
        {
            Input = UI::TextInput::MakeState(64);
            UI::TextInput::SetText(Input, S("hello"), 5);
            Editor = UI::TextEditor::MakeState(256);
            UI::TextEditor::SetText(Editor, S("line 1\nline 2"), 13);
            Rich = UI::RichText::MakeState();
            const UI::RichText::Span span = { .Start = 0, .Length = 6, .FontStyle = Renderer::FontStyle_Bold };
            {
                const SArenaTemp tmp = SArena_BeginScratch();
                UI::RichText::Set(Rich, SString_Literal(tmp.Arena, S("styled text")), &span, 1);
                Table = UI::TableView::MakeState();
                Tree = UI::TreeView::MakeState();
                Toasts = UI::Toast::MakeState(4);
                UI::Toast::Params tp = {};
                tp.Title = SString_Literal(tmp.Arena, S("Notice"));
                tp.DurationMs = 0;
                UI::Toast::Show(Toasts, tp);
                SArena_EndScratch(tmp);
            }
            Tags = UI::TagInput::MakeState(8, 32);
            UI::TagInput::Add(Tags, S("alpha"), 5);
            Dialog = UI::Modal::MakeState();
            UI::Modal::Open(Dialog);
            Menu = UI::DropdownMenu::MakeState();
            Strip = UI::Tabs::MakeState();
        }

        static void ReleaseAll()
        {
            if (Input) { UI::TextInput::ReleaseState(Input); Input = nullptr; }
            if (Editor) { UI::TextEditor::ReleaseState(Editor); Editor = nullptr; }
            if (Rich) { UI::RichText::ReleaseState(Rich); Rich = nullptr; }
            if (Table) { UI::TableView::ReleaseState(Table); Table = nullptr; }
            if (Tree) { UI::TreeView::ReleaseState(Tree); Tree = nullptr; }
            if (Toasts) { UI::Toast::ReleaseState(Toasts); Toasts = nullptr; }
            if (Tags) { UI::TagInput::ReleaseState(Tags); Tags = nullptr; }
            if (Dialog) { UI::Modal::ReleaseState(Dialog); Dialog = nullptr; }
            if (Menu) { UI::DropdownMenu::ReleaseState(Menu); Menu = nullptr; }
            if (Strip) { UI::Tabs::ReleaseState(Strip); Strip = nullptr; }
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Current = Phase::Steady;
            MutateAfterBuild = false;
            CreateAll();
        }

        static void Shutdown() { ReleaseAll(); }

        static void Build()
        {
            if (Current == Phase::Recreate)
            {
                CreateAll();
                Current = Phase::Steady;
            }

            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(4));
            {
                if (Input) UI::TextInput::Build(S("sf_input"), Input, UI::TextInput::Options{}.Width(UI::SizePixels(180)));
                if (Editor) UI::TextEditor::Build(S("sf_editor"), Editor, UI::TextEditor::Options{}.Width(UI::SizePixels(180)).Height(UI::SizePixels(60)));
                if (Rich) UI::RichText::Build(S("sf_rich"), Rich, UI::RichText::Options{}.Width(UI::SizePixels(180)));
                if (Tags) UI::TagInput::Build(S("sf_tags"), Tags, UI::TagInput::Options{}.Width(UI::SizePixels(180)));

                if (Table)
                {
                    static const u64 rowIDs[2] = { 1, 2 };
                    UI::TableView::Column col = {};
                    col.Header = S("Col");
                    UI::TableView::Params params = {};
                    params.ItemCount = 2;
                    params.RowIDs = rowIDs;
                    params.RowHeight = 24;
                    params.Columns = &col;
                    params.ColumnCount = 1;
                    UI::TableView::Begin(S("sf_table"), Table, params, UI::TableView::Options{}.Width(UI::SizePixels(180)).Height(UI::SizePixels(60)));
                    for (i64 row = UI::TableView::FirstVisibleRow(Table); row < UI::TableView::LastVisibleRow(Table); ++row)
                    {
                        UI::TableView::BeginRow(Table, row, rowIDs[row]);
                        UI::TableView::BeginCell(Table, 0);
                        UI::Text(S("cell"), SString_Literal(frame, S("Cell")));
                        UI::TableView::EndCell(Table);
                        UI::TableView::EndRow(Table);
                    }
                    UI::TableView::End(Table);
                }

                if (Tree)
                {
                    static UI::TreeView::Node nodes[2] = { { 1, 0, true }, { 2, 1, false } };
                    UI::TreeView::Params params = {};
                    params.Nodes = nodes;
                    params.NodeCount = 2;
                    params.NodesRevision = 1;
                    UI::TreeView::Begin(S("sf_tree"), Tree, params, UI::TreeView::Options{}.Width(UI::SizePixels(180)).Height(UI::SizePixels(60)));
                    for (i64 row = UI::TreeView::FirstVisibleRow(Tree); row < UI::TreeView::LastVisibleRow(Tree); ++row)
                    {
                        UI::TreeView::BeginRow(Tree, row);
                        UI::Text(S("node"), SString_Literal(frame, S("Node")));
                        UI::TreeView::EndRow(Tree);
                    }
                    UI::TreeView::End(Tree);
                }

                if (Strip)
                {
                    UI::Tabs::Item item = {};
                    item.Label = SString_Literal(frame, S("Tab"));
                    item.StableID = 1;
                    UI::Tabs::Begin(S("sf_tabs"), Strip, UI::Tabs::Options{}.Width(UI::SizePixels(180)).Height(UI::SizePixels(50)));
                    UI::Tabs::BuildBar(Strip, &item, 1, 0);
                    UI::Tabs::BeginContent(Strip, S("sf_tab_content"));
                    UI::Tabs::EndContent(Strip);
                    UI::Tabs::End(Strip);
                }
            }
            UI::EndContainer();

            if (Toasts) UI::Toast::Build(S("sf_toasts"), Toasts);
            if (Dialog && UI::Modal::IsOpen(Dialog))
                UI::Modal::Build(S("sf_modal"), Dialog, UI::Modal::Options{}.Title(S("Modal")).Message(S("Body")));

            if (MutateAfterBuild)
            {
                MutateAfterBuild = false;
                if (Input) UI::TextInput::SetText(Input, S("mutated_in"), 10);
                if (Editor) UI::TextEditor::SetText(Editor, S("mutated_ed"), 10);
                if (Rich) UI::RichText::Set(Rich, SString_Literal(frame, S("mutated_rt")));
            }

            if (Current == Phase::ReleaseInBuild)
            {
                Current = Phase::Steady;
                ReleaseAll();
            }
        }

        static void End()
        {
            if (Current == Phase::ReleaseInEnd)
            {
                Current = Phase::Steady;
                ReleaseAll();
            }
        }
    };

    void ComponentState_SameFrameReleaseOrMutation_PreservesPaintedData()
    {
        Session* app = OpenFor<ComponentStateMutationApp>({ 640, 600 });
        Automation::Engine* engine = app->Engine;

        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input.value == hello");
        DO(engine, "assert sf_editor.value == \"line 1\\nline 2\"");
        DO(engine, "assert sf_rich.text == \"styled text\"");
        DO(engine, "assert sf_toasts.count == 1");

        ComponentStateMutationApp::MutateAfterBuild = true;
        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input.value == hello");
        DO(engine, "assert sf_editor.value == \"line 1\\nline 2\"");
        DO(engine, "assert sf_rich.text == \"styled text\"");
        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input.value == mutated_in");
        DO(engine, "assert sf_editor.value == mutated_ed");
        DO(engine, "assert sf_rich.text == mutated_rt");

        ComponentStateMutationApp::Current = ComponentStateMutationApp::Phase::ReleaseInBuild;
        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input.value == mutated_in");
        DO(engine, "assert sf_editor.value == mutated_ed");
        DO(engine, "assert sf_rich.text == mutated_rt");
        DO(engine, "assert sf_toasts.count == 1");

        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input missing");

        ComponentStateMutationApp::Current = ComponentStateMutationApp::Phase::Recreate;
        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input.value == hello");
        ComponentStateMutationApp::Current = ComponentStateMutationApp::Phase::ReleaseInEnd;
        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input.value == hello");
        DO(engine, "assert sf_editor.value == \"line 1\\nline 2\"");
        DO(engine, "assert sf_rich.text == \"styled text\"");
        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input missing");

        Close(app);
    }

    struct ElementIDLifecycleApp
    {
        static inline bool EmitEphemeral = true;
        static inline UI::ElementID SavedID = {};
        static inline bool LiveTextMatches = false;
        static inline bool InvalidTextNull = false;
        static inline bool PrunedTextNull = false;
        static inline bool FloatingRootsValid = false;

        static void Build()
        {
            static_assert(sizeof(UI::ElementID) == 8);
            static_assert(sizeof(UI::ElementState) == 32);
            static_assert(!std::is_convertible_v<u64, UI::ElementID>);
            static_assert(!std::is_convertible_v<int, UI::ElementID>);
            static_assert(!std::is_convertible_v<UI::ElementID, u64>);
            static_assert(sizeof(UI::Toast::Handle) == 4);
            static_assert(!std::is_convertible_v<u32, UI::Toast::Handle>);
            static_assert(!std::is_convertible_v<UI::Toast::Handle, u32>);
            static_assert(sizeof(Http::RequestId) == 4);
            static_assert(!std::is_convertible_v<u32, Http::RequestId>);
            static_assert(!std::is_convertible_v<Http::RequestId, u32>);
            static_assert(!std::is_same_v<UI::Toast::Handle, Http::RequestId>);
            static_assert(!std::is_convertible_v<UI::Toast::Handle, Http::RequestId>);

            InvalidTextNull = UI::GetElement({}) == nullptr && UI::GetElementIDText({}) == nullptr;

            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            if (EmitEphemeral)
            {
                UI::Element& e = UI::MakeElement(S("ephemeral"));
                SavedID = e.ID;
                const SChar* text = UI::GetElementIDText(SavedID);
                LiveTextMatches = SavedID.IsValid() && text && SStr_Compare(text, S("ephemeral")) == 0;
            }
            else if (SavedID.IsValid())
            {
                PrunedTextNull = UI::GetElementIDText(SavedID) == nullptr;
            }

            UI::BeginFloatingLayer(UI::Layer::Popup);
            UI::Element& outer = UI::BeginContainer(S("outer_float"));
            UI::BeginFloatingLayer(UI::Layer::Modal);
            UI::Element& inner = UI::MakeElement(S("inner_float"));
            UI::EndFloatingLayer();
            UI::Element& outerChild = UI::MakeElement(S("outer_child"));
            UI::EndContainer();
            UI::EndFloatingLayer();

            FloatingRootsValid = outer.State.FloatingRootID == outer.ID
                && inner.State.FloatingRootID == inner.ID
                && inner.State.FloatingRootID != outer.ID
                && outerChild.State.FloatingRootID == outer.ID;

            UI::EndContainer();
        }
    };

    void ElementID_Lifecycle_RejectsInvalidAndPrunedHandles()
    {
        CHECK(UI::GetElement({}) == nullptr);
        CHECK(UI::GetElementIDText({}) == nullptr);

        ElementIDLifecycleApp::EmitEphemeral = true;
        ElementIDLifecycleApp::SavedID = {};
        ElementIDLifecycleApp::LiveTextMatches = false;
        ElementIDLifecycleApp::InvalidTextNull = false;
        ElementIDLifecycleApp::PrunedTextNull = false;
        ElementIDLifecycleApp::FloatingRootsValid = false;

        Session* app = OpenFor<ElementIDLifecycleApp>({ 320, 200 });
        DO(app->Engine, "wait --frames 1");
        CHECK(ElementIDLifecycleApp::InvalidTextNull);
        CHECK(ElementIDLifecycleApp::LiveTextMatches);
        CHECK(ElementIDLifecycleApp::FloatingRootsValid);

        ElementIDLifecycleApp::EmitEphemeral = false;
        DO(app->Engine, "wait --frames 3");
        CHECK(ElementIDLifecycleApp::PrunedTextNull);

        Close(app);
    }

    struct ComponentStateReleaseApp
    {
        static constexpr const SChar* c_items[] = { S("One"), S("Two") };
        static inline UI::Accordion::State* Acc = nullptr;
        static inline UI::TableView::State* Table = nullptr;
        static inline UI::TreeView::State* Tree = nullptr;
        static inline UI::DropdownMenu::State* Menu = nullptr;
        static inline UI::MenuBar::State* Bar = nullptr;
        static inline UI::ColorPicker::State* PickerColor = nullptr;
        static inline UI::ComboBox::State* Combo = nullptr;
        static inline UI::DatePicker::State* PickerDate = nullptr;
        static inline UI::TimePicker::State* PickerTime = nullptr;
        static inline Color Col = Color(0x3366CC);
        static inline UI::Calendar::Date DateVal = { 2024, 5, 17 };
        static inline UI::TimePicker::TimeOfDay TimeVal = { 10, 15 };
        static inline bool Alive = true;
        static inline bool ReleaseNextFrame = false;

        static SString ItemAt(i64 i, void*) { return SString_FromCStr(UI::GetArena(), c_items[i]); }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Acc = UI::Accordion::MakeState();
            Table = UI::TableView::MakeState();
            Tree = UI::TreeView::MakeState();
            Menu = UI::DropdownMenu::MakeState();
            Bar = UI::MenuBar::MakeState();
            PickerColor = UI::ColorPicker::MakeState();
            Combo = UI::ComboBox::MakeState();
            PickerDate = UI::DatePicker::MakeState();
            PickerTime = UI::TimePicker::MakeState();
            Alive = true;
            ReleaseNextFrame = false;
            UI::DropdownMenu::Open(Menu);
            UI::ColorPicker::Open(PickerColor);
            UI::ComboBox::Open(Combo);
            UI::DatePicker::Open(PickerDate);
            UI::TimePicker::Open(PickerTime);
        }

        static void ReleaseAll()
        {
            if (!Alive) return;
            Alive = false;
            UI::Accordion::ReleaseState(Acc); Acc = nullptr;
            UI::TableView::ReleaseState(Table); Table = nullptr;
            UI::TreeView::ReleaseState(Tree); Tree = nullptr;
            UI::DropdownMenu::ReleaseState(Menu); Menu = nullptr;
            UI::MenuBar::ReleaseState(Bar); Bar = nullptr;
            UI::ColorPicker::ReleaseState(PickerColor); PickerColor = nullptr;
            UI::ComboBox::ReleaseState(Combo); Combo = nullptr;
            UI::DatePicker::ReleaseState(PickerDate); PickerDate = nullptr;
            UI::TimePicker::ReleaseState(PickerTime); PickerTime = nullptr;
        }

        static void Shutdown() { ReleaseAll(); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(UI::Sp(4)));
            if (Alive)
            {
                UI::MenuBar::Begin(S("bar"), Bar);
                {
                    UI::MenuBar::BeginMenu(S("file"), Bar, SString_Literal(frame, S("File")));
                    UI::DropdownMenu::State* fileMenu = UI::MenuBar::Menu(Bar);
                    UI::DropdownMenu::BuildItem(S("new"), fileMenu, SString_Literal(frame, S("New")));
                    UI::MenuBar::EndMenu(Bar);
                }
                UI::MenuBar::End(Bar);

                UI::Accordion::Begin(S("acc"), Acc, UI::Accordion::Options{}.Width(UI::SizePixels(200)));
                UI::Accordion::BeginItem(Acc, 1);
                UI::Accordion::BuildHeader(Acc, SString_Literal(frame, S("Section")), UI::Accordion::ItemOptions{}.Expanded(true));
                if (UI::Accordion::AcceptsContent(Acc))
                {
                    UI::Text(S("sec_body"), SString_Literal(frame, S("Body")));
                }
                UI::Accordion::EndItem(Acc);
                UI::Accordion::End(Acc);

                static UI::TableView::Column cols[] = { { S("Col"), 100.0f } };
                static const u64 rowIds[] = { 1, 2 };
                UI::TableView::Params tp = {};
                tp.Columns = cols;
                tp.ColumnCount = 1;
                tp.ItemCount = 2;
                tp.RowIDs = rowIds;
                UI::TableView::Begin(S("tbl"), Table, tp, UI::TableView::Options{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(80)));
                for (i64 r = UI::TableView::FirstVisibleRow(Table); r < UI::TableView::LastVisibleRow(Table); ++r)
                {
                    UI::TableView::BeginRow(Table, r, rowIds[r]);
                    UI::TableView::BeginCell(Table, 0);
                    UI::Text(S("cell"), SString_Literal(frame, S("Row")));
                    UI::TableView::EndCell(Table);
                    UI::TableView::EndRow(Table);
                }
                UI::TableView::End(Table);

                static UI::TreeView::Node nodes[] = { { 1, 0, true }, { 2, 1, false } };
                UI::TreeView::Params trp = {};
                trp.Nodes = nodes;
                trp.NodeCount = 2;
                trp.ForceExpanded = true;
                UI::TreeView::Begin(S("tree"), Tree, trp, UI::TreeView::Options{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(80)));
                for (i64 r = UI::TreeView::FirstVisibleRow(Tree); r < UI::TreeView::LastVisibleRow(Tree); ++r)
                {
                    UI::TreeView::BeginRow(Tree, r);
                    UI::Text(S("node"), SString_Literal(frame, S("Node")));
                    UI::TreeView::EndRow(Tree);
                }
                UI::TreeView::End(Tree);

                UI::ColorPicker::Build(S("cp"), PickerColor, Col);
                UI::ComboBox::Params cbp = { .ItemCount = 2, .LabelAt = ItemAt };
                UI::ComboBox::BuildTrigger(S("cb_trig"), Combo, cbp);
                UI::ComboBox::Begin(S("cb"), Combo, UI::ComboBox::Options{}.Searchable());
                if (UI::ComboBox::AcceptsContent(Combo))
                {
                    for (i64 r = UI::ComboBox::FirstVisibleRow(Combo); r < UI::ComboBox::LastVisibleRow(Combo); ++r)
                        UI::ComboBox::BuildItem(Combo, r, ItemAt(UI::ComboBox::ItemIndex(Combo, r), nullptr));
                }
                UI::ComboBox::End(Combo);
                UI::DatePicker::Build(S("dp"), PickerDate, DateVal);
                UI::TimePicker::Build(S("tp"), PickerTime, TimeVal);

                UI::DropdownMenu::Begin(S("dd"), Menu, {});
                UI::DropdownMenu::BuildItem(S("dd_a"), Menu, SString_Literal(frame, S("Alpha")));
                UI::DropdownMenu::BeginSubmenu(S("dd_sub"), Menu, SString_Literal(frame, S("More")));
                UI::DropdownMenu::BuildItem(S("dd_b"), Menu, SString_Literal(frame, S("Beta")));
                UI::DropdownMenu::EndSubmenu(Menu);
                UI::DropdownMenu::End(Menu);

                if (ReleaseNextFrame) ReleaseAll();
            }
            UI::EndContainer();
        }
    };

    void ComponentState_ReleaseDuringBuild_KeepsFrameValid()
    {
        Session* app = OpenFor<ComponentStateReleaseApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");
        CHECK(ComponentStateReleaseApp::Alive);
        ComponentStateReleaseApp::ReleaseNextFrame = true;
        DO(engine, "wait --frames 3");
        CHECK(!ComponentStateReleaseApp::Alive);
        Close(app);
    }
}
