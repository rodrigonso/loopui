#include "tests/ui/support.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/composites/collections/table_view.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    struct TableCellDefaultsApp
    {
        static inline UI::TableView::State* Table = nullptr;
        static inline const u64 RowID = 7;
        static inline u32 Submits = 0, Copies = 0, Typed = 0;
        static inline bool Padded = false, Fixed = false;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Table = UI::TableView::MakeState();
            Submits = Copies = Typed = 0;
            Padded = Fixed = false;
        }
        static void Shutdown() { UI::TableView::ReleaseState(Table); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::TableView::Column columns[2] = {};
            columns[0].Header = S("Description");
            columns[1].Header = S("Size");
            columns[1].Alignment = Renderer::TextAlign::MiddleRight;
            UI::TableView::Params params = {};
            params.ItemCount = 1;
            params.RowIDs = &RowID;
            params.RowHeight = UI::SizePixels(24);
            params.Columns = columns;
            params.ColumnCount = 2;
            if (Fixed) params.ColumnLayout = UI::TableView::ColumnLayoutMode::Fixed;
            auto options = UI::TableView::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(120)).AcceptsText();
            if (Padded)
                options.Row({ .Padding = UI::Padding(0, 0, 0, 12) }).Header(UI::ElementOptions{}.Padding(UI::Padding(0, 8, 0, 0)));
            UI::TableView::Begin(S("table"), Table, params, options);
            for (i64 row = UI::TableView::FirstVisibleRow(Table); row < UI::TableView::LastVisibleRow(Table); ++row)
            {
                UI::TableView::BeginRow(Table, row, RowID);
                UI::TableView::BeginCell(Table, 0);
                UI::Text(S("description"), SString_Literal(frame, S("Markdown source file, with a description far too long for its column")));
                UI::TableView::EndCell(Table);
                UI::TableView::BeginCell(Table, 1);
                UI::Text(S("size"), SString_Literal(frame, S("42 KB")), UI::TextOptions{}.Width(UI::SizeFill()));
                UI::TableView::EndCell(Table);
                UI::TableView::EndRow(Table);
            }
            const UI::TableView::Result tableResult = UI::TableView::End(Table);
            UI::ConsumeKeys(tableResult, [](const UI::KeyboardOp& op) {
                if (op.Kind == UI::KeyboardOpKind::Submit) ++Submits;
                else if (op.Kind == UI::KeyboardOpKind::Edit && op.Edit.Op == UI::Input::EditOp::Copy) ++Copies;
                else if (op.Kind == UI::KeyboardOpKind::Text && !SString_IsEmpty(op.Text)) ++Typed;
                else return false;
                return true;
            });
            UI::Text(S("after"), SString_Literal(frame, S("After the table")));
        }
    };

    void TableView_ResizeAndAutoFit_PreservesColumnWidth()
    {
        Session* app = OpenFor<TableCellDefaultsApp>({ 640, 400 }, false);
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        const SChar* width = S("query __col_hdr:0 --fields geometry.border");
        const u64 initial = QueryNumber(engine, width, { S("geometry"), S("border"), S("width") });

        DO(engine, "drag __col_resize:0 --by 40,0");
        DO(engine, "step 5");
        const u64 dragged = QueryNumber(engine, width, { S("geometry"), S("border"), S("width") });
        CHECK(initial != UINT64_MAX && dragged + 1 >= initial + 40 && dragged <= initial + 41);

        DO(engine, "click __col_resize:0 --count 2");
        DO(engine, "step 5");
        const u64 fitted = QueryNumber(engine, width, { S("geometry"), S("border"), S("width") });
        CHECK(fitted != UINT64_MAX && fitted > dragged);
        DO(engine, "click description --wait");
        DO(engine, "key --action edit.copy --wait");
        DO(engine, "key enter --wait");
        DO(engine, "key a --wait");
        CHECK(TableCellDefaultsApp::Copies == 1 && TableCellDefaultsApp::Submits == 1 && TableCellDefaultsApp::Typed == 1);
        Close(app);
    }

    void TableView_FixedColumnsScaleChange_KeepWidthAndScroll()
    {
        Session* app = OpenFor<TableCellDefaultsApp>();
        Automation::Engine* engine = app->Engine;
        TableCellDefaultsApp::Fixed = true;
        DO(engine, "prefer scale 1.25 --wait");
        const i32 initial = QueryBox(engine, S("__col_hdr:0")).Width;
        for (i32 i = 1; i <= 5; ++i)
        {
            const auto handle = QueryBox(engine, S("__col_resize:0"));
            const Physical::Point from = { handle.X + handle.Width / 2, handle.Y + handle.Height / 2 };
            Pointer(engine, S("down"), from);
            Pointer(engine, S("move"), { from.X + 41, from.Y });
            Pointer(engine, S("up"), { from.X + 41, from.Y });
            DO(engine, "wait");
            CHECK(QueryBox(engine, S("__col_hdr:0")).Width == initial + 41 * i);
        }

        DO(engine, "prefer scale 1 --wait");
        DO(engine, "scroll table --by 60,0 --wait");
        const i32 left = QueryBox(engine, S("table")).X - QueryBox(engine, S("__col_hdr:0")).X;
        CHECK(left > 50);
        DO(engine, "prefer scale 2 --wait");
        CHECK(abs(QueryBox(engine, S("table")).X - QueryBox(engine, S("__col_hdr:0")).X - left * 2) <= 1);
        Close(app);
    }

    void TableView_CellDefaults_ScopeAlignmentAndTruncation()
    {
        Session* app = OpenFor<TableCellDefaultsApp>({ 640, 400 });
        DO(app->Engine, "wait");

        DO(app->Engine, "assert description wrap == false");
        DO(app->Engine, "assert description overflow == ellipsis");
        DO(app->Engine, "assert description truncated == true");
        DO(app->Engine, "assert description alignment == middleLeft");
        DO(app->Engine, "assert size alignment == middleRight");
        DO(app->Engine, "assert size overflow == ellipsis");

        DO(app->Engine, "assert after wrap == true");
        DO(app->Engine, "assert after overflow == hidden");
        Close(app);
    }

    void TableView_AsymmetricPadding_PreservesColumnBoundaries()
    {
        Session* app = OpenFor<TableCellDefaultsApp>({ 640, 400 });
        auto* engine = app->Engine;
        DO(engine, "wait");
        const auto boundary = QueryBox(engine, S("__col_hdr:1")).X;
        TableCellDefaultsApp::Padded = true;
        DO(engine, "step 3");
        CHECK(QueryBox(engine, S("__col_hdr:1")).X == boundary);
        CHECK(QueryBox(engine, S("__cell:1")).X == boundary);
        CHECK(QueryBox(engine, S("description")).X == QueryBox(engine, S("__cell:0")).X + 12);
        Close(app);
    }

    struct TableIndexSelectionApp
    {
        static inline UI::TableView::State* Table = nullptr;
        static inline u64 Records[8] = {};
        static inline const u8 SkipThird[8] = { 1, 1, 0, 1, 1, 1, 1, 1 };
        static inline i64 Count = 8;
        static inline bool UseRowIDs = false, UseSelectable = false;

        static void Order(bool descending)
        {
            for (u64 i = 0; i < 8; ++i) Records[i] = descending ? 8 - i : i + 1;
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Table = UI::TableView::MakeState();
            Count = 8;
            UseRowIDs = UseSelectable = false;
            Order(true);
        }
        static void Shutdown() { UI::TableView::ReleaseState(Table); }

        static void Build()
        {
            UI::TableView::Column column = {};
            column.Header = S("Name");
            UI::TableView::Params params = {};
            params.ItemCount = Count;
            params.RowIDs = UseRowIDs ? Records : nullptr;
            params.RowSelectable = UseSelectable ? SkipThird : nullptr;
            params.RowHeight = UI::SizePixels(24);
            params.Columns = &column;
            params.ColumnCount = 1;
            params.MultiSelect = true;
            UI::TableView::Begin(S("table"), Table, params, UI::TableView::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(160)));
            for (i64 row = UI::TableView::FirstVisibleRow(Table); row < UI::TableView::LastVisibleRow(Table); ++row)
            {
                UI::TableView::BeginRow(Table, row, Records[row]);
                UI::TableView::EndRow(Table);
            }
            UI::TableView::End(Table);
        }

        static Session* Open()
        {
            Session* app = OpenFor<TableIndexSelectionApp>({ 640, 400 });
            DO(app->Engine, "wait");
            return app;
        }
    };

    void TableView_WithoutRowIDs_SelectsByIndex()
    {
        using App = TableIndexSelectionApp;
        Session* app = App::Open();
        Automation::Engine* engine = app->Engine;

        DO(engine, "click __row:8 --wait");
        DO(engine, "step 3");
        DO(engine, "assert table cursorKey == 1");
        DO(engine, "assert table selectionCount == 1");
        DO(engine, "assert __row:8 selected == true");
        DO(engine, "assert __row:7 selected == false");

        DO(engine, "key arrow-down --wait");
        DO(engine, "assert table cursorKey == 2");
        DO(engine, "assert __row:7 selected == true");
        DO(engine, "key Shift+arrow-down --wait");
        DO(engine, "assert table selectionCount == 2");
        DO(engine, "assert __row:6 selected == true");

        DO(engine, "click __row:8 --wait");
        DO(engine, "click __row:6 --modifiers primary --wait");
        DO(engine, "assert table selectionCount == 2");
        DO(engine, "assert __row:7 selected == false");
        DO(engine, "click __row:8 --wait");
        DO(engine, "click __row:5 --modifiers Shift --wait");
        DO(engine, "assert table selectionCount == 4");
        DO(engine, "drag __row:7 --to __row:5 --wait");
        DO(engine, "assert table selectionCount == 3");
        DO(engine, "key Primary+a --wait");
        DO(engine, "assert table selectionCount == 8");

        App::UseSelectable = true;
        DO(engine, "step 3");
        DO(engine, "assert table selectionCount == 7");
        DO(engine, "assert __row:6 selected == false");
        Close(app);
    }

    void TableView_WithoutRowIDsRowsChange_KeepsExistingIndices()
    {
        using App = TableIndexSelectionApp;
        Session* app = App::Open();
        Automation::Engine* engine = app->Engine;

        DO(engine, "click __row:7 --wait");
        App::Order(false);
        DO(engine, "step 3");
        DO(engine, "assert table cursorKey == 2");
        DO(engine, "assert table selectionCount == 1");
        DO(engine, "assert __row:2 selected == true");

        DO(engine, "click __row:4 --wait");
        DO(engine, "key Primary+a --wait");
        App::Count = 3;
        DO(engine, "step 3");
        DO(engine, "assert table selectionCount == 3");
        DO(engine, "assert table cursorKey == null");
        App::Count = 8;
        DO(engine, "step 3");
        DO(engine, "assert table selectionCount == 3");
        DO(engine, "assert __row:4 selected == false");
        DO(engine, "key arrow-down --wait");
        DO(engine, "assert table cursorKey == 1");

        App::Count = 0;
        DO(engine, "step 3");
        DO(engine, "key arrow-down --wait");
        DO(engine, "assert table selectionCount == 0");
        DO(engine, "assert table cursorKey == null");
        Close(app);
    }

    void TableView_RowIDsAddedOrRemoved_DropsOldSelection()
    {
        using App = TableIndexSelectionApp;
        Session* app = App::Open();
        Automation::Engine* engine = app->Engine;

        for (const bool useRowIDs : { true, false })
        {
            DO(engine, "click __row:7 --wait");
            DO(engine, "assert table selectionCount == 1");
            App::UseRowIDs = useRowIDs;
            DO(engine, "step 3");
            DO(engine, "assert table selectionCount == 0");
            DO(engine, "assert table cursorKey == null");
        }

        App::UseRowIDs = true;
        UI::TableView::SelectOnlyRow(App::Table, 7);
        DO(engine, "step 3");
        DO(engine, "assert table cursorKey == 7");
        DO(engine, "assert __row:7 selected == true");
        Close(app);
    }

    struct TableUnitsApp
    {
        static inline UI::TableView::State* Table = nullptr;
        static inline UI::ListView::State* List = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Table = UI::TableView::MakeState();
            List = UI::ListView::MakeState();
        }
        static void Shutdown()
        {
            UI::TableView::ReleaseState(Table);
            UI::ListView::ReleaseState(List);
        }

        static void Build()
        {
            using namespace UI;
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()));
            static const u64 id = 1;
            TableView::Column columns[] = {
                { .PixelWidth = SizePixels(Sp(50)), .SizeKind = Collections::ColumnSizeKind::Pixels },
                { .GridWidth = SizePhysical(120) },
                { .MinWidth = SizePixels(Sp(60)), .SizeKind = Collections::ColumnSizeKind::Fit },
            };
            TableView::Begin(S("table"), Table,
                { .ItemCount = 1, .RowIDs = &id, .Columns = columns, .ColumnCount = 3, .ColumnLayout = TableView::ColumnLayoutMode::Fixed, .ShowHeader = false },
                TableView::Options{}.Height(SizePixels(100)));
            TableView::BeginRow(Table, 0, id);
            for (u32 column = 0; column < 3; ++column)
            {
                TableView::BeginCell(Table, column);
                BeginContainer(KeyedID(S("content"), column), ElementOptions{}.Width(SizeFill()).Height(SizePixels(4)));
                EndContainer();
                TableView::EndCell(Table);
            }
            TableView::EndRow(Table);
            TableView::End(Table);

            ListView::Begin(S("list"), List, { .Rows = { .Count = 1, .UniformRowHeight = TableView::RowHeight(Table) } }, ListView::Options{}.Height(SizePixels(100)));
            ListView::BeginRow(List, 0, ElementOptions{});
            BeginContainer(S("row_content"), ElementOptions{}.Width(SizePixels(4)).Height(SizeFill()));
            EndContainer();
            ListView::EndRow(List);
            ListView::End(List);
            EndContainer();
        }
    };

    void TableView_ScaledDisplayAndFont_KeepsSizesInTheirUnits()
    {
        Session* app = OpenFor<TableUnitsApp>({ 800, 400 });
        auto* engine = app->Engine;
        auto theme = UI::Theme::GetBuiltInDark();
        theme.FontSize = 26;
        const auto id = UI::Theme::IdOf(S("Large"));
        CHECK(UI::Theme::Set(id, theme, false) && UI::Settings::SetTheme(id));
        DO(engine, "prefer scale 1.5");
        DO(engine, "step 3");

        const auto size = [&](const SChar* target)
        {
            const Physical::Rect box = QueryBorderBox(engine, target);
            return Physical::Point{ box.Right - box.Left, box.Bottom - box.Top };
        };
        CHECK(size(S("content:0")).X == 150);
        CHECK(size(S("content:1")).X == 120);
        CHECK(size(S("content:2")).X == 180);

        const UI::Size rowHeight = UI::ControlMinHeight();
        CHECK(UI::TableView::RowHeight(TableUnitsApp::Table).Value == rowHeight.Value);
        CHECK(size(S("row_content")).Y == (i32)rowHeight.Value);
        Close(app);
    }

    struct TableColumnReorderApp
    {
        static inline UI::TableView::State* Table = nullptr;
        static inline u32 Order[4] = { 0, 1, 2, 3 };
        static inline const u64 RowIDs[4] = { 1, 2, 3, 4 };
        static inline bool HideSecond = true;
        static inline i32 LastReorderFrom = -1;
        static inline i32 LastReorderTo = -1;
        static inline u32 ReorderCount = 0, SortCount = 0;

        static void Initialize(SArena*, SArena*, const SChar*) { Table = UI::TableView::MakeState(); }
        static void Shutdown()
        {
            UI::TableView::ReleaseState(Table);
            Table = nullptr;
        }

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            const SChar* names[4] = { S("Col0"), S("Col1"), S("Col2"), S("Col3") };
            Collections::Column cols[4] = {};
            for (u32 i = 0; i < 4; i++)
            {
                const u32 id = Order[i];
                cols[i].Header = names[id];
                cols[i].Sortable = true;
                cols[i].ColumnKey = id + 1;
                cols[i].SizeKind = Collections::ColumnSizeKind::Pixels;
                cols[i].PixelWidth = SizePixels(120);
                cols[i].Hidden = (id == 1) && HideSecond;
            }

            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(16)).Gap(8));

            BeginContainer(S("actions"), ElementOptions{}.Row().Gap(8).Height(SizeFit()));
            if (Button::Build(S("select_all"), SString_Literal(arena, S("Select All"))).Activated()) TableView::SelectAll(Table);
            if (Button::Build(S("clear_sel"), SString_Literal(arena, S("Clear"))).Activated()) TableView::ClearSelection(Table);
            if (Button::Build(S("toggle_hide"), SString_Literal(arena, S("Toggle Hide"))).Activated()) HideSecond = !HideSecond;
            EndContainer();

            TableView::Params params = {};
            params.Columns = cols;
            params.ColumnCount = 4;
            params.ItemCount = 4;
            params.RowIDs = RowIDs;
            params.MultiSelect = true;
            params.FrozenColumnCount = 1;
            params.AllowColumnReorder = true;

            TableView::Begin(S("tbl"), Table, params, TableView::Options{}.Width(SizeFill()).Height(SizePixels(240)));
            for (i64 r = TableView::FirstVisibleRow(Table); r < TableView::LastVisibleRow(Table); r++)
            {
                TableView::BeginRow(Table, r, RowIDs[r]);
                for (u32 c = 0; c < 4; c++)
                {
                    TableView::BeginCell(Table, c);
                    SChar buf[24] = {};
                    SStr_Format(buf, S("R%uC%u"), (u32)r, Order[c]);
                    Text(S("v"), SString_FromCStr(arena, buf));
                    TableView::EndCell(Table);
                }
                TableView::EndRow(Table);
            }
            const TableView::Result endRes = TableView::End(Table);
            if (endRes.SortChanged) SortCount++;
            if (endRes.ColumnsReordered && endRes.ReorderFromColumn >= 0 && endRes.ReorderToColumn >= 0)
            {
                LastReorderFrom = endRes.ReorderFromColumn;
                LastReorderTo = endRes.ReorderToColumn;
                ReorderCount++;
                const u32 from = (u32)endRes.ReorderFromColumn;
                const u32 to = (u32)endRes.ReorderToColumn;
                const u32 moved = Order[from];
                if (from < to)
                {
                    for (u32 i = from; i < to; i++) Order[i] = Order[i + 1];
                }
                else
                {
                    for (u32 i = from; i > to; i--) Order[i] = Order[i - 1];
                }
                Order[to] = moved;
            }

            EndContainer();
        }
    };

    void TableView_ColumnReorder_RespectsHiddenAndFrozenColumns()
    {
        TableColumnReorderApp::Order[0] = 0;
        TableColumnReorderApp::Order[1] = 1;
        TableColumnReorderApp::Order[2] = 2;
        TableColumnReorderApp::Order[3] = 3;
        TableColumnReorderApp::HideSecond = true;
        TableColumnReorderApp::LastReorderFrom = -1;
        TableColumnReorderApp::LastReorderTo = -1;
        TableColumnReorderApp::ReorderCount = TableColumnReorderApp::SortCount = 0;

        Session* app = OpenFor<TableColumnReorderApp>({ 720, 420 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");

        DO(engine, "assert __col_hdr:0 geometry.border.width > 0");
        DO(engine, "assert __col_hdr:1 missing");
        DO(engine, "assert __col_hdr:2 geometry.border.width > 0");
        DO(engine, "assert __col_hdr:3 geometry.border.width > 0");

        DO(engine, "click select_all");
        CHECK(UI::TableView::SelectionCount(TableColumnReorderApp::Table) == 4);
        DO(engine, "click clear_sel");
        CHECK(UI::TableView::SelectionCount(TableColumnReorderApp::Table) == 0);

        DragBurst(app, S("__col_hdr:2"), 2, 0);
        CHECK(TableColumnReorderApp::SortCount == 1);
        DragBurst(app, S("__col_hdr:2"), 20, 0, true);
        CHECK(TableColumnReorderApp::SortCount == 1 && !TableColumnReorderApp::ReorderCount);

        DO(engine, "drag __col_hdr:2 --to __col_hdr:3");
        CHECK(TableColumnReorderApp::ReorderCount == 1);
        CHECK(TableColumnReorderApp::LastReorderFrom == 2);
        CHECK(TableColumnReorderApp::LastReorderTo == 3);
        CHECK(TableColumnReorderApp::Order[2] == 3);
        CHECK(TableColumnReorderApp::Order[3] == 2);

        DO(engine, "drag __col_hdr:0 --to __col_hdr:2");
        CHECK(TableColumnReorderApp::ReorderCount == 1);
        CHECK(TableColumnReorderApp::Order[0] == 0);
        DragBurst(app, S("__col_hdr:3"), -120, 0);
        CHECK((Host::GetLastOutput(app->Host).Reasons & UI::FrameReason::Input) != 0);
        CHECK(TableColumnReorderApp::ReorderCount == 2 && TableColumnReorderApp::SortCount == 1);

        DO(engine, "click toggle_hide");
        DO(engine, "assert __col_hdr:1 exists");
        DO(engine, "assert __col_hdr:1 geometry.border.width > 0");

        Close(app);
    }
}
