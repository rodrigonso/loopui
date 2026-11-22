#include "loopui/pch.h"
#include "gallery.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/checkbox.h"
#include "loopui/ui/components/flyouts/dropdown_menu.h"
#include "loopui/ui/components/flyouts/menu_bar.h"
#include "loopui/ui/input/builtin_actions.h"
#include "loopui/ui/components/flyouts/popover.h"
#include "loopui/ui/components/flyouts/tooltip.h"
#include "loopui/ui/components/sheet.h"
#include "loopui/ui/components/text/text_input.h"
#include "loopui/ui/components/toast.h"
#include "loopui/ui/components/toggle.h"

namespace Gallery
{
    namespace
    {
        struct State
        {
            UI::Popover::State* Filters = nullptr;
            UI::MenuBar::State* Bar = nullptr;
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
            g->LongMenu = UI::DropdownMenu::MakeState(permanentArena);
            g->Context = UI::DropdownMenu::MakeState(permanentArena);
            g->Toasts = UI::Toast::MakeState(permanentArena);
            g->Sheet = UI::Sheet::MakeState(permanentArena);
            g->Name = UI::TextInput::MakeState(permanentArena, 64);
            const SChar* name = S("Ada Lovelace");
            UI::TextInput::SetText(g->Name, name, SStr_Length(name));
        }

        void ShowToast(UI::Toast::Kind kind, const SChar* title, const SChar* message, u32 durationMs = UI::Toast::c_defaultDurationMs,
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
                if (trigger.Activated()) UI::Popover::Toggle(g->Filters);

                if (UI::Popover::BeginBuild(S("filters_popover"), g->Filters, trigger, UI::Popover::Options{}.Width(UI::SizePixels(UI::Sp(260)))))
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
                        if (UI::Button(S("apply"), Label(S("Apply")), UI::ButtonOptions{}.Primary()).Activated()) UI::Popover::Close(g->Filters);
                    }
                    UI::EndContainer();
                }
                UI::Popover::EndBuild(g->Filters);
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
                        UI::Sheet::Open(g->Sheet);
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
            UI::MenuBar::BeginBuild(S("menu_bar"), g->Bar);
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
                    if (Item(S("m_delete"), file, Label(S("Delete")), ItemOptions{}.Danger()).Activated()) Picked(S("Delete"));
                }
                UI::MenuBar::EndMenu(g->Bar);

                UI::DropdownMenu::State* edit = UI::MenuBar::BeginMenu(S("edit"), g->Bar, Label(S("Edit")));
                {
                    const UI::Input::Builtins::Handles& builtins = UI::Input::Builtins::Get();
                    if (Item(S("e_undo"), edit, Label(S("Undo")), ItemOptions{}.Action(builtins.Undo)).Activated()) Picked(S("Undo"));
                    if (Item(S("e_redo"), edit, Label(S("Redo")), ItemOptions{}.Action(builtins.Redo)).Activated()) Picked(S("Redo"));
                    Separator(edit);
                    if (Item(S("e_cut"), edit, Label(S("Cut")), ItemOptions{}.Action(builtins.Cut)).Activated()) Picked(S("Cut"));
                    if (Item(S("e_copy"), edit, Label(S("Copy")), ItemOptions{}.Action(builtins.Copy)).Activated()) Picked(S("Copy"));
                    if (Item(S("e_paste"), edit, Label(S("Paste")), ItemOptions{}.Action(builtins.Paste)).Activated()) Picked(S("Paste"));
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
            UI::MenuBar::EndBuild(g->Bar);

            UI::BeginContainer(S("row"), RowOptions());
            {
                UI::ButtonResult longTrigger = UI::Button(S("long_trigger"), Label(S("Long menu")));
                if (longTrigger.Activated()) Open(g->LongMenu);
                BeginBuild(S("long_menu"), g->LongMenu, Params::FromResult(longTrigger), Options{}.PanelMaxHeight(UI::Sp(200)));
                for (u32 i = 0; i < 30; i++)
                {
                    SChar label[16];
                    SStr_Format(label, S("Row %u"), i);
                    if (Item(UI::KeyedID(S("long_item"), i), g->LongMenu, Label(label), ItemOptions{}.Disabled(i % 7 == 3)).Activated()) Picked(label);
                }
                EndBuild(g->LongMenu);

                UI::BeginContainer(S("context_area"), UI::ElementOptions{}.Width(UI::SizePixels(160)).Height(UI::SizePixels(40)).AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center).BorderRadius(UI::BorderRadius(UI::Sp(6))).BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface)).Clickable());
                UI::Text(S("hint"), Label(S("Right-click here")));
                const UI::ElementResult area = UI::EndContainer();
                if (area.MousePressed(UI::MouseButton::Right)) OpenAtMouse(g->Context);
                BeginBuild(S("context_menu"), g->Context, Params{});
                {
                    if (Item(S("c_cut"), g->Context, Label(S("Cut"))).Activated()) Picked(S("Cut"));
                    if (Item(S("c_copy"), g->Context, Label(S("Copy"))).Activated()) Picked(S("Copy"));
                    if (Item(S("c_paste"), g->Context, Label(S("Paste"))).Activated()) Picked(S("Paste"));
                }
                EndBuild(g->Context);
                UI::Text(S("menu_event"), Label(g->MenuEvent));
            }
            UI::EndContainer();
            EndSection();
        }

        void Build()
        {
            Menus();
            Tooltips();
            Popovers();
            Toasts();
            Sheets();
        }

        void BuildLayers()
        {
            if (UI::Sheet::BeginBuild(S("sheet"), g->Sheet, UI::Sheet::Options{}.Side(g->SheetSide).Title(S("Edit profile"))))
            {
                UI::Text(S("intro"), Label(S("Changes apply to every device signed in to this account.")),
                    UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)).TextWrap(UI::TextWrap::Wrap));
                UI::TextInput::Build(S("name"), g->Name, UI::TextInput::Options{}.Placeholder(S("Name")).Width(UI::SizeFill()));
                if (UI::Checkbox(S("updates"), g->Updates, Label(S("Email me about updates"))).Toggled) g->Updates = !g->Updates;

                UI::Sheet::BeginFooter(g->Sheet);
                {
                    if (UI::Button(S("cancel"), Label(S("Cancel"))).Activated()) UI::Sheet::Close(g->Sheet);
                    if (UI::Button(S("save"), Label(S("Save")), UI::ButtonOptions{}.Primary()).Activated())
                    {
                        UI::Sheet::Close(g->Sheet);
                        ShowToast(UI::Toast::Kind::Success, S("Profile saved"), S("Your changes are live."));
                    }
                }
                UI::Sheet::EndFooter(g->Sheet);
            }
            UI::Sheet::EndBuild(g->Sheet);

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