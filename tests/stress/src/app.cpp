#include "loopui/pch.h"
#include "loopui/host/app.h"
#include "loopui/ui/components/controls/app_bar.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/composites/collections/table_view.h"
#include "loopui/ui/components/composites/collections/tree_view.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"

namespace App
{
    namespace
    {
        constexpr u32 c_cardCounts[] = { 10, 50, 200, 500 };
        constexpr u32 c_depths[] = { 0, 2, 4, 6 };
        constexpr u32 c_rowCounts[] = { 1000, 100000, 1000000 };
        constexpr u32 c_maxRows = 1000000;

        struct State
        {
            u32 Cards = 10;
            u32 Depth = 2;
            u32 Lists = 0;
            u32 Kind = 0;
            u32 Rows = 1000;
            UI::ListView::State* List = nullptr;
            UI::TableView::State* Table = nullptr;
            UI::TreeView::State* Tree = nullptr;
            UI::ListView::RowInfo* ListRows = nullptr;
            u64* TableIDs = nullptr;
            UI::TreeView::Node* Nodes = nullptr;
            UI::TableView::Column Columns[3] = {};
        };

        State* g = nullptr;

        SString Label(const SChar* text) { return SString_FromCStr(UI::GetArena(), text); }

        SString Format(const SChar* format, u32 value)
        {
            SChar text[64];
            SStr_Format(text, format, value);
            return Label(text);
        }

        void Choice(const SChar* prefix, u32 value, u32* current)
        {
            UI::ButtonOptions options = UI::ButtonOptions{}.Small();
            if (value == *current) options.Primary();
            if (UI::Button(UI::KeyedID(prefix, value), Format(S("%u"), value), options).Activated()) *current = value;
        }

