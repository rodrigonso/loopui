#include "loopui/loopui.h"
#include "controls.h"

namespace Controls
{
    namespace
    {
        struct FileRow
        {
            u32 Id = 0;
            u32 SizeKb = 0;
            SChar Name[32] = {};
            const SChar* Kind = nullptr;
        };

        struct State
        {
            UI::ListView::State* Notes = nullptr;
            UI::GridView::State* Tiles = nullptr;
            UI::TreeView::State* Tree = nullptr;
            UI::TableView::State* Files = nullptr;
            UI::FilterableListView::State* Countries = nullptr;
            UI::CommandPalette::State* Palette = nullptr;
            UI::ChatView::State* Chat = nullptr;
            UI::Accordion::State* ChatDetails = nullptr;
            UI::DropdownMenu::State* ChatMenu = nullptr;
            SArray<UI::Markdown::State*> Messages = {};

            u32 NoteOrder[6] = { 0, 1, 2, 3, 4, 5 };
            FileRow Rows[120] = {};
            u32 FileOrder[120] = {};
            u64 FileRowIDs[120] = {};
            i32 SortCol = 0;
            UI::Collections::SortDirection SortDir = UI::Collections::SortDirection::Ascending;
            u32 FirstMessage = 101;
            u32 MessageCount = 40;
            SChar TreeEvent[64] = {};
            SChar Event[64] = {};
        };

        State* g = nullptr;

        constexpr const SChar* c_notes[] = {
            S("Design review"), S("Fix clipping"), S("Write tests"), S("Ship release"), S("Update docs"), S("Triage bugs"),
        };

        constexpr const SChar* c_countries[] = {
            S("Argentina"), S("Brazil"), S("Canada"), S("Denmark"), S("Egypt"), S("France"), S("Germany"), S("India"),
            S("Japan"), S("Kenya"), S("Mexico"), S("Norway"), S("Portugal"), S("Spain"), S("Sweden"), S("Uruguay"),
        };
        constexpr u32 c_countryCount = LoopUI::ArrayCount(c_countries);

        struct TreeEntry
        {
            u64 Id;
            u64 ParentId;
            const SChar* Name;
            bool HasChildren;
        };

        constexpr TreeEntry c_treeEntries[] = {
            { 1, 0, S("src"), true },
            { 2, 1, S("core"), true },
            { 3, 2, S("arena.cpp"), false },
            { 4, 2, S("string.cpp"), false },
            { 5, 1, S("ui"), true },
            { 6, 5, S("button.cpp"), false },
            { 7, 5, S("tree_view.cpp"), false },
            { 8, 0, S("tests"), true },
            { 9, 8, S("controls.test"), false },
            { 10, 0, S("README.md"), false },
        };
        constexpr u32 c_treeEntryCount = LoopUI::ArrayCount(c_treeEntries);

        constexpr const SChar* c_paletteRoot[] = {
            S("Open File"), S("Switch Theme"), S("Run Tests"), S("Export Report"), S("Change Accent"),
        };
        constexpr const SChar* c_paletteThemes[] = { S("Dark"), S("Light"), S("System") };

        bool ContainsCI(const SChar* haystack, SString needle)
        {
            const u32 nLen = SString_Length(needle);
            if (nLen == 0) return true;
            const u32 hLen = SStr_Length(haystack);
            if (nLen > hLen) return false;
            const SChar* nStr = SString_Cstr(needle);
            for (u32 i = 0; i <= hLen - nLen; i++)
            {
                bool match = true;
                for (u32 j = 0; j < nLen; j++)
                {
                    SChar a = haystack[i + j];
                    SChar b = nStr[j];
                    if (a >= S('A') && a <= S('Z')) a = (SChar)(a + 32);
                    if (b >= S('A') && b <= S('Z')) b = (SChar)(b + 32);
                    if (a != b)
                    {
                        match = false;
                        break;
                    }
                }
                if (match) return true;
            }
            return false;
        }

