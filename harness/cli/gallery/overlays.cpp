#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"

namespace Harness::Cli::GalleryApp
{
    namespace Overlays
    {
        struct ListItem
        {
            u64 Key;
            const SChar* Title;
            const SChar* Subtitle;
            const SChar* Tag;
        };

        struct TreeEntry
        {
            u64 Id;
            u64 ParentId;
            const SChar* Name;
            bool HasChildren;
        };

        constexpr TreeEntry c_treeEntries[] = {
            { 1,  0,  S("loopui"),       true  },
            { 10, 1,  S("src"),          true  },
            { 11, 10, S("layout.cpp"),   false },
            { 12, 10, S("theme.cpp"),    false },
            { 20, 1,  S("harness"),      true  },
            { 21, 20, S("cli.cpp"),      false },
            { 22, 20, S("gallery.cpp"),  false },
        };
        constexpr u32 c_treeCount = sizeof(c_treeEntries) / sizeof(c_treeEntries[0]);

        struct TableRow
        {
            u64 Key;
            const SChar* Name;
            const SChar* Target;
            const SChar* Status;
            u32 Ms;
        };

        struct State
        {
            GalleryHost* Host = nullptr;

            UI::Modal::State* InfoModal = nullptr;
            UI::Modal::State* ConfirmModal = nullptr;
            UI::TextInput::State* ModalInput = nullptr;

            UI::Sheet::State* SheetState = nullptr;
            i32 SheetSide = 0;

            UI::Popover::State* PopState = nullptr;
            Rect32 PopAnchor = {};
            bool PopNotify = true;

            UI::MenuBar::State* MenuBarState = nullptr;
            UI::DropdownMenu::State* DropState = nullptr;
            Rect32 DropAnchor = {};
            UI::DropdownMenu::State* CtxState = nullptr;
            const SChar* LastMenuCmd = S("No command invoked yet");

            UI::ListView::State* List = nullptr;
            UI::TextInput::State* ListFilter = nullptr;
            ListItem ListItems[8] = {};
            u32 ListCount = 8;

            UI::TreeView::State* Tree = nullptr;

            UI::TableView::State* Table = nullptr;
            i32 SortCol = 0;
            UI::Collections::SortDirection SortDir = UI::Collections::SortDirection::Ascending;
            TableRow TableRows[6] = {};
            u32 TableOrder[6] = { 0, 1, 2, 3, 4, 5 };
            u64 TableRowIDs[6] = { 1, 2, 3, 4, 5, 6 };
        };

        State* g = nullptr;

        void SortTable()
        {
            for (u32 i = 0; i < 6; i++) g->TableOrder[i] = i;
            if (g->SortDir != UI::Collections::SortDirection::None)
            {
                const bool desc = g->SortDir == UI::Collections::SortDirection::Descending;
                for (u32 i = 0; i < 6; i++)
                {
                    for (u32 j = i + 1; j < 6; j++)
                    {
                        const TableRow& a = g->TableRows[g->TableOrder[i]];
                        const TableRow& b = g->TableRows[g->TableOrder[j]];
                        i32 cmp = 0;
                        if (g->SortCol == 0) cmp = SStr_Compare(a.Name, b.Name);
                        else if (g->SortCol == 1) cmp = SStr_Compare(a.Target, b.Target);
                        else if (g->SortCol == 2) cmp = SStr_Compare(a.Status, b.Status);
                        else cmp = (a.Ms < b.Ms) ? -1 : ((a.Ms > b.Ms) ? 1 : 0);
                        if (desc) cmp = -cmp;
                        if (cmp > 0) { u32 tmp = g->TableOrder[i]; g->TableOrder[i] = g->TableOrder[j]; g->TableOrder[j] = tmp; }
                    }
                }
            }
            for (u32 i = 0; i < 6; i++) g->TableRowIDs[i] = g->TableRows[g->TableOrder[i]].Key;
        }

