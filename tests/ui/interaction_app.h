#pragma once

#include "tests/ui/support.h"
#include "loopui/platform/tasks/tasks_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/spinner.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/overlays/dropdown_menu.h"
#include "loopui/ui/components/composites/overlays/modal.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    template <int Instance>
    struct HarnessInteractionApp
    {
        struct State
        {
            u32 Clicks = 0;
            u32 Completions = 0;
            bool SpinningTask = false;
            UI::Input::ActionHandle Increment = {};
            UI::Input::ActionHandle OpenDialog = {};
            UI::TextInput::State* Name = nullptr;
            UI::TextInput::State* Copy = nullptr;
            UI::Modal::State* Dialog = nullptr;
            UI::DropdownMenu::State* Menu = nullptr;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->Increment = UI::Input::RegisterAction(S("test.increment"),
                UI::Input::ActionOptions{}.Label(S("Increment")).Default(Primary(u'i')));
            g->OpenDialog = UI::Input::RegisterAction(S("test.open_dialog"),
                UI::Input::ActionOptions{}.Label(S("Open dialog")).Default(Primary(u'o')));
            g->Name = UI::TextInput::MakeState(64);
            g->Copy = UI::TextInput::MakeState(64);
            g->Dialog = UI::Modal::MakeState();
            g->Menu = UI::DropdownMenu::MakeState();
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(g->Name);
            UI::TextInput::ReleaseState(g->Copy);
            UI::Modal::ReleaseState(g->Dialog);
            UI::DropdownMenu::ReleaseState(g->Menu);
        }

        static void Work(void*) {}
        static void SlowWork(void*) { Harness::Platform::Pause(300); }
        static void Completed(void*) { ++g->Completions; }
        static void VerySlowWork(void*) { Harness::Platform::Pause(2000); }
        static void SpinningCompleted(void*)
        {
            g->SpinningTask = false;
            ++g->Completions;
        }

        static void Text(const SChar* id, u64 value)
        {
            SChar text[32];
            SStr_Format(text, S("%llu"), (unsigned long long)value);
            UI::Text(id, SString_FromCStr(UI::GetArena(), text));
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            if (UI::Input::Use(g->Increment)) ++g->Clicks;
            if (UI::Input::Use(g->OpenDialog)) UI::Modal::Open(g->Dialog);
            UI::ElementResult openMenu = {};
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            {
                if (UI::Button::Build(S("increment"), SString_Literal(frame, S("Increment"))).Activated()) ++g->Clicks;
                if (UI::Button::Build(S("submit_task"), SString_Literal(frame, S("Submit task"))).Activated())
                    CHECK(Tasks::IsValid(Tasks::Submit(Work, Completed, nullptr)));
                if (UI::Button::Build(S("submit_slow_task"), SString_Literal(frame, S("Submit slow task"))).Activated())
                    CHECK(Tasks::IsValid(Tasks::Submit(SlowWork, Completed, nullptr)));
                if (UI::Button::Build(S("open_dialog"), SString_Literal(frame, S("Open dialog"))).Activated()) UI::Modal::Open(g->Dialog);
                Text(S("count"), g->Clicks);
                Text(S("completions"), g->Completions);
                Text(S("time"), UI::GetFrameTimeUs());
                UI::TextInput::Build(S("name"), g->Name, UI::TextInput::Options{}.Width(UI::SizePixels(240)));
                UI::TextInput::Build(S("copy"), g->Copy, UI::TextInput::Options{}.Width(UI::SizePixels(240)));
                openMenu = UI::Button::Build(S("open_menu"), SString_Literal(frame, S("Open menu")));
                if (openMenu.Activated()) UI::DropdownMenu::Open(g->Menu);
                if (UI::Button::Build(S("submit_spinning_task"), SString_Literal(frame, S("Submit spinning task"))).Activated())
                    g->SpinningTask = Tasks::IsValid(Tasks::Submit(VerySlowWork, SpinningCompleted, nullptr));
                if (g->SpinningTask) UI::Spinner(S("busy"));
            }
            UI::EndContainer();
            UI::DropdownMenu::Begin(S("menu"), g->Menu, UI::DropdownMenu::Params::FromResult(openMenu));
            {
                UI::DropdownMenu::BuildItem(S("menu_item"), g->Menu, SString_Literal(frame, S("Item")));
                UI::DropdownMenu::BeginSubmenu(S("menu_more"), g->Menu, SString_Literal(frame, S("More")));
                UI::DropdownMenu::BuildItem(S("menu_more_item"), g->Menu, SString_Literal(frame, S("Nested item")));
                UI::DropdownMenu::EndSubmenu(g->Menu);
            }
            UI::DropdownMenu::End(g->Menu);
            if (UI::Modal::IsOpen(g->Dialog))
                UI::Modal::Build(S("dialog"), g->Dialog, UI::Modal::Options{}.Title(S("Dialog")).Message(S("Press escape to close.")));
        }
    };

    template <int Instance>
    Session* Open(Size32 size = { 640, 480 }, bool reducedMotion = true)
    {
        return OpenFor<HarnessInteractionApp<Instance>>(size, reducedMotion);
    }
}
