#include "tests/ui/support.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/composites/collections/tree_view.h"
#include "loopui/ui/settings.h"

namespace UiTests
{
    struct TreeExpansionApp
    {
        static inline UI::TreeView::State* Tree = nullptr;
        static inline UI::TreeView::Node* Nodes = nullptr;
        static inline i64 NodeCount = 0;

        static void Initialize(SArena*, SArena*, const SChar*) { Tree = UI::TreeView::MakeState(); }
        static void Shutdown() { UI::TreeView::ReleaseState(Tree); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            if (UI::Button::Build(S("expand"), SString_Literal(frame, S("Expand"))).Activated()) UI::TreeView::ExpandAll(Tree);
            if (UI::Button::Build(S("collapse"), SString_Literal(frame, S("Collapse"))).Activated()) UI::TreeView::CollapseAll(Tree);
            if (UI::Button::Build(S("close_two"), SString_Literal(frame, S("Close 2"))).Activated()) UI::TreeView::SetExpanded(Tree, 2, false);
            static const u64 s_first = 1;
            if (UI::Button::Build(S("open_first"), SString_Literal(frame, S("Open 1"))).Activated())
                UI::TreeView::SetSubtreesExpanded(Tree, Nodes, NodeCount, &s_first, 1, true);
            if (UI::Button::Build(S("close_first"), SString_Literal(frame, S("Close 1"))).Activated())
                UI::TreeView::SetSubtreesExpanded(Tree, Nodes, NodeCount, &s_first, 1, false);
            if (UI::Button::Build(S("reveal"), SString_Literal(frame, S("Reveal 3"))).Activated()) UI::TreeView::RevealNode(Tree, 3);
            UI::TreeView::Params params = {};
            params.Nodes = Nodes;
            params.NodeCount = NodeCount;
            params.NodesRevision = 1;
            UI::TreeView::Begin(S("tree"), Tree, params, UI::TreeView::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(240)));
            for (i64 row = UI::TreeView::FirstVisibleRow(Tree); row < UI::TreeView::LastVisibleRow(Tree); ++row)
            {
                UI::TreeView::BeginRow(Tree, row);
                UI::TreeView::EndRow(Tree);
            }
            UI::TreeView::End(Tree);
        }