        void Initialize(SArena* permanentArena, GalleryHost* host)
        {
            g = SArena_Push<State>(permanentArena);
            g->Host = host;
            g->InfoModal = UI::Modal::MakeState();
            g->ConfirmModal = UI::Modal::MakeState();
            g->ModalInput = UI::TextInput::MakeState(64);
            SetInputText(g->ModalInput, S("v" LOOPUI_GALLERY_VERSION "-rc1"));

            g->SheetState = UI::Sheet::MakeState();
            g->PopState = UI::Popover::MakeState();
            g->MenuBarState = UI::MenuBar::MakeState();
            g->DropState = UI::DropdownMenu::MakeState();
            g->CtxState = UI::DropdownMenu::MakeState();

            g->List = UI::ListView::MakeState();
            g->ListFilter = UI::TextInput::MakeState(64);
            g->ListItems[0] = { 1, S("AppBar"),          S("Window chrome & draggable title strip"),  S("Layout") };
            g->ListItems[1] = { 2, S("CommandPalette"),  S("Keyboard-first action launcher"),         S("Overlay") };
            g->ListItems[2] = { 3, S("DateRangePicker"), S("Dual-bound calendar range input"),        S("Picker") };
            g->ListItems[3] = { 4, S("SplitView"),       S("Draggable multi-pane divider"),           S("Layout") };
            g->ListItems[4] = { 5, S("TableView"),       S("Virtualized sortable data grid"),         S("Collection") };
            g->ListItems[5] = { 6, S("TextEditor"),      S("Monospace code view with find bar"),      S("Input") };
            g->ListItems[6] = { 7, S("Toast"),           S("Auto-dismissing notification stack"),     S("Feedback") };
            g->ListItems[7] = { 8, S("TreeSelect"),      S("Hierarchical folder & path picker"),      S("Picker") };

            g->Tree = UI::TreeView::MakeState();
            UI::TreeView::SetExpanded(g->Tree, 1, true);
            UI::TreeView::SetExpanded(g->Tree, 10, true);

            g->Table = UI::TableView::MakeState();
            g->TableRows[0] = { 1, S("LoopUICore"),         S("x64 Debug"),   S("Passing"), 420 };
            g->TableRows[1] = { 2, S("LoopUIRenderer"),     S("x64 Debug"),   S("Passing"), 610 };
            g->TableRows[2] = { 3, S("LoopUIHarness"),      S("x64 Debug"),   S("Passing"), 315 };
            g->TableRows[3] = { 4, S("LoopUIGalleryTests"), S("Offscreen"),   S("Passing"), 890 };
            g->TableRows[4] = { 5, S("LoopUIControls"),     S("x64 Release"), S("Passing"), 530 };
            g->TableRows[5] = { 6, S("LoopUISDKTemplate"),  S("SDK"),         S("Passing"), 280 };
            SortTable();
        }

        void BuildModalPage()
        {
            StoryHeader(S("OVERLAYS"), S("Modal"),
                S("Centered focus-trapped dialogs with backdrop scrims, form inputs, and destructive confirmations."));

            BeginStage(S("mod_stage"));
            {
                UI::BeginContainer(S("mod_btns"), UI::ElementOptions{}.Row().Gap(UI::Sp(UI::Theme::Spacing::M)));
                {
                    if (UI::Button::Build(S("btn_open_modal"), Label(S("Open Form Modal")), UI::Button::Options{}.Primary()).Activated())
                        UI::Modal::Open(g->InfoModal);
                    if (UI::Button::Build(S("btn_open_confirm"), Label(S("Destructive Confirm")), UI::Button::Options{}.Danger()).Activated())
                        UI::Modal::Open(g->ConfirmModal);
                }
                UI::EndContainer();
            }
            EndStage();
        }

        void BuildSheetPage()
        {
            StoryHeader(S("OVERLAYS"), S("Sheet"),
                S("Edge-anchored slide-in drawers for inspectors, filters, and secondary workflows."));

            BeginStage(S("sh_stage"));
            {
                if (UI::Button::Build(S("btn_open_sheet"), Label(S("Open Slide-in Sheet")), UI::Button::Options{}.Primary()).Activated())
                    UI::Sheet::Open(g->SheetState);
            }
            EndStage();

            BeginControls();
            {
                const SChar* sides[] = { S("Right"), S("Left"), S("Bottom") };
                const i32 ps = Segmented(S("ctrl_sh_side"), sides, g->SheetSide);
                if (ps >= 0) g->SheetSide = ps;
            }
            EndControls();
        }

