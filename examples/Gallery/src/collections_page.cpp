#include "loopui/pch.h"
#include "gallery.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/collections/command_palette.h"
#include "loopui/ui/components/collections/filterable_list_view.h"
#include "loopui/ui/components/collections/list_view.h"
#include "loopui/ui/components/collections/table_view.h"
#include "loopui/ui/components/collections/tree_view.h"
#include "loopui/ui/components/icon.h"

namespace Gallery
{
    namespace
    {
        constexpr u32 c_noteCount = 24;
        constexpr u32 c_fileCount = 120;
        constexpr const SChar* c_noteTitles[] = { S("Groceries"), S("Trip to Lisbon"), S("Book ideas"), S("Standup notes"), S("Recipes"),
            S("Gift list"), S("Reading list"), S("Car service"), S("Garden plan"), S("Budget"), S("Podcast picks"), S("Workout") };
        constexpr const SChar* c_treeLabels[] = { S("src"), S("app.cpp"), S("ui"), S("button.cpp"), S("list_view.cpp"), S("tree_view.cpp"),
            S("docs"), S("components.md"), S("recipes.md"), S("tests"), S("ui_tests.cpp"), S("README.md") };
        constexpr u32 c_treeCount = sizeof(c_treeLabels) / sizeof(c_treeLabels[0]);
        constexpr const SChar* c_kinds[] = { S("Source"), S("Header"), S("Document"), S("Image") };
        constexpr const SChar* c_countries[] = { S("Argentina"), S("Australia"), S("Austria"), S("Belgium"), S("Brazil"), S("Canada"),
            S("Chile"), S("Denmark"), S("Egypt"), S("Finland"), S("France"), S("Germany"), S("Greece"), S("India"), S("Ireland"),
            S("Italy"), S("Japan"), S("Kenya"), S("Mexico"), S("Netherlands"), S("Norway"), S("Peru"), S("Portugal"), S("Spain"),
            S("Sweden"), S("Switzerland") };
        constexpr u32 c_countryCount = sizeof(c_countries) / sizeof(c_countries[0]);
        constexpr const SChar* c_commands[] = { S("New note"), S("Open note"), S("Archive note"), S("Change theme"), S("Toggle sidebar"),
            S("Export as PDF"), S("Keyboard shortcuts") };
        constexpr u32 c_commandCount = sizeof(c_commands) / sizeof(c_commands[0]);
        constexpr u32 c_themePage = 1;
        constexpr const SChar* c_themes[] = { S("Dark"), S("Light"), S("Match the system") };
        constexpr u32 c_themeCount = sizeof(c_themes) / sizeof(c_themes[0]);

        struct State
        {
            UI::ListView::State* Notes = nullptr;
            UI::TreeView::State* Tree = nullptr;
            UI::TableView::State* Files = nullptr;
            UI::FilterableListView::State* Countries = nullptr;
            UI::CommandPalette::State* Palette = nullptr;
            u32 NoteOrder[c_noteCount + 3] = {};
            UI::ListView::RowInfo NoteRows[c_noteCount + 3] = {};
            UI::TreeView::Node Nodes[c_treeCount] = {};
            u64 FileIDs[c_fileCount] = {};
            UI::TableView::Column Columns[3] = {};
            i32 SortColumn = -1;
            UI::TableView::SortDirection Sort = UI::TableView::SortDirection::None;
            SChar Event[96] = {};
        };

        State* g = nullptr;

        constexpr u32 c_headerBase = 1000;

        bool IsHeader(u32 item) { return item >= c_headerBase; }

        void BeginBox(const SChar* id, const SChar* title)
        {
            UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizeFit()).Column().Gap(UI::Sp(UI::Theme::Spacing::M)));
            UI::Text(S("title"), Label(title), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
        }

        SString NoteLabel(u32 item)
        {
            if (IsHeader(item))
            {
                constexpr const SChar* headers[] = { S("Pinned"), S("Recent"), S("Archive") };
                return Label(headers[item - c_headerBase]);
            }
            return Label(c_noteTitles[item % (sizeof(c_noteTitles) / sizeof(c_noteTitles[0]))]);
        }