        static Session* Open(UI::TreeView::Node* nodes, i64 count)
        {
            Nodes = nodes;
            NodeCount = count;
            return OpenFor<TreeExpansionApp>();
        }
    };

    void TreeView_ExpandAll_ReachesUnseenDescendants()
    {
        UI::TreeView::Node nodes[5] = { { 1, 0, true }, { 2, 1, true }, { 3, 2, false }, { 4, 0, true }, { 5, 4, false } };
        Session* app = TreeExpansionApp::Open(nodes, 5);
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        DO(engine, "assert tree count == 2");
        DO(engine, "click expand --wait");
        DO(engine, "assert tree count == 5");
        DO(engine, "click close_two --wait");
        DO(engine, "assert tree count == 4");
        {
            const u16 fontSize = UI::Em(UI::Theme::Type::Caption);
            const u16 down = Renderer::MeasureIcon(UI::IconId::ChevronDown, fontSize).LineBox.Width;
            const u16 right = Renderer::MeasureIcon(UI::IconId::ChevronRight, fontSize).LineBox.Width;
            const u64 expected = max(UI::Sp(UI::Theme::Spacing::L), max(down, right));
            const u64 expandedW = QueryNumber(engine, S("query __tv_chevron --in __row:1 --fields geometry.border"), { S("geometry"), S("border"), S("width") });
            const u64 collapsedW = QueryNumber(engine, S("query __tv_chevron --in __row:2 --fields geometry.border"), { S("geometry"), S("border"), S("width") });
            const u64 leafW = QueryNumber(engine, S("query __tv_leaf_spacer --in __row:5 --fields geometry.border"), { S("geometry"), S("border"), S("width") });
            const u64 expandedIconW = QueryNumber(engine, S("query __icon --in __row:1 --fields geometry.border"), { S("geometry"), S("border"), S("width") });
            const u64 collapsedIconW = QueryNumber(engine, S("query __icon --in __row:2 --fields geometry.border"), { S("geometry"), S("border"), S("width") });
            CHECK(expandedW == expected && collapsedW == expected && leafW == expected);
            CHECK(expandedIconW <= expandedW && collapsedIconW <= collapsedW);
        }
        DO(engine, "click collapse --wait");
        DO(engine, "assert tree count == 2");
        DO(engine, "click expand --wait");
        DO(engine, "assert tree count == 5");
        DO(engine, "click collapse --wait");
        DO(engine, "click open_first --wait");
        DO(engine, "assert tree count == 4");
        DO(engine, "click close_first --wait");
        DO(engine, "assert tree count == 2");
        Close(app);
    }

    void TreeView_UnorderedNodes_PreservesHierarchyAndSkipsCycles()
    {
        UI::TreeView::Node nodes[9] = {
            { 3, 2, false }, { 5, 4, false }, { 1, 0, true }, { 2, 1, true }, { 6, 1, false },
            { 4, 0, true }, { 90, 91, true }, { 91, 90, true }, { 92, 92, true },
        };
        Session* app = TreeExpansionApp::Open(nodes, 9);
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        DO(engine, "assert tree count == 2");
        CHECK(UI::TreeView::Row(TreeExpansionApp::Tree, 0).NodeID == 1 && UI::TreeView::Row(TreeExpansionApp::Tree, 1).NodeID == 4);

        DO(engine, "click expand --wait");
        DO(engine, "assert tree count == 6");
        const u64 expectedIDs[6] = { 1, 2, 3, 6, 4, 5 };
        const u8 expectedDepths[6] = { 0, 1, 2, 1, 0, 1 };
        for (i64 i = 0; i < 6; ++i)
        {
            const UI::TreeView::RowInfo row = UI::TreeView::Row(TreeExpansionApp::Tree, i);
            CHECK(row.NodeID == expectedIDs[i] && row.IndentLevel == expectedDepths[i]);
        }

        DO(engine, "click collapse --wait");
        DO(engine, "click open_first --wait");
        DO(engine, "assert tree count == 5");
        DO(engine, "click close_first --wait");
        DO(engine, "assert tree count == 2");
        DO(engine, "click reveal --wait");
        DO(engine, "assert tree count == 5");
        CHECK(UI::TreeView::CursorNodeID(TreeExpansionApp::Tree) == 3);
        Close(app);
    }

    struct TreeColumnRemovalApp
    {
        static inline UI::TreeView::State* Tree = nullptr;
        static inline UI::TreeView::Node Nodes[2] = {};
        static inline bool Columns = true;
        static inline bool Compact = false;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Tree = UI::TreeView::MakeState();
            Nodes[0] = { 1, 0, false };
            Nodes[1] = { 2, 0, false };
            Columns = true;
            Compact = false;
        }

        static void Shutdown() { UI::TreeView::ReleaseState(Tree); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            if (UI::Button::Build(S("drop_columns"), SString_Literal(frame, S("Drop columns"))).Activated()) Columns = false;
            UI::TreeView::Column columns[2] = {};
            columns[0].Header = S("Name");
            columns[1].Header = S("Size");
            UI::TreeView::Params params = {};
            params.Nodes = Nodes;
            params.NodeCount = 2;
            params.NodesRevision = 1;
            params.Columns = Columns ? columns : nullptr;
            params.ColumnCount = Columns ? 2 : 0;
            auto options = UI::TreeView::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(200));
            if (Compact) params.RowHeight = 12;
            else options.BorderRadius(UI::BorderRadius(32));
            UI::TreeView::Begin(S("tree"), Tree, params, options);
            for (i64 row = UI::TreeView::FirstVisibleRow(Tree); row < UI::TreeView::LastVisibleRow(Tree); ++row)
            {
                UI::TreeView::BeginRow(Tree, row);
                for (u32 column = 0; column < params.ColumnCount; column++)
                {
                    UI::TreeView::BeginCell(Tree, column);
                    UI::TreeView::EndCell(Tree);
                }
                UI::TreeView::EndRow(Tree);
            }
            UI::TreeView::End(Tree);
        }
    };

    void TreeView_RemoveColumns_PreservesRows()
    {
        Session* app = OpenFor<TreeColumnRemovalApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        DO(engine, "assert __col_hdr:1");
        const i32 left = QueryBox(engine, S("tree")).X;
        const auto gridRow = QueryBox(engine, S("__row:1"));
        CHECK(gridRow.X == left + 1 && gridRow.X == QueryBox(engine, S("__col_hdr:0")).X && gridRow.Radius == 0);
        DO(engine, "click drop_columns --wait");
        DO(engine, "wait --frames 3");
        DO(engine, "assert __col_hdr:1 missing");
        DO(engine, "assert tree count == 2");
        const auto row = QueryBox(engine, S("__row:1"));
        CHECK(row.X > left + 3 && row.Radius == row.Height / 2);
        Close(app);
    }

    void TreeView_CompactRows_KeepClearOfPanelCorners()
    {
        Session* app = OpenFor<TreeColumnRemovalApp>();
        auto* engine = app->Engine;
        TreeColumnRemovalApp::Columns = false;
        TreeColumnRemovalApp::Compact = true;
        CHECK(UI::Settings::SetRoundnessPercent(320));
        DO(engine, "wait --frames 3");
        const auto panel = QueryBox(engine, S("tree"));
        const auto row = QueryBox(engine, S("__row:1"));
        CHECK(row.Height == 12 && row.Radius == row.Height / 2);
        const i32 dx = panel.X + panel.Radius - row.X - row.Radius;
        const i32 dy = panel.Y + panel.Radius - row.Y - row.Radius;
        const i32 clearance = panel.Radius - 1 - row.Radius;
        CHECK(dx * dx + dy * dy < clearance * clearance);
        Close(app);
    }
}