        void BuildPopoverTooltipPage()
        {
            StoryHeader(S("OVERLAYS"), S("Popover & Tooltip"),
                S("Anchored floating surfaces for rich controls and directional hover tooltips."));

            BeginStage(S("pt_stage"));
            {
                const UI::Button::Result popBtn = UI::Button::Build(S("btn_pop_trigger"), Label(S("Open Anchored Popover")), UI::Button::Options{}.Primary());
                g->PopAnchor = UI::DropdownMenu::Params::FromResult(popBtn).AnchorRect;
                if (popBtn.Activated()) UI::Popover::Toggle(g->PopState);

                UI::BeginContainer(S("tip_row"), UI::ElementOptions{}.Row().Gap(UI::Sp(UI::Theme::Spacing::S)).Padding(UI::Padding(UI::Sp(12), 0, 0, 0)));
                {
                    const UI::Button::Result t1 = UI::Button::Build(S("tip_top"), Label(S("Top")), UI::Button::Options{}.Outline().Small());
                    UI::Tooltip::Build(S("tt_top"), t1, Label(S("Tooltip above")), UI::Tooltip::Options{}.Top());
                    const UI::Button::Result t2 = UI::Button::Build(S("tip_bot"), Label(S("Bottom")), UI::Button::Options{}.Outline().Small());
                    UI::Tooltip::Build(S("tt_bot"), t2, Label(S("Tooltip below")), UI::Tooltip::Options{}.Bottom());
                    const UI::Button::Result t3 = UI::Button::Build(S("tip_left"), Label(S("Left")), UI::Button::Options{}.Outline().Small());
                    UI::Tooltip::Build(S("tt_left"), t3, Label(S("Tooltip left")), UI::Tooltip::Options{}.Left());
                    const UI::Button::Result t4 = UI::Button::Build(S("tip_right"), Label(S("Right")), UI::Button::Options{}.Outline().Small());
                    UI::Tooltip::Build(S("tt_right"), t4, Label(S("Tooltip right")), UI::Tooltip::Options{}.Right());
                }
                UI::EndContainer();
            }
            EndStage();
        }

        void BuildMenusPage()
        {
            StoryHeader(S("OVERLAYS"), S("Menus"),
                S("Application menu bars, button dropdown menus, and right-click context menus."));

            BeginStage(S("mn_stage"), 240, false);
            {
                UI::MenuBar::Begin(S("stage_menubar"), g->MenuBarState);
                {
                    UI::MenuBar::BeginMenu(S("mb_file"), g->MenuBarState, Label(S("File")));
                    UI::DropdownMenu::State* m = UI::MenuBar::Menu(g->MenuBarState);
                    if (UI::DropdownMenu::AcceptsContent(m))
                    {
                        if (UI::DropdownMenu::BuildItem(S("mi_new"), m, Label(S("New Workspace"))).Activated()) g->LastMenuCmd = S("File -> New Workspace");
                        if (UI::DropdownMenu::BuildItem(S("mi_open"), m, Label(S("Open Project..."))).Activated()) g->LastMenuCmd = S("File -> Open Project");
                        UI::DropdownMenu::Separator(m);
                        if (UI::DropdownMenu::BuildItem(S("mi_exp"), m, Label(S("Export Snapshot"))).Activated()) g->LastMenuCmd = S("File -> Export Snapshot");
                    }
                    UI::MenuBar::EndMenu(g->MenuBarState);
                }
                {
                    UI::MenuBar::BeginMenu(S("mb_edit"), g->MenuBarState, Label(S("Edit")));
                    UI::DropdownMenu::State* m = UI::MenuBar::Menu(g->MenuBarState);
                    if (UI::DropdownMenu::AcceptsContent(m))
                    {
                        if (UI::DropdownMenu::BuildItem(S("mi_undo"), m, Label(S("Undo"))).Activated()) g->LastMenuCmd = S("Edit -> Undo");
                        if (UI::DropdownMenu::BuildItem(S("mi_redo"), m, Label(S("Redo"))).Activated()) g->LastMenuCmd = S("Edit -> Redo");
                    }
                    UI::MenuBar::EndMenu(g->MenuBarState);
                }
                UI::MenuBar::End(g->MenuBarState);

                UI::BeginContainer(S("mn_mid"), RowOptions().Gap(UI::Sp(UI::Theme::Spacing::M)).Padding(UI::Padding(UI::Sp(16), 0)));
                {
                    const UI::Button::Result db = UI::Button::Build(S("btn_drop"), Label(S("Actions Menu")), UI::Button::Options{}.Outline());
                    g->DropAnchor = UI::DropdownMenu::Params::FromResult(db).AnchorRect;
                    if (db.Activated())
                    {
                        if (UI::DropdownMenu::IsOpen(g->DropState)) UI::DropdownMenu::Close(g->DropState);
                        else UI::DropdownMenu::Open(g->DropState);
                    }

                    UI::Card::Begin(S("ctx_zone"), UI::Card::Options{}.Clickable().Width(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))));
                    UI::Text(S("ctx_hint"), Label(S("Right-click anywhere in this surface for Context Menu")), SecondaryText());
                    const UI::Card::Result area = UI::Card::End();
                    if (area.MouseClicked(::Input::PointerButton::Right)) UI::DropdownMenu::OpenAtMouse(g->CtxState);
                }
                UI::EndContainer();

