#include "loopui/pch.h"
#include "gallery.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/checkbox.h"
#include "loopui/ui/components/flyouts/popover.h"
#include "loopui/ui/components/flyouts/tooltip.h"
#include "loopui/ui/components/sheet.h"
#include "loopui/ui/components/text/text_input.h"
#include "loopui/ui/components/toast.h"
#include "loopui/ui/components/toggle.h"

// What floats over the window: tooltips on hover and focus, a popover holding a small form,
// toasts of every kind, and a sheet from each edge.
namespace Gallery
{
    namespace
    {
        struct State
        {
            UI::Popover::State* Filters = nullptr;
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

        void Build()
        {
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