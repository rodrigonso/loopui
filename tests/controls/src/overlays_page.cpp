#include "loopui/loopui.h"
#include "controls.h"

namespace Controls
{
    namespace
    {
        struct State
        {
            UI::Modal::State* Dialog = nullptr;
            UI::Modal::State* Confirm = nullptr;
            UI::Modal::State* Strict = nullptr;
            UI::Modal::State* Tall = nullptr;
            UI::TextInput::State* DlgName = nullptr;
            UI::ComboBox::State* DlgCombo = nullptr;
            UI::DropdownMenu::State* DlgMenu = nullptr;
            Rect32 DlgMenuAnchor = {};
            i64 DlgFruit = 0;

            UI::MenuBar::State* MenuBar = nullptr;
            UI::DropdownMenu::State* LongMenu = nullptr;
            Rect32 LongMenuAnchor = {};
            UI::DropdownMenu::State* ContextMenu = nullptr;
            bool WordWrap = true;
            bool StatusBar = true;
            SChar MenuEvent[64] = {};

            UI::Popover::State* Popover = nullptr;
            Rect32 PopoverAnchor = {};
            bool PopArchived = false;
            bool PopCompact = false;

            UI::Toast::State* Toasts = nullptr;

            UI::Sheet::State* Sheet = nullptr;
            UI::Sheet::Side SheetSide = UI::Sheet::Side::Right;
            UI::TextInput::State* SheetName = nullptr;
            UI::ComboBox::State* SheetCombo = nullptr;
            i64 SheetRole = 0;
            bool SheetUpdates = true;
        };

        State* g = nullptr;

        constexpr const SChar* c_fruits[] = { S("Apple"), S("Banana"), S("Cherry") };
        constexpr const SChar* c_roles[] = { S("Admin"), S("Editor"), S("Viewer") };

        void SetMenuEvent(const SChar* text) { SStr_Copy(g->MenuEvent, text); }