                UI::Text(S("mn_last"), Label(g->LastMenuCmd), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            EndStage();
        }

        void BuildToastPage()
        {
            StoryHeader(S("OVERLAYS"), S("Toast"),
                S("Non-blocking stacking notifications with semantic tones and automatic dismissal."));

            BeginStage(S("tst_stage"));
            {
                UI::BeginContainer(S("tst_row"), WrapRowOptions().JustifyContent(UI::JustifyContent::Center).Gap(UI::Sp(UI::Theme::Spacing::S)));
                {
                    if (UI::Button::Build(S("tst_info"), Label(S("Info Toast")), UI::Button::Options{}.Outline()).Activated())
                        UI::Toast::Show(g->Host->Toasts, { .Title = Label(S("Sync complete")), .Message = Label(S("All workspace preferences are up to date.")), .Kind = UI::Toast::Kind::Info });
                    if (UI::Button::Build(S("tst_ok"), Label(S("Success Toast")), UI::Button::Options{}.Primary()).Activated())
                        UI::Toast::Show(g->Host->Toasts, { .Title = Label(S("Build passed")), .Message = Label(S("0 errors, 0 warnings in Release mode.")), .Kind = UI::Toast::Kind::Success });
                    if (UI::Button::Build(S("tst_wrn"), Label(S("Warning Toast")), UI::Button::Options{}.Secondary()).Activated())
                        UI::Toast::Show(g->Host->Toasts, { .Title = Label(S("Cache cold")), .Message = Label(S("Rebuilding shader cache on first launch.")), .Kind = UI::Toast::Kind::Warning });
                    if (UI::Button::Build(S("tst_err"), Label(S("Danger Toast")), UI::Button::Options{}.Danger()).Activated())
                        UI::Toast::Show(g->Host->Toasts, { .Title = Label(S("Deploy failed")), .Message = Label(S("Signing certificate has expired.")), .Kind = UI::Toast::Kind::Danger });
                }
                UI::EndContainer();
            }
            EndStage();
        }