        SString NoteLabelAt(i64 index, void*) { return NoteLabel(g->NoteOrder[index]); }
        SString TreeLabelAt(i64 index, void*) { return Label(c_treeLabels[index]); }

        void SetEvent(const SChar* format, const SChar* text) { SStr_Format(g->Event, format, text); }

        u32 FileSize(u64 id) { return (u32)((id * 7919) % 9000 + 12); }

        SString FileName(u64 id)
        {
            SChar name[32];
            SStr_Format(name, S("file_%03llu.%s"), (unsigned long long)id, id % 4 == 0 ? S("png") : id % 4 == 1 ? S("h") : id % 4 == 2 ? S("md") : S("cpp"));
            return Label(name);
        }

        const SChar* FileKind(u64 id) { return c_kinds[id % 4 == 0 ? 3 : id % 4 == 1 ? 1 : id % 4 == 2 ? 2 : 0]; }

        void ApplyMove(const UI::ReorderCore::Move& move)
        {
            u32 count = c_noteCount + 3;
            i64 from = -1;
            for (u32 i = 0; i < count; i++)
            {
                if (g->NoteRows[i].Key == move.SourceKey) from = i;
            }
            if (from < 0) return;
            const UI::ListView::RowInfo row = g->NoteRows[from];
            const u32 item = g->NoteOrder[from];
            for (u32 i = (u32)from; i + 1 < count; i++)
            {
                g->NoteRows[i] = g->NoteRows[i + 1];
                g->NoteOrder[i] = g->NoteOrder[i + 1];
            }
            count--;
            u32 to = count;
            for (u32 i = 0; i < count; i++)
            {
                if (g->NoteRows[i].Key == move.AnchorKey) to = move.After ? i + 1 : i;
            }
            for (u32 i = count; i > to; i--)
            {
                g->NoteRows[i] = g->NoteRows[i - 1];
                g->NoteOrder[i] = g->NoteOrder[i - 1];
            }
            g->NoteRows[to] = row;
            g->NoteOrder[to] = item;
            SetEvent(S("Moved %s"), SString_Cstr(NoteLabel(item)));
        }