        void Dialogs()
        {
            BeginSection(S("dialogs"), S("Dialogs"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                if (UI::Button::Build(S("open_dlg"), Label(S("Open dialog"))).Activated()) UI::Modal::Open(g->Dialog);
                if (UI::Button::Build(S("open_strict"), Label(S("Required dialog"))).Activated()) UI::Modal::Open(g->Strict);
                if (UI::Button::Build(S("open_tall"), Label(S("Tall dialog"))).Activated()) UI::Modal::Open(g->Tall);
            }
            UI::EndContainer();
            EndSection();
        }

        void Menus()
        {
            BeginSection(S("menus"), S("Menus"));
            UI::MenuBar::Begin(S("menu_bar"), g->MenuBar);
            {
                {
                    UI::MenuBar::BeginMenu(S("file"), g->MenuBar, Label(S("File")));
                    UI::DropdownMenu::State* m = UI::MenuBar::Menu(g->MenuBar);
                    if (UI::DropdownMenu::AcceptsContent(m))
                    {
                        if (UI::DropdownMenu::BuildItem(S("m_new"), m, Label(S("New"))).Activated()) SetMenuEvent(S("New"));
                        if (UI::DropdownMenu::BuildItem(S("m_open"), m, Label(S("Open"))).Activated()) SetMenuEvent(S("Open"));
                        UI::DropdownMenu::BeginSubmenu(S("m_recent"), m, Label(S("Open Recent")));
                        if (UI::DropdownMenu::AcceptsContent(m))
                        {
                            if (UI::DropdownMenu::BuildItem(S("m_r1"), m, Label(S("notes.txt"))).Activated()) SetMenuEvent(S("notes.txt"));
                            if (UI::DropdownMenu::BuildItem(S("m_r2"), m, Label(S("plan.md"))).Activated()) SetMenuEvent(S("plan.md"));
                            UI::DropdownMenu::BeginSubmenu(S("m_more"), m, Label(S("More")));
                            if (UI::DropdownMenu::AcceptsContent(m))
                            {
                                if (UI::DropdownMenu::BuildItem(S("m_r3"), m, Label(S("archive.log"))).Activated()) SetMenuEvent(S("archive.log"));
                            }
                            UI::DropdownMenu::EndSubmenu(m);
                        }
                        UI::DropdownMenu::EndSubmenu(m);
                        UI::DropdownMenu::Separator(m);
                        UI::DropdownMenu::BuildItem(S("m_save"), m, Label(S("Save")), UI::DropdownMenu::ItemOptions{}.Disabled());
                        if (UI::DropdownMenu::BuildItem(S("m_wrap"), m, Label(S("Word Wrap")), UI::DropdownMenu::ItemOptions{}.Checked(g->WordWrap)).Activated())
                        {
                            g->WordWrap = !g->WordWrap;
                            SetMenuEvent(g->WordWrap ? S("Wrap on") : S("Wrap off"));
                        }
                        UI::DropdownMenu::Separator(m);
                        if (UI::DropdownMenu::BuildItem(S("m_delete"), m, Label(S("Delete")), UI::DropdownMenu::ItemOptions{}.Danger()).Activated())
                            SetMenuEvent(S("Delete"));
                    }
                    UI::MenuBar::EndMenu(g->MenuBar);
                }
                {
                    UI::MenuBar::BeginMenu(S("edit"), g->MenuBar, Label(S("Edit")));
                    UI::DropdownMenu::State* m = UI::MenuBar::Menu(g->MenuBar);
                    if (UI::DropdownMenu::AcceptsContent(m))
                    {
                        if (UI::DropdownMenu::BuildItem(S("m_undo"), m, Label(S("Undo"))).Activated()) SetMenuEvent(S("Undo"));
                        if (UI::DropdownMenu::BuildItem(S("m_redo"), m, Label(S("Redo"))).Activated()) SetMenuEvent(S("Redo"));
                        UI::DropdownMenu::Separator(m);
                        if (UI::DropdownMenu::BuildItem(S("m_cut"), m, Label(S("Cut"))).Activated()) SetMenuEvent(S("Cut"));
                        if (UI::DropdownMenu::BuildItem(S("m_copy"), m, Label(S("Copy"))).Activated()) SetMenuEvent(S("Copy"));
                        if (UI::DropdownMenu::BuildItem(S("m_paste"), m, Label(S("Paste"))).Activated()) SetMenuEvent(S("Paste"));
                    }
                    UI::MenuBar::EndMenu(g->MenuBar);
                }
                {
                    UI::MenuBar::BeginMenu(S("view"), g->MenuBar, Label(S("View")));
                    UI::DropdownMenu::State* m = UI::MenuBar::Menu(g->MenuBar);
                    if (UI::DropdownMenu::AcceptsContent(m))
                    {
                        if (UI::DropdownMenu::BuildItem(S("m_statusbar"), m, Label(S("Status bar")), UI::DropdownMenu::ItemOptions{}.Checked(g->StatusBar)).Activated())
                        {
                            g->StatusBar = !g->StatusBar;
                            SetMenuEvent(g->StatusBar ? S("Status bar on") : S("Status bar off"));
                        }
                        UI::DropdownMenu::BeginSubmenu(S("m_zoom"), m, Label(S("Zoom")));
                        if (UI::DropdownMenu::AcceptsContent(m))
                        {
                            if (UI::DropdownMenu::BuildItem(S("m_zoom_in"), m, Label(S("Zoom In"))).Activated()) SetMenuEvent(S("Zoom In"));
                            if (UI::DropdownMenu::BuildItem(S("m_zoom_out"), m, Label(S("Zoom Out"))).Activated()) SetMenuEvent(S("Zoom Out"));
                            if (UI::DropdownMenu::BuildItem(S("m_zoom_reset"), m, Label(S("Reset Zoom"))).Activated()) SetMenuEvent(S("Reset Zoom"));
                        }
                        UI::DropdownMenu::EndSubmenu(m);
                    }
                    UI::MenuBar::EndMenu(g->MenuBar);
                }
            }
            UI::MenuBar::End(g->MenuBar);

            UI::BeginContainer(S("row"), RowOptions());
            {
                const UI::Button::Result longBtn = UI::Button::Build(S("long_trigger"), Label(S("Long menu")));
                g->LongMenuAnchor = UI::DropdownMenu::Params::FromResult(longBtn).AnchorRect;
                if (longBtn.Activated())
                {
                    if (UI::DropdownMenu::IsOpen(g->LongMenu)) UI::DropdownMenu::Close(g->LongMenu);
                    else UI::DropdownMenu::Open(g->LongMenu);
                }

                UI::Card::Begin(S("context_area"), UI::Card::Options{}.Clickable().Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::S), UI::Sp(UI::Theme::Spacing::M))));
                UI::Text(S("label"), Label(S("Right-click for context menu")));
                const UI::Card::Result area = UI::Card::End();
                if (area.MouseClicked(::Input::PointerButton::Right)) UI::DropdownMenu::OpenAtMouse(g->ContextMenu);