        void Toolbar()
        {
            UI::BeginContainer(S("toolbar"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::S)));
            {
                UI::Text(S("cards_label"), Label(S("Cards")));
                for (u32 count : c_cardCounts) Choice(S("cards"), count, &g->Cards);
                UI::Text(S("depth_label"), Label(S("Depth")), UI::TextOptions{}.Margin(UI::Margin(0, 0, 0, UI::Sp(UI::Theme::Spacing::L))));
                for (u32 depth : c_depths) Choice(S("depth"), depth, &g->Depth);
                UI::Text(S("lists_label"), Label(S("Lists")), UI::TextOptions{}.Margin(UI::Margin(0, 0, 0, UI::Sp(UI::Theme::Spacing::L))));
                Choice(S("lists"), 0, &g->Lists);
                Choice(S("lists"), 1, &g->Lists);
                for (u32 rows : c_rowCounts) Choice(S("rows"), rows, &g->Rows);
                UI::Text(S("kind_label"), Label(S("Kind")), UI::TextOptions{}.Margin(UI::Margin(0, 0, 0, UI::Sp(UI::Theme::Spacing::L))));
                for (u32 kind = 0; kind <= 5; kind++) Choice(S("kind"), kind, &g->Kind);
                UI::Text(S("elements"), Format(S("%u elements"), UI::GetElementPoolCount()),
                    UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)).Margin(UI::Margin(0, 0, 0, UI::Sp(UI::Theme::Spacing::L))));
            }
            UI::EndContainer();
        }

        void Field(u32 index, u32 depth)
        {
            UI::BeginContainer(UI::KeyedID(S("field"), index), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::XS)));
            UI::Icon(S("icon"), UI::IconId::Folder);
            UI::Text(S("name"), Format(S("Field %u"), index), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
            UI::Text(S("value"), Format(S("%u items"), index * 7 + depth));
            UI::EndContainer();
        }

        void Group(u32 index, u32 depth)
        {
            if (depth == 0)
            {
                Field(index, depth);
                return;
            }

            UI::ElementOptions options = UI::ElementOptions{}.Gap(UI::Sp(UI::Theme::Spacing::S)).Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XS)));
            if (depth % 2) options.Row().AlignItems(UI::AlignItems::Start);
            else options.Column().BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border)).Border(UI::Border(1)).BorderRadius(UI::BorderRadius(4));
            UI::BeginContainer(UI::KeyedID(S("group"), index), options);
            {
                Field(0, depth);
                Group(1, depth - 1);
                Group(2, depth - 1);
            }
            UI::EndContainer();
        }

        void Card(u32 index)
        {
            UI::BeginContainer(UI::KeyedID(S("card"), index), UI::ElementOptions{}
                                                                  .Width(UI::SizeFill())
                                                                  .Column()
                                                                  .Gap(UI::Sp(UI::Theme::Spacing::S))
                                                                  .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::M)))
                                                                  .Border(UI::Border(1))
                                                                  .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border))
                                                                  .BorderRadius(UI::BorderRadius(8))
                                                                  .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface)));
            {
                UI::BeginContainer(S("header"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::S)));
                {
                    UI::Icon(S("icon"), UI::IconId::Mail);
                    UI::Text(S("title"), Format(S("Card %u"), index), UI::TextOptions{}.Bold());
                    UI::Badge(S("state"), Label(index % 3 ? S("Open") : S("Closed")), index % 3 ? UI::BadgeOptions{}.Accent() : UI::BadgeOptions{});
                    UI::BeginContainer(S("spacer"), UI::ElementOptions{}.Width(UI::SizeFill()));
                    UI::EndContainer();
                    UI::Button(S("open"), Label(S("Open")), UI::ButtonOptions{}.Small());
                    UI::Button(S("share"), Label(S("Share")), UI::ButtonOptions{}.Small().Ghost());
                }
                UI::EndContainer();

                UI::Text(S("body"), Label(S("A paragraph that wraps across the card, long enough to take two or three lines at most widths, "
                                            "so that measuring it depends on the width the card is given.")));

                Group(0, g->Depth);

                UI::BeginContainer(S("tags"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap().Gap(UI::Sp(UI::Theme::Spacing::XS)));
                {
                    const SChar* tags[] = { S("design"), S("layout"), S("measure"), S("arrange"), S("render") };
                    for (u32 t = 0; t < 5; t++) UI::Badge(UI::KeyedID(S("tag"), t), Label(tags[t]));
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        void Elements()
        {
            constexpr u32 c_count = 30000;
            SArena* frame = UI::GetArena();
            const SString text = SString_Literal(frame, S("Label"));
            UI::BeginContainer(S("elements"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(400)).Row().FlexWrap().Overflow(UI::Overflow::Hidden));
            for (u32 i = 0; i < c_count; i++)
            {
                const SChar* id = UI::KeyedID(S("e"), i);
                switch (g->Kind)
                {
                case 1: UI::MakeElement(id, UI::ElementOptions{}.Width(UI::SizePixels(4)).Height(UI::SizePixels(4))); break;
                case 2: UI::Text(id, text); break;
                case 3: UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizePixels(4)).Height(UI::SizePixels(4))); UI::EndContainer(); break;
                case 4: UI::Icon(id, UI::IconId::Folder); break;
                case 5: UI::Button(id, text); break;
                }
            }
            UI::EndContainer();
        }

        void Lists()
        {
            UI::BeginContainer(S("lists"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Gap(UI::Sp(UI::Theme::Spacing::M)));
            {
                UI::ListView::Params list = {};
                list.Rows = { g->ListRows, (i64)g->Rows };
                list.RowsRevision = 1;
                UI::ListView::Begin(S("list"), g->List, list, UI::ListView::Options{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
                for (i64 i = 0; i < UI::ListView::BuildRowCount(g->List); i++)
                {
                    const i64 row = UI::ListView::BuildRowIndex(g->List, i);
                    UI::ListView::BeginRow(g->List, row);
                    UI::Text(S("label"), Format(S("Item %u"), (u32)row));
                    UI::ListView::EndRow(g->List);
                }
                UI::ListView::End(g->List);

                UI::TableView::Params table = {};
                table.ItemCount = g->Rows;
                table.RowIDs = g->TableIDs;
                table.RowsRevision = 1;
                table.Columns = g->Columns;
                table.ColumnCount = 3;
                table.MultiSelect = true;
                UI::TableView::Begin(S("table"), g->Table, table, UI::TableView::Options{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
                for (i64 row = UI::TableView::FirstVisibleRow(g->Table); row < UI::TableView::LastVisibleRow(g->Table); row++)
                {
                    UI::TableView::BeginRow(g->Table, g->TableIDs[row]);
                    for (u32 c = 0; c < 3; c++)
                    {
                        UI::TableView::BeginCell(g->Table);
                        UI::Text(S("cell"), Format(c == 0 ? S("Row %u") : c == 1 ? S("%u KB") : S("Kind %u"), (u32)(row * (c + 1))));
                        UI::TableView::EndCell(g->Table);
                    }
                    UI::TableView::EndRow(g->Table);
                }
                UI::TableView::End(g->Table);

                UI::TreeView::Params tree = {};
                tree.Nodes = g->Nodes;
                tree.NodeCount = g->Rows;
                tree.NodesRevision = 1;
                tree.MultiSelect = true;
                UI::TreeView::Begin(S("tree"), g->Tree, tree, UI::TreeView::Options{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
                for (i64 row = UI::TreeView::FirstVisibleRow(g->Tree); row < UI::TreeView::LastVisibleRow(g->Tree); row++)
                {
                    UI::TreeView::BeginRow(g->Tree);
                    UI::Text(S("label"), Format(S("Node %u"), (u32)UI::TreeView::Row(g->Tree, row).NodeID));
                    UI::TreeView::EndRow(g->Tree);
                }
                UI::TreeView::End(g->Tree);
            }
            UI::EndContainer();
        }
    }

    void Configure(Host::Config& config) { config.AppName = S("Stress"); }

    void Initialize(SArena* permanentArena, SArena*, const SChar*)
    {
        g = SArena_PushAndZeroStruct(permanentArena, State);
        *g = {};
        g->List = UI::ListView::MakeState(permanentArena);
        g->Table = UI::TableView::MakeState(permanentArena);
        g->Tree = UI::TreeView::MakeState(permanentArena);
        g->ListRows = (UI::ListView::RowInfo*)SArena_Alloc(permanentArena, sizeof(UI::ListView::RowInfo) * c_maxRows, alignof(UI::ListView::RowInfo));
        g->TableIDs = (u64*)SArena_Alloc(permanentArena, sizeof(u64) * c_maxRows, alignof(u64));
        g->Nodes = (UI::TreeView::Node*)SArena_Alloc(permanentArena, sizeof(UI::TreeView::Node) * c_maxRows, alignof(UI::TreeView::Node));
        for (u32 i = 0; i < c_maxRows; i++)
        {
            g->ListRows[i] = { .Key = (u64)i + 1, .Height = i % 5 == 0 ? 48.0f : 32.0f };
            g->TableIDs[i] = (u64)i + 1;
            g->Nodes[i] = { (u64)i + 1, i % 10 == 0 ? 0 : (u64)(i / 10 * 10) + 1, i % 10 == 0 };
        }
        const SChar* headers[] = { S("Name"), S("Size"), S("Kind") };
        for (u32 c = 0; c < 3; c++) g->Columns[c].Header = headers[c];
        UI::TreeView::ExpandAll(g->Tree);
    }

    void Begin() {}

    void Build()
    {
        UI::BeginAppBar(S("app_bar"));
        {
            UI::Text(S("title"), Label(S("Layout stress")));
            UI::AppBarPlatformControls();
        }
        UI::EndAppBar();

        const u16 gutter = UI::Sp(UI::Theme::Spacing::XL);
        UI::BeginContainer(S("page"), UI::ElementOptions{}
                                          .Width(UI::SizeFill())
                                          .Height(UI::SizeFill())
                                          .Column()
                                          .Gap(gutter)
                                          .Padding(UI::Padding((u16)(UI::AppBarHeight() + gutter), gutter, gutter, gutter))
                                          .Overflow(UI::Overflow::Auto));
        {
            Toolbar();
            if (g->Kind) Elements();
            else if (g->Lists) Lists();
            else
            {
                UI::BeginContainer(S("cards"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::M)));
                for (u32 i = 0; i < g->Cards; i++) Card(i);
                UI::EndContainer();
            }
        }
        UI::EndContainer();
    }

    void End() {}

    void Shutdown()
    {
        UI::ListView::ReleaseState(g->List);
        UI::TableView::ReleaseState(g->Table);
        UI::TreeView::ReleaseState(g->Tree);
    }
}