        void Notes()
        {
            BeginBox(S("notes_section"), S("List view: drag or Alt+Up/Down to reorder, type to jump"));
            UI::ListView::Params params = {};
            params.Rows = { g->NoteRows, c_noteCount + 3 };
            params.AllowReorder = true;
            params.LabelAt = NoteLabelAt;
            UI::ListView::BeginBuild(S("notes"), g->Notes, params, UI::ListView::Options{}.Width(UI::SizePixels(UI::Sp(360))).Height(UI::SizePixels(UI::Sp(240))));
            for (i64 i = 0; i < UI::ListView::BuildRowCount(g->Notes); i++)
            {
                const i64 row = UI::ListView::BuildRowIndex(g->Notes, i);
                const u32 item = g->NoteOrder[row];
                UI::ListView::BeginRow(g->Notes, row);
                if (IsHeader(item))
                {
                    UI::Text(S("header"), NoteLabel(item), UI::TextOptions{}.Bold().FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
                }
                else
                {
                    UI::Text(S("title"), NoteLabel(item), UI::TextOptions{}.Width(UI::SizeFill()));
                    SChar edited[24];
                    SStr_Format(edited, item % 9 == 0 ? S("%u day ago") : S("%u days ago"), item % 9 + 1);
                    UI::Text(S("edited"), Label(edited), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted)));
                }
                UI::ListView::EndRow(g->Notes);
            }
            const UI::ListView::Result result = UI::ListView::EndBuild(g->Notes);
            if (result.Reorder.Valid) ApplyMove(result.Reorder);
            if (result.ActivatedIndex >= 0) SetEvent(S("Opened %s"), SString_Cstr(NoteLabel(g->NoteOrder[result.ActivatedIndex])));
            EndSection();
        }

        void Tree()
        {
            BeginBox(S("tree_section"), S("Tree view: arrows open and close folders, type to jump, Ctrl or Shift to select more"));
            UI::TreeView::Params params = {};
            params.Nodes = g->Nodes;
            params.NodeCount = c_treeCount;
            params.MultiSelect = true;
            params.LabelAt = TreeLabelAt;
            UI::TreeView::BeginBuild(S("tree"), g->Tree, params, UI::TreeView::Options{}.Width(UI::SizePixels(UI::Sp(360))).Height(UI::SizePixels(UI::Sp(240))));
            for (i64 row = UI::TreeView::FirstVisibleRow(g->Tree); row < UI::TreeView::LastVisibleRow(g->Tree); row++)
            {
                UI::TreeView::BeginRow(g->Tree);
                UI::Text(S("label"), Label(c_treeLabels[UI::TreeView::RowNodeIndex(g->Tree, row)]));
                UI::TreeView::EndRow(g->Tree);
            }
            UI::TreeView::EndBuild(g->Tree);
            EndSection();
        }

        void SortFiles()
        {
            const i32 column = g->SortColumn;
            const bool descending = g->Sort == UI::TableView::SortDirection::Descending;
            for (u32 i = 0; i < c_fileCount; i++) g->FileIDs[i] = i + 1;
            if (column < 0 || g->Sort == UI::TableView::SortDirection::None) return;
            for (u32 i = 1; i < c_fileCount; i++)
            {
                const u64 id = g->FileIDs[i];
                u32 j = i;
                for (; j > 0; j--)
                {
                    const u64 other = g->FileIDs[j - 1];
                    i32 order = 0;
                    if (column == 1) order = FileSize(id) < FileSize(other) ? -1 : FileSize(id) > FileSize(other) ? 1 : 0;
                    else if (column == 2) order = SStr_Compare(FileKind(id), FileKind(other));
                    else order = id < other ? -1 : id > other ? 1 : 0;
                    if (descending) order = -order;
                    if (order >= 0) break;
                    g->FileIDs[j] = other;
                }
                g->FileIDs[j] = id;
            }
        }

        void Files()
        {
            BeginBox(S("files_section"), S("Table view: click a header to sort, drag its edge to resize"));
            UI::TableView::Params params = {};
            params.ItemCount = c_fileCount;
            params.RowIDs = g->FileIDs;
            params.Columns = g->Columns;
            params.ColumnCount = 3;
            params.SortColumnIndex = g->SortColumn;
            params.SortDirection = g->Sort;
            params.MultiSelect = true;
            params.AlternatingRows = true;
            UI::TableView::BeginBuild(S("files"), g->Files, params, UI::TableView::Options{}.Width(UI::SizePixels(UI::Sp(520))).Height(UI::SizePixels(UI::Sp(260))));
            for (i64 row = UI::TableView::FirstVisibleRow(g->Files); row < UI::TableView::LastVisibleRow(g->Files); row++)
            {
                const u64 id = g->FileIDs[row];
                UI::TableView::BeginRow(g->Files, id);
                UI::TableView::BeginCell(g->Files);
                UI::Text(S("name"), FileName(id));
                UI::TableView::EndCell(g->Files);
                UI::TableView::BeginCell(g->Files);
                SChar size[16];
                SStr_Format(size, S("%u KB"), FileSize(id));
                UI::Text(S("size"), Label(size));
                UI::TableView::EndCell(g->Files);
                UI::TableView::BeginCell(g->Files);
                UI::Text(S("kind"), Label(FileKind(id)));
                UI::TableView::EndCell(g->Files);
                UI::TableView::EndRow(g->Files);
            }
            UI::TableView::EndBuild(g->Files);
            if (UI::TableView::SortChanged(g->Files))
            {
                g->SortColumn = UI::TableView::SortClickedColumn(g->Files);
                g->Sort = UI::TableView::SortClickedDirection(g->Files);
                SortFiles();
            }
            EndSection();
        }

        bool Matches(const SChar* text, SString filter)
        {
            const u32 length = SString_IsEmpty(filter) ? 0 : SString_Length(filter);
            if (length == 0) return true;
            const SChar* needle = SString_Cstr(filter);
            for (const SChar* at = text; *at; at++)
            {
                u32 i = 0;
                for (; i < length && at[i]; i++)
                {
                    SChar a = at[i], b = needle[i];
                    if (a >= u'A' && a <= u'Z') a = (SChar)(a - u'A' + u'a');
                    if (b >= u'A' && b <= u'Z') b = (SChar)(b - u'A' + u'a');
                    if (a != b) break;
                }
                if (i == length) return true;
            }
            return false;
        }

        void Countries()
        {
            BeginBox(S("countries_section"), S("Filterable list view: type to filter, Enter to pick"));
            UI::FilterableListView::BeginBuild(S("countries"), g->Countries,
                UI::FilterableListView::Options{}.Placeholder(S("Filter countries")).LeadingIcon(UI::IconId::Search).Width(UI::SizePixels(UI::Sp(320))).Height(UI::SizePixels(UI::Sp(260))));
            const SString filter = UI::FilterableListView::GetFilterText(g->Countries);
            u32* shown = (u32*)SArena_Alloc(UI::GetArena(), sizeof(u32) * c_countryCount, alignof(u32));
            UI::ListView::RowInfo* rows = (UI::ListView::RowInfo*)SArena_Alloc(UI::GetArena(), sizeof(UI::ListView::RowInfo) * c_countryCount, alignof(UI::ListView::RowInfo));
            u32 count = 0;
            for (u32 i = 0; i < c_countryCount; i++)
            {
                if (!Matches(c_countries[i], filter)) continue;
                shown[count] = i;
                rows[count++] = { .Key = i + 1, .Height = UI::ListView::DefaultRowHeight(UI::ComponentSize::Medium) };
            }
            UI::FilterableListView::BeginList(g->Countries, { .Rows = { rows, count } });
            for (i64 i = 0; i < UI::FilterableListView::BuildRowCount(g->Countries); i++)
            {
                const i64 row = UI::FilterableListView::BuildRowIndex(g->Countries, i);
                UI::FilterableListView::BeginRow(g->Countries, row);
                UI::Text(S("name"), Label(c_countries[shown[row]]));
                UI::FilterableListView::EndRow(g->Countries);
            }
            UI::FilterableListView::EndList(g->Countries);
            const UI::FilterableListView::Result result = UI::FilterableListView::EndBuild(g->Countries);
            if (result.ActivatedIndex >= 0) SetEvent(S("Picked %s"), c_countries[shown[result.ActivatedIndex]]);
            EndSection();
        }

        void Palette()
        {
            BeginSection(S("palette_section"), S("Command palette: type to filter; Change theme opens a page, Backspace goes back"));
            UI::BeginContainer(S("row"), RowOptions());
            if (UI::Button(S("open_palette"), Label(S("Open command palette")), UI::ButtonOptions{}.Leading(UI::ButtonAffix{}.Icon(UI::IconId::Search))).Activated())
            {
                UI::CommandPalette::Open(g->Palette);
            }
            UI::EndContainer();
            EndSection();
        }

        void BuildPalette()
        {
            if (!UI::CommandPalette::IsOpen(g->Palette)) return;

            const bool themes = UI::CommandPalette::CurrentPage(g->Palette) == c_themePage;
            const SChar* const* labels = themes ? c_themes : c_commands;
            const u32 total = themes ? c_themeCount : c_commandCount;
            const SString filter = UI::CommandPalette::GetFilterText(g->Palette);
            u32* shown = (u32*)SArena_Alloc(UI::GetArena(), sizeof(u32) * total, alignof(u32));
            UI::ListView::RowInfo* rows = (UI::ListView::RowInfo*)SArena_Alloc(UI::GetArena(), sizeof(UI::ListView::RowInfo) * total, alignof(UI::ListView::RowInfo));
            u32 count = 0;
            for (u32 i = 0; i < total; i++)
            {
                if (!Matches(labels[i], filter)) continue;
                shown[count] = i;
                rows[count++] = { .Key = i + 1, .Height = UI::ListView::DefaultRowHeight(UI::ComponentSize::Medium) };
            }

            UI::CommandPalette::Params params = {};
            params.Rows = { rows, count };
            params.Placeholder = themes ? S("Pick a theme") : S("Type a command");
            if (UI::CommandPalette::BeginBuild(S("palette"), g->Palette, params))
            {
                for (i64 row = UI::CommandPalette::FirstVisibleRow(g->Palette); row < UI::CommandPalette::LastVisibleRow(g->Palette) && row < (i64)count; row++)
                {
                    UI::CommandPalette::BeginRow(g->Palette);
                    UI::Text(S("label"), Label(labels[shown[row]]), UI::TextOptions{}.Width(UI::SizeFill()));
                    if (!themes && shown[row] == 3) UI::Icon(S("more"), UI::IconId::ChevronRight);
                    UI::CommandPalette::EndRow(g->Palette);
                }
            }
            const UI::CommandPalette::Result result = UI::CommandPalette::EndBuild(g->Palette);
            if (result.ActivatedIndex < 0 || result.ActivatedIndex >= (i64)count) return;
            const u32 picked = shown[result.ActivatedIndex];
            if (!themes && picked == 3)
            {
                UI::CommandPalette::DrillIn(g->Palette, c_themePage);
                return;
            }
            SetEvent(themes ? S("Theme: %s") : S("Ran %s"), labels[picked]);
            UI::CommandPalette::Close(g->Palette);
        }

        void Initialize(SArena* permanentArena)
        {
            g = SArena_PushAndZeroStruct(permanentArena, State);
            *g = {};
            g->Notes = UI::ListView::MakeState(permanentArena);
            g->Tree = UI::TreeView::MakeState(permanentArena);
            g->Files = UI::TableView::MakeState(permanentArena);
            g->Countries = UI::FilterableListView::MakeState(permanentArena);
            g->Palette = UI::CommandPalette::MakeState(permanentArena);

            const f32 noteHeight = UI::Sp(48);
            const f32 headerHeight = UI::Sp(28);
            u32 row = 0;
            for (u32 section = 0; section < 3; section++)
            {
                g->NoteOrder[row] = c_headerBase + section;
                g->NoteRows[row] = { .Key = c_headerBase + section, .Height = headerHeight, .Selectable = false, .Reorderable = false };
                row++;
                for (u32 i = section * 8; i < section * 8 + 8; i++)
                {
                    g->NoteOrder[row] = i;
                    g->NoteRows[row] = { .Key = i + 1, .Height = noteHeight };
                    row++;
                }
            }

            constexpr u64 parents[] = { 0, 1, 1, 3, 3, 3, 0, 7, 7, 0, 10, 0 };
            for (u32 i = 0; i < c_treeCount; i++) g->Nodes[i] = { i + 1, parents[i], false };
            for (u32 i = 0; i < c_treeCount; i++)
            {
                if (parents[i]) g->Nodes[parents[i] - 1].HasChildren = true;
            }
            UI::TreeView::SetExpanded(g->Tree, 1, true);
            UI::TreeView::SetExpanded(g->Tree, 3, true);

            g->Columns[0] = { .Header = S("Name"), .FlexWeight = 2.0f, .Sortable = true };
            g->Columns[1] = { .Header = S("Size"), .FlexWeight = 1.0f, .Alignment = Renderer::TextAlign::MiddleRight, .Sortable = true };
            g->Columns[2] = { .Header = S("Kind"), .FlexWeight = 1.0f, .Sortable = true };
            SortFiles();
        }

        void Build()
        {
            UI::BeginContainer(S("lists"), RowOptions().AlignItems(UI::AlignItems::Start).FlexWrap());
            Notes();
            Tree();
            UI::EndContainer();
            UI::BeginContainer(S("tables"), RowOptions().AlignItems(UI::AlignItems::Start).FlexWrap());
            Files();
            Countries();
            UI::EndContainer();
            Palette();
            UI::Text(S("collections_event"), Label(g->Event));
        }

        void BuildLayers() { BuildPalette(); }
    }

    const Page CollectionsPage = { S("Collections"), Initialize, Build, BuildLayers };
}
