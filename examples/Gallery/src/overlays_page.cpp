#include "loopui/pch.h"
#include "gallery.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/checkbox.h"
#include "loopui/ui/components/composites/overlays/dropdown_menu.h"
#include "loopui/ui/components/composites/overlays/menu_bar.h"
#include "loopui/ui/components/composites/overlays/popover.h"
#include "loopui/ui/components/composites/overlays/tooltip.h"
#include "loopui/ui/components/composites/overlays/sheet.h"
#include "loopui/ui/components/composites/overlays/modal.h"
#include "loopui/ui/components/composites/pickers/combo_box.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/composites/overlays/toast.h"
#include "loopui/ui/components/controls/toggle.h"

namespace Gallery
{
    namespace
    {
        struct State
        {
            UI::Popover::State* Filters = nullptr;
            UI::MenuBar::State* Bar = nullptr;
            UI::Modal::State* Dlg = nullptr;
            UI::Modal::State* Confirm = nullptr;
            UI::ComboBox::State* DlgCombo = nullptr;
            UI::ComboBox::State* SheetCombo = nullptr;
            UI::DropdownMenu::State* DlgMenu = nullptr;
            UI::TextInput::State* DlgName = nullptr;
            i64 DlgFruit = 0;
            i64 SheetFruit = 0;
            bool Tall = false;
            bool Strict = false;
            UI::DropdownMenu::State* LongMenu = nullptr;
            UI::DropdownMenu::State* Context = nullptr;
            bool WordWrap = true;
            bool StatusBar = true;
            SChar MenuEvent[64] = {};
            UI::Toast::State* Toasts = nullptr;
            UI::Sheet::State* Sheet = nullptr;
            UI::TextInput::State* Name = nullptr;
            UI::Sheet::Side SheetSide = UI::Sheet::Side::Right;
            UI::Toast::Handle Undoable = 0;
            bool ShowArchived = true;
            bool CompactRows = false;
            bool Updates = true;
        };

        State* g = nullptr;

        void Initialize(SArena* permanentArena)
        {
            g = SArena_PushAndZeroStruct(permanentArena, State);
            *g = {};
            g->Filters = UI::Popover::MakeState(permanentArena);
            g->Bar = UI::MenuBar::MakeState(permanentArena);
            g->Dlg = UI::Modal::MakeState(permanentArena);
            g->Confirm = UI::Modal::MakeState(permanentArena);
            g->DlgCombo = UI::ComboBox::MakeState(permanentArena);
            g->SheetCombo = UI::ComboBox::MakeState(permanentArena);
            g->DlgMenu = UI::DropdownMenu::MakeState(permanentArena);
            g->DlgName = UI::TextInput::MakeState(permanentArena, 64);
            g->LongMenu = UI::DropdownMenu::MakeState(permanentArena);
            g->Context = UI::DropdownMenu::MakeState(permanentArena);
            g->Toasts = UI::Toast::MakeState(permanentArena);
            g->Sheet = UI::Sheet::MakeState(permanentArena);
            g->Name = UI::TextInput::MakeState(permanentArena, 64);
            const SChar* name = S("Ada Lovelace");
            UI::TextInput::SetText(g->Name, name, SStr_Length(name));
        }

        void ShowToast(UI::Toast::Kind kind, const SChar* title, const SChar* message, u32 durationMs = UI::Toast::DefaultDurationMs,
            const SChar* action = nullptr)
        {
            UI::Toast::Params params = {};
            params.Title = Label(title);
            params.Message = Label(message);
            params.Kind = kind;
            params.DurationMs = durationMs;
            if (action) params.ActionLabel = Label(action);
            const UI::Toast::Handle handle = UI::Toast::Show(g->Toasts, params);
            if (action) g->Undoable = handle;
        }