        void SortFiles()
        {
            for (u32 i = 0; i < 120; i++) g->FileOrder[i] = i;
            if (g->SortDir != UI::Collections::SortDirection::None)
            {
                const bool desc = g->SortDir == UI::Collections::SortDirection::Descending;
                for (u32 i = 1; i < 120; i++)
                {
                    const u32 key = g->FileOrder[i];
                    i32 j = (i32)i - 1;
                    while (j >= 0)
                    {
                        const FileRow& a = g->Rows[g->FileOrder[j]];
                        const FileRow& b = g->Rows[key];
                        i32 cmp = 0;
                        if (g->SortCol == 0) cmp = SStr_Compare(a.Name, b.Name);
                        else if (g->SortCol == 1) cmp = SStr_Compare(a.Kind, b.Kind);
                        else cmp = (i32)a.SizeKb - (i32)b.SizeKb;
                        if (desc) cmp = -cmp;
                        if (cmp <= 0) break;
                        g->FileOrder[j + 1] = g->FileOrder[j];
                        j--;
                    }
                    g->FileOrder[j + 1] = key;
                }
            }
            for (u32 i = 0; i < 120; i++) g->FileRowIDs[i] = g->Rows[g->FileOrder[i]].Id + 1;
        }

        void ListAndTree()
        {
            BeginSection(S("lists_trees"), S("ListView, TreeView and FilterableListView"));
            UI::BeginContainer(S("row"), RowOptions().AlignItems(UI::AlignItems::Start).FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::M)));
            {
                UI::BeginContainer(S("notes_col"), UI::ElementOptions{}.Width(UI::SizePixels(UI::Sp(230))).Column().Gap(UI::Sp(UI::Theme::Spacing::XS)));
                UI::Text(S("notes_title"), Label(S("Reorderable list")), UI::TextOptions{}.Bold());
                const f32 rowH = UI::ToLogical((f32)UI::GetControlMetrics().Height.Value);
                UI::ListView::RowInfo noteRows[6] = {};
                for (u32 i = 0; i < 6; i++) noteRows[i] = { .Key = g->NoteOrder[i] + 1, .Height = rowH };
                UI::ListView::Params lp = {};
                lp.Rows = { .Rows = noteRows, .Count = 6, .UniformRowHeight = rowH };
                lp.AllowReorder = true;
                lp.LabelAt = [](i64 idx, void* ctx)
                {
                    const State* s = (const State*)ctx;
                    return SString_FromCStr(UI::GetArena(), c_notes[s->NoteOrder[idx]]);
                };
                lp.LabelContext = g;
                UI::ListView::Begin(S("notes"), g->Notes, lp, UI::ListView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(190))));
                for (i64 b = 0; b < UI::ListView::VisibleRowCount(g->Notes); b++)
                {
                    const i64 r = UI::ListView::VisibleRowIndex(g->Notes, b);
                    UI::ListView::BeginRow(g->Notes, r);
                    UI::Text(S("label"), Label(c_notes[g->NoteOrder[r]]));
                    UI::ListView::EndRow(g->Notes);
                }
                const UI::ListView::Result lr = UI::ListView::End(g->Notes);
                if (lr.Reorder.Valid)
                {
                    i32 src = -1;
                    i32 dst = -1;
                    for (u32 i = 0; i < 6; i++)
                    {
                        if ((u64)(g->NoteOrder[i] + 1) == lr.Reorder.SourceKey) src = (i32)i;
                        if ((u64)(g->NoteOrder[i] + 1) == lr.Reorder.AnchorKey) dst = (i32)i;
                    }
                    if (src >= 0 && dst >= 0 && src != dst)
                    {
                        u32 target = (u32)dst;
                        if (lr.Reorder.After && src > dst) target++;
                        else if (!lr.Reorder.After && src < dst) target--;
                        if (target < 6 && (i32)target != src)
                        {
                            const u32 moved = g->NoteOrder[src];
                            if ((u32)src < target)
                                for (u32 i = (u32)src; i < target; i++) g->NoteOrder[i] = g->NoteOrder[i + 1];
                            else
                                for (u32 i = (u32)src; i > target; i--) g->NoteOrder[i] = g->NoteOrder[i - 1];
                            g->NoteOrder[target] = moved;
                            SStr_Copy(g->Event, c_notes[moved]);
                        }
                    }
                }
                UI::EndContainer();

                UI::BeginContainer(S("tree_col"), UI::ElementOptions{}.Width(UI::SizePixels(UI::Sp(260))).Column().Gap(UI::Sp(UI::Theme::Spacing::XS)));
                UI::Text(S("tree_title"), Label(S("TreeView")), UI::TextOptions{}.Bold());
                UI::TreeView::Node nodes[c_treeEntryCount] = {};
                for (u32 i = 0; i < c_treeEntryCount; i++)
                    nodes[i] = { c_treeEntries[i].Id, c_treeEntries[i].ParentId, c_treeEntries[i].HasChildren };
                UI::TreeView::Params tp = {};
                tp.Nodes = nodes;
                tp.NodeCount = c_treeEntryCount;
                tp.MultiSelect = true;
                tp.ShowHeader = false;
                tp.LabelAt = [](i64 idx, void*)
                {
                    return (idx >= 0 && idx < (i64)c_treeEntryCount) ? SString_FromCStr(UI::GetArena(), c_treeEntries[idx].Name) : SString{};
                };
                UI::TreeView::Begin(S("tree"), g->Tree, tp, UI::TreeView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(190))));
                for (i64 r = UI::TreeView::FirstVisibleRow(g->Tree); r < UI::TreeView::LastVisibleRow(g->Tree); r++)
                {
                    const UI::TreeView::RowInfo info = UI::TreeView::Row(g->Tree, r);
                    UI::TreeView::BeginRow(g->Tree, r);
                    if (info.NodeIndex >= 0 && info.NodeIndex < (i64)c_treeEntryCount)
                        UI::Text(S("label"), Label(c_treeEntries[info.NodeIndex].Name));
                    UI::TreeView::EndRow(g->Tree);
                }
                const UI::TreeView::Result tr = UI::TreeView::End(g->Tree);
                if (tr.Toggled)
                {
                    SChar msg[64];
                    SStr_Format(msg, S("Toggled %llu (%s)"), (unsigned long long)tr.ToggledNodeID, tr.Expanded ? S("open") : S("closed"));
                    SStr_Copy(g->TreeEvent, msg);
                }
                UI::Text(S("tree_event"), Label(g->TreeEvent[0] ? g->TreeEvent : S("Ready")),
                    SecondaryText().FontSize(UI::Em(UI::Theme::Type::Small)));
                UI::EndContainer();

                UI::BeginContainer(S("filter_col"), UI::ElementOptions{}.Width(UI::SizePixels(UI::Sp(240))).Column().Gap(UI::Sp(UI::Theme::Spacing::XS)));
                UI::Text(S("filter_title"), Label(S("FilterableListView")), UI::TextOptions{}.Bold());
                const SString q = UI::FilterableListView::FilterText(g->Countries);
                u32 matched[c_countryCount] = {};
                UI::ListView::RowInfo matchedRows[c_countryCount] = {};
                u32 matchCount = 0;
                const f32 countryRowH = UI::ToLogical((f32)UI::GetControlMetrics().Height.Value);
                for (u32 i = 0; i < c_countryCount; i++)
                {
                    if (ContainsCI(c_countries[i], q))
                    {
                        matched[matchCount] = i;
                        matchedRows[matchCount] = { .Key = i + 1, .Height = countryRowH };
                        matchCount++;
                    }
                }
                UI::FilterableListView::Begin(S("countries"), g->Countries,
                    UI::FilterableListView::Options{}.Placeholder(S("Filter countries")).Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(190))));
                UI::ListView::Params flp = {};
                flp.Rows = { .Rows = matchedRows, .Count = (i64)matchCount, .UniformRowHeight = countryRowH };
                UI::FilterableListView::BeginList(g->Countries, flp);
                UI::ListView::State* list = UI::FilterableListView::List(g->Countries);
                for (i64 b = 0; b < UI::ListView::VisibleRowCount(list); b++)
                {
                    const i64 r = UI::ListView::VisibleRowIndex(list, b);
                    UI::ListView::BeginRow(list, r);
                    UI::Text(S("label"), Label(c_countries[matched[r]]));
                    UI::ListView::EndRow(list);
                }
                UI::FilterableListView::EndList(g->Countries);
                const UI::FilterableListView::Result fr = UI::FilterableListView::End(g->Countries);
                if (fr.ActivatedIndex >= 0 && fr.ActivatedIndex < (i64)matchCount) SStr_Copy(g->Event, c_countries[matched[fr.ActivatedIndex]]);
                UI::EndContainer();
            }
            UI::EndContainer();
            EndSection();
        }

        void TableAndPalette()
        {
            BeginSection(S("table_palette"), S("TableView and CommandPalette"));
            UI::BeginContainer(S("actions"), RowOptions());
            if (UI::Button::Build(S("open_palette"), Label(S("Command palette"))).Activated()) UI::CommandPalette::Open(g->Palette);
            UI::Text(S("collections_event"), Label(g->Event[0] ? g->Event : S("None")), SecondaryText());
            UI::EndContainer();

            UI::TableView::Column cols[3] = {
                UI::TableView::Column{ .Header = S("Name"), .FlexWeight = 2.0f, .ColumnKey = 1, .SizeKind = UI::Collections::ColumnSizeKind::Flex, .Sortable = true },
                UI::TableView::Column{ .Header = S("Kind"), .FlexWeight = 1.0f, .ColumnKey = 2, .SizeKind = UI::Collections::ColumnSizeKind::Flex, .Sortable = true },
                UI::TableView::Column{ .Header = S("Size"), .PixelWidth = (u16)UI::Sp(90), .ColumnKey = 3, .SizeKind = UI::Collections::ColumnSizeKind::Pixels, .Alignment = Renderer::TextAlign::MiddleRight, .Sortable = true },
            };
            UI::TableView::Params tp = {};
            tp.ItemCount = 120;
            tp.RowIDs = g->FileRowIDs;
            tp.Columns = cols;
            tp.ColumnCount = 3;
            tp.SortColumnIndex = g->SortCol;
            tp.SortDirection = g->SortDir;
            UI::TableView::Begin(S("files"), g->Files, tp, UI::TableView::Options{}.AlternatingRows().Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(220))));
            for (i64 r = UI::TableView::FirstVisibleRow(g->Files); r < UI::TableView::LastVisibleRow(g->Files) && r < 120; r++)
            {
                const FileRow& row = g->Rows[g->FileOrder[r]];
                UI::TableView::BeginRow(g->Files, r, row.Id + 1);
                UI::TableView::BeginCell(g->Files, 0);
                UI::Text(S("name"), Label(row.Name));
                UI::TableView::EndCell(g->Files);
                UI::TableView::BeginCell(g->Files, 1);
                UI::Text(S("kind"), Label(row.Kind));
                UI::TableView::EndCell(g->Files);
                UI::TableView::BeginCell(g->Files, 2);
                SChar sz[24];
                SStr_Format(sz, S("%u KB"), row.SizeKb);
                UI::Text(S("size"), Label(sz));
                UI::TableView::EndCell(g->Files);
                UI::TableView::EndRow(g->Files);
            }
            const UI::TableView::Result tr = UI::TableView::End(g->Files);
            if (tr.SortChanged)
            {
                g->SortCol = tr.SortColumn;
                g->SortDir = tr.SortDirection;
                SortFiles();
            }
            EndSection();
        }

        void Tiles()
        {
            BeginSection(S("tile_section"), S("GridView"));
            UI::GridView::Begin(S("tiles"), g->Tiles,
                { .ItemCount = 1000, .Columns = 4, .MinItemWidth = UI::Sp(100), .ItemHeight = UI::Sp(56), .Gap = UI::Sp(6), .MultiSelect = true },
                UI::GridView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(210))));
            for (i64 i = UI::GridView::FirstVisibleItem(g->Tiles); i < UI::GridView::LastVisibleItem(g->Tiles); ++i)
            {
                SChar label[32];
                SStr_Format(label, S("Item %u"), (u32)i + 1);
                if (i % 4 == 0)
                {
                    UI::GridView::BeginItem(g->Tiles, i);
                    UI::Icon(S("folder"), UI::IconId::Folder);
                    UI::Text(S("label"), Label(label));
                    UI::GridView::EndItem(g->Tiles);
                }
                else UI::GridView::BuildItem(g->Tiles, i, Label(label));
            }
            const auto grid = UI::GridView::End(g->Tiles);
            if (grid.ActivatedIndex >= 0) SStr_Format(g->Event, S("Item %u"), (u32)grid.ActivatedIndex + 1);
            EndSection();
        }

        u64 MessageKey(i64 row, void*) { return g->FirstMessage + (u64)row; }

        UI::Markdown::State* MessageDocument(i64 row, void*)
        {
            const u32 number = (u32)MessageKey(row, nullptr);
            while (g->Messages.Count <= number) SArray_Push(&g->Messages, (UI::Markdown::State*)nullptr);
            UI::Markdown::State*& document = g->Messages.Data[number];
            if (!document)
            {
                const SChar* endings[] = { S(""), S("\\\nwith a second line"), S("\\\nwith a second\\\nand a **third** line") };
                SChar text[64];
                const u32 length = SStr_Format(text, S("Message %u%s"), number, endings[number % 3]);
                document = UI::Markdown::MakeState();
                UI::Markdown::SetText(document, text, length);
            }
            return document;
        }

        void MessageDetails(u64 key)
        {
            UI::Accordion::Begin(S("details"), g->ChatDetails, UI::Accordion::Options{}.Bare().AllowMultiple());
            UI::Accordion::BeginItem(g->ChatDetails, key);
            UI::Accordion::BuildHeader(g->ChatDetails, Label(S("Details")));
            if (UI::Accordion::AcceptsContent(g->ChatDetails)) UI::Text(S("sent"), Label(S("Sent\nDelivered\nRead\nArchived")));
            if (UI::Accordion::EndItem(g->ChatDetails).Toggled) UI::ChatView::HoldRow(g->Chat, key);
            UI::Accordion::End(g->ChatDetails);
        }

        void Copy(UI::TextEditor::TextView text) { Clipboard::SetText(text.Data, text.Length); }

        void ConversationMenu()
        {
            UI::DropdownMenu::Begin(S("chat_menu"), g->ChatMenu, {});
            if (UI::DropdownMenu::AcceptsContent(g->ChatMenu))
            {
                const auto copy = UI::DropdownMenu::ItemOptions{}.Disabled(!UI::ChatView::HasSelection(g->Chat));
                if (UI::DropdownMenu::BuildItem(S("chat_copy"), g->ChatMenu, Label(S("Copy")), copy).Activated())
                    Copy(UI::ChatView::SelectedText(g->Chat));
                if (UI::DropdownMenu::BuildItem(S("chat_copy_markdown"), g->ChatMenu, Label(S("Copy as Markdown")), copy).Activated())
                    Copy(UI::ChatView::SelectedMarkdown(g->Chat));
                if (UI::DropdownMenu::BuildItem(S("chat_select_all"), g->ChatMenu, Label(S("Select all"))).Activated())
                    UI::ChatView::SelectAll(g->Chat);
            }
            UI::DropdownMenu::End(g->ChatMenu);
        }

        void Conversation()
        {
            BeginSection(S("conversation"), S("ChatView"));
            UI::BeginContainer(S("row"), RowOptions());
            if (UI::Button::Build(S("chat_add"), Label(S("Add message"))).Activated()) ++g->MessageCount;
            if (UI::Button::Build(S("chat_latest"), Label(S("Jump to latest"))).Activated()) UI::ChatView::ScrollToEnd(g->Chat);
            UI::EndContainer();

            UI::ChatView::Begin(S("chat"), g->Chat,
                { .Count = g->MessageCount, .KeyAt = MessageKey, .MarkdownAt = MessageDocument },
                UI::ChatView::Options{}.Height(UI::SizePixels(UI::Sp(190))));
            for (i64 row; UI::ChatView::NextRow(g->Chat, &row);)
            {
                const u64 key = MessageKey(row, nullptr);
                UI::ChatView::BeginRow(g->Chat, row);
                const auto text = UI::Markdown::Build(S("text"), MessageDocument(row, nullptr), UI::Markdown::Options{}.Mode(UI::Markdown::Mode::ReadOnly));
                UI::DropdownMenu::HandleContextMenu(g->ChatMenu, text);
                if (key % 5 == 4) MessageDetails(key);
                UI::ChatView::EndRow(g->Chat);
            }
            const auto chat = UI::ChatView::End(g->Chat);
            UI::DropdownMenu::HandleContextMenu(g->ChatMenu, chat);
            ConversationMenu();
            if (chat.NearStart && g->FirstMessage > 1)
            {
                g->FirstMessage -= 20;
                g->MessageCount += 20;
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
            EndSection();
        }

        void Initialize(SArena* permanentArena)
        {
            g = SArena_Push<State>(permanentArena);
            g->Notes = UI::ListView::MakeState();
            g->Tiles = UI::GridView::MakeState();
            g->Tree = UI::TreeView::MakeState();
            g->Files = UI::TableView::MakeState();
            g->Countries = UI::FilterableListView::MakeState();
            g->Palette = UI::CommandPalette::MakeState();
            g->Chat = UI::ChatView::MakeState();
            g->ChatDetails = UI::Accordion::MakeState();
            g->ChatMenu = UI::DropdownMenu::MakeState();
            g->Messages = SArray_MakeOwned<UI::Markdown::State*>(256, "conversation messages");

            const SChar* kinds[] = { S("PNG"), S("CPP"), S("MD"), S("JSON") };
            const SChar* exts[] = { S("png"), S("cpp"), S("md"), S("json") };
            for (u32 i = 0; i < 120; i++)
            {
                g->Rows[i].Id = i;
                g->Rows[i].Kind = kinds[i % 4];
                g->Rows[i].SizeKb = ((i * 37) % 500) + 4;
                SStr_Format(g->Rows[i].Name, S("file_%03u.%s"), i, exts[i % 4]);
            }
            SortFiles();
            UI::TreeView::SetExpanded(g->Tree, 1, true);
            UI::TreeView::SetExpanded(g->Tree, 2, true);
        }

        void Build()
        {
            ListAndTree();
            TableAndPalette();
            Tiles();
            Conversation();
        }

        void BuildLayers()
        {
            if (!UI::CommandPalette::IsOpen(g->Palette)) return;
            const u32 pageId = UI::CommandPalette::CurrentPage(g->Palette);
            const SChar* const* items = pageId == 0 ? c_paletteRoot : c_paletteThemes;
            const u32 itemCount = pageId == 0 ? 5u : 3u;
            const SString q = UI::CommandPalette::FilterText(g->Palette);
            const f32 rowH = UI::ToLogical((f32)UI::GetControlMetrics().Height.Value);

            u32 matched[8] = {};
            UI::ListView::RowInfo rows[8] = {};
            u32 matchCount = 0;
            for (u32 i = 0; i < itemCount; i++)
            {
                if (ContainsCI(items[i], q))
                {
                    matched[matchCount] = i;
                    rows[matchCount] = { .Key = (u64)(pageId * 100 + i + 1), .Height = rowH };
                    matchCount++;
                }
            }

            UI::CommandPalette::Params p = {};
            p.Rows = { .Rows = rows, .Count = (i64)matchCount, .UniformRowHeight = rowH };
            p.Placeholder = pageId == 0 ? S("Type a command") : S("Choose theme");
            UI::CommandPalette::Begin(S("palette"), g->Palette, p);
            if (UI::CommandPalette::AcceptsContent(g->Palette))
            {
                UI::ListView::State* list = UI::CommandPalette::List(g->Palette);
                for (i64 b = 0; b < UI::ListView::VisibleRowCount(list); b++)
                {
                    const i64 r = UI::ListView::VisibleRowIndex(list, b);
                    UI::ListView::BeginRow(list, r);
                    UI::Text(S("label"), Label(items[matched[r]]));
                    UI::ListView::EndRow(list);
                }
            }
            const UI::CommandPalette::Result cr = UI::CommandPalette::End(g->Palette);
            if (cr.ActivatedIndex >= 0 && cr.ActivatedIndex < (i64)matchCount)
            {
                const u32 picked = matched[cr.ActivatedIndex];
                if (pageId == 0 && picked == 1) UI::CommandPalette::DrillIn(g->Palette, 1);
                else
                {
                    SStr_Copy(g->Event, items[picked]);
                    UI::CommandPalette::Close(g->Palette);
                }
            }
        }

        void Shutdown()
        {
            UI::ListView::ReleaseState(g->Notes);
            UI::GridView::ReleaseState(g->Tiles);
            UI::TreeView::ReleaseState(g->Tree);
            UI::TableView::ReleaseState(g->Files);
            UI::FilterableListView::ReleaseState(g->Countries);
            UI::CommandPalette::ReleaseState(g->Palette);
            UI::DropdownMenu::ReleaseState(g->ChatMenu);
            UI::Accordion::ReleaseState(g->ChatDetails);
            for (u32 i = 0; i < g->Messages.Count; ++i) UI::Markdown::ReleaseState(g->Messages.Data[i]);
            SArray_ReleaseOwned(&g->Messages);
            UI::ChatView::ReleaseState(g->Chat);
        }
    }

    const Page CollectionsPage = { S("Collections"), Initialize, Build, BuildLayers, Shutdown };
}