                UI::Text(S("menu_event"), Label(g->MenuEvent[0] ? g->MenuEvent : S("None")), SecondaryText());
            }
            UI::EndContainer();
            EndSection();
        }

        void Tooltips()
        {
            BeginSection(S("tooltips"), S("Tooltips"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                const UI::Button::Result above = UI::Button::Build(S("tip_above"), Label(S("Above")));
                UI::Tooltip::Build(S("above_tip"), above, Label(S("Shown above the button")), UI::Tooltip::Options{}.Top());

                const UI::Button::Result below = UI::Button::Build(S("tip_below"), Label(S("Below")));
                UI::Tooltip::Build(S("below_tip"), below, Label(S("Shown below the button")), UI::Tooltip::Options{}.Bottom());

                const UI::Button::Result start = UI::Button::Build(S("tip_start"), Label(S("Start")));
                UI::Tooltip::Build(S("start_tip"), start, Label(S("Shown to the left")), UI::Tooltip::Options{}.Left());

                const UI::Button::Result end = UI::Button::Build(S("tip_end"), Label(S("End")));
                UI::Tooltip::Build(S("end_tip"), end, Label(S("Shown to the right")), UI::Tooltip::Options{}.Right());

                const UI::Button::Result icon = UI::Button::BuildIcon(S("tip_icon"), UI::IconId::Settings, UI::Button::Options{}.Ghost());
                UI::Tooltip::Build(S("icon_tip"), icon, Label(S("Settings")));

                const UI::Button::Result copy = UI::Button::Build(S("tip_long"), Label(S("Long copy")));
                UI::Tooltip::Build(S("long_tip"), copy, Label(S("Tooltips wrap cleanly when the explanation takes more than a single short line.")));
            }
            UI::EndContainer();
            EndSection();
        }

        void Popovers()
        {
            BeginSection(S("popovers"), S("Popover"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                const UI::Button::Result btn = UI::Button::Build(S("popover_trigger"), Label(S("Filters")));
                g->PopoverAnchor = UI::DropdownMenu::Params::FromResult(btn).AnchorRect;
                if (btn.Activated()) UI::Popover::Toggle(g->Popover);
                SChar summary[64];
                SStr_Format(summary, S("Archived: %s, Compact: %s"), g->PopArchived ? S("yes") : S("no"), g->PopCompact ? S("yes") : S("no"));
                UI::Text(S("popover_summary"), Label(summary), SecondaryText());
            }
            UI::EndContainer();
            EndSection();
        }

        void ToastTriggers()
        {
            BeginSection(S("toasts"), S("Toasts"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                if (UI::Button::Build(S("toast_info"), Label(S("Info"))).Activated())
                    UI::Toast::Show(g->Toasts, { .Title = Label(S("Sync started")), .Message = Label(S("Checking remote workspace.")) });
                if (UI::Button::Build(S("toast_success"), Label(S("Success"))).Activated())
                    UI::Toast::Show(g->Toasts, { .Title = Label(S("Saved")), .Message = Label(S("All changes written.")), .Kind = UI::Toast::Kind::Success });
                if (UI::Button::Build(S("toast_warning"), Label(S("Warning"))).Activated())
                    UI::Toast::Show(g->Toasts, { .Title = Label(S("Low disk")), .Message = Label(S("Free space below 500 MB.")), .Kind = UI::Toast::Kind::Warning });
                if (UI::Button::Build(S("toast_danger"), Label(S("Danger"))).Activated())
                    UI::Toast::Show(g->Toasts, { .Title = Label(S("Build failed")), .Message = Label(S("Check compiler output.")), .Kind = UI::Toast::Kind::Danger });
                if (UI::Button::Build(S("toast_sticky"), Label(S("Sticky + action"))).Activated())
                {
                    UI::Toast::Show(g->Toasts,
                        { .Title = Label(S("Note archived")), .Message = Label(S("Moved out of inbox.")), .DurationMs = 0, .ActionLabel = Label(S("Undo")) });
                }
                if (UI::Button::Build(S("toast_clear"), Label(S("Clear all")), UI::Button::Options{}.Outline()).Activated())
                    UI::Toast::Clear(g->Toasts);
            }
            UI::EndContainer();
            EndSection();
        }

        void Sheets()
        {
            BeginSection(S("sheets"), S("Sheets"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                if (UI::Button::Build(S("open_sheet"), Label(S("Right sheet"))).Activated())
                {
                    g->SheetSide = UI::Sheet::Side::Right;
                    UI::Sheet::Open(g->Sheet);
                }
                if (UI::Button::Build(S("open_sheet_left"), Label(S("Left sheet"))).Activated())
                {
                    g->SheetSide = UI::Sheet::Side::Left;
                    UI::Sheet::Open(g->Sheet);
                }
                if (UI::Button::Build(S("open_sheet_bottom"), Label(S("Bottom sheet"))).Activated())
                {
                    g->SheetSide = UI::Sheet::Side::Bottom;
                    UI::Sheet::Open(g->Sheet);
                }
            }
            UI::EndContainer();
            EndSection();
        }

        void BuildDialogsLayer()
        {
            UI::Modal::Begin(S("dlg"), g->Dialog,
                    UI::Modal::Options{}
                        .Title(S("Review changes before publishing this long workspace snapshot"))
                        .MaxWidth(UI::SizePixels(UI::Sp(420))));
            if (UI::Modal::AcceptsContent(g->Dialog))
            {
                UI::TextInput::Build(S("dlg_name"), g->DlgName, UI::TextInput::Options{}.Placeholder(S("Release name")).Width(UI::SizeFill()));
                BuildCombo(S("dlg_combo"), S("dlg_combo_popup"), g->DlgCombo, c_fruits, 3, &g->DlgFruit);
                UI::BeginContainer(S("dlg_actions"), RowOptions());
                const UI::Button::Result menuBtn = UI::Button::Build(S("dlg_menu_btn"), Label(S("More")));
                g->DlgMenuAnchor = UI::DropdownMenu::Params::FromResult(menuBtn).AnchorRect;
                if (menuBtn.Activated())
                {
                    if (UI::DropdownMenu::IsOpen(g->DlgMenu)) UI::DropdownMenu::Close(g->DlgMenu);
                    else UI::DropdownMenu::Open(g->DlgMenu);
                }
                if (UI::Button::Build(S("dlg_toast"), Label(S("Show toast"))).Activated())
                    UI::Toast::Show(g->Toasts, { .Title = Label(S("From dialog")), .Message = Label(S("Toast above modal.")) });
                if (UI::Button::Build(S("dlg_confirm"), Label(S("Confirm...")), UI::Button::Options{}.Danger()).Activated())
                    UI::Modal::Open(g->Confirm);
                UI::EndContainer();
                UI::BeginContainer(S("dlg_footer"), RowOptions().JustifyContent(UI::JustifyContent::End));
                if (UI::Button::Build(S("dlg_close"), Label(S("Close"))).Activated()) UI::Modal::Close(g->Dialog);
                UI::EndContainer();
            }
            UI::Modal::End(g->Dialog);

            {
                UI::Modal::Button buttons[] = { UI::Modal::Button{}.Label(S("Accept")).Variant(UI::Button::Variant::Primary) };
                const UI::Modal::Result r = UI::Modal::Build(S("strict"), g->Strict,
                    UI::Modal::Options{}.Title(S("Required acknowledgement")).Message(S("Must accept to continue.")).Dismissable(false).Buttons(buttons, 1));
                if (r.ButtonIndex == 0) UI::Modal::Close(g->Strict);
            }

            UI::Modal::Begin(S("tall"), g->Tall,
                    UI::Modal::Options{}.Title(S("Release notes")).MaxWidth(UI::SizePixels(UI::Sp(420))).MaxHeight(UI::SizePixels(UI::Sp(340))));
            if (UI::Modal::AcceptsContent(g->Tall))
            {
                for (u32 i = 0; i < 40; i++)
                {
                    SChar line[48];
                    SStr_Format(line, S("Line %u: detailed change log entry"), i + 1);
                    UI::Text(UI::KeyedID(S("tall_line"), i), Label(line));
                }
                UI::Modal::BeginFooter(g->Tall);
                if (UI::Button::Build(S("tall_ok"), Label(S("Done")), UI::Button::Options{}.Primary()).Activated()) UI::Modal::Close(g->Tall);
                UI::Modal::EndFooter(g->Tall);
            }
            UI::Modal::End(g->Tall);
        }

        void BuildMenusAndOverlaysLayer()
        {
            UI::DropdownMenu::Begin(S("dlg_menu"), g->DlgMenu, { .AnchorRect = g->DlgMenuAnchor });
            if (UI::DropdownMenu::AcceptsContent(g->DlgMenu))
            {
                if (UI::DropdownMenu::BuildItem(S("dm_one"), g->DlgMenu, Label(S("Export"))).Activated()) SetMenuEvent(S("Export"));
                if (UI::DropdownMenu::BuildItem(S("dm_two"), g->DlgMenu, Label(S("Duplicate"))).Activated()) SetMenuEvent(S("Duplicate"));
            }
            UI::DropdownMenu::End(g->DlgMenu);

            UI::DropdownMenu::Begin(S("long_menu"), g->LongMenu, { .AnchorRect = g->LongMenuAnchor },
                UI::DropdownMenu::Options{}.PanelMaxHeight(UI::Sp(240)));
            if (UI::DropdownMenu::AcceptsContent(g->LongMenu))
            {
                for (u32 i = 0; i < 30; i++)
                {
                    SChar item[24];
                    SStr_Format(item, S("Option %u"), i + 1);
                    if (UI::DropdownMenu::BuildItem(UI::KeyedID(S("long"), i), g->LongMenu, Label(item),
                            UI::DropdownMenu::ItemOptions{}.Disabled(i % 7 == 3)).Activated())
                        SetMenuEvent(item);
                }
            }
            UI::DropdownMenu::End(g->LongMenu);

            UI::DropdownMenu::Begin(S("context_menu"), g->ContextMenu, {});
            if (UI::DropdownMenu::AcceptsContent(g->ContextMenu))
            {
                if (UI::DropdownMenu::BuildItem(S("c_cut"), g->ContextMenu, Label(S("Cut"))).Activated()) SetMenuEvent(S("Context Cut"));
                if (UI::DropdownMenu::BuildItem(S("c_copy"), g->ContextMenu, Label(S("Copy"))).Activated()) SetMenuEvent(S("Context Copy"));
                if (UI::DropdownMenu::BuildItem(S("c_paste"), g->ContextMenu, Label(S("Paste"))).Activated()) SetMenuEvent(S("Context Paste"));
            }
            UI::DropdownMenu::End(g->ContextMenu);

            UI::Popover::Begin(S("filters_popover"), g->Popover, g->PopoverAnchor, UI::Popover::Options{}.Width(UI::SizePixels(UI::Sp(240))));
            if (UI::Popover::AcceptsContent(g->Popover))
            {
                UI::Text(S("pop_title"), Label(S("Filter options")), UI::TextOptions{}.Bold());
                if (UI::Checkbox::Build(S("archived"), g->PopArchived, Label(S("Include archived"))).Toggled) g->PopArchived = !g->PopArchived;
                if (UI::Checkbox::Build(S("compact"), g->PopCompact, Label(S("Compact rows"))).Toggled) g->PopCompact = !g->PopCompact;
                UI::BeginContainer(S("pop_actions"), RowOptions().JustifyContent(UI::JustifyContent::End));
                if (UI::Button::Build(S("reset"), Label(S("Reset")), UI::Button::Options{}.Ghost()).Activated())
                {
                    g->PopArchived = false;
                    g->PopCompact = false;
                }
                if (UI::Button::Build(S("apply"), Label(S("Apply")), UI::Button::Options{}.Primary()).Activated()) UI::Popover::Close(g->Popover);
                UI::EndContainer();
            }
            UI::Popover::End(g->Popover);

            UI::Sheet::Begin(S("sheet"), g->Sheet, UI::Sheet::Options{}.Side(g->SheetSide).Title(S("Edit profile")));
            if (UI::Sheet::AcceptsContent(g->Sheet))
            {
                UI::TextInput::Build(S("sheet_name"), g->SheetName, UI::TextInput::Options{}.Placeholder(S("Display name")).Width(UI::SizeFill()));
                if (UI::Toggle::Build(S("sheet_updates"), g->SheetUpdates, Label(S("Email updates"))).Toggled) g->SheetUpdates = !g->SheetUpdates;
                BuildCombo(S("sheet_combo"), S("sheet_combo_popup"), g->SheetCombo, c_roles, 3, &g->SheetRole);
                if (UI::Button::Build(S("sheet_confirm"), Label(S("Delete profile")), UI::Button::Options{}.Danger()).Activated())
                    UI::Modal::Open(g->Confirm);
                UI::Sheet::BeginFooter(g->Sheet);
                if (UI::Button::Build(S("cancel"), Label(S("Cancel"))).Activated()) UI::Sheet::Close(g->Sheet);
                if (UI::Button::Build(S("save"), Label(S("Save")), UI::Button::Options{}.Primary()).Activated())
                {
                    UI::Sheet::Close(g->Sheet);
                    UI::Toast::Show(g->Toasts, { .Title = Label(S("Profile saved")), .Kind = UI::Toast::Kind::Success });
                }
                UI::Sheet::EndFooter(g->Sheet);
            }
            UI::Sheet::End(g->Sheet);

            {
                UI::Modal::Button buttons[] = { UI::Modal::Button{}.Label(S("Cancel")),
                    UI::Modal::Button{}.Label(S("Confirm")).Variant(UI::Button::Variant::Danger) };
                const UI::Modal::Result r = UI::Modal::Build(S("confirm"), g->Confirm,
                    UI::Modal::Options{}.Title(S("Confirm action?")).Message(S("Nested confirmation dialog.")).Buttons(buttons, 2));
                if (r.ButtonIndex >= 0) UI::Modal::Close(g->Confirm);
            }

            const UI::Toast::Result tr = UI::Toast::Build(S("toast_stack"), g->Toasts);
            if (tr.ActionToast.IsValid())
                UI::Toast::Show(g->Toasts, { .Title = Label(S("Note restored")), .Kind = UI::Toast::Kind::Success });
        }

        void Initialize(SArena* permanentArena)
        {
            g = SArena_Push<State>(permanentArena);
            g->Dialog = UI::Modal::MakeState();
            g->Confirm = UI::Modal::MakeState();
            g->Strict = UI::Modal::MakeState();
            g->Tall = UI::Modal::MakeState();
            g->DlgName = UI::TextInput::MakeState(64);
            g->DlgCombo = UI::ComboBox::MakeState();
            g->DlgMenu = UI::DropdownMenu::MakeState();
            g->MenuBar = UI::MenuBar::MakeState();
            g->LongMenu = UI::DropdownMenu::MakeState();
            g->ContextMenu = UI::DropdownMenu::MakeState();
            g->Popover = UI::Popover::MakeState();
            g->Toasts = UI::Toast::MakeState();
            g->Sheet = UI::Sheet::MakeState();
            g->SheetName = UI::TextInput::MakeState(64);
            g->SheetCombo = UI::ComboBox::MakeState();
        }

        void Build()
        {
            Dialogs();
            Menus();
            Tooltips();
            Popovers();
            ToastTriggers();
            Sheets();
        }

        void BuildLayers()
        {
            BuildDialogsLayer();
            BuildMenusAndOverlaysLayer();
        }

        void Shutdown()
        {
            UI::Modal::ReleaseState(g->Dialog);
            UI::Modal::ReleaseState(g->Confirm);
            UI::Modal::ReleaseState(g->Strict);
            UI::Modal::ReleaseState(g->Tall);
            UI::TextInput::ReleaseState(g->DlgName);
            UI::ComboBox::ReleaseState(g->DlgCombo);
            UI::DropdownMenu::ReleaseState(g->DlgMenu);
            UI::MenuBar::ReleaseState(g->MenuBar);
            UI::DropdownMenu::ReleaseState(g->LongMenu);
            UI::DropdownMenu::ReleaseState(g->ContextMenu);
            UI::Popover::ReleaseState(g->Popover);
            UI::Toast::ReleaseState(g->Toasts);
            UI::Sheet::ReleaseState(g->Sheet);
            UI::TextInput::ReleaseState(g->SheetName);
            UI::ComboBox::ReleaseState(g->SheetCombo);
        }
    }

    const Page OverlaysPage = { S("Overlays"), Initialize, Build, BuildLayers, Shutdown };
}