        void Tooltips()
        {
            BeginSection(S("tooltips"), S("Tooltips"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                UI::Tooltip(S("above_tip"), UI::Button(S("tip_above"), Label(S("Above"))), Label(S("Opens above")), UI::TooltipOptions{}.Top());
                UI::Tooltip(S("below_tip"), UI::Button(S("tip_below"), Label(S("Below"))), Label(S("Opens below")));
                UI::Tooltip(S("start_tip"), UI::Button(S("tip_start"), Label(S("Start"))), Label(S("Opens to the left")), UI::TooltipOptions{}.Left());
                UI::Tooltip(S("end_tip"), UI::Button(S("tip_end"), Label(S("End"))), Label(S("Opens to the right")), UI::TooltipOptions{}.Right());
                UI::Tooltip(S("icon_tip"), UI::IconButton(S("tip_icon"), UI::IconId::Search, UI::ButtonOptions{}.Ghost()), Label(S("Search")));
                UI::Tooltip(S("long_tip"), UI::Button(S("tip_long"), Label(S("Long text"))),
                    Label(S("A longer tooltip wraps onto more lines once it reaches its maximum width, rather than running off the window.")));
            }
            UI::EndContainer();
            EndSection();
        }

        void Popovers()
        {
            BeginSection(S("popovers"), S("Popover"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                UI::ButtonResult trigger = UI::Button(S("popover_trigger"), Label(S("Filters")),
                    UI::ButtonOptions{}.Leading(UI::ButtonAffix{}.Icon(UI::IconId::Filter)));
                if (trigger.Activated()) UI::Overlay::Toggle(g->Filters);

                if (UI::Popover::Begin(S("filters_popover"), g->Filters, trigger, UI::Popover::Options{}.Width(UI::SizePixels(UI::Sp(260)))))
                {
                    UI::Text(S("heading"), Label(S("Filter notes")), UI::TextOptions{}.Bold());
                    if (UI::Checkbox(S("archived"), g->ShowArchived, Label(S("Show archived"))).Toggled) g->ShowArchived = !g->ShowArchived;
                    if (UI::Toggle(S("compact"), g->CompactRows, Label(S("Compact rows"))).Toggled) g->CompactRows = !g->CompactRows;
                    UI::BeginContainer(S("actions"), RowOptions().JustifyContent(UI::JustifyContent::End));
                    {
                        if (UI::Button(S("reset"), Label(S("Reset")), UI::ButtonOptions{}.Ghost()).Activated())
                        {
                            g->ShowArchived = true;
                            g->CompactRows = false;
                        }
                        if (UI::Button(S("apply"), Label(S("Apply")), UI::ButtonOptions{}.Primary()).Activated()) UI::Overlay::Close(g->Filters);
                    }
                    UI::EndContainer();
                }
                UI::Popover::End(g->Filters);
            }
            UI::EndContainer();
            EndSection();
        }

        void Toasts()
        {
            BeginSection(S("toasts"), S("Toasts"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                if (UI::Button(S("toast_info"), Label(S("Info toast"))).Activated())
                    ShowToast(UI::Toast::Kind::Info, S("Sync scheduled"), S("Notes will sync again in 5 minutes."));
                if (UI::Button(S("toast_success"), Label(S("Success toast"))).Activated())
                    ShowToast(UI::Toast::Kind::Success, S("Note saved"), S("Your changes are safe."));
                if (UI::Button(S("toast_warning"), Label(S("Warning toast"))).Activated())
                    ShowToast(UI::Toast::Kind::Warning, S("Storage almost full"), S("Free some space to keep syncing."));
                if (UI::Button(S("toast_danger"), Label(S("Danger toast"))).Activated())
                    ShowToast(UI::Toast::Kind::Danger, S("Sync failed"), S("Check your connection and try again."));
                if (UI::Button(S("toast_sticky"), Label(S("Sticky with action"))).Activated())
                    ShowToast(UI::Toast::Kind::Info, S("Note archived"), S("It stays until you close it."), 0, S("Undo"));
                if (UI::Button(S("toast_clear"), Label(S("Clear all")), UI::ButtonOptions{}.Ghost()).Activated()) UI::Toast::Clear(g->Toasts);
            }
            UI::EndContainer();
            EndSection();
        }

        void Sheets()
        {
            BeginSection(S("sheets"), S("Sheet"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                constexpr UI::Sheet::Side sides[] = { UI::Sheet::Side::Right, UI::Sheet::Side::Left, UI::Sheet::Side::Bottom };
                constexpr const SChar* ids[] = { S("open_sheet"), S("open_sheet_left"), S("open_sheet_bottom") };
                constexpr const SChar* labels[] = { S("Open sheet"), S("From the left"), S("From the bottom") };
                for (u32 i = 0; i < 3; i++)
                {
                    if (UI::Button(ids[i], Label(labels[i])).Activated())
                    {
                        g->SheetSide = sides[i];
                        UI::Overlay::Open(g->Sheet);
                    }
                }
            }
            UI::EndContainer();
            EndSection();
        }

        void Picked(const SChar* what) { SStr_Format(g->MenuEvent, S("Picked %s"), what); }

        void Menus()
        {
            using namespace UI::DropdownMenu;
            BeginSection(S("menus"), S("Menus"));
            UI::MenuBar::Begin(S("menu_bar"), g->Bar);
            {
                UI::DropdownMenu::State* file = UI::MenuBar::BeginMenu(S("file"), g->Bar, Label(S("File")));
                {
                    if (Item(S("m_new"), file, Label(S("New")), ItemOptions{}.Icon(UI::IconId::Add).Shortcut(Input::PrimaryChord(Input::Keys::Character(u'n')))).Activated()) Picked(S("New"));
                    if (Item(S("m_open"), file, Label(S("Open")), ItemOptions{}.Shortcut(Input::PrimaryChord(Input::Keys::Character(u'o')))).Activated()) Picked(S("Open"));
                    BeginSubmenu(S("m_recent"), file, Label(S("Open recent")));
                    {
                        if (Item(S("m_r1"), file, Label(S("notes.md"))).Activated()) Picked(S("notes.md"));
                        if (Item(S("m_r2"), file, Label(S("todo.txt"))).Activated()) Picked(S("todo.txt"));
                        BeginSubmenu(S("m_more"), file, Label(S("More")));
                        if (Item(S("m_r3"), file, Label(S("old.md"))).Activated()) Picked(S("old.md"));
                        EndSubmenu(file);
                    }
                    EndSubmenu(file);
                    Separator(file);
                    if (Item(S("m_save"), file, Label(S("Save")), ItemOptions{}.Disabled()).Activated()) Picked(S("Save"));
                    if (Item(S("m_wrap"), file, Label(S("Word wrap")), ItemOptions{}.Checked(g->WordWrap)).Activated()) g->WordWrap = !g->WordWrap;
                    Separator(file);
                    SectionHeader(file, Label(S("Danger zone")));
                    if (Item(S("m_delete"), file, Label(S("Delete")), ItemOptions{}.Danger()).Activated()) UI::Overlay::Open(g->Confirm);
                }
                UI::MenuBar::EndMenu(g->Bar);

                UI::DropdownMenu::State* edit = UI::MenuBar::BeginMenu(S("edit"), g->Bar, Label(S("Edit")));
                {
                    if (Item(S("e_undo"), edit, Label(S("Undo")), ItemOptions{}.Action(UI::Input::Builtins::Undo)).Activated()) Picked(S("Undo"));
                    if (Item(S("e_redo"), edit, Label(S("Redo")), ItemOptions{}.Action(UI::Input::Builtins::Redo)).Activated()) Picked(S("Redo"));
                    Separator(edit);
                    if (Item(S("e_cut"), edit, Label(S("Cut")), ItemOptions{}.Action(UI::Input::Builtins::Cut)).Activated()) Picked(S("Cut"));
                    if (Item(S("e_copy"), edit, Label(S("Copy")), ItemOptions{}.Action(UI::Input::Builtins::Copy)).Activated()) Picked(S("Copy"));
                    if (Item(S("e_paste"), edit, Label(S("Paste")), ItemOptions{}.Action(UI::Input::Builtins::Paste)).Activated()) Picked(S("Paste"));
                }
                UI::MenuBar::EndMenu(g->Bar);

                UI::DropdownMenu::State* view = UI::MenuBar::BeginMenu(S("view"), g->Bar, Label(S("View")));
                {
                    if (Item(S("v_status"), view, Label(S("Status bar")), ItemOptions{}.Checked(g->StatusBar)).Activated()) g->StatusBar = !g->StatusBar;
                    BeginSubmenu(S("v_zoom"), view, Label(S("Zoom")));
                    {
                        if (Item(S("v_zoom_in"), view, Label(S("Zoom in"))).Activated()) Picked(S("Zoom in"));
                        if (Item(S("v_zoom_out"), view, Label(S("Zoom out"))).Activated()) Picked(S("Zoom out"));
                    }
                    EndSubmenu(view);
                }
                UI::MenuBar::EndMenu(g->Bar);
            }
            UI::MenuBar::End(g->Bar);

            UI::BeginContainer(S("row"), RowOptions());
            {
                UI::ButtonResult longTrigger = UI::Button(S("long_trigger"), Label(S("Long menu")));
                if (longTrigger.Activated()) Open(g->LongMenu);
                Begin(S("long_menu"), g->LongMenu, Params::FromResult(longTrigger), Options{}.PanelMaxHeight(UI::Sp(200)));
                for (u32 i = 0; i < 30; i++)
                {
                    SChar label[16];
                    SStr_Format(label, S("Row %u"), i);
                    if (Item(UI::KeyedID(S("long_item"), i), g->LongMenu, Label(label), ItemOptions{}.Disabled(i % 7 == 3)).Activated()) Picked(label);
                }
                End(g->LongMenu);

                UI::BeginContainer(S("context_area"), UI::ElementOptions{}.Width(UI::SizePixels(160)).Height(UI::SizePixels(40)).AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center).BorderRadius(UI::BorderRadius(UI::Sp(6))).BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface)).Clickable());
                UI::Text(S("hint"), Label(S("Right-click here")));
                const UI::ElementResult area = UI::EndContainer();
                if (area.MousePressed(Input::PointerButton::Right)) OpenAtMouse(g->Context);
                Begin(S("context_menu"), g->Context, Params{});
                {
                    if (Item(S("c_cut"), g->Context, Label(S("Cut"))).Activated()) Picked(S("Cut"));
                    if (Item(S("c_copy"), g->Context, Label(S("Copy"))).Activated()) Picked(S("Copy"));
                    if (Item(S("c_paste"), g->Context, Label(S("Paste"))).Activated()) Picked(S("Paste"));
                }
                End(g->Context);
                UI::Text(S("menu_event"), Label(g->MenuEvent));
            }
            UI::EndContainer();
            EndSection();
        }

        constexpr const SChar* c_fruits[] = { S("Apple"), S("Banana"), S("Cherry"), S("Damson") };

        void Combo(const SChar* id, const SChar* popupId, UI::ComboBox::State* combo, i64* selected)
        {
            UI::ComboBox::SetSelectedIndex(combo, *selected);
            UI::ComboBox::Trigger(id, combo, { .ItemCount = 4 }, UI::ComboBox::TriggerOptions{}.SelectedLabel(Label(c_fruits[*selected])).Width(UI::SizePixels(UI::Sp(160))));
            UI::ComboBox::Begin(popupId, combo);
            if (UI::ComboBox::AcceptsContent(combo))
            {
                for (i64 i = UI::ComboBox::FirstVisibleRow(combo); i < UI::ComboBox::LastVisibleRow(combo) && i < 4; i++) UI::ComboBox::Item(combo, i, Label(c_fruits[i]));
            }
            const UI::ComboBox::Result result = UI::ComboBox::End(combo);
            if (result.SelectionChanged && result.SelectedIndex >= 0) *selected = result.SelectedIndex;
        }

        void Dialogs()
        {
            BeginSection(S("dialogs"), S("Dialogs"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                if (UI::Button(S("open_dlg"), Label(S("Dialog"))).Activated()) { g->Strict = false; g->Tall = false; UI::Overlay::Open(g->Dlg); }
                if (UI::Button(S("open_strict"), Label(S("Required dialog"))).Activated()) { g->Strict = true; g->Tall = false; UI::Overlay::Open(g->Dlg); }
                if (UI::Button(S("open_tall"), Label(S("Tall dialog"))).Activated()) { g->Strict = false; g->Tall = true; UI::Overlay::Open(g->Dlg); }
            }
            UI::EndContainer();
            EndSection();
        }

        void BuildDialogs()
        {
            const UI::Modal::Options dialog = UI::Modal::Options{}
                                                  .Title(g->Strict ? S("Choose before you go on") : S("A dialog with a title long enough to wrap onto a second line"))
                                                  .Dismissable(!g->Strict);
            if (UI::Modal::Begin(S("dlg"), g->Dlg, dialog))
            {
                UI::TextInput::Build(S("dlg_name"), g->DlgName, UI::TextInput::Options{}.Placeholder(S("Name")).Width(UI::SizeFill()));
                Combo(S("dlg_combo"), S("dlg_combo_popup"), g->DlgCombo, &g->DlgFruit);
                const UI::ButtonResult menuButton = UI::Button(S("dlg_menu_btn"), Label(S("More")));
                if (menuButton.Activated()) UI::DropdownMenu::Open(g->DlgMenu);
                UI::DropdownMenu::Begin(S("dlg_menu"), g->DlgMenu, UI::DropdownMenu::Params::FromResult(menuButton));
                if (UI::DropdownMenu::Item(S("dm_a"), g->DlgMenu, Label(S("Alpha"))).Activated()) Picked(S("Alpha"));
                if (UI::DropdownMenu::Item(S("dm_b"), g->DlgMenu, Label(S("Beta"))).Activated()) Picked(S("Beta"));
                UI::DropdownMenu::End(g->DlgMenu);
                if (UI::Button(S("dlg_nested"), Label(S("Ask to confirm"))).Activated()) UI::Overlay::Open(g->Confirm);
                if (UI::Button(S("dlg_toast"), Label(S("Show a toast"))).Activated()) ShowToast(UI::Toast::Kind::Info, S("From the dialog"), S("A toast over a dialog."));
                for (u32 i = 0; g->Tall && i < 40; i++) UI::Text(UI::KeyedID(S("tall_line"), i), Label(S("A line of content in a tall dialog.")));

                UI::Modal::BeginFooter(g->Dlg);
                if (UI::Button(S("dlg_close"), Label(S("Close")), UI::ButtonOptions{}.Primary()).Activated()) UI::Overlay::Close(g->Dlg);
                UI::Modal::EndFooter(g->Dlg);
            }
            UI::Modal::End(g->Dlg);
            {
                UI::Modal::Button buttons[] = { UI::Modal::Button{}.Label(S("No")), UI::Modal::Button{}.Label(S("Yes")).Variant(UI::ButtonVariant::Primary) };
                const UI::Modal::Result confirm = UI::Modal::Build(S("confirm"), g->Confirm, UI::Modal::Options{}.Title(S("Are you sure?")).Message(S("This asks from inside another overlay.")).Buttons(buttons, 2));
                if (confirm.ButtonIndex == 1) Picked(S("Yes"));
            }
        }

        void Build()
        {
            Dialogs();
            Menus();
            Tooltips();
            Popovers();
            Toasts();
            Sheets();
        }

        void BuildLayers()
        {
            if (UI::Sheet::Begin(S("sheet"), g->Sheet, UI::Sheet::Options{}.Side(g->SheetSide).Title(S("Edit profile"))))
            {
                UI::Text(S("intro"), Label(S("Changes apply to every device signed in to this account.")),
                    UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)).TextWrap(UI::TextWrap::Wrap));
                UI::TextInput::Build(S("name"), g->Name, UI::TextInput::Options{}.Placeholder(S("Name")).Width(UI::SizeFill()));
                if (UI::Checkbox(S("updates"), g->Updates, Label(S("Email me about updates"))).Toggled) g->Updates = !g->Updates;
                Combo(S("sheet_combo"), S("sheet_combo_popup"), g->SheetCombo, &g->SheetFruit);
                if (UI::Button(S("sheet_confirm"), Label(S("Ask to confirm"))).Activated()) UI::Overlay::Open(g->Confirm);

                UI::Sheet::BeginFooter(g->Sheet);
                {
                    if (UI::Button(S("cancel"), Label(S("Cancel"))).Activated()) UI::Overlay::Close(g->Sheet);
                    if (UI::Button(S("save"), Label(S("Save")), UI::ButtonOptions{}.Primary()).Activated())
                    {
                        UI::Overlay::Close(g->Sheet);
                        ShowToast(UI::Toast::Kind::Success, S("Profile saved"), S("Your changes are live."));
                    }
                }
                UI::Sheet::EndFooter(g->Sheet);
            }
            UI::Sheet::End(g->Sheet);
            BuildDialogs();

            const UI::Toast::Result toasts = UI::Toast::Build(S("toast_stack"), g->Toasts);
            if (toasts.ActionToast && toasts.ActionToast == g->Undoable)
            {
                g->Undoable = 0;
                ShowToast(UI::Toast::Kind::Success, S("Note restored"), S("It is back in your notes."));
            }
        }
    }

    const Page OverlaysPage = { S("Overlays"), Initialize, Build, BuildLayers };
}