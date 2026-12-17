#include "tests/ui/support.h"
#include "loopui/platform/event_queue/event_queue_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/composites/collections/command_palette.h"
#include "loopui/ui/components/composites/collections/grid_view.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/composites/collections/table_view.h"
#include "loopui/ui/components/composites/collections/tree_view.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    struct GridViewTilesApp
    {
        static inline UI::GridView::State* Grid;
        static inline UI::GridView::Params Model;
        static inline u16 Width;
        static inline i64 Activated;
        static inline bool Disabled;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Grid = UI::GridView::MakeState();
            Model = { .ItemCount = 10001, .Columns = 4, .ItemHeight = 50, .Gap = 6 };
            Width = 420;
            Activated = -1;
            Disabled = false;
        }

        static void Build()
        {
            UI::GridView::Begin(S("tiles"), Grid, Model, UI::GridView::Options{}
                .Width(UI::SizePixels(Width)).Height(UI::SizePixels(190)).Padding(UI::Padding(0)).Border(UI::Border(0)).Disabled(Disabled));
            for (i64 i = UI::GridView::FirstVisibleItem(Grid); i < UI::GridView::LastVisibleItem(Grid); ++i)
            {
                if (i % 2 == 0)
                    UI::GridView::BuildItem(Grid, i, SString_Literal(UI::GetArena(), S("Label")));
                else
                {
                    UI::GridView::BeginItem(Grid, i);
                    UI::Text(S("custom"), SString_Literal(UI::GetArena(), S("Custom")));
                    UI::GridView::EndItem(Grid);
                }
            }
            const auto result = UI::GridView::End(Grid);
            if (result.ActivatedIndex >= 0) Activated = result.ActivatedIndex;
        }

        static void Shutdown() { UI::GridView::ReleaseState(Grid); }
    };

    void GridView_LargeModel_BuildsOnlyVisibleItemsAndKeepsPartialRowWidth()
    {
        Session* app = OpenFor<GridViewTilesApp>();
        auto* engine = app->Engine;
        DO(engine, "wait");
        DO(engine, "assert tiles.count == 10001");
        CHECK(QueryCount(engine, S("query --type gridViewItem")) < 32);
        const auto width = QueryBorderDim(engine, S("__item:1"), S("width"));
        CHECK(QueryBorderDim(engine, S("__item:5"), S("y")) == QueryBorderDim(engine, S("__item:1"), S("y")) + 56);
        UI::GridView::RevealKey(GridViewTilesApp::Grid, 10001);
        DO(engine, "wait --frames 1");
        DO(engine, "assert __item:1 missing");
        DO(engine, "assert tiles.lastVisibleItem == 10001");
        CHECK(QueryBorderDim(engine, S("__item:10001"), S("width")) == width);
        DO(engine, "click __item:10001 --wait");
        CHECK(GridViewTilesApp::Activated == 10000);
        GridViewTilesApp::Model.ItemCount = 0;
        DO(engine, "wait --frames 2");
        DO(engine, "assert tiles.cursorIndex == -1");
        CHECK(QueryCount(engine, S("query --type gridViewItem")) == 0);
        GridViewTilesApp::Model.ItemCount = 7;
        DO(engine, "wait --frames 2");
        DO(engine, "assert __item:7");
        Close(app);
    }

    void GridView_KeyboardNavigation_RevealsAndActivatesAcrossRows()
    {
        Session* app = OpenFor<GridViewTilesApp>();
        auto* engine = app->Engine;
        DO(engine, "wait");
        DO(engine, "click __item:2 --wait");
        CHECK(GridViewTilesApp::Activated == 1);
        DO(engine, "key arrow-right");
        DO(engine, "key arrow-down");
        DO(engine, "key enter --wait");
        CHECK(GridViewTilesApp::Activated == 6);
        DO(engine, "key end --wait");
        DO(engine, "assert __item:10001.current == true");
        DO(engine, "key arrow-up");
        DO(engine, "key space --wait");
        CHECK(GridViewTilesApp::Activated == 9996);
        GridViewTilesApp::Model.Columns = 3;
        DO(engine, "wait --frames 2");
        DO(engine, "assert __item:9997.current == true");
        DO(engine, "key home --wait");
        DO(engine, "assert __item:1.current == true");
        GridViewTilesApp::Disabled = true;
        DO(engine, "wait --frames 2");
        FAILS(engine, "click __item:2", "disabled_target");
        DO(engine, "key enter");
        CHECK(GridViewTilesApp::Activated == 9996);
        Close(app);
    }

    void GridView_KeyedItems_KeepSelectionAcrossReorderAndSkipUnavailableItems()
    {
        Session* app = OpenFor<GridViewTilesApp>();
        auto* engine = app->Engine;
        auto* grid = GridViewTilesApp::Grid;
        UI::GridView::ItemInfo items[] = { { 32 }, { 9, false }, { 71 }, { 88 }, { 53 } };
        auto& model = GridViewTilesApp::Model;
        model = { .Items = items, .ItemCount = 5, .ItemsRevision = 1, .Columns = 3, .ItemHeight = 50, .MultiSelect = true };
        UI::GridView::RequestFocus(grid);
        DO(engine, "wait --frames 2");
        DO(engine, "key home --wait");
        DO(engine, "key Shift+arrow-right --wait");
        DO(engine, "assert tiles.selectionCount == 2");
        DO(engine, "assert __item:9.selected == false");
        DO(engine, "assert __item:71.current == true");
        CHECK(UI::GridView::IsSelected(grid, 32));
        items[2] = { 53 };
        items[4] = { 71 };
        ++model.ItemsRevision;
        DO(engine, "wait --frames 2");
        DO(engine, "assert __item:71.index == 4");
        DO(engine, "assert __item:71.selected == true");
        DO(engine, "assert tiles.cursorIndex == 4");
        DO(engine, "key enter --wait");
        CHECK(GridViewTilesApp::Activated == 4);
        items[4].Selectable = false;
        ++model.ItemsRevision;
        DO(engine, "wait --frames 2");
        DO(engine, "assert tiles.cursorIndex == -1");
        DO(engine, "assert tiles.selectionCount == 1");
        DO(engine, "key --action edit.selectAll --wait");
        DO(engine, "assert tiles.selectionCount == 3");
        DO(engine, "key escape --wait");
        DO(engine, "assert tiles.selectionCount == 0");
        Close(app);
    }

    void GridView_ResponsiveSizing_FitsWholeTracksAndHonorsFixedWidth()
    {
        Session* app = OpenFor<GridViewTilesApp>();
        auto* engine = app->Engine;
        GridViewTilesApp::Width = 320;
        auto& model = GridViewTilesApp::Model;
        model = { .ItemCount = 7, .MinItemWidth = 100, .ItemHeight = 40, .Gap = 10, .MultiSelect = true };
        DO(engine, "wait --frames 2");
        DO(engine, "assert tiles.columns == 3");
        DO(engine, "assert __item:1.geometry.border.width == 100");
        DO(engine, "assert __item:3.geometry.border.width == 100");
        DO(engine, "assert __item:7.geometry.border.width == 100");
        CHECK(QueryBorderDim(engine, S("__item:3"), S("x")) == QueryBorderDim(engine, S("__item:1"), S("x")) + 220);
        GridViewTilesApp::Width = 319;
        DO(engine, "wait --frames 2");
        DO(engine, "assert tiles.columns == 2");
        DO(engine, "assert __item:1.geometry.border.width == 154");
        DO(engine, "assert __item:2.geometry.border.width == 155");
        DO(engine, "drag __item:3 --offset 50,20 --by 114,0 --wait");
        DO(engine, "assert __item:4.current == true");
        DO(engine, "assert tiles.selectionCount == 2");
        model.ItemCount = 3;
        model.MinItemWidth = 0;
        model.ItemWidth = 100;
        DO(engine, "wait --frames 2");
        DO(engine, "assert __item:2.geometry.border.width == 100");
        DO(engine, "assert tiles.selectionCount == 1");
        DO(engine, "assert __item:3.selected == true");
        DO(engine, "assert tiles.cursorIndex == -1");
        Close(app);
    }

    struct CollectionsSelectionApp
    {
        static constexpr i64 c_listRows = 2000;
        static constexpr i64 c_tableRows = 50;
        static constexpr i64 c_treeNodes = 5;

        struct State
        {
            UI::ListView::State* List = nullptr;
            UI::TreeView::State* Tree = nullptr;
            UI::TreeView::State* SizedTree = nullptr;
            UI::TableView::State* Table = nullptr;
            UI::ListView::RowInfo Rows[c_listRows] = {};
            u64 Order[c_listRows] = {};
            UI::TreeView::Node Nodes[2][c_treeNodes] = {};
            u64 TableIDs[c_tableRows] = {};
            i64 TableCount = c_tableRows;
            u32 Moves = 0;
            u32 RowDrags = 0;
            u32 RowClicks = 0;
            bool CustomDrag = false;
            bool SkipCollections = false;
        };
        static inline State* g = nullptr;

        static i64 IndexOf(u64 key)
        {
            for (i64 i = 0; i < c_listRows; ++i)
                if (g->Order[i] == key) return i;
            return -1;
        }

        static void Apply(const UI::ListView::ReorderMove& move)
        {
            const i64 from = IndexOf(move.SourceKey);
            if (from < 0 || (move.LastSourceKey && move.LastSourceKey != move.SourceKey)) return;
            memmove(&g->Order[from], &g->Order[from + 1], sizeof(u64) * (size_t)(c_listRows - from - 1));
            const i64 anchor = IndexOf(move.AnchorKey);
            if (anchor < 0) return;
            const i64 to = anchor + (move.After ? 1 : 0);
            memmove(&g->Order[to + 1], &g->Order[to], sizeof(u64) * (size_t)(c_listRows - to - 1));
            g->Order[to] = move.SourceKey;
            ++g->Moves;
        }

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->List = UI::ListView::MakeState();
            g->Tree = UI::TreeView::MakeState();
            g->SizedTree = UI::TreeView::MakeState();
            g->Table = UI::TableView::MakeState();
            for (i64 i = 0; i < c_listRows; ++i) g->Order[i] = (u64)i + 1;
            for (i64 i = 0; i < c_tableRows; ++i) g->TableIDs[i] = 5001 + (u64)i;
            UI::TreeView::State* trees[2] = { g->Tree, g->SizedTree };
            for (u64 t = 0; t < 2; ++t)
            {
                const u64 base = 3000 + 1000 * t;
                UI::TreeView::Node* nodes = g->Nodes[t];
                nodes[0] = { base + 1, 0, true };
                nodes[1] = { base + 2, base + 1, false };
                nodes[2] = { base + 3, base + 1, true };
                nodes[3] = { base + 4, base + 3, false };
                nodes[4] = { base + 5, 0, false };
                UI::TreeView::SetExpanded(trees[t], base + 1, true);
                UI::TreeView::SetExpanded(trees[t], base + 3, true);
            }
            g->TableCount = c_tableRows;
        }

        static void Shutdown()
        {
            UI::ListView::ReleaseState(g->List);
            UI::TreeView::ReleaseState(g->Tree);
            UI::TreeView::ReleaseState(g->SizedTree);
            UI::TableView::ReleaseState(g->Table);
        }

        static void Label(SArena* frame, u64 key)
        {
            SChar text[32];
            SStr_Format(text, S("Row %llu"), (unsigned long long)key);
            UI::Text(S("label"), SString_FromCStr(frame, text));
        }

        static void BuildTree(const SChar* id, UI::TreeView::State* tree, UI::TreeView::Node* nodes, f32 rowHeight)
        {
            SArena* frame = UI::GetArena();
            UI::TreeView::Params params = {};
            params.Nodes = nodes;
            params.NodeCount = c_treeNodes;
            params.RowHeight = rowHeight;
            params.MultiSelect = true;
            UI::TreeView::Begin(id, tree, params, UI::TreeView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(120)).SkipTabOrder(g->SkipCollections));
            for (i64 row = UI::TreeView::FirstVisibleRow(tree); row < UI::TreeView::LastVisibleRow(tree); ++row)
            {
                UI::TreeView::BeginRow(tree, row, UI::ElementOptions{}.Draggable(g->CustomDrag ? UI::DragMode::Threshold : UI::DragMode::None));
                Label(frame, UI::TreeView::Row(tree, row).NodeID);
                const auto result = UI::TreeView::EndRow(tree);
                if (result.DragStarted()) ++g->RowDrags;
                if (result.Activated()) ++g->RowClicks;
            }
            UI::TreeView::End(tree);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Row().Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(8))).Gap(UI::Sp(8)));
            {
                for (i64 i = 0; i < c_listRows; ++i)
                {
                    const u64 key = g->Order[i];
                    g->Rows[i] = { .Key = key, .Height = key % 3 == 0 ? 40.0f : 32.0f };
                }
                UI::ListView::Params listParams = {};
                listParams.Rows = { g->Rows, c_listRows };
                listParams.AllowReorder = !g->CustomDrag;
                UI::ListView::Begin(S("list"), g->List, listParams,
                    UI::ListView::Options{}.Width(UI::SizePixels(260)).Height(UI::SizePixels(300)).KeyboardFocusable().CaptureTab(g->SkipCollections));
                const i64 count = UI::ListView::VisibleRowCount(g->List);
                for (i64 i = 0; i < count; ++i)
                {
                    const i64 row = UI::ListView::VisibleRowIndex(g->List, i);
                    UI::ElementOptions options = {};
                    if (g->CustomDrag) options.Draggable(UI::DragMode::Threshold);
                    UI::ListView::BeginRow(g->List, row, options);
                    Label(frame, g->Rows[row].Key);
                    const auto result = UI::ListView::EndRow(g->List);
                    if (result.DragStarted()) ++g->RowDrags;
                    if (result.Activated()) ++g->RowClicks;
                }
                const UI::ListView::Result list = UI::ListView::End(g->List);
                if (list.Reorder.Valid) Apply(list.Reorder);

                UI::BeginContainer(S("side"), UI::ElementOptions{}.Column().Width(UI::SizeFill()).Height(UI::SizeFill()).Gap(UI::Sp(8)));
                {
                    UI::BeginContainer(S("buttons"), UI::ElementOptions{}.Row().Gap(UI::Sp(4)));
                    if (UI::Button::Build(S("select_tree"), SString_Literal(frame, S("All"))).Activated()) UI::TreeView::SelectAll(g->Tree);
                    if (UI::Button::Build(S("drop_rows"), SString_Literal(frame, S("Drop"))).Activated()) g->TableCount = 40;
                    if (UI::Button::Build(S("restore_rows"), SString_Literal(frame, S("Restore"))).Activated()) g->TableCount = c_tableRows;
                    if (UI::Button::Build(S("bogus_cursor"), SString_Literal(frame, S("Bogus"))).Activated()) UI::TableView::SetCursorRowID(g->Table, 999);
                    UI::EndContainer();

                    BuildTree(S("tree"), g->Tree, g->Nodes[0], 0.0f);
                    BuildTree(S("sized_tree"), g->SizedTree, g->Nodes[1], UI::GetControlMetrics(UI::ComponentSize::Medium).Height);

                    UI::TableView::Column column = {};
                    UI::TableView::Params tableParams = {};
                    tableParams.ItemCount = g->TableCount;
                    tableParams.RowIDs = g->TableIDs;
                    tableParams.RowHeight = 24;
                    tableParams.Columns = &column;
                    tableParams.ColumnCount = 1;
                    tableParams.ShowHeader = false;
                    tableParams.MultiSelect = true;
                    UI::TableView::Begin(S("table"), g->Table, tableParams,
                        UI::TableView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(120)).SkipTabOrder(g->SkipCollections));
                    for (i64 row = UI::TableView::FirstVisibleRow(g->Table); row < UI::TableView::LastVisibleRow(g->Table); ++row)
                    {
                        UI::TableView::BeginRow(g->Table, row, g->TableIDs[row]);
                        UI::TableView::BeginCell(g->Table, 0);
                        Label(frame, g->TableIDs[row]);
                        UI::TableView::EndCell(g->Table);
                        UI::TableView::EndRow(g->Table);
                    }
                    UI::TableView::End(g->Table);
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        static Session* Open() { return OpenFor<CollectionsSelectionApp>({ 800, 600 }); }
    };

    void Collections_FocusOptions_ApplyOnlyToTheScrollTarget()
    {
        Session* app = CollectionsSelectionApp::Open();
        auto* engine = app->Engine;
        CollectionsSelectionApp::g->SkipCollections = true;
        DO(engine, "wait --frames 2");
        DO(engine, "click bogus_cursor");
        DO(engine, "key tab");
        DO(engine, "assert __lv_scroll_content.state.keyboardFocus == active");
        DO(engine, "key tab");
        DO(engine, "assert __lv_scroll_content.state.keyboardFocus == active");
        DO(engine, "key escape");
        DO(engine, "key tab");
        DO(engine, "assert select_tree.state.keyboardFocus == hot");
        DO(engine, "click __row:5001 --wait");
        DO(engine, "key arrow-down");
        DO(engine, "assert table.cursorKey == 5002");
        Close(app);
    }

    static u64 RowNumber(Automation::Engine* engine, u64 key, const SChar* field, std::initializer_list<const SChar*> path)
    {
        SChar line[96];
        SStr_Format(line, S("query __row:%llu --fields %s"), (unsigned long long)key, field);
        return QueryNumber(engine, line, path);
    }

    static f64 RowTop(Automation::Engine* engine, u64 key)
    {
        SChar line[64];
        SStr_Format(line, S("query __row:%llu --fields geometry"), (unsigned long long)key);
        const Json::Value* result = Automation::Result(Automation::Run(engine, line));
        if (!result || !Json::IsArray(result) || result->ArrayValue.Count != 1) return -1;
        const Json::Value* geometry = Json::Get(&result->ArrayValue.Items[0], S("geometry"));
        const Json::Value* border = geometry ? Json::Get(geometry, S("border")) : nullptr;
        const Json::Value* transform = geometry ? Json::Get(geometry, S("transform")) : nullptr;
        const Json::Value* top = border ? Json::Get(border, S("y")) : nullptr;
        const Json::Value* shift = transform ? Json::Get(transform, S("translateY")) : nullptr;
        return (top ? top->NumberValue : 0) + (shift ? shift->NumberValue : 0);
    }

    static void DragRow(Automation::Engine* engine, u64 key, u64 passedKey, i32 dy)
    {
        const u64 x = RowNumber(engine, key, S("geometry.border"), { S("geometry"), S("border"), S("x") });
        const u64 y = RowNumber(engine, key, S("geometry.border"), { S("geometry"), S("border"), S("y") });
        const u64 h = RowNumber(engine, key, S("geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(x != UINT64_MAX && y != UINT64_MAX && h != UINT64_MAX);
        const i32 cx = (i32)x + 20, cy = (i32)(y + h / 2);
        SChar line[64];
        SStr_Format(line, S("pointer down %d,%d"), cx, cy);
        Do(engine, line, __LINE__);
        for (i32 step = 1; step <= 4; ++step)
        {
            SStr_Format(line, S("pointer move %d,%d"), cx, cy + dy * step / 4);
            Do(engine, line, __LINE__);
        }
        DO(engine, "wait --frames 10");
        CHECK(RowTop(engine, key) == (f64)y + dy);
        CHECK(RowTop(engine, passedKey) == (f64)y);
        SStr_Format(line, S("pointer up %d,%d"), cx, cy + dy);
        Do(engine, line, __LINE__);
        DO(engine, "wait");
    }

    void ListView_QueuedDrags_DistinguishReorderFromClick()
    {
        using App = CollectionsSelectionApp;
        Session* app = App::Open();
        DO(app->Engine, "wait");
        DragBurst(app, S("__row:2"), 0, 2);
        CHECK(UI::ListView::CursorIndex(App::g->List) == 1 && !App::g->Moves);
        DragBurst(app, S("__row:3"), 0, 40, true);
        CHECK(UI::ListView::CursorIndex(App::g->List) == 1 && !App::g->Moves);
        DragBurst(app, S("__row:2"), 0, 40);
        CHECK(App::g->Moves == 1 && App::IndexOf(2) == 2);
        App::g->CustomDrag = true;
        App::g->RowDrags = App::g->RowClicks = 0;
        DO(app->Engine, "wait");
        for (const auto* row : { S("__row:2"), S("__row:3002") })
        {
            DragBurst(app, row, 2, 0);
            DragBurst(app, row, 24, 0, true);
        }
        CHECK(App::g->Moves == 1 && App::g->RowClicks == 2 && App::g->RowDrags == 2);
        Close(app);
    }

    void Collections_ReorderAndRowChanges_PreserveKeysAndSelection()
    {
        using App = CollectionsSelectionApp;
        Session* app = App::Open();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");

        DragRow(engine, 2, 3, 40);
        CHECK(App::g->Moves == 1);
        CHECK(App::IndexOf(2) == 2 && App::IndexOf(3) == 1);
        DO(engine, "assert __row:2.index == 2");

        DO(engine, "scroll list --by 0,10000");
        DO(engine, "scroll list --by 0,10000");
        DO(engine, "scroll list --by 0,10000");
        DO(engine, "wait");
        const u64 first = QueryNumber(engine, S("query list --fields data.firstVisibleRow"), { S("data"), S("firstVisibleRow") });
        CHECK(first != UINT64_MAX && first > 500);
        const u64 farKey = App::g->Order[first + 3];
        const u64 nextKey = App::g->Order[first + 4];
        DragRow(engine, farKey, nextKey, 40);
        CHECK(App::g->Moves == 2);
        CHECK(App::IndexOf(farKey) == (i64)first + 4 && App::IndexOf(nextKey) == (i64)first + 3);

        const u64 keyboardKey = App::g->Order[first + 6];
        SChar line[64];
        SStr_Format(line, S("click __row:%llu"), (unsigned long long)keyboardKey);
        Do(engine, line, __LINE__);
        DO(engine, "key Alt+arrow-down");
        DO(engine, "wait");
        CHECK(App::g->Moves == 3);
        CHECK(App::IndexOf(keyboardKey) == (i64)first + 7);
        for (i64 i = 0; i < App::c_listRows; ++i) CHECK(App::IndexOf((u64)i + 1) >= 0);

        const u64 defaultHeight = RowNumber(engine, 3001, S("geometry.border"), { S("geometry"), S("border"), S("height") });
        const u64 sizedHeight = RowNumber(engine, 4001, S("geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(sizedHeight != UINT64_MAX && sizedHeight > 0);
        CHECK(defaultHeight == sizedHeight);
        DO(engine, "assert tree.count == 5");

        DO(engine, "click select_tree --wait");
        DO(engine, "assert tree.selectionCount == 5");
        for (u64 key = 3001; key <= 3005; ++key)
        {
            SStr_Format(line, S("assert __row:%llu.selected == true"), (unsigned long long)key);
            Do(engine, line, __LINE__);
        }

        DO(engine, "click __row:3001 --wait");
        DO(engine, "click __row:3002 --modifiers Control --wait");
        DO(engine, "click __row:3003 --modifiers Shift --wait");
        DO(engine, "assert tree.selectionCount == 2");
        DO(engine, "assert __row:3001.selected == false");

        DO(engine, "click __row:5002");
        DO(engine, "assert table.selectionCount == 1");
        DO(engine, "wait --frames 5");
        DO(engine, "assert table.selectionCount == 1");
        DO(engine, "key Primary+a");
        DO(engine, "assert table.selectionCount == 50");
        DO(engine, "click drop_rows --wait");
        DO(engine, "assert table.selectionCount == 40");
        DO(engine, "click restore_rows --wait");
        DO(engine, "wait --frames 3");
        DO(engine, "assert table.selectionCount == 40");
        DO(engine, "assert table.cursorKey == 5002");
        DO(engine, "click bogus_cursor --wait");
        DO(engine, "assert table.cursorKey == null");
        Close(app);
    }

    void TableView_PageUp_MovesCursorToFirstVisibleRow()
    {
        using App = CollectionsSelectionApp;
        Session* app = App::Open();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        DO(engine, "click __row:5001 --wait");
        DO(engine, "key page-down --wait");
        DO(engine, "key page-down --wait");
        DO(engine, "key page-up --wait");
        const u64 first = QueryNumber(engine, S("query table --fields data.firstVisibleRow"), { S("data"), S("firstVisibleRow") });
        CHECK(first > 0 && first < (u64)App::c_tableRows);
        if (first < (u64)App::c_tableRows)
        {
            SChar line[64];
            SStr_Format(line, S("assert table.cursorKey == %llu"), (unsigned long long)App::g->TableIDs[first]);
            Do(engine, line, __LINE__);
        }
        Close(app);
    }

    struct CollectionsTypeAheadApp
    {
        static constexpr const SChar* c_listLabels[] = { S("Apple"), S("Berries"), S("Banana"), S("Blueberry"), S("Cherry") };
        static constexpr const SChar* c_treeLabels[] = { S("Fruits"), S("Apple"), S("Banana"), S("Vegetables"), S("Carrot") };
        static inline UI::ListView::State* List = nullptr;
        static inline UI::TreeView::State* Tree = nullptr;
        static inline UI::CommandPalette::State* Palette = nullptr;
        static inline UI::ListView::RowInfo Rows[5] = {};
        static inline UI::TreeView::Node Nodes[5] = {};
        static inline i64 ActivatedIndex = -1;

        static SString LabelAt(i64 index, void* context) { return SString_FromCStr(UI::GetArena(), ((const SChar* const*)context)[index]); }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            List = UI::ListView::MakeState();
            ActivatedIndex = -1;
            Tree = UI::TreeView::MakeState();
            Palette = UI::CommandPalette::MakeState();
            for (u64 i = 0; i < 5; i++) Rows[i] = { .Key = i + 1, .Height = 24.0f, .Selectable = i != 1 };
            Nodes[0] = { 1, 0, true };
            Nodes[1] = { 2, 1, false };
            Nodes[2] = { 3, 1, false };
            Nodes[3] = { 4, 0, true };
            Nodes[4] = { 5, 4, false };
            UI::TreeView::SetExpanded(Tree, 1, true);
        }

        static void Shutdown()
        {
            UI::ListView::ReleaseState(List);
            UI::TreeView::ReleaseState(Tree);
            UI::CommandPalette::ReleaseState(Palette);
        }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Gap(UI::Sp(8)));
            UI::ListView::Params list = {};
            list.Rows = { Rows, 5 };
            list.LabelAt = LabelAt;
            list.LabelContext = (void*)c_listLabels;
            UI::ListView::Begin(S("list"), List, list, UI::ListView::Options{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(200)));
            for (i64 i = 0; i < UI::ListView::VisibleRowCount(List); i++)
            {
                const i64 row = UI::ListView::VisibleRowIndex(List, i);
                UI::ListView::BeginRow(List, row);
                UI::Text(S("label"), SString_FromCStr(UI::GetArena(), c_listLabels[row]));
                UI::ListView::EndRow(List);
            }
            const auto result = UI::ListView::End(List);
            if (result.ActivatedIndex >= 0) ActivatedIndex = result.ActivatedIndex;

            UI::TreeView::Params tree = {};
            tree.Nodes = Nodes;
            tree.NodeCount = 5;
            tree.ShowHeader = false;
            tree.LabelAt = LabelAt;
            tree.LabelContext = (void*)c_treeLabels;
            UI::TreeView::Begin(S("tree"), Tree, tree, UI::TreeView::Options{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(200)));
            for (i64 row = UI::TreeView::FirstVisibleRow(Tree); row < UI::TreeView::LastVisibleRow(Tree); row++)
            {
                UI::TreeView::BeginRow(Tree, row);
                UI::Text(S("label"), SString_FromCStr(UI::GetArena(), c_treeLabels[UI::TreeView::Row(Tree, row).NodeIndex]));
                UI::TreeView::EndRow(Tree);
            }
            UI::TreeView::End(Tree);
            UI::EndContainer();

            UI::CommandPalette::Begin(S("palette"), Palette, UI::CommandPalette::Params{});
            CHECK(!UI::CommandPalette::AcceptsContent(Palette));
            UI::CommandPalette::End(Palette);
        }
    };

    void Collections_RowActivation_ReportsOnlySelectableRows()
    {
        using App = CollectionsTypeAheadApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "click --text Apple --in list --wait");
        CHECK(App::ActivatedIndex == 0);
        App::ActivatedIndex = -1;
        DO(app->Engine, "click --text Berries --in list --wait");
        CHECK(App::ActivatedIndex == -1);
        DO(app->Engine, "key arrow-down");
        DO(app->Engine, "key enter");
        CHECK(App::ActivatedIndex == 2);
        Close(app);
    }

    void Collections_TypeAhead_TargetsVisibleRowsInOrder()
    {
        Session* app = OpenFor<CollectionsTypeAheadApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");
        DO(engine, "wait");

        DO(engine, "click --text Apple --in list --wait");
        CHECK(UI::ListView::CursorIndex(CollectionsTypeAheadApp::List) == 0);

        const Json::Value* listEl = Automation::Result(DO(engine, "query list --depth 0"));
        CHECK(listEl && listEl->ArrayValue.Count == 1 && !Json::Get(&listEl->ArrayValue.Items[0], S("name")));
        DO(engine, "key b --wait");
        CHECK(UI::ListView::CursorIndex(CollectionsTypeAheadApp::List) == 2);
        DO(engine, "key b --wait");
        CHECK(UI::ListView::CursorIndex(CollectionsTypeAheadApp::List) == 3);
        DO(engine, "wait --frames 70");
        DO(engine, "key c --wait");
        CHECK(UI::ListView::CursorIndex(CollectionsTypeAheadApp::List) == 4);

        DO(engine, "click --text Fruits --in tree --wait");
        CHECK(UI::TreeView::CursorNodeID(CollectionsTypeAheadApp::Tree) == 1);
        DO(engine, "key b --wait");
        CHECK(UI::TreeView::CursorNodeID(CollectionsTypeAheadApp::Tree) == 3);
        CHECK(UI::TreeView::IsSelected(CollectionsTypeAheadApp::Tree, 3));
        DO(engine, "wait --frames 70");
        DO(engine, "key c --wait");
        CHECK(UI::TreeView::CursorNodeID(CollectionsTypeAheadApp::Tree) == 3);
        UI::TreeView::SetExpanded(CollectionsTypeAheadApp::Tree, 4, true);
        DO(engine, "wait --frames 70");
        DO(engine, "key c --wait");
        CHECK(UI::TreeView::CursorNodeID(CollectionsTypeAheadApp::Tree) == 5);

        DO(engine, "click --text Apple --in list --wait");
        CHECK(UI::ListView::CursorIndex(CollectionsTypeAheadApp::List) == 0);
        EventQueue::Queue* queue = Host::GetEvents(app->Host);
        EventQueue::PostKey(queue, Input::Keys::ArrowDown, Input::KeyPhase::Press, 0);
        EventQueue::PostKey(queue, Input::Keys::ArrowDown, Input::KeyPhase::Press, 0);
        DO(engine, "wait --frames 1");
        CHECK(UI::ListView::CursorIndex(CollectionsTypeAheadApp::List) == 3);

        DO(engine, "click --text Apple --in list --wait");
        CHECK(UI::ListView::CursorIndex(CollectionsTypeAheadApp::List) == 0);
        EventQueue::PostKey(queue, Input::Keys::ArrowDown, Input::KeyPhase::Press, 0);
        EventQueue::PostKey(queue, Input::Keys::Tab, Input::KeyPhase::Press, 0);
        DO(engine, "wait");
        CHECK(UI::ListView::CursorIndex(CollectionsTypeAheadApp::List) == 2);
        DO(engine, "assert list.state.keyboardFocus != active");
        Close(app);
    }
}