        void BuildListViewPage()
        {
            StoryHeader(S("COLLECTIONS"), S("ListView"),
                S("Virtualized scrollable list supporting instant filtering, keyboard selection, and row badges."));

            BeginStage(S("lv_stage"), 300, false);
            {
                UI::TextInput::Build(S("lv_search"), g->ListFilter,
                    UI::TextInput::Options{}.Width(UI::SizeFill()).LeadingIcon(UI::IconId::Search).Placeholder(S("Filter components...")).Clearable());

                const SString q = UI::TextInput::Text(g->ListFilter);
                const f32 rowH = UI::ListView::DefaultRowHeight() + UI::Sp(12);
                u32 matched[8] = {};
                UI::ListView::RowInfo rows[8] = {};
                u32 mCount = 0;
                for (u32 i = 0; i < g->ListCount; i++)
                {
                    if (ContainsCI(g->ListItems[i].Title, q) || ContainsCI(g->ListItems[i].Subtitle, q) || ContainsCI(g->ListItems[i].Tag, q))
                    {
                        matched[mCount] = i;
                        rows[mCount] = { .Key = g->ListItems[i].Key, .Height = rowH };
                        mCount++;
                    }
                }

                UI::ListView::Params p = {};
                p.Rows = { .Rows = rows, .Count = (i64)mCount, .UniformRowHeight = rowH };
                UI::ListView::Begin(S("stage_listview"), g->List, p,
                    UI::ListView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(230))));
                for (i64 b = 0; b < UI::ListView::VisibleRowCount(g->List); b++)
                {
                    const i64 r = UI::ListView::VisibleRowIndex(g->List, b);
                    const ListItem& item = g->ListItems[matched[r]];
                    UI::ListView::BeginRow(g->List, r);
                    UI::BeginContainer(S("col"), UI::ElementOptions{}.Width(UI::SizeFill()).Column());
                    UI::Text(S("t"), Label(item.Title), UI::TextOptions{}.FontWeight(Renderer::FontWeight::Medium));
                    UI::Text(S("s"), Label(item.Subtitle), SecondaryText().FontSize(UI::Em(UI::Theme::Type::Small)));
                    UI::EndContainer();
                    UI::Badge::Build(S("b"), Label(item.Tag));
                    UI::ListView::EndRow(g->List);
                }
                UI::ListView::End(g->List);
            }
            EndStage();
        }

        void BuildTreeViewPage()
        {
            StoryHeader(S("COLLECTIONS"), S("TreeView"),
                S("Expandable hierarchical tree with keyboard arrow navigation and branch indicators."));

            BeginStage(S("tv_stage"), 280, false);
            {
                UI::TreeView::Node nodes[c_treeCount] = {};
                for (u32 i = 0; i < c_treeCount; i++)
                    nodes[i] = { c_treeEntries[i].Id, c_treeEntries[i].ParentId, c_treeEntries[i].HasChildren };

                UI::TreeView::Params p = {};
                p.Nodes = nodes;
                p.NodeCount = c_treeCount;
                p.ShowHeader = false;
                p.LabelAt = [](i64 idx, void*)
                {
                    return (idx >= 0 && idx < (i64)c_treeCount) ? SString_FromCStr(UI::GetArena(), c_treeEntries[idx].Name) : SString{};
                };
                UI::TreeView::Begin(S("stage_treeview"), g->Tree, p,
                    UI::TreeView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(220))));
                for (i64 r = UI::TreeView::FirstVisibleRow(g->Tree); r < UI::TreeView::LastVisibleRow(g->Tree); r++)
                {
                    const UI::TreeView::RowInfo info = UI::TreeView::Row(g->Tree, r);
                    UI::TreeView::BeginRow(g->Tree, r);
                    if (info.NodeIndex >= 0 && info.NodeIndex < (i64)c_treeCount)
                    {
                        const TreeEntry& entry = c_treeEntries[info.NodeIndex];
                        const UI::IconId icon = entry.HasChildren
                            ? (info.IsExpanded ? UI::IconId::FolderOpen : UI::IconId::Folder)
                            : UI::IconId::Document;
                        UI::BeginContainer(S("row"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::S)));
                        UI::Icon(S("ic"), icon, UI::IconOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
                        UI::Text(S("nm"), Label(entry.Name));
                        UI::EndContainer();
                    }
                    UI::TreeView::EndRow(g->Tree);
                }
                UI::TreeView::End(g->Tree);
            }
            EndStage();
        }

        void BuildTableViewPage()
        {
            StoryHeader(S("COLLECTIONS"), S("TableView"),
                S("Columnar data table with clickable sortable headers, selection, and crisp alignment."));

            BeginStage(S("tbl_stage"), 280, false);
            {
                UI::TableView::Column cols[4] = {
                    UI::TableView::Column{ .Header = S("Suite"),    .FlexWeight = 2.0f, .ColumnKey = 1, .SizeKind = UI::Collections::ColumnSizeKind::Flex, .Sortable = true },
                    UI::TableView::Column{ .Header = S("Target"),   .PixelWidth = (u16)UI::Sp(130), .ColumnKey = 2, .SizeKind = UI::Collections::ColumnSizeKind::Pixels, .Sortable = true },
                    UI::TableView::Column{ .Header = S("Status"),   .PixelWidth = (u16)UI::Sp(110), .ColumnKey = 3, .SizeKind = UI::Collections::ColumnSizeKind::Pixels, .Sortable = true },
                    UI::TableView::Column{ .Header = S("Duration"), .PixelWidth = (u16)UI::Sp(100), .ColumnKey = 4, .SizeKind = UI::Collections::ColumnSizeKind::Pixels, .Alignment = Renderer::TextAlign::MiddleRight, .Sortable = true },
                };
                UI::TableView::Params p = {};
                p.ItemCount = 6;
                p.RowIDs = g->TableRowIDs;
                p.Columns = cols;
                p.ColumnCount = 4;
                p.SortColumnIndex = g->SortCol;
                p.SortDirection = g->SortDir;
                p.AlternatingRows = true;

                UI::TableView::Begin(S("stage_tableview"), g->Table, p,
                    UI::TableView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(240))));
                for (i64 r = UI::TableView::FirstVisibleRow(g->Table); r < UI::TableView::LastVisibleRow(g->Table) && r < 6; r++)
                {
                    const TableRow& tr = g->TableRows[g->TableOrder[r]];
                    UI::TableView::BeginRow(g->Table, r, tr.Key);
                    UI::TableView::BeginCell(g->Table, 0); UI::Text(S("c0"), Label(tr.Name)); UI::TableView::EndCell(g->Table);
                    UI::TableView::BeginCell(g->Table, 1); UI::Text(S("c1"), Label(tr.Target), SecondaryText()); UI::TableView::EndCell(g->Table);
                    UI::TableView::BeginCell(g->Table, 2); UI::Badge::Build(S("c2"), Label(tr.Status), UI::Badge::Options{}.Success()); UI::TableView::EndCell(g->Table);
                    UI::TableView::BeginCell(g->Table, 3); UI::Text(S("c3"), FormatU32(S("%u ms"), tr.Ms), MutedText()); UI::TableView::EndCell(g->Table);
                    UI::TableView::EndRow(g->Table);
                }
                const UI::TableView::Result r = UI::TableView::End(g->Table);
                if (r.SortChanged)
                {
                    g->SortCol = r.SortColumn;
                    g->SortDir = r.SortDirection;
                    SortTable();
                }
            }
            EndStage();
        }

        void BuildPage(PageId page)
        {
            switch (page)
            {
                case PageId::Modal: BuildModalPage(); break;
                case PageId::Sheet: BuildSheetPage(); break;
                case PageId::PopoverTooltip: BuildPopoverTooltipPage(); break;
                case PageId::Menus: BuildMenusPage(); break;
                case PageId::Toast: BuildToastPage(); break;
                case PageId::ListView: BuildListViewPage(); break;
                case PageId::TreeView: BuildTreeViewPage(); break;
                case PageId::TableView: BuildTableViewPage(); break;
                default: BuildModalPage(); break;
            }
        }

        void BuildLayers()
        {
            UI::Modal::Begin(S("gal_info_modal"), g->InfoModal,
                    UI::Modal::Options{}.Title(S("Tag Release")).MaxWidth(UI::SizePixels(UI::Sp(420))));
            if (UI::Modal::AcceptsContent(g->InfoModal))
            {
                UI::FormField::Begin(S("m_ff"), UI::FormField::Options{}.Label(Label(S("Release tag"))).Width(UI::SizeFill()));
                UI::TextInput::Build(S("m_in"), g->ModalInput, UI::TextInput::Options{}.Width(UI::SizeFill()));
                UI::FormField::End();

                UI::Modal::BeginFooter(g->InfoModal);
                if (UI::Button::Build(S("m_cancel"), Label(S("Cancel")), UI::Button::Options{}.Ghost()).Activated()) UI::Modal::Close(g->InfoModal);
                if (UI::Button::Build(S("m_ok"), Label(S("Publish")), UI::Button::Options{}.Primary()).Activated())
                {
                    UI::Modal::Close(g->InfoModal);
                    UI::Toast::Show(g->Host->Toasts, { .Title = Label(S("Release tagged")), .Kind = UI::Toast::Kind::Success });
                }
                UI::Modal::EndFooter(g->InfoModal);
            }
            UI::Modal::End(g->InfoModal);

            {
                UI::Modal::Button buttons[] = {
                    UI::Modal::Button{}.Label(S("Keep")),
                    UI::Modal::Button{}.Label(S("Delete")).Variant(UI::Button::Variant::Danger),
                };
                const UI::Modal::Result r = UI::Modal::Build(S("gal_confirm_modal"), g->ConfirmModal,
                    UI::Modal::Options{}
                        .Title(S("Delete snapshot?"))
                        .Message(S("This removes the local baseline artifact. You can regenerate it at any time."))
                        .Buttons(buttons, 2));
                if (r.ButtonIndex == 1)
                    UI::Toast::Show(g->Host->Toasts, { .Title = Label(S("Snapshot deleted")), .Kind = UI::Toast::Kind::Warning });
                if (r.ButtonIndex >= 0) UI::Modal::Close(g->ConfirmModal);
            }

            const UI::Sheet::Side side = g->SheetSide == 1 ? UI::Sheet::Side::Left
                                                           : (g->SheetSide == 2 ? UI::Sheet::Side::Bottom : UI::Sheet::Side::Right);
            UI::Sheet::Begin(S("gal_sheet"), g->SheetState, UI::Sheet::Options{}.Side(side).Title(S("Build Inspector")));
            if (UI::Sheet::AcceptsContent(g->SheetState))
            {
                UI::Text(S("sh_desc"), Label(S("Sheets slide cleanly from any screen edge without leaving the current page.")), SecondaryText());
                UI::Divider(S("sh_div"));
                UI::Sheet::BeginFooter(g->SheetState);
                if (UI::Button::Build(S("sh_close"), Label(S("Done")), UI::Button::Options{}.Primary()).Activated()) UI::Sheet::Close(g->SheetState);
                UI::Sheet::EndFooter(g->SheetState);
            }
            UI::Sheet::End(g->SheetState);

            UI::Popover::Begin(S("gal_popover"), g->PopState, g->PopAnchor, UI::Popover::Options{}.Width(UI::SizePixels(UI::Sp(240))));
            if (UI::Popover::AcceptsContent(g->PopState))
            {
                UI::Text(S("pp_t"), Label(S("Quick Settings")), UI::TextOptions{}.FontWeight(Renderer::FontWeight::SemiBold));
                if (UI::Toggle::Build(S("pp_nt"), g->PopNotify, Label(S("Desktop alerts"))).Toggled) g->PopNotify = !g->PopNotify;
                if (UI::Button::Build(S("pp_ok"), Label(S("Close")), UI::Button::Options{}.Small().Outline()).Activated()) UI::Popover::Close(g->PopState);
            }
            UI::Popover::End(g->PopState);

            UI::DropdownMenu::Begin(S("gal_drop"), g->DropState, { .AnchorRect = g->DropAnchor });
            if (UI::DropdownMenu::AcceptsContent(g->DropState))
            {
                if (UI::DropdownMenu::BuildItem(S("dm_1"), g->DropState, Label(S("Rename"))).Activated()) g->LastMenuCmd = S("Dropdown -> Rename");
                if (UI::DropdownMenu::BuildItem(S("dm_2"), g->DropState, Label(S("Duplicate"))).Activated()) g->LastMenuCmd = S("Dropdown -> Duplicate");
                UI::DropdownMenu::Separator(g->DropState);
                if (UI::DropdownMenu::BuildItem(S("dm_3"), g->DropState, Label(S("Archive")), UI::DropdownMenu::ItemOptions{}.Danger()).Activated())
                    g->LastMenuCmd = S("Dropdown -> Archive");
            }
            UI::DropdownMenu::End(g->DropState);

            UI::DropdownMenu::Begin(S("gal_ctx"), g->CtxState, {});
            if (UI::DropdownMenu::AcceptsContent(g->CtxState))
            {
                if (UI::DropdownMenu::BuildItem(S("cm_copy"), g->CtxState, Label(S("Copy Link"))).Activated()) g->LastMenuCmd = S("Context -> Copy Link");
                if (UI::DropdownMenu::BuildItem(S("cm_dup"), g->CtxState, Label(S("Duplicate"))).Activated()) g->LastMenuCmd = S("Context -> Duplicate");
                UI::DropdownMenu::Separator(g->CtxState);
                if (UI::DropdownMenu::BuildItem(S("cm_del"), g->CtxState, Label(S("Delete")), UI::DropdownMenu::ItemOptions{}.Danger()).Activated())
                    g->LastMenuCmd = S("Context -> Delete");
            }
            UI::DropdownMenu::End(g->CtxState);
        }

        void Shutdown()
        {
            UI::Modal::ReleaseState(g->InfoModal);
            UI::Modal::ReleaseState(g->ConfirmModal);
            UI::TextInput::ReleaseState(g->ModalInput);
            UI::Sheet::ReleaseState(g->SheetState);
            UI::Popover::ReleaseState(g->PopState);
            UI::MenuBar::ReleaseState(g->MenuBarState);
            UI::DropdownMenu::ReleaseState(g->DropState);
            UI::DropdownMenu::ReleaseState(g->CtxState);
            UI::ListView::ReleaseState(g->List);
            UI::TextInput::ReleaseState(g->ListFilter);
            UI::TreeView::ReleaseState(g->Tree);
            UI::TableView::ReleaseState(g->Table);
        }
    }

    const DomainModule OverlaysModule = {
        .Initialize = Overlays::Initialize,
        .BuildPage = Overlays::BuildPage,
        .BuildLayers = Overlays::BuildLayers,
        .Shutdown = Overlays::Shutdown,
    };
}
