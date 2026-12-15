#include "tests/test_common.h"
#include "loopui/platform/clipboard/clipboard.h"
#include "loopui/core/types/arena_internal.h"
#include "harness/automation/automation.h"
#include "harness/cli/view/preview.h"
#include "harness/diagnostics.h"
#include "harness/live_frame.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/platform/tasks/tasks_internal.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/renderer/internal/draw_list.h"
#include "loopui/platform/renderer/internal/image_cache.h"
#include "loopui/platform/renderer/internal/text.h"
#include "loopui/platform/text/text.h"
#include "loopui/platform/http/http.h"
#include "loopui/platform/icons/icons_internal.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/windowing/windowing_internal.h"
#include "loopui/host/host_internal.h"
#include "loopui/platform/event_queue/event_queue_internal.h"
#include "loopui/ui/components/controls/accordion.h"
#include "loopui/ui/components/controls/app_bar.h"
#include "loopui/ui/components/controls/avatar.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/controls/alert.h"
#include "loopui/ui/components/controls/link.h"
#include "loopui/ui/components/controls/empty_state.h"
#include "loopui/ui/components/controls/breadcrumb.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/card.h"
#include "loopui/ui/components/controls/checkbox.h"
#include "loopui/ui/components/controls/chip.h"
#include "loopui/ui/components/controls/file_drop_zone.h"
#include "loopui/ui/components/controls/form_field.h"
#include "loopui/ui/components/controls/pagination.h"
#include "loopui/ui/components/controls/radio_group.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/components/controls/segmented_button.h"
#include "loopui/ui/components/controls/slider.h"
#include "loopui/ui/components/controls/split_view.h"
#include "loopui/ui/components/controls/stepper.h"
#include "loopui/ui/components/controls/toggle.h"
#include "loopui/ui/components/primitives/grid.h"
#include "loopui/ui/components/primitives/image.h"
#include "loopui/ui/components/primitives/progress.h"
#include "loopui/ui/components/primitives/spinner.h"
#include "loopui/ui/components/controls/calendar.h"
#include "loopui/ui/components/composites/internal/list_core.h"
#include "loopui/ui/components/composites/collections/command_palette.h"
#include "loopui/ui/components/composites/collections/filterable_list_view.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/composites/collections/table_view.h"
#include "loopui/ui/components/composites/collections/tree_view.h"
#include "loopui/ui/components/primitives/scrollbar.h"
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/ui/components/composites/overlays/popover.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/pickers/color_picker.h"
#include "loopui/ui/components/composites/pickers/combo_box.h"
#include "loopui/ui/components/composites/pickers/date_picker.h"
#include "loopui/ui/components/composites/pickers/multi_select.h"
#include "loopui/ui/components/composites/pickers/time_picker.h"
#include "loopui/ui/components/composites/pickers/tree_select.h"
#include "loopui/ui/components/composites/overlays/dropdown_menu.h"
#include "loopui/ui/components/composites/overlays/menu_bar.h"
#include "loopui/ui/components/composites/overlays/tooltip.h"
#include "loopui/ui/components/composites/overlays/modal.h"
#include "loopui/ui/components/composites/overlays/sheet.h"
#include "loopui/ui/components/composites/tabs/tabs.h"
#include "loopui/ui/components/composites/fields/number_field.h"
#include "loopui/ui/components/composites/fields/tag_input.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/composites/overlays/toast.h"
#include "loopui/ui/components/controls/toolbar.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/settings.h"
#include "loopui/ui/components/internal/text_core.h"
#include <stdlib.h>
#include <type_traits>

void RunOptionsTests();

namespace
{
    namespace Automation = Harness::Automation;

    u64 g_seed = 0x5EED;

    void Print(const Json::Value& value)
    {
        const SArenaTemp arena = SArena_BeginScratch();
        const SChar* text = Json::Serialize(arena.Arena, value, false);
        const u32 units = SStr_Length(text);
        const u32 bytes = SStr_ToUtf8(text, units, nullptr, 0);
        auto* utf8 = SArena_PushArrayRaw<char>(arena.Arena, (size_t)bytes + 1);
        SStr_ToUtf8(text, units, utf8, bytes);
        utf8[bytes] = 0;
        printf("%s\n", utf8);
        SArena_EndScratch(arena);
    }

    bool Expect(bool ok, const char* what, int line)
    {
        LoopTest::Check(ok, what, line);
        return ok;
    }
#define CHECK(expression) Expect((expression), #expression, __LINE__)

    const Json::Value& Do(Automation::Engine* engine, const SChar* line, int sourceLine)
    {
        ++LoopTest::g_checks;
        const Json::Value& reply = Automation::Run(engine, line);
        if (!Automation::Succeeded(reply))
        {
            ++LoopTest::g_failures;
            printf("  FAIL %s, line %d: ", LoopTest::g_currentCase, sourceLine);
            Print(reply);
        }
        return reply;
    }
#define DO(engine, line) Do(engine, S(line), __LINE__)

    const Json::Value& Fails(Automation::Engine* engine, const SChar* line, const SChar* code, int sourceLine)
    {
        ++LoopTest::g_checks;
        const Json::Value& reply = Automation::Run(engine, line);
        const SChar* actual = Automation::ErrorCode(reply);
        if (actual && !SStr_Compare(actual, code)) return reply;
        ++LoopTest::g_failures;
        printf("  FAIL %s, line %d: expected an error; got ", LoopTest::g_currentCase, sourceLine);
        Print(reply);
        return reply;
    }
#define FAILS(engine, line, code) Fails(engine, S(line), S(code), __LINE__)

    u64 NumberText(Automation::Engine* engine, const SChar* line)
    {
        const Json::Value* result = Automation::Result(Automation::Run(engine, line));
        if (!result || !Json::IsArray(result) || result->ArrayValue.Count != 1) return UINT64_MAX;
        const Json::Value* data = Json::Get(&result->ArrayValue.Items[0], S("data"));
        const Json::Value* text = data ? Json::Get(data, S("text")) : nullptr;
        if (!text || !Json::IsString(text)) return UINT64_MAX;
        u64 value = 0;
        for (const SChar* c = Json::AsString(text); *c; ++c) value = value * 10 + (u64)(*c - u'0');
        return value;
    }

    u32 QueryCount(Automation::Engine* engine, const SChar* line)
    {
        const Json::Value* result = Automation::Result(Automation::Run(engine, line));
        return result && Json::IsArray(result) ? result->ArrayValue.Count : 0;
    }

    struct Panel
    {
        bool Open = false;
        f64 X = 0;
        f64 Y = 0;
        f64 Opacity = 1;
    };

    Panel SubmenuPanel(Automation::Engine* engine)
    {
        Panel panel = {};
        const Json::Value* result =
            Automation::Result(Automation::Run(engine, S("query --type dropdownMenu --fields data.open,geometry.border,style.opacity")));
        if (!result || !Json::IsArray(result)) return panel;
        for (u32 i = 0; i < result->ArrayValue.Count; ++i)
        {
            const Json::Value* element = &result->ArrayValue.Items[i];
            const Json::Value* id = Json::Get(element, S("id"));
            if (!id || !SStr_Compare(Json::AsString(id), S("menu"))) continue;

            const Json::Value* data = Json::Get(element, S("data"));
            const Json::Value* open = data ? Json::Get(data, S("open")) : nullptr;
            const Json::Value* geometry = Json::Get(element, S("geometry"));
            const Json::Value* border = geometry ? Json::Get(geometry, S("border")) : nullptr;
            const Json::Value* x = border ? Json::Get(border, S("x")) : nullptr;
            const Json::Value* y = border ? Json::Get(border, S("y")) : nullptr;
            const Json::Value* style = Json::Get(element, S("style"));
            const Json::Value* opacity = style ? Json::Get(style, S("opacity")) : nullptr;

            panel.Open = open && Json::AsBool(open);
            panel.X = Json::AsNumber(x, panel.X);
            panel.Y = Json::AsNumber(y, panel.Y);
            panel.Opacity = Json::AsNumber(opacity, panel.Opacity);
            return panel;
        }
        return panel;
    }

    template <int Instance>
    struct TestApp
    {
        struct State
        {
            u32 Clicks = 0;
            u32 Completions = 0;
            bool TaskSubmitted = false;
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
                UI::Input::ActionOptions{}.Label(S("Increment")).Default(Input::PrimaryChord(Input::Keys::Character(u'i'))));
            g->OpenDialog = UI::Input::RegisterAction(S("test.open_dialog"),
                UI::Input::ActionOptions{}.Label(S("Open dialog")).Default(Input::PrimaryChord(Input::Keys::Character(u'o'))));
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
                    g->TaskSubmitted = Tasks::IsValid(Tasks::Submit(Work, Completed, nullptr));
                if (UI::Button::Build(S("submit_slow_task"), SString_Literal(frame, S("Submit slow task"))).Activated())
                    g->TaskSubmitted = Tasks::IsValid(Tasks::Submit(SlowWork, Completed, nullptr));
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

        static Host::Config Config()
        {
            Host::Config config = {};
            config.AppName = S("LoopUIUiTests");
            config.Initialize = Initialize;
            config.Build = Build;
            config.Shutdown = Shutdown;
            return config;
        }
    };

    // Delayed and periodic tasks, and the local date, which the harness keeps on virtual time.
    struct TimerApp
    {
        struct State
        {
            Tasks::Handle Delayed = Tasks::InvalidHandle;
            Tasks::Handle Periodic = Tasks::InvalidHandle;
            u32 Done = 0;
            u32 Ticks = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
        }

        static void Done(void*) { ++g->Done; }
        static void Tick(void*) { ++g->Ticks; }

        static void Number(const SChar* id, u32 value)
        {
            SChar text[16];
            SStr_Format(text, S("%u"), value);
            UI::Text(id, SString_FromCStr(UI::GetArena(), text));
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Gap(UI::Sp(8)));
            if (UI::Button::Build(S("delay"), SString_Literal(frame, S("In 5 s"))).Activated()) g->Delayed = Tasks::SubmitDelayed(nullptr, Done, nullptr, 5000);
            if (UI::Button::Build(S("cancel_delay"), SString_Literal(frame, S("Cancel"))).Activated()) Tasks::Cancel(g->Delayed);
            if (UI::Button::Build(S("periodic"), SString_Literal(frame, S("Every 1 s"))).Activated()) g->Periodic = Tasks::SubmitPeriodic(nullptr, Tick, nullptr, 1000);
            if (UI::Button::Build(S("stop_periodic"), SString_Literal(frame, S("Stop"))).Activated()) Tasks::Cancel(g->Periodic);
            Number(S("done"), g->Done);
            Number(S("ticks"), g->Ticks);
            SChar today[16];
            UI::Calendar::FormatDateIso(UI::Calendar::Today(), today, 16);
            UI::Text(S("today"), SString_FromCStr(frame, today));
            UI::EndContainer();
        }

        static Host::Config Config()
        {
            Host::Config config = {};
            config.AppName = S("LoopUIUiTests");
            config.Initialize = Initialize;
            config.Build = Build;
            return config;
        }
    };

    struct ListApp
    {
        static constexpr i64 c_rows = 100;
        static constexpr f32 c_rowHeight = 20.0f;

        struct State
        {
            UI::ListCore::State* List = nullptr;
            bool Shown = false;
            bool RevealEnd = false;
            f32 Scroll = 0.0f;
            f32 Max = 0.0f;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->List = UI::ListCore::MakeState();
        }

        static void Shutdown() { UI::ListCore::ReleaseState(g->List); }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            if (g->Shown)
            {
                UI::BeginContainer(S("frame"), UI::ElementOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(200)).Row());
                UI::ListCore::Begin(S("list"), g->List, { .ItemCount = c_rows, .RowHeight = c_rowHeight });
                for (i64 row = UI::ListCore::FirstVisibleRow(g->List); row < UI::ListCore::LastVisibleRow(g->List); ++row)
                {
                    UI::BeginContainer(UI::KeyedID(S("row"), (u64)row), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels((u16)c_rowHeight)));
                    UI::EndContainer();
                }
                UI::ListCore::End(g->List, S("list_scrollbar"));
                if (g->RevealEnd)
                {
                    const f32 max = UI::ListCore::MaxScroll(g->List, UI::FlexDirection::Column);
                    UI::ListCore::ScrollBy(g->List, UI::FlexDirection::Column, max - UI::ListCore::ScrollPixels(g->List, UI::FlexDirection::Column), false);
                    g->Scroll = UI::ListCore::ScrollPixels(g->List, UI::FlexDirection::Column);
                    g->Max = UI::ListCore::MaxScroll(g->List, UI::FlexDirection::Column);
                    g->RevealEnd = false;
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        static Host::Config Config()
        {
            Host::Config config = {};
            config.AppName = S("LoopUIUiTests");
            config.Initialize = Initialize;
            config.Build = Build;
            config.Shutdown = Shutdown;
            return config;
        }
    };

    struct FitListApp
    {
        struct State
        {
            UI::ListView::State* List = nullptr;
            i64 Count = 3;
            u16 ListMaxHeight = 0;
            i64 BuiltEnd = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->List = UI::ListView::MakeState();
        }
        static void Shutdown() { UI::ListView::ReleaseState(g->List); }
        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column());
            UI::BeginContainer(S("box"), UI::ElementOptions{}.Width(UI::SizePixels(300)).Height(UI::SizeFit()).MaxHeight(UI::SizePixels(400)).Column());
            UI::ListView::Options opts = UI::ListView::Options{}.Width(UI::SizeFill()).Height(UI::SizeFit());
            if (g->ListMaxHeight > 0) opts.MaxHeight(UI::SizePixels(g->ListMaxHeight));
            UI::ListView::Begin(S("fit_list"), g->List, { .Rows = { .Count = g->Count, .UniformRowHeight = 28.0f } }, opts);
            g->BuiltEnd = UI::ListView::LastVisibleRow(g->List);
            for (i64 r = UI::ListView::FirstVisibleRow(g->List); r < g->BuiltEnd; r++)
            {
                UI::ListView::BeginRow(g->List, r);
                UI::Text(S("lbl"), SString_Make(UI::GetArena(), 8, S("item"), 4));
                UI::ListView::EndRow(g->List);
            }
            UI::ListView::End(g->List);
            UI::EndContainer();
            UI::EndContainer();
        }
        static Host::Config Config()
        {
            Host::Config config = {};
            config.AppName = S("LoopUIUiTests");
            config.Initialize = Initialize;
            config.Build = Build;
            config.Shutdown = Shutdown;
            return config;
        }
    };

    struct HotkeyApp
    {
        static inline UI::TextInput::State* field = nullptr;
        static inline bool s_withLater = false;
        static inline bool s_disableFindFirst = false;
        static inline UI::Input::ActionHandle s_save = {}, s_find = {}, s_later = {};
        static inline u32 s_rawSaves = 0;
        static inline u32 s_saves = 0, s_finds = 0, s_laters = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            field = UI::TextInput::MakeState(64);
            s_rawSaves = s_saves = s_finds = s_laters = 0;
            s_save = UI::Input::RegisterAction(S("hk.save"), UI::Input::ActionOptions{}.Label(S("Save")).Default(Input::PrimaryChord(Input::Keys::Character(u'j'))));
            s_find = UI::Input::RegisterAction(S("hk.find"), UI::Input::ActionOptions{}.Label(S("Find")).Default(Input::PrimaryChord(Input::Keys::Character(u'k'))));
            s_later = s_withLater ? UI::Input::RegisterAction(S("hk.later"),
                                        UI::Input::ActionOptions{}.Label(S("Added later")).Default(Input::PrimaryChord(Input::Keys::Character(u'm'))))
                                  : UI::Input::ActionHandle{};
        }

        static void Count(const SChar* id, u32 value)
        {
            SChar text[16];
            SStr_Format(text, S("%u"), value);
            UI::Text(id, SString_FromCStr(UI::GetArena(), text));
        }

        static void Build()
        {
            for (UI::Event* event = nullptr; UI::NextEvent(&event);)
                if (event->Kind == Input::EventKind::Key && event->Action == s_save && event->Key == Input::Keys::Character(u'j')
                    && event->Modifiers == Input::GetPrimaryModifier() && event->KeyPhase == Input::KeyPhase::Press) ++s_rawSaves;
            if (UI::Input::Use(s_save)) ++s_saves;
            if (s_disableFindFirst) UI::Input::Use(s_find, false);
            if (UI::Input::Use(s_find)) ++s_finds;
            if (s_later && UI::Input::Use(s_later)) ++s_laters;
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            Count(S("saves"), s_saves);
            Count(S("finds"), s_finds);
            Count(S("laters"), s_laters);
            UI::TextInput::Build(S("capture_field"), field, UI::TextInput::Options{}.Width(UI::SizePixels(180)));
            UI::EndContainer();
        }

        static Host::Config Config()
        {
            Host::Config config = {};
            config.AppName = S("LoopUIUiTests");
            config.Initialize = Initialize;
            config.Shutdown = [] { UI::TextInput::ReleaseState(field); };
            config.Build = Build;
            return config;
        }
    };

    struct DropApp
    {
        struct State
        {
            UI::Modal::State* Dialog = nullptr;
            SChar Last[512] = {};
            u32 Drops = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->Dialog = UI::Modal::MakeState();
        }

        static void Shutdown() { UI::Modal::ReleaseState(g->Dialog); }

        static void Record(const SChar* where, const UI::ElementResult& result)
        {
            const Input::DropPayload* payload = UI::GetDropPayload(result.Box->ID);
            if (!result.Dropped() || !payload) return;
            ++g->Drops;
            if (payload->Has(Input::DropKind::Files)) SStr_Format(g->Last, S("%s files %u %s"), where, payload->FileCount, payload->Files[0]);
            else if (payload->Has(Input::DropKind::Urls)) SStr_Format(g->Last, S("%s url %s"), where, payload->Urls[0]);
            else if (payload->Has(Input::DropKind::Text)) SStr_Format(g->Last, S("%s text %s"), where, payload->Text);
            else SStr_Format(g->Last, S("%s kinds %u"), where, payload->Kinds);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            const UI::ElementOptions fill = UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill());
            UI::BeginContainer(S("root"), UI::ElementOptions(fill).Padding(UI::Padding(16)).Gap(8));
            {
                UI::BeginContainer(S("zone"), UI::ElementOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(200)).Padding(UI::Padding(16)).Gap(8).Droppable());
                {
                    UI::Button::Build(S("zone_button"), SString_Literal(frame, S("Inside")));
                    UI::BeginContainer(S("inner"), UI::ElementOptions{}.Width(UI::SizePixels(120)).Height(UI::SizePixels(60)).Droppable());
                    UI::Text(S("inner_label"), SString_Literal(frame, S("Inner")));
                    const UI::ElementResult inner = UI::EndContainer();
                    Record(S("inner"), inner);
                    if (inner.DropHovering()) UI::Text(S("hovering"), SString_Literal(frame, S("inner")));
                }
                const UI::ElementResult zone = UI::EndContainer();
                Record(S("zone"), zone);
                if (zone.DropHovering()) UI::Text(S("hovering"), SString_Literal(frame, S("zone")));
                UI::BeginContainer(S("files_only"),
                    UI::ElementOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(80)).Padding(UI::Padding(8)).Droppable(Input::DropKind::Files));
                {
                    UI::BeginContainer(S("urls_only"),
                        UI::ElementOptions{}.Width(UI::SizePixels(120)).Height(UI::SizePixels(48)).Droppable(Input::DropKind::Urls));
                    UI::Text(S("urls_label"), SString_Literal(frame, S("URLs")));
                    const UI::ElementResult urls = UI::EndContainer();
                    Record(S("urls_only"), urls);
                }
                const UI::ElementResult filesOnly = UI::EndContainer();
                Record(S("files_only"), filesOnly);

                const UI::DropState drop = UI::GetDropState();
                UI::BeginContainer(S("dynamic_text"),
                    UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(48)).Droppable(drop.Summary.Has(Input::DropKind::Text)));
                UI::Text(S("dynamic_label"), SString_Literal(frame, S("Dynamic text")));
                const UI::ElementResult dynamicText = UI::EndContainer();
                Record(S("dynamic_text"), dynamicText);
                if (dynamicText.DropHovering()) UI::Text(S("hovering"), SString_Literal(frame, S("dynamic_text")));

                if (UI::Button::Build(S("open_dialog"), SString_Literal(frame, S("Open dialog"))).Activated()) UI::Modal::Open(g->Dialog);
                UI::Text(S("plain"), SString_Literal(frame, S("Not a drop target")));
                UI::Text(S("last"), SString_FromCStr(frame, g->Last));
                SChar dragging[64] = {};
                if (drop.Active) SStr_Format(dragging, S("kinds %u files %u"), drop.Summary.Kinds, drop.Summary.FileCount);
                UI::Text(S("dragging"), SString_FromCStr(frame, dragging));
            }
            UI::EndContainer();
            if (UI::Modal::IsOpen(g->Dialog))
                UI::Modal::Build(S("dialog"), g->Dialog, UI::Modal::Options{}.Title(S("Dialog")).Message(S("Press escape to close.")));
        }

        static Host::Config Config()
        {
            Host::Config config = {};
            config.AppName = S("LoopUIUiTests");
            config.Initialize = Initialize;
            config.Build = Build;
            config.Shutdown = Shutdown;
            return config;
        }
    };

    struct Session
    {
        Host::Config App = {};
        Host::Offscreen::Instance* Host = nullptr;
        Automation::Engine* Engine = nullptr;
    };

    Session* OpenApp(const Host::Config& app, Size32 size = { 640, 480 }, bool reducedMotion = true,
        const SChar* dataDirectory = nullptr)
    {
        auto* session = new Session();
        session->App = app;
        Host::Offscreen::Desc desc = {};
        desc.App = &session->App;
        desc.AppDataDirectory = dataDirectory;
        desc.Size = size;
        desc.ReducedMotion = reducedMotion;
        session->Host = Host::Offscreen::Create(desc);
        session->Engine = Automation::Create({ session->Host });
        return session;
    }

    template <typename App>
    Session* OpenFor(Size32 size = { 640, 480 }, bool reducedMotion = true)
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        if constexpr (requires { App::Initialize; }) config.Initialize = App::Initialize;
        if constexpr (requires { App::Begin; }) config.Begin = App::Begin;
        config.Build = App::Build;
        if constexpr (requires { App::End; }) config.End = App::End;
        if constexpr (requires { App::Shutdown; }) config.Shutdown = App::Shutdown;
        return OpenApp(config, size, reducedMotion);
    }

    template <int Instance>
    Session* Open(Size32 size = { 640, 480 }, bool reducedMotion = true)
    {
        return OpenApp(TestApp<Instance>::Config(), size, reducedMotion);
    }

    void Close(Session* session)
    {
        Automation::Destroy(session->Engine);
        Host::Offscreen::Destroy(session->Host);
        delete session;
    }

    void ClickAndActions()
    {
        Session* app = Open<0>();
        DO(app->Engine, "click increment --wait");
        DO(app->Engine, "assert count.text == 1");
        DO(app->Engine, "key enter --wait");
        DO(app->Engine, "assert count.text == 2");
        DO(app->Engine, "key numpad-enter --wait");
        DO(app->Engine, "assert count.text == 3");
        DO(app->Engine, "key Primary+i --wait");
        DO(app->Engine, "assert count.text == 4");
        FAILS(app->Engine, "click missing_button", "missing_target");
        FAILS(app->Engine, "click --wait", "invalid_arguments");
        Close(app);
    }

    void TypingAndClipboard()
    {
        Session* app = Open<0>();
        DO(app->Engine, "type name \"Hello, World!\" --wait");
        DO(app->Engine, "assert name.value == \"Hello, World!\"");
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "key Primary+c --wait");
        DO(app->Engine, "click copy --wait");
        DO(app->Engine, "key Primary+v --wait");
        DO(app->Engine, "assert copy.value == \"Hello, World!\"");
        FAILS(app->Engine, "type increment text", "not_text_target");
        Close(app);
    }

    void SubmenuDismissesInPlace()
    {
        Session* app = Open<0>({ 640, 480 }, false);
        DO(app->Engine, "click open_menu --wait");
        DO(app->Engine, "click menu_more --wait");
        const Panel opened = SubmenuPanel(app->Engine);
        CHECK(opened.Open && opened.Opacity == 1.0);

        DO(app->Engine, "pointer move 620,20");
        DO(app->Engine, "pointer down 620,20");
        DO(app->Engine, "pointer up 620,20");
        for (u32 frame = 0; frame < 30; ++frame)
        {
            const Panel panel = SubmenuPanel(app->Engine);
            if (panel.Open && panel.Opacity > 0.0 && !CHECK(panel.X == opened.X && panel.Y == opened.Y)) break;
            DO(app->Engine, "wait --frames 1");
        }
        DO(app->Engine, "assert menu.open == false");
        Close(app);
    }

    void ReducedMotionSnaps()
    {
        Session* full = Open<0>({ 640, 480 }, false);
        Session* reduced = Open<1>();
        for (Session* app : { full, reduced })
        {
            DO(app->Engine, "click open_dialog --wait");
            DO(app->Engine, "key escape");
            DO(app->Engine, "wait --frames 2");
        }
        DO(full->Engine, "assert dialog");
        DO(reduced->Engine, "assert dialog missing");
        DO(full->Engine, "wait dialog missing");
        Close(reduced);
        Close(full);
    }

    void ModalReopensMidClose()
    {
        Session* app = Open<0>({ 640, 480 }, false);
        DO(app->Engine, "click open_dialog --wait");
        DO(app->Engine, "key escape");
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "key Primary+o --wait");
        DO(app->Engine, "assert dialog");
        DO(app->Engine, "key escape --wait");
        DO(app->Engine, "assert dialog missing");
        Close(app);
    }

    struct ReopenPopoverApp
    {
        static inline UI::Popover::State* Pop = nullptr;
        static void Initialize(SArena*, SArena*, const SChar*) { Pop = UI::Popover::MakeState(); }
        static void Shutdown() { UI::Popover::ReleaseState(Pop); }
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::Button::Result trigger = UI::Button::Build(S("trigger"), SString_Literal(frame, S("Open")));
            if (trigger.Activated()) UI::Popover::Toggle(Pop);
            UI::Popover::Begin(S("pop"), Pop, trigger);
            if (UI::Popover::AcceptsContent(Pop)) UI::Text(S("inside"), SString_Literal(frame, S("Inside")));
            UI::Popover::End(Pop);
        }
    };

    void FlyoutReopensMidClose()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = ReopenPopoverApp::Initialize;
        config.Build = ReopenPopoverApp::Build;
        config.Shutdown = ReopenPopoverApp::Shutdown;
        Session* app = OpenApp(config, { 640, 480 }, false);
        Automation::Engine* engine = app->Engine;
        DO(engine, "click trigger --wait");
        DO(engine, "assert inside");
        DO(engine, "key escape");
        DO(engine, "wait --frames 2");
        UI::Popover::Toggle(ReopenPopoverApp::Pop);
        DO(engine, "wait --frames 90");
        DO(engine, "assert inside");
        DO(engine, "assert pop.open == true");
        DO(engine, "assert inside.style.opacity == 1");
        Close(app);
    }

    void FlyoutAnchorFlipsWhenCramped()
    {
        UI::Overlay::FlyoutParams params = {};
        params.Gap = 4;
        params.ViewportInset = 8;
        const Size32 window = { 800, 600 };
        const Size32 measured = { 150, 200 };

        params.Anchor = UI::Overlay::Anchor::Top;
        params.AnchorRect = { 100, 20, 200, 50 };
        UI::Overlay::Placement placement = UI::Overlay::ResolvePlacement(params, measured, window);
        CHECK(placement.PanelOffset.Top == 54);
        CHECK(placement.PanelOffset.Bottom == UI::InsetAuto);
        CHECK(placement.MaxHeight >= 200);

        params.Anchor = UI::Overlay::Anchor::Bottom;
        params.AnchorRect = { 100, 540, 200, 570 };
        placement = UI::Overlay::ResolvePlacement(params, measured, window);
        CHECK(placement.PanelOffset.Bottom == 64);
        CHECK(placement.PanelOffset.Top == UI::InsetAuto);
        CHECK(placement.MaxHeight >= 200);

        params.Anchor = UI::Overlay::Anchor::Top;
        params.AnchorRect = { 100, 300, 200, 330 };
        placement = UI::Overlay::ResolvePlacement(params, measured, window);
        CHECK(placement.PanelOffset.Bottom == 304);

        params.Height = 500;
        placement = UI::Overlay::ResolvePlacement(params, measured, window);
        CHECK(placement.PanelOffset.Top == 8);
        CHECK(placement.MaxHeight == 288);
    }

    // A fresh data directory under the system's temporary directory, for a test that persists
    // settings. The test removes it, with everything in it, with Harness::Platform::RemoveTree.
    bool MakeDataDirectory(const SChar* name, SChar* directory, SChar* config)
    {
        SChar temp[FileSystem::MaxPathLength], unique[96];
        SStr_Format(unique, S("loopui-ui-tests-%s-%llu"), name, (unsigned long long)Harness::Platform::CurrentProcessID());
        const bool made = Harness::Platform::TempDirectory(temp, FileSystem::MaxPathLength)
            && FileSystem::JoinPath(temp, unique, directory, FileSystem::MaxPathLength)
            && (!FileSystem::Exists(directory) || Harness::Platform::RemoveTree(directory)) && FileSystem::MakeDirectory(directory)
            && FileSystem::JoinPath(directory, S("config.json"), config, FileSystem::MaxPathLength);
        CHECK(made);
        return made;
    }

    void CustomAccent()
    {
        SChar directory[FileSystem::MaxPathLength] = {}, config[FileSystem::MaxPathLength] = {};
        if (!MakeDataDirectory(S("accent"), directory, config)) return;

        const Color custom = Color(0x3366cc);
        Session* app = OpenApp(TestApp<0>::Config(), { 640, 480 }, true, directory);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Settings::GetAccent() == UI::Theme::DefaultAccent);
        CHECK(!UI::Settings::GetCustomAccent());
        const Color pale = Color(0xf0e68c);
        UI::Settings::SetThemeMode(UI::Settings::ThemeMode::Light);
        UI::Settings::SetCustomAccent(pale);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::AccentForeground) == pale.Darken(0.125f));
        const Color paleRing = UI::Theme::GetColor(UI::Theme::ColorToken::FocusRing);
        CHECK(paleRing != pale && paleRing.Luminance() < pale.Luminance());

        UI::Settings::SetCustomAccent(custom);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Settings::GetCustomAccent() && *UI::Settings::GetCustomAccent() == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::FocusRing) == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::AccentForeground) == Color(0xffffff));
        Close(app);

        app = OpenApp(TestApp<0>::Config(), { 640, 480 }, true, directory);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Settings::GetCustomAccent() && *UI::Settings::GetCustomAccent() == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == custom);
        UI::Settings::SetAccent(UI::Theme::Accent::Blue);
        DO(app->Engine, "wait --frames 1");
        CHECK(!UI::Settings::GetCustomAccent());
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == UI::Theme::GetAccentSwatch(UI::Theme::Accent::Blue).Fill);
        Close(app);
        Harness::Platform::RemoveTree(directory);
    }

    void AccentedOverride()
    {
        static const UI::Theme::Definition dark = [] {
            UI::Theme::Definition theme = UI::Theme::GetBuiltInDark();
            theme.Colors[(u8)UI::Theme::ColorToken::Background] = Color(0x102030);
            theme.FrostMaterial.BlurSigma = 41.0f;
            theme.FollowsAccent = true;
            return theme;
        }();
        static const UI::Theme::Definition brand = [] {
            UI::Theme::Definition theme = UI::Theme::GetBuiltInDark();
            SStr_Copy(theme.Name, S("Brand"));
            theme.Colors[(u8)UI::Theme::ColorToken::Accent] = Color(0xe94560);
            return theme;
        }();
        static const UI::Theme::App additional[] = { { S("Brand"), &brand } };
        Host::Config config = TestApp<0>::Config();
        config.Themes.DarkOverride = &dark;
        config.Themes.AdditionalThemes = additional;
        config.Themes.AdditionalThemeCount = 1;
        Session* app = OpenApp(config);
        UI::Settings::SetThemeMode(UI::Settings::ThemeMode::Dark);
        UI::Settings::SetAccent(UI::Theme::Accent::Blue);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Settings::IsAccentApplied());
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == UI::Theme::GetAccentSwatch(UI::Theme::Accent::Blue).Fill);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::FocusRing) == UI::Theme::GetAccentSwatch(UI::Theme::Accent::Blue).Fill);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::BorderFocus) == UI::Theme::GetColor(UI::Theme::ColorToken::FocusRing));
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Background) == Color(0x102030));
        CHECK(UI::Theme::Shadow(UI::Theme::Elevation::Control).IsVisible());
        CHECK(UI::Theme::Shadow(UI::Theme::Elevation::Floating).Key.ShadowColor.A > 0
            && UI::Theme::Shadow(UI::Theme::Elevation::Floating).Ambient.ShadowColor.A > 0);
        CHECK(UI::Theme::FrostMaterial().BlurSigma == 41.0f);

        CHECK(UI::Settings::SetThemeId(S("Brand")));
        DO(app->Engine, "wait --frames 1");
        CHECK(!UI::Settings::IsAccentApplied());
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == Color(0xe94560));
        Close(app);
    }

    void InvalidAppThemes()
    {
        static const UI::Theme::Definition unnamed = {};
        static const UI::Theme::Definition noFont = [] {
            UI::Theme::Definition theme = UI::Theme::GetBuiltInLight();
            SStr_Copy(theme.Name, S("No font"));
            theme.FontSize = 0;
            return theme;
        }();
        static const UI::Theme::Definition opaqueHover = [] {
            UI::Theme::Definition theme = UI::Theme::GetBuiltInDark();
            SStr_Copy(theme.Name, S("Opaque hover"));
            theme.Colors[(u8)UI::Theme::ColorToken::Hover] = Color(0x2a2d2e);
            return theme;
        }();
        static const UI::Theme::Definition opaquePressed = [] {
            UI::Theme::Definition theme = UI::Theme::GetBuiltInDark();
            SStr_Copy(theme.Name, S("Opaque pressed"));
            theme.Colors[(u8)UI::Theme::ColorToken::Pressed] = Color(0x3a3d3e);
            return theme;
        }();
        static const UI::Theme::Definition opaqueSelection = [] {
            UI::Theme::Definition theme = UI::Theme::GetBuiltInDark();
            SStr_Copy(theme.Name, S("Opaque selection"));
            theme.Colors[(u8)UI::Theme::ColorToken::Selection] = Color(0x264f78);
            return theme;
        }();
        static const UI::Theme::App additional[] = {
            { S("Unnamed"), &unnamed },
            { S("NoFont"), &noFont },
            { S("OpaqueHover"), &opaqueHover },
            { S("OpaquePressed"), &opaquePressed },
            { S("OpaqueSelection"), &opaqueSelection },
        };
        Host::Config config = TestApp<0>::Config();
        config.Themes.LightOverride = &noFont;
        config.Themes.AdditionalThemes = additional;
        config.Themes.AdditionalThemeCount = 5;
        Session* app = OpenApp(config);
        CHECK(UI::Settings::GetThemeOptionCount() == 4);
        CHECK(!UI::Theme::FindRegistered(S("Unnamed")) && !UI::Theme::FindRegistered(S("NoFont")));
        CHECK(!UI::Theme::FindRegistered(S("OpaqueHover")) && !UI::Theme::FindRegistered(S("OpaquePressed")));
        CHECK(UI::Theme::FindRegistered(S("OpaqueSelection")) != nullptr);
        CHECK(UI::Theme::FindRegistered(S("Light"))->FontSize == UI::Theme::GetBuiltInLight().FontSize);
        Close(app);
    }

    void TypographyOverride()
    {
        SChar directory[FileSystem::MaxPathLength] = {}, config[FileSystem::MaxPathLength] = {};
        if (!MakeDataDirectory(S("typography"), directory, config)) return;

        Session* app = OpenApp(TestApp<0>::Config(), { 640, 480 }, true, directory);
        DO(app->Engine, "wait --frames 1");
        const Font::Family family = Font::FamilyOf(S(
            "MissingFamilyNameOne, MissingFamilyNameTwo, MissingFamilyNameThree, MissingFamilyNameFour, "
            "MissingFamilyNameFive, MissingFamilyNameSix, Georgia, serif"));
        CHECK(UI::Settings::SetTypography(family, 18));
        CHECK(!UI::Settings::SetTypography({}, 200));
        UI::Settings::SetThemeMode(UI::Settings::ThemeMode::Light);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Theme::FontSize() == 18);
        CHECK(UI::Theme::FontFamily() == family);
        Close(app);

        app = OpenApp(TestApp<0>::Config(), { 640, 480 }, true, directory);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Settings::GetFontSizeOverride() == 18);
        CHECK(UI::Settings::GetFontFamilyOverride() == family);
        CHECK(UI::Theme::FontFamily() == family);
        CHECK(UI::Theme::FontSize() == 18);
        CHECK(UI::Settings::SetTypography({}, 0));
        CHECK(!UI::Settings::GetFontFamilyOverride());
        CHECK(UI::Theme::FontSize() == UI::Theme::GetBuiltInLight().FontSize);
        CHECK(UI::Theme::FontFamily() == UI::Theme::GetBuiltInLight().FontFamily);
        Close(app);
        Harness::Platform::RemoveTree(directory);
    }

    Input::KeyChord Primary(SChar c) { return Input::PrimaryChord(Input::Keys::Character(c)); }

    bool BoundTo(UI::Input::ActionHandle action, Input::KeyChord chord)
    {
        const UI::Input::BindingView bindings = UI::Input::GetBindings(action);
        return bindings.Count == 1 && bindings.Items[0].Chord == chord;
    }

    void HotkeyRebinding()
    {
        Session* app = OpenApp(HotkeyApp::Config());
        DO(app->Engine, "key Primary+j --wait");
        DO(app->Engine, "assert saves.text == 1");

        CHECK(UI::Input::SetBinding(HotkeyApp::s_save, Primary(u'l')).Applied());
        DO(app->Engine, "key Primary+j --wait");
        DO(app->Engine, "key Primary+l --wait");
        DO(app->Engine, "assert saves.text == 2");

        const UI::Input::BindingChangeResult taken = UI::Input::SetBinding(HotkeyApp::s_save, Primary(u'k'));
        CHECK(taken.Status == UI::Input::BindingChangeStatus::Conflict && taken.Conflict.ExistingHandle == HotkeyApp::s_find);
        CHECK(SStr_Compare(taken.Conflict.ExistingActionId, S("hk.find")) == 0 && BoundTo(HotkeyApp::s_save, Primary(u'l')));
        const UI::Input::BindingChangeResult builtin = UI::Input::SetBinding(HotkeyApp::s_save, Primary(u'c'));
        CHECK(builtin.Status == UI::Input::BindingChangeStatus::Conflict && SStr_Compare(builtin.Conflict.ExistingActionId, S("edit.copy")) == 0);

        const Input::KeyChord twice[] = { Primary(u'l'), Primary(u'l') };
        CHECK(UI::Input::SetBindings(HotkeyApp::s_save, twice).Status == UI::Input::BindingChangeStatus::DuplicateBinding);
        CHECK(UI::Input::SetBinding(HotkeyApp::s_save, Primary(u'L')).Status == UI::Input::BindingChangeStatus::InvalidBinding);
        CHECK(UI::Input::SetBinding(HotkeyApp::s_save, { Input::Key::FromCode(Input::KeyCode::ShiftLeft), 0 }).Status
              == UI::Input::BindingChangeStatus::InvalidBinding);
        CHECK(UI::Input::SetBinding(UI::Input::Builtins::Copy, Primary(u'l')).Status == UI::Input::BindingChangeStatus::Locked);
        CHECK(!UI::Input::BeginCapture(UI::Input::Builtins::Copy));
        CHECK(UI::Input::SetBinding(UI::Input::Builtins::CloseTab, Primary(u'q')).Applied());
        CHECK(BoundTo(UI::Input::Builtins::CloseTab, Primary(u'q')));
        CHECK(UI::Input::ResetBindings(UI::Input::Builtins::CloseTab).Applied() && BoundTo(UI::Input::Builtins::CloseTab, Primary(u'w')));

        CHECK(UI::Input::ClearBindings(HotkeyApp::s_save).Applied() && UI::Input::GetBindings(HotkeyApp::s_save).Count == 0);
        DO(app->Engine, "key Primary+l --wait");
        DO(app->Engine, "assert saves.text == 2");
        CHECK(UI::Input::ResetBindings(HotkeyApp::s_save).Applied() && BoundTo(HotkeyApp::s_save, Primary(u'j')));

        CHECK(UI::Input::SetBinding(HotkeyApp::s_find, Primary(u'm')).Applied());
        UI::Input::ResetAllBindings();
        CHECK(BoundTo(HotkeyApp::s_find, Primary(u'k')));
        Close(app);
    }

    void HotkeyCapture()
    {
        Session* app = OpenApp(HotkeyApp::Config());
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Input::BeginCapture(HotkeyApp::s_save));
        DO(app->Engine, "key Primary+l --wait");
        UI::Input::CaptureResult result = UI::Input::GetCaptureResult();
        CHECK(result.State == UI::Input::CaptureState::Applied && result.Chord == Primary(u'l') && BoundTo(HotkeyApp::s_save, Primary(u'l')));
        DO(app->Engine, "assert saves.text == 0");

        CHECK(UI::Input::BeginCapture(HotkeyApp::s_save));
        DO(app->Engine, "key escape --wait");
        CHECK(UI::Input::GetCaptureResult().State == UI::Input::CaptureState::Cancelled && BoundTo(HotkeyApp::s_save, Primary(u'l')));

        CHECK(UI::Input::BeginCapture(HotkeyApp::s_save));
        DO(app->Engine, "key Primary+k --wait");
        result = UI::Input::GetCaptureResult();
        CHECK(result.State == UI::Input::CaptureState::Rejected && result.Change.Status == UI::Input::BindingChangeStatus::Conflict);
        CHECK(BoundTo(HotkeyApp::s_save, Primary(u'l')));

        CHECK(UI::Input::BeginCapture(HotkeyApp::s_save));
        UI::Input::CancelCapture();
        CHECK(UI::Input::GetCaptureResult().State == UI::Input::CaptureState::Cancelled);

        CHECK(UI::Input::BeginCapture(HotkeyApp::s_save, 1));
        DO(app->Engine, "key Primary+m --wait");
        UI::Input::BindingView bindings = UI::Input::GetBindings(HotkeyApp::s_save);
        CHECK(bindings.Count == 2 && bindings.Items[0].Chord == Primary(u'l') && bindings.Items[1].Chord == Primary(u'm'));
        CHECK(UI::Input::BeginCapture(HotkeyApp::s_save, 0));
        DO(app->Engine, "key Primary+u --wait");
        bindings = UI::Input::GetBindings(HotkeyApp::s_save);
        CHECK(bindings.Count == 2 && bindings.Items[0].Chord == Primary(u'u') && bindings.Items[1].Chord == Primary(u'm'));
        CHECK(!UI::Input::BeginCapture(HotkeyApp::s_save, 3));

        DO(app->Engine, "type capture_field a");
        EventQueue::Queue* queue = Host::Offscreen::GetEvents(app->Host);
        CHECK(UI::Input::BeginCapture(HotkeyApp::s_save));
        EventQueue::PostKey(queue, Input::Keys::Escape, Input::KeyPhase::Press, 0);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Input::GetCaptureResult().State == UI::Input::CaptureState::Cancelled);
        EventQueue::PostKey(queue, Input::Keys::Escape, Input::KeyPhase::Repeat, 0);
        EventQueue::PostKey(queue, Input::Keys::Escape, Input::KeyPhase::Release, 0);
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert capture_field.state.keyboardFocus == active");

        CHECK(UI::Input::BeginCapture(HotkeyApp::s_save));
        const Input::Key key = Input::Keys::Character(u'x');
        EventQueue::PostKey(queue, key, Input::KeyPhase::Press, 0);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Input::GetCaptureResult().State == UI::Input::CaptureState::Applied);
        EventQueue::PostText(queue, u'x');
        EventQueue::PostKey(queue, key, Input::KeyPhase::Repeat, 0);
        EventQueue::PostText(queue, u'x');
        EventQueue::PostKey(queue, key, Input::KeyPhase::Release, 0);
        EventQueue::PostText(queue, u'b');
        DO(app->Engine, "wait");
        DO(app->Engine, "assert capture_field.value == ab");
        EventQueue::PostText(queue, u'c');
        EventQueue::PostKey(queue, Input::Keys::Character(u't'), Input::KeyPhase::Press, Input::GetPrimaryModifier());
        EventQueue::PostText(queue, u'd');
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert capture_field.value == abcd");
        Close(app);
    }

    void HotkeyDispatch()
    {
        Session* app = OpenApp(HotkeyApp::Config());
        DO(app->Engine, "wait --frames 1");
        EventQueue::Queue* queue = Host::Offscreen::GetEvents(app->Host);
        const u16 primary = Input::GetPrimaryModifier();
        for (u32 i = 0; i < 3; i++)
        {
            EventQueue::PostKey(queue, Input::Keys::Character(u'j'), Input::KeyPhase::Press, primary);
            EventQueue::PostKey(queue, Input::Keys::Character(u'j'), Input::KeyPhase::Release, primary);
        }
        DO(app->Engine, "wait --frames 1");
        CHECK(HotkeyApp::s_rawSaves == 3);
        DO(app->Engine, "wait --frames 5");
        DO(app->Engine, "assert saves.text == 3");

        HotkeyApp::s_disableFindFirst = true;
        DO(app->Engine, "key Primary+k --wait");
        DO(app->Engine, "assert finds.text == 1");
        HotkeyApp::s_disableFindFirst = false;

        for (u32 i = 0; i < 2; i++)
        {
            EventQueue::PostKey(queue, Input::Keys::Character(u'j'), Input::KeyPhase::Press, primary);
            EventQueue::PostKey(queue, Input::Keys::Character(u'j'), Input::KeyPhase::Release, primary);
        }
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert saves.text == 4");
        CHECK(UI::Input::BeginCapture(HotkeyApp::s_find));
        DO(app->Engine, "wait");
        CHECK(UI::Input::GetCaptureResult().State == UI::Input::CaptureState::Rejected);
        DO(app->Engine, "assert saves.text == 4");
        Close(app);
    }

    Json::Value ReadConfigJson(SArena* arena, const SChar* path)
    {
        byte* bytes = nullptr;
        u64 size = 0;
        if (!FileSystem::ReadEntireFile(path, arena, &bytes, &size, 1 << 20)) return {};
        SChar* text = SArena_PushArrayRaw<SChar>(arena, size + 1);
        const u32 units = SStr_FromUtf8((const char*)bytes, (u32)size, text, (u32)size);
        return Json::Parse(arena, text, units);
    }

    void HotkeyPersistence()
    {
        SChar directory[FileSystem::MaxPathLength] = {}, config[FileSystem::MaxPathLength] = {};
        if (!MakeDataDirectory(S("hotkey"), directory, config)) return;
        HotkeyApp::s_withLater = false;

        Session* app = OpenApp(HotkeyApp::Config(), { 640, 480 }, true, directory);
        CHECK(UI::Input::SetBinding(HotkeyApp::s_save, Primary(u'l')).Applied());
        CHECK(UI::Input::ClearBindings(HotkeyApp::s_find).Applied());
        Close(app);

        app = OpenApp(HotkeyApp::Config(), { 640, 480 }, true, directory);
        CHECK(BoundTo(HotkeyApp::s_save, Primary(u'l')) && UI::Input::GetBindings(HotkeyApp::s_find).Count == 0);
        DO(app->Engine, "key Primary+l --wait");
        DO(app->Engine, "assert saves.text == 1");
        CHECK(UI::Input::SetBinding(HotkeyApp::s_save, Primary(u'm')).Applied());
        Close(app);

        // An update adds an action whose default the user has already given to another one.
        HotkeyApp::s_withLater = true;
        app = OpenApp(HotkeyApp::Config(), { 640, 480 }, true, directory);
        CHECK(BoundTo(HotkeyApp::s_save, Primary(u'm')) && UI::Input::GetBindings(HotkeyApp::s_later).Count == 0);
        CHECK(UI::Input::SetBinding(HotkeyApp::s_save, Primary(u'l')).Applied());
        Close(app);

        app = OpenApp(HotkeyApp::Config(), { 640, 480 }, true, directory);
        CHECK(BoundTo(HotkeyApp::s_later, Primary(u'm')));
        Close(app);
        HotkeyApp::s_withLater = false;

        const char* uppercase = "{\"hotkeys\":{\"hk.save\":[{\"character\":\"L\",\"modifiers\":[\"primary\"]}]}}";
        FileSystem::WriteEntireFileAtomic(config, uppercase, strlen(uppercase));
        app = OpenApp(HotkeyApp::Config(), { 640, 480 }, true, directory);
        CHECK(BoundTo(HotkeyApp::s_save, Primary(u'j')));
        Close(app);

        const char* stale = "{\"hotkeys\":{\"hk.gone\":[{\"character\":\"g\",\"modifiers\":[\"primary\"]}]}}";
        FileSystem::WriteEntireFileAtomic(config, stale, strlen(stale));
        app = OpenApp(HotkeyApp::Config(), { 640, 480 }, true, directory);
        CHECK(UI::Input::SetBinding(HotkeyApp::s_save, Primary(u'l')).Applied());
        Close(app);
        {
            const SArenaTemp arena = SArena_BeginScratch();
            const Json::Value root = ReadConfigJson(arena.Arena, config);
            const Json::Value* hotkeys = Json::Get(&root, S("hotkeys"));
            CHECK(Json::IsArray(Json::Get(hotkeys, S("hk.save"))) && !Json::Get(hotkeys, S("hk.gone")));
            SArena_EndScratch(arena);
        }
        Harness::Platform::RemoveTree(directory);
    }

    struct ReclaimedTabsApp
    {
        static inline bool s_reclaim = false;
        static inline UI::Input::ActionHandle s_close = {}, s_symbol = {}, s_group1 = {};
        static inline u32 s_closes = 0, s_symbols = 0, s_groups = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            s_closes = s_symbols = s_groups = 0;
            s_close = s_symbol = s_group1 = {};
            if (!s_reclaim) return;
            UI::Input::ClearDefaultBindings(UI::Input::Builtins::TabActions);
            s_close = UI::Input::RegisterAction(S("ide.close"), UI::Input::ActionOptions{}.Label(S("Close editor")).Default(Primary(u'w')));
            s_symbol = UI::Input::RegisterAction(S("ide.symbol"), UI::Input::ActionOptions{}.Label(S("Go to symbol")).Default(Primary(u't')));
            s_group1 = UI::Input::RegisterAction(S("ide.group1"), UI::Input::ActionOptions{}.Label(S("Focus group 1")).Default(Primary(u'1')));
        }

        static void Build()
        {
            if (s_reclaim)
            {
                if (UI::Input::Use(s_close)) ++s_closes;
                if (UI::Input::Use(s_symbol)) ++s_symbols;
                if (UI::Input::Use(s_group1)) ++s_groups;
            }
            else if (UI::Input::Use(UI::Input::Builtins::CloseTab)) ++s_closes;
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            HotkeyApp::Count(S("closes"), s_closes);
            HotkeyApp::Count(S("symbols"), s_symbols);
            HotkeyApp::Count(S("groups"), s_groups);
            UI::EndContainer();
        }
    };

    void HotkeyBuiltinDefaults()
    {
        Host::Config appConfig = {};
        appConfig.AppName = S("LoopUIUiTests");
        appConfig.Initialize = ReclaimedTabsApp::Initialize;
        appConfig.Build = ReclaimedTabsApp::Build;

        ReclaimedTabsApp::s_reclaim = false;
        Session* app = OpenApp(appConfig);
        DO(app->Engine, "key Primary+w --wait");
        DO(app->Engine, "assert closes.text == 1");
        Close(app);

        SChar directory[FileSystem::MaxPathLength] = {}, config[FileSystem::MaxPathLength] = {};
        if (!MakeDataDirectory(S("reclaimed-tabs"), directory, config)) return;

        ReclaimedTabsApp::s_reclaim = true;
        app = OpenApp(appConfig, { 640, 480 }, true, directory);
        CHECK(UI::Input::GetDefaultBindings(UI::Input::Builtins::CloseTab).Count == 0);
        CHECK(UI::Input::GetBindings(UI::Input::Builtins::CloseTab).Count == 0);
        CHECK(UI::Input::GetDefaultBindings(UI::Input::Builtins::NewTab).Count == 0);
        CHECK(UI::Input::GetDefaultBindings(UI::Input::Builtins::SelectTab[0]).Count == 0);

        DO(app->Engine, "key Primary+w --wait");
        DO(app->Engine, "key Primary+t --wait");
        DO(app->Engine, "key Primary+1 --wait");
        DO(app->Engine, "assert closes.text == 1");
        DO(app->Engine, "assert symbols.text == 1");
        DO(app->Engine, "assert groups.text == 1");

        CHECK(UI::Input::SetBinding(ReclaimedTabsApp::s_close, Primary(u'q')).Applied());
        UI::Input::ResetAllBindings();
        CHECK(BoundTo(ReclaimedTabsApp::s_close, Primary(u'w')));
        CHECK(UI::Input::GetBindings(UI::Input::Builtins::CloseTab).Count == 0);
        Close(app);

        {
            const SArenaTemp arena = SArena_BeginScratch();
            const Json::Value root = ReadConfigJson(arena.Arena, config);
            const Json::Value* hotkeys = Json::Get(&root, S("hotkeys"));
            CHECK(!hotkeys || !Json::Get(hotkeys, S("tabs.close")));
            SArena_EndScratch(arena);
        }
        Harness::Platform::RemoveTree(directory);
        ReclaimedTabsApp::s_reclaim = false;
    }

    void KeyBursts()
    {
        Session* app = Open<0>();
        DO(app->Engine, "type name abc");
        DO(app->Engine, "wait --frames 1");
        EventQueue::Queue* queue = Host::Offscreen::GetEvents(app->Host);
        for (u32 i = 0; i < 3; i++) EventQueue::PostKey(queue, Input::Keys::ArrowLeft, Input::KeyPhase::Press, 0);
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert name.caret == 0");

        DO(app->Engine, "key end --wait");
        EventQueue::PostText(queue, u'x');
        EventQueue::PostKey(queue, Input::Keys::Backspace, Input::KeyPhase::Press, 0);
        EventQueue::PostText(queue, u'y');
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert name.value == abcy");

        for (u32 i = 0; i < 2; i++) EventQueue::PostKey(queue, Input::Keys::Backspace, Input::KeyPhase::Press, 0);
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert name.value == ab");
        DO(app->Engine, "assert name.state.keyboardFocus == active");

        EventQueue::PostKey(queue, Input::Keys::Backspace, Input::KeyPhase::Press, 0);
        EventQueue::PostKey(queue, Input::Keys::Backspace, Input::KeyPhase::Press, 0);
        for (u32 i = 0; i < 300; ++i) EventQueue::PostKey(queue, Input::Keys::Character(u'z'), Input::KeyPhase::Press, 0);
        EventQueue::PostText(queue, u'q');
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert name.value == q");
        EventQueue::PostText(queue, 0x1f600);
        EventQueue::PostKey(queue, Input::Keys::ArrowLeft, Input::KeyPhase::Press, 0);
        EventQueue::PostText(queue, u'x');
        EventQueue::PostKey(queue, Input::Keys::Delete, Input::KeyPhase::Press, 0);
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert name.value == qx");
        DO(app->Engine, "key backspace --wait");
        CHECK(Input::IsTextKey(Input::Keys::Space, Input::Modifier::Shift));
        CHECK(!Input::IsTextKey(Input::Keys::Space, Input::Modifier::Control));
        CHECK(!Input::IsTextKey(Input::Key::FromCode(Input::KeyCode::NumpadEnter), 0));
        DO(app->Engine, "key numpad-7 --wait");
        DO(app->Engine, "key numpad-equals --wait");
        DO(app->Engine, "assert name.value == q7=");

        DO(app->Engine, "wait --frames 130");
        EventQueue::PostText(queue, u'h');
        EventQueue::PostKey(queue, Input::Keys::Space, Input::KeyPhase::Press, 0);
        EventQueue::PostText(queue, u' ');
        EventQueue::PostText(queue, u'i');
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert name.value == \"q7=h i\"");
        DO(app->Engine, "key --action edit.undo --wait");
        DO(app->Engine, "assert name.value == q7=");

        EventQueue::PostText(queue, u'a');
        EventQueue::PostText(queue, u'b');
        EventQueue::PostKey(queue, Input::Keys::Tab, Input::KeyPhase::Press, 0);
        EventQueue::PostText(queue, u'c');
        DO(app->Engine, "wait");
        DO(app->Engine, "assert name.value == q7=ab");
        DO(app->Engine, "assert copy.value == c");
        Close(app);
    }

    void SpaceBurstStorage()
    {
        Session* app = Open<0>();
        DO(app->Engine, "type name a");
        auto* queue = Host::Offscreen::GetEvents(app->Host);
        auto burst = [&](u32 count)
        {
            for (u32 i = 0; i < count; ++i)
            {
                EventQueue::PostKey(queue, Input::Keys::Space, Input::KeyPhase::Press, 0);
                EventQueue::PostText(queue, u' ');
            }
            DO(app->Engine, "wait --frames 1");
            return UI::GetArena()->Used;
        };
        const size_t small = burst(1024);
        const size_t large = burst(2048);
        CHECK(large < 3 * small);
        Close(app);
    }

    struct ComposedContentApp
    {
        static inline bool Checked, On, Removed, Dismissed, Browse, Selected, Linked, EmptyAction;

        static void Build()
        {
            using namespace UI;
            const SString label = SString_Literal(GetArena(), S("Custom"));
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Gap(4));
            Checkbox::Begin(S("check"), Checked, Checkbox::Options{}.LabelSide(Checkbox::LabelSide::Left));
            Icon(S("check_icon"), IconId::Home);
            Text(S("check_label"), label);
            if (Checkbox::End().Toggled) Checked = !Checked;
            Toggle::Begin(S("switch"), On);
            Text(S("switch_label"), label);
            if (Toggle::End().Toggled) On = !On;

            Chip::Begin(S("chip"), Chip::Options{}.Selectable(Selected).Removable());
            Badge::Begin(S("nested"));
            Text(S("chip_text"), label);
            Badge::End();
            const auto chip = Chip::End();
            Selected = chip.Selected;
            Removed |= chip.Removed;

            Link::Begin(S("link"));
            Text(S("link_text"), label);
            const auto link = Link::End();
            Linked |= link.Activated();
            Tooltip::Begin(S("tip"), link, Tooltip::Options{}.Delay(0));
            if (Tooltip::AcceptsContent()) Text(S("tip_text"), label);
            Tooltip::End();

            Alert::Begin(S("notice"), Alert::Options{}.Dismissible().Banner());
            Alert::BeginBody();
            Text(S("notice_text"), label);
            Alert::EndBody();
            Button::Build(S("action"), label);
            Dismissed |= Alert::End().Dismissed;

            FileDropZone::Begin(S("zone"), FileDropZone::Options{}.BrowseLabel(label).AcceptExtensions(SString_Literal(GetArena(), S("png"))));
            Text(S("drop_text"), label);
            const auto zone = FileDropZone::End();
            Browse |= zone.BrowseClicked;
            if (zone.Payload) CHECK(zone.FileCount == 1 && zone.RejectedCount == 1);

            const Opt<Color> outside = GetInheritedStyle().Text.FontColor;
            Button::Begin(S("primary"), Button::Options{}.Primary());
            CHECK(GetInheritedStyle().Text.FontColor.Set);
            Text(S("primary_text"), label);
            Button::End();
            CHECK(GetInheritedStyle().Text.FontColor.Set == outside.Set);

            StatusBar::Begin(S("status"));
            StatusBar::BeginItem(S("status_item"));
            Icon(S("status_icon"), IconId::Home);
            StatusBar::EndItem();
            StatusBar::End();
            EmptyState::Begin(S("empty"), EmptyState::Options{}.ActionLabel(label));
            Badge::Begin(S("dot"), Badge::Options{}.Dot());
            CHECK(!Badge::AcceptsContent());
            Badge::End();
            EmptyAction |= EmptyState::End().ActionActivated;
            EndContainer();
        }
    };

    void ComposedContent()
    {
        using App = ComposedContentApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        DO(app->Engine, "assert tip.open == false");
        DO(app->Engine, "click check_label --wait");
        CHECK(App::Checked);
        DO(app->Engine, "click switch_label --wait");
        CHECK(App::On);
        DO(app->Engine, "click chip_text --wait");
        CHECK(App::Selected);
        DO(app->Engine, "click __remove --in chip --wait");
        CHECK(App::Removed);
        DO(app->Engine, "hover link --wait");
        DO(app->Engine, "assert link_text.data.style contains underline");
        DO(app->Engine, "assert tip_text");
        DO(app->Engine, "click link_text --wait");
        CHECK(App::Linked);
        DO(app->Engine, "assert tip.open == false");
        DO(app->Engine, "click __dismiss --in notice --wait");
        CHECK(App::Dismissed);
        DO(app->Engine, "click __browse --in zone --wait");
        CHECK(App::Browse);
        DO(app->Engine, "drop zone --files C:/a.png,C:/b.txt --hold");
        DO(app->Engine, "drop zone");
        DO(app->Engine, "click __action --in empty --wait");
        CHECK(App::EmptyAction);
        Close(app);
    }

    struct ComposedFieldsApp
    {
        static constexpr const SChar* c_fruits[3] = { S("Apple"), S("Banana"), S("Cherry") };
        static constexpr UI::TreeSelect::Node c_nodes[3] = { { 1, 0, true }, { 2, 1, false }, { 3, 0, false } };
        static inline UI::TextInput::State* Field = nullptr;
        static inline UI::NumberField::State* Number = nullptr;
        static inline UI::TagInput::State* Tags = nullptr;
        static inline UI::ComboBox::State* Combo = nullptr;
        static inline UI::MultiSelect::State* Multi = nullptr;
        static inline UI::TreeSelect::State* Tree = nullptr;
        static inline bool LeadingClicked, TagRemoved;
        static inline i64 Toggled = -1;
        static inline u64 TreeSelected = 0;

        static SString LabelAt(i64 i, void*) { return SString_FromCStr(UI::GetArena(), c_fruits[i]); }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Field = UI::TextInput::MakeState();
            Number = UI::NumberField::MakeState();
            Tags = UI::TagInput::MakeState(4, 16);
            UI::TagInput::Add(Tags, S("one"), 3);
            UI::TagInput::Add(Tags, S("two"), 3);
            Combo = UI::ComboBox::MakeState();
            Multi = UI::MultiSelect::MakeState();
            UI::MultiSelect::SetSelected(Multi, 1, true);
            Tree = UI::TreeSelect::MakeState();
            LeadingClicked = TagRemoved = false;
            Toggled = -1;
            TreeSelected = 0;
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(Field);
            UI::NumberField::ReleaseState(Number);
            UI::TagInput::ReleaseState(Tags);
            UI::ComboBox::ReleaseState(Combo);
            UI::MultiSelect::ReleaseState(Multi);
            UI::TreeSelect::ReleaseState(Tree);
        }

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            const SString custom = SString_Literal(arena, S("Custom"));
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(8)).Gap(8));

            TextInput::Begin(S("field"), Field, TextInput::Options{}.Width(SizePixels(240)).Clearable());
            TextInput::BeginLeading(Field);
            LeadingClicked |= Button::BuildIcon(S("field_lead"), IconId::Home, Button::Options{}.Ghost()).Activated();
            TextInput::EndLeading(Field);
            TextInput::BeginTrailing(Field);
            Text(S("field_trail"), custom);
            TextInput::EndTrailing(Field);
            TextInput::End(Field);

            NumberField::Begin(S("number"), Number, 2.0);
            NumberField::BeginTrailing(Number);
            Text(S("number_unit"), SString_Literal(arena, S("kg")));
            NumberField::EndTrailing(Number);
            NumberField::End(Number);

            TagInput::Begin(S("tags"), Tags, TagInput::Options{}.Width(SizePixels(300)));
            if (TagInput::Count(Tags) == 2)
            {
                TagInput::BeginItem(Tags, 0);
                Icon(S("tag_icon"), IconId::Home);
                Text(S("tag_text"), custom);
                TagRemoved |= TagInput::EndItem(Tags).Removed;
            }
            for (u32 i = TagInput::Count(Tags) == 2 ? 1 : 0; i < TagInput::Count(Tags); i++) TagInput::BuildItem(Tags, i);
            TagInput::End(Tags);

            const ComboBox::Params cp = { .ItemCount = 3, .LabelAt = LabelAt };
            ComboBox::BeginTrigger(S("combo"), Combo, cp, ComboBox::TriggerOptions{}.Width(SizePixels(200)).Clearable());
            Icon(S("combo_icon"), IconId::Home);
            Text(S("combo_text"), custom);
            ComboBox::EndTrigger(Combo);
            ComboBox::Begin(S("combo_popup"), Combo);
            if (ComboBox::AcceptsContent(Combo))
            {
                for (i64 row = ComboBox::FirstVisibleRow(Combo); row < ComboBox::LastVisibleRow(Combo); ++row)
                    ComboBox::BuildItem(Combo, row, LabelAt(ComboBox::ItemIndex(Combo, row), nullptr));
            }
            ComboBox::End(Combo);

            const MultiSelect::Params mp = { .ItemCount = 3, .LabelAt = LabelAt };
            MultiSelect::BeginTrigger(S("multi"), Multi, mp, MultiSelect::Options{}.Width(SizePixels(240)));
            for (i64 s = 0; s < MultiSelect::SelectionCount(Multi); ++s)
            {
                MultiSelect::BeginSelectedItem(Multi, MultiSelect::SelectedAt(Multi, s));
                Icon(S("chip_icon"), IconId::Home);
                MultiSelect::EndSelectedItem(Multi);
            }
            MultiSelect::EndTrigger(Multi);
            MultiSelect::Begin(S("multi_popup"), Multi);
            if (MultiSelect::AcceptsContent(Multi))
            {
                for (i64 row = MultiSelect::FirstVisibleRow(Multi); row < MultiSelect::LastVisibleRow(Multi); ++row)
                {
                    if (row == 0)
                    {
                        MultiSelect::BeginItem(Multi, row);
                        Text(S("multi_custom"), custom);
                        MultiSelect::EndItem(Multi);
                    }
                    else
                    {
                        MultiSelect::BuildItem(Multi, row, LabelAt(MultiSelect::ItemIndex(Multi, row), nullptr));
                    }
                }
            }
            const MultiSelect::Result multi = MultiSelect::End(Multi);
            if (multi.ToggledIndex >= 0) Toggled = multi.ToggledIndex;

            const TreeSelect::Params tp = { .Nodes = c_nodes, .NodeCount = 3, .LabelAt = LabelAt };
            TreeSelect::BeginTrigger(S("tree"), Tree, tp, TreeSelect::Options{}.Width(SizePixels(240)));
            Text(S("tree_text"), TreeSelect::SelectedLabel(Tree));
            TreeSelect::EndTrigger(Tree);
            TreeSelect::Begin(S("tree_popup"), Tree);
            if (TreeSelect::AcceptsContent(Tree))
            {
                for (i64 row = TreeSelect::FirstVisibleRow(Tree); row < TreeSelect::LastVisibleRow(Tree); ++row)
                {
                    const TreeView::RowInfo info = TreeSelect::Row(Tree, row);
                    if (info.NodeID == 0) break;
                    TreeSelect::BeginItem(Tree, row);
                    Text(S("tree_row"), LabelAt(info.NodeIndex, nullptr));
                    TreeSelect::EndItem(Tree);
                }
            }
            const TreeSelect::Result tree = TreeSelect::End(Tree);
            if (tree.SelectedNodeID) TreeSelected = tree.SelectedNodeID;
            EndContainer();
        }
    };

    void ComposedFields()
    {
        using App = ComposedFieldsApp;
        Session* app = OpenFor<App>({ 640, 640 });
        DO(app->Engine, "wait");

        DO(app->Engine, "click field_lead --wait");
        CHECK(App::LeadingClicked);
        DO(app->Engine, "type field abc");
        DO(app->Engine, "assert field.value == abc");
        DO(app->Engine, "assert field_trail");
        DO(app->Engine, "assert __text_input_clear_button --in field");
        DO(app->Engine, "assert number_unit");

        DO(app->Engine, "assert tag_text");
        DO(app->Engine, "click __remove --in tag:0 --wait");
        CHECK(App::TagRemoved);
        CHECK(UI::TagInput::Count(App::Tags) == 1);

        DO(app->Engine, "click combo_text --wait");
        DO(app->Engine, "assert combo.expanded == true");
        DO(app->Engine, "click __row:3 --in combo_popup --wait");
        DO(app->Engine, "assert combo.expanded == false");
        DO(app->Engine, "assert combo.selectedIndex == 2");

        DO(app->Engine, "assert chip_icon");
        DO(app->Engine, "click __remove --in multi --wait");
        CHECK(UI::MultiSelect::SelectionCount(App::Multi) == 0);
        DO(app->Engine, "click multi --wait");
        DO(app->Engine, "click multi_custom --wait");
        CHECK(App::Toggled == 0 && UI::MultiSelect::IsSelected(App::Multi, 0));
        DO(app->Engine, "key Escape --wait");

        DO(app->Engine, "click tree --wait");
        DO(app->Engine, "click __row:3 --in tree_popup --wait");
        CHECK(App::TreeSelected == 3);
        DO(app->Engine, "assert tree_text.text == Cherry");
        Close(app);
    }

    struct ComposedItemsApp
    {
        static inline i32 Selected = 0;
        static inline i32 Segment = 0;
        static inline u32 Active = 0;
        static inline bool CrumbClicked = false;

        static void Build()
        {
            using namespace UI;
            const SString label = SString_Literal(GetArena(), S("Default"));
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Gap(8));

            const SegmentedButton::Item segments[] = { { label }, { label } };
            SegmentedButton::Begin(S("segments"), segments, 2, Segment);
            SegmentedButton::BuildItem(0);
            const Element& segment = SegmentedButton::BeginItem(1);
            CHECK(segment.Behavior.Selected == (Segment == 1));
            Text(S("custom_segment"), label);
            SegmentedButton::EndItem();
            const auto result = SegmentedButton::End();
            if (result.ClickedIndex >= 0) Segment = result.ClickedIndex;

            const bool selected[] = { true, true };
            SegmentedButton::BeginMulti(S("multi"), segments, 2, selected);
            SegmentedButton::BuildItem(0);
            const Element& multi = SegmentedButton::BeginItem(1);
            CHECK(multi.Behavior.Selected);
            Icon(S("multi_icon"), IconId::Home);
            SegmentedButton::EndItem();
            SegmentedButton::End();

            const RadioGroup::Item choices[] = { { label }, { label }, { label, true } };
            RadioGroup::Begin(S("choices"), choices, 3, Selected);
            RadioGroup::BuildItem(0);
            RadioGroup::BeginItem(1);
            Text(S("custom_choice"), label);
            RadioGroup::EndItem();
            RadioGroup::BuildItem(2);
            Selected = RadioGroup::End().Selected;

            const Breadcrumb::Item crumbs[] = { { label }, { label }, { label }, { label } };
            Breadcrumb::Begin(S("crumbs"), crumbs, 4, Breadcrumb::Options{}.MaxItems(2));
            CHECK(Breadcrumb::VisibleItemCount() == 2 && Breadcrumb::VisibleItemIndex(1) == 3);
            Breadcrumb::BeginItem(0);
            Text(S("custom_crumb"), label);
            Breadcrumb::EndItem();
            Breadcrumb::BuildItem(3);
            if (Breadcrumb::End().Clicked == 0) CrumbClicked = true;

            const Stepper::Item steps[] = { { label }, { label } };
            Stepper::Begin(S("steps"), steps, 2, Active, Stepper::Options{}.Interactive().AllowFutureNavigation());
            Stepper::BuildItem(0);
            Stepper::BeginItem(1);
            Text(S("custom_step"), label);
            Stepper::EndItem();
            const auto step = Stepper::End();
            if (step.Clicked >= 0) Active = (u32)step.Clicked;

            const auto empty = SegmentedButton::Build(S("empty"), nullptr, 0, -1);
            const auto emptyMulti = SegmentedButton::BuildMulti(S("empty_multi"), nullptr, 0, nullptr);
            CHECK(empty.Box && empty.ClickedIndex == -1);
            CHECK(emptyMulti.Box && emptyMulti.ClickedIndex == -1);
            EndContainer();
        }
    };

    void ComposedItems()
    {
        Session* app = OpenFor<ComposedItemsApp>();
        DO(app->Engine, "wait");
        DO(app->Engine, "click custom_segment --wait");
        CHECK(ComposedItemsApp::Segment == 1);
        DO(app->Engine, "click custom_choice --wait");
        CHECK(ComposedItemsApp::Selected == 1);
        DO(app->Engine, "click custom_crumb --wait");
        CHECK(ComposedItemsApp::CrumbClicked);
        DO(app->Engine, "click custom_step --wait");
        CHECK(ComposedItemsApp::Active == 1);
        Close(app);
    }

    struct DragApp
    {
        static inline UI::ElementResult Result = {};
        static inline UI::DragState Drag = {};
        static inline bool Disabled = false, Visible = true;
        static inline bool Threshold = false;

        static void Build()
        {
            Result = {};
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            if (Visible)
            {
                auto options = UI::ElementOptions{}.Width(UI::SizePixels(120)).Height(UI::SizePixels(80)).Clickable().Disabled(Disabled);
                if (Threshold) options.KeyboardFocusable().Draggable(UI::DragMode::Threshold);
                else options.Draggable();
                Result = UI::ResultFromElement(&UI::MakeElement(S("source"), options));
            }
            UI::EndContainer();
            Drag = UI::GetDragState();
        }
    };

    void ImmediateDrag()
    {
        Session* app = OpenFor<DragApp>();
        DO(app->Engine, "wait");
        auto* queue = Host::Offscreen::GetEvents(app->Host);
        EventQueue::PostPointerMove(queue, 20, 20);
        EventQueue::PostPointerButton(queue, Input::PointerButton::Left, true, 0);
        DO(app->Engine, "wait --frames 1");
        CHECK(DragApp::Result.DragStarted() && DragApp::Drag.DragID.IsValid());
        CHECK(DragApp::Drag.PressPosition.X == 20 && DragApp::Drag.Position.X == 20);
        EventQueue::PostPointerMove(queue, 40, 20);
        DO(app->Engine, "wait --frames 1");
        CHECK(!DragApp::Result.DragStarted() && DragApp::Drag.Position.X == 40);
        EventQueue::PostPointerButton(queue, Input::PointerButton::Left, false, 0);
        DO(app->Engine, "wait --frames 1");
        CHECK(DragApp::Result.DragEnded() && DragApp::Drag.Released && DragApp::Result.Activated());
        Close(app);
    }

    void ThresholdDrag()
    {
        using App = DragApp;
        constexpr auto left = Input::PointerButton::Left;
        App::Threshold = true;
        Session* app = OpenFor<App>();
        auto* queue = Host::Offscreen::GetEvents(app->Host);
        auto step = [&] { DO(app->Engine, "wait --frames 1"); };
        auto move = [&](i32 x, i32 y = 20) { EventQueue::PostPointerMove(queue, x, y); };
        auto down = [&] { move(20); EventQueue::PostPointerButton(queue, left, true, 0); };
        auto up = [&] { EventQueue::PostPointerButton(queue, left, false, 0); };
        auto escape = [&] { EventQueue::PostKey(queue, Input::Keys::Escape, Input::KeyPhase::Press, 0); };
        DO(app->Engine, "wait");
        down(); step();
        CHECK(UI::GetActiveID(left) == App::Result.Box->ID && App::Result.MousePressed(left));
        CHECK(!App::Drag.SourceID.IsValid() && !App::Result.DragStarted() && !App::Result.MouseDragging(left));
        move(24, 16); step(); // Exactly at the edge of the logical tolerance rectangle.
        CHECK(!App::Result.DragStarted() && !App::Drag.SourceID.IsValid());
        up(); step();
        CHECK(App::Result.Activated() && !App::Result.DragEnded());
        down(); up(); step();
        CHECK(App::Result.MouseDoubleClicked(left));

        down(); move(18); move(15); step();
        CHECK(App::Result.DragStarted() && App::Result.MouseDragging(left));
        CHECK(App::Drag.PressPosition.X == 20 && App::Drag.Position.X == 15);
        CHECK(App::Drag.Samples && App::Drag.Samples->Position.X == 15 && !App::Drag.Samples->Next);
        move(20); step();
        CHECK(!App::Result.DragStarted() && App::Drag.DragID.IsValid());
        up(); step();
        CHECK(App::Result.MouseReleased(left) && !App::Result.Activated() && !App::Result.MouseDoubleClicked(left));
        CHECK(App::Result.DragEnded() && App::Drag.Released && !App::Drag.Cancelled);
        down(); up(); step();
        CHECK(App::Result.Activated() && !App::Result.MouseDoubleClicked(left));

        // A complete drag and return can fit between frames. Suppress only its own release.
        down(); move(20, 25); move(20); up(); step();
        CHECK(App::Result.DragStarted() && App::Result.DragEnded() && !App::Result.Activated());
        down(); move(35); up(); down(); up(); step();
        CHECK(App::Result.DragEnded() && App::Result.Activated());
        down(); move(35); step();
        up();
        EventQueue::PostKey(queue, Input::Keys::Space, Input::KeyPhase::Press, 0);
        step();
        CHECK(!App::Result.MouseClicked(left) && App::Result.Activated() && (App::Result.Flags & UI::KeyboardPressed));
        down(); move(250); up(); step();
        CHECK(App::Result.DragEnded() && !App::Result.Activated() && App::Drag.Position.X == 250);

        down(); up(); step();
        down(); escape(); up(); step();
        CHECK(!App::Result.Activated() && !App::Result.DragEnded() && !UI::GetActiveID(left).IsValid());
        down(); up(); step();
        CHECK(App::Result.Activated() && !App::Result.MouseDoubleClicked(left));
        down(); step();
        escape(); step();
        CHECK(!App::Result.DragEnded() && !UI::GetActiveID(left).IsValid());
        up(); step();
        CHECK(!App::Result.Activated());
        down(); move(30); escape(); step();
        CHECK(App::Result.DragEnded() && App::Drag.Cancelled && !App::Drag.Released);
        up(); step();
        CHECK(!App::Result.Activated());
        down(); move(30); step();
        EventQueue::PostInputReset(queue); step();
        CHECK(App::Drag.Cancelled && !UI::GetActiveID(left).IsValid());
        down(); step();
        App::Disabled = true; step();
        CHECK(!App::Result.DragEnded() && !UI::GetActiveID(left).IsValid());
        App::Disabled = false; up(); step();
        CHECK(!App::Result.Activated());
        down(); move(30); step();
        App::Visible = false; step(); step();
        CHECK(!UI::GetActiveID(left).IsValid() && !App::Drag.DragID.IsValid());
        App::Visible = true; up(); step();
        CHECK(!App::Result.Activated());

        DO(app->Engine, "prefer scale 2");
        DO(app->Engine, "wait");
        down(); move(28); step();
        CHECK(!App::Result.DragStarted());
        move(30); step();
        CHECK(App::Result.DragStarted() && App::Drag.PressPosition.X == 10 && App::Drag.Position.X == 15);
        up(); step();
        CHECK(!App::Result.Activated());
        Close(app);
        App::Threshold = false;
    }

    void PointerLeavesWindow()
    {
        Session* app = Open<0>();
        DO(app->Engine, "hover increment --wait");
        DO(app->Engine, "assert increment.state.hot == true");
        // What the Windows host posts when the pointer leaves the window.
        EventQueue::PostPointerMove(Host::Offscreen::GetEvents(app->Host), -32768, -32768);
        DO(app->Engine, "wait");
        DO(app->Engine, "assert increment.state.hot == false");
        Close(app);
    }

    void DropsLandOnTheDeepestTarget()
    {
        Session* app = OpenApp(DropApp::Config());
        Automation::Engine* engine = app->Engine;
        DO(engine, "drop inner --files C:/photos/a.png,C:/photos/b.png");
        DO(engine, "assert last.text == \"inner files 2 C:/photos/a.png\"");
        DO(engine, "drop zone_button --url https://example.com/cat.png");
        DO(engine, "assert last.text == \"zone url https://example.com/cat.png\"");
        DO(engine, "drop inner_label --plain hello");
        DO(engine, "assert last.text == \"inner text hello\"");
        DO(engine, "drop zone --offset 4,190 --plain corner");
        DO(engine, "assert last.text == \"zone text corner\"");
        FAILS(engine, "drop plain --plain nowhere", "not_drop_target");
        FAILS(engine, "drop open_dialog --plain nowhere", "not_drop_target");
        FAILS(engine, "drop zone", "invalid_arguments");
        CHECK(DropApp::g->Drops == 4);
        const u32 live = SArena_LiveCount();
        DO(engine, "drop zone --plain again");
        DO(engine, "wait --frames 2");
        CHECK(SArena_LiveCount() == live);
        Close(app);
    }

    void DropHoverFollowsTheDrag()
    {
        Session* app = OpenApp(DropApp::Config());
        Automation::Engine* engine = app->Engine;
        DO(engine, "drop inner --files C:/a.png --hold");
        DO(engine, "assert hovering.text == inner");
        DO(engine, "assert inner.state.dropTarget == true");
        DO(engine, "assert zone.state.dropTarget == false");
        DO(engine, "assert dragging.text == \"kinds 1 files 1\"");
        CHECK(Host::Offscreen::GetLastOutput(app->Host).DropAcceptedKinds == Input::DropKind::All);
        DO(engine, "drop zone --offset 4,190 --hold");
        DO(engine, "assert hovering.text == zone");
        FAILS(engine, "drop plain", "not_drop_target");
        DO(engine, "assert hovering missing");
        DO(engine, "assert dragging.text == \"\"");
        CHECK(Host::Offscreen::GetLastOutput(app->Host).DropAcceptedKinds == 0);
        DO(engine, "drop inner --plain held --hold");
        DO(engine, "drop --leave");
        DO(engine, "assert hovering missing");
        DO(engine, "assert inner.state.dropTarget == false");
        DO(engine, "assert last.text == \"\"");
        DO(engine, "drop inner --plain held --hold");
        DO(engine, "drop zone --offset 4,190");
        DO(engine, "assert last.text == \"zone text held\"");
        DO(engine, "assert hovering missing");
        Close(app);
    }

    void DropBlockedByModal()
    {
        Session* app = OpenApp(DropApp::Config());
        Automation::Engine* engine = app->Engine;
        DO(engine, "click open_dialog --wait");
        const Json::Value& reply = FAILS(engine, "drop zone --plain behind", "blocked_target");
        const Json::Value* error = Json::Get(&reply, S("error"));
        CHECK(error && Json::Get(error, S("blockedBy")));
        DO(engine, "assert hovering missing");
        DO(engine, "key escape --wait");
        DO(engine, "drop zone --plain front");
        DO(engine, "assert last.text == \"zone text front\"");
        Close(app);
    }

    void DropThroughTheEventQueue()
    {
        Session* app = OpenApp(DropApp::Config());
        EventQueue::Queue* events = Host::Offscreen::GetEvents(app->Host);
        DO(app->Engine, "wait");
        Input::DropPayload* payload = Input::Internal::Drop::Create();
        CHECK(Input::Internal::Drop::AddFile(payload, S("C:/raw.png"), 10));
        EventQueue::PostDropEnter(events, 60, 60, Input::Internal::Drop::Summarize(payload));
        DO(app->Engine, "wait");
        DO(app->Engine, "assert zone.state.dropTarget == true");
        EventQueue::PostDropMove(events, 500, 400);
        DO(app->Engine, "wait");
        DO(app->Engine, "assert zone.state.dropTarget == false");
        CHECK(Host::Offscreen::GetLastOutput(app->Host).DropAcceptedKinds == 0);
        EventQueue::PostDropMove(events, 60, 60);
        EventQueue::PostDrop(events, 60, 60, payload);
        DO(app->Engine, "wait");
        DO(app->Engine, "assert last.text == \"zone files 1 C:/raw.png\"");
        EventQueue::PostDrop(events, 60, 60, Input::Internal::Drop::Create());
        Close(app);
    }

    void DropKindsFilterAndDynamicTarget()
    {
        Session* app = OpenApp(DropApp::Config());
        Automation::Engine* engine = app->Engine;
        DO(engine, "drop urls_only --files C:/photos/a.png --hold");
        DO(engine, "assert files_only.state.dropTarget == true");
        DO(engine, "assert urls_only.state.dropTarget == false");
        CHECK(Host::Offscreen::GetLastOutput(app->Host).DropAcceptedKinds == Input::DropKind::Files);
        DO(engine, "drop urls_only");
        DO(engine, "assert last.text == \"files_only files 1 C:/photos/a.png\"");

        DO(engine, "drop urls_only --url https://example.com/x --hold");
        DO(engine, "assert urls_only.state.dropTarget == true");
        CHECK(Host::Offscreen::GetLastOutput(app->Host).DropAcceptedKinds == Input::DropKind::Urls);
        DO(engine, "drop urls_only");
        DO(engine, "assert last.text == \"urls_only url https://example.com/x\"");

        FAILS(engine, "drop files_only --plain nope", "not_drop_target");

        DO(engine, "drop dynamic_text --plain hello --hold");
        DO(engine, "assert dynamic_text.state.dropTarget == true");
        DO(engine, "assert hovering.text == dynamic_text");
        CHECK(Host::Offscreen::GetLastOutput(app->Host).DropAcceptedKinds == Input::DropKind::All);
        DO(engine, "drop dynamic_text");
        DO(engine, "assert last.text == \"dynamic_text text hello\"");
        FAILS(engine, "drop dynamic_text --files C:/a.png", "not_drop_target");
        Close(app);
    }

    void ManualClock()
    {
        Session* app = Open<0>();
        const u64 before = NumberText(app->Engine, S("query time --fields data.text"));
        DO(app->Engine, "wait --frames 3 --delta-us 1000");
        const u64 after = NumberText(app->Engine, S("query time --fields data.text"));
        CHECK(before != UINT64_MAX && after == before + 3000);
        FAILS(app->Engine, "wait time --frames 1", "invalid_arguments");
        FAILS(app->Engine, "wait --delta-us 1000", "invalid_arguments");
        Close(app);
    }

    struct AnimationApp
    {
        static inline UI::AnimFloat Moving = {};
        static inline UI::AnimFloat Skipped = {};
        static inline f32 MovingTarget = 0.0f;
        static inline bool AnimateSkipped = true;

        static void Build()
        {
            UI::Animate(&Moving, MovingTarget, 120.0f);
            if (AnimateSkipped) UI::Animate(&Skipped, MovingTarget > 0.0f ? 1.0f : 0.0f, 120.0f);
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::EndContainer();
        }
    };

    void AnimationFollowsFrameTime()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = AnimationApp::Build;
        Session* app = OpenApp(config, { 320, 240 }, false);
        Host::Offscreen::Step(app->Host, 16667);

        for (int frame = 1; frame <= 8; ++frame)
        {
            AnimationApp::MovingTarget = 1.0f + (f32)frame * 0.001f;
            AnimationApp::AnimateSkipped = frame == 1;
            Host::Offscreen::Step(app->Host, 16667);
        }
        CHECK(AnimationApp::Moving.Value > 0.5f);
        CHECK(AnimationApp::Skipped.Value == 0.0f);

        AnimationApp::AnimateSkipped = true;
        Host::Offscreen::Step(app->Host, 16667);
        CHECK(AnimationApp::Skipped.Finished && AnimationApp::Skipped.Value == 1.0f);
        Close(app);
    }

    void TaskCompletion()
    {
        Session* app = Open<0>();
        DO(app->Engine, "click submit_task");
        DO(app->Engine, "wait completions.text == 1");
        Close(app);
    }

    void TaskCompletionWhileAnimating()
    {
        Session* app = Open<0>({ 640, 480 }, false);
        DO(app->Engine, "click submit_spinning_task");
        DO(app->Engine, "assert busy");
        DO(app->Engine, "wait completions.text == 1");
        DO(app->Engine, "assert busy missing");
        Close(app);
    }

    void BackgroundWorkPerContext()
    {
        Session* a = Open<0>();
        Session* b = Open<1>();
        int dataA = 11, dataB = 22;
        Host::BindContext(Host::Offscreen::GetContext(a->Host));
        CHECK(Host::GetAppData() == nullptr);
        CHECK(Host::GetAppData<int>() == nullptr);
        Host::SetAppData(&dataA);
        Host::BindContext(Host::Offscreen::GetContext(b->Host));
        CHECK(Host::GetAppData<int>() == nullptr);
        Host::SetAppData(&dataB);
        Host::BindContext(Host::Offscreen::GetContext(a->Host));
        CHECK(Host::GetAppData() == &dataA);
        CHECK(Host::GetAppData<int>() == &dataA);
        Host::BindContext(Host::Offscreen::GetContext(b->Host));
        CHECK(Host::GetAppData<int>() == &dataB);
        DO(a->Engine, "click submit_slow_task");
        CHECK(Tasks::InFlight(Host::Offscreen::GetEvents(a->Host)) == 1);
        CHECK(Tasks::InFlight(Host::Offscreen::GetEvents(b->Host)) == 0);
        DO(b->Engine, "wait --timeout-ms 1000");
        Close(a);
        DO(b->Engine, "click submit_task");
        DO(b->Engine, "wait completions.text == 1");
        Close(b);
    }

    bool IsText(const Json::Value* value, const SChar* text) { return value && Json::IsString(value) && !SStr_Compare(Json::AsString(value), text); }

    const Json::Value* ErrorDetail(const Json::Value& reply, const SChar* key)
    {
        const Json::Value* error = Json::Get(&reply, S("error"));
        return error && Json::IsObject(error) ? Json::Get(error, key) : nullptr;
    }

    void PropertyPaths()
    {
        Session* app = Open<0>();
        CHECK(QueryCount(app->Engine, S("query root")) == 1);
        CHECK(QueryCount(app->Engine, S("query root --depth 1")) == 12);
        CHECK(QueryCount(app->Engine, S("query time --depth 1000")) == 1);
        DO(app->Engine, "assert increment.style.opacity == 1");
        DO(app->Engine, "assert increment.variant == secondary");
        DO(app->Engine, "assert name.readOnly == false");
        DO(app->Engine, "assert name.selectionStart == null");
        DO(app->Engine, "assert count.data.style == []");
        FAILS(app->Engine, "assert increment.variant == primary", "assertion_failed");

        const Json::Value& typo = FAILS(app->Engine, "wait name.valeu == x", "unknown_property");
        CHECK(IsText(ErrorDetail(typo, S("property")), S("data.valeu")));
        CHECK(IsText(ErrorDetail(typo, S("suggestion")), S("value")));
        CHECK(Automation::IsFatal(S("unknown_property")));
        const Json::Value& field = FAILS(app->Engine, "assert increment.styel.opacity == 1", "unknown_property");
        CHECK(IsText(ErrorDetail(field, S("property")), S("data.styel.opacity")));
        CHECK(IsText(ErrorDetail(field, S("suggestion")), S("style")));
        CHECK(IsText(ErrorDetail(FAILS(app->Engine, "assert root.stlye == 1", "unknown_property"), S("suggestion")), S("style")));
        FAILS(app->Engine, "assert increment.geometry.border.x.y == 1", "unknown_property");

        const Json::Value& action = FAILS(app->Engine, "key --action edit.undoo", "unknown_action");
        CHECK(IsText(ErrorDetail(action, S("action")), S("edit.undoo")));
        CHECK(Automation::IsFatal(S("unknown_action")));
        FAILS(app->Engine, "key enter --action edit.undo", "invalid_arguments");
        FAILS(app->Engine, "key enter --modifiers Shift", "invalid_arguments");
        Close(app);
    }

    void Conditions()
    {
        Session* app = Open<0>();
        DO(app->Engine, "click increment");
        DO(app->Engine, "assert count.text != 0");
        DO(app->Engine, "assert count.text >= 1");
        DO(app->Engine, "assert count.text < 2");
        DO(app->Engine, "assert increment.label contains crem");
        FAILS(app->Engine, "assert increment.label contains CREM", "assertion_failed");
        const Json::Value& failed = FAILS(app->Engine, "assert count.text > 1", "assertion_failed");
        CHECK(IsText(ErrorDetail(failed, S("operator")), S(">")) && IsText(ErrorDetail(failed, S("actual")), S("1")));
        DO(app->Engine, "assert --type button --name Increment .behavior.disabled == false");
        DO(app->Engine, "assert --id count exists");
        DO(app->Engine, "wait --id dialog missing");

        FAILS(app->Engine, "assert count.text", "invalid_arguments");
        FAILS(app->Engine, "assert count.text = 1", "invalid_arguments");
        FAILS(app->Engine, "assert count.text > one", "invalid_arguments");
        FAILS(app->Engine, "assert count..text == 1", "invalid_arguments");
        FAILS(app->Engine, "assert count gone", "invalid_arguments");
        FAILS(app->Engine, "assert .text == 1", "invalid_arguments");
        FAILS(app->Engine, "assert --id count text == 1", "invalid_arguments");
        FAILS(app->Engine, "wait count missing --frames 2", "invalid_arguments");
        Close(app);
    }

    void TargetErrors()
    {
        Session* app = Open<0>();
        const Json::Value& missing = FAILS(app->Engine, "click incremnt", "missing_target");
        const Json::Value* suggestions = ErrorDetail(missing, S("suggestions"));
        CHECK(suggestions && Json::IsArray(suggestions) && suggestions->ArrayValue.Count
            && IsText(Json::Get(&suggestions->ArrayValue.Items[0], S("id")), S("increment"))
            && IsText(Json::Get(&suggestions->ArrayValue.Items[0], S("path")), S("root/increment")));
        const Json::Value& absent = FAILS(app->Engine, "assert incremnt", "assertion_failed");
        CHECK(ErrorDetail(absent, S("suggestions")));
        FAILS(app->Engine, "assert incremnt.label == x", "missing_target");

        const Json::Value& ambiguous = FAILS(app->Engine, "wait --type button .label == x", "ambiguous_target");
        const Json::Value* count = ErrorDetail(ambiguous, S("count"));
        const Json::Value* matches = ErrorDetail(ambiguous, S("matches"));
        CHECK(count && matches && Json::IsArray(matches) && Json::AsUInt(count) >= 2 && matches->ArrayValue.Count == Json::AsUInt(count)
            && Json::Get(&matches->ArrayValue.Items[0], S("path")));

        DO(app->Engine, "click open_dialog --wait");
        const Json::Value* blocker = ErrorDetail(FAILS(app->Engine, "click increment", "blocked_target"), S("blockedBy"));
        CHECK(blocker && Json::IsObject(blocker) && Json::Get(blocker, S("path")) && Json::Get(blocker, S("type")));
        Close(app);
    }

    void WaitReportsSettling()
    {
        Session* app = Open<0>();
        const Json::Value* result = Automation::Result(DO(app->Engine, "key Primary+i --wait"));
        CHECK(result && Json::AsBool(Json::Get(result, S("settled"))));
        DO(app->Engine, "key Primary+Alt+`");
        result = Automation::Result(DO(app->Engine, "key Primary+i --wait"));
        const Json::Value* reasons = result ? Json::Get(result, S("reasons")) : nullptr;
        const Json::Value* requesters = result ? Json::Get(result, S("requesters")) : nullptr;
        CHECK(result && !Json::AsBool(Json::Get(result, S("settled")))
            && reasons && Json::IsArray(reasons) && reasons->ArrayValue.Count
            && requesters && Json::IsArray(requesters) && requesters->ArrayValue.Count
            && IsText(Json::Get(&requesters->ArrayValue.Items[0], S("id")), S("__debug_overlay")));
        DO(app->Engine, "assert count.text == 2");
        const Json::Value& timeout = FAILS(app->Engine, "wait --max-frames 5", "settle_timeout");
        const Json::Value* timeoutRequesters = ErrorDetail(timeout, S("requesters"));
        CHECK(timeoutRequesters && Json::IsArray(timeoutRequesters) && timeoutRequesters->ArrayValue.Count
            && IsText(Json::Get(&timeoutRequesters->ArrayValue.Items[0], S("id")), S("__debug_overlay")));
        Close(app);
    }

    void LoopingAnimationsDoNotBlockSettle()
    {
        static int s_finiteFrames = 0;
        s_finiteFrames = 0;
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = []()
        {
            if (UI::Button::Build(S("pulse"), SString_Literal(UI::GetArena(), S("Pulse"))).Activated()) s_finiteFrames = 3;
            if (s_finiteFrames > 0 && --s_finiteFrames >= 0) UI::RequestNextFrame(UI::FrameReason::Animation);
            UI::Spinner(S("busy_spinner"));
            UI::ProgressBar(S("busy_progress"), 0.0f, UI::ProgressOptions{}.Indeterminate());
        };
        Session* app = OpenApp(config, { 640, 480 }, false);
        const Json::Value* result = Automation::Result(DO(app->Engine, "wait"));
        const Json::Value* looping = result ? Json::Get(result, S("looping")) : nullptr;
        CHECK(result && Json::Get(result, S("frames")) && looping && Json::IsArray(looping) && looping->ArrayValue.Count == 2);
        CHECK((IsText(Json::Get(&looping->ArrayValue.Items[0], S("id")), S("busy_spinner"))
                  && IsText(Json::Get(&looping->ArrayValue.Items[1], S("id")), S("busy_progress")))
            || (IsText(Json::Get(&looping->ArrayValue.Items[0], S("id")), S("busy_progress"))
                  && IsText(Json::Get(&looping->ArrayValue.Items[1], S("id")), S("busy_spinner"))));

        DO(app->Engine, "pointer move 500,400 --wait");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "perf requested.looping >= 2");
        DO(app->Engine, "perf requested.animation == 0");

        result = Automation::Result(DO(app->Engine, "click pulse --wait"));
        CHECK(result && Json::AsBool(Json::Get(result, S("settled"))) && s_finiteFrames == 0 && Json::Get(result, S("looping")));
        DO(app->Engine, "perf requested.animation >= 3");
        Close(app);
    }

    void SpinnerRing()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = []()
        {
            UI::Spinner(S("ring"), UI::SpinnerOptions{}.Diameter(64).Thickness(8).Sweep(0.75f)
                .Color(Color(255, 0, 0)).TrackColor(Color(0, 255, 0)));
        };
        Session* app = OpenApp(config, { 64, 64 });
        auto* engine = app->Engine;
        DO(engine, "perf --reset");
        DO(engine, "wait --frames 1");
        DO(engine, "perf draw.pathTriangles == 0");
        DO(engine, "perf requested.looping == 0");
        auto inkColor = [](const Json::Value& reply) { return Json::Get(Automation::Result(reply), S("color")); };
        CHECK(IsText(inkColor(DO(engine, "ink --at 34,4")), S("#ff0000ff")));
        CHECK(IsText(inkColor(DO(engine, "ink --at 32,60")), S("#ff0000ff")));
        CHECK(IsText(inkColor(DO(engine, "ink --at 51,12")), S("#00ff00ff")));
        Close(app);
    }

    void Resize()
    {
        Session* app = Open<0>();
        const Json::Value& reply = DO(app->Engine, "resize 320x200 --wait");
        const Json::Value* result = Automation::Result(reply);
        CHECK(result && Json::AsUInt(Json::Get(result, S("width"))) == 320 && Json::AsUInt(Json::Get(result, S("height"))) == 200);
        {
            const SArenaTemp pixels = SArena_BeginScratch();
            const Image::Pixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
            CHECK(frame.Width == 320 && frame.Height == 200);
            SArena_EndScratch(pixels);
        }
        Close(app);
    }

    void Prefer()
    {
        Session* app = Open<0>();
        auto text = [](const Json::Value* result, const SChar* name, const SChar* expected)
        {
            const Json::Value* value = result ? Json::Get(result, name) : nullptr;
            return value && Json::IsString(value) && !SStr_Compare(Json::AsString(value), expected);
        };
        const Json::Value* result = Automation::Result(DO(app->Engine, "prefer"));
        CHECK(text(result, S("systemTheme"), S("dark")) && text(result, S("effectiveTheme"), S("dark"))
            && !Json::AsBool(Json::Get(result, S("themeOverridden")))
            && text(result, S("motion"), S("reduced")) && Json::AsNumber(Json::Get(result, S("scale"))) == 1);

        result = Automation::Result(DO(app->Engine, "prefer theme light --wait"));
        CHECK(text(result, S("systemTheme"), S("light")) && text(result, S("effectiveTheme"), S("light"))
            && !Json::AsBool(Json::Get(result, S("themeOverridden"))));
        CHECK(!Host::Offscreen::GetLastOutput(app->Host).Dark);

        CHECK(UI::Settings::SetThemeId(S("Dark")));
        result = Automation::Result(DO(app->Engine, "prefer theme light --wait"));
        CHECK(text(result, S("systemTheme"), S("light")) && text(result, S("effectiveTheme"), S("dark"))
            && Json::AsBool(Json::Get(result, S("themeOverridden"))) && text(result, S("appTheme"), S("Dark")));
        CHECK(UI::Settings::SetThemeId(S("System")));

        DO(app->Engine, "resize 320x200");
        result = Automation::Result(DO(app->Engine, "prefer scale 1.5"));
        CHECK(result && Json::AsNumber(Json::Get(result, S("scale"))) == 1.5);
        {
            const SArenaTemp pixels = SArena_BeginScratch();
            const Image::Pixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
            CHECK(frame.Width == 480 && frame.Height == 300);
            SArena_EndScratch(pixels);
        }

        result = Automation::Result(DO(app->Engine, "prefer motion full"));
        CHECK(text(result, S("motion"), S("full")) && !Host::Offscreen::GetEnvironment(app->Host).ReducedMotion);

        FAILS(app->Engine, "prefer scale 0.75", "invalid_arguments");
        FAILS(app->Engine, "prefer scale 1.255", "invalid_arguments");
        FAILS(app->Engine, "prefer scale 2.", "invalid_arguments");
        FAILS(app->Engine, "prefer theme", "invalid_arguments");
        FAILS(app->Engine, "prefer motion slow", "invalid_arguments");
        Close(app);
    }

    bool StartsWith(const SChar* text, const SChar* prefix)
    {
        for (; *prefix; ++text, ++prefix)
            if (*text != *prefix) return false;
        return true;
    }

    const SChar* ClockNow(Automation::Engine* engine)
    {
        const Json::Value* now = Json::Get(Automation::Result(Automation::Run(engine, S("clock"))), S("now"));
        return now && Json::IsString(now) ? Json::AsString(now) : S("");
    }

    u32 FramesTaken(const Json::Value& reply)
    {
        const Json::Value* frames = Json::Get(Automation::Result(reply), S("frames"));
        return frames ? Json::AsUInt(frames) : UINT32_MAX;
    }

    void TimersFollowVirtualTime()
    {
        Session* app = OpenApp(TimerApp::Config());
        EventQueue::Queue* events = Host::Offscreen::GetEvents(app->Host);
        DO(app->Engine, "clock set 2026-01-15T09:30");
        DO(app->Engine, "click delay");
        CHECK(Tasks::Internal::Waiting(events, nullptr) == 1 && Tasks::InFlight(events) == 0);
        // Four seconds of frames don't reach it; a wait skips the idle rest.
        DO(app->Engine, "wait --frames 240");
        DO(app->Engine, "assert done.text == 0");
        CHECK(FramesTaken(DO(app->Engine, "wait done.text == 1")) <= 5);
        CHECK(StartsWith(ClockNow(app->Engine), S("2026-01-15T09:30:05")));
        CHECK(Tasks::Internal::Waiting(events, nullptr) == 0);

        DO(app->Engine, "click delay");
        DO(app->Engine, "click cancel_delay");
        CHECK(FramesTaken(DO(app->Engine, "wait")) <= 2);
        CHECK(Tasks::Internal::Waiting(events, nullptr) == 0);
        DO(app->Engine, "assert done.text == 1");

        // A periodic task fires each second of frame time, and a settle doesn't wait for it.
        DO(app->Engine, "click periodic");
        DO(app->Engine, "wait ticks.text >= 3");
        DO(app->Engine, "wait");
        DO(app->Engine, "click stop_periodic");
        DO(app->Engine, "wait");
        CHECK(StartsWith(ClockNow(app->Engine), S("2026-01-15T09:30:0")));
        u64 next = 0;
        CHECK(Tasks::Internal::Waiting(events, &next) == 0 && next == UINT64_MAX);
        Close(app);
    }

    const SChar* Member(const Json::Value* object, const SChar* name)
    {
        const Json::Value* value = object && Json::IsObject(object) ? Json::Get(object, name) : nullptr;
        return value && Json::IsString(value) ? Json::AsString(value) : S("");
    }

    u32 MemberNumber(const Json::Value* object, const SChar* name)
    {
        const Json::Value* value = object && Json::IsObject(object) ? Json::Get(object, name) : nullptr;
        return value ? Json::AsUInt(value) : 0;
    }

    const Json::Value* Item(const Json::Value& array, u32 index)
    {
        return Json::IsArray(&array) && index < array.ArrayValue.Count ? &array.ArrayValue.Items[index] : nullptr;
    }

    void BuildDiagnosticsAreRead()
    {
        const char* output = "[1/3] Building CXX object a.obj\n"
                             "FAILED: [code=1] a.obj \n"
                             "C:\\clang-cl.exe -c -- C:\\repo\\src\\a.cpp(1,1): error: in the command line\n"
                             "C:\\repo\\src\\a.cpp(12,5): warning: unused variable 'x' [-Wunused-variable]\r\n"
                             "   12 | int x;\n"
                             "      |     ^\n"
                             "C:\\repo\\src\\a.cpp(14,3): error: call to 'F' is ambiguous\n"
                             "C:\\repo\\src\\a.cpp(3,6): note: candidate function\n"
                             "In file included from /repo/src/b.cpp:1:\n"
                             "/repo/include/c.h:7:10: fatal error: 'd.h' file not found\n"
                             "C:\\repo\\src\\a.cpp(12,5): warning: unused variable 'x' [-Wunused-variable]\n"
                             "C:\\other\\e.cpp(40): error C2065: 'y': undeclared identifier\n"
                             "f.obj : error LNK2019: unresolved external symbol G referenced in function H\n"
                             "LINK : fatal error LNK1120: 1 unresolved externals\n"
                             "lld-link: error: undefined symbol: K\n"
                             ">>> referenced by C:\\repo\\src\\k.cpp:9\n"
                             ">>>               k.obj:(L)\n"
                             "clang: error: linker command failed with exit code 1 (use -v to see invocation)\n"
                             "CMake Error at src/CMakeLists.txt:5 (add_executable):\n"
                             "  Cannot find source file:\n"
                             "\n"
                             "    missing.cpp\n"
                             "\n"
                             "-- Generating done\n"
                             "ninja: build stopped: subcommand failed.\n";
        const SArenaTemp arena = SArena_BeginScratch();
        const u32 length = (u32)strlen(output);
        const Harness::BuildDiagnostics all = Harness::ReadDiagnostics(arena.Arena, output, length, S("C:\\repo"), 20);
        CHECK(all.ErrorCount == 7 && all.Errors.ArrayValue.Count == 7);
        CHECK(all.WarningCount == 1 && all.Warnings.ArrayValue.Count == 1);

        const Json::Value* warning = Item(all.Warnings, 0);
        CHECK(!SStr_Compare(Member(warning, S("file")), S("src/a.cpp")) && MemberNumber(warning, S("line")) == 12 && MemberNumber(warning, S("column")) == 5);
        CHECK(!SStr_Compare(Member(warning, S("message")), S("unused variable 'x'")) && !SStr_Compare(Member(warning, S("flag")), S("-Wunused-variable")));

        const Json::Value* ambiguous = Item(all.Errors, 0);
        const Json::Value* notes = ambiguous ? Json::Get(ambiguous, S("notes")) : nullptr;
        CHECK(MemberNumber(ambiguous, S("line")) == 14 && notes && Json::IsArray(notes) && notes->ArrayValue.Count == 1);
        CHECK(notes && MemberNumber(Item(*notes, 0), S("line")) == 3 && !SStr_Compare(Member(Item(*notes, 0), S("message")), S("candidate function")));

        const Json::Value* header = Item(all.Errors, 1);
        CHECK(!SStr_Compare(Member(header, S("file")), S("/repo/include/c.h")) && MemberNumber(header, S("line")) == 7 && MemberNumber(header, S("column")) == 10);
        CHECK(!SStr_Compare(Member(header, S("message")), S("'d.h' file not found")));

        const Json::Value* msvc = Item(all.Errors, 2);
        CHECK(!SStr_Compare(Member(msvc, S("file")), S("C:/other/e.cpp")) && MemberNumber(msvc, S("line")) == 40 && !MemberNumber(msvc, S("column")));
        CHECK(!SStr_Compare(Member(msvc, S("code")), S("C2065")) && !SStr_Compare(Member(msvc, S("message")), S("'y': undeclared identifier")));

        const Json::Value* unresolved = Item(all.Errors, 3);
        CHECK(!SStr_Compare(Member(unresolved, S("tool")), S("f.obj")) && !SStr_Compare(Member(unresolved, S("code")), S("LNK2019")));
        CHECK(!SStr_Compare(Member(Item(all.Errors, 4), S("tool")), S("LINK")));

        const Json::Value* undefined = Item(all.Errors, 5);
        const Json::Value* detail = undefined ? Json::Get(undefined, S("detail")) : nullptr;
        CHECK(!SStr_Compare(Member(undefined, S("tool")), S("lld-link")) && !SStr_Compare(Member(undefined, S("file")), S("src/k.cpp")));
        CHECK(MemberNumber(undefined, S("line")) == 9 && detail && Json::IsArray(detail) && detail->ArrayValue.Count == 2);

        const Json::Value* cmake = Item(all.Errors, 6);
        CHECK(!SStr_Compare(Member(cmake, S("file")), S("src/CMakeLists.txt")) && MemberNumber(cmake, S("line")) == 5);
        CHECK(!SStr_Compare(Member(cmake, S("message")), S("Cannot find source file: missing.cpp")));

        const Harness::BuildDiagnostics few = Harness::ReadDiagnostics(arena.Arena, output, length, S("C:\\repo"), 2);
        CHECK(few.ErrorCount == 7 && few.Errors.ArrayValue.Count == 2);
        const Harness::BuildDiagnostics none = Harness::ReadDiagnostics(arena.Arena, "ninja: no work to do.\n", 22, nullptr, 20);
        CHECK(!none.ErrorCount && !none.WarningCount);
        SArena_EndScratch(arena);
    }

    void ClockMovesWithFrameTime()
    {
        Session* app = OpenApp(TimerApp::Config());
        DO(app->Engine, "clock set 2026-01-15T09:30 --wait");
        DO(app->Engine, "assert today.text == 2026-01-15");
        const Time::DateTime now = Time::GetLocalDateTime();
        CHECK(now.Year == 2026 && now.Month == 1 && now.Day == 15 && now.Hour == 9 && now.Minute == 30);

        DO(app->Engine, "clock set 2024-02-29T23:59:59");
        DO(app->Engine, "wait --frames 61");
        CHECK(StartsWith(ClockNow(app->Engine), S("2024-03-01T00:00:00")));
        DO(app->Engine, "assert today.text == 2024-03-01");

        FAILS(app->Engine, "clock set 2026-02-30", "invalid_arguments");
        FAILS(app->Engine, "clock set 1969-12-31T23:00", "invalid_arguments");
        FAILS(app->Engine, "clock set 2026-01-15T24:00", "invalid_arguments");
        FAILS(app->Engine, "clock set 2026-01-15 09:30", "invalid_arguments");
        FAILS(app->Engine, "clock 2026-01-15", "invalid_arguments");
        Close(app);
    }

    void ListKeepsViewportWhileAway()
    {
        Session* app = OpenApp(ListApp::Config());
        UI::ListCore::State* list = ListApp::g->List;
        ListApp::g->Shown = true;
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "wait");
        const f32 viewport = UI::ListCore::ViewportExtent(list, UI::FlexDirection::Column);
        CHECK(viewport == 200.0f);
        DO(app->Engine, "scroll list --by 0,5000 --wait");
        const f32 end = ListApp::c_rows * ListApp::c_rowHeight - viewport;
        CHECK(UI::ListCore::ScrollPixels(list, UI::FlexDirection::Column) == end);

        ListApp::g->Shown = false;
        DO(app->Engine, "wait --frames 3");
        ListApp::g->Shown = true;
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::ListCore::ViewportExtent(list, UI::FlexDirection::Column) == viewport);
        CHECK(UI::ListCore::MaxScroll(list, UI::FlexDirection::Column) == end);
        DO(app->Engine, "wait");
        CHECK(UI::ListCore::ScrollPixels(list, UI::FlexDirection::Column) == end);
        Close(app);
    }

    void ListMaxScrollBeforeLayout()
    {
        Session* app = OpenApp(ListApp::Config());
        ListApp::g->Shown = true;
        ListApp::g->RevealEnd = true;
        DO(app->Engine, "wait --frames 1");
        CHECK(ListApp::g->Max == ListApp::c_rows * ListApp::c_rowHeight - 480.0f);
        CHECK(ListApp::g->Scroll == ListApp::g->Max);
        DO(app->Engine, "wait");
        Close(app);
    }

    void FitHeightListGrowsWithoutEmptyBottom()
    {
        Session* app = OpenApp(FitListApp::Config());
        DO(app->Engine, "wait");
        CHECK(FitListApp::g->BuiltEnd == 3);

        FitListApp::g->Count = 15;
        DO(app->Engine, "wait --frames 1");
        CHECK(FitListApp::g->BuiltEnd == 15);
        DO(app->Engine, "wait");
        CHECK(FitListApp::g->BuiltEnd == 15);

        FitListApp::g->Count = 0;
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "wait");
        CHECK(FitListApp::g->BuiltEnd == 0);

        FitListApp::g->Count = 15;
        DO(app->Engine, "wait --frames 1");
        CHECK(FitListApp::g->BuiltEnd == 15);

        // Large jump on a MaxHeight-capped FitHeight list must stay virtualized (never materialize all rows).
        FitListApp::g->ListMaxHeight = 300;
        FitListApp::g->Count = 3;
        DO(app->Engine, "wait");
        CHECK(FitListApp::g->BuiltEnd == 3);
        FitListApp::g->Count = 10000;
        DO(app->Engine, "wait --frames 1");
        CHECK(FitListApp::g->BuiltEnd >= 10);
        CHECK(FitListApp::g->BuiltEnd < 40);
        DO(app->Engine, "wait");
        CHECK(FitListApp::g->BuiltEnd >= 10);
        CHECK(FitListApp::g->BuiltEnd < 40);
        Close(app);
    }

    void OffscreenHasNoWindow()
    {
        Session* app = Open<0>();
        DO(app->Engine, "wait --frames 1");
        CHECK(!Windowing::GetMainWindow().IsValid());
        Close(app);
    }

    void ContextIsolation()
    {
        Session* a = Open<0>();
        Session* b = Open<1>({ 400, 300 });
        DO(a->Engine, "click name");
        DO(b->Engine, "click name");
        DO(a->Engine, "type alpha --wait");
        DO(b->Engine, "type beta --wait");
        DO(a->Engine, "assert name.value == alpha");
        DO(b->Engine, "assert name.value == beta");
        DO(a->Engine, "key Primary+a --wait");
        DO(a->Engine, "key Primary+c --wait");
        DO(b->Engine, "click copy --wait");
        DO(b->Engine, "key Primary+v --wait");
        DO(b->Engine, "assert copy.value == \"\"");
        DO(a->Engine, "key Primary+i --wait");
        DO(a->Engine, "assert count.text == 1");
        DO(b->Engine, "assert count.text == 0");
        Close(b);
        Close(a);

        Session* again = Open<0>();
        DO(again->Engine, "assert count.text == 0");
        DO(again->Engine, "assert name.value == \"\"");
        DO(again->Engine, "key Primary+i --wait");
        DO(again->Engine, "assert count.text == 1");
        Close(again);
    }

    void RandomInput()
    {
        u64 state = g_seed;
        printf("  seed %llu\n", (unsigned long long)state);
        auto next = [&](u32 bound)
        {
            state = state * 6364136223846793005ull + 1442695040888963407ull;
            return (u32)(state >> 33) % bound;
        };
        static const SChar* const c_keys[] = { S("tab"), S("Shift+tab"), S("enter"), S("escape"), S("space"), S("backspace"),
            S("arrow-left"), S("arrow-right"), S("arrow-up"), S("arrow-down"), S("home"), S("end"), S("Primary+a"),
            S("Primary+c"), S("Primary+v"), S("Primary+x"), S("Primary+z"), S("Primary+i"), S("x"), S("Q"), S("7") };
        static const SChar* const c_targets[] = { S("increment"), S("open_dialog"), S("name"), S("copy"), S("count"), S("root") };

        Session* app = Open<0>();
        SChar line[128];
        const u32 beforeFailures = LoopTest::g_failures;
        for (u32 i = 0; i < 400 && LoopTest::g_failures == beforeFailures; ++i)
        {
            switch (next(7))
            {
            case 0: SStr_Format(line, S("pointer move %u,%u"), next(640), next(480)); break;
            case 1: SStr_Format(line, S("pointer %s %u,%u --button %s"), next(2) ? S("down") : S("up"), next(640), next(480),
                        next(4) ? S("left") : S("right"));
                break;
            case 2: SStr_Format(line, S("key %s"), c_keys[next(sizeof(c_keys) / sizeof(c_keys[0]))]); break;
            case 3: SStr_Format(line, S("type \"r%u\""), next(1000)); break;
            case 4: SStr_Format(line, S("click %s"), c_targets[next(sizeof(c_targets) / sizeof(c_targets[0]))]); break;
            case 5: SStr_Format(line, S("scroll root --by 0,%d"), (i32)next(400) - 200); break;
            default: SStr_Format(line, S("wait --frames %u"), 1 + next(5)); break;
            }
            const Json::Value& reply = Automation::Run(app->Engine, line);
            const SChar* code = Automation::ErrorCode(reply);
            if (code && Automation::IsFatal(code))
            {
                ++LoopTest::g_failures;
                printf("  FAIL %s, command %u: ", LoopTest::g_currentCase, i);
                Print(reply);
            }
        }
        DO(app->Engine, "pointer up 1,1");
        DO(app->Engine, "query --depth 1");
        Close(app);
    }

    void FeedbackHelpers()
    {
        const SArenaTemp arena = SArena_BeginScratch();
        auto initials = [&](const SChar* name, const SChar* expected)
        {
            SChar out[5];
            const u32 count = UI::Avatar::Initials(SString_FromCStr(arena.Arena, name), out);
            return count == SStr_Length(expected) && !SStr_Compare(out, expected);
        };
        CHECK(initials(S("Ada Lovelace"), S("AL")));
        CHECK(initials(S("  grace   brewster hopper "), S("GH")));
        CHECK(initials(S("linus"), S("L")));
        CHECK(initials(S("   "), S("")));
        CHECK(initials(S("\u00e9mile zola"), S("\u00c9Z")));
        CHECK(initials(S("\U0001F600 smile"), S("\U0001F600S")));
        SArena_EndScratch(arena);

        auto add = [](UI::TagInput::State* state, const SChar* text) { return UI::TagInput::Add(state, text, SStr_Length(text)); };
        auto is = [](UI::TagInput::State* state, u32 index, const SChar* text) { return !SStr_Compare(SString_Cstr(UI::TagInput::Get(state, index)), text); };
        UI::TagInput::State* tags = UI::TagInput::MakeState(3, 5);
        CHECK(add(tags, S("  ui ")) && is(tags, 0, S("ui")));
        CHECK(!add(tags, S("UI")) && !add(tags, S("   ")));
        CHECK(UI::TagInput::Add(tags, S("UI"), 2, true));
        CHECK(add(tags, S("motion")) && is(tags, 2, S("motio")));
        CHECK(!add(tags, S("full")) && UI::TagInput::Count(tags) == 3);
        UI::TagInput::Remove(tags, 0);
        CHECK(UI::TagInput::Count(tags) == 2 && is(tags, 0, S("UI")) && is(tags, 1, S("motio")));
        CHECK(add(tags, S("again")) && is(tags, 2, S("again")));
        UI::TagInput::Clear(tags);
        CHECK(UI::TagInput::Count(tags) == 0 && add(tags, S("ui")));
        UI::TagInput::ReleaseState(tags);
    }

    template <int Instance>
    struct PasswordApp
    {
        static inline UI::TextInput::State* Secret = nullptr;
        static inline UI::TextInput::State* Plain = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Secret = UI::TextInput::MakeState(64);
            Plain = UI::TextInput::MakeState(64);
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(Secret);
            UI::TextInput::ReleaseState(Plain);
        }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            UI::TextInput::Build(S("secret"), Secret, UI::TextInput::Options{}.Password().Revealable().Width(UI::SizePixels(240)));
            UI::TextInput::Build(S("plain"), Plain, UI::TextInput::Options{}.Width(UI::SizePixels(240)));
            UI::EndContainer();
        }
    };

    bool Contains(const SChar* text, const SChar* part)
    {
        const u32 length = SStr_Length(part);
        for (; *text; ++text)
        {
            u32 i = 0;
            while (i < length && text[i] == part[i]) ++i;
            if (i == length) return true;
        }
        return false;
    }

    void PasswordMasking()
    {
        Session* app = OpenFor<PasswordApp<40>>();
        UI::TextInput::State* secret = PasswordApp<40>::Secret;

        DO(app->Engine, "type secret \"hunter2 x\" --wait");
        DO(app->Engine, "assert secret.value == \"\u2022\u2022\u2022\u2022\u2022\u2022\u2022\u2022\u2022\"");
        DO(app->Engine, "assert secret.masked == true");
        if (const Json::Value* tree = Automation::Result(DO(app->Engine, "query")))
        {
            const SArenaTemp arena = SArena_BeginScratch();
            CHECK(!Contains(Json::Serialize(arena.Arena, *tree, false), S("hunter2")));
            SArena_EndScratch(arena);
        }
        DO(app->Engine, "key Primary+arrow-left --wait");
        DO(app->Engine, "assert secret.caret == 0");
        DO(app->Engine, "key Primary+arrow-right --wait");
        DO(app->Engine, "assert secret.caret == 9");
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "key Primary+c --wait");
        DO(app->Engine, "key Primary+x --wait");
        CHECK(!SStr_Compare(SString_Cstr(UI::TextInput::Text(secret)), S("hunter2 x")));
        DO(app->Engine, "click plain --wait");
        DO(app->Engine, "key Primary+v --wait");
        DO(app->Engine, "assert plain.value == \"\"");
        DO(app->Engine, "type plain pasted --wait");
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "key Primary+c --wait");
        DO(app->Engine, "click secret --wait");
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "key Primary+v --wait");
        CHECK(!SStr_Compare(SString_Cstr(UI::TextInput::Text(secret)), S("pasted")));
        DO(app->Engine, "click __text_input_trailing_button --wait");
        DO(app->Engine, "assert secret.value == pasted");
        Close(app);
    }

    struct BeginEndMutateApp
    {
        static inline UI::TextInput::State* Field = nullptr;
        static inline UI::TextInput::State* Secret = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Field = UI::TextInput::MakeState();
            Secret = UI::TextInput::MakeState();
            UI::TextInput::SetText(Field, S("initial"), 7);
            UI::TextInput::SetText(Secret, S("secret"), 6);
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(Field);
            UI::TextInput::ReleaseState(Secret);
        }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(8));
            UI::TextInput::Begin(S("field"), Field, UI::TextInput::Options{}.Width(UI::SizePixels(200)));
            if (UI::Button::Build(S("clear_field"), SString_Literal(UI::GetArena(), S("Clear"))).Activated()) UI::TextInput::Clear(Field);
            UI::TextInput::End(Field);
            UI::TextInput::Begin(S("secret"), Secret, UI::TextInput::Options{}.Password().Width(UI::SizePixels(200)));
            if (UI::Button::Build(S("replace_secret"), SString_Literal(UI::GetArena(), S("Replace"))).Activated()) UI::TextInput::SetText(Secret, S("ab"), 2);
            UI::TextInput::End(Secret);
            UI::EndContainer();
        }
    };

    void TextInputMutatedBetweenBeginAndEnd()
    {
        Session* app = OpenFor<BeginEndMutateApp>();
        DO(app->Engine, "assert field.value == initial");
        DO(app->Engine, "assert secret.value == \"\u2022\u2022\u2022\u2022\u2022\u2022\"");
        DO(app->Engine, "click clear_field --wait");
        DO(app->Engine, "assert field.value == \"\"");
        DO(app->Engine, "click replace_secret --wait");
        DO(app->Engine, "assert secret.value == \"\u2022\u2022\"");
        Close(app);
    }

    struct EditorApp
    {
        static inline UI::TextEditor::State* Document = nullptr;
        static inline size_t BuildBytes = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Document = UI::TextEditor::MakeState();
        }

        static void Shutdown() { UI::TextEditor::ReleaseState(Document); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            const size_t before = frame->Used;
            UI::TextEditor::Build(S("document"), Document);
            BuildBytes = frame->Used - before;
            UI::EndContainer();
        }
    };

    void TextEditorLargeDocument()
    {
        Session* app = OpenFor<EditorApp>();
        UI::TextEditor::State* document = EditorApp::Document;

        constexpr u32 c_length = 256 * 1024;
        {
            const SArenaTemp arena = SArena_BeginScratch();
            auto* text = SArena_PushArrayRaw<SChar>(arena.Arena, c_length);
            for (u32 i = 0; i < c_length; ++i) text[i] = i % 64 == 63 ? u'\n' : (SChar)(u'a' + i % 26);
            UI::TextEditor::SetText(document, text, c_length);
            SArena_EndScratch(arena);
        }
        CHECK(UI::TextEditor::Selection(document).Start == 0 && UI::TextEditor::Selection(document).End == 0);
        UI::TextEditor::SelectRange(document, c_length, c_length);
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "type ! --wait");
        CHECK(EditorApp::BuildBytes < 64 * 1024);
        DO(app->Engine, "assert document.caret == 262145");
        const Json::Value* result = Automation::Result(DO(app->Engine, "query document --fields data.value"));
        const Json::Value* data = result && Json::IsArray(result) && result->ArrayValue.Count == 1
            ? Json::Get(&result->ArrayValue.Items[0], S("data")) : nullptr;
        const Json::Value* value = data ? Json::Get(data, S("value")) : nullptr;
        CHECK(value && Json::IsString(value) && value->StringValue.Length == c_length + 1
            && Json::AsString(value)[c_length - 1] == u'\n' && Json::AsString(value)[c_length] == u'!');
        UI::TextEditor::SetText(document, S("first\nsecond"), 12);
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert document.caret == 0");
        DO(app->Engine, "assert document.firstVisibleLine == 0");
        Close(app);
    }

    struct OutputApp
    {
        static constexpr u16 c_viewport = 100;
        static inline UI::TextEditor::State* Output = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Output = UI::TextEditor::MakeState();
        }

        static void Shutdown() { UI::TextEditor::ReleaseState(Output); }

        static void Build()
        {
            UI::BeginContainer(S("page"), UI::ElementOptions{}
                .Width(UI::SizeFill())
                .Height(UI::SizeFill())
                .Column()
                .Overflow(UI::Overflow::Auto));
            UI::TextEditor::Build(S("output"), Output, UI::TextEditor::Options{}
                .ReadOnly()
                .ScrollPastEnd(false)
                .Height(UI::SizePixels(c_viewport))
                .FlexShrink(0));
            UI::MakeElement(S("tail"), UI::ElementOptions{}
                .Width(UI::SizeFill())
                .Height(UI::SizePixels(2000))
                .FlexShrink(0));
            UI::EndContainer();
        }
    };

    void TextEditorStopsAtEnd()
    {
        Session* app = OpenFor<OutputApp>();
        UI::TextEditor::State* output = OutputApp::Output;

        UI::TextEditor::SetText(output, S("one\ntwo"), 7);
        DO(app->Engine, "wait --frames 2");
        const Json::Value* scrolled = ErrorDetail(FAILS(app->Engine, "scroll output --by 0,300", "blocked_target"), S("blockedBy"));
        const Json::Value* scrolledId = scrolled ? Json::Get(scrolled, S("id")) : nullptr;
        CHECK(scrolledId && Json::IsString(scrolledId) && !SStr_Compare(Json::AsString(scrolledId), S("page")));

        constexpr u32 c_lines = 40;
        constexpr u32 c_capacity = c_lines * 8;
        SChar text[c_capacity] = {};
        u32 length = 0;
        for (u32 i = 0; i < c_lines; ++i)
            length += SStr_Format(text + length, c_capacity - length, i + 1 < c_lines ? S("line %u\n") : S("line %u"), i);
        UI::TextEditor::SetText(output, text, length);
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "scroll output --by 0,10000 --wait");
        DO(app->Engine, "assert page.scroll.y == 0");
        const UI::TextEditor::ViewportInfo view = UI::TextEditor::Viewport(output);
        const f32 below = (f32)c_lines * view.LineHeight
            - ((f32)view.FirstVisibleLine * view.LineHeight + view.ScrollOffsetY);
        CHECK(view.LineHeight > 0.0f && below > 2.0f * view.LineHeight && below <= (f32)OutputApp::c_viewport);
        Close(app);
    }

    struct LongClusterApp
    {
        static constexpr u32 c_selectors = 254;
        static inline SString Long = {};
        static inline bool ShowFresh = false;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            SChar units[2 + c_selectors];
            units[0] = 0xD83D;
            units[1] = 0xDE00;
            for (u32 i = 0; i < c_selectors; ++i) units[2 + i] = 0xFE0F;
            Long = SString_Make(permanentArena, 2 + c_selectors + 1, units, 2 + c_selectors);
            ShowFresh = false;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column());
            UI::Text(S("long"), Long, UI::TextOptions{}.FontSize(24));
            if (ShowFresh) UI::Text(S("fresh"), SString_Literal(frame, S("\U0001F389")), UI::TextOptions{}.FontSize(24));
            UI::EndContainer();
        }
    };

    void ColorClusterStaysCached()
    {
        Session* app = OpenFor<LongClusterApp>({ 320, 200 });

        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "wait --frames 130");
        DO(app->Engine, "perf glyphs.rasterized == 0");

        LongClusterApp::ShowFresh = true;
        DO(app->Engine, "wait --frames 1");
        CHECK(Json::IsObject(Json::Get(Automation::Result(DO(app->Engine, "ink fresh")), S("bounds"))));
        Close(app);
    }

    struct ShapeCacheApp
    {
        static constexpr u32 c_stressCount = 1100;
        static constexpr i32 c_left = 10;
        static inline const SChar* Blocks = S("\u2588\u2588\u2588\u2588");
        static inline f32 CellWidth = 0.0f;
        static inline f32 LineHeight = 0.0f;

        static void DrawBlocks(i32 top, Color first, Color second)
        {
            const Renderer::TextSpan spans[] = {
                { .Start = 0, .Length = 2, .TextColor = first },
                { .Start = 2, .Length = 2, .TextColor = second },
            };
            Renderer::DrawString(SString_FromCStr(UI::GetArena(), Blocks), { c_left, top, c_left + 400, top + 60 }, first, spans, 2, { nullptr, 40 },
                Renderer::TextAlign::TopLeft);
        }

        static inline bool KeptShapeIntact = false;

        static u64 Checksum(const Renderer::Text::ShapedText& shaped)
        {
            u64 hash = Hash64Bytes(shaped.Glyphs, shaped.GlyphCount * (u32)sizeof(Renderer::Text::ShapedGlyph));
            hash = Hash64Bytes(shaped.Clusters, shaped.ClusterCount * (u32)sizeof(Renderer::Text::ShapedCluster), hash);
            return Hash64Bytes(shaped.CaretOffsets, (shaped.TextLength + 1) * (u32)sizeof(f32), hash);
        }

        static void Render(UI::Element*)
        {
            const Size16 size = Renderer::MeasureString(Blocks, 4, { nullptr, 40 });
            CellWidth = size.Width / 4.0f;
            LineHeight = size.Height;
            DrawBlocks(10, Color(255, 0, 0), Color(0, 0, 255));
            DrawBlocks(80, Color(0, 0, 255), Color(255, 0, 0));

            const SChar* keptText = S("Borrowed until the frame ends");
            Renderer::Text::ShapedText kept = {};
            Renderer::Text::Shape({ keptText, SStr_Length(keptText), { nullptr, 14 }, nullptr, 0 }, UI::GetArena(), &kept);
            const u64 before = Checksum(kept);

            SChar line[64];
            for (u32 i = 0; i < c_stressCount; i++)
            {
                SStr_Format(line, S("Row %u of a list long enough to be cut"), i);
                Renderer::DrawString(SString_FromCStr(UI::GetArena(), line), { c_left, 300, c_left + 60, 320 }, Color(200, 200, 200), { nullptr, 14 },
                    Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
            }

            KeptShapeIntact = kept.GlyphCount > 0 && Checksum(kept) == before;
            Renderer::Text::Release(&kept);
        }

        static void Build()
        {
            UI::MakeElement(S("canvas"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).RenderForeground(Render));
        }
    };

    void ShapeCacheFillsMidFrame()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = ShapeCacheApp::Build;
        Session* app = OpenApp(config, { 640, 480 });
        Automation::Engine* engine = app->Engine;

        DO(engine, "wait --frames 1");
        DO(engine, "perf --reset");
        DO(engine, "wait --frames 3");
        DO(engine, "perf text.cacheResets >= 2");
        CHECK(ShapeCacheApp::KeptShapeIntact);

        auto channels = [&](f32 x, f32 y, u32* red, u32* blue)
        {
            SChar command[48];
            SStr_Format(command, S("ink --at %u,%u"), (u32)x, (u32)y);
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(engine, command)), S("color"));
            const SChar* hex = color && Json::IsString(color) ? Json::AsString(color) : S("#00000000");
            auto channel = [hex](u32 at)
            {
                u32 value = 0;
                for (u32 i = at; i < at + 2; i++) value = value * 16 + (u32)(hex[i] <= u'9' ? hex[i] - u'0' : (hex[i] | 0x20) - u'a' + 10);
                return value;
            };
            *red = channel(1);
            *blue = channel(5);
        };
        const f32 firstX = ShapeCacheApp::c_left + ShapeCacheApp::CellWidth * 0.5f;
        const f32 lastX = ShapeCacheApp::c_left + ShapeCacheApp::CellWidth * 3.5f;
        u32 red = 0, blue = 0;
        channels(firstX, 10 + ShapeCacheApp::LineHeight * 0.5f, &red, &blue);
        CHECK(red > 200 && blue < 60);
        channels(lastX, 10 + ShapeCacheApp::LineHeight * 0.5f, &red, &blue);
        CHECK(blue > 200 && red < 60);
        channels(firstX, 80 + ShapeCacheApp::LineHeight * 0.5f, &red, &blue);
        CHECK(blue > 200 && red < 60);
        channels(lastX, 80 + ShapeCacheApp::LineHeight * 0.5f, &red, &blue);
        CHECK(red > 200 && blue < 60);
        Close(app);
    }

    struct ShapeShadingApp
    {
        static void Render(UI::Element*)
        {
            Renderer::FillRect({ 0, 0, 640, 480 }, Color(0, 0, 0));
            Renderer::FillEllipse(320.0f, 100.0f, 100.0f, 10.0f, Color(255, 255, 255));
            Renderer::FillGradient({ 20, 200, 620, 260 }, { Color(0, 0, 0), Color(255, 255, 255), 45.0f }, 0, 0, 0, 0);
        }

        static void Build() { UI::MakeElement(S("canvas"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).RenderForeground(Render)); }
    };

    void EllipseEdgesAndGradientAngles()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = ShapeShadingApp::Build;
        Session* app = OpenApp(config, { 640, 480 });
        DO(app->Engine, "wait --frames 2");
        auto grey = [&](u32 x, u32 y)
        {
            SChar command[48];
            SStr_Format(command, S("ink --at %u,%u"), x, y);
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(app->Engine, command)), S("color"));
            const SChar* hex = color && Json::IsString(color) ? Json::AsString(color) : S("#00000000");
            u32 value = 0;
            for (u32 i = 1; i < 3; i++) value = value * 16 + (u32)(hex[i] <= u'9' ? hex[i] - u'0' : (hex[i] | 0x20) - u'a' + 10);
            return value;
        };

        u32 partialRows = 0;
        for (u32 y = 86; y <= 94; y++)
        {
            const u32 value = grey(320, y);
            partialRows += value > 0x10 && value < 0xF0;
        }
        CHECK(partialRows >= 1);

        CHECK(grey(618, 201) > 0xD0);
        CHECK(grey(21, 258) < 0x30);
        CHECK(grey(21, 201) < 0x10);
        CHECK(grey(618, 258) > 0xF0);
        Close(app);
    }

    struct RoundedClipOpaqueApp
    {
        static void Build()
        {
            UI::BeginContainer(S("bg"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).BackgroundColor(Color(0, 0, 0)));
            {
                UI::BeginContainer(S("clip"), UI::ElementOptions{}
                                                  .Width(UI::SizePixels(400))
                                                  .Height(UI::SizePixels(400))
                                                  .Overflow(UI::Overflow::Hidden)
                                                  .BorderRadius(UI::BorderRadius(24, 0, 0, 24)));
                {
                    UI::BeginContainer(S("fill"), UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .Height(UI::SizeFill())
                                                      .BackgroundColor(Color(255, 0, 0)));
                    {
                        UI::MakeElement(S("overlay"), UI::ElementOptions{}
                                                          .Position(UI::Position::Absolute)
                                                          .Inset(UI::Inset(100, 100, UI::InsetAuto, UI::InsetAuto))
                                                          .Width(UI::SizePixels(200))
                                                          .Height(UI::SizePixels(200))
                                                          .BackgroundColor(Color(0, 0, 255, 128)));
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void RoundedClipSplitAndOpaqueFill()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = RoundedClipOpaqueApp::Build;
        Session* app = OpenApp(config, { 640, 480 });
        DO(app->Engine, "wait --frames 2");

        auto hexAt = [&](u32 x, u32 y) -> const SChar*
        {
            SChar command[48];
            SStr_Format(command, S("ink --at %u,%u"), x, y);
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(app->Engine, command)), S("color"));
            return color && Json::IsString(color) ? Json::AsString(color) : S("");
        };

        // Outside the TL and BL rounded arcs stays black; sharp TR/BR corners stay red.
        CHECK(SStr_Compare(hexAt(2, 2), S("#000000ff")) == 0);
        CHECK(SStr_Compare(hexAt(2, 397), S("#000000ff")) == 0);
        CHECK(SStr_Compare(hexAt(397, 2), S("#ff0000ff")) == 0);
        CHECK(SStr_Compare(hexAt(397, 397), S("#ff0000ff")) == 0);

        // Split boundaries and opaque interior have exact red with zero seams.
        CHECK(SStr_Compare(hexAt(50, 24), S("#ff0000ff")) == 0);
        CHECK(SStr_Compare(hexAt(50, 25), S("#ff0000ff")) == 0);
        CHECK(SStr_Compare(hexAt(50, 26), S("#ff0000ff")) == 0);
        CHECK(SStr_Compare(hexAt(50, 200), S("#ff0000ff")) == 0);
        CHECK(SStr_Compare(hexAt(50, 375), S("#ff0000ff")) == 0);

        // Translucent overlay blends over the opaque red fill (neither pure red nor pure blue).
        const SChar* blended = hexAt(200, 200);
        CHECK(SStr_Compare(blended, S("#ff0000ff")) != 0);
        CHECK(SStr_Compare(blended, S("#0000ffff")) != 0);
        CHECK(SStr_Compare(blended, S("#000000ff")) != 0);
        Close(app);
    }

    struct OutOfViewApp
    {
        static inline bool Pushed = false;
        static inline u32 Clicks = 0;

        static void Build()
        {
            UI::Element& box = UI::MakeElement(S("box"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(100)).Overflow(UI::Overflow::Hidden).BackgroundColor(Color(0, 0, 0)));
            UI::BeginParent(&box);
            UI::MakeElement(S("spacer"), UI::ElementOptions{}.Height(UI::SizePixels(Pushed ? 150 : 0)));
            UI::Element& row = UI::MakeElement(S("row"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(40)).Overflow(UI::Overflow::Hidden));
            UI::BeginParent(&row);
            UI::Element& target = UI::MakeElement(S("target"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(40)).Clickable());
            if (UI::ResultFromElement(&target).Activated()) Clicks++;
            UI::EndParent();
            UI::Element& anchor = UI::MakeElement(S("anchor"), UI::ElementOptions{}.Width(UI::SizePixels(20)).Height(UI::SizePixels(20)));
            UI::BeginParent(&anchor);
            UI::Inset inset;
            inset.Top = Pushed ? -140 : 10;
            inset.Left = 0;
            UI::MakeElement(S("badge"), UI::ElementOptions{}.Width(UI::SizePixels(40)).Height(UI::SizePixels(40)).Position(UI::Position::Absolute).Inset(inset).BackgroundColor(Color(255, 0, 0)));
            UI::EndParent();
            UI::EndParent();
        }
    };

    void OutOfViewElements()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = OutOfViewApp::Build;
        Session* app = OpenApp(config, { 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");
        DO(engine, "pointer down 100,20");
        DO(engine, "pointer up 100,20");
        CHECK(OutOfViewApp::Clicks == 1);

        OutOfViewApp::Pushed = true;
        DO(engine, "wait --frames 2");
        DO(engine, "assert badge.geometry.border.width == 40");
        const Json::Value* color = Json::Get(Automation::Result(Automation::Run(engine, S("ink --at 30,30"))), S("color"));
        CHECK(color && Json::IsString(color) && SStr_Compare(Json::AsString(color), S("#ff0000ff")) == 0);
        DO(engine, "pointer down 100,20");
        DO(engine, "pointer up 100,20");
        CHECK(OutOfViewApp::Clicks == 1);
        Close(app);
    }

    struct AbsoluteTextApp
    {
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("parent"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(100)));
            UI::Inset inset;
            inset.Top = 0;
            inset.Left = 120;
            UI::BeginContainer(S("note"), UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(inset));
            UI::Text(S("words"), SString_Literal(frame, S("alpha beta gamma delta epsilon")));
            UI::EndContainer();
            UI::EndContainer();
        }
    };

    void AbsoluteTextWrapsToRoom()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = AbsoluteTextApp::Build;
        Session* app = OpenApp(config, { 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");
        DO(engine, "assert note.geometry.border.width <= 80");
        DO(engine, "assert words.truncated == false");
        DO(engine, "assert words.geometry.border.height > 30");
        Close(app);
    }

    struct ManyElementsApp
    {
        static void Build()
        {
            UI::BeginContainer(S("many"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Overflow(UI::Overflow::Hidden));
            for (u32 i = 0; i < 70000; i++) UI::MakeElement(UI::KeyedID(S("box"), i), UI::ElementOptions{}.Height(UI::SizePixels(1)));
            UI::EndContainer();
        }
    };

    void ElementPoolHoldsManyElements()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = ManyElementsApp::Build;
        Session* app = OpenApp(config, { 640, 480 });
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "perf elements.live > 70000");
        Close(app);
    }

    struct ExpandAllApp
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
            Host::Config config = {};
            config.AppName = S("LoopUIUiTests");
            config.Initialize = Initialize;
            config.Build = Build;
            config.Shutdown = Shutdown;
            return OpenApp(config, { 640, 480 });
        }
    };

    u64 QueryNumber(Automation::Engine* engine, const SChar* line, std::initializer_list<const SChar*> path);

    void TreeExpandAllReachesUnseenNodes()
    {
        UI::TreeView::Node nodes[5] = { { 1, 0, true }, { 2, 1, true }, { 3, 2, false }, { 4, 0, true }, { 5, 4, false } };
        Session* app = ExpandAllApp::Open(nodes, 5);
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        DO(engine, "assert tree.count == 2");
        DO(engine, "click expand --wait");
        DO(engine, "assert tree.count == 5");
        DO(engine, "click close_two --wait");
        DO(engine, "assert tree.count == 4");
        {
            // Node 1 is expanded (ChevronDown), node 2 is collapsed (ChevronRight), and node 5 is a leaf.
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
        DO(engine, "assert tree.count == 2");
        DO(engine, "click expand --wait");
        DO(engine, "assert tree.count == 5");
        DO(engine, "click collapse --wait");
        DO(engine, "click open_first --wait");
        DO(engine, "assert tree.count == 4");
        DO(engine, "click close_first --wait");
        DO(engine, "assert tree.count == 2");
        Close(app);
    }

    void TreeSupportsArbitraryNodeOrder()
    {
        // Grandchild before parent, interleaved siblings, unreachable 2-cycle, and self-parent.
        UI::TreeView::Node nodes[9] = {
            { 3, 2, false }, { 5, 4, false }, { 1, 0, true }, { 2, 1, true }, { 6, 1, false },
            { 4, 0, true }, { 90, 91, true }, { 91, 90, true }, { 92, 92, true },
        };
        Session* app = ExpandAllApp::Open(nodes, 9);
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        DO(engine, "assert tree.count == 2");
        CHECK(UI::TreeView::Row(ExpandAllApp::Tree, 0).NodeID == 1 && UI::TreeView::Row(ExpandAllApp::Tree, 1).NodeID == 4);

        DO(engine, "click expand --wait");
        DO(engine, "assert tree.count == 6");
        const u64 expectedIDs[6] = { 1, 2, 3, 6, 4, 5 };
        const u8 expectedDepths[6] = { 0, 1, 2, 1, 0, 1 };
        for (i64 i = 0; i < 6; ++i)
        {
            const UI::TreeView::RowInfo row = UI::TreeView::Row(ExpandAllApp::Tree, i);
            CHECK(row.NodeID == expectedIDs[i] && row.IndentLevel == expectedDepths[i]);
        }

        DO(engine, "click collapse --wait");
        DO(engine, "click open_first --wait");
        DO(engine, "assert tree.count == 5");
        DO(engine, "click close_first --wait");
        DO(engine, "assert tree.count == 2");
        DO(engine, "click reveal --wait");
        DO(engine, "assert tree.count == 5");
        CHECK(UI::TreeView::CursorNodeID(ExpandAllApp::Tree) == 3);
        Close(app);
    }

    struct TreeColumnsApp
    {
        static inline UI::TreeView::State* Tree = nullptr;
        static inline UI::TreeView::Node Nodes[2] = {};
        static inline bool Columns = true;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Tree = UI::TreeView::MakeState();
            Nodes[0] = { 1, 0, false };
            Nodes[1] = { 2, 0, false };
            Columns = true;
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
            UI::TreeView::Begin(S("tree"), Tree, params, UI::TreeView::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(200)));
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

    // The grid's frame state points into the frame arena; a frame without columns must not reach it.
    void TreeDropsColumns()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = TreeColumnsApp::Initialize;
        config.Build = TreeColumnsApp::Build;
        config.Shutdown = TreeColumnsApp::Shutdown;
        Session* app = OpenApp(config, { 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        DO(engine, "assert __col_hdr:1");
        DO(engine, "click drop_columns --wait");
        DO(engine, "wait --frames 3");
        DO(engine, "assert __col_hdr:1 missing");
        DO(engine, "assert tree.count == 2");
        Close(app);
    }

    struct LargeDocumentApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;

        static void Initialize(SArena*, SArena* frameArena, const SChar*)
        {
            Editor = UI::TextEditor::MakeState();
            constexpr u32 c_lines = 5000;
            constexpr u32 c_lineCapacity = 16;
            SChar* text = SArena_PushArrayRaw<SChar>(frameArena, (size_t)c_lines * c_lineCapacity);
            u32 length = 0;
            for (u32 i = 0; i < c_lines; i++) length += SStr_Format(text + length, c_lineCapacity, S("line %u\n"), i);
            UI::TextEditor::SetText(Editor, text, length);
        }

        static void Shutdown() { UI::TextEditor::ReleaseState(Editor); }

        static void Build()
        {
            UI::TextEditor::Build(S("editor"), Editor, UI::TextEditor::Options{}.Width(UI::SizePixels(400)).Height(UI::SizePixels(300)));
        }
    };

    // Laying out a document holds one paragraph's analysis at a time, not an arena per paragraph,
    // and the runs it keeps take reservations sized to them.
    void LargeDocumentHoldsFewArenas()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = LargeDocumentApp::Initialize;
        config.Build = LargeDocumentApp::Build;
        config.Shutdown = LargeDocumentApp::Shutdown;
        const auto runReserve = []
        {
            size_t total = 0;
            SArena_ForEachLive(
                [](const SArenaStats& stats, void* user)
                {
                    if (stats.Name && !strcmp(stats.Name, "text run")) *(size_t*)user += stats.Reserved;
                },
                &total);
            return total;
        };
        const size_t reservedBefore = runReserve();
        SArena_TakePeakLiveCount();
        Session* app = OpenApp(config, { 640, 480 });
        DO(app->Engine, "wait");
        DO(app->Engine, "assert editor");
        const u32 peak = SArena_TakePeakLiveCount();
        const u32 live = SArena_LiveCount();
        CHECK(peak < live + 100);
        if (peak >= live + 100) printf("  %u arenas were live at once laying out 5000 lines, %u after\n", peak, live);
        const size_t reserved = runReserve() - reservedBefore;
        CHECK(reserved < (2ull << 30));
        Close(app);
    }

    struct FontEditorApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline bool Narrow = false;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Editor = UI::TextEditor::MakeState();
            Narrow = false;
            const SChar* text = S("A paragraph long enough to wrap differently at two widths, in a font the editor names.\nAnd a second one.");
            UI::TextEditor::SetText(Editor, text, SStr_Length(text));
        }

        static void Shutdown() { UI::TextEditor::ReleaseState(Editor); }

        static void Build()
        {
            static const Font::Family editorFamily = Font::FamilyOf(S("Consolas"));
            if (UI::Button::Build(S("narrow"), SString_Literal(UI::GetArena(), S("Narrow"))).Activated()) Narrow = !Narrow;
            UI::TextEditor::Build(S("editor"), Editor,
                UI::TextEditor::Options{}.Width(UI::SizePixels(Narrow ? 160 : 400)).Height(UI::SizePixels(300)).FontFamily(editorFamily));
        }
    };

    void EditorKeepsItsFontAcrossLayouts()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = FontEditorApp::Initialize;
        config.Build = FontEditorApp::Build;
        config.Shutdown = FontEditorApp::Shutdown;
        Session* app = OpenApp(config, { 640, 480 });
        DO(app->Engine, "wait");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "wait --frames 3");
        DO(app->Engine, "perf text.requests == 0");
        DO(app->Engine, "click narrow --wait");
        DO(app->Engine, "click narrow --wait");
        DO(app->Engine, "perf text.requests == 0");
        Close(app);
    }
    struct PreparedRangeApp
    {
        static inline SArena* Arena = nullptr;
        static inline bool Done = false;
        static inline bool Kept = false;

        static void Build()
        {
            if (Done) return;
            Done = true;
            Arena = SArena_Create({ .Name = "prepared ranges" });
            UI::TextCore::State* state = UI::TextCore::MakeState();
            UI::TextCore::SetText(state, S("prepared"), 8);
            const UI::TextCore::Layout* layout = UI::TextCore::ResolveLayout(state, UI::GetArena(), 0.0f, { nullptr, 14 });
            UI::TextCore::PreparedLines prepared = {};
            UI::TextCore::PrepareLines(layout, 0, layout ? layout->LineCount : 0, &prepared, Arena);
            UI::TextCore::ShapedRange before = {};
            const bool hadRange = UI::TextCore::GetShapedRange(layout, 0, &prepared, &before);
            const f32 width = hadRange && before.Text ? UI::TextCore::Measure(*before.Text, 0, 8) : 0.0f;
            UI::TextCore::ReleaseState(state);
            // Releasing the state let its layout go, but the prepared lines keep the run alive.
            UI::TextCore::ShapedRange after = {};
            Kept = hadRange && UI::TextCore::GetShapedRange(layout, 0, &prepared, &after)
                && after.Text == before.Text && width > 0.0f && UI::TextCore::Measure(*after.Text, 0, 8) == width
                && SStr_Compare(UI::TextCore::RunText(*after.Text), S("prepared")) == 0;
            UI::TextCore::ReleasePreparedLines(&prepared);
            SArena_Release(Arena);
            Arena = nullptr;
        }
    };

    // A prepared range lives in the caller's arena and keeps its run alive past the state that
    // shaped it, until ReleasePreparedRange.
    void PreparedRangeOutlivesItsState()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = PreparedRangeApp::Build;
        PreparedRangeApp::Done = false;
        PreparedRangeApp::Kept = false;
        Session* app = OpenApp(config, { 640, 480 });
        DO(app->Engine, "wait");
        CHECK(PreparedRangeApp::Done && PreparedRangeApp::Kept);
        Close(app);
    }
    struct ReusedLinesApp
    {
        static inline bool Done = false;
        static inline bool Matched = false;

        static bool SameLines(const UI::TextCore::Layout* a, const UI::TextCore::Layout* b)
        {
            if (!a || !b || a->LineCount != b->LineCount) return false;
            for (u32 i = 0; i < a->LineCount; i++)
            {
                const UI::TextCore::Line& x = a->Lines[i];
                const UI::TextCore::Line& y = b->Lines[i];
                if (x.Start != y.Start || x.Length != y.Length || x.ParagraphIndex != y.ParagraphIndex) return false;
            }
            return true;
        }

        static void Build()
        {
            if (Done) return;
            Done = true;
            const SArenaTemp scratch = SArena_BeginScratch();
            UI::TextCore::State* kept = UI::TextCore::MakeState();
            const SChar* texts[] = {
                S("first paragraph wraps over a few lines here\nsecond one wraps as well, more than once\nthird"),
                S("XX first paragraph wraps over a few lines here\nsecond one wraps as well, more than once\nthird"),
                S("XX first\nsecond one wraps as well, more than once\nthird"),
                S("XX first\nsecond one wraps as well, more than once\nthird and a new tail that wraps too"),
                S("first\nsecond one wraps as well, more than once\nthird and a new tail that wraps too"),
            };
            Matched = true;
            for (const SChar* text : texts)
            {
                // The kept state rebuilds from its previous layout, reusing unchanged paragraphs' lines.
                UI::TextCore::SetText(kept, text, SStr_Length(text));
                const UI::TextCore::Layout* reused = UI::TextCore::ResolveLayout(kept, scratch.Arena, 90.0f, { nullptr, 14 });
                UI::TextCore::State* fresh = UI::TextCore::MakeState();
                UI::TextCore::SetText(fresh, text, SStr_Length(text));
                const UI::TextCore::Layout* expected = UI::TextCore::ResolveLayout(fresh, scratch.Arena, 90.0f, { nullptr, 14 });
                Matched = Matched && expected->LineCount > 3 && SameLines(reused, expected);
                UI::TextCore::ReleaseState(fresh);
            }

            const Renderer::Text::StyleSpan spans[] = { { 50, 12, { nullptr, 30, Renderer::FontStyle_None } } };
            for (const SChar* text : texts)
            {
                UI::TextCore::SetText(kept, text, SStr_Length(text));
                const UI::TextCore::Layout* reused = UI::TextCore::ResolveLayout(kept, scratch.Arena, 90.0f, { nullptr, 14 }, spans, 1);
                UI::TextCore::State* fresh = UI::TextCore::MakeState();
                UI::TextCore::SetText(fresh, text, SStr_Length(text));
                const UI::TextCore::Layout* expected = UI::TextCore::ResolveLayout(fresh, scratch.Arena, 90.0f, { nullptr, 14 }, spans, 1);
                bool sameWidths = SameLines(reused, expected);
                for (u32 i = 0; sameWidths && i < expected->LineCount; i++)
                    sameWidths = fabsf(reused->Lines[i].Width - expected->Lines[i].Width) < 0.01f;
                Matched = Matched && sameWidths;
                UI::TextCore::ReleaseState(fresh);
            }
            UI::TextCore::ReleaseState(kept);
            SArena_EndScratch(scratch);
        }
    };

    // Paragraphs an edit leaves alone keep their wrapped lines, wherever the edit moves them.
    void ReusedLinesFollowTheirParagraphs()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = ReusedLinesApp::Build;
        ReusedLinesApp::Done = false;
        ReusedLinesApp::Matched = false;
        Session* app = OpenApp(config, { 640, 480 });
        DO(app->Engine, "wait");
        CHECK(ReusedLinesApp::Done && ReusedLinesApp::Matched);
        Close(app);
    }
    struct GrowingLayoutApp
    {
        static inline bool Done = false;
        static inline bool Grew = false;

        static void Build()
        {
            if (Done) return;
            Done = true;
            constexpr u32 c_lines = 800000;
            const SArenaTemp arena = SArena_BeginScratch();
            const SArenaTemp scratch = SArena_BeginScratch(arena.Arena);
            SChar* breaks = SArena_PushArrayRaw<SChar>(arena.Arena, c_lines);
            for (u32 i = 0; i < c_lines; i++) breaks[i] = '\n';
            UI::TextCore::State* state = UI::TextCore::MakeState();
            UI::TextCore::SetText(state, S("a"), 1);
            const u32 small = UI::TextCore::ResolveLayout(state, scratch.Arena, 400.0f, { nullptr, 14 })->LineCount;
            // Its layout now needs more than a small state reserves, so the next half is made bigger.
            UI::TextCore::SetText(state, breaks, c_lines);
            const u32 large = UI::TextCore::ResolveLayout(state, scratch.Arena, 400.0f, { nullptr, 14 })->LineCount;
            UI::TextCore::SetText(state, S("b"), 1);
            const u32 again = UI::TextCore::ResolveLayout(state, scratch.Arena, 400.0f, { nullptr, 14 })->LineCount;
            Grew = small == 1 && large == c_lines + 1 && again == 1;
            UI::TextCore::ReleaseState(state);
            SArena_EndScratch(scratch);
            SArena_EndScratch(arena);
        }
    };

    // A layout's memory is reserved for its size: a state that grows past what it reserved first
    // gets a larger half rather than running out.
    void LayoutGrowsPastItsFirstReserve()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = GrowingLayoutApp::Build;
        GrowingLayoutApp::Done = false;
        GrowingLayoutApp::Grew = false;
        Session* app = OpenApp(config, { 640, 480 });
        DO(app->Engine, "wait");
        CHECK(GrowingLayoutApp::Done && GrowingLayoutApp::Grew);
        Close(app);
    }
    struct TruncatedLabelsApp
    {
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("labels"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().FlexWrap());
            for (u32 i = 0; i < 6000; i++)
            {
                const SChar text[] = { (SChar)('a' + i % 26), (SChar)('a' + i / 26 % 26), (SChar)('a' + i / 676 % 26), 0 };
                UI::Text(UI::KeyedID(S("label"), i), SString_FromCStr(frame, text),
                    UI::TextOptions{}.Width(UI::SizePixels(14)).TextOverflow(Renderer::TextOverflow::Ellipsis).TextWrap(UI::TextWrap::NoWrap));
            }
            UI::EndContainer();
        }
    };

    // A label's ellipsis, cluster order and the label index are live, not garbage: counting them
    // as garbage dropped every label's shaping once a few thousand labels were truncated.
    void TruncatedLabelsKeepTheirShapes()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = TruncatedLabelsApp::Build;
        Session* app = OpenApp(config, { 1600, 1000 });
        DO(app->Engine, "wait");
        DO(app->Engine, "assert label:0.truncated == true");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "wait --frames 3");
        DO(app->Engine, "perf text.shaped == 0");
        Close(app);
    }

    struct ChangingLabelsApp
    {
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("labels"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().FlexWrap());
            for (u32 i = 0; i < 2000; i++)
            {
                SChar text[32];
                SStr_Format(text, S("%u.%u"), i, UI::GetCurrentFrame());
                UI::Text(UI::KeyedID(S("label"), i), SString_FromCStr(frame, text));
            }
            UI::EndContainer();
        }
    };

    // Labels whose text changes every frame leave their old runs as garbage, which is reclaimed.
    void ChangingLabelsStayBounded()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = ChangingLabelsApp::Build;
        Session* app = OpenApp(config, { 1600, 1000 });
        const auto committed = [app]
        {
            const Json::Value* report = Automation::Result(DO(app->Engine, "perf"));
            const Json::Value* memory = report ? Json::Get(report, S("memory")) : nullptr;
            const Json::Value* value = memory ? Json::Get(memory, S("committed")) : nullptr;
            return value ? Json::AsUInt(value) : UINT64_MAX;
        };
        DO(app->Engine, "wait --frames 10");
        const u64 before = committed();
        DO(app->Engine, "wait --frames 300");
        const u64 after = committed();
        CHECK(before != UINT64_MAX && after < before + (64ull << 20));
        if (after >= before + (64ull << 20)) printf("  arenas grew from %llu MB to %llu MB\n", before >> 20, after >> 20);
        Close(app);
    }

    struct HiddenLabelsApp
    {
        static inline bool Show = true;

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("labels"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().FlexWrap());
            if (UI::Button::Build(S("toggle"), SString_Literal(frame, S("Toggle"))).MouseClicked(Input::PointerButton::Left)) Show = !Show;
            if (Show)
            {
                for (u32 i = 0; i < 6000; i++)
                {
                    const SChar text[] = { (SChar)('a' + i % 26), (SChar)('a' + i / 26 % 26), (SChar)('a' + i / 676 % 26), 0 };
                    UI::Text(UI::KeyedID(S("label"), i), SString_FromCStr(frame, text));
                }
            }
            UI::EndContainer();
        }
    };

    // Hiding a view briefly (tab switch, search filter) should not evict its cached label shapes.
    void HiddenLabelsKeepTheirShapes()
    {
        HiddenLabelsApp::Show = true;
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = HiddenLabelsApp::Build;
        Session* app = OpenApp(config, { 1600, 1000 });
        DO(app->Engine, "wait");
        DO(app->Engine, "click toggle");
        DO(app->Engine, "wait --frames 5");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "click toggle");
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "perf text.shaped == 0");
        Close(app);
    }

    struct HiddenTriggerApp
    {
        static inline UI::ComboBox::State* Combo = nullptr;
        static inline u32 OpenFrames = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Combo = UI::ComboBox::MakeState();
            OpenFrames = 0;
        }

        static void Shutdown() { UI::ComboBox::ReleaseState(Combo); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            if (OpenFrames < 2)
            {
                UI::ComboBox::BuildTrigger(S("combo"), Combo, { .ItemCount = 3 },
                    UI::ComboBox::TriggerOptions{}.SelectedLabel(SString_Literal(frame, S("Apple"))));
            }
            if (UI::ComboBox::IsOpen(Combo)) OpenFrames++;
            UI::ComboBox::Begin(S("combo_popup"), Combo);
            if (UI::ComboBox::AcceptsContent(Combo))
            {
                for (i64 i = UI::ComboBox::FirstVisibleRow(Combo); i < UI::ComboBox::LastVisibleRow(Combo) && i < 3; i++)
                    UI::ComboBox::BuildItem(Combo, i, SString_Literal(frame, S("Fruit")));
            }
            UI::ComboBox::End(Combo);
        }
    };

    // An open combo box whose trigger stops being built must not keep using that frame's label and
    // trigger, which were frame memory.
    void ComboBoxLosesTrigger()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = HiddenTriggerApp::Initialize;
        config.Build = HiddenTriggerApp::Build;
        config.Shutdown = HiddenTriggerApp::Shutdown;
        Session* app = OpenApp(config, { 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        DO(engine, "click combo --wait");
        DO(engine, "wait --frames 4");
        DO(engine, "assert combo missing");
        CHECK(UI::ComboBox::FilteredCount(HiddenTriggerApp::Combo) == 0);
        CHECK(UI::ComboBox::ItemIndex(HiddenTriggerApp::Combo, 0) == -1);
        CHECK(UI::ComboBox::CursorIndex(HiddenTriggerApp::Combo) == -1);
        DO(engine, "query --type flyout");
        Close(app);
    }

    template <int Instance>
    struct OverlayTestApp
    {
        struct State
        {
            UI::Toast::State* Toasts = nullptr;
            UI::Sheet::State* Locked = nullptr;
            u32 Shown = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->Toasts = UI::Toast::MakeState(2);
            g->Locked = UI::Sheet::MakeState();
        }

        static void Shutdown()
        {
            UI::Toast::ReleaseState(g->Toasts);
            UI::Sheet::ReleaseState(g->Locked);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            {
                if (UI::Button::Build(S("show"), SString_Literal(frame, S("Show toast"))).Activated())
                {
                    SChar title[160];
                    u32 length = SStr_Format(title, S("Toast %u"), ++g->Shown);
                    if (g->Shown == 3)
                    {
                        while (length < 150) title[length++] = u'x';
                        title[length] = 0;
                    }
                    UI::Toast::Params params = {};
                    params.Title = SString_FromCStr(frame, title);
                    params.DurationMs = 0;
                    UI::Toast::Show(g->Toasts, params);
                }
                if (UI::Button::Build(S("open_locked"), SString_Literal(frame, S("Open sheet"))).Activated()) UI::Sheet::Open(g->Locked);
            }
            UI::EndContainer();
            UI::Sheet::Begin(S("locked"), g->Locked, UI::Sheet::Options{}.Title(S("Locked")).Dismissable(false));
            if (UI::Sheet::AcceptsContent(g->Locked))
            {
                if (UI::Button::Build(S("done"), SString_Literal(frame, S("Done"))).Activated()) UI::Sheet::Close(g->Locked);
            }
            UI::Sheet::End(g->Locked);
            UI::Toast::Build(S("toasts"), g->Toasts);
        }

        static Session* Open() { return OpenFor<OverlayTestApp<Instance>>(); }
    };

    void ToastStackAndLockedSheet()
    {
        Session* app = OverlayTestApp<50>::Open();
        DO(app->Engine, "click show --wait");
        DO(app->Engine, "click show --wait");
        DO(app->Engine, "click show --wait");
        DO(app->Engine, "assert toasts.count == 2");
        DO(app->Engine, "assert toast:1 missing");
        DO(app->Engine, "assert toast:2.title == \"Toast 2\"");
        SChar truncated[192];
        u32 length = SStr_Format(truncated, S("assert toast:3.title == \"Toast 3"));
        for (u32 i = 0; i < 127 - 7; ++i) truncated[length++] = u'x';
        truncated[length++] = u'"';
        truncated[length] = 0;
        Do(app->Engine, truncated, __LINE__);
        DO(app->Engine, "click toast_close:3 --wait");
        DO(app->Engine, "assert toasts.count == 1");

        DO(app->Engine, "click open_locked --wait");
        DO(app->Engine, "key escape --wait");
        DO(app->Engine, "pointer down 20,100");
        DO(app->Engine, "pointer up 20,100");
        DO(app->Engine, "wait");
        DO(app->Engine, "assert locked.open == true");
        DO(app->Engine, "click done --wait");
        DO(app->Engine, "assert locked missing");
        Close(app);
    }

    template <int Instance>
    struct LayoutTestApp
    {
        static inline UI::Accordion::State* Multi = nullptr;
        static inline UI::Accordion::State* Single = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Multi = UI::Accordion::MakeState();
            Single = UI::Accordion::MakeState();
            UI::Accordion::SetExpanded(Multi, 1, true);
            UI::Accordion::SetExpanded(Multi, 2, true);
            UI::Accordion::SetExpanded(Single, 3, true);
            UI::Accordion::SetExpanded(Single, 4, true);
        }

        static void Shutdown()
        {
            UI::Accordion::ReleaseState(Multi);
            UI::Accordion::ReleaseState(Single);
        }

        static void BuildAccordion(const SChar* id, UI::Accordion::State* state, u64 firstKey, const UI::Accordion::Options& options)
        {
            SArena* frame = UI::GetArena();
            UI::Accordion::Begin(id, state, options);
            for (u64 key = firstKey; key < firstKey + 2; ++key)
            {
                UI::Accordion::BeginItem(state, key);
                UI::Accordion::BuildHeader(state, SString_Literal(frame, S("Section")));
                if (UI::Accordion::AcceptsContent(state)) UI::Text(S("body"), SString_Literal(frame, S("Body")));
                UI::Accordion::EndItem(state);
            }
            UI::Accordion::End(state);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            {
                BuildAccordion(S("multi"), Multi, 1, UI::Accordion::Options{}.AllowMultiple());
                BuildAccordion(S("single"), Single, 3, {});

                UI::StatusBar::Begin(S("small_bar"));
                UI::StatusBar::BuildItem(S("small_item"), SString_Literal(frame, S("Item")));
                UI::StatusBar::Text(S("ellipsized"), SString_Literal(frame, S("Status")));
                UI::StatusBar::Text(S("clipped"), SString_Literal(frame, S("Status")), UI::TextOptions{}.TextOverflow(Renderer::TextOverflow::Hidden));
                UI::StatusBar::End();

                UI::StatusBar::Begin(S("large_bar"), UI::StatusBar::Options{}.Size(UI::ComponentSize::Large));
                UI::StatusBar::BuildItem(S("large_item"), SString_Literal(frame, S("Item")));
                UI::StatusBar::End();

                UI::BeginContainer(S("tall_view"), UI::ElementOptions{}.Width(UI::SizePixels(100)).Height(UI::SizePixels(40)).FlexShrink(0).Overflow(UI::Overflow::Scroll));
                UI::BeginContainer(S("tall"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFit()).Column().Reverse());
                for (const SChar* id : { S("tall_first"), S("tall_second") })
                {
                    UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizePixels(10)).Height(UI::SizePixels(40000)).FlexShrink(0));
                    UI::EndContainer();
                }
                UI::EndContainer();
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    u64 QueryNumber(Automation::Engine* engine, const SChar* line, std::initializer_list<const SChar*> path)
    {
        const Json::Value* result = Automation::Result(Automation::Run(engine, line));
        if (!result || !Json::IsArray(result) || result->ArrayValue.Count != 1) return UINT64_MAX;
        const Json::Value* value = &result->ArrayValue.Items[0];
        for (const SChar* key : path) value = value ? Json::Get(value, key) : nullptr;
        return value ? Json::AsUInt(value) : 0;
    }

    u64 QueryBorderDim(Automation::Engine* engine, const SChar* id, const SChar* dim)
    {
        SChar cmd[128];
        SStr_Format(cmd, S("query %s --fields geometry.border"), id);
        return QueryNumber(engine, cmd, { S("geometry"), S("border"), dim });
    }

    bool FrameBoxesEqual(Automation::Engine* engine, const Image::Pixels& frame, const SChar* aId, const SChar* bId)
    {
        const u64 ax = QueryBorderDim(engine, aId, S("x")), ay = QueryBorderDim(engine, aId, S("y"));
        const u64 aw = QueryBorderDim(engine, aId, S("width")), ah = QueryBorderDim(engine, aId, S("height"));
        const u64 bx = QueryBorderDim(engine, bId, S("x")), by = QueryBorderDim(engine, bId, S("y"));
        const u64 bw = QueryBorderDim(engine, bId, S("width")), bh = QueryBorderDim(engine, bId, S("height"));
        if (aw != bw || ah != bh) return false;
        for (u64 dy = 0; dy < ah; ++dy)
        {
            const byte* ra = frame.Data + (ay + dy) * frame.Stride + ax * 4;
            const byte* rb = frame.Data + (by + dy) * frame.Stride + bx * 4;
            if (memcmp(ra, rb, (size_t)aw * 4) != 0) return false;
        }
        return true;
    }

    bool RenderedBoxesEqual(Session* app, const SChar* aId, const SChar* bId)
    {
        const SArenaTemp pixels = SArena_BeginScratch();
        const Image::Pixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
        const bool equal = FrameBoxesEqual(app->Engine, frame, aId, bId);
        SArena_EndScratch(pixels);
        return equal;
    }

    template <int Instance>
    struct CustomToastTestApp
    {
        struct State
        {
            UI::Toast::State* Toasts = nullptr;
            u32 Dismissed = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->Toasts = UI::Toast::MakeState(4);
        }

        static void Shutdown() { UI::Toast::ReleaseState(g->Toasts); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(16)));
            if (UI::Button::Build(S("show"), SString_Literal(frame, S("Show"))).Activated())
            {
                UI::Toast::Params params = {};
                params.Title = SString_Literal(frame, S("Copied"));
                params.Kind = UI::Toast::Kind::Success;
                params.DurationMs = 200;
                UI::Toast::Show(g->Toasts, params);
            }
            UI::EndContainer();

            UI::Toast::Begin(S("toasts"), g->Toasts,
                UI::Toast::Options{}
                    .Width(UI::SizeFit())
                    .AlignItems(UI::AlignItems::Center)
                    .Gap(UI::Sp(UI::Theme::Spacing::S))
                    .WindowMargins(Edges(10, 40, 60, 20)));
            for (u32 i = 0; i < UI::Toast::VisibleItemCount(g->Toasts); ++i)
            {
                UI::Toast::Item item;
                UI::Toast::BeginItem(g->Toasts, i, &item);
                UI::Text(S("custom_title"), item.Title);
                if (UI::Button::Build(UI::KeyedID(S("custom_close"), item.Handle.Value), SString_Literal(frame, S("OK")), UI::Button::Options{}.Ghost().Small())
                        .Activated()
                    && !item.Leaving)
                {
                    ++g->Dismissed;
                    UI::Toast::Dismiss(g->Toasts, item.Handle);
                }
                UI::Toast::EndItem(g->Toasts);
            }
            UI::Toast::End(g->Toasts);
        }
    };

    void ToastWindowMarginsAndCustomItems()
    {
        Session* app = OpenFor<CustomToastTestApp<51>>({ 640, 480 }, false);
        DO(app->Engine, "click show --wait");
        DO(app->Engine, "assert toasts.count == 1");
        DO(app->Engine, "assert toast:1.title == Copied");
        DO(app->Engine, "assert toast:1.kind == success");
        DO(app->Engine, "assert custom_title.text == Copied");

        const u64 x = QueryNumber(app->Engine, S("query toast:1 --fields geometry.border"), { S("geometry"), S("border"), S("x") });
        const u64 y = QueryNumber(app->Engine, S("query toast:1 --fields geometry.border"), { S("geometry"), S("border"), S("y") });
        const u64 w = QueryNumber(app->Engine, S("query toast:1 --fields geometry.border"), { S("geometry"), S("border"), S("width") });
        const u64 h = QueryNumber(app->Engine, S("query toast:1 --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(x + w == 640 - 40);
        CHECK(y + h == 480 - 60);

        DO(app->Engine, "hover toast:1");
        DO(app->Engine, "wait --frames 30");
        DO(app->Engine, "assert toasts.count == 1");

        DO(app->Engine, "click custom_close:1 --wait");
        DO(app->Engine, "assert toasts.count == 0");
        CHECK(CustomToastTestApp<51>::g->Dismissed == 1);
        Close(app);
    }

    void PerfCounts()
    {
        Session* app = Open<0>();
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "query");
        DO(app->Engine, "perf frames == 0");
        DO(app->Engine, "perf elements.built == 0");
        DO(app->Engine, "wait --frames 5");
        DO(app->Engine, "perf frames == 5");
        DO(app->Engine, "perf elements.created == 0");
        DO(app->Engine, "perf count elements.built == 5");
        DO(app->Engine, "perf count text.shaped == 0");
        DO(app->Engine, "perf root elements.built > 25");

        DO(app->Engine, "click increment --wait");
        DO(app->Engine, "perf count elements.created == 0");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "perf frames == 0");

        const Json::Value& failed = FAILS(app->Engine, "perf root elements.built > 0", "assertion_failed");
        const Json::Value* busiest = ErrorDetail(failed, S("busiest"));
        CHECK(busiest == nullptr);
        DO(app->Engine, "wait --frames 2");
        const Json::Value& counted = FAILS(app->Engine, "perf elements.built == 0", "assertion_failed");
        busiest = ErrorDetail(counted, S("busiest"));
        CHECK(busiest && Json::IsArray(busiest) && busiest->ArrayValue.Count == 5);

        const Json::Value* report = Automation::Result(DO(app->Engine, "perf --top 2 --by layout.computed"));
        const Json::Value* top = report ? Json::Get(report, S("busiest")) : nullptr;
        CHECK(top && Json::IsArray(top) && top->ArrayValue.Count == 2);
        CHECK(report && Json::Get(report, S("timings")));
        const Json::Value* scoped = Automation::Result(DO(app->Engine, "perf count"));
        CHECK(scoped && Json::Get(scoped, S("target")) && !Json::Get(scoped, S("timings")));

        const Json::Value& unknown = FAILS(app->Engine, "perf layout.compute == 0", "unknown_property");
        const Json::Value* suggestion = ErrorDetail(unknown, S("suggestion"));
        CHECK(suggestion && IsText(suggestion, S("layout.computed")));
        FAILS(app->Engine, "perf timings.cpuMs < 100", "invalid_arguments");
        FAILS(app->Engine, "perf elements contains 1", "invalid_arguments");
        FAILS(app->Engine, "perf --reset --top 2", "invalid_arguments");
        FAILS(app->Engine, "perf elements.built == 0 --top 2", "invalid_arguments");
        FAILS(app->Engine, "perf --by layout", "invalid_arguments");
        Close(app);
    }

    struct PerfStateApp
    {
        static inline UI::Accordion::State* Owned = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*) { Owned = nullptr; }

        static void Shutdown()
        {
            UI::Accordion::ReleaseState(Owned);
            Owned = nullptr;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Gap(8));
            if (UI::Button::Build(S("add"), SString_Literal(frame, S("Add"))).Activated() && !Owned)
                Owned = UI::Accordion::MakeState();
            if (UI::Button::Build(S("remove"), SString_Literal(frame, S("Remove"))).Activated() && Owned)
            {
                UI::Accordion::ReleaseState(Owned);
                Owned = nullptr;
            }
            if (Owned)
            {
                UI::Accordion::Begin(S("acc"), Owned);
                UI::Accordion::End(Owned);
            }
            UI::EndContainer();
        }
    };

    void PerfStatesAndPools()
    {
        Session* app = OpenFor<PerfStateApp>();
        DO(app->Engine, "wait");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "perf states.live == 0");
        DO(app->Engine, "perf states.change == 0");

        DO(app->Engine, "click add --wait");
        DO(app->Engine, "perf states.created == 1");
        DO(app->Engine, "perf states.released == 0");
        DO(app->Engine, "perf states.change == 1");
        DO(app->Engine, "perf states.live == 1");

        const Json::Value* report = Automation::Result(DO(app->Engine, "perf"));
        const Json::Value* memory = report ? Json::Get(report, S("memory")) : nullptr;
        CHECK(memory && Json::Get(memory, S("framePeak")) && Json::Get(memory, S("committed")) && Json::Get(memory, S("committedChange")));
        const Json::Value* pools = memory ? Json::Get(memory, S("pools")) : nullptr;
        CHECK(pools && Json::IsArray(pools) && pools->ArrayValue.Count > 0);
        bool sawStatePool = false, sawElementPool = false;
        for (u32 i = 0; pools && i < pools->ArrayValue.Count; ++i)
        {
            const Json::Value* entry = &pools->ArrayValue.Items[i];
            const Json::Value* name = Json::Get(entry, S("name"));
            const Json::Value* kind = Json::Get(entry, S("kind"));
            const Json::Value* live = Json::Get(entry, S("live"));
            const Json::Value* committed = Json::Get(entry, S("committed"));
            if (IsText(kind, S("state")) && IsText(name, S("UI::Accordion::State")) && live && Json::AsUInt(live) == 1 && committed && Json::AsUInt(committed) > 0)
                sawStatePool = true;
            if (IsText(kind, S("element")) && live && Json::AsUInt(live) > 0)
                sawElementPool = true;
        }
        CHECK(sawStatePool && sawElementPool);

        DO(app->Engine, "click remove --wait");
        DO(app->Engine, "perf states.released == 1");
        DO(app->Engine, "perf states.change == 0");
        DO(app->Engine, "perf states.live == 0");

        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "perf states.live == 0");
        Close(app);
    }

    void AccordionPresetAndStatusBar()
    {
        Session* app = OpenFor<LayoutTestApp<60>>();

        DO(app->Engine, "assert multi.expandedCount == 2");
        DO(app->Engine, "assert single.expandedCount == 1");
        DO(app->Engine, "assert __item:3.expanded == false");
        DO(app->Engine, "assert __item:4.expanded == true");
        const u64 contentBorderTop = QueryNumber(app->Engine, S("query --path root/multi/__item:1/__clip/__content --fields geometry.border"), { S("geometry"), S("border"), S("y") });
        const u64 contentInnerTop = QueryNumber(app->Engine, S("query --path root/multi/__item:1/__clip/__content --fields geometry.content"), { S("geometry"), S("content"), S("y") });
        CHECK(contentBorderTop != UINT64_MAX && contentInnerTop != UINT64_MAX && contentInnerTop > contentBorderTop);

        DO(app->Engine, "assert ellipsized.overflow == ellipsis");
        DO(app->Engine, "assert clipped.overflow == hidden");
        const u64 smallGap = QueryNumber(app->Engine, S("query small_item --fields layout.columnGap"), { S("layout"), S("columnGap") });
        const u64 largeGap = QueryNumber(app->Engine, S("query large_item --fields layout.columnGap"), { S("layout"), S("columnGap") });
        CHECK(smallGap != UINT64_MAX && largeGap != UINT64_MAX && largeGap > smallGap);

        const u64 tallTop = QueryNumber(app->Engine, S("query tall --fields geometry.border"), { S("geometry"), S("border"), S("y") });
        const u64 firstTop = QueryNumber(app->Engine, S("query tall_first --fields geometry.border"), { S("geometry"), S("border"), S("y") });
        const u64 secondTop = QueryNumber(app->Engine, S("query tall_second --fields geometry.border"), { S("geometry"), S("border"), S("y") });
        CHECK(firstTop == tallTop + 40000 && secondTop == tallTop);
        Close(app);
    }

    template <int Instance>
    struct OwnedAccordionTestApp
    {
        static inline UI::Accordion::State* Owned = nullptr;
        static inline bool Open = false;
        static inline u32 Toggles = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Owned = UI::Accordion::MakeState();
            Open = false;
            Toggles = 0;
        }

        static void Shutdown() { UI::Accordion::ReleaseState(Owned); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))));
            {
                UI::Accordion::Begin(S("owned"), Owned,
                    UI::Accordion::Options{}.Bare().AllowMultiple().Dividers(false).Instant().Content(UI::ElementOptions{}.Padding(UI::Padding(0)).Gap(0)));
                const UI::ElementOptions header = UI::ElementOptions{}.Height(UI::SizePixels(24)).MinHeight(UI::SizePixels(0)).Padding(UI::Padding(0));

                UI::Accordion::BeginItem(Owned, 1);
                CHECK(!UI::Accordion::AcceptsContent(Owned));
                UI::Accordion::BeginHeader(Owned, UI::Accordion::ItemOptions{ header }.Expanded(Open));
                UI::Text(S("owned_title"), SString_Literal(frame, S("Owned")));
                UI::Accordion::Chevron(Owned);
                UI::Accordion::EndHeader(Owned);
                CHECK(UI::Accordion::AcceptsContent(Owned) == Open);
                if (UI::Accordion::AcceptsContent(Owned)) UI::MakeElement(S("owned_body"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(40)));
                if (UI::Accordion::EndItem(Owned).Toggled)
                {
                    Open = !Open;
                    ++Toggles;
                }

                UI::Accordion::BeginItem(Owned, 2);
                UI::Accordion::BeginHeader(Owned, UI::Accordion::ItemOptions{ header }.Static());
                UI::Text(S("static_title"), SString_Literal(frame, S("Static")));
                UI::Accordion::Chevron(Owned);
                UI::Accordion::EndHeader(Owned);
                if (UI::Accordion::AcceptsContent(Owned)) UI::MakeElement(S("static_body"), UI::ElementOptions{}.Height(UI::SizePixels(40)));
                UI::Accordion::EndItem(Owned);
                UI::Accordion::End(Owned);
            }
            UI::EndContainer();
        }
    };

    void AccordionOwnedHeaders()
    {
        using App = OwnedAccordionTestApp<61>;
        Session* app = OpenFor<App>({ 640, 480 }, false);

        DO(app->Engine, "wait");
        DO(app->Engine, "assert __item:1.expanded == false");
        DO(app->Engine, "assert --path root/owned/__item:2/__header .behavior.clickable == false");
        CHECK(QueryCount(app->Engine, S("query __chevron")) == 1);
        CHECK(QueryCount(app->Engine, S("query static_body")) == 0);
        const u64 headerHeight = QueryNumber(app->Engine, S("query --path root/owned/__item:1/__header --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(headerHeight == 24);
        const u64 itemTop = QueryNumber(app->Engine, S("query __item:2 --fields geometry.border"), { S("geometry"), S("border"), S("y") });
        const u64 staticTop = QueryNumber(app->Engine, S("query --path root/owned/__item:2/__header --fields geometry.border"), { S("geometry"), S("border"), S("y") });
        CHECK(itemTop != UINT64_MAX && itemTop > 0 && itemTop == staticTop);

        DO(app->Engine, "click --path root/owned/__item:1/__header");
        u32 frames = 0;
        while (frames < 4 && QueryCount(app->Engine, S("query owned_body")) == 0)
        {
            DO(app->Engine, "wait --frames 1");
            ++frames;
        }
        CHECK(frames < 4);
        const u64 clipHeight = QueryNumber(app->Engine, S("query --path root/owned/__item:1/__clip --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(clipHeight == 40);
        DO(app->Engine, "assert __item:1.expanded == true");
        CHECK(App::Toggles == 1 && App::Open);
        CHECK(!UI::Accordion::IsExpanded(App::Owned, 1));

        FAILS(app->Engine, "click --path root/owned/__item:2/__header", "unsupported_target");
        DO(app->Engine, "wait");
        CHECK(App::Toggles == 1);
        CHECK(QueryCount(app->Engine, S("query static_body")) == 0);
        Close(app);
    }

    template <int Instance>
    struct NestedAccordionTestApp
    {
        static inline UI::Accordion::State* Outer = nullptr;
        static inline UI::Accordion::State* Inner = nullptr;
        static inline UI::TextInput::State* Field = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Outer = UI::Accordion::MakeState();
            Inner = UI::Accordion::MakeState();
            Field = UI::TextInput::MakeState(64);
            UI::Accordion::SetExpanded(Outer, 1, true);
        }

        static void Shutdown()
        {
            UI::Accordion::ReleaseState(Outer);
            UI::Accordion::ReleaseState(Inner);
            UI::TextInput::ReleaseState(Field);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            UI::Accordion::Begin(S("outer"), Outer, UI::Accordion::Options{}.Bare().Instant());
            UI::Accordion::BeginItem(Outer, 1);
            UI::Accordion::BuildHeader(Outer, SString_Literal(frame, S("Group")));
            if (UI::Accordion::AcceptsContent(Outer))
            {
                UI::Accordion::Begin(S("inner"), Inner, UI::Accordion::Options{}.Bare().Instant());
                UI::Accordion::BeginItem(Inner, 2);
                UI::Accordion::BuildHeader(Inner, SString_Literal(frame, S("Tool")));
                if (UI::Accordion::AcceptsContent(Inner))
                {
                    UI::MakeElement(S("inner_body"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(40)));
                }
                UI::Accordion::EndItem(Inner);
                UI::Accordion::End(Inner);
            }
            UI::Accordion::EndItem(Outer);
            UI::Accordion::End(Outer);
            UI::TextInput::Build(S("field"), Field, UI::TextInput::Options{}.Width(UI::SizePixels(240)));
            UI::EndContainer();
        }
    };

    void AccordionNestedFocusLeaves()
    {
        using App = NestedAccordionTestApp<62>;
        Session* app = OpenFor<App>();

        DO(app->Engine, "wait");
        DO(app->Engine, "click --path root/outer/__item:1/__clip/__content/inner/__item:2/__header --wait");
        CHECK(QueryCount(app->Engine, S("query inner_body")) == 1);
        DO(app->Engine, "click field --wait");
        DO(app->Engine, "wait --frames 2");
        CHECK(UI::TextInput::IsFocused(App::Field));
        DO(app->Engine, "type field typed --wait");
        CHECK(!SStr_Compare(SString_Cstr(UI::TextInput::Text(App::Field)), S("typed")));
        Close(app);
    }

    template <int Instance>
    struct RailTestApp
    {
        static inline UI::Tabs::State* Rail = nullptr;
        static inline bool Collapsed = false;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Rail = UI::Tabs::MakeState();
            Collapsed = false;
        }

        static void Shutdown() { UI::Tabs::ReleaseState(Rail); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Row().Width(UI::SizeFill()).Height(UI::SizeFill()).Gap(UI::Sp(8)));
            {
                if (UI::Button::Build(S("collapse"), SString_Literal(frame, S("Collapse"))).Activated()) Collapsed = !Collapsed;
                UI::Tabs::Item items[2] = {};
                items[0].Label = SString_Literal(frame, S("Home"));
                items[0].StableID = 1;
                items[0].Icon = UI::IconId::Home;
                items[1].Label = SString_Literal(frame, S("Settings"));
                items[1].StableID = 2;
                items[1].Icon = UI::IconId::Settings;
                UI::Tabs::Begin(S("rail"), Rail,
                    UI::Tabs::Options{}.Orientation(UI::Tabs::Orientation::Vertical).Collapsed(Collapsed).AutoExpandOnHover(false));
                UI::Tabs::BuildBar(Rail, items, 2, 0);
                UI::Tabs::BeginContent(Rail, S("content"));
                UI::Tabs::EndContent(Rail);
                UI::Tabs::End(Rail);
            }
            UI::EndContainer();
        }
    };

    void RailSwapsAtMidpoint()
    {
        Session* app = OpenFor<RailTestApp<70>>({ 640, 480 }, false);

        const SChar* width = S("query __tabs_bar --fields geometry.border");
        DO(app->Engine, "wait");
        const u64 expanded = QueryNumber(app->Engine, width, { S("geometry"), S("border"), S("width") });
        CHECK(QueryCount(app->Engine, S("query __label")) == 2);
        DO(app->Engine, "click collapse");

        u64 widths[120] = {};
        bool labels[120] = {};
        u32 frames = 0;
        for (; frames < 120; ++frames)
        {
            DO(app->Engine, "wait --frames 1");
            widths[frames] = QueryNumber(app->Engine, width, { S("geometry"), S("border"), S("width") });
            labels[frames] = QueryCount(app->Engine, S("query __label")) > 0;
            if (frames && widths[frames] == widths[frames - 1] && !labels[frames]) break;
        }
        const u64 collapsed = widths[frames < 120 ? frames : 119];
        CHECK(expanded != UINT64_MAX && collapsed < expanded);
        bool labelsWhileWide = false, iconsWhileNarrowing = false;
        for (u32 i = 0; i < frames && i < 120; ++i)
        {
            const bool wide = widths[i] * 2 > expanded + collapsed;
            if (wide && labels[i]) labelsWhileWide = true;
            if (!wide && widths[i] > collapsed && !labels[i]) iconsWhileNarrowing = true;
        }
        CHECK(labelsWhileWide && iconsWhileNarrowing);
        Close(app);
    }

    template <int Instance>
    struct ScrolledRailApp
    {
        static constexpr u32 c_count = 8;
        static inline UI::Tabs::State* Rail = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*) { Rail = UI::Tabs::MakeState(); }
        static void Shutdown() { UI::Tabs::ReleaseState(Rail); }

        static void Build()
        {
            UI::Tabs::Item items[c_count] = {};
            for (u32 i = 0; i < c_count; ++i)
            {
                items[i].Label = SString_Literal(UI::GetArena(), S("Tab"));
                items[i].StableID = i + 1;
            }
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::Tabs::Begin(S("rail"), Rail, UI::Tabs::Options{}.Orientation(UI::Tabs::Orientation::Vertical).Height(UI::SizePixels(160)));
            UI::Tabs::BuildBar(Rail, items, c_count, c_count - 1);
            UI::Tabs::BeginContent(Rail, S("content"));
            UI::Tabs::EndContent(Rail);
            UI::Tabs::End(Rail);
            UI::EndContainer();
        }
    };

    void RailOutlineFollowsScroll()
    {
        using App = ScrolledRailApp<71>;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait --frames 3");
        DO(app->Engine, "wait");

        const u64 scrolled = QueryNumber(app->Engine, S("query --path root/rail/__tabs_bar/__tabs_scroll --fields scroll"), { S("scroll"), S("y") });
        CHECK(scrolled != UINT64_MAX && scrolled > 4);
        auto Border = [&](const SChar* field) { return QueryNumber(app->Engine, S("query __tabs_item:8 --fields geometry.border"), { S("geometry"), S("border"), field }); };
        const u64 x = Border(S("x")) + Border(S("width")) / 2;
        const u64 top = Border(S("y"));
        const u64 bottom = top + Border(S("height"));

        auto ColorAt = [&](u64 y)
        {
            SChar command[48];
            SStr_Format(command, S("ink --at %llu,%llu"), (unsigned long long)x, (unsigned long long)y);
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(app->Engine, command)), S("color"));
            u64 hash = 0;
            for (const SChar* c = color && Json::IsString(color) ? Json::AsString(color) : S(""); *c; ++c) hash = hash * 31 + (u64)*c;
            return hash;
        };
        const u64 inside = ColorAt(top + 4);
        CHECK(ColorAt(top) != inside);
        CHECK(ColorAt(bottom) != inside);
        CHECK(ColorAt(top + scrolled) == inside && ColorAt(bottom + scrolled) == inside);
        Close(app);
    }

    template <int Instance>
    struct GestureTestApp
    {
        static inline u32 Left = 0, Right = 0, Middle = 0, Double = 0, Triple = 0, Shifted = 0;
        static inline bool Hovered = false;
        static inline f32 Value = 0.0f;

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(16)).Gap(16));
            const UI::Button::Result target = UI::Button::Build(S("target"), SString_Literal(UI::GetArena(), S("Target")));
            Left += target.MouseClicked(Input::PointerButton::Left);
            Right += target.MouseClicked(Input::PointerButton::Right);
            Middle += target.MouseClicked(Input::PointerButton::Middle);
            Double += target.MouseDoubleClicked(Input::PointerButton::Left);
            Triple += target.MouseTripleClicked(Input::PointerButton::Left);
            Shifted += target.MouseClicked(Input::PointerButton::Left) && (target.Modifiers & ::Input::Modifier::Shift);
            Hovered = target.Hovering();
            Value = UI::Slider::Build(S("slider"), Value, UI::Slider::Options{}.Width(UI::SizePixels(200))).Value;
            UI::BeginContainer(S("marker"), UI::ElementOptions{}.Width(UI::SizePixels(10)).Height(UI::SizePixels(10)).Margin(UI::Margin(0, 0, 0, 145)));
            UI::EndContainer();
            UI::EndContainer();
        }
    };

    void PointerGestures()
    {
        using App = GestureTestApp<72>;
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = App::Build;
        Session* app = OpenApp(config);

        DO(app->Engine, "hover target");
        CHECK(App::Hovered);
        DO(app->Engine, "click target --button right");
        DO(app->Engine, "click target --button middle");
        CHECK(App::Right == 1 && App::Middle == 1 && App::Left == 0);
        DO(app->Engine, "click target --count 2");
        CHECK(App::Left == 2 && App::Double == 1 && App::Triple == 0);
        DO(app->Engine, "wait --frames 60");
        DO(app->Engine, "click target --count 3");
        CHECK(App::Double == 3 && App::Triple == 1);
        DO(app->Engine, "wait --frames 60");
        DO(app->Engine, "click target --modifiers Shift");
        CHECK(App::Shifted == 1);

        DO(app->Engine, "wait --frames 60");
        const u32 doubles = App::Double;
        DO(app->Engine, "click target --offset 2,2");
        DO(app->Engine, "click target --offset 40,2");
        CHECK(App::Double == doubles);

        const Json::Value& to = DO(app->Engine, "drag slider --to marker");
        CHECK(App::Value > 70.0f && App::Value < 85.0f);
        CHECK(Automation::Result(to) && Json::Get(Automation::Result(to), S("to")));
        DO(app->Engine, "drag slider --by -80,0");
        CHECK(App::Value < 15.0f);

        FAILS(app->Engine, "drag slider --by -5000,0", "outside_frame");
        FAILS(app->Engine, "click target --offset 4000,2", "outside_target");
        FAILS(app->Engine, "drag slider --to nowhere", "missing_target");
        FAILS(app->Engine, "drag slider", "invalid_arguments");
        FAILS(app->Engine, "drag slider --to marker --by 1,1", "invalid_arguments");
        FAILS(app->Engine, "click target --count 4", "invalid_arguments");
        FAILS(app->Engine, "hover target --button right", "invalid_arguments");
        Close(app);
    }

    template <int Instance>
    struct EngagedTestApp
    {
        static inline f32 Engaged = 0.0f;

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))));
            Engaged = UI::Button::Build(S("target"), SString_Literal(UI::GetArena(), S("Target"))).Box->State.EngagedT();
            UI::EndContainer();
        }
    };

    void EngagedHoldsThroughPress()
    {
        using App = EngagedTestApp<71>;
        Session* app = OpenFor<App>({ 640, 480 }, false);

        DO(app->Engine, "hover target --wait");
        CHECK(App::Engaged == 1.0f);
        const SChar* border = S("query target --fields geometry.border");
        const u64 x = QueryNumber(app->Engine, border, { S("geometry"), S("border"), S("x") });
        const u64 y = QueryNumber(app->Engine, border, { S("geometry"), S("border"), S("y") });
        const u64 width = QueryNumber(app->Engine, border, { S("geometry"), S("border"), S("width") });
        const u64 height = QueryNumber(app->Engine, border, { S("geometry"), S("border"), S("height") });
        CHECK(x != UINT64_MAX && y != UINT64_MAX && width != UINT64_MAX && height != UINT64_MAX);
        const unsigned long long cx = x + width / 2, cy = y + height / 2;
        SChar down[64], up[64];
        SStr_Format(down, S("pointer down %llu,%llu"), cx, cy);
        SStr_Format(up, S("pointer up %llu,%llu"), cx, cy);

        f32 lowest = 1.0f;
        for (const SChar* press : { (const SChar*)down, (const SChar*)up })
        {
            Do(app->Engine, press, __LINE__);
            for (u32 frame = 0; frame < 30; ++frame)
            {
                if (App::Engaged < lowest) lowest = App::Engaged;
                DO(app->Engine, "wait --frames 1");
            }
        }
        CHECK(lowest > 0.99f);

        DO(app->Engine, "pointer move 620,460");
        DO(app->Engine, "wait --frames 2");
        CHECK(App::Engaged > 0.0f && App::Engaged < 1.0f);
        DO(app->Engine, "wait");
        CHECK(App::Engaged == 0.0f);
        Close(app);
    }

    struct TextPartsApp
    {
        static inline bool Selectable = false;
        static inline u32 Clicks = 0;

        static void Build()
        {
            using namespace UI;
            const SString label = SString_Literal(GetArena(), S("Example"));
            const TextOptions part = TextOptions{}.Selectable().FontSize(17);
            BeginContainer(S("parts"), ElementOptions{}.Column().Gap(6));
            Card::BuildHeader(S("card"), label, {}, Card::HeaderOptions{}.Title(part));
            Checkbox::Build(S("check"), false, label, Checkbox::Options{}.Label(part));
            Toggle::Build(S("toggle"), false, label, Toggle::Options{}.Label(part));
            Button::Build(S("snap"), label, Button::Options{}.Label(TextOptions{}.PixelSnapping(false)));
            Button::Build(S("padded"), label, Button::Options{}.Label(TextOptions(part).Padding(Padding(2))));
            const TextOptions overrideLabel = TextOptions(part).FontFamily(Font::Monospace).Selectable(Selectable);
            if (Button::Build(S("button"), label, Button::Options{}.FontSize(21).Bold().Label(overrideLabel)).Activated()) ++Clicks;
            Button::Build(S("explicit_font"), label, Button::Options{}.FontFamily(Font::Monospace).FontSize(17).Bold());
            EndContainer();
        }
    };

    void TextPartOptions()
    {
        const auto defaults = UI::ElementOptions{}.KeyboardActivatable().PixelSnapping(true).Opacity(1.0f);
        const auto part = UI::ElementOptions{}.KeyboardFocusable(false).PixelSnapping(false).Opacity(0.0f).WithDefaults(defaults);
        CHECK(part.Style.PixelSnapping.Set && !part.Style.PixelSnapping.Value);
        CHECK(part.Style.Opacity.Set && part.Style.Opacity.Value == 0.0f);
        CHECK(part.Behavior.KeyboardActivatable.Set && !part.Behavior.KeyboardActivatable.Value);
        CHECK(UI::ElementOptions{}.KeyboardFocusable(false).KeyboardActivatable().WithDefaults(defaults).Behavior.KeyboardActivatable.Or(false));

        TextPartsApp::Clicks = 0;
        TextPartsApp::Selectable = false;
        Session* app = OpenFor<TextPartsApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");
        DO(engine, "assert --path parts/card/__title .data.selectable == true");
        DO(engine, "assert --path parts/check/__label .data.selectable == true");
        DO(engine, "assert --path parts/toggle/__label .data.selectable == true");
        DO(engine, "assert --path parts/padded/__label .data.selectable == true");
        const auto* parts = UI::FindChild(UI::GetRootElement(), S("parts"));
        const auto* snap = UI::FindChild(UI::FindChild(parts, S("snap")), S("__label"));
        CHECK(snap && snap->Style.PixelSnapping == 1);
        // A plain label stays inline, and label text overrides and owner font style work in both paths.
        const auto* button = UI::FindChild(parts, S("button"));
        CHECK(button && !UI::FirstChildOf(button));
        CHECK(RenderedBoxesEqual(app, S("button"), S("explicit_font")));
        DO(engine, "click button --wait");
        CHECK(TextPartsApp::Clicks == 1);
        TextPartsApp::Selectable = true;
        DO(engine, "wait --frames 2");
        DO(engine, "assert --path parts/button/__label .data.selectable == true");
        DO(engine, "assert --path parts/button/__label .fontSize == 17");
        DO(engine, "assert --path parts/button/__label .data.fontFamily == monospace");
        DO(engine, "assert --path parts/button/__label .data.style contains bold");
        DO(engine, "click --path parts/button/__label --wait");
        DO(engine, "key --action edit.selectAll");
        DO(engine, "assert --path parts/button/__label .data.selectionEnd == 7");
        CHECK(TextPartsApp::Clicks == 1);
        TextPartsApp::Selectable = false;
        DO(engine, "wait --frames 2");
        CHECK(QueryCount(engine, S("query __label --in button")) == 0);
        Close(app);
    }

    struct InheritApp
    {
        static void Initialize(SArena*, SArena*, const SChar*) {}

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            {
                UI::BeginContainer(S("styled"), UI::ElementOptions{}.FontColor(Color(0xFF0000)).FontSize(20).Bold().TextWrap(UI::TextWrap::NoWrap));
                UI::Text(S("plain"), SString_Literal(frame, S("Plain")));
                UI::Text(S("own"), SString_Literal(frame, S("Own")), UI::TextOptions{}.FontColor(Color(0x0000FF)).FontSize(12));
                UI::Text(S("underlined"), SString_Literal(frame, S("Underlined")), UI::TextOptions{}.Underline());
                UI::BeginContainer(S("inner"), UI::ElementOptions{}.FontSize(16));
                UI::Text(S("nested"), SString_Literal(frame, S("Nested")));
                UI::EndContainer();
                UI::Icon(S("glyph"), Icons::Icon(Icons::Id::Save));
                UI::Badge::Build(S("badge"), SString_Literal(frame, S("Badge")));
                UI::Card::Begin(S("card"), UI::Card::Options{}.FontColor(Color(0x00FF00)));
                UI::Text(S("in_card"), SString_Literal(frame, S("In card")));
                UI::Card::End();
                UI::EndContainer();

                UI::Text(S("outside"), SString_Literal(frame, S("Outside")));
            }
            UI::EndContainer();
        }
    };

    void TextStyleInherits()
    {
        Session* app = OpenFor<InheritApp>({ 640, 600 });
        DO(app->Engine, "wait --frames 2");

        DO(app->Engine, "assert plain.color == #ff0000ff");
        DO(app->Engine, "assert plain.fontSize == 20");
        DO(app->Engine, "assert plain.data.style contains bold");
        DO(app->Engine, "assert plain.wrap == false");

        DO(app->Engine, "assert own.color == #0000ffff");
        DO(app->Engine, "assert own.fontSize == 12");
        DO(app->Engine, "assert own.data.style contains bold");

        // Adding a paint-only decoration must not clobber inherited FontStyle.
        DO(app->Engine, "assert underlined.data.style contains bold");
        DO(app->Engine, "assert underlined.data.style contains underline");

        // FontSpec equality and hashing normalize empty family strings and unknown style bits.
        {
            const Renderer::FontSpec a = { nullptr, 14, Renderer::FontStyle_Bold };
            const Renderer::FontSpec b = { Font::FamilyOf(S("")), 14, (u8)(Renderer::FontStyle_Bold | 0xF0) };
            const Renderer::FontSpec c = { nullptr, 14, Renderer::FontStyle_Italic };
            CHECK(a == b);
            CHECK(Renderer::Text::HashFontSpec(a) == Renderer::Text::HashFontSpec(b));
            CHECK(a != c);
        }

        // FlattenSpans keeps FontStyle and Decorations independent, preserves base Italic on Bold spans, and resets on FontStyle_None.
        {
            const SArenaTemp scratch = SArena_BeginScratch();
            const UI::TextCore::SpanInput inputs[] = {
                { .Start = 0, .Length = 4, .Decorations = Renderer::TextDecoration_Underline },
                { .Start = 5, .Length = 4, .FontStyle = Renderer::FontStyle_Italic },
            };
            UI::TextCore::FlattenedSpans flat = {};
            UI::TextCore::FlattenSpans(scratch.Arena, 0, 10, { nullptr, 0, Renderer::FontStyle_Bold }, {}, inputs, 2, true, &flat);
            CHECK(flat.StyleCount == 1);
            CHECK(flat.Styles[0].Start == 5 && flat.Styles[0].Length == 4);
            CHECK(flat.Styles[0].Font.Style == Renderer::FontStyle_Italic);
            CHECK(flat.PaintCount == 1);
            CHECK(flat.Paints[0].Start == 0 && flat.Paints[0].Length == 4);
            CHECK(flat.Paints[0].Decorations.Set && flat.Paints[0].Decorations.Value == Renderer::TextDecoration_Underline);

            const UI::TextCore::SpanInput boldOnItalic[] = {
                { .Start = 0, .Length = 4, .FontStyle = Renderer::FontStyle_Bold },
                { .Start = 4, .Length = 4, .FontStyle = Renderer::FontStyle_None },
            };
            UI::TextCore::FlattenedSpans flat2 = {};
            UI::TextCore::FlattenSpans(scratch.Arena, 0, 8, { nullptr, 0, Renderer::FontStyle_Italic, Renderer::FontWeight::Bold }, {},
                boldOnItalic, 2, true, &flat2);
            CHECK(flat2.StyleCount == 1);
            CHECK(flat2.Styles[0].Start == 4 && flat2.Styles[0].Length == 4);
            CHECK(flat2.Styles[0].Font.Style == Renderer::FontStyle_None);
            CHECK(flat2.Styles[0].Font.Weight == Renderer::FontWeight::Regular);

            UI::TextCore::FlattenedSpans flat3 = {};
            UI::TextCore::FlattenSpans(scratch.Arena, 0, 4, { nullptr, 0, Renderer::FontStyle_Italic }, {}, boldOnItalic, 1, true, &flat3);
            CHECK(flat3.StyleCount == 1);
            CHECK(flat3.Styles[0].Font.Style == Renderer::FontStyle_Italic);
            CHECK(flat3.Styles[0].Font.Weight == Renderer::FontWeight::Bold);
            SArena_EndScratch(scratch);

            // Per-bit FontFeatures inheritance and Bold/Light canonicalization in ElementText.
            const UI::ElementOptions parent = UI::ElementOptions{}.TabularNums().FontWeight(Renderer::FontWeight::Light).Italic();
            const UI::ElementText merged1 = UI::TextOptions{}.SmallCaps().Text.WithDefaults(parent.Text);
            CHECK(merged1.ResolvedFontFeatures() == (Renderer::FontFeature_TabularNums | Renderer::FontFeature_SmallCaps));
            const UI::ElementText merged2 = UI::TextOptions{}.TabularNums(false).Text.WithDefaults(parent.Text);
            CHECK(merged2.ResolvedFontFeatures() == Renderer::FontFeature_None);
            const UI::ElementText merged3 = UI::TextOptions{}.FontFeatures(Renderer::FontFeature_None).Text.WithDefaults(parent.Text);
            CHECK(merged3.ResolvedFontFeatures() == Renderer::FontFeature_None);
            const Renderer::FontSpec boldChild = UI::TextOptions{}.FontStyle(Renderer::FontStyle_Bold).Text.WithDefaults(parent.Text).ToFontSpec(14);
            CHECK(boldChild.Weight == Renderer::FontWeight::Bold && boldChild.IsItalic());
        }

        DO(app->Engine, "assert nested.fontSize == 16");
        DO(app->Engine, "assert nested.color == #ff0000ff");

        DO(app->Engine, "assert glyph.color == #ff0000ff");
        DO(app->Engine, "assert glyph.fontSize == 20");

        DO(app->Engine, "assert in_card.color == #00ff00ff");
        DO(app->Engine, "assert in_card.fontSize == 20");

        const u64 themeSize = QueryNumber(app->Engine, S("query outside --fields data.fontSize"), { S("data"), S("fontSize") });
        CHECK(themeSize != UINT64_MAX && themeSize != 20);
        FAILS(app->Engine, "assert outside.color == #ff0000ff", "assertion_failed");
        CHECK(QueryNumber(app->Engine, S("query --path root/styled/badge/__label --fields data.fontSize"), { S("data"), S("fontSize") }) != 20);
        FAILS(app->Engine, "assert --path root/styled/badge/__label .color == #ff0000ff", "assertion_failed");
        Close(app);
    }

    struct FontWeightsApp
    {
        static void Initialize(SArena*, SArena*, const SChar*) {}

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).BackgroundColor(Color(0xFFFFFF)).Padding(UI::Padding(8)).Gap(4));
            {
                UI::BeginContainer(S("bold_scope"), UI::ElementOptions{}.Bold());
                UI::Text(S("bold_italic"), SString_Literal(frame, S("Bold italic")), UI::TextOptions{}.Italic());
                UI::Text(S("light_override"), SString_Literal(frame, S("Light")), UI::TextOptions{}.FontWeight(Renderer::FontWeight::Light));
                UI::Text(S("regular_override"), SString_Literal(frame, S("Regular")), UI::TextOptions{}.Bold(false));
                UI::Text(S("numeric_weight"), SString_Literal(frame, S("Numeric")), UI::TextOptions{}.FontWeight(550));
                UI::EndContainer();

                UI::BeginContainer(S("semibold_scope"), UI::ElementOptions{}.FontWeight(Renderer::FontWeight::SemiBold));
                UI::Text(S("inherited_semibold"), SString_Literal(frame, S("SemiBold")));
                UI::EndContainer();

                const SString sample = SString_Literal(frame, S("HHHMMM"));
                const auto sampleOpts = [](Renderer::FontWeight w)
                {
                    return UI::TextOptions{}
                        .Width(UI::SizePixels(220))
                        .Height(UI::SizePixels(40))
                        .FontSize(24)
                        .FontColor(Color(0x000000))
                        .FontWeight(w);
                };
                UI::Text(S("w_light"), sample, sampleOpts(Renderer::FontWeight::Light));
                UI::Text(S("w_regular"), sample, sampleOpts(Renderer::FontWeight::Regular));
                UI::Text(S("w_semibold"), sample, sampleOpts(Renderer::FontWeight::SemiBold));
                UI::Text(S("w_bold"), sample, sampleOpts(Renderer::FontWeight::Bold));
            }
            UI::EndContainer();
        }
    };

    void FontWeights()
    {
        // Canonical FontSpec equivalence, clamping, and distinct weight identity.
        {
            const Renderer::FontSpec boldByFlag = { nullptr, 14, Renderer::FontStyle_Bold };
            const Renderer::FontSpec boldByWeight = { nullptr, 14, Renderer::FontStyle_None, Renderer::FontWeight::Bold };
            const Renderer::FontSpec semiBold = { nullptr, 14, Renderer::FontStyle_None, Renderer::FontWeight::SemiBold };
            const Renderer::FontSpec clampedLow = { nullptr, 14, Renderer::FontStyle_None, (Renderer::FontWeight)10 };
            const Renderer::FontSpec clampedHigh = { nullptr, 14, Renderer::FontStyle_None, (Renderer::FontWeight)1200 };
            const Renderer::FontSpec defaultSpec = { nullptr, 14 };
            CHECK(boldByFlag == boldByWeight);
            CHECK(Renderer::Text::HashFontSpec(boldByFlag) == Renderer::Text::HashFontSpec(boldByWeight));
            CHECK(boldByFlag.ResolvedWeight() == 700 && boldByWeight.IsBold());
            CHECK(semiBold != boldByWeight && !semiBold.IsBold() && semiBold.ResolvedWeight() == 600);
            CHECK(Renderer::ClampFontWeight(10) == 100 && Renderer::ClampFontWeight(1200) == 900);
            CHECK(clampedLow.ResolvedWeight() == 100 && clampedHigh.ResolvedWeight() == 900);
            CHECK(defaultSpec.ResolvedWeight() == 400);
        }

        // FlattenSpans preserves base FontWeight when a span only adds Italic, and applies span FontWeight independently.
        {
            const SArenaTemp scratch = SArena_BeginScratch();
            const UI::TextCore::SpanInput inputs[] = {
                { .Start = 0, .Length = 4, .FontStyle = Renderer::FontStyle_Italic },
                { .Start = 5, .Length = 4, .FontWeight = Renderer::FontWeight::Black },
            };
            UI::TextCore::FlattenedSpans flat = {};
            UI::TextCore::FlattenSpans(scratch.Arena, 0, 10, { nullptr, 0, Renderer::FontStyle_None, Renderer::FontWeight::SemiBold }, {}, inputs,
                2, true, &flat);
            CHECK(flat.StyleCount == 2);
            CHECK(flat.Styles[0].Font.Style == Renderer::FontStyle_Italic && flat.Styles[0].Font.Weight == Renderer::FontWeight::SemiBold);
            CHECK(flat.Styles[1].Font.Style == Renderer::FontStyle_None && flat.Styles[1].Font.Weight == Renderer::FontWeight::Black);
            SArena_EndScratch(scratch);
        }

        Session* app = OpenFor<FontWeightsApp>({ 400, 400 });
        DO(app->Engine, "wait --frames 2");

        DO(app->Engine, "assert bold_italic.fontWeight == 700");
        DO(app->Engine, "assert bold_italic.data.style contains bold");
        DO(app->Engine, "assert bold_italic.data.style contains italic");
        DO(app->Engine, "assert light_override.fontWeight == 300");
        DO(app->Engine, "assert regular_override.fontWeight == 400");
        DO(app->Engine, "assert numeric_weight.fontWeight == 550");
        DO(app->Engine, "assert inherited_semibold.fontWeight == 600");
        FAILS(app->Engine, "assert inherited_semibold.data.style contains bold", "assertion_failed");

        // Verify the rasterized ink mass increases monotonically across Light < Regular < SemiBold < Bold.
        const SArenaTemp pixels = SArena_BeginScratch();
        const Image::Pixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
        auto inkMass = [&](const SChar* id) -> u64
        {
            SChar cmd[128];
            SStr_Format(cmd, S("query %s --fields geometry.border"), id);
            const u64 x = QueryNumber(app->Engine, cmd, { S("geometry"), S("border"), S("x") });
            const u64 y = QueryNumber(app->Engine, cmd, { S("geometry"), S("border"), S("y") });
            const u64 w = QueryNumber(app->Engine, cmd, { S("geometry"), S("border"), S("width") });
            const u64 h = QueryNumber(app->Engine, cmd, { S("geometry"), S("border"), S("height") });
            u64 mass = 0;
            for (u64 py = y; py < y + h && py < frame.Height; ++py)
            {
                const byte* row = frame.Data + py * frame.Stride;
                for (u64 px = x; px < x + w && px < frame.Width; ++px)
                    mass += (u64)(255 - row[px * 4]);
            }
            return mass;
        };
        const u64 lightMass = inkMass(S("w_light"));
        const u64 regularMass = inkMass(S("w_regular"));
        const u64 semiboldMass = inkMass(S("w_semibold"));
        const u64 boldMass = inkMass(S("w_bold"));
        CHECK(lightMass > 0);
        CHECK(lightMass < regularMass);
        CHECK(regularMass < semiboldMass);
        CHECK(semiboldMass < boldMass);
        SArena_EndScratch(pixels);

        Close(app);
    }

    struct MaxLinesApp
    {
        static void Initialize(SArena*, SArena*, const SChar*) {}

        static void Build()
        {
            SArena* frame = UI::GetArena();
            const SString prose = SString_Literal(frame,
                S("One two three four five six seven eight nine ten eleven twelve"));
            const SString hardBreaks = SString_Literal(frame, S("First\nSecond\nThird"));
            const SString emptySecond = SString_Literal(frame, S("First\n\nThird"));
            const u16 lineH = Renderer::MeasureInlineFaceMetrics({ nullptr, 14 }).LineBox.Height;

            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).BackgroundColor(Color(0xFFFFFF)).Padding(UI::Padding(8)).Gap(4));
            {
                const auto base = [] { return UI::TextOptions{}.FontSize(14).FontColor(Color(0x000000)); };
                UI::Text(S("single"), SString_Literal(frame, S("Single")), base().Width(UI::SizePixels(120)));
                UI::Text(S("clamped_2"), prose, base().Width(UI::SizePixels(120)).MaxLines(2).TextOverflow(Renderer::TextOverflow::Ellipsis));
                UI::Text(S("clamped_2_hidden"), prose, base().Width(UI::SizePixels(120)).MaxLines(2).TextOverflow(Renderer::TextOverflow::Hidden));
                UI::Text(S("height_clamped"), prose,
                    base().Width(UI::SizePixels(120)).Height(UI::SizePixels((u16)(lineH * 2))).TextOverflow(Renderer::TextOverflow::Ellipsis));
                UI::Text(S("fits_2"), SString_Literal(frame, S("Short line")),
                    base().Width(UI::SizePixels(120)).MaxLines(2).TextOverflow(Renderer::TextOverflow::Ellipsis));
                UI::Text(S("hard_2"), hardBreaks,
                    base().Width(UI::SizePixels(200)).MaxLines(2).TextOverflow(Renderer::TextOverflow::Ellipsis));
                UI::Text(S("hard_2_hidden"), hardBreaks,
                    base().Width(UI::SizePixels(200)).MaxLines(2).TextOverflow(Renderer::TextOverflow::Hidden));
                UI::Text(S("empty_2"), emptySecond,
                    base().Width(UI::SizePixels(200)).MaxLines(2).TextOverflow(Renderer::TextOverflow::Ellipsis));

                const UI::RichText::Span richSpans[] = {
                    { .Start = 0, .Length = 7, .TextColor = Color(0x0000FF) },
                    { .Start = 45, .Length = 10, .LinkId = 1u },
                };
                UI::RichText::Build(S("rich_2"), prose, richSpans, 2,
                    UI::RichText::Options{}
                        .Width(UI::SizePixels(120))
                        .FontSize(14)
                        .FontColor(Color(0x000000))
                        .MaxLines(2)
                        .TextOverflow(Renderer::TextOverflow::Ellipsis));
            }
            UI::EndContainer();
        }
    };

    void MaxLinesAndMultilineEllipsis()
    {
        Session* app = OpenFor<MaxLinesApp>({ 320, 480 });
        DO(app->Engine, "wait --frames 2");

        const u64 singleH = QueryNumber(app->Engine, S("query single --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        const u64 clampedH = QueryNumber(app->Engine, S("query clamped_2 --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        const u64 fitsH = QueryNumber(app->Engine, S("query fits_2 --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        const u64 hardH = QueryNumber(app->Engine, S("query hard_2 --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        const u64 richH = QueryNumber(app->Engine, S("query rich_2 --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(singleH > 0);
        CHECK(clampedH == singleH * 2);
        CHECK(fitsH == singleH);
        CHECK(hardH == singleH * 2);
        CHECK(richH == singleH * 2);

        DO(app->Engine, "assert clamped_2.data.maxLines == 2");
        DO(app->Engine, "assert clamped_2.data.truncated == true");
        DO(app->Engine, "assert clamped_2_hidden.data.truncated == true");
        DO(app->Engine, "assert height_clamped.data.truncated == true");
        DO(app->Engine, "assert fits_2.data.truncated == false");
        DO(app->Engine, "assert hard_2.data.truncated == true");
        DO(app->Engine, "assert empty_2.data.truncated == true");
        DO(app->Engine, "assert rich_2.data.lineCount == 2");
        DO(app->Engine, "assert rich_2.data.maxLines == 2");
        DO(app->Engine, "assert rich_2.data.truncated == true");

        // Compare rendered ink of clamped boxes to verify ellipsis placement, paragraph extension,
        // hard-break boundary preservation, empty-line ellipsis, and height-clamped parity.
        const SArenaTemp pixels = SArena_BeginScratch();
        const Image::Pixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
        auto rowInkMass = [&](const SChar* id, u64 yStart, u64 yEnd) -> u64
        {
            const u64 x = QueryBorderDim(app->Engine, id, S("x"));
            const u64 y = QueryBorderDim(app->Engine, id, S("y"));
            const u64 w = QueryBorderDim(app->Engine, id, S("width"));
            const u64 h = QueryBorderDim(app->Engine, id, S("height"));
            u64 mass = 0;
            for (u64 dy = yStart; dy < yEnd && dy < h; ++dy)
            {
                const byte* row = frame.Data + (y + dy) * frame.Stride + x * 4;
                for (u64 dx = 0; dx < w; ++dx) mass += (u64)(255 - row[dx * 4]);
            }
            return mass;
        };

        // Clamped ellipsis differs from Hidden, and height-constrained Ellipsis matches MaxLines(2).
        CHECK(!FrameBoxesEqual(app->Engine, frame, S("clamped_2"), S("clamped_2_hidden")));
        CHECK(FrameBoxesEqual(app->Engine, frame, S("clamped_2"), S("height_clamped")));
        // Hard-break second line appends ellipsis (more ink than hidden) without pulling line 3 across '\n'.
        const u64 hardEllipsisLine2 = rowInkMass(S("hard_2"), singleH, singleH * 2);
        const u64 hardHiddenLine2 = rowInkMass(S("hard_2_hidden"), singleH, singleH * 2);
        CHECK(hardEllipsisLine2 > hardHiddenLine2);
        // Empty clamped second line ("First\n\nThird") still draws the ellipsis marker on line 2.
        CHECK(rowInkMass(S("empty_2"), singleH, singleH * 2) > 0);
        SArena_EndScratch(pixels);

        Close(app);
    }

    struct TypographyFeaturesApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline UI::TextInput::State* PasteTarget = nullptr;
        static inline bool TextSelectable = true;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            TextSelectable = true;
            Editor = UI::TextEditor::MakeState();
            UI::TextEditor::SetText(Editor, S("first\tline\nsecond line"), 22);
            PasteTarget = UI::TextInput::MakeState(64);
        }

        static void Shutdown()
        {
            UI::TextEditor::ReleaseState(Editor);
            UI::TextInput::ReleaseState(PasteTarget);
            Editor = nullptr;
            PasteTarget = nullptr;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).AlignItems(UI::AlignItems::Start).BackgroundColor(Color(0xFFFFFF)).Padding(UI::Padding(8)).Gap(4));
            {
                const auto base = [] { return UI::TextOptions{}.FontSize(16).FontColor(Color(0x000000)).TextWrap(UI::TextWrap::NoWrap); };

                // 1. LineHeight & LetterSpacing
                UI::Text(S("lh_two_lines"), SString_Literal(frame, S("Line A\nLine B")), base().LineHeightPixels(32.0f));
                UI::Text(S("lh_mult"), SString_Literal(frame, S("Line A\nLine B")), base().LineHeight(2.5f));
                UI::RichText::Build(S("lh_rich"), SString_Literal(frame, S("Rich A\nRich B")), nullptr, 0,
                    UI::RichText::Options{}.FontSize(16).FontColor(Color(0x000000)).LineHeightPixels(30.0f));

                UI::Text(S("ls_tight"), SString_Literal(frame, S("Typography")), base().LetterSpacing(-1.0f));
                UI::Text(S("ls_normal"), SString_Literal(frame, S("Typography")), base());
                UI::Text(S("ls_wide"), SString_Literal(frame, S("Typography")), base().LetterSpacing(5.0f));

                UI::BeginContainer(S("ls_inherited_box"),
                    UI::ElementOptions{}.AlignItems(UI::AlignItems::Start).LetterSpacing(4.0f).LineHeightPixels(36.0f));
                UI::Text(S("ls_inherited"), SString_Literal(frame, S("Typography")), base());
                UI::EndContainer();

                // 2. OpenType features (tabular numbers + small caps)
                static const Font::Family smcpFamily = Font::FamilyOf(S("Calibri, Baskerville, Palatino, system-ui"));
                UI::Text(S("ot_smcp_plain"), SString_Literal(frame, S("Hello")), base().FontFamily(smcpFamily).FontSize(22));
                UI::Text(S("ot_smcp_on"), SString_Literal(frame, S("Hello")), base().FontFamily(smcpFamily).FontSize(22).SmallCaps());
                UI::Text(S("ot_tnum_1"), SString_Literal(frame, S("1111")), base().TabularNums());
                UI::Text(S("ot_tnum_8"), SString_Literal(frame, S("8888")), base().TabularNums());

                // 3. Wavy & dashed underlines
                UI::Text(S("deco_none"), SString_Literal(frame, S("Spelling")), base());
                UI::Text(S("deco_solid"), SString_Literal(frame, S("Spelling")), base().Underline());
                UI::Text(S("deco_wavy"), SString_Literal(frame, S("Spelling")), base().WavyUnderline());
                UI::Text(S("deco_dashed"), SString_Literal(frame, S("Spelling")), base().DashedUnderline());

                // 4. Selectable UI::Text + clipboard target
                UI::Text(S("sel_text"), SString_Literal(frame, S("Hello world")), base().Selectable(TextSelectable));
                UI::TextInput::Build(S("paste_target"), PasteTarget, UI::TextInput::Options{}.Width(UI::SizePixels(180)));

                // 5. TabWidth on UI::Text & TextEditor + LineHeight on TextEditor
                UI::Text(S("tab_2"), SString_Literal(frame, S("a\tb")), base().TabWidth(2));
                UI::Text(S("tab_8"), SString_Literal(frame, S("a\tb")), base().TabWidth(8));
                UI::TextEditor::Build(S("ed"), Editor,
                    UI::TextEditor::Options{}.Width(UI::SizePixels(240)).Height(UI::SizePixels(80)).FontSize(16).LineHeightPixels(34.0f).TabWidth(4));

                // 6. Regressions: TopLeft LineHeight parity, MaxLines width, Wrap+Ellipsis unbreakable word, RichText Ellipsis shrink
                UI::BeginContainer(S("lh_top_row"), UI::ElementOptions{}.Row().Gap(8));
                UI::Text(S("lh_top_single"), SString_Literal(frame, S("Top")),
                    base().LineHeightPixels(40.0f).TextAlign(Renderer::TextAlign::TopLeft).Width(UI::SizePixels(60)).Height(UI::SizePixels(80)));
                UI::Text(S("lh_top_multi"), SString_Literal(frame, S("Top\nBot")),
                    base().LineHeightPixels(40.0f).TextAlign(Renderer::TextAlign::TopLeft).Width(UI::SizePixels(60)).Height(UI::SizePixels(80)));
                UI::EndContainer();

                UI::Text(S("maxlines_narrow"), SString_Literal(frame, S("Hi\nSuperLongHiddenLineThatShouldNotInflateWidth")),
                    base().MaxLines(1));
                UI::Text(S("wrap_unbreakable"), SString_Literal(frame, S("Supercalifragilisticexpialidocious")),
                    UI::TextOptions{}.FontSize(16).FontColor(Color(0x000000)).Width(UI::SizePixels(80))
                        .TextWrap(UI::TextWrap::Wrap).TextOverflow(Renderer::TextOverflow::Ellipsis));

                UI::BeginContainer(S("rt_ellipsis_row"), UI::ElementOptions{}.Row().Width(UI::SizePixels(80)));
                UI::RichText::Build(S("rt_ellipsis"), SString_Literal(frame, S("Very long rich text content that should shrink")), nullptr, 0,
                    UI::RichText::Options{}.FontSize(16).FontColor(Color(0x000000)).TextWrap(UI::TextWrap::NoWrap)
                        .TextOverflow(Renderer::TextOverflow::Ellipsis));
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void TypographyExtendedFeatures()
    {
        // FontSpec sanitization, equality, hashing, and FlattenSpans propagation.
        {
            const Renderer::FontSpec negZero = { nullptr, 14, 0, Renderer::FontWeight::Default, Renderer::FontFeature_None, 0, -0.0f };
            const Renderer::FontSpec posZero = { nullptr, 14, 0, Renderer::FontWeight::Default, Renderer::FontFeature_None, 0, 0.0f };
            const Renderer::FontSpec withFeatures = { nullptr, 14, 0, Renderer::FontWeight::Default, Renderer::FontFeature_TabularNums, 4, 2.0f };
            CHECK(negZero == posZero);
            CHECK(Renderer::Text::HashFontSpec(negZero) == Renderer::Text::HashFontSpec(posZero));
            CHECK(withFeatures != posZero);
            CHECK(Renderer::SanitizeTabSpaces(99) == 16);
            CHECK(Renderer::SanitizeLetterSpacing(999.0f) == 256.0f);
            CHECK(Renderer::SanitizeLetterSpacing(-999.0f) == -64.0f);

            const SArenaTemp scratch = SArena_BeginScratch();
            const UI::TextCore::SpanInput spans[] = {
                { .Start = 0, .Length = 4, .FontFeatures = Renderer::FontFeature_TabularNums, .LetterSpacing = 3.0f },
            };
            UI::TextCore::FlattenedSpans flat = {};
            UI::TextCore::FlattenSpans(scratch.Arena, 0, 8, { nullptr, 14 }, {}, spans, 1, true, &flat);
            CHECK(flat.StyleCount == 1);
            CHECK(flat.Styles[0].Font.Features == Renderer::FontFeature_TabularNums);
            CHECK(flat.Styles[0].Font.LetterSpacing == 3.0f);
            SArena_EndScratch(scratch);
        }

        Session* app = OpenFor<TypographyFeaturesApp>({ 480, 1120 });
        DO(app->Engine, "wait --frames 2");

        // 1. LineHeight & LetterSpacing
        CHECK(QueryBorderDim(app->Engine, S("lh_two_lines"), S("height")) == 64);
        CHECK(QueryBorderDim(app->Engine, S("lh_mult"), S("height")) == 80); // 16 * 2.5 = 40px * 2 lines
        CHECK(QueryBorderDim(app->Engine, S("lh_rich"), S("height")) == 60);
        CHECK(UI::TextEditor::Viewport(TypographyFeaturesApp::Editor).LineHeight == 34.0f);

        const u64 tightW = QueryBorderDim(app->Engine, S("ls_tight"), S("width"));
        const u64 normalW = QueryBorderDim(app->Engine, S("ls_normal"), S("width"));
        const u64 wideW = QueryBorderDim(app->Engine, S("ls_wide"), S("width"));
        const u64 inheritedW = QueryBorderDim(app->Engine, S("ls_inherited"), S("width"));
        CHECK(tightW < normalW);
        CHECK(normalW < wideW);
        CHECK(inheritedW > normalW);
        CHECK(QueryBorderDim(app->Engine, S("ls_inherited"), S("height")) == 36);

        // 2. OpenType features (tnum makes "1111" and "8888" equal width)
        CHECK(QueryBorderDim(app->Engine, S("ot_tnum_1"), S("width")) == QueryBorderDim(app->Engine, S("ot_tnum_8"), S("width")));

        // 3. Wavy & dashed underlines (metadata + distinct rendered pixels)
        DO(app->Engine, "assert deco_wavy.data.style contains wavyUnderline");
        DO(app->Engine, "assert deco_dashed.data.style contains dashedUnderline");
        {
            const SArenaTemp pixels = SArena_BeginScratch();
            const Image::Pixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("deco_wavy"), S("deco_none")));
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("deco_wavy"), S("deco_solid")));
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("deco_dashed"), S("deco_none")));
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("deco_dashed"), S("deco_solid")));
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("deco_dashed"), S("deco_wavy")));
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("ot_smcp_plain"), S("ot_smcp_on")));

            // Single-line and multi-line TopLeft text with explicit LineHeight must render line 0 at the exact same Y.
            const u64 sx = QueryBorderDim(app->Engine, S("lh_top_single"), S("x"));
            const u64 sy = QueryBorderDim(app->Engine, S("lh_top_single"), S("y"));
            const u64 mx = QueryBorderDim(app->Engine, S("lh_top_multi"), S("x"));
            const u64 my = QueryBorderDim(app->Engine, S("lh_top_multi"), S("y"));
            const u64 sw = QueryBorderDim(app->Engine, S("lh_top_single"), S("width"));
            bool topRowMatches = true;
            for (u64 dy = 0; dy < 40; ++dy)
            {
                const byte* ra = frame.Data + (sy + dy) * frame.Stride + sx * 4;
                const byte* rb = frame.Data + (my + dy) * frame.Stride + mx * 4;
                if (memcmp(ra, rb, (size_t)sw * 4) != 0) { topRowMatches = false; break; }
            }
            CHECK(topRowMatches);
            SArena_EndScratch(pixels);
        }

        // 4. Selectable UI::Text (double-click word, copy/paste, select all, escape clear)
        DO(app->Engine, "assert sel_text.data.selectable == true");
        DO(app->Engine, "assert sel_text.data.selectionStart == null");
        DO(app->Engine, "click sel_text --offset 12,8 --count 2 --wait");
        DO(app->Engine, "assert sel_text.data.selectionStart == 0");
        DO(app->Engine, "assert sel_text.data.selectionEnd == 5");
        DO(app->Engine, "key Primary+c --wait");
        DO(app->Engine, "click paste_target --wait");
        DO(app->Engine, "key Primary+v --wait");
        DO(app->Engine, "assert paste_target.value == Hello");
        DO(app->Engine, "click sel_text --wait");
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "assert sel_text.data.selectionStart == 0");
        DO(app->Engine, "assert sel_text.data.selectionEnd == 11");
        DO(app->Engine, "key escape --wait");
        DO(app->Engine, "assert sel_text.data.selectionStart == null");

        // Regression: toggling Selectable true -> false -> true clears selection instead of resurrecting it.
        DO(app->Engine, "click sel_text --wait");
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "assert sel_text.data.selectionEnd == 11");
        TypographyFeaturesApp::TextSelectable = false;
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert sel_text.data.selectionStart == null");
        TypographyFeaturesApp::TextSelectable = true;
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert sel_text.data.selectionStart == null");

        // 5. Configurable TabWidth
        CHECK(QueryBorderDim(app->Engine, S("tab_8"), S("width")) > QueryBorderDim(app->Engine, S("tab_2"), S("width")));
        {
            const Size16 s2 = Renderer::MeasureString(S("a\tb"), 3, { nullptr, 16, 0, Renderer::FontWeight::Default, 0, 2, 0.0f });
            const Size16 s8 = Renderer::MeasureString(S("a\tb"), 3, { nullptr, 16, 0, Renderer::FontWeight::Default, 0, 8, 0.0f });
            CHECK(s8.Width > s2.Width);
        }

        // 6. Regressions: MaxLines width, Wrap+Ellipsis unbreakable word, RichText Ellipsis shrink, trailing cluster letter-spacing
        CHECK(QueryBorderDim(app->Engine, S("maxlines_narrow"), S("width")) < 60);
        DO(app->Engine, "assert wrap_unbreakable.data.truncated == true");
        CHECK(QueryBorderDim(app->Engine, S("rt_ellipsis"), S("width")) <= 80);
        DO(app->Engine, "assert rt_ellipsis.data.truncated == true");
        {
            const SChar surrogate[3] = { 0xD83D, 0xDE00, 0 }; // U+1F600
            const SChar combining[3] = { u'e', 0x0301, 0 };   // e + combining acute
            const Size16 sur0 = Renderer::MeasureString(surrogate, 2, { nullptr, 16, 0, Renderer::FontWeight::Default, 0, 0, 0.0f });
            const Size16 sur12 = Renderer::MeasureString(surrogate, 2, { nullptr, 16, 0, Renderer::FontWeight::Default, 0, 0, 12.0f });
            const Size16 comb0 = Renderer::MeasureString(combining, 2, { nullptr, 16, 0, Renderer::FontWeight::Default, 0, 0, 0.0f });
            const Size16 comb12 = Renderer::MeasureString(combining, 2, { nullptr, 16, 0, Renderer::FontWeight::Default, 0, 0, 12.0f });
            CHECK(sur0.Width == sur12.Width);
            CHECK(comb0.Width == comb12.Width);
        }

        Close(app);
    }

    // Builds a minimal valid TrueType font in memory with the given ASCII family name so
    // RegisterFontData can be exercised across arbitrary counts without external font assets.
    u32 BuildMinimalTrueTypeFont(const char* familyAscii, u8* out, u32 capacity, u16 glyphChar = 0x0041, u16 advanceWidth = 500)
    {
        auto put16 = [](u8* p, u16 v) { p[0] = (u8)(v >> 8); p[1] = (u8)(v & 0xFF); };
        auto put32 = [](u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)(v & 0xFF); };
        auto checksum = [](const u8* data, u32 len) -> u32
        {
            u32 sum = 0;
            const u32 padded = (len + 3u) & ~3u;
            for (u32 i = 0; i < padded; i += 4)
            {
                u32 w = 0;
                for (u32 b = 0; b < 4; ++b) w = (w << 8) | (i + b < len ? data[i + b] : 0u);
                sum += w;
            }
            return sum;
        };

        const u32 famLen = (u32)strlen(familyAscii);
        // Tables sorted alphabetically by 4-byte tag as required by SFNT.
        u8 os2[96] = {};
        put16(os2 + 0, 3);      // version 3
        put16(os2 + 2, advanceWidth); // xAvgCharWidth
        put16(os2 + 4, 400);    // usWeightClass (Regular)
        put16(os2 + 6, 5);      // usWidthClass (Medium)
        put16(os2 + 62, 0x0040);// fsSelection = REGULAR
        put16(os2 + 64, 0x0020);// usFirstCharIndex
        put16(os2 + 66, glyphChar); // usLastCharIndex
        put16(os2 + 68, 800);   // sTypoAscender
        put16(os2 + 70, (u16)(i16)-200); // sTypoDescender
        put16(os2 + 74, 800);   // usWinAscent
        put16(os2 + 76, 200);   // usWinDescent
        put32(os2 + 78, 1);     // ulCodePageRange1 (Latin 1)
        put16(os2 + 86, 500);   // sxHeight
        put16(os2 + 88, 700);   // sCapHeight
        put16(os2 + 92, 0x0020);// usBreakChar
        put16(os2 + 94, 1);     // usMaxContext

        // cmap: 1 subtable (platform 3, encoding 1, format 4) mapping ' ' and glyphChar -> glyph 1
        u8 cmap[52] = {};
        put16(cmap + 0, 0);     // version
        put16(cmap + 2, 1);     // numTables
        put16(cmap + 4, 3);     // platformID = Windows
        put16(cmap + 6, 1);     // encodingID = Unicode BMP
        put32(cmap + 8, 12);    // offset
        u8* sub = cmap + 12;
        put16(sub + 0, 4);      // format 4
        put16(sub + 2, 40);     // length
        put16(sub + 4, 0);      // language
        put16(sub + 6, 6);      // segCountX2 (3 segments: ' ', glyphChar, 0xFFFF)
        put16(sub + 8, 4);      // searchRange
        put16(sub + 10, 1);     // entrySelector
        put16(sub + 12, 2);     // rangeShift
        put16(sub + 14, 0x0020); put16(sub + 16, glyphChar); put16(sub + 18, 0xFFFF); // endCode
        put16(sub + 20, 0);     // reservedPad
        put16(sub + 22, 0x0020); put16(sub + 24, glyphChar); put16(sub + 26, 0xFFFF); // startCode
        put16(sub + 28, (u16)(i16)(1 - 0x0020));
        put16(sub + 30, (u16)(i16)(1 - (i32)glyphChar));
        put16(sub + 32, 1);     // idDelta
        // idRangeOffset = 0, 0, 0 (bytes 34..39, already zeroed)

        u8 glyf[4] = {};        // empty glyph outlines

        u8 head[54] = {};
        put32(head + 0, 0x00010000);  // version 1.0
        put32(head + 4, 0x00010000);  // fontRevision
        put32(head + 12, 0x5F0F3CF5); // magicNumber
        put16(head + 16, 0x000B);     // flags
        put16(head + 18, 1000);       // unitsPerEm
        put16(head + 40, advanceWidth); // xMax
        put16(head + 42, 800);        // yMax
        put16(head + 46, 8);          // lowestRecPPEM
        put16(head + 48, 2);          // fontDirectionHint
        put16(head + 50, 0);          // indexToLocFormat (short)

        u8 hhea[36] = {};
        put32(hhea + 0, 0x00010000);
        put16(hhea + 4, 800);
        put16(hhea + 6, (u16)(i16)-200);
        put16(hhea + 10, advanceWidth); // advanceWidthMax
        put16(hhea + 34, 2);    // numberOfHMetrics

        u8 hmtx[8] = {};
        put16(hmtx + 0, advanceWidth);
        put16(hmtx + 4, advanceWidth);

        u8 loca[6] = {};        // 3 offsets = 0 (2 empty glyphs)

        u8 maxp[32] = {};
        put32(maxp + 0, 0x00010000);
        put16(maxp + 4, 2);     // numGlyphs
        put16(maxp + 14, 2);    // maxZones

        // name table: 8 records (MacRoman + Windows UTF-16BE for nameIDs 1, 2, 4, 6)
        u8 nameBuf[512] = {};
        const char* subFam = "Regular";
        const u32 subLen = 7;
        const u16 recCount = 8;
        const u16 strOffset = (u16)(6 + recCount * 12);
        put16(nameBuf + 0, 0);
        put16(nameBuf + 2, recCount);
        put16(nameBuf + 4, strOffset);
        u32 strPos = 0;
        const u16 famMacOff = (u16)strPos;
        memcpy(nameBuf + strOffset + strPos, familyAscii, famLen); strPos += famLen;
        const u16 subMacOff = (u16)strPos;
        memcpy(nameBuf + strOffset + strPos, subFam, subLen); strPos += subLen;
        const u16 famWinOff = (u16)strPos;
        for (u32 i = 0; i < famLen; ++i) { nameBuf[strOffset + strPos++] = 0; nameBuf[strOffset + strPos++] = (u8)familyAscii[i]; }
        const u16 subWinOff = (u16)strPos;
        for (u32 i = 0; i < subLen; ++i) { nameBuf[strOffset + strPos++] = 0; nameBuf[strOffset + strPos++] = (u8)subFam[i]; }
        struct NameRec { u16 plat, enc, lang, id, len, off; };
        const NameRec recs[8] = {
            { 1, 0, 0,      1, (u16)famLen,       famMacOff },
            { 1, 0, 0,      2, (u16)subLen,       subMacOff },
            { 1, 0, 0,      4, (u16)famLen,       famMacOff },
            { 1, 0, 0,      6, (u16)famLen,       famMacOff },
            { 3, 1, 0x0409, 1, (u16)(famLen * 2), famWinOff },
            { 3, 1, 0x0409, 2, (u16)(subLen * 2), subWinOff },
            { 3, 1, 0x0409, 4, (u16)(famLen * 2), famWinOff },
            { 3, 1, 0x0409, 6, (u16)(famLen * 2), famWinOff },
        };
        for (u32 i = 0; i < 8; ++i)
        {
            u8* r = nameBuf + 6 + i * 12;
            put16(r + 0, recs[i].plat); put16(r + 2, recs[i].enc); put16(r + 4, recs[i].lang);
            put16(r + 6, recs[i].id);   put16(r + 8, recs[i].len); put16(r + 10, recs[i].off);
        }
        const u32 nameLen = strOffset + strPos;

        u8 post[32] = {};
        put32(post + 0, 0x00030000); // version 3.0 (no glyph names)

        struct Table { const char tag[4]; const u8* data; u32 len; };
        const Table tables[10] = {
            { { 'O', 'S', '/', '2' }, os2, sizeof(os2) },
            { { 'c', 'm', 'a', 'p' }, cmap, sizeof(cmap) },
            { { 'g', 'l', 'y', 'f' }, glyf, sizeof(glyf) },
            { { 'h', 'e', 'a', 'd' }, head, sizeof(head) },
            { { 'h', 'h', 'e', 'a' }, hhea, sizeof(hhea) },
            { { 'h', 'm', 't', 'x' }, hmtx, sizeof(hmtx) },
            { { 'l', 'o', 'c', 'a' }, loca, sizeof(loca) },
            { { 'm', 'a', 'x', 'p' }, maxp, sizeof(maxp) },
            { { 'n', 'a', 'm', 'e' }, nameBuf, nameLen },
            { { 'p', 'o', 's', 't' }, post, sizeof(post) },
        };

        const u32 headerBytes = 12 + 10 * 16;
        u32 total = headerBytes;
        for (u32 i = 0; i < 10; ++i) total += (tables[i].len + 3u) & ~3u;
        if (total > capacity) return 0;

        memset(out, 0, total);
        put32(out + 0, 0x00010000); // sfntVersion (TrueType)
        put16(out + 4, 10);         // numTables
        put16(out + 6, 128);        // searchRange
        put16(out + 8, 3);          // entrySelector
        put16(out + 10, 32);        // rangeShift

        u32 offset = headerBytes;
        u32 headOffset = 0;
        for (u32 i = 0; i < 10; ++i)
        {
            u8* dir = out + 12 + i * 16;
            memcpy(dir, tables[i].tag, 4);
            put32(dir + 4, checksum(tables[i].data, tables[i].len));
            put32(dir + 8, offset);
            put32(dir + 12, tables[i].len);
            if (memcmp(tables[i].tag, "head", 4) == 0) headOffset = offset;
            memcpy(out + offset, tables[i].data, tables[i].len);
            offset += (tables[i].len + 3u) & ~3u;
        }
        put32(out + headOffset + 8, 0xB1B0AFBAu - checksum(out, total));
        return total;
    }

    struct FontRegistryApp
    {
        static constexpr u32 c_internCount = 48;
        static inline u32 Phase = 0;
        static inline Font::Family Interned[c_internCount] = {};
        static inline UI::TextCore::State* TextState = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Phase = 0;
            TextState = UI::TextCore::MakeState();
            UI::TextCore::SetText(TextState, S("Font cache invalidation check"), 29);
        }

        static void Shutdown()
        {
            UI::TextCore::ReleaseState(TextState);
            TextState = nullptr;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::Text(S("sample"), SString_Literal(frame, S("Sample")));
            UI::EndContainer();

            if (Phase == 0)
            {
                // Intern more than the old 32-family cap using transient stack buffers.
                for (u32 i = 0; i < c_internCount; ++i)
                {
                    SChar name[32];
                    SStr_Format(name, S("InternedFamily_%02u"), i);
                    Interned[i] = Font::FamilyOf(name);
                }
                Phase = 1;
            }
            else if (Phase == 1)
            {
                for (u32 i = 0; i < c_internCount; ++i)
                {
                    SChar expected[32];
                    SStr_Format(expected, S("InternedFamily_%02u"), i);
                    CHECK(Interned[i] == Font::FamilyOf(expected));
                    CHECK(SStr_Compare(Interned[i].Name(), expected) == 0);
                }

                // Resolve a retained FlowCache layout, then verify SetDefaultFont invalidates GetLayout immediately.
                const UI::TextCore::Layout* before = UI::TextCore::ResolveLayout(TextState, frame, 200.0f, { nullptr, 14 });
                CHECK(before && UI::TextCore::GetLayout(TextState) == before);
                const Renderer::FontSpec originalDefault = Renderer::Text::ResolveFont({});
                Renderer::SetDefaultFont(Font::Monospace, originalDefault.Size);
                CHECK(UI::TextCore::GetLayout(TextState) == nullptr);
                Renderer::SetDefaultFont(originalDefault.Family, originalDefault.Size);
                Phase = 2;
            }
        }
    };

    void FontRegistryAndCacheInvalidation()
    {
        Session* app = OpenFor<FontRegistryApp>({ 640, 480 });
        DO(app->Engine, "wait --frames 3");
        CHECK(FontRegistryApp::Phase == 2);

        // Register 12 distinct custom fonts (> old D3D11 cap of 8) and verify metrics invalidation + discovery.
        constexpr u32 c_fontCount = 12;
        u8 ttf[2048] = {};
        for (u32 i = 0; i < c_fontCount; ++i)
        {
            char familyAscii[32];
            snprintf(familyAscii, sizeof(familyAscii), "LoopUICustom%02u", i);
            const u32 size = BuildMinimalTrueTypeFont(familyAscii, ttf, (u32)sizeof(ttf));
            CHECK(size > 0);
            const u32 genBefore = Renderer::GetFontMetricsGeneration();
            const bool registered = Renderer::RegisterFontData(ttf, size);
            CHECK(registered);
            CHECK(Renderer::GetFontMetricsGeneration() != genBefore);
        }

        // All registered families must appear in GetInstalledFamilies(), sorted and deduplicated.
        const Renderer::Typography::FontFamily* families = nullptr;
        const u32 familyCount = Renderer::Typography::GetInstalledFamilies(&families);
        CHECK(families != nullptr && familyCount >= c_fontCount);
        for (u32 i = 1; i < familyCount; ++i)
        {
            CHECK(SStr_CompareIgnoreCaseAscii(families[i - 1].Name, families[i].Name) < 0);
        }
        for (u32 i = 0; i < c_fontCount; ++i)
        {
            SChar expected[32];
            SStr_Format(expected, S("LoopUICustom%02u"), i);
            bool found = false;
            for (u32 j = 0; j < familyCount; ++j)
            {
                if (SStr_CompareIgnoreCaseAscii(families[j].Name, expected) == 0)
                {
                    found = true;
                    break;
                }
            }
            CHECK(found);
        }

        Close(app);
    }

    struct DecorationFallbackApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Editor = UI::TextEditor::MakeState();
            UI::TextEditor::SetText(Editor, S("Diagnostic"), 10);
        }

        static void Shutdown()
        {
            if (Editor) UI::TextEditor::ReleaseState(Editor);
            Editor = nullptr;
        }

        static void Highlights(void*, const UI::TextVisibleRange&, UI::TextHighlightSink* sink)
        {
            UI::TextHighlight h = {};
            h.Start = 0;
            h.Length = 10;
            h.Decorations = Renderer::TextDecoration_WavyUnderline;
            h.DecorationColor = Color::Rgb(0xFF0000);
            h.DecorationThickness = 2.0f;
            sink->Add(h);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Column().AlignItems(UI::AlignItems::Start).Gap(8).Padding(12)
                    .BackgroundColor(Color::Rgb(0xFFFFFF)).Width(UI::SizeFill()).Height(UI::SizeFill()));

            const Color black = Color::Rgb(0x000000);
            const Color red = Color::Rgb(0xFF0000);
            const Color blue = Color::Rgb(0x0000FF);

            UI::Text(S("deco_default"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).Underline().TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_red"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).Underline().DecorationColor(red).TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_thick1"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).Underline().DecorationColor(red).DecorationThickness(1.0f)
                    .TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_thick4"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).Underline().DecorationColor(red).DecorationThickness(4.0f)
                    .TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_wavy_red"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).WavyUnderline().DecorationColor(red).DecorationThickness(2.5f)
                    .TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_wavy_sub1"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).WavyUnderline().DecorationColor(red).DecorationThickness(0.4f)
                    .TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_wavy_1"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).WavyUnderline().DecorationColor(red).DecorationThickness(1.0f)
                    .TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_transparent_text"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(Color::Rgba(0x00000000)).Underline().DecorationColor(red)
                    .TextWrap(UI::TextWrap::NoWrap));

            const UI::RichText::Span richSpans[] = {
                { .Start = 0, .Length = 4, .DecorationColor = red, .DecorationThickness = 1.0f,
                  .Decorations = Renderer::TextDecoration_Underline },
                { .Start = 5, .Length = 4, .DecorationColor = blue, .DecorationThickness = 4.0f,
                  .Decorations = Renderer::TextDecoration_Underline },
            };
            UI::RichText::Build(S("deco_rich"), SString_Literal(frame, S("Left Blue")), richSpans, 2,
                UI::RichText::Options{}.FontSize(18).FontColor(black).TextWrap(UI::TextWrap::NoWrap));

            UI::BeginContainer(S("ed_inherit"), UI::ElementOptions{}.LineHeightPixels(32.0f).LetterSpacing(2.0f).TabWidth(6));
            UI::TextEditor::Build(S("deco_editor"), Editor,
                UI::TextEditor::Options{}.FontSize(18).FontColor(black).Highlights(Highlights)
                    .Width(UI::SizePixels(220)).Height(UI::SizePixels(48)));
            UI::EndContainer();

            // Regression checks: tighter LineHeight with style spans, and span resets of LetterSpacing / FontFeatures.
            const UI::RichText::Span tightSpans[] = {
                { .Start = 0, .Length = 4, .FontWeight = Renderer::FontWeight::Bold },
            };
            UI::RichText::Build(S("rt_tight_lh"), SString_Literal(frame, S("Line1\nLine2")), tightSpans, 1,
                UI::RichText::Options{}.FontSize(18).FontColor(black).LineHeightPixels(14.0f));

            const UI::RichText::Span resetLsSpans[] = {
                { .Start = 0, .Length = 4, .LetterSpacing = 0.0f },
            };
            UI::RichText::Build(S("rt_ls_plain"), SString_Literal(frame, S("ABCD")), nullptr, 0,
                UI::RichText::Options{}.FontSize(16).FontColor(black).TextWrap(UI::TextWrap::NoWrap));
            UI::RichText::Build(S("rt_ls_reset"), SString_Literal(frame, S("ABCD")), resetLsSpans, 1,
                UI::RichText::Options{}.FontSize(16).FontColor(black).LetterSpacing(8.0f).TextWrap(UI::TextWrap::NoWrap));

            static const Font::Family smcpFamily = Font::FamilyOf(S("Calibri, Baskerville, Palatino, system-ui"));
            const UI::RichText::Span resetFeatSpans[] = {
                { .Start = 0, .Length = 5, .FontFeatures = Renderer::FontFeature_None },
            };
            UI::RichText::Build(S("rt_feat_reset"), SString_Literal(frame, S("Hello")), resetFeatSpans, 1,
                UI::RichText::Options{}.FontFamily(smcpFamily).FontSize(22).FontColor(black).SmallCaps()
                    .TextWrap(UI::TextWrap::NoWrap));
            UI::RichText::Build(S("rt_feat_plain"), SString_Literal(frame, S("Hello")), nullptr, 0,
                UI::RichText::Options{}.FontFamily(smcpFamily).FontSize(22).FontColor(black).TextWrap(UI::TextWrap::NoWrap));
            UI::RichText::Build(S("rt_feat_on"), SString_Literal(frame, S("Hello")), nullptr, 0,
                UI::RichText::Options{}.FontFamily(smcpFamily).FontSize(22).FontColor(black).SmallCaps()
                    .TextWrap(UI::TextWrap::NoWrap));

            UI::EndContainer();
        }
    };

    void DecorationStyleAndFontFallback()
    {
        {
            CHECK(Renderer::SanitizeDecorationThickness(0.0f) == 0.0f);
            CHECK(Renderer::SanitizeDecorationThickness(-2.0f) == 0.0f);
            CHECK(Renderer::SanitizeDecorationThickness(0.1f) == 0.25f);
            CHECK(Renderer::SanitizeDecorationThickness(99.0f) == 32.0f);
            CHECK(Renderer::SanitizeDecorationThickness(3.0f) == 3.0f);

            const Font::Family chain = Font::FamilyOf(S("  'Custom Font' , , \"Consolas\" , serif  "));
            const auto names = chain.Names();
            CHECK(names.Count == 3);
            CHECK(SStr_Compare(names.Data[0], S("Custom Font")) == 0);
            CHECK(SStr_Compare(names.Data[1], S("Consolas")) == 0);
            CHECK(SStr_Compare(names.Data[2], Renderer::Typography::FamilyName(Renderer::Typography::FontRole::Serif)) == 0);
            CHECK(SStr_Compare(Font::FamilyOf(S("sans-serif")).Names().Data[0], Font::SystemUI.Names().Data[0]) == 0);
            CHECK(Font::FamilyOf(S("monospace")) == Font::Monospace);
            CHECK(Font::FamilyOf(chain.Name()).Names().Data == names.Data);

            const SChar* longChainA = S(
                "MissingFamilyNameOne, MissingFamilyNameTwo, MissingFamilyNameThree, MissingFamilyNameFour, "
                "MissingFamilyNameFive, MissingFamilyNameSix, FontAlpha");
            const SChar* longChainB = S(
                "MissingFamilyNameOne, MissingFamilyNameTwo, MissingFamilyNameThree, MissingFamilyNameFour, "
                "MissingFamilyNameFive, MissingFamilyNameSix, FontBeta");
            const Font::Family a = Font::FamilyOf(longChainA);
            CHECK(a == Font::FamilyOf(longChainA));
            CHECK(a != Font::FamilyOf(longChainB));
            CHECK(SStr_Compare(a.Name(), longChainA) == 0);
            const auto longNames = a.Names();
            CHECK(longNames.Count == 7 && SStr_Compare(longNames.Data[6], S("FontAlpha")) == 0);

            const SArenaTemp scratch = SArena_BeginScratch();
            const UI::TextCore::SpanInput spans[] = {
                { .Start = 0, .Length = 4, .DecorationColor = Color::Rgb(0xFF0000), .DecorationThickness = 1.0f,
                  .Decorations = Renderer::TextDecoration_Underline },
                { .Start = 4, .Length = 4, .DecorationColor = Color::Rgb(0xFF0000), .DecorationThickness = 4.0f,
                  .Decorations = Renderer::TextDecoration_Underline },
            };
            UI::TextCore::FlattenedSpans flat = {};
            UI::TextCore::FlattenSpans(scratch.Arena, 0, 8, { nullptr, 14 }, {}, spans, 2, false, &flat);
            CHECK(flat.PaintCount == 2);
            CHECK(flat.Paints[0].DecorationThickness == 1.0f);
            CHECK(flat.Paints[1].DecorationThickness == 4.0f);
            SArena_EndScratch(scratch);
        }

        Session* app = OpenFor<DecorationFallbackApp>({ 480, 760 });
        DO(app->Engine, "wait --frames 2");

        // 1. Decoration color & thickness pixel verification across UI::Text, UI::RichText, and UI::TextEditor.
        {
            const SArenaTemp pixels = SArena_BeginScratch();
            const Image::Pixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
            auto countColor = [&](const SChar* id, bool redChannel) -> u32
            {
                const u64 x = QueryBorderDim(app->Engine, id, S("x")), y = QueryBorderDim(app->Engine, id, S("y"));
                const u64 w = QueryBorderDim(app->Engine, id, S("width")), h = QueryBorderDim(app->Engine, id, S("height"));
                u32 count = 0;
                for (u64 dy = 0; dy < h; ++dy)
                {
                    const byte* row = frame.Data + (y + dy) * frame.Stride + x * 4;
                    for (u64 dx = 0; dx < w; ++dx)
                    {
                        const byte b = row[dx * 4 + 0];
                        const byte g = row[dx * 4 + 1];
                        const byte r = row[dx * 4 + 2];
                        if (redChannel ? (r > 180 && g < 80 && b < 80) : (b > 180 && r < 80 && g < 80)) count++;
                    }
                }
                return count;
            };

            CHECK(countColor(S("deco_default"), true) == 0);
            CHECK(countColor(S("deco_red"), true) > 20);
            const u32 thinRed = countColor(S("deco_thick1"), true);
            const u32 thickRed = countColor(S("deco_thick4"), true);
            CHECK(thinRed > 20);
            CHECK(thickRed > thinRed * 2);
            CHECK(countColor(S("deco_wavy_red"), true) > 20);
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("deco_wavy_sub1"), S("deco_wavy_1")));
            CHECK(countColor(S("deco_transparent_text"), true) > 20);
            CHECK(countColor(S("deco_rich"), true) > 10);
            CHECK(countColor(S("deco_rich"), false) > 40);
            CHECK(countColor(S("deco_editor"), true) > 20);
            CHECK(UI::TextEditor::Viewport(DecorationFallbackApp::Editor).LineHeight == 32.0f);

            // Tighter LineHeight on RichText with style spans, and span resets of LetterSpacing & FontFeatures.
            CHECK(QueryBorderDim(app->Engine, S("rt_tight_lh"), S("height")) == 28);
            CHECK(QueryBorderDim(app->Engine, S("rt_ls_reset"), S("width")) == QueryBorderDim(app->Engine, S("rt_ls_plain"), S("width")));
            CHECK(FrameBoxesEqual(app->Engine, frame, S("rt_feat_reset"), S("rt_feat_plain")));
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("rt_feat_reset"), S("rt_feat_on")));
            SArena_EndScratch(pixels);
        }

        // 2. Font fallback chains: family-level resolution, quoted tokens, generic tokens, long chains, and per-glyph / per-span fallback.
        {
            const SChar* monoName = Renderer::Typography::FamilyName(Renderer::Typography::FontRole::Monospace);
            const SChar* serifName = Renderer::Typography::FamilyName(Renderer::Typography::FontRole::Serif);
            SChar monoChain[128] = {};
            SStr_Format(monoChain, S("NonExistentFontXYZ, %s, monospace"), monoName);
            const Size16 directMono = Renderer::MeasureString(S("Hello 0123"), 10, { Font::FamilyOf(monoName), 16 });
            const Size16 chainMono = Renderer::MeasureString(S("Hello 0123"), 10, { Font::FamilyOf(monoChain), 16 });
            CHECK(chainMono.Width == directMono.Width && chainMono.Height == directMono.Height);

            const Size16 directSerif = Renderer::MeasureString(S("Hello 0123"), 10, { Font::FamilyOf(serifName), 16 });
            const Size16 genericSerif = Renderer::MeasureString(S("Hello 0123"), 10, { Font::Serif, 16 });
            const Size16 quotedSerif = Renderer::MeasureString(S("Hello 0123"), 10, { Font::FamilyOf(S(" 'MissingOne' , \"serif\" ")), 16 });
            CHECK(genericSerif.Width == directSerif.Width && genericSerif.Height == directSerif.Height);
            CHECK(quotedSerif.Width == directSerif.Width && quotedSerif.Height == directSerif.Height);

            // Per-glyph fallback across dynamically registered custom fonts with disjoint glyph coverage and distinct advances:
            // LoopUIFallbackA covers 'A' (400/1000 em = 8px at 20px), LoopUIFallbackB covers 'B' (1200/1000 em = 24px at 20px),
            // LoopUIFallbackC covers 'C' (500/1000 em = 10px at 20px), LoopUIFallbackD covers 'D' (1500/1000 em = 30px at 20px).
            u8 ttfA[2048] = {}, ttfB[2048] = {}, ttfC[2048] = {}, ttfD[2048] = {};
            const u32 sizeA = BuildMinimalTrueTypeFont("LoopUIFallbackA", ttfA, (u32)sizeof(ttfA), 0x0041, 400);
            const u32 sizeB = BuildMinimalTrueTypeFont("LoopUIFallbackB", ttfB, (u32)sizeof(ttfB), 0x0042, 1200);
            const u32 sizeC = BuildMinimalTrueTypeFont("LoopUIFallbackC", ttfC, (u32)sizeof(ttfC), 0x0043, 500);
            const u32 sizeD = BuildMinimalTrueTypeFont("LoopUIFallbackD", ttfD, (u32)sizeof(ttfD), 0x0044, 1500);
            CHECK(sizeA > 0 && sizeB > 0 && sizeC > 0 && sizeD > 0);
            CHECK(Renderer::RegisterFontData(ttfA, sizeA));
            CHECK(Renderer::RegisterFontData(ttfB, sizeB));
            CHECK(Renderer::RegisterFontData(ttfC, sizeC));
            CHECK(Renderer::RegisterFontData(ttfD, sizeD));

            const Font::Family chainAB = Font::FamilyOf(S("LoopUIFallbackA, LoopUIFallbackB"));
            const Font::Family singleC = Font::FamilyOf(S("LoopUIFallbackC"));
            const Size16 wChain = Renderer::MeasureString(S("AB"), 2, { chainAB, 20 });
            const Size16 wSingle = Renderer::MeasureString(S("AB"), 2, { Font::FamilyOf(S("LoopUIFallbackA")), 20 });
            const Size16 wSkipped = Renderer::MeasureString(S("AB"), 2, { Font::FamilyOf(S("MissingXYZ, LoopUIFallbackA, LoopUIFallbackB")), 20 });
            const Size16 wQuoted = Renderer::MeasureString(S("AB"), 2, { Font::FamilyOf(S(" 'LoopUIFallbackA' , \"LoopUIFallbackB\" ")), 20 });
            const SChar* longChain = S(
                "MissingFamilyNameOne, MissingFamilyNameTwo, MissingFamilyNameThree, MissingFamilyNameFour, "
                "MissingFamilyNameFive, LoopUIFallbackA, LoopUIFallbackB");
            const Size16 wLong = Renderer::MeasureString(S("AB"), 2, { Font::FamilyOf(longChain), 20 });
            CHECK(wChain.Width == 32);
            CHECK(wSingle.Width < wChain.Width);
            CHECK(wSkipped.Width == wChain.Width);
            CHECK(wQuoted.Width == wChain.Width);
            CHECK(wLong.Width == wChain.Width);

            // Per-span fallback chains: base uses A->B (32px) and span uses C->D (40px) simultaneously,
            // and a span chain does not leak onto an unchained base family.
            const SArenaTemp scratch = SArena_BeginScratch();
            {
                const Renderer::Text::StyleSpan spans[] = {
                    { 2, 2, { Font::FamilyOf(S("LoopUIFallbackC, LoopUIFallbackD")), 20 } },
                };
                Renderer::Text::ShapedText shaped = {};
                const Renderer::Text::ShapeRequest req = { S("ABCD"), 4, { chainAB, 20 }, spans, 1 };
                CHECK(Renderer::Text::Shape(req, scratch.Arena, &shaped));
                CHECK((i32)lroundf(shaped.Width) == 72); // 8 + 24 + 10 + 30
                Renderer::Text::Release(&shaped);
            }
            {
                const Renderer::Text::StyleSpan spans[] = {
                    { 2, 2, { chainAB, 20 } },
                };
                Renderer::Text::ShapedText shaped = {};
                const Renderer::Text::ShapeRequest req = { S("CBAB"), 4, { singleC, 20 }, spans, 1 };
                CHECK(Renderer::Text::Shape(req, scratch.Arena, &shaped));
                // Base "CB" uses LoopUIFallbackC + system fallback for 'B' (NOT LoopUIFallbackB's 24px),
                // while span "AB" gets LoopUIFallbackA (8px) + LoopUIFallbackB (24px) = 32px.
                Renderer::Text::ShapedText baseCB = {};
                const Renderer::Text::ShapeRequest baseReq = { S("CB"), 2, { singleC, 20 } };
                CHECK(Renderer::Text::Shape(baseReq, scratch.Arena, &baseCB));
                CHECK(fabsf(shaped.Width - (baseCB.Width + 32.0f)) < 0.5f);
                CHECK(shaped.Width < 60.0f);
                Renderer::Text::Release(&baseCB);
                Renderer::Text::Release(&shaped);
            }
            SArena_EndScratch(scratch);
        }

        Close(app);
    }

    struct GridCellApp
    {
        static inline UI::TableView::State* Table = nullptr;
        static inline const u64 RowID = 7;
        static inline u32 Submits = 0, Copies = 0, Typed = 0;

        static void Initialize(SArena*, SArena*, const SChar*) { Table = UI::TableView::MakeState(); Submits = Copies = Typed = 0; }
        static void Shutdown() { UI::TableView::ReleaseState(Table); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::TableView::Column columns[2] = {};
            columns[0].Header = S("Description");
            columns[1].Header = S("Size");
            columns[1].Alignment = Renderer::TextAlign::MiddleRight;
            UI::TableView::Params params = {};
            params.ItemCount = 1;
            params.RowIDs = &RowID;
            params.RowHeight = 24;
            params.Columns = columns;
            params.ColumnCount = 2;
            UI::TableView::Begin(S("table"), Table, params, UI::TableView::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(120)));
            for (i64 row = UI::TableView::FirstVisibleRow(Table); row < UI::TableView::LastVisibleRow(Table); ++row)
            {
                UI::TableView::BeginRow(Table, row, RowID);
                UI::TableView::BeginCell(Table, 0);
                UI::Text(S("description"), SString_Literal(frame, S("Markdown source file, with a description far too long for its column")));
                UI::TableView::EndCell(Table);
                UI::TableView::BeginCell(Table, 1);
                UI::Text(S("size"), SString_Literal(frame, S("42 KB")), UI::TextOptions{}.Width(UI::SizeFill()));
                UI::TableView::EndCell(Table);
                UI::TableView::EndRow(Table);
            }
            const UI::TableView::Result tableResult = UI::TableView::End(Table);
            for (const UI::KeyboardOp& op : tableResult.Keyboard)
            {
                if (op.Kind == UI::KeyboardOpKind::Submit) ++Submits;
                else if (op.Kind == UI::KeyboardOpKind::Edit && op.Edit.Op == UI::Input::EditOp::Copy) ++Copies;
                else if (op.Kind == UI::KeyboardOpKind::Text && !SString_IsEmpty(op.Text)) ++Typed;
            }
            UI::Text(S("after"), SString_Literal(frame, S("After the table")));
        }
    };

    void GridColumnResizeSticks()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = GridCellApp::Initialize;
        config.Build = GridCellApp::Build;
        config.Shutdown = GridCellApp::Shutdown;
        Session* app = OpenApp(config, { 640, 400 }, false);
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        const SChar* width = S("query __col_hdr:0 --fields geometry.border");
        const u64 initial = QueryNumber(engine, width, { S("geometry"), S("border"), S("width") });

        DO(engine, "drag __col_resize:0 --by 40,0");
        DO(engine, "wait --frames 5");
        const u64 dragged = QueryNumber(engine, width, { S("geometry"), S("border"), S("width") });
        CHECK(initial != UINT64_MAX && dragged + 1 >= initial + 40 && dragged <= initial + 41);

        DO(engine, "click __col_resize:0 --count 2");
        DO(engine, "wait --frames 5");
        const u64 fitted = QueryNumber(engine, width, { S("geometry"), S("border"), S("width") });
        CHECK(fitted != UINT64_MAX && fitted > dragged);
        DO(engine, "click description --wait");
        DO(engine, "key --action edit.copy --wait");
        DO(engine, "key enter --wait");
        DO(engine, "key a --wait");
        CHECK(GridCellApp::Copies == 1 && GridCellApp::Submits == 1 && GridCellApp::Typed == 1);
        Close(app);
    }

    struct MultilineFieldApp
    {
        static inline UI::TextInput::State* Notes = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Notes = UI::TextInput::MakeState();
            const SChar* text = S("one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\nnine\nten");
            UI::TextInput::SetText(Notes, text, (u32)SStr_Length(text));
        }
        static void Shutdown() { UI::TextInput::ReleaseState(Notes); }
        static void Build() { UI::TextInput::Build(S("notes"), Notes, UI::TextInput::Options{}.Multiline().MaxLines(3).Width(UI::SizePixels(200))); }
    };

    void MultilineFieldScrolls()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = MultilineFieldApp::Initialize;
        config.Build = MultilineFieldApp::Build;
        config.Shutdown = MultilineFieldApp::Shutdown;
        Session* app = OpenApp(config, { 640, 400 }, true);
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        const SChar* scroll = S("query __text_input_scrollbar --fields data.scrollPixels,data.contentExtent,data.viewportExtent");
        CHECK(QueryNumber(engine, scroll, { S("data"), S("scrollPixels") }) == 0);

        DO(engine, "scroll notes --by 0,40 --wait");
        DO(engine, "wait --frames 5");
        const u64 wheeled = QueryNumber(engine, scroll, { S("data"), S("scrollPixels") });
        CHECK(wheeled > 0 && wheeled != UINT64_MAX);

        DO(engine, "click notes");
        DO(engine, "key --action edit.moveDocumentEnd --wait");
        const u64 content = QueryNumber(engine, scroll, { S("data"), S("contentExtent") });
        const u64 viewport = QueryNumber(engine, scroll, { S("data"), S("viewportExtent") });
        CHECK(QueryNumber(engine, scroll, { S("data"), S("scrollPixels") }) == content - viewport);

        DO(engine, "key --action edit.moveDocumentStart --wait");
        CHECK(QueryNumber(engine, scroll, { S("data"), S("scrollPixels") }) == 0);
        Close(app);
    }

    void GridCellTextDefaults()
    {
        Session* app = OpenFor<GridCellApp>({ 640, 400 });
        DO(app->Engine, "wait");

        DO(app->Engine, "assert description.wrap == false");
        DO(app->Engine, "assert description.overflow == ellipsis");
        DO(app->Engine, "assert description.truncated == true");
        DO(app->Engine, "assert description.alignment == middleLeft");
        DO(app->Engine, "assert size.alignment == middleRight");
        DO(app->Engine, "assert size.overflow == ellipsis");
        // The cell's defaults end with it.
        DO(app->Engine, "assert after.wrap == true");
        DO(app->Engine, "assert after.overflow == hidden");
        Close(app);
    }

    struct EnhancementsApp
    {
        static constexpr u32 c_nodes = 53;
        struct State
        {
            UI::TextInput::State* Field = nullptr;
            UI::TextInput::State* Bare = nullptr;
            UI::TreeView::State* Tree = nullptr;
            UI::Modal::State* Dialog = nullptr;
            UI::TreeView::Node Nodes[c_nodes] = {};
            u32 Submits = 0;
            u16 SubmitModifiers = 0;
            u64 Toggled = 0;
            bool Expanded = false;
            bool Automated = false;
            bool Armed = false;
            bool Shifted = false;
            u32 Jumps = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->Automated = UI::IsAutomated();
            g->Field = UI::TextInput::MakeState(64);
            g->Bare = UI::TextInput::MakeState(64);
            g->Tree = UI::TreeView::MakeState();
            g->Dialog = UI::Modal::MakeState();
            for (u64 i = 0; i < 50; ++i) g->Nodes[i] = { i + 1, 0, false };
            // A chain at the end, closed: 100 holds 101, which holds 102.
            g->Nodes[50] = { 100, 0, true };
            g->Nodes[51] = { 101, 100, true };
            g->Nodes[52] = { 102, 101, false };
        }
        static void Shutdown()
        {
            UI::TextInput::ReleaseState(g->Field);
            UI::TextInput::ReleaseState(g->Bare);
            UI::TreeView::ReleaseState(g->Tree);
            UI::Modal::ReleaseState(g->Dialog);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(8)).Gap(4));
            {
                const UI::TextInput::Result field = UI::TextInput::Build(S("field"), g->Field, UI::TextInput::Options{}.Width(UI::SizePixels(200)));
                if (field.Submitted)
                {
                    ++g->Submits;
                    g->SubmitModifiers = field.SubmitModifiers;
                }
                UI::TextInput::Build(S("bare"), g->Bare, UI::TextInput::Options{}.Bare().Width(UI::SizePixels(200)));
                if (UI::Button::Build(S("arm"), SString_Literal(frame, S("Arm"))).Activated()) g->Armed = true;
                // Content that arrives as the next press lands, as a completion's would.
                if (g->Armed && !g->Shifted && UI::IsMouseButtonDown()) g->Shifted = true;
                if (g->Shifted)
                {
                    UI::BeginContainer(S("late"), UI::ElementOptions{}.Height(UI::SizePixels(60)));
                    UI::EndContainer();
                }
                if (UI::Button::Build(S("jump"), SString_Literal(frame, S("Jump"))).Activated()) ++g->Jumps;
                if (UI::Button::Build(S("confirm"), SString_Literal(frame, S("Confirm"))).Activated()) UI::Modal::Open(g->Dialog);
                if (UI::Button::Build(S("reveal"), SString_Literal(frame, S("Reveal"))).Activated()) UI::TreeView::RevealNode(g->Tree, 102);

                UI::TreeView::Params params = {};
                params.Nodes = g->Nodes;
                params.NodeCount = c_nodes;
                params.NodesRevision = 1;
                UI::TreeView::Begin(S("tree"), g->Tree, params, UI::TreeView::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(120)));
                for (i64 row = UI::TreeView::FirstVisibleRow(g->Tree); row < UI::TreeView::LastVisibleRow(g->Tree); ++row)
                {
                    UI::TreeView::BeginRow(g->Tree, row);
                    SChar text[32];
                    SStr_Format(text, S("Row %llu"), (unsigned long long)UI::TreeView::Row(g->Tree, row).NodeID);
                    UI::Text(S("label"), SString_FromCStr(frame, text));
                    UI::TreeView::EndRow(g->Tree);
                }
                const UI::TreeView::Result tree = UI::TreeView::End(g->Tree);
                if (tree.Toggled)
                {
                    g->Toggled = tree.ToggledNodeID;
                    g->Expanded = tree.Expanded;
                }
            }
            UI::EndContainer();
            if (UI::Modal::IsOpen(g->Dialog))
                UI::Modal::Build(S("dialog"), g->Dialog,
                    UI::Modal::Options{}.Title(S("Delete")).Message(
                        S("C:\\Users\\someone\\Documents\\Projects\\a folder with a long name\\another folder\\report-final-final.docx will be moved to the Recycle Bin.")));
        }
    };

    void Enhancements()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = EnhancementsApp::Initialize;
        config.Build = EnhancementsApp::Build;
        config.Shutdown = EnhancementsApp::Shutdown;
        Session* app = OpenApp(config, { 640, 600 });
        Automation::Engine* engine = app->Engine;
        auto* g = EnhancementsApp::g;
        DO(engine, "wait");
        CHECK(g->Automated);

        // A bare field draws no hover or press overlay of its own.
        {
            const u64 x = QueryNumber(engine, S("query bare --fields geometry.border"), { S("geometry"), S("border"), S("x") });
            const u64 y = QueryNumber(engine, S("query bare --fields geometry.border"), { S("geometry"), S("border"), S("y") });
            const u64 h = QueryNumber(engine, S("query bare --fields geometry.border"), { S("geometry"), S("border"), S("height") });
            SChar ink[48];
            SStr_Format(ink, S("ink --at %llu,%llu"), (unsigned long long)(x + 4), (unsigned long long)(y + h / 2));
            auto colorAt = [&](SChar* out)
            {
                const Json::Value* color = Json::Get(Automation::Result(Automation::Run(engine, ink)), S("color"));
                SStr_Copy(out, 16, color && Json::IsString(color) ? Json::AsString(color) : S("none"));
            };
            SChar rest[16], hovered[16], pressed[16];
            colorAt(rest);
            DO(engine, "hover bare");
            DO(engine, "wait --frames 30");
            colorAt(hovered);
            SChar down[48];
            SStr_Format(down, S("pointer down %llu,%llu"), (unsigned long long)(x + 4), (unsigned long long)(y + h / 2));
            Do(engine, down, __LINE__);
            DO(engine, "wait --frames 30");
            colorAt(pressed);
            SStr_Format(down, S("pointer up %llu,%llu"), (unsigned long long)(x + 4), (unsigned long long)(y + h / 2));
            Do(engine, down, __LINE__);
            CHECK(!SStr_Compare(rest, hovered) && !SStr_Compare(rest, pressed));
        }

        // TextInput reports the keys held when Enter submitted it.
        DO(engine, "click field");
        DO(engine, "key Primary+enter");
        CHECK(g->Submits == 1 && Input::HasPrimaryModifier(g->SubmitModifiers));
        DO(engine, "key enter");
        CHECK(g->Submits == 2 && g->SubmitModifiers == 0);

        // A click whose target moves away as it lands fails instead of reporting ok.
        DO(engine, "click arm");
        FAILS(engine, "click jump", "moved_target");
        CHECK(g->Shifted && g->Jumps == 0);
        DO(engine, "click jump");
        CHECK(g->Jumps == 1);

        // The modal's message wraps to the dialog's width.
        DO(engine, "click confirm --wait");
        DO(engine, "assert --id __message .wrap == true");
        DO(engine, "assert --id __message .truncated == false");
        DO(engine, "key escape --wait");

        // Text selectors, and --in to scope them.
        DO(engine, "click --type collectionRow --text \"Row 2\" --in tree");
        CHECK(UI::TreeView::IsSelected(g->Tree, 2));
        DO(engine, "assert --text \"Row 2\"");
        FAILS(engine, "click --in tree", "invalid_arguments");

        // RevealNode opens the ancestors and scrolls the node into view; the cached rows follow.
        const u32 revision = UI::TreeView::ExpansionRevision(g->Tree);
        DO(engine, "assert __row:102 missing");
        DO(engine, "click reveal --wait");
        DO(engine, "assert __row:102");
        DO(engine, "assert __row:102.selected == true");
        CHECK(UI::TreeView::IsExpanded(g->Tree, 100) && UI::TreeView::IsExpanded(g->Tree, 101));
        CHECK(UI::TreeView::ExpansionRevision(g->Tree) != revision);
        CHECK(g->Toggled == 0);

        // A toggle by the user is reported.
        DO(engine, "click __row:101");
        DO(engine, "key arrow-left --wait");
        CHECK(g->Toggled == 101 && !g->Expanded);
        DO(engine, "assert __row:102 missing");

        // Clicking the expand chevron schedules a follow-up frame so children appear without moving the mouse.
        DO(engine, "click __tv_chevron --in __row:101 --wait");
        CHECK(g->Toggled == 101 && g->Expanded);
        DO(engine, "assert __row:102");
        Close(app);
    }

    struct CssLayoutApp
    {
        static inline UI::SplitView::State* Split = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Split = UI::SplitView::MakeState(0.7f);
        }

        static void Shutdown() { UI::SplitView::ReleaseState(Split); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            {
                UI::BeginContainer(S("buttons"), UI::ElementOptions{}.Row().Gap(8));
                UI::Button::Build(S("one"), SString_Literal(frame, S("One")));
                UI::Button::Build(S("two"), SString_Literal(frame, S("Two")));
                UI::EndContainer();

                UI::BeginContainer(S("narrow"), UI::ElementOptions{}.Width(UI::SizePixels(300)));
                UI::BeginContainer(S("texts"), UI::ElementOptions{}.Row().Gap(8));
                UI::Text(S("left"), SString_Literal(frame, S("The quick brown fox jumps over the lazy dog again and again")));
                UI::Text(S("right"), SString_Literal(frame, S("Pack my box with five dozen liquor jugs and then some more")));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("side"), UI::ElementOptions{}.Row());
                UI::Text(S("caption"), SString_Literal(frame, S("Caption")));
                UI::BeginContainer(S("info"), UI::ElementOptions{});
                UI::Text(S("info_text"), SString_Literal(frame, S("Info")));
                UI::EndContainer();
                UI::EndContainer();

                UI::Text(S("short"), SString_Literal(frame, S("Short")));
                UI::BeginContainer(S("fixed"), UI::ElementOptions{}.Width(UI::SizePixels(50)).Height(UI::SizePixels(10)));
                UI::EndContainer();

                UI::BeginContainer(S("tiny"), UI::ElementOptions{}.Width(UI::SizePixels(60)));
                UI::Text(S("long_word"), SString_Literal(frame, S("Supercalifragilisticexpialidocious")));
                UI::EndContainer();

                UI::BeginContainer(S("box"), UI::ElementOptions{}.Margin(UI::Margin(20)).Width(UI::SizePixels(100)).Height(UI::SizePixels(40)).Padding(UI::Padding(10)).Border(UI::Border(2)));
                UI::BeginContainer(S("cover"), UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(0)));
                UI::EndContainer();
                UI::BeginContainer(S("badge"), UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(-5, UI::InsetAuto, UI::InsetAuto, -5)).Width(UI::SizePixels(8)).Height(UI::SizePixels(8)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("grow_max_row"), UI::ElementOptions{}.Row().Width(UI::SizePixels(100)).Height(UI::SizePixels(10)));
                UI::BeginContainer(S("grow_max_a"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(10)).FlexGrow(1));
                UI::EndContainer();
                UI::BeginContainer(S("grow_max_b"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(10)).FlexGrow(1).MaxWidth(UI::SizePixels(40)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("grow_min_row"), UI::ElementOptions{}.Row().Width(UI::SizePixels(100)).Height(UI::SizePixels(10)));
                UI::BeginContainer(S("grow_min_a"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(10)).FlexGrow(1));
                UI::EndContainer();
                UI::BeginContainer(S("grow_min_b"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(10)).FlexGrow(1).MinWidth(UI::SizePixels(60)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("auto_pct_parent"), UI::ElementOptions{}.Column().AlignSelf(UI::AlignSelf::Start).Width(UI::SizeFit()).Height(UI::SizeFit()));
                UI::BeginContainer(S("auto_pct_fixed"), UI::ElementOptions{}.Width(UI::SizePixels(30)).Height(UI::SizePixels(20)));
                UI::EndContainer();
                UI::BeginContainer(S("auto_pct_child"), UI::ElementOptions{}.Width(UI::SizePercent(50)).Height(UI::SizePixels(20)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("zero_abs_parent"), UI::ElementOptions{}.Width(UI::SizeFit()).Height(UI::SizeFit()));
                UI::BeginContainer(S("zero_abs_child"), UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(10, UI::InsetAuto, UI::InsetAuto, 10)).Width(UI::SizePixels(40)).Height(UI::SizePixels(25)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("fixed_cross_row"), UI::ElementOptions{}.Row().Width(UI::SizePixels(100)).Height(UI::SizePixels(40)));
                UI::BeginContainer(S("fixed_cross_stretch"), UI::ElementOptions{}.Width(UI::SizePixels(20)).Height(UI::SizeFit()));
                UI::EndContainer();
                UI::BeginContainer(S("fixed_cross_tall"), UI::ElementOptions{}.Width(UI::SizePixels(20)).Height(UI::SizePixels(120)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("nowrap_ac_row"), UI::ElementOptions{}.Row().Width(UI::SizePixels(100)).Height(UI::SizePixels(50)).AlignItems(UI::AlignItems::Stretch).AlignContent(UI::AlignContent::Start));
                UI::BeginContainer(S("nowrap_ac_child"), UI::ElementOptions{}.Width(UI::SizePixels(20)).Height(UI::SizeFit()));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("minh_zero_col"), UI::ElementOptions{}.Column().Width(UI::SizePixels(300)).Height(UI::SizePixels(200)));
                UI::BeginContainer(S("minh_zero_body"), UI::ElementOptions{}.Row().FlexGrow(1).MinHeight(UI::SizePixels(0)));
                UI::SplitView::Begin(S("minh_zero_split"), Split, UI::SplitView::Options{}.Column().MinFirst(40).MinSecond(40));
                UI::SplitView::BeginItem(Split, 0);
                UI::BeginContainer(S("minh_zero_top"), UI::ElementOptions{}.Height(UI::SizePixels(400)));
                UI::EndContainer();
                UI::SplitView::EndItem(Split);
                UI::SplitView::BeginItem(Split, 1);
                UI::BeginContainer(S("minh_zero_bot"), UI::ElementOptions{}.Height(UI::SizePixels(400)));
                UI::EndContainer();
                UI::SplitView::EndItem(Split);
                UI::SplitView::End(Split);
                UI::EndContainer();
                UI::BeginContainer(S("minh_zero_footer"), UI::ElementOptions{}.Height(UI::SizePixels(24)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("minh_floor_col"), UI::ElementOptions{}.Column().Width(UI::SizePixels(200)).Height(UI::SizePixels(110)));
                UI::BeginContainer(S("minh_floor_body"), UI::ElementOptions{}.Row().FlexGrow(1).MinHeight(UI::SizePixels(100)));
                UI::BeginContainer(S("minh_floor_tall"), UI::ElementOptions{}.Width(UI::SizePixels(50)).Height(UI::SizePixels(300)));
                UI::EndContainer();
                UI::EndContainer();
                UI::BeginContainer(S("minh_floor_footer"), UI::ElementOptions{}.Height(UI::SizePixels(24)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("minh_auto_col"), UI::ElementOptions{}.Column().Width(UI::SizePixels(200)).Height(UI::SizePixels(140)));
                UI::BeginContainer(S("minh_auto_body"), UI::ElementOptions{}.Row().FlexGrow(1));
                UI::BeginContainer(S("minh_auto_tall"), UI::ElementOptions{}.Width(UI::SizePixels(50)).Height(UI::SizePixels(300)));
                UI::EndContainer();
                UI::EndContainer();
                UI::BeginContainer(S("minh_auto_footer"), UI::ElementOptions{}.Height(UI::SizePixels(24)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("minw_zero_row"), UI::ElementOptions{}.Row().Width(UI::SizePixels(200)).Height(UI::SizePixels(40)));
                UI::BeginContainer(S("minw_zero_body"), UI::ElementOptions{}.Row().FlexGrow(1).MinWidth(UI::SizePixels(0)));
                UI::BeginContainer(S("minw_zero_clip"), UI::ElementOptions{}.Overflow(UI::Overflow::Hidden));
                UI::BeginContainer(S("minw_zero_wide"), UI::ElementOptions{}.Width(UI::SizePixels(500)).Height(UI::SizePixels(20)));
                UI::EndContainer();
                UI::EndContainer();
                UI::EndContainer();
                UI::BeginContainer(S("minw_zero_end"), UI::ElementOptions{}.Width(UI::SizePixels(40)).Height(UI::SizePixels(20)));
                UI::EndContainer();
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void CssFlexLayout()
    {
        Session* app = OpenFor<CssLayoutApp>({ 640, 600 });
        DO(app->Engine, "wait --frames 2");

        auto Border = [&](const SChar* id, const SChar* field)
        {
            SChar line[96];
            SStr_Format(line, S("query %s --fields geometry.border"), id);
            return QueryNumber(app->Engine, line, { S("geometry"), S("border"), field });
        };

        const u64 buttonHeight = Border(S("one"), S("height"));
        CHECK(buttonHeight != UINT64_MAX && Border(S("buttons"), S("height")) == buttonHeight);

        const u64 lineHeight = Border(S("short"), S("height"));
        CHECK(Border(S("texts"), S("width")) <= 300);
        CHECK(Border(S("left"), S("width")) < 300 && Border(S("right"), S("width")) < 300);
        CHECK(Border(S("left"), S("height")) > lineHeight && Border(S("right"), S("height")) > lineHeight);

        CHECK(Border(S("info"), S("width")) == Border(S("info_text"), S("width")));
        CHECK(Border(S("short"), S("width")) == Border(S("root"), S("width")));
        CHECK(Border(S("fixed"), S("width")) == 50);

        CHECK(Border(S("long_word"), S("height")) == lineHeight);

        const u64 boxX = Border(S("box"), S("x"));
        const u64 boxY = Border(S("box"), S("y"));
        CHECK(Border(S("cover"), S("x")) == boxX + 2 && Border(S("cover"), S("y")) == boxY + 2);
        CHECK(Border(S("cover"), S("width")) == 96 && Border(S("cover"), S("height")) == 36);
        CHECK(Border(S("badge"), S("x")) == boxX - 3 && Border(S("badge"), S("y")) == boxY - 3);

        CHECK(Border(S("grow_max_a"), S("width")) == 60 && Border(S("grow_max_b"), S("width")) == 40);
        CHECK(Border(S("grow_min_a"), S("width")) == 40 && Border(S("grow_min_b"), S("width")) == 60);
        CHECK(Border(S("auto_pct_parent"), S("width")) == 30 && Border(S("auto_pct_child"), S("width")) == 0);
        CHECK(Border(S("zero_abs_child"), S("width")) == 40 && Border(S("zero_abs_child"), S("height")) == 25);
        CHECK(Border(S("fixed_cross_stretch"), S("height")) == 40);
        CHECK(Border(S("nowrap_ac_child"), S("height")) == 50);

        CHECK(Border(S("minh_zero_body"), S("height")) == 176);
        CHECK(Border(S("minh_zero_footer"), S("y")) == Border(S("minh_zero_col"), S("y")) + 176);
        CHECK(Border(S("minh_floor_body"), S("height")) == 100);
        CHECK(Border(S("minh_auto_body"), S("height")) == 300);
        CHECK(Border(S("minw_zero_body"), S("width")) == 160);
        CHECK(Border(S("minw_zero_end"), S("x")) == Border(S("minw_zero_row"), S("x")) + 160);
        Close(app);
    }

    template <int Instance, u32 Count, bool Divider, u32 Active>
    struct TabStripTestApp
    {
        static inline UI::Tabs::State* Strip = nullptr;
        static inline UI::Tabs::HitTestResult NewTabHit = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Strip = UI::Tabs::MakeState();
            NewTabHit = {};
        }

        static void Shutdown() { UI::Tabs::ReleaseState(Strip); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::Tabs::Item items[Count] = {};
            for (u32 i = 0; i < Count; ++i)
            {
                items[i].Label = SString_Literal(frame, S("Tab"));
                items[i].StableID = i + 1;
            }
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::Tabs::Begin(S("strip"), Strip, UI::Tabs::Options{}.Width(UI::SizeFill()).Height(UI::SizeFill()).ShowCloseButtons().ShowNewTabButton().ShowNewTabDivider(Divider));
            UI::Tabs::BarResult bar = UI::Tabs::BuildBar(Strip, items, Count, (i32)Active);
            if (bar.Geometry.ContentEnd > bar.Geometry.List.Left)
                NewTabHit = UI::Tabs::HitTestBar(Strip, { bar.Geometry.ContentEnd - 2, bar.Geometry.List.Bottom - UI::Tabs::TabHeight() / 2 });
            UI::Tabs::BeginContent(Strip, S("content"));
            UI::Tabs::EndContent(Strip);
            UI::Tabs::End(Strip);
            UI::EndContainer();
        }
    };

    template <int Instance, u32 Count, bool Divider = false, u32 Active = 0>
    u64 CheckNewTabFollowsTabs(bool overflows)
    {
        using App = TabStripTestApp<Instance, Count, Divider, Active>;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait --frames 2");

        SChar lastTab[64] = {};
        SStr_Format(lastTab, S("query __tabs_item:%u --fields geometry.border"), Count);
        const SChar* newTab = S("query __tabs_newtab --fields geometry.border");
        const SChar* bar = S("query __tabs_bar --fields geometry.border");
        auto Border = [&](const SChar* line, const SChar* field) { return QueryNumber(app->Engine, line, { S("geometry"), S("border"), field }); };

        const SChar* list = S("query __tabs_scroll --fields geometry.border");
        const u64 listRight = Border(list, S("x")) + Border(list, S("width"));
        const u64 lastRight = Border(lastTab, S("x")) + Border(lastTab, S("width"));
        const u64 tabRight = lastRight < listRight ? lastRight : listRight;
        CHECK((QueryNumber(app->Engine, S("query __tabs_scroll --fields scroll"), { S("scroll"), S("overflowWidth") }) > 0) == overflows);
        const u64 newTabLeft = Border(newTab, S("x"));
        const u64 newTabRight = newTabLeft + Border(newTab, S("width"));
        const u64 barRight = Border(bar, S("x")) + Border(bar, S("width"));
        u64 followsFrom = tabRight;
        if constexpr (Divider && Active == Count - 1)
        {
            CHECK(QueryCount(app->Engine, S("query __tabs_newtab_divider")) == 0);
        }
        else if constexpr (Divider)
        {
            const SChar* divider = S("query __tabs_newtab_divider --fields geometry.border");
            const u64 dividerLeft = Border(divider, S("x"));
            const u64 dividerRight = dividerLeft + Border(divider, S("width"));
            const u64 glyphLeft = QueryNumber(app->Engine, S("query __tabs_newtab --fields geometry.content"), { S("geometry"), S("content"), S("x") });
            u64 closeRight = 0;
            const Json::Value* closes = Automation::Result(Automation::Run(app->Engine, S("query --id __tabs_close --fields geometry.content")));
            for (u32 i = 0; closes && Json::IsArray(closes) && i < closes->ArrayValue.Count; ++i)
            {
                const Json::Value* geometry = Json::Get(&closes->ArrayValue.Items[i], S("geometry"));
                const Json::Value* content = geometry ? Json::Get(geometry, S("content")) : nullptr;
                if (!content) continue;
                const u64 right = (u64)Json::AsUInt(Json::Get(content, S("x"))) + Json::AsUInt(Json::Get(content, S("width")));
                if (right > closeRight) closeRight = right;
            }
            if (overflows) CHECK(dividerLeft > tabRight && dividerRight < glyphLeft);
            else CHECK(dividerLeft > tabRight && closeRight > 0 && dividerLeft - closeRight == glyphLeft - dividerRight);
            CHECK(Border(divider, S("height")) > 0);
            followsFrom = dividerRight;
        }
        CHECK(newTabLeft >= followsFrom && newTabLeft <= followsFrom + 16);
        CHECK(newTabRight <= barRight);
        CHECK(Border(newTab, S("width")) == Border(newTab, S("height")));
        if (!overflows) CHECK(newTabRight + 200 < barRight);
        CHECK(App::NewTabHit.Index == -1 && App::NewTabHit.OnBar);
        Close(app);
        return newTabLeft - tabRight;
    }

    void NewTabFollowsTabs()
    {
        const u64 plainGap = CheckNewTabFollowsTabs<80, 2>(false);
        CheckNewTabFollowsTabs<81, 12>(true);
        CheckNewTabFollowsTabs<82, 12, true>(true);
        const u64 lastActiveGap = CheckNewTabFollowsTabs<83, 2, true, 1>(false);
        CHECK(lastActiveGap == plainGap);
    }

    template <int Instance>
    struct TearOutApp
    {
        static inline UI::Tabs::State* Strip = nullptr;
        static inline UI::Tabs::BarDrag Drag = {};
        static inline bool PinFirst = false;
        static inline bool Reordered = false;
        static inline bool Clicked = false;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Strip = UI::Tabs::MakeState();
            Drag = {};
            PinFirst = Reordered = Clicked = false;
        }

        static void Shutdown() { UI::Tabs::ReleaseState(Strip); }

        static void Build()
        {
            UI::Tabs::Item items[3] = {};
            for (u32 i = 0; i < 3; ++i)
            {
                items[i].Label = SString_Literal(UI::GetArena(), S("Tab"));
                items[i].StableID = i + 1;
            }
            items[0].Pinned = PinFirst;
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::Tabs::Begin(S("strip"), Strip, UI::Tabs::Options{}.AllowReorder().AllowTearOut());
            const UI::Tabs::BarResult bar = UI::Tabs::BuildBar(Strip, items, 3, 0);
            if (bar.Drag.Active || bar.Drag.EndedOutside) Drag = bar.Drag;
            Reordered |= bar.TabsReordered;
            Clicked |= bar.ClickedIndex >= 0;
            UI::Tabs::BeginContent(Strip, S("content"));
            UI::ResultFromElement(&UI::MakeElement(S("second_source"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Clickable().Draggable()));
            UI::Tabs::EndContent(Strip);
            UI::Tabs::End(Strip);
            UI::EndContainer();
        }
    };

    // Send the entire gesture before the next frame, without intermediate builds.
    void DragBurst(Session* app, const SChar* id, i32 dx, i32 dy, bool returnToOrigin = false)
    {
        auto* queue = Host::Offscreen::GetEvents(app->Host);
        const i32 x = (i32)(QueryBorderDim(app->Engine, id, S("x")) + QueryBorderDim(app->Engine, id, S("width")) / 2);
        const i32 y = (i32)(QueryBorderDim(app->Engine, id, S("y")) + QueryBorderDim(app->Engine, id, S("height")) / 2);
        EventQueue::PostPointerMove(queue, x, y);
        EventQueue::PostPointerButton(queue, Input::PointerButton::Left, true, 0);
        EventQueue::PostPointerMove(queue, x + dx, y + dy);
        if (returnToOrigin) EventQueue::PostPointerMove(queue, x, y);
        EventQueue::PostPointerButton(queue, Input::PointerButton::Left, false, 0);
        DO(app->Engine, "wait --frames 1");
    }

    void TabReorderUsesCurrentItems()
    {
        using App = TearOutApp<85>;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        DragBurst(app, S("__tabs_item:2"), 30, 0, true);
        CHECK(!App::Clicked && !App::Reordered);
        DragBurst(app, S("__tabs_item:2"), 2, 0);
        CHECK(App::Clicked && !App::Reordered);
        App::PinFirst = true;
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "drag __tabs_item:1 --to __tabs_item:3 --wait");
        CHECK(!App::Reordered);
        App::PinFirst = false;
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "drag __tabs_item:1 --to __tabs_item:3 --wait");
        CHECK(App::Reordered);
        Close(app);
    }

    void TabTearOutReportsOutside()
    {
        using App = TearOutApp<84>;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait --frames 2");

        auto Border = [&](const SChar* field) { return QueryNumber(app->Engine, S("query __tabs_item:2 --fields geometry.border"), { S("geometry"), S("border"), field }); };
        const u64 x = Border(S("x")) + Border(S("width")) / 2;
        const u64 y = Border(S("y")) + Border(S("height")) / 2;
        auto Pointer = [&](const SChar* action, u64 px, u64 py)
        {
            SChar command[64];
            SStr_Format(command, S("pointer %s %llu,%llu"), action, (unsigned long long)px, (unsigned long long)py);
            Do(app->Engine, command, __LINE__);
        };
        Pointer(S("move"), x, y);
        Pointer(S("down"), x, y);
        Pointer(S("move"), x + 10, y);
        Pointer(S("move"), x, y + 200);
        DO(app->Engine, "wait --frames 3");
        CHECK(App::Drag.Active && App::Drag.OutsideBar && App::Drag.StableID == 2);
        // The release belongs to the tab even if another drag starts before the next build.
        auto* queue = Host::Offscreen::GetEvents(app->Host);
        EventQueue::PostPointerButton(queue, Input::PointerButton::Left, false, 0);
        EventQueue::PostPointerButton(queue, Input::PointerButton::Left, true, 0);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::GetDragState().DragID.IsValid());
        Pointer(S("up"), x, y + 200);
        DO(app->Engine, "wait --frames 2");
        CHECK(App::Drag.EndedOutside && App::Drag.StableID == 2);
        CHECK(!App::Reordered && !App::Clicked);
        Close(app);
    }

    template <int Instance>
    struct LongStripApp
    {
        static constexpr u32 c_count = 12;
        static inline UI::Tabs::State* Strip = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*) { Strip = UI::Tabs::MakeState(); }
        static void Shutdown() { UI::Tabs::ReleaseState(Strip); }

        static void Build()
        {
            UI::Tabs::Item items[c_count] = {};
            for (u32 i = 0; i < c_count; ++i)
            {
                items[i].Label = SString_Literal(UI::GetArena(), S("Document"));
                items[i].StableID = i + 1;
            }
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::Tabs::Begin(S("strip"), Strip, UI::Tabs::Options{}.AllowReorder().ShowCloseButtons());
            UI::Tabs::BuildBar(Strip, items, c_count, 0);
            UI::Tabs::BeginContent(Strip, S("content"));
            UI::Tabs::EndContent(Strip);
            UI::Tabs::End(Strip);
            UI::EndContainer();
        }
    };

    void DraggedTabKeepsContentWhileScrolling()
    {
        using App = LongStripApp<85>;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait --frames 2");

        const SChar* tab = S("query __tabs_item:1 --fields geometry");
        const SChar* list = S("query __tabs_scroll --fields geometry.border,scroll");
        auto Number = [&](const SChar* line, std::initializer_list<const SChar*> path) { return (i64)QueryNumber(app->Engine, line, path); };
        const i64 y = Number(tab, { S("geometry"), S("border"), S("y") }) + Number(tab, { S("geometry"), S("border"), S("height") }) / 2;
        const i64 listRight = Number(list, { S("geometry"), S("border"), S("x") }) + Number(list, { S("geometry"), S("border"), S("width") });
        auto Pointer = [&](const SChar* action, i64 px)
        {
            SChar command[64];
            SStr_Format(command, S("pointer %s %lld,%lld"), action, (long long)px, (long long)y);
            Do(app->Engine, command, __LINE__);
        };
        Pointer(S("move"), 60);
        Pointer(S("down"), 60);
        Pointer(S("move"), 90);
        Pointer(S("move"), listRight - 4);
        DO(app->Engine, "wait --frames 40");
        CHECK(Number(list, { S("scroll"), S("x") }) > 0);

        const Json::Value* found = Automation::Result(Automation::Run(app->Engine, tab));
        const Json::Value* geometry = found && Json::IsArray(found) && found->ArrayValue.Count == 1 ? Json::Get(&found->ArrayValue.Items[0], S("geometry")) : nullptr;
        auto Signed = [](const Json::Value* v) { return (i64)Json::AsNumber(v); };
        const i64 left = Signed(Json::Get(Json::Get(geometry, S("border")), S("x"))) + Signed(Json::Get(Json::Get(geometry, S("transform")), S("translateX")));
        CHECK(left + 40 <= listRight);
        auto ColorAt = [&](i64 x, i64 atY)
        {
            SChar command[48];
            SStr_Format(command, S("ink --at %lld,%lld"), (long long)x, (long long)atY);
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(app->Engine, command)), S("color"));
            u64 hash = 0;
            for (const SChar* c = color && Json::IsString(color) ? Json::AsString(color) : S(""); *c; ++c) hash = hash * 31 + (u64)*c;
            return hash;
        };
        const u64 background = ColorAt(left + 4, y);
        bool drawsLabel = false;
        for (i64 x = left + 8; x < left + 40 && !drawsLabel; ++x) drawsLabel = ColorAt(x, y) != background;
        CHECK(drawsLabel);
        Pointer(S("up"), listRight - 4);
        Close(app);
    }

    template <int Instance>
    struct FocusRevealApp
    {
        static constexpr const SChar* c_outer[6] = { S("o0"), S("o1"), S("o2"), S("o3"), S("o4"), S("o5") };
        static constexpr const SChar* c_inner[6] = { S("i0"), S("i1"), S("i2"), S("i3"), S("i4"), S("i5") };

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("outer"), UI::ElementOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(200)).Column().Gap(UI::Sp(40)).Overflow(UI::Overflow::Auto));
            for (u32 i = 0; i < 6; ++i) UI::Button::Build(c_outer[i], SString_Literal(frame, S("Outer")));
            UI::BeginContainer(S("inner"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(90)).FlexShrink(0).Column().Gap(UI::Sp(30)).Overflow(UI::Overflow::Auto));
            for (u32 i = 0; i < 6; ++i) UI::Button::Build(c_inner[i], SString_Literal(frame, S("Inner")));
            UI::EndContainer();
            UI::EndContainer();
        }
    };

    void FocusScrollsIntoView()
    {
        using App = FocusRevealApp<86>;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait --frames 2");

        auto Box = [&](const SChar* line, i64* top, i64* bottom)
        {
            const Json::Value* found = Automation::Result(Automation::Run(app->Engine, line));
            const Json::Value* border = found && Json::IsArray(found) && found->ArrayValue.Count == 1 ? Json::Get(Json::Get(&found->ArrayValue.Items[0], S("geometry")), S("border")) : nullptr;
            const Json::Value* y = Json::Get(border, S("y"));
            const Json::Value* h = Json::Get(border, S("height"));
            *top = (i64)Json::AsNumber(y, -1);
            *bottom = *top + (i64)Json::AsNumber(h);
        };
        i64 outerTop = 0, outerBottom = 0, innerTop = 0, innerBottom = 0;
        Box(S("query outer --fields geometry.border"), &outerTop, &outerBottom);

        u32 hidden = 0, inside = 0;
        bool reachedLast = false;
        for (u32 step = 0; step < 14 && !reachedLast; ++step)
        {
            DO(app->Engine, "key tab --wait");
            const Json::Value* root = Automation::Result(Automation::Run(app->Engine, S("query --depth 0 --fields focus")));
            const Json::Value* focus = Json::Get(root, S("focus"));
            SChar line[96];
            SStr_Format(line, S("query --element %s --fields id,geometry.border"), Json::IsString(focus) ? Json::AsString(focus) : S("0x0"));
            const Json::Value* found = Automation::Result(Automation::Run(app->Engine, line));
            SChar id[32] = {};
            SStr_Copy(id, found && Json::IsArray(found) && found->ArrayValue.Count == 1 ? Json::AsString(Json::Get(&found->ArrayValue.Items[0], S("id"))) : S(""));
            i64 top = 0, bottom = 0;
            Box(line, &top, &bottom);
            if (top < outerTop || bottom > outerBottom) hidden++;
            if (id[0] == u'i')
            {
                inside++;
                Box(S("query inner --fields geometry.border"), &innerTop, &innerBottom);
                if (top < innerTop || bottom > innerBottom) hidden++;
            }
            reachedLast = !SStr_Compare(id, S("i5"));
        }
        CHECK(reachedLast && inside == 6 && hidden == 0);
        CHECK(QueryNumber(app->Engine, S("query outer --fields scroll"), { S("scroll"), S("y") }) > 0);
        CHECK(QueryNumber(app->Engine, S("query inner --fields scroll"), { S("scroll"), S("y") }) > 0);
        DO(app->Engine, "key shift+tab --wait");
        DO(app->Engine, "key shift+tab --wait");
        DO(app->Engine, "key shift+tab --wait");
        DO(app->Engine, "key shift+tab --wait");
        DO(app->Engine, "key shift+tab --wait");
        DO(app->Engine, "key shift+tab --wait");
        CHECK(QueryNumber(app->Engine, S("query inner --fields scroll"), { S("scroll"), S("y") }) == 0);
        Close(app);
    }

    struct EmptyFocusScopeApp
    {
        static inline UI::Modal::State* Modal = nullptr;
        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Modal = UI::Modal::MakeState();
            UI::Modal::Open(Modal);
        }
        static void Shutdown()
        {
            UI::Modal::ReleaseState(Modal);
            Modal = nullptr;
        }
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::Button::Build(S("bg_btn"), SString_Literal(frame, S("Background")));
            UI::Modal::Begin(S("empty_modal"), Modal, UI::Modal::Options{}.Dismissable(false));
            if (UI::Modal::AcceptsContent(Modal))
            {
                UI::Text(S("line_a"), SString_Literal(frame, S("One")));
                UI::Text(S("line_b"), SString_Literal(frame, S("Two")));
            }
            UI::Modal::End(Modal);
            CHECK(!UI::Modal::AcceptsContent(Modal));
        }
    };

    void EmptyFocusScopeTabTerminates()
    {
        Session* app = OpenFor<EmptyFocusScopeApp>();
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "key tab --wait");
        DO(app->Engine, "key Shift+tab --wait");
        DO(app->Engine, "assert bg_btn.state.keyboardFocus == none");
        Close(app);
    }

    template <int Instance>
    struct ScrollBehaviourApp
    {
        static void Lines(const SChar* id, u32 count)
        {
            static constexpr const SChar* c_ids[12] = { S("l0"), S("l1"), S("l2"), S("l3"), S("l4"), S("l5"), S("l6"), S("l7"), S("l8"), S("l9"), S("l10"), S("l11") };
            UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(12)).FlexShrink(0));
            for (u32 i = 0; i < count; ++i) UI::Text(c_ids[i], SString_Literal(UI::GetArena(), S("Line of text")));
            UI::EndContainer();
        }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Gap(UI::Sp(20)));
            UI::BeginContainer(S("outer"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(240)).Column().Gap(UI::Sp(10)).Overflow(UI::Overflow::Auto));
            Lines(S("above"), 4);
            UI::BeginContainer(S("inner"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(100)).FlexShrink(0).Column().Overflow(UI::Overflow::Auto));
            Lines(S("inside"), 12);
            UI::EndContainer();
            Lines(S("below"), 12);
            UI::EndContainer();
            UI::BeginContainer(S("wide"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(150)).Column().Overflow(UI::Overflow::Auto));
            UI::BeginContainer(S("sheet"), UI::ElementOptions{}.Width(UI::SizePixels(500)).Height(UI::SizePixels(400)).FlexShrink(0));
            UI::EndContainer();
            UI::EndContainer();
            UI::BeginContainer(S("strip"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(150)).Row().Overflow(UI::Overflow::Auto));
            UI::BeginContainer(S("tile"), UI::ElementOptions{}.Width(UI::SizePixels(500)).Height(UI::SizePixels(400)).FlexShrink(0));
            UI::EndContainer();
            UI::EndContainer();
            UI::EndContainer();
        }
    };

    void ScrollingBehaviour()
    {
        using App = ScrollBehaviourApp<87>;
        Session* app = OpenFor<App>({ 900, 480 });
        DO(app->Engine, "wait --frames 2");
        auto Scroll = [&](const SChar* id, const SChar* axis)
        {
            SChar line[64];
            SStr_Format(line, S("query %s --fields scroll"), id);
            return QueryNumber(app->Engine, line, { S("scroll"), axis });
        };

        DO(app->Engine, "pointer move 100,20");
        DO(app->Engine, "key page-down --wait");
        CHECK(Scroll(S("outer"), S("y")) > 100);
        DO(app->Engine, "key end --wait");
        CHECK(Scroll(S("outer"), S("y")) == QueryNumber(app->Engine, S("query outer --fields scroll"), { S("scroll"), S("overflowHeight") }));
        DO(app->Engine, "key home --wait");
        CHECK(Scroll(S("outer"), S("y")) == 0);

        DO(app->Engine, "scroll inner --by 0,2000 --wait");
        const u64 innerEnd = Scroll(S("inner"), S("y"));
        CHECK(innerEnd > 0 && Scroll(S("outer"), S("y")) == 0);
        DO(app->Engine, "scroll inner --by 0,120 --wait");
        CHECK(Scroll(S("inner"), S("y")) == innerEnd && Scroll(S("outer"), S("y")) > 0);

        CHECK(QueryCount(app->Engine, S("query --type scrollbar --in wide")) == 2);
        SChar horizontalBar[32] = {};
        u32 horizontalBars = 0;
        const Json::Value* bars = Automation::Result(Automation::Run(app->Engine, S("query --type scrollbar --in wide --fields data.horizontal")));
        for (u32 i = 0; bars && Json::IsArray(bars) && i < bars->ArrayValue.Count; ++i)
        {
            const Json::Value* bar = &bars->ArrayValue.Items[i];
            if (!Json::AsBool(Json::Get(Json::Get(bar, S("data")), S("horizontal")))) continue;
            horizontalBars++;
            SStr_Copy(horizontalBar, Json::AsString(Json::Get(bar, S("elementId"))));
        }
        CHECK(horizontalBars == 1);
        SChar drag[96];
        SStr_Format(drag, S("drag --element %s --offset 20,4 --by 60,0 --wait"), horizontalBar);
        Do(app->Engine, drag, __LINE__);
        CHECK(Scroll(S("wide"), S("x")) > 0);

        DO(app->Engine, "scroll strip --by 0,120 --wait");
        CHECK(Scroll(S("strip"), S("y")) > 0 && Scroll(S("strip"), S("x")) == 0);
        Close(app);
    }

    template <int Instance>
    struct CollectionsTestApp
    {
        static constexpr i64 c_listRows = 2000;
        static constexpr i64 c_tableRows = 50;
        static constexpr i64 c_treeNodes = 5;

        struct State
        {
            UI::ListView::State* List = nullptr;
            UI::TreeView::State* Tree = nullptr;
            UI::TreeView::State* SizedTree = nullptr;
            UI::TableView::State* Table = nullptr;
            UI::ListView::RowInfo Rows[c_listRows] = {};
            u64 Order[c_listRows] = {};
            UI::TreeView::Node Nodes[2][c_treeNodes] = {};
            u64 TableIDs[c_tableRows] = {};
            i64 TableCount = c_tableRows;
            u32 Moves = 0;
            u32 RowDrags = 0;
            u32 RowClicks = 0;
            bool CustomDrag = false;
        };
        static inline State* g = nullptr;

        static i64 IndexOf(u64 key)
        {
            for (i64 i = 0; i < c_listRows; ++i)
                if (g->Order[i] == key) return i;
            return -1;
        }

        static void Apply(const UI::ListView::ReorderMove& move)
        {
            const i64 from = IndexOf(move.SourceKey);
            if (from < 0 || (move.LastSourceKey && move.LastSourceKey != move.SourceKey)) return;
            memmove(&g->Order[from], &g->Order[from + 1], sizeof(u64) * (size_t)(c_listRows - from - 1));
            const i64 anchor = IndexOf(move.AnchorKey);
            if (anchor < 0) return;
            const i64 to = anchor + (move.After ? 1 : 0);
            memmove(&g->Order[to + 1], &g->Order[to], sizeof(u64) * (size_t)(c_listRows - to - 1));
            g->Order[to] = move.SourceKey;
            ++g->Moves;
        }

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->List = UI::ListView::MakeState();
            g->Tree = UI::TreeView::MakeState();
            g->SizedTree = UI::TreeView::MakeState();
            g->Table = UI::TableView::MakeState();
            for (i64 i = 0; i < c_listRows; ++i) g->Order[i] = (u64)i + 1;
            for (i64 i = 0; i < c_tableRows; ++i) g->TableIDs[i] = 5001 + (u64)i;
            UI::TreeView::State* trees[2] = { g->Tree, g->SizedTree };
            for (u64 t = 0; t < 2; ++t)
            {
                const u64 base = 3000 + 1000 * t;
                UI::TreeView::Node* nodes = g->Nodes[t];
                nodes[0] = { base + 1, 0, true };
                nodes[1] = { base + 2, base + 1, false };
                nodes[2] = { base + 3, base + 1, true };
                nodes[3] = { base + 4, base + 3, false };
                nodes[4] = { base + 5, 0, false };
                UI::TreeView::SetExpanded(trees[t], base + 1, true);
                UI::TreeView::SetExpanded(trees[t], base + 3, true);
            }
            g->TableCount = c_tableRows;
        }

        static void Shutdown()
        {
            UI::ListView::ReleaseState(g->List);
            UI::TreeView::ReleaseState(g->Tree);
            UI::TreeView::ReleaseState(g->SizedTree);
            UI::TableView::ReleaseState(g->Table);
        }

        static void Label(SArena* frame, u64 key)
        {
            SChar text[32];
            SStr_Format(text, S("Row %llu"), (unsigned long long)key);
            UI::Text(S("label"), SString_FromCStr(frame, text));
        }

        static void BuildTree(const SChar* id, UI::TreeView::State* tree, UI::TreeView::Node* nodes, f32 rowHeight)
        {
            SArena* frame = UI::GetArena();
            UI::TreeView::Params params = {};
            params.Nodes = nodes;
            params.NodeCount = c_treeNodes;
            params.RowHeight = rowHeight;
            params.MultiSelect = true;
            UI::TreeView::Begin(id, tree, params, UI::TreeView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(120)));
            for (i64 row = UI::TreeView::FirstVisibleRow(tree); row < UI::TreeView::LastVisibleRow(tree); ++row)
            {
                UI::TreeView::BeginRow(tree, row, UI::ElementOptions{}.Draggable(g->CustomDrag ? UI::DragMode::Threshold : UI::DragMode::None));
                Label(frame, UI::TreeView::Row(tree, row).NodeID);
                const auto result = UI::TreeView::EndRow(tree);
                if (result.DragStarted()) ++g->RowDrags;
                if (result.Activated()) ++g->RowClicks;
            }
            UI::TreeView::End(tree);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Row().Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(8))).Gap(UI::Sp(8)));
            {
                for (i64 i = 0; i < c_listRows; ++i)
                {
                    const u64 key = g->Order[i];
                    g->Rows[i] = { .Key = key, .Height = key % 3 == 0 ? 40.0f : 32.0f };
                }
                UI::ListView::Params listParams = {};
                listParams.Rows = { g->Rows, c_listRows };
                listParams.AllowReorder = !g->CustomDrag;
                UI::ListView::Begin(S("list"), g->List, listParams, UI::ListView::Options{}.Width(UI::SizePixels(260)).Height(UI::SizePixels(300)));
                const i64 count = UI::ListView::VisibleRowCount(g->List);
                for (i64 i = 0; i < count; ++i)
                {
                    const i64 row = UI::ListView::VisibleRowIndex(g->List, i);
                    UI::ElementOptions options = {};
                    if (g->CustomDrag) options.Draggable(UI::DragMode::Threshold);
                    UI::ListView::BeginRow(g->List, row, options);
                    Label(frame, g->Rows[row].Key);
                    const auto result = UI::ListView::EndRow(g->List);
                    if (result.DragStarted()) ++g->RowDrags;
                    if (result.Activated()) ++g->RowClicks;
                }
                const UI::ListView::Result list = UI::ListView::End(g->List);
                if (list.Reorder.Valid) Apply(list.Reorder);

                UI::BeginContainer(S("side"), UI::ElementOptions{}.Column().Width(UI::SizeFill()).Height(UI::SizeFill()).Gap(UI::Sp(8)));
                {
                    UI::BeginContainer(S("buttons"), UI::ElementOptions{}.Row().Gap(UI::Sp(4)));
                    if (UI::Button::Build(S("select_tree"), SString_Literal(frame, S("All"))).Activated()) UI::TreeView::SelectAll(g->Tree);
                    if (UI::Button::Build(S("drop_rows"), SString_Literal(frame, S("Drop"))).Activated()) g->TableCount = 40;
                    if (UI::Button::Build(S("restore_rows"), SString_Literal(frame, S("Restore"))).Activated()) g->TableCount = c_tableRows;
                    if (UI::Button::Build(S("bogus_cursor"), SString_Literal(frame, S("Bogus"))).Activated()) UI::TableView::SetCursorRowID(g->Table, 999);
                    UI::EndContainer();

                    BuildTree(S("tree"), g->Tree, g->Nodes[0], 0.0f);
                    BuildTree(S("sized_tree"), g->SizedTree, g->Nodes[1], UI::TreeView::DefaultRowHeight(UI::ComponentSize::Medium));

                    UI::TableView::Column column = {};
                    UI::TableView::Params tableParams = {};
                    tableParams.ItemCount = g->TableCount;
                    tableParams.RowIDs = g->TableIDs;
                    tableParams.RowHeight = 24;
                    tableParams.Columns = &column;
                    tableParams.ColumnCount = 1;
                    tableParams.ShowHeader = false;
                    tableParams.MultiSelect = true;
                    UI::TableView::Begin(S("table"), g->Table, tableParams, UI::TableView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(120)));
                    for (i64 row = UI::TableView::FirstVisibleRow(g->Table); row < UI::TableView::LastVisibleRow(g->Table); ++row)
                    {
                        UI::TableView::BeginRow(g->Table, row, g->TableIDs[row]);
                        UI::TableView::BeginCell(g->Table, 0);
                        Label(frame, g->TableIDs[row]);
                        UI::TableView::EndCell(g->Table);
                        UI::TableView::EndRow(g->Table);
                    }
                    UI::TableView::End(g->Table);
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        static Session* Open() { return OpenFor<CollectionsTestApp>({ 800, 600 }); }
    };

    u64 RowNumber(Automation::Engine* engine, u64 key, const SChar* field, std::initializer_list<const SChar*> path)
    {
        SChar line[96];
        SStr_Format(line, S("query __row:%llu --fields %s"), (unsigned long long)key, field);
        return QueryNumber(engine, line, path);
    }

    f64 RowTop(Automation::Engine* engine, u64 key)
    {
        SChar line[64];
        SStr_Format(line, S("query __row:%llu --fields geometry"), (unsigned long long)key);
        const Json::Value* result = Automation::Result(Automation::Run(engine, line));
        if (!result || !Json::IsArray(result) || result->ArrayValue.Count != 1) return -1;
        const Json::Value* geometry = Json::Get(&result->ArrayValue.Items[0], S("geometry"));
        const Json::Value* border = geometry ? Json::Get(geometry, S("border")) : nullptr;
        const Json::Value* transform = geometry ? Json::Get(geometry, S("transform")) : nullptr;
        const Json::Value* top = border ? Json::Get(border, S("y")) : nullptr;
        const Json::Value* shift = transform ? Json::Get(transform, S("translateY")) : nullptr;
        return (top ? top->NumberValue : 0) + (shift ? shift->NumberValue : 0);
    }

    void DragRow(Automation::Engine* engine, u64 key, u64 passedKey, i32 dy)
    {
        const u64 x = RowNumber(engine, key, S("geometry.border"), { S("geometry"), S("border"), S("x") });
        const u64 y = RowNumber(engine, key, S("geometry.border"), { S("geometry"), S("border"), S("y") });
        const u64 h = RowNumber(engine, key, S("geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(x != UINT64_MAX && y != UINT64_MAX && h != UINT64_MAX);
        const i32 cx = (i32)x + 20, cy = (i32)(y + h / 2);
        SChar line[64];
        SStr_Format(line, S("pointer down %d,%d"), cx, cy);
        Do(engine, line, __LINE__);
        for (i32 step = 1; step <= 4; ++step)
        {
            SStr_Format(line, S("pointer move %d,%d"), cx, cy + dy * step / 4);
            Do(engine, line, __LINE__);
        }
        DO(engine, "wait --frames 10");
        CHECK(RowTop(engine, key) == (f64)y + dy);
        CHECK(RowTop(engine, passedKey) == (f64)y);
        SStr_Format(line, S("pointer up %d,%d"), cx, cy + dy);
        Do(engine, line, __LINE__);
        DO(engine, "wait");
    }

    void CollectionDragBursts()
    {
        using App = CollectionsTestApp<81>;
        Session* app = App::Open();
        DO(app->Engine, "wait");
        DragBurst(app, S("__row:2"), 0, 2);
        CHECK(UI::ListView::CursorIndex(App::g->List) == 1 && !App::g->Moves);
        DragBurst(app, S("__row:3"), 0, 40, true);
        CHECK(UI::ListView::CursorIndex(App::g->List) == 1 && !App::g->Moves);
        DragBurst(app, S("__row:2"), 0, 40);
        CHECK(App::g->Moves == 1 && App::IndexOf(2) == 2);
        App::g->CustomDrag = true;
        App::g->RowDrags = App::g->RowClicks = 0;
        DO(app->Engine, "wait");
        for (const auto* row : { S("__row:2"), S("__row:3002") })
        {
            DragBurst(app, row, 2, 0);
            DragBurst(app, row, 24, 0, true);
        }
        CHECK(App::g->Moves == 1 && App::g->RowClicks == 2 && App::g->RowDrags == 2);
        Close(app);
    }

    void Collections()
    {
        using App = CollectionsTestApp<80>;
        Session* app = App::Open();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");

        DragRow(engine, 2, 3, 40);
        CHECK(App::g->Moves == 1);
        CHECK(App::IndexOf(2) == 2 && App::IndexOf(3) == 1);
        DO(engine, "assert __row:2.index == 2");

        DO(engine, "scroll list --by 0,10000");
        DO(engine, "scroll list --by 0,10000");
        DO(engine, "scroll list --by 0,10000");
        DO(engine, "wait");
        const u64 first = QueryNumber(engine, S("query list --fields data.firstVisibleRow"), { S("data"), S("firstVisibleRow") });
        CHECK(first != UINT64_MAX && first > 500);
        const u64 farKey = App::g->Order[first + 3];
        const u64 nextKey = App::g->Order[first + 4];
        DragRow(engine, farKey, nextKey, 40);
        CHECK(App::g->Moves == 2);
        CHECK(App::IndexOf(farKey) == (i64)first + 4 && App::IndexOf(nextKey) == (i64)first + 3);

        const u64 keyboardKey = App::g->Order[first + 6];
        SChar line[64];
        SStr_Format(line, S("click __row:%llu"), (unsigned long long)keyboardKey);
        Do(engine, line, __LINE__);
        DO(engine, "key Alt+arrow-down");
        DO(engine, "wait");
        CHECK(App::g->Moves == 3);
        CHECK(App::IndexOf(keyboardKey) == (i64)first + 7);
        for (i64 i = 0; i < App::c_listRows; ++i) CHECK(App::IndexOf((u64)i + 1) >= 0);

        const u64 defaultHeight = RowNumber(engine, 3001, S("geometry.border"), { S("geometry"), S("border"), S("height") });
        const u64 sizedHeight = RowNumber(engine, 4001, S("geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(sizedHeight != UINT64_MAX && sizedHeight > 0);
        CHECK(defaultHeight == sizedHeight);
        DO(engine, "assert tree.count == 5");

        DO(engine, "click select_tree --wait");
        DO(engine, "assert tree.selectionCount == 5");
        for (u64 key = 3001; key <= 3005; ++key)
        {
            SStr_Format(line, S("assert __row:%llu.selected == true"), (unsigned long long)key);
            Do(engine, line, __LINE__);
        }

        DO(engine, "click __row:3001 --wait");
        DO(engine, "click __row:3002 --modifiers Control --wait");
        DO(engine, "click __row:3003 --modifiers Shift --wait");
        DO(engine, "assert tree.selectionCount == 2");
        DO(engine, "assert __row:3001.selected == false");

        DO(engine, "click __row:5002");
        DO(engine, "assert table.selectionCount == 1");
        DO(engine, "wait --frames 5");
        DO(engine, "assert table.selectionCount == 1");
        DO(engine, "key Primary+a");
        DO(engine, "assert table.selectionCount == 50");
        DO(engine, "click drop_rows --wait");
        DO(engine, "assert table.selectionCount == 40");
        DO(engine, "click restore_rows --wait");
        DO(engine, "wait --frames 3");
        DO(engine, "assert table.selectionCount == 40");
        DO(engine, "assert table.cursorKey == 5002");
        DO(engine, "click bogus_cursor --wait");
        DO(engine, "assert table.cursorKey == null");
        Close(app);
    }

    // How many rows fit depends on the platform's font metrics, so the check compares the cursor
    // with the first visible row rather than with fixed numbers.
    void TablePageUpLandsOnFirstVisibleRow()
    {
        using App = CollectionsTestApp<81>;
        Session* app = App::Open();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        DO(engine, "click __row:5001 --wait");
        DO(engine, "key page-down --wait");
        DO(engine, "key page-down --wait");
        DO(engine, "key page-up --wait");
        const u64 first = QueryNumber(engine, S("query table --fields data.firstVisibleRow"), { S("data"), S("firstVisibleRow") });
        CHECK(first > 0 && first < (u64)App::c_tableRows);
        if (first < (u64)App::c_tableRows)
        {
            SChar line[64];
            SStr_Format(line, S("assert table.cursorKey == %llu"), (unsigned long long)App::g->TableIDs[first]);
            Do(engine, line, __LINE__);
        }
        Close(app);
    }

    struct ListRevisionApp
    {
        static inline UI::ListView::State* List = nullptr;
        static inline UI::ListView::RowInfo Rows[200] = {};
        static inline u64 Revision = 1;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            List = UI::ListView::MakeState();
            for (u64 i = 0; i < 200; i++) Rows[i] = { .Key = i + 1, .Height = 30.0f };
        }

        static void Shutdown() { UI::ListView::ReleaseState(List); }

        static void Build()
        {
            if (UI::Button::Build(S("grow"), SString_Literal(UI::GetArena(), S("Grow"))).Activated())
            {
                Rows[0].Height = 90.0f;
                Revision++;
            }
            UI::ListView::Params params = {};
            params.Rows = { Rows, 200 };
            params.RowsRevision = Revision;
            UI::ListView::Begin(S("list"), List, params, UI::ListView::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(300)));
            for (i64 i = 0; i < UI::ListView::VisibleRowCount(List); i++)
            {
                UI::ListView::BeginRow(List, UI::ListView::VisibleRowIndex(List, i));
                UI::ListView::EndRow(List);
            }
            UI::ListView::End(List);
        }
    };

    void ListRowsRevision()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = ListRevisionApp::Initialize;
        config.Build = ListRevisionApp::Build;
        config.Shutdown = ListRevisionApp::Shutdown;
        Session* app = OpenApp(config, { 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 3");
        const u64 before = QueryNumber(engine, S("query list --fields data"), { S("data"), S("lastVisibleRow") });
        DO(engine, "click grow --wait");
        DO(engine, "wait --frames 2");
        DO(engine, "assert __row:1.geometry.border.height == 90");
        CHECK(QueryNumber(engine, S("query list --fields data"), { S("data"), S("lastVisibleRow") }) == before - 2);
        Close(app);
    }

    struct ListAnchorScrollApp
    {
        static inline UI::ListView::State* List = nullptr;
        static inline UI::ListView::RowInfo Rows[200] = {};
        static inline i64 Count = 0;
        static inline u64 NextKey = 1000;

        static void ResetRows(i64 count)
        {
            Count = count;
            for (i64 i = 0; i < count; ++i)
                Rows[i] = { .Key = (u64)(i + 1), .Height = 30.0f, .SpacingBefore = i > 0 ? 4.0f : 0.0f };
        }

        static void Prepend(i64 n)
        {
            for (i64 i = Count - 1; i >= 0; --i) Rows[i + n] = Rows[i];
            for (i64 i = 0; i < n; ++i)
                Rows[i] = { .Key = NextKey++, .Height = 30.0f, .SpacingBefore = i > 0 ? 4.0f : 0.0f };
            if (Count > 0) Rows[n].SpacingBefore = 4.0f;
            Count += n;
        }

        static void RemoveTop(i64 n)
        {
            for (i64 i = n; i < Count; ++i) Rows[i - n] = Rows[i];
            Count -= n;
            if (Count > 0) Rows[0].SpacingBefore = 0.0f;
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            List = UI::ListView::MakeState();
            NextKey = 1000;
            ResetRows(40);
        }

        static void Shutdown() { UI::ListView::ReleaseState(List); }

        static void Build()
        {
            if (UI::Button::Build(S("prepend"), SString_Literal(UI::GetArena(), S("Prepend"))).Activated()) Prepend(5);
            if (UI::Button::Build(S("remove"), SString_Literal(UI::GetArena(), S("Remove"))).Activated()) RemoveTop(3);
            UI::ListView::Params params = {};
            params.Rows = { Rows, Count };
            params.AnchorScroll = true;
            UI::ListView::Begin(S("list"), List, params, UI::ListView::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(200)));
            for (i64 i = 0; i < UI::ListView::VisibleRowCount(List); i++)
            {
                UI::ListView::BeginRow(List, UI::ListView::VisibleRowIndex(List, i));
                UI::ListView::EndRow(List);
            }
            UI::ListView::End(List);
        }
    };

    void ListAnchorScroll()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = ListAnchorScrollApp::Initialize;
        config.Build = ListAnchorScrollApp::Build;
        config.Shutdown = ListAnchorScrollApp::Shutdown;
        Session* app = OpenApp(config, { 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 3");

        DO(engine, "click prepend --wait");
        DO(engine, "wait --frames 2");
        CHECK(UI::ListView::ScrollPixels(ListAnchorScrollApp::List) == 0.0f);
        CHECK(UI::ListView::FirstVisibleRow(ListAnchorScrollApp::List) == 0);

        DO(engine, "scroll list down 200 --wait");
        DO(engine, "wait --frames 3");
        const f32 scrollBefore = UI::ListView::ScrollPixels(ListAnchorScrollApp::List);
        CHECK(scrollBefore > 100.0f);
        const i64 firstBefore = UI::ListView::FirstVisibleRow(ListAnchorScrollApp::List);
        const u64 anchoredKey = ListAnchorScrollApp::Rows[firstBefore].Key;

        DO(engine, "click prepend --wait");
        DO(engine, "wait --frames 2");
        const i64 firstAfterPrepend = UI::ListView::FirstVisibleRow(ListAnchorScrollApp::List);
        CHECK(ListAnchorScrollApp::Rows[firstAfterPrepend].Key == anchoredKey);
        CHECK(fabsf(UI::ListView::ScrollPixels(ListAnchorScrollApp::List) - (scrollBefore + 5.0f * 34.0f)) < 1.0f);

        DO(engine, "click remove --wait");
        DO(engine, "wait --frames 2");
        const i64 firstAfterRemove = UI::ListView::FirstVisibleRow(ListAnchorScrollApp::List);
        CHECK(ListAnchorScrollApp::Rows[firstAfterRemove].Key == anchoredKey);
        CHECK(fabsf(UI::ListView::ScrollPixels(ListAnchorScrollApp::List) - (scrollBefore + 2.0f * 34.0f)) < 1.0f);

        Close(app);
    }

    void ClosedMenuBuildsNothing()
    {
        Session* app = Open<0>();
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "assert menu_item missing");
        DO(app->Engine, "assert menu_more missing");
        DO(app->Engine, "assert menu_more_item missing");
        DO(app->Engine, "click open_menu --wait");
        DO(app->Engine, "assert menu_item");
        DO(app->Engine, "assert menu_more");
        DO(app->Engine, "assert menu_more_item missing");
        DO(app->Engine, "key escape --wait");
        DO(app->Engine, "assert menu_item missing");
        Close(app);
    }

    struct MenuBarApp
    {
        static inline UI::MenuBar::State* Bar = nullptr;
        static inline UI::DropdownMenu::State* Context = nullptr;
        static inline SChar Picked[32] = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Bar = UI::MenuBar::MakeState();
            Context = UI::DropdownMenu::MakeState();
            Picked[0] = 0;
        }

        static void Shutdown()
        {
            UI::MenuBar::ReleaseState(Bar);
            UI::DropdownMenu::ReleaseState(Context);
        }

        static void Pick(UI::DropdownMenu::ItemResult item, const SChar* id)
        {
            if (item.Activated()) SStr_Copy(Picked, id);
        }

        static void Build()
        {
            using namespace UI::DropdownMenu;
            SArena* frame = UI::GetArena();
            const auto label = [frame](const SChar* text) { return SString_FromCStr(frame, text); };
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Gap(UI::Sp(8)));
            UI::MenuBar::Begin(S("bar"), Bar);
            {
                UI::MenuBar::BeginMenu(S("file"), Bar, label(S("File")));
                State* file = UI::MenuBar::Menu(Bar);
                Pick(BuildItem(S("f_new"), file, label(S("New"))), S("f_new"));
                Pick(BuildItem(S("f_open"), file, label(S("Open"))), S("f_open"));
                BeginSubmenu(S("f_recent"), file, label(S("Recent")));
                Pick(BuildItem(S("f_r1"), file, label(S("One"))), S("f_r1"));
                Pick(BuildItem(S("f_r2"), file, label(S("Two"))), S("f_r2"));
                EndSubmenu(file);
                UI::MenuBar::EndMenu(Bar);
                UI::MenuBar::BeginMenu(S("edit"), Bar, label(S("Edit")));
                State* edit = UI::MenuBar::Menu(Bar);
                Pick(BuildItem(S("e_cut"), edit, label(S("Cut"))), S("e_cut"));
                UI::MenuBar::EndMenu(Bar);
                UI::MenuBar::BeginMenu(S("view"), Bar, label(S("View")));
                State* view = UI::MenuBar::Menu(Bar);
                Pick(BuildItem(S("v_zoom"), view, label(S("Zoom"))), S("v_zoom"));
                UI::MenuBar::EndMenu(Bar);
            }
            UI::MenuBar::End(Bar);
            UI::Button::Build(S("before"), label(S("Before")));
            UI::BeginContainer(S("area"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(60)).Clickable());
            const UI::ElementResult area = UI::EndContainer();
            if (area.MousePressed(Input::PointerButton::Right)) OpenAtMouse(Context);
            UI::EndContainer();

            Begin(S("context"), Context, Params{});
            Pick(BuildItem(S("c_one"), Context, label(S("One"))), S("c_one"));
            Pick(BuildItem(S("c_two"), Context, label(S("Two"))), S("c_two"));
            End(Context);
        }
    };

    Point32 CenterOf(Automation::Engine* engine, const SChar* id)
    {
        SChar line[96];
        SStr_Format(line, S("query %s --fields geometry.border"), id);
        const u64 x = QueryNumber(engine, line, { S("geometry"), S("border"), S("x") });
        const u64 y = QueryNumber(engine, line, { S("geometry"), S("border"), S("y") });
        const u64 w = QueryNumber(engine, line, { S("geometry"), S("border"), S("width") });
        const u64 h = QueryNumber(engine, line, { S("geometry"), S("border"), S("height") });
        return { (i32)(x + w / 2), (i32)(y + h / 2) };
    }

    void Pointer(Automation::Engine* engine, const SChar* action, Point32 at, const SChar* button = S("left"))
    {
        SChar line[96];
        if (!SStr_Compare(action, S("move"))) SStr_Format(line, S("pointer move %d,%d"), at.X, at.Y);
        else SStr_Format(line, S("pointer %s %d,%d --button %s"), action, at.X, at.Y, button);
        Do(engine, line, __LINE__);
    }

    Session* OpenMenuBarApp()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = MenuBarApp::Initialize;
        config.Build = MenuBarApp::Build;
        config.Shutdown = MenuBarApp::Shutdown;
        Session* app = OpenApp(config);
        DO(app->Engine, "wait --frames 2");
        return app;
    }

    void MenuBarKeyboard()
    {
        Session* app = OpenMenuBarApp();
        Automation::Engine* engine = app->Engine;
        DO(engine, "click before --wait");
        if (S_PLATFORM_WINDOWS) DO(engine, "key f10 --wait");
        else DO(engine, "key Control+f2 --wait");
        DO(engine, "assert file.state.keyboardFocus == hot");
        DO(engine, "key arrow-right --wait");
        DO(engine, "assert edit.state.keyboardFocus == hot");
        DO(engine, "key arrow-down --wait");
        DO(engine, "assert edit_menu.open == true");
        DO(engine, "assert edit_menu.cursorIndex == 0");
        DO(engine, "key arrow-right --wait");
        DO(engine, "assert view_menu.open == true");
        DO(engine, "assert edit_menu.open == false");
        DO(engine, "key arrow-right --wait");
        DO(engine, "assert bar.openIndex == 0");
        DO(engine, "key arrow-down --wait");
        DO(engine, "key arrow-down --wait");
        DO(engine, "key arrow-right --wait");
        DO(engine, "assert f_r1");
        DO(engine, "assert bar.openIndex == 0");
        DO(engine, "key arrow-left --wait");
        DO(engine, "key arrow-left --wait");
        DO(engine, "assert bar.openIndex == 2");
        DO(engine, "key escape --wait");
        DO(engine, "assert view_menu.open == false");
        DO(engine, "assert view.state.keyboardFocus == hot");
        DO(engine, "key escape --wait");
        DO(engine, "assert before.state.keyboardFocus != none");
        if (S_PLATFORM_WINDOWS)
        {
            DO(engine, "key alt-left --wait");
            DO(engine, "assert file.state.keyboardFocus == hot");
            DO(engine, "key alt-left --wait");
            DO(engine, "assert before.state.keyboardFocus != none");
        }
        Close(app);
    }

    void MenuPressDragRelease()
    {
        Session* app = OpenMenuBarApp();
        Automation::Engine* engine = app->Engine;
        const Point32 file = CenterOf(engine, S("file"));
        Pointer(engine, S("move"), file);
        Pointer(engine, S("down"), file);
        DO(engine, "wait --frames 2");
        DO(engine, "assert file_menu.open == true");
        const Point32 open = CenterOf(engine, S("f_open"));
        Pointer(engine, S("move"), open);
        Pointer(engine, S("up"), open);
        DO(engine, "wait --frames 2");
        CHECK(!SStr_Compare(MenuBarApp::Picked, S("f_open")));
        DO(engine, "assert file_menu.open == false");

        Pointer(engine, S("move"), file);
        Pointer(engine, S("down"), file);
        Pointer(engine, S("up"), file);
        DO(engine, "wait --frames 2");
        DO(engine, "assert file_menu.open == true");
        Pointer(engine, S("move"), CenterOf(engine, S("edit")));
        DO(engine, "wait --frames 1");
        DO(engine, "assert bar.openIndex == 1");
        DO(engine, "assert file_menu.open == false");
        DO(engine, "assert edit_menu.open == true");
        Pointer(engine, S("move"), CenterOf(engine, S("view")));
        DO(engine, "wait --frames 1");
        DO(engine, "assert bar.openIndex == 2");
        DO(engine, "assert edit_menu.open == false");
        DO(engine, "assert view_menu.open == true");
        Pointer(engine, S("move"), CenterOf(engine, S("edit")));
        DO(engine, "wait --frames 1");
        Pointer(engine, S("move"), file);
        DO(engine, "wait --frames 2");
        DO(engine, "assert bar.openIndex == 0");
        DO(engine, "assert file_menu.open == true");
        DO(engine, "assert edit_menu.open == false");
        DO(engine, "assert view_menu.open == false");
        DO(engine, "key escape --wait");

        Pointer(engine, S("move"), file);
        Pointer(engine, S("down"), file);
        Pointer(engine, S("move"), CenterOf(engine, S("f_recent")));
        DO(engine, "wait --frames 20");
        const Point32 two = CenterOf(engine, S("f_r2"));
        Pointer(engine, S("move"), two);
        Pointer(engine, S("up"), two);
        DO(engine, "wait --frames 2");
        CHECK(!SStr_Compare(MenuBarApp::Picked, S("f_r2")));

        Pointer(engine, S("move"), file);
        Pointer(engine, S("down"), file);
        Pointer(engine, S("move"), { 600, 450 });
        Pointer(engine, S("up"), { 600, 450 });
        DO(engine, "wait --frames 2");
        DO(engine, "assert file_menu.open == false");

        const Point32 area = CenterOf(engine, S("area"));
        Pointer(engine, S("move"), area);
        Pointer(engine, S("down"), area, S("right"));
        Pointer(engine, S("up"), area, S("right"));
        DO(engine, "wait --frames 2");
        DO(engine, "assert context.open == true");
        DO(engine, "key escape --wait");
        Pointer(engine, S("down"), area, S("right"));
        DO(engine, "wait --frames 2");
        const Point32 second = CenterOf(engine, S("c_two"));
        Pointer(engine, S("move"), second);
        Pointer(engine, S("up"), second, S("right"));
        DO(engine, "wait --frames 2");
        CHECK(!SStr_Compare(MenuBarApp::Picked, S("c_two")));
        DO(engine, "assert context.open == false");
        Close(app);
    }

    struct TypeAheadApp
    {
        static constexpr const SChar* c_listLabels[] = { S("Apple"), S("Berries"), S("Banana"), S("Blueberry"), S("Cherry") };
        static constexpr const SChar* c_treeLabels[] = { S("Fruits"), S("Apple"), S("Banana"), S("Vegetables"), S("Carrot") };
        static inline UI::ListView::State* List = nullptr;
        static inline UI::TreeView::State* Tree = nullptr;
        static inline UI::CommandPalette::State* Palette = nullptr;
        static inline UI::ListView::RowInfo Rows[5] = {};
        static inline UI::TreeView::Node Nodes[5] = {};

        static SString LabelAt(i64 index, void* context) { return SString_FromCStr(UI::GetArena(), ((const SChar* const*)context)[index]); }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            List = UI::ListView::MakeState();
            Tree = UI::TreeView::MakeState();
            Palette = UI::CommandPalette::MakeState();
            for (u64 i = 0; i < 5; i++) Rows[i] = { .Key = i + 1, .Height = 24.0f, .Selectable = i != 1 };
            Nodes[0] = { 1, 0, true };
            Nodes[1] = { 2, 1, false };
            Nodes[2] = { 3, 1, false };
            Nodes[3] = { 4, 0, true };
            Nodes[4] = { 5, 4, false };
            UI::TreeView::SetExpanded(Tree, 1, true);
        }

        static void Shutdown()
        {
            UI::ListView::ReleaseState(List);
            UI::TreeView::ReleaseState(Tree);
            UI::CommandPalette::ReleaseState(Palette);
        }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Gap(UI::Sp(8)));
            UI::ListView::Params list = {};
            list.Rows = { Rows, 5 };
            list.LabelAt = LabelAt;
            list.LabelContext = (void*)c_listLabels;
            UI::ListView::Begin(S("list"), List, list, UI::ListView::Options{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(200)));
            for (i64 i = 0; i < UI::ListView::VisibleRowCount(List); i++)
            {
                const i64 row = UI::ListView::VisibleRowIndex(List, i);
                UI::ListView::BeginRow(List, row);
                UI::Text(S("label"), SString_FromCStr(UI::GetArena(), c_listLabels[row]));
                UI::ListView::EndRow(List);
            }
            UI::ListView::End(List);

            UI::TreeView::Params tree = {};
            tree.Nodes = Nodes;
            tree.NodeCount = 5;
            tree.ShowHeader = false;
            tree.LabelAt = LabelAt;
            tree.LabelContext = (void*)c_treeLabels;
            UI::TreeView::Begin(S("tree"), Tree, tree, UI::TreeView::Options{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(200)));
            for (i64 row = UI::TreeView::FirstVisibleRow(Tree); row < UI::TreeView::LastVisibleRow(Tree); row++)
            {
                UI::TreeView::BeginRow(Tree, row);
                UI::Text(S("label"), SString_FromCStr(UI::GetArena(), c_treeLabels[UI::TreeView::Row(Tree, row).NodeIndex]));
                UI::TreeView::EndRow(Tree);
            }
            UI::TreeView::End(Tree);
            UI::EndContainer();

            UI::CommandPalette::Begin(S("palette"), Palette, UI::CommandPalette::Params{});
            CHECK(!UI::CommandPalette::AcceptsContent(Palette));
            UI::CommandPalette::End(Palette);
        }
    };

    void CollectionTypeAhead()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = TypeAheadApp::Initialize;
        config.Shutdown = TypeAheadApp::Shutdown;
        config.Build = TypeAheadApp::Build;
        Session* app = OpenApp(config);
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");
        DO(engine, "wait");

        DO(engine, "click --text Apple --in list --wait");
        CHECK(UI::ListView::CursorIndex(TypeAheadApp::List) == 0);
        // AccessibleName on collection containers does not concatenate interactive child row texts.
        const Json::Value* listEl = Automation::Result(DO(engine, "query list --depth 0"));
        CHECK(listEl && listEl->ArrayValue.Count == 1 && !Json::Get(&listEl->ArrayValue.Items[0], S("name")));
        DO(engine, "key b --wait");
        CHECK(UI::ListView::CursorIndex(TypeAheadApp::List) == 2);
        DO(engine, "key b --wait");
        CHECK(UI::ListView::CursorIndex(TypeAheadApp::List) == 3);
        DO(engine, "wait --frames 70");
        DO(engine, "key c --wait");
        CHECK(UI::ListView::CursorIndex(TypeAheadApp::List) == 4);

        DO(engine, "click --text Fruits --in tree --wait");
        CHECK(UI::TreeView::CursorNodeID(TypeAheadApp::Tree) == 1);
        DO(engine, "key b --wait");
        CHECK(UI::TreeView::CursorNodeID(TypeAheadApp::Tree) == 3);
        CHECK(UI::TreeView::IsSelected(TypeAheadApp::Tree, 3));
        DO(engine, "wait --frames 70");
        DO(engine, "key c --wait");
        CHECK(UI::TreeView::CursorNodeID(TypeAheadApp::Tree) == 3);
        UI::TreeView::SetExpanded(TypeAheadApp::Tree, 4, true);
        DO(engine, "wait --frames 70");
        DO(engine, "key c --wait");
        CHECK(UI::TreeView::CursorNodeID(TypeAheadApp::Tree) == 5);

        DO(engine, "click --text Apple --in list --wait");
        CHECK(UI::ListView::CursorIndex(TypeAheadApp::List) == 0);
        EventQueue::Queue* queue = Host::Offscreen::GetEvents(app->Host);
        EventQueue::PostKey(queue, Input::Keys::ArrowDown, Input::KeyPhase::Press, 0);
        EventQueue::PostKey(queue, Input::Keys::ArrowDown, Input::KeyPhase::Press, 0);
        DO(engine, "wait --frames 1");
        CHECK(UI::ListView::CursorIndex(TypeAheadApp::List) == 3);

        DO(engine, "click --text Apple --in list --wait");
        CHECK(UI::ListView::CursorIndex(TypeAheadApp::List) == 0);
        EventQueue::PostKey(queue, Input::Keys::ArrowDown, Input::KeyPhase::Press, 0);
        EventQueue::PostKey(queue, Input::Keys::Tab, Input::KeyPhase::Press, 0);
        DO(engine, "wait");
        CHECK(UI::ListView::CursorIndex(TypeAheadApp::List) == 2);
        DO(engine, "assert list.state.keyboardFocus != active");
        Close(app);
    }

    struct CustomScrollbarApp
    {
        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Start).Gap(UI::Sp(8)));
            UI::Element& log = UI::BeginContainer(S("log"),
                UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(100)).Column().Overflow(UI::Overflow::Scroll).HideScrollbar());
            UI::BeginContainer(S("entries"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().FlexShrink(0));
            for (u32 i = 0; i < 20; i++) UI::Text(UI::KeyedID(S("entry"), i), SString_Literal(UI::GetArena(), S("Entry")));
            UI::EndContainer();
            UI::EndContainer();
            UI::BeginContainer(S("rail"), UI::ElementOptions{}.Width(UI::SizePixels(12)).Height(UI::SizePixels(100)));
            UI::Scrollbar(&log);
            UI::EndContainer();
            UI::EndContainer();
        }
    };

    void CustomScrollbar()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = CustomScrollbarApp::Build;
        Session* app = OpenApp(config);
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "drag --type scrollbar --in rail --offset 4,4 --by 0,40 --wait");
        DO(app->Engine, "assert log.scroll.y > 0");
        Close(app);
    }

    struct PaddedScrollbarApp
    {
        static inline u16 Inset = 0;

        static void Build()
        {
            Inset = UI::Sp(UI::ScrollbarOverlayInsetDesign);
            UI::BeginContainer(S("padded"),
                UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(100)).Column().Padding(UI::Padding(20)).Overflow(UI::Overflow::Scroll));
            for (u32 i = 0; i < 20; i++) UI::Text(UI::KeyedID(S("entry"), i), SString_Literal(UI::GetArena(), S("Entry")));
            UI::EndContainer();
        }
    };

    void ScrollbarIgnoresPadding()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = PaddedScrollbarApp::Build;
        Session* app = OpenApp(config);
        DO(app->Engine, "wait --frames 2");
        auto Border = [&](const SChar* line, const SChar* field) { return QueryNumber(app->Engine, line, { S("geometry"), S("border"), field }); };
        const SChar* box = S("query padded --fields geometry.border");
        const SChar* bar = S("query --type scrollbar --in padded --fields geometry.border");
        CHECK(Border(bar, S("y")) == Border(box, S("y")));
        CHECK(Border(bar, S("height")) == Border(box, S("height")));
        CHECK(Border(bar, S("x")) + Border(bar, S("width")) + PaddedScrollbarApp::Inset == Border(box, S("x")) + Border(box, S("width")));
        Close(app);
    }

    void MenuTypeAhead()
    {
        Session* app = Open<0>();
        DO(app->Engine, "click open_menu --wait");
        DO(app->Engine, "key m --wait");
        DO(app->Engine, "key enter --wait");
        DO(app->Engine, "assert menu_more_item");
        DO(app->Engine, "key escape --wait");
        DO(app->Engine, "key escape --wait");
        DO(app->Engine, "click open_menu --wait");
        DO(app->Engine, "key i --wait");
        DO(app->Engine, "key enter --wait");
        DO(app->Engine, "assert menu.open == false");
        Close(app);
    }

    struct MenuStructureApp
    {
        static inline UI::DropdownMenu::State* Menu = nullptr;
        static inline u32 Offset = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Menu = UI::DropdownMenu::MakeState();
            Offset = 0;
        }

        static void Shutdown() { UI::DropdownMenu::ReleaseState(Menu); }

        static void Build()
        {
            using namespace UI::DropdownMenu;
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            const UI::Button::Result open = UI::Button::Build(S("open"), SString_Literal(frame, S("Open")));
            if (open.Activated()) UI::DropdownMenu::Open(Menu);
            if (UI::Button::Build(S("next"), SString_Literal(frame, S("Next"))).Activated()) Offset += 4;
            UI::EndContainer();

            Begin(S("menu"), Menu, Params::FromResult(open));
            Separator(Menu);
            SectionHeader(Menu, SString_Literal(frame, S("Group")));
            BuildItem(S("a"), Menu, SString_Literal(frame, S("A")));
            Separator(Menu);
            Separator(Menu);
            BuildItem(S("b"), Menu, SString_Literal(frame, S("B")));
            SectionHeader(Menu, SString_Literal(frame, S("Group")));
            BuildItem(S("c"), Menu, SString_Literal(frame, S("C")));
            for (u32 i = 0; i < 4; i++)
            {
                BeginSubmenu(UI::KeyedID(S("sub"), Offset + i), Menu, SString_Literal(frame, S("Sub")));
                BuildItem(UI::KeyedID(S("sub_item"), Offset + i), Menu, SString_Literal(frame, S("Inner")));
                EndSubmenu(Menu);
            }
            for (u32 i = 0; i < 300; i++) BuildItem(UI::KeyedID(S("extra"), i), Menu, SString_Literal(frame, S("Extra")));
            Separator(Menu);
            End(Menu);
        }
    };

    void MenuStructure()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = MenuStructureApp::Initialize;
        config.Build = MenuStructureApp::Build;
        config.Shutdown = MenuStructureApp::Shutdown;
        Session* app = OpenApp(config);
        DO(app->Engine, "click open --wait");
        CHECK(QueryCount(app->Engine, S("query --type divider")) == 1);
        DO(app->Engine, "key escape --wait");
        for (u32 round = 0; round < 6; round++)
        {
            SChar line[64];
            DO(app->Engine, "click next --wait");
            DO(app->Engine, "click open --wait");
            SStr_Format(line, S("click sub:%u --wait"), MenuStructureApp::Offset);
            Do(app->Engine, line, __LINE__);
            SStr_Format(line, S("assert sub_item:%u"), MenuStructureApp::Offset);
            Do(app->Engine, line, __LINE__);
            DO(app->Engine, "key escape --wait");
            DO(app->Engine, "key escape --wait");
        }
        CHECK(MenuStructureApp::Offset == 24);
        Close(app);
    }

    struct TrialFixesApp
    {
        static inline UI::TextInput::State* FromBuffer = nullptr;
        static inline UI::TextInput::State* FromLiteral = nullptr;
        static inline u32 RowClicks = 0;
        static inline SChar Placeholder[64] = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            FromBuffer = UI::TextInput::MakeState(64);
            FromLiteral = UI::TextInput::MakeState(64);
            RowClicks = 0;
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(FromBuffer);
            UI::TextInput::ReleaseState(FromLiteral);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::AppBar::Begin(S("bar"));
            {
                UI::Text(S("title"), SString_Literal(frame, S("Title")));
                UI::Element& drag = UI::MakeElement(S("drag"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
                UI::AppBar::DragArea(drag.ID, true);
            }
            UI::AppBar::End();

            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::AppBar::Height(), 0, 0, 0)));
            {
                SStr_Copy(Placeholder, S("A placeholder in a buffer"));
                UI::TextInput::Build(S("from_buffer"), FromBuffer, UI::TextInput::Options{}.Placeholder(Placeholder).Width(UI::SizeFit()));
                SStr_Copy(Placeholder, S("x"));
                UI::TextInput::Build(S("from_literal"), FromLiteral,
                    UI::TextInput::Options{}.Placeholder(S("A placeholder in a buffer")).Width(UI::SizeFit()));

                UI::BeginContainer(S("row"), UI::ElementOptions{}.Row().Clickable().Hoverable().Padding(UI::Padding(UI::Sp(8))));
                UI::Text(S("row_label"), SString_Literal(frame, S("Row label")));
                if (UI::EndContainer().Activated()) ++RowClicks;
            }
            UI::EndContainer();
        }
    };

    struct IconCatalogApp
    {
        struct Changes
        {
            void (*Begin)();
            void (*Build)();
            void (*End)();
        };

        static inline UI::ComboBox::State* Combo = nullptr;
        static inline Changes Next = {};

        static Font::Family Family() { return Icons::Resolve(Icons::InCatalog(Icons::FirstAppCatalog, 'W')).Glyph.Family; }

        template <u32 Codepoint>
        static Icons::Symbol Chevron(u32 value)
        {
            return value == (u32)Icons::Id::ChevronDown ? Icons::Glyph{ Font::SystemUI, Codepoint } : Icons::Symbol{};
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Combo = UI::ComboBox::MakeState();
            Next = {};
            Icons::RegisterCatalog(Icons::FirstAppCatalog, Font::SystemUI);
        }

        static void Begin() { if (Next.Begin) Next.Begin(); }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Start));
            UI::ComboBox::BuildTrigger(S("picker"), Combo, {}, UI::ComboBox::TriggerOptions{}.Width(UI::SizePixels(160)));
            UI::ComboBox::Begin(S("popup"), Combo);
            UI::ComboBox::End(Combo);
            if (Next.Build) Next.Build();
            UI::Icon(S("fallback"), Icons::Id::Save);
            UI::Icon(S("custom"), Icons::InCatalog(Icons::FirstAppCatalog, 'W'));
            const auto box = UI::IconOptions{}.Width(UI::SizePixels(48)).Height(UI::SizePixels(48)).FontSize(32);
            UI::Icon(S("sample"), Icons::Id::ChevronDown, box);
            UI::Icon(S("reference"), Icons::Glyph{ Font::SystemUI, 'W' }, box);
            UI::EndContainer();
        }

        static void End()
        {
            if (Next.End) Next.End();
            Next = {};
        }

        static void Shutdown() { UI::ComboBox::ReleaseState(Combo); }
    };

    void SemanticIconCatalog()
    {
        using App = IconCatalogApp;
        Session* app = OpenFor<App>();
        auto width = [&](const SChar* id) { return QueryBorderDim(app->Engine, id, S("width")); };
        auto matchesReference = [&] { return RenderedBoxesEqual(app, S("sample"), S("reference")); };
        constexpr const SChar* chevron = S("__icon --in picker");
        DO(app->Engine, "wait");
        const u64 native = width(chevron);
        const u64 save = width(S("fallback"));
        const u64 wide = width(S("custom"));
        CHECK(native && save && wide);
        DO(app->Engine, "assert reference.icon == glyph:0x57");

        DO(app->Engine, "perf --reset");
        App::Next.Build = [] { Icons::RegisterCatalog(Icons::SemanticCatalog, App::Chevron<'i'>); };
        DO(app->Engine, "wait --frames 1");
        CHECK(width(chevron) == native);
        DO(app->Engine, "perf requested.layout == 1");
        DO(app->Engine, "wait");
        const u64 narrow = width(chevron);
        CHECK(narrow > 0 && narrow < wide);
        CHECK(width(S("fallback")) == save && width(S("custom")) == wide);
        DO(app->Engine, "assert --in picker --id __icon .icon == ChevronDown");

        DO(app->Engine, "perf --reset");
        App::Next.Build = []
        {
            Icons::RegisterCatalog(Icons::SemanticCatalog, nullptr);
            Icons::RegisterCatalog(Icons::SemanticCatalog, App::Chevron<'i'>);
        };
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "perf requested.layout == 0");
        CHECK(width(chevron) == narrow);

        App::Next.Build = [] { Icons::RegisterCatalog(Icons::SemanticCatalog, Font::SystemUI); };
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "perf requested.layout == 0");
        CHECK(width(chevron) == narrow);

        App::Next.Begin = [] { Icons::RegisterCatalog(Icons::SemanticCatalog, App::Chevron<'W'>); };
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "perf requested.layout == 0");
        CHECK(width(chevron) == wide);
        CHECK(Json::IsObject(Json::Get(Automation::Result(DO(app->Engine, "ink sample")), S("bounds"))));
        CHECK(matchesReference());

        App::Next.End = [] { Icons::RegisterCatalog(Icons::SemanticCatalog, App::Chevron<'i'>); };
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "perf requested.layout == 1");
        CHECK(width(chevron) == wide && matchesReference());
        DO(app->Engine, "wait");
        CHECK(width(chevron) == narrow && !matchesReference());

        App::Next.Build = [] { Icons::RegisterCatalog(Icons::SemanticCatalog, nullptr); };
        DO(app->Engine, "wait --frames 2");
        CHECK(width(chevron) == native);
        Close(app);
    }

    void IconCatalogFamilies()
    {
        using App = IconCatalogApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        const u64 wide = QueryBorderDim(app->Engine, S("custom"), S("width"));

        Icons::RegisterCatalog(Icons::FirstAppCatalog, Font::Monospace);
        App::Next.Build = []
        {
            SChar name[] = S("MissingIconFamily, system-ui");
            Icons::RegisterCatalog(Icons::FirstAppCatalog, Font::FamilyOf(name));
            name[0] = 0;
            CHECK(App::Family() == Font::Monospace);
        };
        DO(app->Engine, "wait --frames 1");
        CHECK(App::Family() == Font::FamilyOf(S("MissingIconFamily, system-ui")));
        DO(app->Engine, "wait");
        CHECK(QueryBorderDim(app->Engine, S("custom"), S("width")) == wide);

        DO(app->Engine, "perf --reset");
        App::Next.Build = []
        {
            Icons::RegisterCatalog(Icons::FirstAppCatalog, Font::FamilyOf(S("MissingIconFamily, system-ui")));
            Icons::RegisterCatalog(Icons::FirstAppCatalog, Font::Family{});
        };
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "perf requested.layout == 0");
        CHECK(App::Family() == Font::FamilyOf(S("MissingIconFamily, system-ui")));

        App::Next.Build = [] { Icons::RegisterCatalog(Icons::FirstAppCatalog, nullptr); };
        DO(app->Engine, "wait --frames 2");
        CHECK(QueryBorderDim(app->Engine, S("custom"), S("width")) == 0);
        App::Next.Build = [] { Icons::RegisterCatalog(Icons::FirstAppCatalog, Font::SystemUI); };
        DO(app->Engine, "wait --frames 2");
        CHECK(QueryBorderDim(app->Engine, S("custom"), S("width")) == wide);
        Close(app);
    }

    struct ImageIconApp
    {
        static inline Image::Handle Bitmap = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            const byte pixels[] = { 255, 0, 0, 255, 255, 0, 0, 255, 0, 0, 255, 255, 0, 0, 255, 255 };
            Bitmap = Image::LoadFromPixels({ 4, 1, 16, pixels, Image::PixelFormat::RGBA8Premultiplied }).Image;
            CHECK(Image::IsValid(Bitmap));
            Icons::RegisterCatalog(Icons::SemanticCatalog, [](u32 value) -> Icons::Symbol
            {
                if (value == (u32)Icons::Id::Save || value == (u32)Icons::Id::Remove) return Icons::Image{ Bitmap };
                return {};
            });
        }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Start).FontSize(20));
            UI::Icon(S("direct"), Icons::Image{ Bitmap });
            UI::Icon(S("semantic"), Icons::Id::Save);
            const auto sample = UI::ElementOptions{}.Width(UI::SizePixels(96)).Height(UI::SizePixels(48))
                .AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center);
            UI::BeginContainer(S("indicator"), sample);
            UI::Checkbox::Build(S("mixed"), UI::Checkbox::CheckState::Indeterminate);
            UI::EndContainer();
            UI::BeginContainer(S("constrained"), sample);
            UI::Icon(S("short"), Icons::Id::Save, UI::IconOptions{}.Width(UI::SizePixels(32)).Height(UI::SizePixels(6)));
            UI::EndContainer();
            UI::EndContainer();
        }

        static void Shutdown() { Image::Release(&Bitmap); }
    };

    void ImageIconResolution()
    {
        Session* app = OpenFor<ImageIconApp>();
        DO(app->Engine, "wait");
        DO(app->Engine, "assert direct.icon == image");
        DO(app->Engine, "assert semantic.icon == Save");
        CHECK(QueryBorderDim(app->Engine, S("semantic"), S("width")) == 80);
        CHECK(Json::IsObject(Json::Get(Automation::Result(DO(app->Engine, "ink semantic")), S("bounds"))));
        CHECK(RenderedBoxesEqual(app, S("direct"), S("semantic")));

        const u64 boxSize = QueryNumber(app->Engine, S("query mixed --fields data"), { S("data"), S("boxSize") });
        const auto* indicator = Json::Get(Automation::Result(DO(app->Engine, "ink indicator")), S("bounds"));
        CHECK(boxSize > 0 && Json::AsUInt(Json::Get(indicator, S("width"))) == boxSize);
        const auto* constrained = Json::Get(Automation::Result(DO(app->Engine, "ink constrained")), S("bounds"));
        CHECK(Json::AsUInt(Json::Get(constrained, S("width"))) == 24);
        CHECK(Json::AsUInt(Json::Get(constrained, S("height"))) == 6);
        Close(app);
    }

    struct IconScaleApp
    {
        static void Build()
        {
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Start).Padding(UI::Padding(20)).FontSize(16));
            UI::Icon(S("glyph"), Icons::Icon(Icons::Id::Save));
            UI::EndContainer();
        }
    };

    // An icon is as large in logical pixels at every display scale. macOS once drew SF Symbols at
    // the main screen's backing scale as well, which doubled them on a Retina display.
    void IconSizeIgnoresDisplayScale()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = IconScaleApp::Build;
        Session* app = OpenApp(config);
        DO(app->Engine, "wait --frames 2");
        auto Measure = [&](u64* boxWidth, u64* inkWidth)
        {
            *boxWidth = QueryNumber(app->Engine, S("query glyph --fields geometry.border"), { S("geometry"), S("border"), S("width") });
            const Json::Value* ink = Automation::Result(Automation::Run(app->Engine, S("ink glyph")));
            *inkWidth = Json::AsUInt(Json::Get(Json::Get(ink, S("bounds")), S("width")), 0);
        };
        u64 box1 = 0, ink1 = 0, box2 = 0, ink2 = 0;
        Measure(&box1, &ink1);
        DO(app->Engine, "prefer scale 2 --wait");
        Measure(&box2, &ink2);
        CHECK(box1 > 0 && box1 <= 24 && ink1 > 0 && ink1 <= 24);
        CHECK(box2 + 1 >= box1 && box2 <= box1 + 1);
        CHECK(ink2 + 1 >= ink1 && ink2 <= ink1 + 1);
        Close(app);
    }

    struct AppBarSpacerPerfApp
    {
        static inline u32 RightClicks = 0;

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::AppBar::Begin(S("bar"), UI::AppBar::Options{}.JustifyContent(UI::JustifyContent::SpaceBetween));
            {
                UI::BeginContainer(S("left_group"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center));
                UI::Text(S("left_label"), SString_Literal(frame, S("Left")));
                UI::EndContainer();

                UI::BeginContainer(S("right_group"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center));
                if (UI::Button::Build(S("right_btn"), SString_Literal(frame, S("Action"))).Activated()) ++RightClicks;
                UI::EndContainer();
            }
            UI::AppBar::PlatformControls();
            UI::AppBar::End();

            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::AppBar::Height(), 0, 0, 0)));
            {
                UI::BeginContainer(S("toolbar"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center));
                {
                    UI::Text(S("lead"), SString_Literal(frame, S("Lead")));
                    UI::BeginContainer(S("spacer"), UI::ElementOptions{}.FlexGrow(1));
                    UI::EndContainer();
                    UI::Button::BuildIcon(S("after_spacer"), Icons::Id::Settings);
                }
                UI::EndContainer();

                UI::BeginContainer(S("collapsed"));
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void AppBarSpacerAndPerfScope()
    {
        AppBarSpacerPerfApp::RightClicks = 0;
        Session* app = OpenFor<AppBarSpacerPerfApp>({ 800, 400 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 3");

        const u64 leftX = QueryNumber(engine, S("query left_group --fields geometry.border"), { S("geometry"), S("border"), S("x") });
        const u64 leftW = QueryNumber(engine, S("query left_group --fields geometry.border"), { S("geometry"), S("border"), S("width") });
        const u64 rightX = QueryNumber(engine, S("query right_group --fields geometry.border"), { S("geometry"), S("border"), S("x") });
        CHECK(leftX != UINT64_MAX && rightX != UINT64_MAX && rightX > leftX + leftW + 200);

        DO(engine, "click right_btn --wait");
        CHECK(AppBarSpacerPerfApp::RightClicks == 1);

        CHECK(QueryCount(engine, S("query spacer --diagnostics")) == 0);
        CHECK(QueryCount(engine, S("query collapsed --diagnostics")) == 1);
        CHECK(QueryCount(engine, S("query root --diagnostics")) == 1);
        CHECK(QueryCount(engine, S("query root --diagnostics --depth 0")) == 0);

        DO(engine, "perf --reset");
        DO(engine, "wait --frames 2");
        DO(engine, "perf spacer text.requests == 0");
        Close(app);
    }

    void AgentTrialFixes()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = TrialFixesApp::Initialize;
        config.Build = TrialFixesApp::Build;
        config.Shutdown = TrialFixesApp::Shutdown;
        Session* app = OpenApp(config);
        DO(app->Engine, "wait --frames 3");

        const u64 drag = QueryNumber(app->Engine, S("query drag --fields geometry.border"), { S("geometry"), S("border"), S("width") });
        CHECK(drag != UINT64_MAX && drag > 400);
        const u64 dragHeight = QueryNumber(app->Engine, S("query drag --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        const u64 barHeight = QueryNumber(app->Engine, S("query bar --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(barHeight != UINT64_MAX && barHeight > 0 && dragHeight == barHeight);

        auto inkWidth = [&](const SChar* line)
        {
            const Json::Value* result = Automation::Result(Automation::Run(app->Engine, line));
            return Json::AsUInt(Json::Get(Json::Get(result, S("bounds")), S("width")), 0);
        };
        const u32 fromBuffer = inkWidth(S("ink from_buffer"));
        const u32 fromLiteral = inkWidth(S("ink from_literal"));
        CHECK(fromLiteral > 40 && fromBuffer == fromLiteral);

        DO(app->Engine, "click row_label --wait");
        CHECK(TrialFixesApp::RowClicks == 1);
        Close(app);
    }

    struct ReleaseBlockerApp
    {
        static inline UI::TreeView::State* Tree = nullptr;
        static inline UI::NumberField::State* NanField = nullptr;
        static inline UI::NumberField::State* HugeField = nullptr;
        static inline bool Cyclic = false;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Tree = UI::TreeView::MakeState();
            NanField = UI::NumberField::MakeState();
            HugeField = UI::NumberField::MakeState();
            Cyclic = false;
        }

        static void Shutdown()
        {
            UI::TreeView::ReleaseState(Tree);
            UI::NumberField::ReleaseState(NanField);
            UI::NumberField::ReleaseState(HugeField);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(UI::Sp(8)));
            {
                if (UI::Button::Build(S("reveal"), SString_Literal(frame, S("Reveal"))).Activated()) UI::TreeView::RevealNode(Tree, 3);
                if (UI::Button::Build(S("reveal_cycle"), SString_Literal(frame, S("Cycle"))).Activated())
                {
                    Cyclic = true;
                    UI::TreeView::RevealNode(Tree, 10);
                }

                // Allocated in the frame arena so a stale pointer from the previous frame would fault.
                auto* nodes = SArena_PushArray<UI::TreeView::Node>(frame, 5);
                nodes[0] = { 1, 0, true };
                nodes[1] = { 2, 1, true };
                nodes[2] = { 3, 2, false };
                nodes[3] = { 10, Cyclic ? 11ull : 0ull, true };
                nodes[4] = { 11, Cyclic ? 10ull : 0ull, true };

                UI::TreeView::Params params = {};
                params.Nodes = nodes;
                params.NodeCount = 5;
                UI::TreeView::Begin(S("tree"), Tree, params, UI::TreeView::Options{}.Width(UI::SizePixels(240)).Height(UI::SizePixels(120)));
                for (i64 row = UI::TreeView::FirstVisibleRow(Tree); row < UI::TreeView::LastVisibleRow(Tree); ++row)
                {
                    UI::TreeView::BeginRow(Tree, row);
                    SChar label[24];
                    SStr_Format(label, S("Node %llu"), (unsigned long long)UI::TreeView::Row(Tree, row).NodeID);
                    UI::Text(S("label"), SString_FromCStr(frame, label));
                    UI::TreeView::EndRow(Tree);
                }
                UI::TreeView::End(Tree);

                UI::NumberField::Build(S("nan_num"), NanField, (f64)NAN, UI::NumberField::Options{}.Min(5.0).Max(20.0));
                UI::NumberField::Build(S("huge_num"), HugeField, 1e100, UI::NumberField::Options{}.Decimals(2));
            }
            UI::EndContainer();
        }
    };

    void ReleaseBlockerRegressions()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = ReleaseBlockerApp::Initialize;
        config.Shutdown = ReleaseBlockerApp::Shutdown;
        config.Build = ReleaseBlockerApp::Build;
        Session* app = OpenApp(config, { 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");

        // NumberField sanitizes NaN and huge values without looping or truncating.
        DO(engine, "assert nan_num.value == 5");
        DO(engine, "assert huge_num.value == 1000000000000000");

        // AccessibleName skips nested interactive descendants (stepper IconButtons).
        const Json::Value* numField = Automation::Result(DO(engine, "query --id __field --in nan_num --depth 0"));
        CHECK(numField && numField->ArrayValue.Count == 1 && !Json::Get(&numField->ArrayValue.Items[0], S("name")));

        // Typing into a composite wrapper hints its descendant textInput targets.
        const Json::Value& numType = FAILS(engine, "type nan_num 12", "not_text_target");
        const Json::Value* textTargets = ErrorDetail(numType, S("textTargets"));
        CHECK(textTargets && Json::IsArray(textTargets) && textTargets->ArrayValue.Count == 1
            && IsText(Json::Get(&textTargets->ArrayValue.Items[0], S("id")), S("__field")));
        DO(engine, "type --in nan_num __field 12");
        FAILS(engine, "type --in nan_num 12", "invalid_arguments");

        // RevealNode works with frame-arena nodes and terminates on cyclic parent chains.
        DO(engine, "assert __row:3 missing");
        DO(engine, "click reveal --wait");
        DO(engine, "assert __row:3");
        CHECK(UI::TreeView::IsExpanded(ReleaseBlockerApp::Tree, 1) && UI::TreeView::IsExpanded(ReleaseBlockerApp::Tree, 2));
        DO(engine, "click reveal_cycle --wait");

        // Zero-size frames (as when a window is minimized) must not crash the renderer.
        Renderer::Target* target = Renderer::CreateTextureTarget();
        Renderer::BeginFrame(target, { 0, 0 }, 1.0f, Color{ 0, 0, 0, 255 });
        Renderer::EndFrame();
        Renderer::DestroyTarget(target);

        Close(app);
    }

    struct DiagnosticsFilterApp
    {
        static inline bool IncludeBroken = false;
        static inline UI::TreeView::State* Tree = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            IncludeBroken = false;
            Tree = UI::TreeView::MakeState();
        }

        static void Shutdown()
        {
            UI::TreeView::ReleaseState(Tree);
            Tree = nullptr;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(16)).Gap(8));
            {
                const UI::Button::Result btn = UI::Button::Build(S("action"), SString_Literal(frame, S("Action")));
                UI::Tooltip::Build(S("action_tip"), btn, SString_Literal(frame, S("Helpful tip")));

                static UI::TreeView::Node nodes[] = {
                    { 1, 0, true },
                    { 2, 1, false },
                    { 3, 0, false },
                };
                UI::TreeView::Params params = {};
                params.Nodes = nodes;
                params.NodeCount = 3;
                params.NodesRevision = 1;
                params.ForceExpanded = true;
                UI::TreeView::Begin(S("tree"), Tree, params, UI::TreeView::Options{}.Width(UI::SizePixels(240)).Height(UI::SizePixels(120)));
                for (i64 row = UI::TreeView::FirstVisibleRow(Tree); row < UI::TreeView::LastVisibleRow(Tree); ++row)
                {
                    UI::TreeView::BeginRow(Tree, row);
                    SChar label[24];
                    SStr_Format(label, S("Node %llu"), (unsigned long long)UI::TreeView::Row(Tree, row).NodeID);
                    UI::Text(S("label"), SString_FromCStr(frame, label));
                    UI::TreeView::EndRow(Tree);
                }
                UI::TreeView::End(Tree);

                if (IncludeBroken)
                {
                    UI::BeginContainer(S("fit_parent"), UI::ElementOptions{}.Width(UI::SizeFit()).Height(UI::SizeFit()));
                    UI::MakeElement(S("collapsed"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
                    UI::EndContainer();

                    UI::BeginContainer(S("hidden_box"),
                        UI::ElementOptions{}.Width(UI::SizePixels(120)).Height(UI::SizePixels(40)).Column().Overflow(UI::Overflow::Hidden));
                    UI::MakeElement(S("hidden_clipped"), UI::ElementOptions{}.Width(UI::SizePixels(100)).Height(UI::SizePixels(90)));
                    UI::EndContainer();

                    UI::BeginContainer(S("vscroll_only"),
                        UI::ElementOptions{}.Width(UI::SizePixels(100)).Height(UI::SizePixels(60)).Column().Overflow(UI::Overflow::Auto));
                    UI::BeginContainer(S("vscroll_col"), UI::ElementOptions{}.Width(UI::SizePixels(80)).Height(UI::SizePixels(160)).Column());
                    UI::MakeElement(S("vscroll_zero"), UI::ElementOptions{}.Width(UI::SizeFit()).Height(UI::SizeFit()));
                    UI::EndContainer();
                    UI::MakeElement(S("x_clipped"),
                        UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(0, UI::InsetAuto, UI::InsetAuto, -40)).Width(UI::SizePixels(80)).Height(UI::SizePixels(20)));
                    UI::EndContainer();
                }
            }
            UI::EndContainer();
        }
    };

    void DiagnosticsFilterAndExplicitZero()
    {
        Session* app = OpenFor<DiagnosticsFilterApp>({ 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");
        CHECK(QueryCount(engine, S("query --diagnostics")) == 0);

        DiagnosticsFilterApp::IncludeBroken = true;
        DO(engine, "wait --frames 2");
        const Json::Value* flagged = Automation::Result(Automation::Run(engine, S("query --diagnostics --fields diagnostics")));
        CHECK(flagged && Json::IsArray(flagged) && flagged->ArrayValue.Count >= 4);
        bool foundCollapsed = false, foundHiddenClip = false, foundCrossAxisClip = false, foundScrolledZero = false;
        for (u32 i = 0; flagged && Json::IsArray(flagged) && i < flagged->ArrayValue.Count; ++i)
        {
            const Json::Value* id = Json::Get(&flagged->ArrayValue.Items[i], S("id"));
            if (!id || !Json::IsString(id)) continue;
            if (!SStr_Compare(Json::AsString(id), S("fit_parent"))) foundCollapsed = true;
            if (!SStr_Compare(Json::AsString(id), S("hidden_clipped"))) foundHiddenClip = true;
            if (!SStr_Compare(Json::AsString(id), S("x_clipped"))) foundCrossAxisClip = true;
            if (!SStr_Compare(Json::AsString(id), S("vscroll_zero"))) foundScrolledZero = true;
        }
        CHECK(foundCollapsed && foundHiddenClip && foundCrossAxisClip && foundScrolledZero);
        Close(app);
    }

    struct AgentGuidanceApp
    {
        static inline bool On = true;
        static inline u32 TopClicks = 0;
        static inline u32 BottomClicks = 0;
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(8).Padding(UI::Padding(8)));
            {
                UI::Text(S("plain_label"), SString_Literal(frame, S("Non-interactive heading")));
                UI::Button::Build(S("nav_tab_0"), SString_Literal(frame, S("Controls")));
                UI::Button::Build(S("disabled_btn"), SString_Literal(frame, S("Disabled")), UI::Button::Options{}.Disabled(true));
                UI::Button::Build(S("hidden_btn"), SString_Literal(frame, S("Hidden")), UI::Button::Options{}.Opacity(0.0f));
                UI::Toggle::Build(S("toggle_sw"), On, SString_Literal(frame, S("On")));

                UI::BeginContainer(S("scroller"),
                    UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(120)).Column().Gap(8).Padding(UI::Padding(12)).Overflow(UI::Overflow::Auto));
                {
                    if (UI::Button::Build(S("top_btn"), SString_Literal(frame, S("Top Action"))).Activated()) ++TopClicks;
                    UI::BeginContainer(S("inner_scroller"),
                        UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(90)).FlexShrink(0.0f).Column().Overflow(UI::Overflow::Auto));
                    {
                        UI::BeginContainer(S("inner_spacer"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(300)));
                        UI::EndContainer();
                    }
                    UI::EndContainer();
                    UI::BeginContainer(S("spacer"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(360)));
                    UI::EndContainer();
                    if (UI::Button::Build(S("bottom_btn"), SString_Literal(frame, S("Bottom Action"))).Activated()) ++BottomClicks;
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void AgentDiagnosticsAndInteractiveQuery()
    {
        AgentGuidanceApp::On = true;
        AgentGuidanceApp::TopClicks = 0;
        AgentGuidanceApp::BottomClicks = 0;
        Session* app = OpenFor<AgentGuidanceApp>({ 480, 360 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        {
            const Json::Value& exactName = FAILS(engine, "click Controls", "missing_target");
            const Json::Value* sug = ErrorDetail(exactName, S("suggestions"));
            CHECK(sug && Json::IsArray(sug) && sug->ArrayValue.Count >= 1
                && IsText(Json::Get(&sug->ArrayValue.Items[0], S("id")), S("nav_tab_0"))
                && IsText(Json::Get(&sug->ArrayValue.Items[0], S("name")), S("Controls")));

            const Json::Value& fuzzyName = FAILS(engine, "click nav_controls", "missing_target");
            const Json::Value* fuzzySug = ErrorDetail(fuzzyName, S("suggestions"));
            bool foundNav = false;
            for (u32 i = 0; fuzzySug && Json::IsArray(fuzzySug) && i < fuzzySug->ArrayValue.Count; ++i)
                if (IsText(Json::Get(&fuzzySug->ArrayValue.Items[i], S("id")), S("nav_tab_0"))) foundNav = true;
            CHECK(foundNav);

            // Unmatched --type provides typeSuggestions or mountedTypes on both query and missing_target.
            const Json::Value& nearType = DO(engine, "query --type butt");
            const Json::Value* nearResult = Automation::Result(nearType);
            const Json::Value* nearHint = Json::Get(&nearType, S("hint"));
            const Json::Value* nearSugs = nearHint ? Json::Get(nearHint, S("typeSuggestions")) : nullptr;
            CHECK(nearResult && Json::IsArray(nearResult) && nearResult->ArrayValue.Count == 0
                && nearSugs && Json::IsArray(nearSugs) && nearSugs->ArrayValue.Count >= 1
                && IsText(&nearSugs->ArrayValue.Items[0], S("button")));

            const Json::Value& unknownType = DO(engine, "query --type nonexistent_widget_xyz");
            const Json::Value* unknownHint = Json::Get(&unknownType, S("hint"));
            const Json::Value* mounted = unknownHint ? Json::Get(unknownHint, S("mountedTypes")) : nullptr;
            bool hasButton = false, hasToggle = false;
            for (u32 i = 0; mounted && Json::IsArray(mounted) && i < mounted->ArrayValue.Count; ++i)
            {
                if (IsText(&mounted->ArrayValue.Items[i], S("button"))) hasButton = true;
                if (IsText(&mounted->ArrayValue.Items[i], S("toggle"))) hasToggle = true;
            }
            CHECK(hasButton && hasToggle);

            const Json::Value& exactType = DO(engine, "query --type button");
            CHECK(!Json::Get(&exactType, S("hint")));

            const Json::Value& missingType = FAILS(engine, "click --type butt", "missing_target");
            const Json::Value* missingTypeSug = ErrorDetail(missingType, S("typeSuggestions"));
            CHECK(missingTypeSug && Json::IsArray(missingTypeSug) && missingTypeSug->ArrayValue.Count >= 1
                && IsText(&missingTypeSug->ArrayValue.Items[0], S("button")));

            const Json::Value& missingUnknownType = FAILS(engine, "click --type nonexistent_widget_xyz", "missing_target");
            const Json::Value* missingMounted = ErrorDetail(missingUnknownType, S("mountedTypes"));
            CHECK(missingMounted && Json::IsArray(missingMounted) && missingMounted->ArrayValue.Count >= 2);

            // Children clipped only along a scrollable ancestor's scroll axis do not trigger diagnostics.
            CHECK(QueryCount(engine, S("query --diagnostics")) == 0);
        }

        {
            const Json::Value* items = Automation::Result(DO(engine, "query --interactive"));
            CHECK(items && Json::IsArray(items) && items->ArrayValue.Count >= 5);
            bool foundPlain = false, foundHidden = false, foundNav = false, foundDisabled = false;
            bool foundClipped = false, foundScroller = false, foundToggle = false;
            for (u32 i = 0; i < items->ArrayValue.Count; ++i)
            {
                const Json::Value& item = items->ArrayValue.Items[i];
                const Json::Value* id = Json::Get(&item, S("id"));
                if (IsText(id, S("plain_label"))) foundPlain = true;
                if (IsText(id, S("hidden_btn"))) foundHidden = true;
                if (IsText(id, S("nav_tab_0"))) foundNav = IsText(Json::Get(&item, S("name")), S("Controls"));
                if (IsText(id, S("disabled_btn"))) foundDisabled = Json::AsBool(Json::Get(&item, S("disabled")));
                if (IsText(id, S("bottom_btn"))) foundClipped = Json::AsBool(Json::Get(&item, S("clipped")));
                if (IsText(id, S("scroller"))) foundScroller = Json::AsBool(Json::Get(&item, S("scrollable")));
                if (IsText(id, S("toggle_sw"))) foundToggle = Json::AsBool(Json::Get(&item, S("on")));
            }
            CHECK(!foundPlain && !foundHidden && foundNav && foundDisabled && foundClipped && foundScroller && foundToggle);

            const Json::Value* scoped = Automation::Result(DO(engine, "query scroller --interactive"));
            bool scopedHasBottom = false, scopedHasNav = false;
            for (u32 i = 0; scoped && Json::IsArray(scoped) && i < scoped->ArrayValue.Count; ++i)
            {
                const Json::Value* id = Json::Get(&scoped->ArrayValue.Items[i], S("id"));
                if (IsText(id, S("bottom_btn"))) scopedHasBottom = true;
                if (IsText(id, S("nav_tab_0"))) scopedHasNav = true;
            }
            CHECK(scopedHasBottom && !scopedHasNav);

            const Json::Value* projected = Automation::Result(DO(engine, "query scroller --interactive --fields type"));
            CHECK(projected && Json::IsArray(projected) && projected->ArrayValue.Count >= 2
                && Json::Get(&projected->ArrayValue.Items[0], S("type"))
                && !Json::Get(&projected->ArrayValue.Items[0], S("path")));
        }

        {
            const Json::Value& clippedDown = FAILS(engine, "click bottom_btn", "clipped_target");
            const Json::Value* border = ErrorDetail(clippedDown, S("border"));
            const Json::Value* scrollTarget = ErrorDetail(clippedDown, S("scrollTarget"));
            const Json::Value* scrollDelta = ErrorDetail(clippedDown, S("scrollDelta"));
            CHECK(border && Json::IsObject(border) && Json::AsNumber(Json::Get(border, S("height"))) > 0);
            CHECK(scrollTarget && IsText(Json::Get(scrollTarget, S("id")), S("scroller")));
            const i32 dyDown = scrollDelta ? (i32)Json::AsNumber(Json::Get(scrollDelta, S("y"))) : 0;
            CHECK(dyDown > 0);

            SChar scrollCmd[128];
            SStr_Format(scrollCmd, S("scroll scroller --by 0,%d --unit pixel --wait"), dyDown);
            CHECK(Automation::Succeeded(Automation::Run(engine, scrollCmd)));
            DO(engine, "click bottom_btn");
            CHECK(AgentGuidanceApp::BottomClicks == 1);

            const Json::Value& clippedUp = FAILS(engine, "click top_btn", "clipped_target");
            const Json::Value* scrollTargetUp = ErrorDetail(clippedUp, S("scrollTarget"));
            const Json::Value* scrollDeltaUp = ErrorDetail(clippedUp, S("scrollDelta"));
            CHECK(scrollTargetUp && IsText(Json::Get(scrollTargetUp, S("id")), S("scroller")));
            const i32 dyUp = scrollDeltaUp ? (i32)Json::AsNumber(Json::Get(scrollDeltaUp, S("y"))) : 0;
            CHECK(dyUp < 0);

            SStr_Format(scrollCmd, S("scroll scroller --by 0,%d --unit pixel --wait"), dyUp);
            CHECK(Automation::Succeeded(Automation::Run(engine, scrollCmd)));
            DO(engine, "click top_btn");
            CHECK(AgentGuidanceApp::TopClicks == 1);

            const Json::Value* intoDown = Automation::Result(DO(engine, "scroll --into-view bottom_btn --wait"));
            CHECK(intoDown && Json::AsBool(Json::Get(intoDown, S("scrolled")))
                && Json::AsNumber(Json::Get(Json::Get(intoDown, S("delta")), S("y"))) > 0);
            DO(engine, "assert inner_scroller.scroll.y == 0");
            DO(engine, "click bottom_btn");
            CHECK(AgentGuidanceApp::BottomClicks == 2);

            const Json::Value* alreadyVisible = Automation::Result(DO(engine, "scroll --into-view bottom_btn"));
            CHECK(alreadyVisible && !Json::AsBool(Json::Get(alreadyVisible, S("scrolled")))
                && Json::AsNumber(Json::Get(Json::Get(alreadyVisible, S("delta")), S("y"))) == 0);

            const Json::Value* intoUp = Automation::Result(DO(engine, "scroll --into-view top_btn --wait"));
            CHECK(intoUp && Json::AsBool(Json::Get(intoUp, S("scrolled")))
                && Json::AsNumber(Json::Get(Json::Get(intoUp, S("delta")), S("y"))) < 0);
            DO(engine, "click top_btn");
            CHECK(AgentGuidanceApp::TopClicks == 2);

            DO(engine, "scroll scroller down 300 --wait");
            DO(engine, "assert scroller.scroll.y >= 300");
            DO(engine, "scroll scroller up 300 --wait");
            DO(engine, "assert scroller.scroll.y == 0");
            DO(engine, "scroll scroller down --wait");
            DO(engine, "assert scroller.scroll.y > 0");
            DO(engine, "scroll scroller up 1000 --wait");
            DO(engine, "assert scroller.scroll.y == 0");

            FAILS(engine, "scroll --into-view bottom_btn --by 0,10", "invalid_arguments");
            FAILS(engine, "scroll scroller down --by 0,10", "invalid_arguments");
            FAILS(engine, "scroll scroller sideways", "invalid_arguments");
            FAILS(engine, "scroll scroller down -5", "invalid_arguments");

            // Canonical verb forms: resize WxH, pointer/touch X,Y, scroll --by DX,DY,
            // prefer/clock --wait, and screenshot reference error codes.
            const Json::Value* resized = Automation::Result(DO(engine, "resize 480x360 --wait"));
            CHECK(resized && Json::AsNumber(Json::Get(resized, S("width"))) == 480
                && Json::AsNumber(Json::Get(resized, S("height"))) == 360);
            DO(engine, "pointer move 10,20");
            DO(engine, "pointer down 10,20");
            DO(engine, "pointer up 10,20");
            DO(engine, "touch down 1 20,30");
            DO(engine, "touch move 1 25,35");
            DO(engine, "touch up 1 25,35");
            FAILS(engine, "resize 480", "invalid_arguments");
            FAILS(engine, "resize 480 360", "invalid_arguments");
            FAILS(engine, "pointer move 10", "invalid_arguments");
            FAILS(engine, "pointer move 10 20", "invalid_arguments");
            FAILS(engine, "touch down 1 20", "invalid_arguments");
            FAILS(engine, "touch down 1 20 30", "invalid_arguments");
            FAILS(engine, "scroll scroller --y 10", "invalid_arguments");
            FAILS(engine, "scroll scroller --x 10", "invalid_arguments");

            const Json::Value* prefWait = Automation::Result(DO(engine, "prefer --wait"));
            CHECK(prefWait && Json::AsBool(Json::Get(prefWait, S("settled"))));
            const Json::Value* clockWait = Automation::Result(DO(engine, "clock --wait"));
            CHECK(clockWait && Json::AsBool(Json::Get(clockWait, S("settled"))));

            LoopTest::TempDir shotDir(S("ref_err"));
            CHECK(shotDir.Ready);
            SChar outPng[FileSystem::MaxPathLength];
            SChar missingPng[FileSystem::MaxPathLength];
            SChar badPng[FileSystem::MaxPathLength];
            shotDir.Join(S("out.png"), outPng, FileSystem::MaxPathLength);
            shotDir.Join(S("missing.png"), missingPng, FileSystem::MaxPathLength);
            shotDir.Join(S("bad.png"), badPng, FileSystem::MaxPathLength);
            const u8 garbage[] = { 'n', 'o', 't', 'p', 'n', 'g' };
            CHECK(FileSystem::WriteEntireFileAtomic(badPng, garbage, sizeof(garbage)));

            SChar shotCmd[FileSystem::MaxPathLength * 3];
            SStr_Format(shotCmd, S("screenshot --out '%s' --reference '%s'"), outPng, missingPng);
            const Json::Value& missingRef = Fails(engine, shotCmd, S("unreadable_file"), __LINE__);
            CHECK(ErrorDetail(missingRef, S("path")) != nullptr);

            SStr_Format(shotCmd, S("screenshot --out '%s' --reference '%s'"), outPng, badPng);
            const Json::Value& badRef = Fails(engine, shotCmd, S("invalid_image"), __LINE__);
            CHECK(ErrorDetail(badRef, S("path")) != nullptr);

            // query --fields hints on unknown top-level field names, and stays quiet on valid ones.
            const Json::Value& badFields = DO(engine, "query scroller --depth 0 --fields id,rect,visible");
            const Json::Value* fieldHint = Json::Get(&badFields, S("hint"));
            const Json::Value* unknownFields = fieldHint ? Json::Get(fieldHint, S("unknownFields")) : nullptr;
            const Json::Value* availFields = fieldHint ? Json::Get(fieldHint, S("availableFields")) : nullptr;
            CHECK(unknownFields && Json::IsArray(unknownFields) && unknownFields->ArrayValue.Count == 2);
            CHECK(availFields && Json::IsArray(availFields) && availFields->ArrayValue.Count >= 10);
            const Json::Value& goodFields = DO(engine, "query scroller --depth 0 --fields id,geometry.border");
            CHECK(!Json::Get(&goodFields, S("hint")));

            // query --in <id> scopes standalone queries (e.g. --interactive) without requiring --type/--text.
            const Json::Value* scopedInteractive = Automation::Result(DO(engine, "query --interactive --in scroller"));
            CHECK(scopedInteractive && Json::IsArray(scopedInteractive) && scopedInteractive->ArrayValue.Count >= 2);

            // --in <container> combines naturally with a bare positional <id> across verbs.
            const Json::Value& scopedMiss = FAILS(engine, "click --in scroller bottom_b", "missing_target");
            const Json::Value* scopedSugs = ErrorDetail(scopedMiss, S("suggestions"));
            CHECK(scopedSugs && Json::IsArray(scopedSugs) && scopedSugs->ArrayValue.Count == 1
                && IsText(Json::Get(&scopedSugs->ArrayValue.Items[0], S("id")), S("bottom_btn")));
            DO(engine, "assert --in scroller bottom_btn");
            DO(engine, "assert --in scroller bottom_btn.type == button");
            DO(engine, "scroll --in scroller --into-view bottom_btn");
            DO(engine, "perf --in scroller bottom_btn text.shaped >= 0");
            FAILS(engine, "assert --in scroller", "invalid_arguments");
            FAILS(engine, "click --in scroller --id bottom_btn bottom_btn", "invalid_arguments");

            // resize 800 600 explains the canonical WxH format instead of generic arg-count error.
            const Json::Value& badResize = FAILS(engine, "resize 800 600", "invalid_arguments");
            const Json::Value* badResizeMsg = ErrorDetail(badResize, S("message"));
            CHECK(badResizeMsg && Json::IsString(badResizeMsg) && Contains(Json::AsString(badResizeMsg), S("WxH")));
        }

        Close(app);
    }

    struct BeginInputAndPaletteApp
    {
        static constexpr const SChar* c_items[] = { S("Alpha"), S("Beta"), S("Gamma") };
        static constexpr u32 c_itemCount = 3;
        static inline UI::Input::ActionHandle s_ping = {};
        static inline UI::CommandPalette::State* s_palette = nullptr;
        static inline UI::FilterableListView::State* s_list = nullptr;
        static inline u32 s_beginPings = 0;
        static inline i32 s_palettePicked = -1;
        static inline i32 s_listPicked = -1;

        static u32 FilterRows(SString filter, UI::ListView::RowInfo* rows, u32* shown)
        {
            const u32 flen = SString_IsEmpty(filter) ? 0 : SString_Length(filter);
            const SChar* needle = flen ? SString_Cstr(filter) : nullptr;
            u32 count = 0;
            for (u32 i = 0; i < c_itemCount; ++i)
            {
                u32 k = 0;
                while (k < flen && c_items[i][k] && SChar_ToLowerAscii(c_items[i][k]) == SChar_ToLowerAscii(needle[k])) ++k;
                if (k != flen) continue;
                shown[count] = i;
                rows[count++] = { .Key = i + 1, .Height = 28.0f };
            }
            return count;
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            s_beginPings = 0;
            s_palettePicked = -1;
            s_listPicked = -1;
            s_ping = UI::Input::RegisterAction(S("test.beginPing"), UI::Input::ActionOptions{}.Label(S("Begin ping")).Default(Primary(u'k')));
            s_palette = UI::CommandPalette::MakeState();
            s_list = UI::FilterableListView::MakeState();
        }

        static void Shutdown()
        {
            UI::CommandPalette::ReleaseState(s_palette);
            UI::FilterableListView::ReleaseState(s_list);
        }

        static void Begin()
        {
            if (UI::Input::Use(s_ping)) ++s_beginPings;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(16)).Gap(8));
            {
                if (UI::Button::Build(S("open_palette"), SString_Literal(frame, S("Open"))).Activated()) UI::CommandPalette::Open(s_palette);

                UI::FilterableListView::Begin(S("flv"), s_list,
                    UI::FilterableListView::Options{}.Width(UI::SizePixels(240)).Height(UI::SizePixels(180)));
                UI::ListView::RowInfo listRows[c_itemCount] = {};
                u32 listShown[c_itemCount] = {};
                const u32 listCount = FilterRows(UI::FilterableListView::FilterText(s_list), listRows, listShown);
                UI::FilterableListView::BeginList(s_list, { .Rows = { listRows, listCount } });
                UI::ListView::State* lv = UI::FilterableListView::List(s_list);
                for (i64 i = 0; i < UI::ListView::VisibleRowCount(lv); ++i)
                {
                    const i64 row = UI::ListView::VisibleRowIndex(lv, i);
                    UI::ListView::BeginRow(lv, row);
                    UI::Text(S("label"), SString_FromCStr(frame, c_items[listShown[row]]));
                    UI::ListView::EndRow(lv);
                }
                UI::FilterableListView::EndList(s_list);
                const UI::FilterableListView::Result flvRes = UI::FilterableListView::End(s_list);
                if (flvRes.ActivatedIndex >= 0 && flvRes.ActivatedIndex < (i64)listCount)
                    s_listPicked = (i32)listShown[flvRes.ActivatedIndex];
            }
            UI::EndContainer();

            UI::ListView::RowInfo palRows[c_itemCount] = {};
            u32 palShown[c_itemCount] = {};
            const u32 palCount = FilterRows(UI::CommandPalette::FilterText(s_palette), palRows, palShown);
            UI::CommandPalette::Begin(S("palette"), s_palette, { .Rows = { palRows, palCount } });
            if (UI::CommandPalette::AcceptsContent(s_palette))
            {
                UI::ListView::State* palList = UI::CommandPalette::List(s_palette);
                for (i64 row = UI::ListView::FirstVisibleRow(palList); row < UI::ListView::LastVisibleRow(palList) && row < (i64)palCount; ++row)
                {
                    UI::ListView::BeginRow(palList, row);
                    UI::Text(S("label"), SString_FromCStr(frame, c_items[palShown[row]]));
                    UI::ListView::EndRow(palList);
                }
            }
            const UI::CommandPalette::Result palRes = UI::CommandPalette::End(s_palette);
            if (palRes.ActivatedIndex >= 0 && palRes.ActivatedIndex < (i64)palCount)
                s_palettePicked = (i32)palShown[palRes.ActivatedIndex];
        }
    };

    void InputUseInBeginAndPaletteReseed()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = BeginInputAndPaletteApp::Initialize;
        config.Shutdown = BeginInputAndPaletteApp::Shutdown;
        config.Begin = BeginInputAndPaletteApp::Begin;
        config.Build = BeginInputAndPaletteApp::Build;
        Session* app = OpenApp(config, { 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        DO(engine, "key Primary+k");
        CHECK(BeginInputAndPaletteApp::s_beginPings == 1);

        DO(engine, "click open_palette --wait");
        DO(engine, "assert __cp_content.cursorIndex == 0");
        auto downTwice = [&]
        {
            auto* queue = Host::Offscreen::GetEvents(app->Host);
            EventQueue::PostKey(queue, Input::Keys::ArrowDown, Input::KeyPhase::Press, 0);
            EventQueue::PostKey(queue, Input::Keys::ArrowDown, Input::KeyPhase::Repeat, 0);
            DO(engine, "wait --frames 1");
        };
        downTwice();
        DO(engine, "assert __cp_content.cursorIndex == 2");
        DO(engine, "type zzz --wait");
        DO(engine, "assert __cp_content.count == 0");
        DO(engine, "assert __cp_content.cursorIndex == -1");
        DO(engine, "key backspace");
        DO(engine, "key backspace");
        DO(engine, "key backspace");
        DO(engine, "type gam --wait");
        DO(engine, "assert __cp_content.count == 1");
        DO(engine, "assert __cp_content.cursorIndex == 0");
        DO(engine, "key enter --wait");
        CHECK(BeginInputAndPaletteApp::s_palettePicked == 2);
        DO(engine, "key escape --wait");

        DO(engine, "type __flv_filter zzz --wait");
        DO(engine, "assert flv.count == 0");
        DO(engine, "assert flv.cursorIndex == -1");
        UI::FilterableListView::ClearFilter(BeginInputAndPaletteApp::s_list);
        DO(engine, "wait --frames 2");
        DO(engine, "assert flv.count == 3");
        DO(engine, "assert flv.cursorIndex == 0");
        DO(engine, "key enter --wait");
        CHECK(BeginInputAndPaletteApp::s_listPicked == 0);
        downTwice();
        DO(engine, "assert flv.cursorIndex == 2");

        Close(app);
    }

    struct OverflowScrollLayoutApp
    {
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column());
            {
                UI::BeginContainer(S("list"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(120)).Column().Gap(8).Overflow(UI::Overflow::Auto));
                for (u32 i = 0; i < 20; i++)
                {
                    UI::BeginContainer(UI::KeyedID(S("card"), i), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(4).Padding(UI::Padding(8)));
                    {
                        UI::BeginContainer(S("hdr"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(4));
                        UI::Text(S("title"), SString_Literal(frame, S("Card")));
                        UI::BeginContainer(S("sp"), UI::ElementOptions{}.Width(UI::SizeFill()));
                        UI::EndContainer();
                        UI::EndContainer();

                        UI::Text(S("body"),
                            SString_Literal(frame, S("Wrapped paragraph text long enough to span multiple lines across the card width.")));

                        UI::BeginContainer(S("tags"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap().AlignItems(UI::AlignItems::Center).Gap(4));
                        UI::Text(S("t0"), SString_Literal(frame, S("one")));
                        UI::Text(S("t1"), SString_Literal(frame, S("two")));
                        UI::Button::Build(S("btn"), SString_Literal(frame, S("Open")));
                        UI::Icon(S("ico"), UI::IconId::Checkmark);
                        UI::Checkbox::Build(S("chk"), true, SString_Literal(frame, S("Ok")));
                        UI::EndContainer();
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();

                UI::BeginContainer(S("pct_host"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(100)).Column());
                UI::BeginContainer(S("pct_child"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePercent(50)));
                UI::EndContainer();
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void OverflowScrollSinglePassLayout()
    {
        Session* app = OpenFor<OverflowScrollLayoutApp>({ 320, 300 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 1");
        DO(engine, "perf --reset");
        DO(engine, "wait --frames 1");

        const u64 bodyH = QueryNumber(engine, S("query body --in card:0 --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        const u64 pctH = QueryNumber(engine, S("query pct_child --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(bodyH >= 30);
        CHECK(pctH == 50);
        DO(engine, "perf layout.computed <= 280");
        DO(engine, "perf layout.cached <= 20");
        Close(app);
    }

    struct TouchpadGesturesApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline u32 MagnifyCount = 0;
        static inline f32 MagnifyTotal = 0.0f;
        static inline Input::GesturePhase LastMagnifyPhase = Input::GesturePhase::None;
        static inline bool SawPreciseScroll = false;
        static inline bool SawLineScroll = false;
        static inline bool SawMomentum = false;
        static inline f32 CanvasScrollX = 0.0f;
        static inline f32 CanvasScrollY = 0.0f;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Editor = UI::TextEditor::MakeState(4096);
            SChar text[512] = {};
            u32 len = 0;
            for (u32 i = 0; i < 40; ++i)
                len += SStr_Format(text + len, (u32)(sizeof(text) / sizeof(text[0])) - len, i + 1 < 40 ? S("row %u\n") : S("row %u"), i);
            UI::TextEditor::SetText(Editor, text, len);
            MagnifyCount = 0;
            MagnifyTotal = 0.0f;
            LastMagnifyPhase = Input::GesturePhase::None;
            SawPreciseScroll = false;
            SawLineScroll = false;
            SawMomentum = false;
            CanvasScrollX = 0.0f;
            CanvasScrollY = 0.0f;
        }

        static void Shutdown() { UI::TextEditor::ReleaseState(Editor); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Gap(UI::Sp(8)));
            {
                UI::BeginContainer(S("outer"),
                    UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(220)).Column().Gap(UI::Sp(6)).Overflow(UI::Overflow::Auto));
                for (u32 i = 0; i < 3; ++i) UI::Text(UI::KeyedID(S("top"), i), SString_Literal(frame, S("Top")));
                UI::BeginContainer(S("inner"),
                    UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(100)).FlexShrink(0).Column().Overflow(UI::Overflow::Auto));
                UI::BeginContainer(S("inner_sheet"), UI::ElementOptions{}.Width(UI::SizePixels(400)).Height(UI::SizePixels(260)).FlexShrink(0));
                UI::EndContainer();
                UI::EndContainer();
                for (u32 i = 0; i < 16; ++i) UI::Text(UI::KeyedID(S("bot"), i), SString_Literal(frame, S("Bot")));
                UI::EndContainer();

                UI::Element& canvas = UI::MakeElement(S("canvas"),
                    UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(220)).Overflow(UI::Overflow::Scroll).HideScrollbar());
                UI::ReportScrollEnds(&canvas, false, false, false, false);
                UI::Event* evt = nullptr;
                while (UI::NextEvent(&evt))
                {
                    if (evt->TargetID != canvas.ID) continue;
                    if (evt->Kind == UI::EventKind::Scroll)
                    {
                        CanvasScrollX += evt->ScrollDeltaX;
                        CanvasScrollY += evt->ScrollDeltaY;
                        if (evt->IsPreciseScroll()) SawPreciseScroll = true;
                        else SawLineScroll = true;
                        if (evt->IsMomentum()) SawMomentum = true;
                        UI::ConsumeEvent(evt);
                    }
                    else if (evt->Kind == UI::EventKind::Magnify)
                    {
                        ++MagnifyCount;
                        MagnifyTotal += evt->MagnifyDelta;
                        LastMagnifyPhase = evt->GesturePhase;
                        UI::ConsumeEvent(evt);
                    }
                }

                UI::TextEditor::Build(S("editor"), Editor,
                    UI::TextEditor::Options{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(220)).RowSnap());
            }
            UI::EndContainer();
        }
    };

    void TouchpadGesturesAndMagnify()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = TouchpadGesturesApp::Initialize;
        config.Build = TouchpadGesturesApp::Build;
        config.Shutdown = TouchpadGesturesApp::Shutdown;
        Session* app = OpenApp(config, { 700, 320 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");
        auto ScrollPos = [&](const SChar* id, const SChar* axis)
        {
            SChar line[64];
            SStr_Format(line, S("query %s --fields scroll"), id);
            return QueryNumber(engine, line, { S("scroll"), axis });
        };

        // 1. Diagonal scroll chaining: even at inner's bottom Y edge, a diagonal swipe with X room stays on inner.
        DO(engine, "scroll inner --by 0,5000 --wait");
        const u64 innerBottom = ScrollPos(S("inner"), S("y"));
        CHECK(innerBottom > 0 && ScrollPos(S("outer"), S("y")) == 0);
        DO(engine, "scroll inner --by 60,60 --wait");
        CHECK(ScrollPos(S("inner"), S("x")) > 0 && ScrollPos(S("outer"), S("y")) == 0);

        // 2. Scroll gesture latching: a touchpad gesture started inside inner stays latched on inner
        //    through Changed, Ended, and macOS-style follow-on Momentum, even after hitting inner's edge.
        DO(engine, "scroll inner --by 0,-5000 --wait");
        CHECK(ScrollPos(S("inner"), S("y")) == 0 && ScrollPos(S("outer"), S("y")) == 0);
        DO(engine, "scroll inner --phase began --by 0,0");
        DO(engine, "scroll inner --phase changed --by 0,40");
        DO(engine, "scroll inner --phase changed --by 0,5000");
        CHECK(ScrollPos(S("inner"), S("y")) == innerBottom && ScrollPos(S("outer"), S("y")) == 0);
        DO(engine, "scroll inner --phase ended --by 0,0");
        DO(engine, "scroll inner --phase momentum --by 0,120");
        CHECK(ScrollPos(S("outer"), S("y")) == 0);
        DO(engine, "scroll inner --phase ended --by 0,0");
        // Next distinct gesture at inner's bottom chains to outer.
        DO(engine, "scroll inner --phase began --by 0,120");
        DO(engine, "scroll inner --phase ended --by 0,0");
        CHECK(ScrollPos(S("outer"), S("y")) > 0);

        // 3. Custom canvas receives precise vs line scroll, momentum phase, and pinch Magnify events.
        DO(engine, "scroll canvas --by 15,25 --unit pixel --phase began");
        DO(engine, "scroll canvas --by 0,10 --unit pixel --phase momentum");
        DO(engine, "scroll canvas --unit pixel --phase ended");
        DO(engine, "scroll canvas --by 0,3 --unit line");
        CHECK(TouchpadGesturesApp::SawPreciseScroll && TouchpadGesturesApp::SawLineScroll && TouchpadGesturesApp::SawMomentum);
        CHECK(TouchpadGesturesApp::CanvasScrollX == 15.0f && TouchpadGesturesApp::CanvasScrollY == 38.0f);

        DO(engine, "magnify canvas --delta 0 --phase began");
        DO(engine, "magnify canvas --delta 0.25 --phase changed");
        DO(engine, "magnify canvas --delta -0.1 --phase changed");
        DO(engine, "magnify canvas --delta 0 --phase ended");
        CHECK(TouchpadGesturesApp::MagnifyCount == 4);
        CHECK(TouchpadGesturesApp::MagnifyTotal > 0.14f && TouchpadGesturesApp::MagnifyTotal < 0.16f);
        CHECK(TouchpadGesturesApp::LastMagnifyPhase == Input::GesturePhase::Ended);

        // 4. TextEditor with RowSnap tracks pixel scrolls directly without snapping to a full row.
        DO(engine, "scroll editor --by 0,5 --unit pixel --wait");
        const UI::TextEditor::ViewportInfo pixelView = UI::TextEditor::Viewport(TouchpadGesturesApp::Editor);
        CHECK(pixelView.FirstVisibleLine == 0 && pixelView.ScrollOffsetY > 0.0f && pixelView.ScrollOffsetY < pixelView.LineHeight);

        Close(app);
    }

    struct TouchGesturesApp
    {
        static inline u32 RowClicks = 0;
        static inline bool RowHovered = false;
        static inline u32 ListMagnifyCount = 0;
        static inline f32 ListMagnifyTotal = 0.0f;
        static inline u32 CanvasPresses = 0;
        static inline u32 CanvasDragStarts = 0;
        static inline u32 CanvasScrollCount = 0;
        static inline u32 CanvasMagnifyCount = 0;
        static inline f32 CanvasMagnifyTotal = 0.0f;
        static inline bool CanvasHovered = false;

        static void Reset()
        {
            RowClicks = 0;
            RowHovered = false;
            ListMagnifyCount = 0;
            ListMagnifyTotal = 0.0f;
            CanvasPresses = 0;
            CanvasDragStarts = 0;
            CanvasScrollCount = 0;
            CanvasMagnifyCount = 0;
            CanvasMagnifyTotal = 0.0f;
            CanvasHovered = false;
        }

        static void Build()
        {
            RowHovered = false;
            CanvasHovered = false;
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Row().Width(UI::SizeFill()).Height(UI::SizeFill()));
            {
                UI::Element& list = UI::BeginContainer(S("list"), UI::ElementOptions{}
                                                                      .Column()
                                                                      .Width(UI::SizePixels(300))
                                                                      .Height(UI::SizePixels(300))
                                                                      .Overflow(UI::Overflow::Scroll));
                {
                    for (u32 i = 0; i < 30; i++)
                    {
                        UI::Element& row = UI::MakeElement(UI::KeyedID(S("row"), i), UI::ElementOptions{}
                                                                                         .Width(UI::SizeFill())
                                                                                         .Height(UI::SizePixels(50))
                                                                                         .Hoverable()
                                                                                         .Clickable());
                        UI::ElementResult rowRes = UI::ResultFromElement(&row);
                        if (rowRes.Activated()) RowClicks++;
                        if (rowRes.Hovering() || rowRes.MouseOver()) RowHovered = true;
                    }
                }
                UI::EndContainer();
                for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
                {
                    if (evt->Kind == UI::EventKind::Magnify && evt->TargetID == list.ID)
                    {
                        ListMagnifyCount++;
                        ListMagnifyTotal += evt->MagnifyDelta;
                        UI::ConsumeEvent(evt);
                    }
                }

                UI::Element& canvas = UI::MakeElement(S("canvas"), UI::ElementOptions{}
                                                                       .Width(UI::SizePixels(300))
                                                                       .Height(UI::SizePixels(300))
                                                                       .Overflow(UI::Overflow::Scroll)
                                                                       .HideScrollbar()
                                                                       .Clickable()
                                                                       .Draggable()
                                                                       .Hoverable()
                                                                       .TouchAction(UI::TouchAction::None));
                UI::ReportScrollEnds(&canvas, false, false, false, false);
                UI::ElementResult canvasRes = UI::ResultFromElement(&canvas);
                if (canvasRes.Flags & UI::LeftPressed) CanvasPresses++;
                if (canvasRes.DragStarted()) CanvasDragStarts++;
                if (canvasRes.ScrollX != 0.0f || canvasRes.ScrollY != 0.0f) CanvasScrollCount++;
                if (canvasRes.Hovering() || canvasRes.MouseOver()) CanvasHovered = true;
                for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
                {
                    if (evt->TargetID != canvas.ID) continue;
                    if (evt->Kind == UI::EventKind::Magnify)
                    {
                        if (evt->MagnifyDelta != 0.0f) { CanvasMagnifyCount++; CanvasMagnifyTotal += evt->MagnifyDelta; }
                        UI::ConsumeEvent(evt);
                    }
                }
            }
            UI::EndContainer();
        }
    };

    void TouchGesturesAndTouchAction()
    {
        TouchGesturesApp::Reset();
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = TouchGesturesApp::Build;
        Session* app = OpenApp(config, { 640, 320 }, false);
        Automation::Engine* engine = app->Engine;
        EventQueue::Queue* events = Host::Offscreen::GetEvents(app->Host);
        DO(engine, "wait --frames 2");

        auto ListScrollY = [&]()
        {
            return QueryNumber(engine, S("query list --fields scroll"), { S("scroll"), S("y") });
        };

        // 1. 1-finger tap inside a scrollable list clicks the row without scrolling or leaving sticky hover.
        EventQueue::PostTouch(events, Input::EventKind::TouchDown, 1, 100, 25, 0);
        DO(engine, "wait --frames 1");
        EventQueue::PostTouch(events, Input::EventKind::TouchUp, 1, 102, 26, 0);
        DO(engine, "wait --frames 2");
        CHECK(TouchGesturesApp::RowClicks == 1 && ListScrollY() == 0 && !TouchGesturesApp::RowHovered);

        // 2. 1-finger drag inside a scrollable list scrolls 1:1 (no click) and coasts with momentum after lift.
        EventQueue::PostTouch(events, Input::EventKind::TouchDown, 2, 100, 250, 0);
        DO(engine, "wait --frames 1");
        EventQueue::PostTouch(events, Input::EventKind::TouchMove, 2, 100, 190, 0);
        DO(engine, "wait --frames 1");
        EventQueue::PostTouch(events, Input::EventKind::TouchMove, 2, 100, 130, 0);
        DO(engine, "wait --frames 1");
        const u64 scrollAtLift = ListScrollY();
        CHECK(TouchGesturesApp::RowClicks == 1 && scrollAtLift >= 110);
        EventQueue::PostTouch(events, Input::EventKind::TouchUp, 2, 100, 130, 0);
        DO(engine, "wait --frames 10");
        CHECK(ListScrollY() > scrollAtLift + 20);
        // Settling via a new tap stops momentum cleanly.
        DO(engine, "wait --frames 40");

        // 3. 2-finger pinch on an Auto scrollable list locks to Magnify and does NOT scroll the list.
        const u64 scrollBeforePinch = ListScrollY();
        EventQueue::PostTouch(events, Input::EventKind::TouchDown, 10, 100, 150, 0);
        EventQueue::PostTouch(events, Input::EventKind::TouchDown, 11, 200, 150, 0);
        DO(engine, "wait --frames 1");
        EventQueue::PostTouch(events, Input::EventKind::TouchMove, 10, 80, 160, 0);
        EventQueue::PostTouch(events, Input::EventKind::TouchMove, 11, 220, 160, 0);
        DO(engine, "wait --frames 1");
        EventQueue::PostTouch(events, Input::EventKind::TouchUp, 10, 80, 160, 0);
        EventQueue::PostTouch(events, Input::EventKind::TouchUp, 11, 220, 160, 0);
        DO(engine, "wait --frames 1");
        CHECK(TouchGesturesApp::ListMagnifyCount >= 1 && TouchGesturesApp::ListMagnifyTotal > 0.25f);
        CHECK(ListScrollY() == scrollBeforePinch);

        // 4. TouchAction::None canvas receives immediate 1-finger press/drag and simultaneous 2-finger pan + pinch.
        EventQueue::PostTouch(events, Input::EventKind::TouchDown, 20, 450, 150, 0);
        DO(engine, "wait --frames 1");
        CHECK(TouchGesturesApp::CanvasPresses == 1);
        EventQueue::PostTouch(events, Input::EventKind::TouchMove, 20, 480, 150, 0);
        DO(engine, "wait --frames 1");
        CHECK(TouchGesturesApp::CanvasDragStarts == 1);
        EventQueue::PostTouch(events, Input::EventKind::TouchUp, 20, 480, 150, 0);
        DO(engine, "wait --frames 1");

        EventQueue::PostTouch(events, Input::EventKind::TouchDown, 30, 400, 150, 0);
        EventQueue::PostTouch(events, Input::EventKind::TouchDown, 31, 500, 150, 0);
        DO(engine, "wait --frames 1");
        EventQueue::PostTouch(events, Input::EventKind::TouchMove, 30, 380, 120, 0);
        EventQueue::PostTouch(events, Input::EventKind::TouchMove, 31, 520, 120, 0);
        DO(engine, "wait --frames 1");
        EventQueue::PostTouch(events, Input::EventKind::TouchUp, 30, 380, 120, 0);
        EventQueue::PostTouch(events, Input::EventKind::TouchUp, 31, 520, 120, 0);
        DO(engine, "wait --frames 1");
        CHECK(TouchGesturesApp::CanvasScrollCount >= 1 && TouchGesturesApp::CanvasMagnifyCount >= 1 && TouchGesturesApp::CanvasMagnifyTotal > 0.25f);
        CHECK(!TouchGesturesApp::CanvasHovered);

        // 5. Real mouse movement restores hover after touch suppressed it.
        DO(engine, "pointer move 450,150");
        DO(engine, "wait --frames 2");
        CHECK(TouchGesturesApp::CanvasHovered);

        // 6. Momentum stops immediately upon hitting a scroll boundary instead of burning frames.
        EventQueue::PostTouch(events, Input::EventKind::TouchDown, 40, 100, 40, 0);
        DO(engine, "wait --frames 1");
        EventQueue::PostTouch(events, Input::EventKind::TouchMove, 40, 100, 180, 0);
        DO(engine, "wait --frames 1");
        EventQueue::PostTouch(events, Input::EventKind::TouchMove, 40, 100, 290, 0);
        DO(engine, "wait --frames 1");
        EventQueue::PostTouch(events, Input::EventKind::TouchUp, 40, 100, 290, 0);
        const Json::Value* settle = Automation::Result(Automation::Run(engine, S("wait")));
        const Json::Value* framesVal = settle ? Json::Get(settle, S("frames")) : nullptr;
        CHECK(ListScrollY() == 0 && framesVal && Json::AsUInt(framesVal) < 40);

        Close(app);
    }

    struct CustomWidgetOptions : UI::OptionsBase<CustomWidgetOptions, UI::OptionCap::Control> {};

    struct CustomComponentHelpersApp
    {
        static inline bool Passed = false;

        static void DefaultBg(UI::Element*) {}
        static void DefaultFg(UI::Element*) {}
        static void CallerFg(UI::Element*) {}
        static Size32 DefaultMeasure(UI::LayoutNode*, UI::Constraints) { return {}; }
        static Size32 CallerMeasure(UI::LayoutNode*, UI::Constraints) { return {}; }

        static void Build()
        {
            UI::ElementOptions defaults = UI::ElementOptions{}
                .Width(UI::SizeFill())
                .Height(UI::SizePixels(120))
                .KeyboardActivatable(true)
                .FontSize(16)
                .RenderBackground(DefaultBg)
                .RenderForeground(DefaultFg);
            defaults.Style.MeasureContent = DefaultMeasure;

            const UI::ElementOptions merged = CustomWidgetOptions{}
                .Height(UI::SizePixels(80))
                .KeyboardFocusable(false)
                .WithDefaults(defaults);
            const bool mergeOk = merged.Layout.Width.Set && merged.Layout.Width.Value.Kind == UI::SizeKind::Fill
                && merged.Layout.Height.Set && merged.Layout.Height.Value.Value == 80.0f
                && merged.Text.FontSize.Set && merged.Text.FontSize.Value == 16
                && merged.Behavior.KeyboardFocusable.Set && !merged.Behavior.KeyboardFocusable.Value
                && merged.Behavior.KeyboardActivatable.Set && !merged.Behavior.KeyboardActivatable.Value
                && merged.Style.RenderBackground == DefaultBg
                && merged.Style.RenderForeground == DefaultFg
                && merged.Style.MeasureContent == DefaultMeasure;

            CustomWidgetOptions callerOverrides = CustomWidgetOptions{}.RenderForeground(CallerFg);
            callerOverrides.Style.MeasureContent = CallerMeasure;
            const UI::ElementOptions overridden = callerOverrides.WithDefaults(defaults);
            const bool overrideOk = overridden.Style.RenderBackground == DefaultBg
                && overridden.Style.RenderForeground == CallerFg
                && overridden.Style.MeasureContent == CallerMeasure;

            const UI::ComponentSize baseSize = UI::EffectiveComponentSize();
            const UI::ControlMetrics baseMetrics = UI::GetControlMetrics();
            const bool defaultRowOk = UI::TableView::DefaultRowHeight() == baseMetrics.Height
                && UI::ListView::DefaultRowHeight() == baseMetrics.Height
                && UI::TreeView::DefaultRowHeight() == baseMetrics.Height
                && UI::Chip::Height() == UI::Chip::Height(baseSize)
                && UI::Overlay::SurfaceDefaults()._Size.Or(UI::ComponentSize::Medium) == baseSize
                && baseMetrics.CornerRadius == UI::ControlCornerRadius(baseSize)
                && baseMetrics.BorderWidth == UI::c_controlBorderWidth;

            UI::InheritedStyle inherited = {};
            inherited.Size = UI::ComponentSize::Large;
            UI::PushInheritedStyle(inherited);
            const UI::ComponentSize inheritedSize = UI::EffectiveComponentSize();
            const UI::ComponentSize explicitSize = UI::EffectiveComponentSize(UI::ComponentSize::Small);
            const UI::ControlMetrics largeMetrics = UI::GetControlMetrics();
            const UI::ControlMetrics smallMetrics = UI::GetControlMetrics(UI::ComponentSize::Small);
            const bool inheritedOk = inheritedSize == UI::ComponentSize::Large
                && explicitSize == UI::ComponentSize::Small
                && largeMetrics.Height > smallMetrics.Height
                && largeMetrics.Gap > smallMetrics.Gap
                && largeMetrics.CornerRadius == UI::ControlCornerRadius(UI::ComponentSize::Large)
                && smallMetrics.CornerRadius == UI::ControlCornerRadius(UI::ComponentSize::Small)
                && largeMetrics.CornerRadius > smallMetrics.CornerRadius
                && largeMetrics.BorderWidth == UI::c_controlBorderWidth
                && smallMetrics.BorderWidth == UI::c_controlBorderWidth
                && UI::TableView::DefaultRowHeight() == largeMetrics.Height;
            UI::PopInheritedStyle();

            Passed = mergeOk && overrideOk && defaultRowOk && inheritedOk;
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::EndContainer();
        }
    };

    void CustomComponentHelpers()
    {
        CustomComponentHelpersApp::Passed = false;
        Session* app = OpenFor<CustomComponentHelpersApp>({ 320, 200 });
        DO(app->Engine, "wait --frames 1");
        CHECK(CustomComponentHelpersApp::Passed);
        Close(app);
    }

    struct RichTextTestApp
    {
        static inline Opt<u32> LastHoveredLink = {};
        static inline Opt<u32> LastClickedLink = {};
        static inline u32 LinkClickCount = 0;
        static inline u32 LastSelStart = 0;
        static inline u32 LastSelEnd = 0;

        static void Reset()
        {
            LastHoveredLink = {};
            LastClickedLink = {};
            LinkClickCount = 0;
            LastSelStart = 0;
            LastSelEnd = 0;
        }

        static void Build()
        {
            SArena* arena = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(12)).Gap(12));
            {
                UI::BeginContainer(S("fit_box"), UI::ElementOptions{}.Width(UI::SizeFit()).Height(UI::SizeFit()));
                {
                    const SChar* fitStr = S("Status: ready inline_code ok");
                    const UI::RichText::Span fitSpans[] = {
                        { .Start = 0, .Length = 7, .FontStyle = Renderer::FontStyle_Bold },
                        { .Start = 8, .Length = 5, .TextColor = Color(40, 180, 90) },
                        { .Start = 14, .Length = 11, .BackgroundColor = Color(60, 60, 75), .FontFamily = Font::Monospace, .CornerRadius = 4, .HorizontalPadding = 3 },
                    };
                    UI::RichText::Build(S("fit_multi"), SString_FromCStr(arena, fitStr), fitSpans, 3,
                        UI::RichText::Options{}.Width(UI::SizeFit()).Height(UI::SizeFit()));
                }
                UI::EndContainer();

                UI::Text(S("sel_plain"), SString_Literal(arena, S("Selectable plain text")),
                    UI::TextOptions{}.Selectable().Width(UI::SizeFit()));

                const SChar* docStr = S("Open link now\nSecond paragraph has bold colored words that wrap cleanly");
                const UI::RichText::Span docSpans[] = {
                    { .Start = 5, .Length = 4, .LinkId = 42u },
                    { .Start = 35, .Length = 12, .FontStyle = Renderer::FontStyle_Bold },
                    { .Start = 40, .Length = 13, .TextColor = Color(220, 80, 60) },
                };
                const UI::RichText::Result r = UI::RichText::Build(S("wrapped"), SString_FromCStr(arena, docStr), docSpans, 3,
                    UI::RichText::Options{}.Width(UI::SizePixels(180)).Selectable());
                LastHoveredLink = r.HoveredLink;
                if (r.ClickedLink)
                {
                    LastClickedLink = r.ClickedLink;
                    LinkClickCount++;
                }
                LastSelStart = r.SelectionStart;
                LastSelEnd = r.SelectionEnd;

                const UI::RichText::Span blockSpans[] = {
                    { .Start = 0, .Length = 2, .TextColor = Color(255, 0, 0), .FontSize = 36 },
                    { .Start = 2, .Length = 2, .TextColor = Color(0, 0, 255), .FontSize = 36 },
                };
                UI::RichText::Build(S("blocks"), SString_Literal(arena, S("\u2588\u2588\u2588\u2588")), blockSpans, 2);

                const UI::RichText::Span pillSpans[] = {
                    { .Start = 0, .Length = 12, .BackgroundColor = Color(0, 0, 255, 128), .CornerRadius = 4, .HorizontalPadding = 3 },
                    { .Start = 4, .Length = 2, .TextColor = Color(255, 0, 0) },
                };
                UI::RichText::Build(S("pill"), SString_Literal(arena, S("            ")), pillSpans, 2);

                const UI::RichText::Span spaceLink[] = { { .Start = 0, .Length = 8, .LinkId = 7u } };
                UI::RichText::Build(S("space_link"), SString_Literal(arena, S("        ")), spaceLink, 1);
                UI::Text(S("underlined_spaces"), SString_Literal(arena, S("        ")), UI::TextOptions{}.Underline());

                const UI::RichText::Span twoColors[] = {
                    { .Start = 0, .Length = 6, .TextColor = Color(255, 0, 0), .Decorations = Renderer::TextDecoration_Underline },
                    { .Start = 6, .Length = 6, .TextColor = Color(0, 0, 255), .Decorations = Renderer::TextDecoration_Underline },
                };
                UI::RichText::Build(S("two_color_underline"), SString_Literal(arena, S("            ")), twoColors, 2);
            }
            UI::EndContainer();
        }
    };

    void RichTextComponent()
    {
        RichTextTestApp::Reset();
        Session* app = OpenFor<RichTextTestApp>({ 480, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        DO(engine, "assert fit_multi.lineCount == 1");
        DO(engine, "assert fit_multi.spanCount == 3");

        const u64 lines = QueryNumber(engine, S("query wrapped --fields data.lineCount"), { S("data"), S("lineCount") });
        CHECK(lines >= 3 && lines != UINT64_MAX);

        DO(engine, "hover wrapped --offset 48,8");
        CHECK(RichTextTestApp::LastHoveredLink && RichTextTestApp::LastHoveredLink.Value == 42u);
        CHECK(Host::Offscreen::GetLastOutput(app->Host).Cursor == UI::Cursor::Hand);
        DO(engine, "assert wrapped.hoveredLink == 42");

        DO(engine, "hover wrapped --offset 12,8");
        CHECK(!RichTextTestApp::LastHoveredLink);
        CHECK(Host::Offscreen::GetLastOutput(app->Host).Cursor == UI::Cursor::IBeam);

        DO(engine, "hover sel_plain");
        CHECK(Host::Offscreen::GetLastOutput(app->Host).Cursor == UI::Cursor::IBeam);

        DO(engine, "hover wrapped --offset 48,8");

        DO(engine, "click wrapped --offset 48,8");
        CHECK(RichTextTestApp::LinkClickCount == 1);
        CHECK(RichTextTestApp::LastClickedLink && RichTextTestApp::LastClickedLink.Value == 42u);

        DO(engine, "wait --frames 60");
        DO(engine, "click wrapped --offset 12,8 --count 2");
        CHECK(RichTextTestApp::LastSelStart == 0 && RichTextTestApp::LastSelEnd == 4);

        DO(engine, "key --action edit.copy");
        {
            SArena* scratch = SArena_Create({ .Name = "clip" });
            u32 clipLen = 0;
            const SChar* clip = Clipboard::GetText(scratch, &clipLen);
            CHECK(clip && clipLen == 4 && SStr_Compare(clip, S("Open")) == 0);
            SArena_Release(scratch);
        }

        DO(engine, "key --action edit.selectAll");
        CHECK(RichTextTestApp::LastSelStart == 0 && RichTextTestApp::LastSelEnd > 50);

        DO(engine, "key Escape");
        CHECK(RichTextTestApp::LastSelStart == RichTextTestApp::LastSelEnd);

        const u32 clicksBeforeDrag = RichTextTestApp::LinkClickCount;
        DO(engine, "drag wrapped --offset 48,8 --by 52,0");
        CHECK(RichTextTestApp::LinkClickCount == clicksBeforeDrag);
        CHECK(RichTextTestApp::LastSelEnd > RichTextTestApp::LastSelStart);

        const Json::Value* blocks = Json::Get(Automation::Result(DO(engine, "ink blocks")), S("bounds"));
        const u32 blocksX = Json::AsUInt(Json::Get(blocks, S("x")), 0);
        const u32 blocksY = Json::AsUInt(Json::Get(blocks, S("y")), 0);
        const u32 blocksWidth = Json::AsUInt(Json::Get(blocks, S("width")), 0);
        const u32 blocksHeight = Json::AsUInt(Json::Get(blocks, S("height")), 0);
        CHECK(blocksWidth > 40 && blocksHeight > 24);
        auto channelsAt = [&](u32 x, u32 y, u32* red, u32* blue)
        {
            SChar command[64];
            SStr_Format(command, S("ink --at %u,%u"), x, y);
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(engine, command)), S("color"));
            const SChar* hex = color && Json::IsString(color) ? Json::AsString(color) : S("#00000000");
            auto channel = [hex](u32 at)
            {
                u32 value = 0;
                for (u32 i = at; i < at + 2; i++) value = value * 16 + (u32)(hex[i] <= u'9' ? hex[i] - u'0' : (hex[i] | 0x20) - u'a' + 10);
                return value;
            };
            *red = channel(1);
            *blue = channel(5);
        };
        u32 red = 0;
        u32 blue = 0;
        channelsAt(blocksX + blocksWidth / 4, blocksY + blocksHeight / 2, &red, &blue);
        CHECK(red > 200 && blue < 60);
        channelsAt(blocksX + blocksWidth * 3 / 4, blocksY + blocksHeight / 2, &red, &blue);
        CHECK(blue > 200 && red < 60);

        const Json::Value* pill = Json::Get(Automation::Result(DO(engine, "ink pill")), S("bounds"));
        const u32 pillX = Json::AsUInt(Json::Get(pill, S("x")), 0);
        const u32 pillY = Json::AsUInt(Json::Get(pill, S("y")), 0) + Json::AsUInt(Json::Get(pill, S("height")), 0) / 2;
        const u32 pillWidth = Json::AsUInt(Json::Get(pill, S("width")), 0);
        CHECK(pillWidth > 30);
        u32 firstRed = 0;
        u32 firstBlue = 0;
        channelsAt(pillX + 1, pillY, &firstRed, &firstBlue);
        bool uniform = firstBlue > 0;
        for (u32 x = pillX + 2; uniform && x + 1 < pillX + pillWidth; x++)
        {
            channelsAt(x, pillY, &red, &blue);
            uniform = red == firstRed && blue == firstBlue;
        }
        CHECK(uniform);

        CHECK(Json::IsObject(Json::Get(Automation::Result(DO(engine, "ink underlined_spaces")), S("bounds"))));

        const Json::Value* bar = Json::Get(Automation::Result(DO(engine, "ink two_color_underline")), S("bounds"));
        const u32 barX = Json::AsUInt(Json::Get(bar, S("x")), 0);
        const u32 barY = Json::AsUInt(Json::Get(bar, S("y")), 0);
        const u32 barWidth = Json::AsUInt(Json::Get(bar, S("width")), 0);
        CHECK(barWidth > 20);
        channelsAt(barX + barWidth / 4, barY, &red, &blue);
        CHECK(red > 200 && blue < 60);
        channelsAt(barX + barWidth * 3 / 4, barY, &red, &blue);
        CHECK(blue > 200 && red < 60);

        DO(engine, "hover fit_multi");
        CHECK(Json::IsNull(Json::Get(Automation::Result(DO(engine, "ink space_link")), S("bounds"))));
        DO(engine, "perf --reset");
        DO(engine, "hover space_link --offset 8,9");
        DO(engine, "assert space_link.hoveredLink == 7");
        const Json::Value* underline = Json::Get(Automation::Result(DO(engine, "ink space_link")), S("bounds"));
        CHECK(Json::IsObject(underline) && Json::AsUInt(Json::Get(underline, S("height")), 99) <= 3
            && Json::AsUInt(Json::Get(underline, S("width")), 0) > 10);
        DO(engine, "perf text.shaped == 0");

        Close(app);
    }

    struct RichTextCullCacheApp
    {
        static inline SArena* StateArena = nullptr;
        static inline UI::RichText::State* Retained = nullptr;
        static inline bool ShowStateless = true;
        static inline bool ShowRetained = false;
        static inline bool ShowPlainText = false;
        static inline bool ShowTwoLinks = false;
        static inline SChar BigDoc[4096] = {};
        static inline u32 BigDocLen = 0;
        static inline u32 MarkerStart = 0;
        static inline u32 MarkerLen = 0;

        static void InitDoc()
        {
            BigDocLen = 0;
            for (u32 line = 0; line < 120; line++)
            {
                SChar buf[40];
                if (line == 100)
                {
                    MarkerStart = BigDocLen;
                    SStr_Format(buf, S("\u2588\u2588\u2588\u2588\u2588\u2588\u2588\u2588 line %03u\n"), line);
                    MarkerLen = 8;
                }
                else
                {
                    SStr_Format(buf, S("Alpha beta gamma line %03u\n"), line);
                }
                const u32 n = SStr_Length(buf);
                memcpy(BigDoc + BigDocLen, buf, (size_t)n * sizeof(SChar));
                BigDocLen += n;
            }
            BigDoc[BigDocLen] = 0;
        }

        static void Init(SArena* perm, SArena*, const SChar*)
        {
            StateArena = perm;
            InitDoc();
            Retained = UI::RichText::MakeState();
            const UI::RichText::Span spans[] = {
                { .Start = 0, .Length = 5, .FontStyle = Renderer::FontStyle_Bold },
                { .Start = MarkerStart, .Length = MarkerLen, .TextColor = Color(0, 220, 40) },
            };
            UI::RichText::Set(Retained, SString_Make(perm, BigDocLen + 1, BigDoc, BigDocLen), spans, 2);
        }

        static void Shutdown()
        {
            UI::RichText::ReleaseState(Retained);
            Retained = nullptr;
        }

        static void Build()
        {
            SArena* arena = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(8)).Gap(8));
            {
                UI::BeginContainer(S("scroll_box"),
                    UI::ElementOptions{}
                        .Width(UI::SizeFill())
                        .Height(UI::SizePixels(100))
                        .MaxHeight(UI::SizePixels(100))
                        .Overflow(UI::Overflow::Auto));
                {
                    const SString doc = SString_Make(arena, BigDocLen + 1, BigDoc, BigDocLen);
                    const UI::RichText::Span spans[] = {
                        { .Start = 0, .Length = 5, .FontStyle = Renderer::FontStyle_Bold },
                        { .Start = MarkerStart, .Length = MarkerLen, .TextColor = Color(0, 220, 40) },
                    };
                    if (ShowStateless)
                    {
                        UI::RichText::Build(S("rt_scroll"), doc, spans, 2,
                            UI::RichText::Options{}.Width(UI::SizeFill()).Height(UI::SizeFit()));
                    }
                    if (ShowRetained && Retained)
                    {
                        UI::RichText::Build(S("rt_retained"), Retained,
                            UI::RichText::Options{}.Width(UI::SizeFill()).Height(UI::SizeFit()));
                    }
                    if (ShowPlainText)
                    {
                        UI::Text(S("txt_scroll"), doc, UI::TextOptions{}.Width(UI::SizeFill()).Height(UI::SizeFit()));
                    }
                }
                UI::EndContainer();

                if (ShowTwoLinks)
                {
                    const UI::RichText::Span linkSpans[] = { { .Start = 0, .Length = 8, .LinkId = 9u } };
                    UI::RichText::Build(S("link_a"), SString_Literal(arena, S("        ")), linkSpans, 1);
                    UI::RichText::Build(S("link_b"), SString_Literal(arena, S("        ")), linkSpans, 1);
                }
            }
            UI::EndContainer();
        }
    };

    void RichTextViewportCullingAndCaching()
    {
        RichTextCullCacheApp::ShowStateless = true;
        RichTextCullCacheApp::ShowRetained = false;
        RichTextCullCacheApp::ShowPlainText = false;
        RichTextCullCacheApp::ShowTwoLinks = false;

        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = RichTextCullCacheApp::Init;
        config.Shutdown = RichTextCullCacheApp::Shutdown;
        config.Build = RichTextCullCacheApp::Build;
        Session* app = OpenApp(config, { 360, 260 });
        Automation::Engine* engine = app->Engine;

        DO(engine, "wait --frames 2");
        DO(engine, "assert rt_scroll.lineCount >= 120");

        DO(engine, "perf --reset");
        DO(engine, "wait --frames 1");
        DO(engine, "perf text.shaped == 0");
        DO(engine, "perf text.requests == 0");
        DO(engine, "perf draw.instances > 30");
        DO(engine, "perf draw.instances < 500");

        DO(engine, "perf --reset");
        DO(engine, "resize 240x260");
        DO(engine, "wait --frames 1");
        DO(engine, "perf text.shaped == 0");
        DO(engine, "perf draw.instances < 500");

        DO(engine, "resize 360x260");
        DO(engine, "wait --frames 1");
        const u64 overflowH = QueryNumber(engine, S("query scroll_box --fields scroll"), { S("scroll"), S("overflowHeight") });
        CHECK(overflowH > 1000 && overflowH != UINT64_MAX);
        {
            const u64 targetY = ((overflowH + 100) * 100) / 121;
            const u64 scrollDelta = targetY > 30 ? targetY - 30 : 0;
            SChar scrollCmd[96];
            SStr_Format(scrollCmd, S("scroll scroll_box --by 0,%llu --unit pixel --wait"), (unsigned long long)scrollDelta);
            Do(engine, scrollCmd, __LINE__);
        }
        DO(engine, "perf --reset");
        DO(engine, "wait --frames 1");
        DO(engine, "perf text.shaped == 0");
        DO(engine, "perf draw.instances > 30");
        DO(engine, "perf draw.instances < 500");
        {
            const SArenaTemp readArena = SArena_BeginScratch();
            const Image::Pixels frame = Host::Offscreen::ReadFrame(app->Host, { 8, 8, 352, 108 }, readArena.Arena);
            u32 greenPixels = 0;
            for (u32 y = 0; y < frame.Height; y++)
            {
                const u8* row = frame.Data + y * frame.Stride;
                for (u32 x = 0; x < frame.Width; x++)
                {
                    if (row[x * 4 + 1] > 180 && row[x * 4 + 0] < 60 && row[x * 4 + 2] < 80) greenPixels++;
                }
            }
            CHECK(greenPixels > 20);
            SArena_EndScratch(readArena);
        }

        RichTextCullCacheApp::ShowStateless = false;
        RichTextCullCacheApp::ShowPlainText = true;
        DO(engine, "scroll scroll_box --by 0,-10000 --unit pixel --wait");
        DO(engine, "wait --frames 2");
        DO(engine, "perf --reset");
        DO(engine, "wait --frames 1");
        DO(engine, "perf text.shaped == 0");
        DO(engine, "perf text.requests == 0");
        DO(engine, "perf draw.instances > 30");
        DO(engine, "perf draw.instances < 500");

        RichTextCullCacheApp::ShowPlainText = false;
        RichTextCullCacheApp::ShowRetained = true;
        DO(engine, "wait --frames 2");
        DO(engine, "assert rt_retained.lineCount >= 120");
        DO(engine, "perf --reset");
        DO(engine, "wait --frames 2");
        DO(engine, "perf text.shaped == 0");
        DO(engine, "perf text.requests == 0");
        DO(engine, "perf draw.instances > 30");
        DO(engine, "perf draw.instances < 1000");

        UI::RichText::Set(RichTextCullCacheApp::Retained, SString_Literal(RichTextCullCacheApp::StateArena, S("Short updated text")));
        DO(engine, "wait --frames 2");
        DO(engine, "assert rt_retained.lineCount == 1");
        DO(engine, "assert rt_retained.text == 'Short updated text'");

        RichTextCullCacheApp::ShowRetained = false;
        RichTextCullCacheApp::ShowTwoLinks = true;
        DO(engine, "wait --frames 2");
        DO(engine, "perf --reset");
        DO(engine, "hover link_a --offset 8,9");
        DO(engine, "assert link_a.hoveredLink == 9");
        DO(engine, "perf text.shaped == 0");
        CHECK(Json::IsObject(Json::Get(Automation::Result(DO(engine, "ink link_a")), S("bounds"))));
        CHECK(Json::IsNull(Json::Get(Automation::Result(DO(engine, "ink link_b")), S("bounds"))));

        {
            Renderer::Target* target = Renderer::CreateTextureTarget();
            Renderer::BeginFrame(target, { 200, 200 }, 1.0f, Color{ 0, 0, 0, 255 });
            Renderer::PushClipRect({ 0, 50, 200, 100 });
            const auto& instances = Renderer::Internal::CurrentDrawList().Instances;
            const u32 before = instances.Count;
            const SArenaTemp scratch = SArena_BeginScratch();
            const SString sample = SString_Literal(scratch.Arena, S("Vertically culled line of text"));
            Renderer::DrawString(sample, { 0, 0, 200, 20 }, Color{ 255, 255, 255, 255 }, { nullptr, 14 });
            Renderer::DrawString(sample, { 0, 140, 200, 160 }, Color{ 255, 255, 255, 255 }, { nullptr, 14 });
            CHECK(instances.Count == before);
            Renderer::DrawString(sample, { 0, 60, 200, 80 }, Color{ 255, 255, 255, 255 }, { nullptr, 14 });
            CHECK(instances.Count > before);
            SArena_EndScratch(scratch);
            Renderer::PopClipRect();
            Renderer::EndFrame();
            Renderer::DestroyTarget(target);
        }

        Close(app);
    }

    void DesktopRequests()
    {
        Host::Config config = {};
        config.Build = []() {};
        Session* app = OpenApp(config);
        SArena* arena = SArena_Create();
        CHECK(Clipboard::GetText(arena) == nullptr);
        CHECK(Clipboard::SetText(S("copy"), 4));
        CHECK(SStr_Compare(Clipboard::GetText(arena), S("copy")) == 0);
        CHECK(FileSystem::GetDirectory(arena, FileSystem::Directory::Temporary) != nullptr);
        CHECK(SStr_Compare(FileSystem::GetParent(arena, S("/project/files/")), S("/project")) == 0);
        CHECK(SStr_Compare(FileSystem::GetParent(arena, S("/file")), S("/")) == 0);
        CHECK(SStr_Compare(FileSystem::GetExtension(S("/dir.v1/file.tar.gz")), S("gz")) == 0);
        CHECK(FileSystem::GetExtension(S("/dir.v1/.hidden")) == nullptr);
        CHECK(SStr_Compare(FileSystem::GetFileName(FileSystem::JoinPath(arena, S("/dir"), S("file"))), S("file")) == 0);
        SArena_Release(arena);

        u32 calls = 0;
        auto callback = [](const Desktop::Result& result)
        {
            auto* counter = (u32*)result.UserData;
            switch (++*counter)
            {
            case 1:
                CHECK(result.Accepted() && result.PathCount == 2);
                CHECK(SStr_Compare(result.Paths[1], S("image.png")) == 0);
                break;
            case 2: CHECK(result.Outcome == Desktop::Status::Cancelled); break;
            case 3: CHECK(result.Outcome == Desktop::Status::Unsupported); break;
            case 4: CHECK(result.Outcome == Desktop::Status::Cancelled && result.ButtonIndex == 1); break;
            default: CHECK(false);
            }
        };
        DO(app->Engine, "desktop files first.png,image.png");
        CHECK(Desktop::OpenFile({ .Multiple = true }, callback, &calls).IsValid());
        auto cancel = Desktop::PickFolder({}, callback, &calls);
        CHECK(Desktop::Cancel(cancel));
        CHECK(!Desktop::Cancel(cancel));
        CHECK(Desktop::OpenUrl(S("https://example.org"), callback, &calls).IsValid());
        CHECK(!Desktop::OpenUrl(S("not a URL")).IsValid());
        CHECK(calls == 0);
        DO(app->Engine, "wait --frames 1");
        CHECK(calls == 1);
        DO(app->Engine, "wait --frames 2");
        CHECK(calls == 3);
        const Desktop::MessageButton buttons[] = { { S("Okay") }, { S("Cancel"), Desktop::ButtonRole::Cancel } };
        DO(app->Engine, "desktop button 1");
        CHECK(Desktop::ShowMessage({ .Message = S("Confirm?"), .Buttons = buttons, .ButtonCount = 2 }, callback, &calls).IsValid());
        DO(app->Engine, "wait --frames 1");
        CHECK(calls == 4);

        Host::Offscreen::SetDesktopResponder(app->Host, [](void*, const Desktop::Internal::Options& o, SArena*, Desktop::Result*)
        {
            CHECK(SStr_Compare(o.Title, S("Title")) == 0);
            CHECK(SStr_Compare(o.Filters[0].Extensions[0], S("png")) == 0);
        }, nullptr);
        SChar title[] = S("Title");
        SChar ext[] = S("png");
        const SChar* extensions[] = { ext };
        const Desktop::FileFilter filter = { S("Images"), extensions, 1 };
        CHECK(Desktop::OpenFile({ .Title = title, .Filters = &filter, .FilterCount = 1 }, nullptr).IsValid());
        title[0] = ext[0] = 0;
        DO(app->Engine, "wait --frames 1");
        CHECK(Desktop::SaveFile({}, callback, &calls).IsValid());
        Close(app);
        CHECK(calls == 4);
    }

    struct OverlayPrimitivesApp
    {
        static inline UI::Overlay::State State = {};
        static inline bool ClosedReturnedFalse = false;
        static inline bool PlacementOk = false;
        static inline bool NativeHandleNull = false;
        static inline f32 LastPresence = -1.0f;
        static inline f32 LastOpacity = -1.0f;
        static inline f32 LastScale = -1.0f;

        static void Build()
        {
            NativeHandleNull = Host::GetNativeWindowHandle() == nullptr;

            UI::Overlay::FlyoutParams params = {};
            params.AnchorRect = { 10, 10, 80, 30 };
            params.Anchor = UI::Overlay::Anchor::Bottom;
            params.Gap = 4;
            const UI::Overlay::Placement p = UI::Overlay::ResolvePlacement(params, { 120, 60 });
            PlacementOk = p.Side == UI::Overlay::Anchor::Bottom && p.PanelOffset.Top == 34 && p.PanelOffset.Left == 10;

            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            if (UI::Button::Build(S("open"), SString_Literal(UI::GetArena(), S("Open"))).Activated()) UI::Overlay::Open(&State);
            if (UI::Button::Build(S("close"), SString_Literal(UI::GetArena(), S("Close"))).Activated()) UI::Overlay::Close(&State);

            f32 presence = -1.0f;
            if (!UI::Overlay::StepPresence(&State, &presence))
            {
                if (presence == 0.0f) ClosedReturnedFalse = true;
            }
            else
            {
                UI::BeginFloatingLayer(UI::Layer::Popup);
                UI::Element& panel = UI::BeginContainer(S("custom_overlay"),
                    UI::ElementOptions{}.Width(UI::SizePixels(100)).Height(UI::SizePixels(50)).Position(UI::Position::Absolute));
                UI::Overlay::ApplyPresence(&panel, presence);
                LastPresence = presence;
                LastOpacity = panel.Style.Opacity;
                LastScale = panel.VisualTransform.ScaleX;
                UI::EndContainer();
                UI::EndFloatingLayer();
            }
            UI::EndContainer();
        }
    };

    void OverlayPrimitivesAndNativeHandle()
    {
        OverlayPrimitivesApp::State = {};
        OverlayPrimitivesApp::ClosedReturnedFalse = false;
        OverlayPrimitivesApp::PlacementOk = false;
        OverlayPrimitivesApp::NativeHandleNull = false;
        OverlayPrimitivesApp::LastPresence = -1.0f;
        OverlayPrimitivesApp::LastOpacity = -1.0f;
        OverlayPrimitivesApp::LastScale = -1.0f;

        Session* app = OpenFor<OverlayPrimitivesApp>({ 320, 200 });
        DO(app->Engine, "wait --frames 1");
        CHECK(OverlayPrimitivesApp::NativeHandleNull);
        CHECK(OverlayPrimitivesApp::PlacementOk);
        CHECK(OverlayPrimitivesApp::ClosedReturnedFalse);
        CHECK(!UI::Overlay::IsOpen(&OverlayPrimitivesApp::State));

        DO(app->Engine, "click open --wait");
        CHECK(UI::Overlay::IsOpen(&OverlayPrimitivesApp::State));
        CHECK(OverlayPrimitivesApp::LastPresence > 0.99f);
        CHECK(OverlayPrimitivesApp::LastOpacity > 0.99f);
        CHECK(OverlayPrimitivesApp::LastScale > 0.99f);

        OverlayPrimitivesApp::ClosedReturnedFalse = false;
        DO(app->Engine, "click close --wait");
        CHECK(!UI::Overlay::IsOpen(&OverlayPrimitivesApp::State));
        CHECK(OverlayPrimitivesApp::ClosedReturnedFalse);
        Close(app);

        // A context whose Services supply a NativeWindowHandle exposes it through Host::GetNativeWindowHandle().
        static void* s_seenHandle = nullptr;
        s_seenHandle = nullptr;
        int dummyWindow = 0;
        SArena* arena = SArena_Create({ .Name = "native handle test" });
        EventQueue::Queue* events = EventQueue::Create(arena, { nullptr, [](void*) -> u64 { return 0; }, [](void*) {} });
        Host::Config config = {};
        config.AppName = S("NativeHandleTest");
        config.Initialize = [](SArena*, SArena*, const SChar*) { s_seenHandle = Host::GetNativeWindowHandle(); };
        Host::ContextDesc desc = {};
        desc.App = &config;
        desc.Events = events;
        desc.Headless = true;
        desc.Services.Window = { &dummyWindow };
        Host::Context* ctx = Host::CreateContext(desc);
        CHECK(Clipboard::GetText(arena) == nullptr);
        CHECK(s_seenHandle == &dummyWindow);
        CHECK(Host::GetNativeWindowHandle() == &dummyWindow);
        Host::DestroyContext(ctx);
        EventQueue::Destroy(events);
        SArena_Release(arena);
    }

    void ImageCacheRecovery()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = []() {};
        Session* app = OpenApp(config);
        Renderer::Target* target = Renderer::CreateTextureTarget();
        const u8 pixels[] = { 255, 255, 255, 255, 0, 0, 0, 255 };
        const SArenaTemp scratch = SArena_BeginScratch();
        u8* png = nullptr;
        u32 size = 0;
        CHECK(Image::EncodePng(scratch.Arena, { 2, 1, 8, pixels, Image::PixelFormat::BGRA8Premultiplied }, &png, &size));
        CHECK(Image::LoadFromMemory(png, size, { .Decode = { .MaxDecodedBytes = 7 } }).Error == Image::Error::DecodedDataTooLarge);
        Image::Handle encoded = Image::LoadFromMemory(png, size).Image;
        SArena_EndScratch(scratch);
        Image::Handle discarded = Image::LoadFromPixels({ 2, 1, 8, pixels, Image::PixelFormat::BGRA8Premultiplied },
            { .GenerateMipmaps = false, .DiscardPixels = true }).Image;
        CHECK(Image::IsValid(encoded) && Image::IsValid(discarded));

        auto draw = [&]()
        {
            Renderer::BeginFrame(target, { 16, 8 }, 1.0f, Color(0, 0, 0));
            Renderer::DrawImage(encoded, { 0, 0, 8, 8 });
            Renderer::DrawImage(discarded, { 8, 0, 16, 8 });
            const u32 count = Renderer::Internal::CurrentDrawList().Instances.Count;
            Renderer::EndFrame();
            return count;
        };
        CHECK(draw() == 2);
        CHECK(draw() == 2);
        Renderer::ClearImageTextures();
        CHECK(draw() == 1);
        CHECK(Image::GetInfo(encoded).Status == Image::Status::Ready);
        CHECK(Image::GetInfo(discarded).Status == Image::Status::Lost);
        Image::Release(&discarded);
        Image::Release(&encoded);
        Renderer::DestroyTarget(target);
        Close(app);
    }

    void MaterialBackdropBounds()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = []() {};
        Session* app = OpenApp(config);
        Renderer::Target* target = Renderer::CreateTextureTarget();
        Renderer::BeginFrame(target, { 32, 24 }, 1.0f, Color(255, 0, 0));
        const Rect32 region = { 11, 7, 14, 10 };
        Renderer::FillRect(region, Color(0, 255, 0));
        Renderer::FillRect({ 13, 7, 14, 10 }, Color(0, 0, 255));
        Renderer::DrawMaterial(region,
            { .TintColor = {}, .TintOpacity = 0.0f, .LuminosityOpacity = 0.0f, .NoiseStrength = 0.0f });
        Renderer::FillRect({ 15, 7, 16, 10 }, Color(255, 255, 255));
        Renderer::EndFrame();

        const SArenaTemp scratch = SArena_BeginScratch();
        const auto row = Renderer::ReadTarget(target, { 12, 8, 16, 9 }, scratch.Arena);
        CHECK(row.Width == 4 && row.Height == 1);
        const u8* bgra = row.Data;
        CHECK(bgra[0] >= 127 && bgra[0] <= 128 && bgra[1] >= 127 && bgra[1] <= 128 && bgra[2] == 0);
        CHECK(bgra[8] == 0 && bgra[9] == 0 && bgra[10] == 255);
        CHECK(bgra[12] == 255 && bgra[13] == 255 && bgra[14] == 255);
        SArena_EndScratch(scratch);
        Renderer::DestroyTarget(target);
        Close(app);
    }

    void FlatAlphaFills()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = []() {};
        Session* app = OpenApp(config);
        Renderer::Target* target = Renderer::CreateTextureTarget();
        Renderer::BeginFrame(target, { 1024, 640 }, 1.0f, Color(0, 0, 0));
        const Rect32 viewport = { 0, 0, 1024, 640 };
        Renderer::FillRect(viewport, Color(255, 0, 0));
        Renderer::PushClipRect({ 0, 0, 320, 256 });
        Renderer::FillRect(viewport, Color(0, 255, 0, 128));
        Renderer::PopClipRect();
        Renderer::FillRect({ 160, 0, 480, 256 }, Color(0, 0, 255, 128));

        const Color white(255, 255, 255, 128);
        Renderer::PushClipRect({ 0, 300, 319, 556 });
        Renderer::FillRect(viewport, white);
        Renderer::PopClipRect();

        const Rect32 lower = { 0, 300, 500, 600 };
        Renderer::PushOpacity(0.5f);
        Renderer::FillRect(lower, white);
        Renderer::PopOpacity();
        const bool snapping = Renderer::SetPixelSnapping(false);
        Renderer::FillRect(lower, white);
        Renderer::SetPixelSnapping(snapping);

        Renderer::PushClipRect({ 600, 0, 1000, 400 }, 200, 200, 200, 200);
        Renderer::FillRect({ 600, 0, 1000, 400 }, white);
        Renderer::PopClipRect();

        const auto& commands = Renderer::Internal::CurrentDrawList().Commands;
        CHECK(commands.Count == 3);
        CHECK(commands.Data[0].Blend == Renderer::QuadBlend::Opaque);
        CHECK(commands.Data[1].Blend == Renderer::QuadBlend::FlatAlpha && commands.Data[1].Count == 2);
        CHECK(commands.Data[2].Blend == Renderer::QuadBlend::Blended && commands.Data[2].Count == 4);
        Renderer::EndFrame();

        const SArenaTemp scratch = SArena_BeginScratch();
        const auto frame = Renderer::ReadTarget(target, { 0, 0, 1024, 1 }, scratch.Arena);
        CHECK(frame.Width == 1024 && frame.Height == 1);
        auto pixel = [&](u32 x)
        {
            const u8* bgra = frame.Data + x * 4;
            return Color(bgra[2], bgra[1], bgra[0], bgra[3]);
        };
        CHECK(pixel(159) == Color(127, 128, 0));
        CHECK(pixel(319) == Color(63, 64, 128));
        CHECK(pixel(320) == Color(127, 0, 128));
        CHECK(pixel(600) == Color(255, 0, 0));
        SArena_EndScratch(scratch);
        Renderer::DestroyTarget(target);
        Close(app);
    }

    void ImageDrawingAndLifetime()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = []() {};
        Session* app = OpenApp(config);
        Renderer::Target* target = Renderer::CreateTextureTarget();
        const u8 pixels[] = { 255, 255, 255, 255, 0, 0, 0, 255 };
        Image::Handle image = Image::LoadFromPixels({ 2, 1, 8, pixels, Image::PixelFormat::BGRA8Premultiplied },
            { .GenerateMipmaps = false }).Image;
        CHECK(Image::IsValid(image));
        Renderer::BeginFrame(target, { 32, 16 }, 1.0f, Color(0, 0, 0));
        Renderer::PushClipRect({ 2, 0, 8, 8 });
        Renderer::DrawImage(image, { 0, 0, 12, 8 },
            { .Source = Rect32f{ -1, 0, 1, 1 }, .Sampling = Image::Sampling::Nearest, .Tint = Color(128, 128, 128) });
        Renderer::PopClipRect();
        Renderer::DrawImage(image, { 8, 0, 24, 8 }, { .Repeat = Renderer::ImageTile{ 10, 0, 8, 8 } });
        Renderer::DrawImage(image, { 0, 8, 16, 16 });
        Renderer::DrawImage(image, { 0, 0, 8, 8 }, { .Source = Rect32f{ 2, 0, 3, 1 } });
        const auto& list = Renderer::Internal::CurrentDrawList();
        CHECK(list.Instances.Count == 3 && list.Commands.Count == 1);

        // A recorded draw owns its texture even when a new image reuses the slot.
        const Image::Handle old = image;
        Image::Release(&image);
        image = Image::LoadFromPixels({ 1, 1, 4, pixels, Image::PixelFormat::BGRA8Premultiplied }).Image;
        CHECK(image.Index == old.Index && image.Generation != old.Generation);
        const auto stale = Image::GetInfo(old);
        CHECK(stale.Status == Image::Status::Invalid && stale.Error == Image::Error::InvalidArgument);
        CHECK(stale.Width == 0 && stale.Height == 0);
        Renderer::DrawImage(image, { 24, 0, 32, 8 });
        Renderer::DrawImage(old, { 24, 8, 32, 16 });
        CHECK(list.Instances.Count == 4 && list.Commands.Count == 2);
        Renderer::EndFrame();

        const SArenaTemp scratch = SArena_BeginScratch();
        const auto frame = Renderer::ReadTarget(target, { 0, 0, 32, 16 }, scratch.Arena);
        CHECK(frame.Width == 32 && frame.Height == 16);
        auto value = [&](u32 x, u32 y) { return frame.Data[y * frame.Stride + x * 4]; };
        CHECK(value(1, 4) == 0 && value(7, 4) == 128);
        CHECK(value(9, 4) == 0 && value(11, 4) == 255 && value(15, 4) == 0 && value(19, 4) == 255);
        CHECK(value(7, 12) > 0 && value(7, 12) < 255);
        CHECK(value(28, 4) == 255 && value(28, 12) == 0);
        SArena_EndScratch(scratch);
        Image::Release(&image);
        Renderer::DestroyTarget(target);
        Close(app);
    }

    void PixelSnappingAndQuadAA()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = []()
        {
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).BackgroundColor(Color{ 0, 0, 0, 255 }));
            {
                UI::Element& unsnapped = UI::BeginContainer(S("unsnapped"),
                    UI::ElementOptions{}
                        .Position(UI::Position::Absolute)
                        .Inset(UI::Inset(0))
                        .Width(UI::SizeFill())
                        .Height(UI::SizeFill())
                        .PixelSnapping(false));
                unsnapped.VisualTransform.TranslateX = 0.5f;

                UI::MakeElement(S("aa_box"),
                    UI::ElementOptions{}
                        .Position(UI::Position::Absolute)
                        .Inset(UI::Inset(10, UI::InsetAuto, UI::InsetAuto, 10))
                        .Width(UI::SizePixels(10))
                        .Height(UI::SizePixels(10))
                        .BackgroundColor(Color{ 255, 255, 255, 255 }));

                UI::MakeElement(S("snapped_override"),
                    UI::ElementOptions{}
                        .Position(UI::Position::Absolute)
                        .Inset(UI::Inset(40, UI::InsetAuto, UI::InsetAuto, 10))
                        .Width(UI::SizePixels(10))
                        .Height(UI::SizePixels(10))
                        .BackgroundColor(Color{ 255, 255, 255, 255 })
                        .PixelSnapping(true));

                UI::EndContainer();
            }
            UI::EndContainer();
        };
        Session* app = OpenApp(config, { 200, 200 });
        DO(app->Engine, "wait --frames 1");

        auto pixelR = [](const Image::Pixels& frame, u32 x, u32 y) -> u8
        {
            return frame.Data[y * frame.Stride + x * 4 + 0];
        };

        {
            const SArenaTemp readArena = SArena_BeginScratch();
            const Image::Pixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 200, 200 }, readArena.Arena);
            CHECK(frame.Width == 200 && frame.Height == 200);

            const u8 aaLeft = pixelR(frame, 10, 15);
            const u8 aaMid = pixelR(frame, 15, 15);
            const u8 aaRight = pixelR(frame, 20, 15);
            CHECK(pixelR(frame, 9, 15) == 0);
            CHECK(aaLeft >= 110 && aaLeft <= 145);
            CHECK(aaMid == 255);
            CHECK(aaRight >= 110 && aaRight <= 145);
            CHECK(abs((i32)aaLeft - (i32)aaRight) <= 4);
            CHECK(pixelR(frame, 21, 15) == 0);

            for (u32 x = 9; x <= 22; ++x)
            {
                const u8 v = pixelR(frame, x, 45);
                CHECK(v == 0 || v == 255);
            }
            CHECK(pixelR(frame, 15, 45) == 255);
            SArena_EndScratch(readArena);
        }

        const u32 pixels[4] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
        const Image::LoadResult img = Image::LoadFromPixels({ 2, 2, 8, pixels, Image::PixelFormat::RGBA8Premultiplied });
        CHECK(img.Succeeded());

        Renderer::Target* target = Renderer::CreateTextureTarget();
        Renderer::BeginFrame(target, { 200, 200 }, 1.0f, Color{ 0, 0, 0, 255 });

        auto nearF = [](f32 a, f32 b) { return fabsf(a - b) < 0.001f; };
        const Rect32f fractional = { 10.3f, 20.4f, 30.8f, 40.9f };
        const auto& instances = Renderer::Internal::CurrentDrawList().Instances;

        Renderer::DrawImage(img.Image, fractional);
        CHECK(instances.Count == 1);
        CHECK(nearF(instances.Data[0].PosX, 10.3f) && nearF(instances.Data[0].PosY, 20.4f));
        CHECK(nearF(instances.Data[0].SizeW, 20.5f) && nearF(instances.Data[0].SizeH, 20.5f));
        CHECK((instances.Data[0].Flags & LoopUIDrawFlagExpandAA) == 0);

        Renderer::FillEllipse(25.3f, 30.4f, 10.25f, 8.75f, Color{ 255, 255, 255, 255 });
        CHECK(instances.Count == 2);
        CHECK(nearF(instances.Data[1].PosX, 15.05f) && nearF(instances.Data[1].PosY, 21.65f));
        CHECK(nearF(instances.Data[1].SizeW, 20.5f) && nearF(instances.Data[1].SizeH, 17.5f));
        CHECK((instances.Data[1].Flags & LoopUIDrawFlagExpandAA) != 0);

        Renderer::DrawEllipse(25.3f, 30.4f, 10.25f, 8.75f, Color{ 255, 255, 255, 255 }, 1.5f);
        CHECK(instances.Count == 3);
        CHECK(nearF(instances.Data[2].PosX, 15.05f) && nearF(instances.Data[2].SizeW, 20.5f));
        CHECK((instances.Data[2].Flags & LoopUIDrawFlagExpandAA) != 0);

        Renderer::PushMatrix(Matrix3x2::Translation(0.4f, 0.0f));
        Renderer::FillRect({ 10, 20, 30, 40 }, Color{ 255, 255, 255, 255 });
        CHECK(instances.Count == 4);
        CHECK(nearF(instances.Data[3].PosX, 10.0f) && nearF(instances.Data[3].SizeW, 20.0f));
        CHECK((instances.Data[3].Flags & LoopUIDrawFlagNoSDF) != 0);
        CHECK((instances.Data[3].Flags & LoopUIDrawFlagExpandAA) == 0);

        const bool prev = Renderer::SetPixelSnapping(false);
        CHECK(prev == true);
        Renderer::FillRect({ 10, 20, 30, 40 }, Color{ 255, 255, 255, 255 });
        CHECK(instances.Count == 5);
        CHECK(nearF(instances.Data[4].PosX, 10.4f) && nearF(instances.Data[4].SizeW, 20.0f));
        CHECK((instances.Data[4].Flags & LoopUIDrawFlagNoSDF) == 0);
        CHECK((instances.Data[4].Flags & LoopUIDrawFlagExpandAA) != 0);

        const u32 beforeLarge = instances.Count;
        Renderer::FillRect({ 0, 0, 300, 300 }, Color{ 255, 255, 255, 255 }, 8, 8, 8, 8);
        CHECK(instances.Count == beforeLarge + 1);
        CHECK((instances.Data[beforeLarge].Flags & LoopUIDrawFlagExpandAA) != 0);

        const u32 beforeBorder = instances.Count;
        Renderer::DrawBorder({ 10, 20, 40, 50 }, Color{}, Color{ 255, 255, 255, 255 }, 2, 1, 3, 2);
        CHECK(instances.Count == beforeBorder + 1);
        CHECK((instances.Data[beforeBorder].Flags & LoopUIShadingTypeMask) == LoopUIShadingTypeAsymmetricBorder);
        CHECK((instances.Data[beforeBorder].Flags & LoopUIDrawFlagExpandAA) != 0);
        Renderer::PopMatrix();

        const SArenaTemp pathArena = SArena_BeginScratch();
        Renderer::PathBuilder horiz(pathArena.Arena, 4);
        horiz.MoveTo(10.0f, 50.0f).LineTo(90.0f, 50.0f);
        const Renderer::PathStyle alignedStroke = Renderer::PathStyle{}.Stroke(Color(255, 255, 255, 255), 1.0f).AlignStrokeToPixelGrid();
        auto pathSpanY = [&]()
        {
            const auto& vertices = Renderer::Internal::CurrentDrawList().PathVertices;
            const u32 before = vertices.Count;
            Renderer::DrawPath(horiz.View(), alignedStroke);
            f32 minY = 1e9f, maxY = -1e9f;
            for (u32 i = before; i < vertices.Count; ++i)
            {
                const f32 y = vertices.Data[i].Y;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
            }
            return maxY - minY;
        };
        CHECK(fabsf(pathSpanY() - 2.01f) < 0.01f);
        CHECK(Renderer::SetPixelSnapping(true) == false);
        CHECK(fabsf(pathSpanY() - 1.0f) < 0.01f);

        Renderer::SetPixelSnapping(false);
        Renderer::EndFrame();

        Renderer::BeginFrame(target, { 200, 200 }, 1.0f, Color{ 0, 0, 0, 255 });
        Renderer::PushMatrix(Matrix3x2::Translation(0.4f, 0.0f));
        Renderer::FillRect({ 10, 20, 30, 40 }, Color{ 255, 255, 255, 255 });
        CHECK(instances.Count == 1);
        CHECK(nearF(instances.Data[0].PosX, 10.0f));
        Renderer::PopMatrix();

        Renderer::FillEllipse(100.0f, 100.0f, 10.0f, 10.0f, Color{ 255, 255, 255, 255 });
        Renderer::EndFrame();
        {
            const SArenaTemp readArena = SArena_BeginScratch(pathArena.Arena);
            const Image::Pixels frame = Renderer::ReadTarget(target, { 0, 0, 200, 200 }, readArena.Arena);
            const u8 poleOutTop = pixelR(frame, 100, 89);
            const u8 poleOutBot = pixelR(frame, 100, 110);
            CHECK(poleOutTop > 0 && poleOutTop < 255);
            CHECK(poleOutBot > 0 && poleOutBot < 255);
            CHECK(abs((i32)poleOutTop - (i32)poleOutBot) <= 4);
            SArena_EndScratch(readArena);
        }
        SArena_EndScratch(pathArena);

        Renderer::DestroyTarget(target);
        Image::Handle imageHandle = img.Image;
        Image::Release(&imageHandle);
        Close(app);
    }

    struct SameFrameReleaseApp
    {
        enum class Phase : u8 { Steady, ReleaseInBuild, Recreate, ReleaseInEnd };
        static inline Phase Current = Phase::Steady;
        static inline UI::TextInput::State* Input = nullptr;
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline UI::RichText::State* Rich = nullptr;
        static inline UI::TableView::State* Table = nullptr;
        static inline UI::TreeView::State* Tree = nullptr;
        static inline UI::Toast::State* Toasts = nullptr;
        static inline UI::TagInput::State* Tags = nullptr;
        static inline UI::Modal::State* Dialog = nullptr;
        static inline UI::DropdownMenu::State* Menu = nullptr;
        static inline UI::Tabs::State* Strip = nullptr;
        static inline bool MutateAfterBuild = false;

        static void CreateAll()
        {
            Input = UI::TextInput::MakeState(64);
            UI::TextInput::SetText(Input, S("hello"), 5);
            Editor = UI::TextEditor::MakeState(256);
            UI::TextEditor::SetText(Editor, S("line 1\nline 2"), 13);
            Rich = UI::RichText::MakeState();
            const UI::RichText::Span span = { .Start = 0, .Length = 6, .FontStyle = Renderer::FontStyle_Bold };
            {
                const SArenaTemp tmp = SArena_BeginScratch();
                UI::RichText::Set(Rich, SString_Literal(tmp.Arena, S("styled text")), &span, 1);
                Table = UI::TableView::MakeState();
                Tree = UI::TreeView::MakeState();
                Toasts = UI::Toast::MakeState(4);
                UI::Toast::Params tp = {};
                tp.Title = SString_Literal(tmp.Arena, S("Notice"));
                tp.DurationMs = 0;
                UI::Toast::Show(Toasts, tp);
                SArena_EndScratch(tmp);
            }
            Tags = UI::TagInput::MakeState(8, 32);
            UI::TagInput::Add(Tags, S("alpha"), 5);
            Dialog = UI::Modal::MakeState();
            UI::Modal::Open(Dialog);
            Menu = UI::DropdownMenu::MakeState();
            Strip = UI::Tabs::MakeState();
        }

        static void ReleaseAll()
        {
            if (Input) { UI::TextInput::ReleaseState(Input); Input = nullptr; }
            if (Editor) { UI::TextEditor::ReleaseState(Editor); Editor = nullptr; }
            if (Rich) { UI::RichText::ReleaseState(Rich); Rich = nullptr; }
            if (Table) { UI::TableView::ReleaseState(Table); Table = nullptr; }
            if (Tree) { UI::TreeView::ReleaseState(Tree); Tree = nullptr; }
            if (Toasts) { UI::Toast::ReleaseState(Toasts); Toasts = nullptr; }
            if (Tags) { UI::TagInput::ReleaseState(Tags); Tags = nullptr; }
            if (Dialog) { UI::Modal::ReleaseState(Dialog); Dialog = nullptr; }
            if (Menu) { UI::DropdownMenu::ReleaseState(Menu); Menu = nullptr; }
            if (Strip) { UI::Tabs::ReleaseState(Strip); Strip = nullptr; }
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Current = Phase::Steady;
            MutateAfterBuild = false;
            CreateAll();
        }

        static void Shutdown() { ReleaseAll(); }

        static void Build()
        {
            if (Current == Phase::Recreate)
            {
                CreateAll();
                Current = Phase::Steady;
            }

            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(4));
            {
                if (Input) UI::TextInput::Build(S("sf_input"), Input, UI::TextInput::Options{}.Width(UI::SizePixels(180)));
                if (Editor) UI::TextEditor::Build(S("sf_editor"), Editor, UI::TextEditor::Options{}.Width(UI::SizePixels(180)).Height(UI::SizePixels(60)));
                if (Rich) UI::RichText::Build(S("sf_rich"), Rich, UI::RichText::Options{}.Width(UI::SizePixels(180)));
                if (Tags) UI::TagInput::Build(S("sf_tags"), Tags, UI::TagInput::Options{}.Width(UI::SizePixels(180)));

                if (Table)
                {
                    static const u64 rowIDs[2] = { 1, 2 };
                    UI::TableView::Column col = {};
                    col.Header = S("Col");
                    UI::TableView::Params params = {};
                    params.ItemCount = 2;
                    params.RowIDs = rowIDs;
                    params.RowHeight = 24;
                    params.Columns = &col;
                    params.ColumnCount = 1;
                    UI::TableView::Begin(S("sf_table"), Table, params, UI::TableView::Options{}.Width(UI::SizePixels(180)).Height(UI::SizePixels(60)));
                    for (i64 row = UI::TableView::FirstVisibleRow(Table); row < UI::TableView::LastVisibleRow(Table); ++row)
                    {
                        UI::TableView::BeginRow(Table, row, rowIDs[row]);
                        UI::TableView::BeginCell(Table, 0);
                        UI::Text(S("cell"), SString_Literal(frame, S("Cell")));
                        UI::TableView::EndCell(Table);
                        UI::TableView::EndRow(Table);
                    }
                    UI::TableView::End(Table);
                }

                if (Tree)
                {
                    static UI::TreeView::Node nodes[2] = { { 1, 0, true }, { 2, 1, false } };
                    UI::TreeView::Params params = {};
                    params.Nodes = nodes;
                    params.NodeCount = 2;
                    params.NodesRevision = 1;
                    UI::TreeView::Begin(S("sf_tree"), Tree, params, UI::TreeView::Options{}.Width(UI::SizePixels(180)).Height(UI::SizePixels(60)));
                    for (i64 row = UI::TreeView::FirstVisibleRow(Tree); row < UI::TreeView::LastVisibleRow(Tree); ++row)
                    {
                        UI::TreeView::BeginRow(Tree, row);
                        UI::Text(S("node"), SString_Literal(frame, S("Node")));
                        UI::TreeView::EndRow(Tree);
                    }
                    UI::TreeView::End(Tree);
                }

                if (Strip)
                {
                    UI::Tabs::Item item = {};
                    item.Label = SString_Literal(frame, S("Tab"));
                    item.StableID = 1;
                    UI::Tabs::Begin(S("sf_tabs"), Strip, UI::Tabs::Options{}.Width(UI::SizePixels(180)).Height(UI::SizePixels(50)));
                    UI::Tabs::BuildBar(Strip, &item, 1, 0);
                    UI::Tabs::BeginContent(Strip, S("sf_tab_content"));
                    UI::Tabs::EndContent(Strip);
                    UI::Tabs::End(Strip);
                }
            }
            UI::EndContainer();

            if (Toasts) UI::Toast::Build(S("sf_toasts"), Toasts);
            if (Dialog && UI::Modal::IsOpen(Dialog))
                UI::Modal::Build(S("sf_modal"), Dialog, UI::Modal::Options{}.Title(S("Modal")).Message(S("Body")));

            if (MutateAfterBuild)
            {
                MutateAfterBuild = false;
                if (Input) UI::TextInput::SetText(Input, S("mutated_in"), 10);
                if (Editor) UI::TextEditor::SetText(Editor, S("mutated_ed"), 10);
                if (Rich) UI::RichText::Set(Rich, SString_Literal(frame, S("mutated_rt")));
            }

            if (Current == Phase::ReleaseInBuild)
            {
                Current = Phase::Steady;
                ReleaseAll();
            }
        }

        static void End()
        {
            if (Current == Phase::ReleaseInEnd)
            {
                Current = Phase::Steady;
                ReleaseAll();
            }
        }
    };

    void SameFrameReleaseAndMutation()
    {
        Session* app = OpenFor<SameFrameReleaseApp>({ 640, 600 });
        Automation::Engine* engine = app->Engine;

        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input.value == hello");
        DO(engine, "assert sf_editor.value == \"line 1\\nline 2\"");
        DO(engine, "assert sf_rich.text == \"styled text\"");
        DO(engine, "assert sf_toasts.count == 1");

        SameFrameReleaseApp::MutateAfterBuild = true;
        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input.value == hello");
        DO(engine, "assert sf_editor.value == \"line 1\\nline 2\"");
        DO(engine, "assert sf_rich.text == \"styled text\"");
        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input.value == mutated_in");
        DO(engine, "assert sf_editor.value == mutated_ed");
        DO(engine, "assert sf_rich.text == mutated_rt");

        SameFrameReleaseApp::Current = SameFrameReleaseApp::Phase::ReleaseInBuild;
        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input.value == mutated_in");
        DO(engine, "assert sf_editor.value == mutated_ed");
        DO(engine, "assert sf_rich.text == mutated_rt");
        DO(engine, "assert sf_toasts.count == 1");

        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input missing");

        SameFrameReleaseApp::Current = SameFrameReleaseApp::Phase::Recreate;
        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input.value == hello");
        SameFrameReleaseApp::Current = SameFrameReleaseApp::Phase::ReleaseInEnd;
        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input.value == hello");
        DO(engine, "assert sf_editor.value == \"line 1\\nline 2\"");
        DO(engine, "assert sf_rich.text == \"styled text\"");
        DO(engine, "wait --frames 1");
        DO(engine, "assert sf_input missing");

        Close(app);
    }

    struct TextHighlightsApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline UI::TextInput::State* Input = nullptr;
        static inline UI::TextInput::State* PasswordInput = nullptr;
        static inline UI::TextVisibleRange LastEditorRange = {};
        static inline u32 PasswordCallbackCalls = 0;
        static inline bool MutateAndRelease = false;

        static void EditorHighlights(void*, const UI::TextVisibleRange& range, UI::TextHighlightSink* sink)
        {
            LastEditorRange = range;
            sink->Add({ .Start = 0, .Length = 5, .TextColor = Color(0, 230, 0, 255) });
            sink->Add({ .Start = 4, .Length = 6, .BackgroundColor = Color(220, 210, 0, 255) });
            sink->Add({
                .Start = 6,
                .Length = 4,
                .TextColor = Color(0, 110, 255, 255),
                .Decorations = Renderer::TextDecoration_Underline,
                .DecorationColor = Color(255, 30, 30, 255),
            });
            sink->AddLineBackground(1, Color(140, 20, 160, 255));
        }

        static void InputHighlights(void*, const UI::TextVisibleRange&, UI::TextHighlightSink* sink)
        {
            sink->Add({
                .Start = 0,
                .Length = 5,
                .TextColor = Color(0, 230, 0, 255),
                .BackgroundColor = Color(0, 180, 200, 255),
            });
        }

        static void PasswordHighlights(void*, const UI::TextVisibleRange&, UI::TextHighlightSink*)
        {
            PasswordCallbackCalls++;
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            LastEditorRange = {};
            PasswordCallbackCalls = 0;
            MutateAndRelease = false;
            Editor = UI::TextEditor::MakeState();
            const SChar* initial = S("alpha beta\nsecond line");
            UI::TextEditor::SetText(Editor, initial, SStr_Length(initial));
            Input = UI::TextInput::MakeState();
            UI::TextInput::SetText(Input, S("hello world"), 11);
            PasswordInput = UI::TextInput::MakeState();
            UI::TextInput::SetText(PasswordInput, S("secret"), 6);
        }

        static void Shutdown()
        {
            if (Editor) { UI::TextEditor::ReleaseState(Editor); Editor = nullptr; }
            if (Input) { UI::TextInput::ReleaseState(Input); Input = nullptr; }
            if (PasswordInput) { UI::TextInput::ReleaseState(PasswordInput); PasswordInput = nullptr; }
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(8)).Gap(8));
            if (Editor)
            {
                UI::TextEditor::Build(S("hl_editor"), Editor,
                    UI::TextEditor::Options{}
                        .LineNumbers()
                        .Width(UI::SizePixels(360))
                        .Height(UI::SizePixels(90))
                        .Highlights(EditorHighlights));
            }
            if (Input)
            {
                UI::TextInput::Build(S("hl_input"), Input,
                    UI::TextInput::Options{}.Width(UI::SizePixels(360)).Highlights(InputHighlights));
            }
            if (PasswordInput)
            {
                UI::TextInput::Build(S("hl_password"), PasswordInput,
                    UI::TextInput::Options{}.Width(UI::SizePixels(360)).Password().Highlights(PasswordHighlights));
            }
            const UI::RichText::Span richSpans[] = {
                { .Start = 0, .Length = 10, .TextColor = Color(0, 220, 220, 255) },
                {
                    .Start = 2,
                    .Length = 6,
                    .DecorationColor = Color(255, 130, 0, 255),
                    .Decorations = Renderer::TextDecoration_Underline,
                },
            };
            UI::RichText::Build(S("hl_rich"), SString_Literal(frame, S("underlined")), richSpans, 2,
                UI::RichText::Options{}.Width(UI::SizePixels(360)));
            UI::EndContainer();

            if (MutateAndRelease && Editor)
            {
                MutateAndRelease = false;
                UI::TextEditor::SetText(Editor, S("replaced"), 8);
                UI::TextEditor::ReleaseState(Editor);
                Editor = nullptr;
            }
        }
    };

    void TextHighlightsAndSharedFlattening()
    {
        Session* app = OpenFor<TextHighlightsApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;

        DO(engine, "wait --frames 2");
        CHECK(TextHighlightsApp::LastEditorRange.TextLength == 22);
        CHECK(TextHighlightsApp::LastEditorRange.Start == 0);
        CHECK(TextHighlightsApp::LastEditorRange.Length == 22);
        CHECK(TextHighlightsApp::LastEditorRange.FirstLine == 0);
        CHECK(TextHighlightsApp::LastEditorRange.LastLine == 2);
        CHECK(TextHighlightsApp::LastEditorRange.Revision == UI::TextEditor::Revision(TextHighlightsApp::Editor));
        CHECK(TextHighlightsApp::PasswordCallbackCalls == 0);

        {
            const SArenaTemp readArena = SArena_BeginScratch();
            const Image::Pixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 400, 300 }, readArena.Arena);
            u32 editorGreen = 0;
            u32 editorBlue = 0;
            u32 editorYellowBg = 0;
            u32 editorRedUnderline = 0;
            u32 editorMagentaLine = 0;
            u32 editorMagentaLeftEdge = 0;
            u32 editorMagentaRightEdge = 0;
            u32 inputCyanBg = 0;
            u32 richOrangeUnderline = 0;
            u32 richCyanText = 0;

            for (u32 y = 0; y < frame.Height; y++)
            {
                const u8* row = frame.Data + y * frame.Stride;
                for (u32 x = 0; x < frame.Width; x++)
                {
                    const u8 b = row[x * 4 + 0];
                    const u8 g = row[x * 4 + 1];
                    const u8 r = row[x * 4 + 2];
                    if (y < 105)
                    {
                        if (g > 160 && r < 80 && b < 80) editorGreen++;
                        if (b > 170 && r < 90 && g < 160) editorBlue++;
                        if (r > 180 && g > 170 && b < 60) editorYellowBg++;
                        if (r > 180 && g < 80 && b < 80) editorRedUnderline++;
                        if (r > 110 && g < 50 && b > 130)
                        {
                            if (x > 250) editorMagentaLine++;
                            if (x >= 10 && x <= 15) editorMagentaLeftEdge++;
                            if (x >= 361 && x <= 366) editorMagentaRightEdge++;
                        }
                    }
                    else if (y < 165)
                    {
                        if (r < 60 && g > 140 && b > 160) inputCyanBg++;
                    }
                    else
                    {
                        if (r > 200 && g > 90 && g < 170 && b < 60) richOrangeUnderline++;
                        if (r < 60 && g > 160 && b > 160) richCyanText++;
                    }
                }
            }
            CHECK(editorGreen > 10);
            CHECK(editorBlue > 10);
            CHECK(editorYellowBg > 50);
            CHECK(editorRedUnderline > 8);
            CHECK(editorMagentaLine > 100);
            CHECK(editorMagentaLeftEdge > 10);
            CHECK(editorMagentaRightEdge > 10);
            CHECK(inputCyanBg > 40);
            CHECK(richOrangeUnderline > 8);
            CHECK(richCyanText > 10);
            SArena_EndScratch(readArena);
        }

        const u64 revBefore = UI::TextEditor::Revision(TextHighlightsApp::Editor);
        DO(engine, "click hl_editor --wait");
        DO(engine, "type hl_editor X --wait");
        const u64 revAfterType = UI::TextEditor::Revision(TextHighlightsApp::Editor);
        CHECK(revAfterType > revBefore);
        CHECK(TextHighlightsApp::LastEditorRange.Revision == revAfterType);

        DO(engine, "key --action edit.undo --wait");
        const u64 revAfterUndo = UI::TextEditor::Revision(TextHighlightsApp::Editor);
        CHECK(revAfterUndo > revAfterType);

        const u64 inputRevBefore = UI::TextInput::Revision(TextHighlightsApp::Input);
        DO(engine, "type hl_input ! --wait");
        CHECK(UI::TextInput::Revision(TextHighlightsApp::Input) > inputRevBefore);
        CHECK(TextHighlightsApp::PasswordCallbackCalls == 0);

        TextHighlightsApp::MutateAndRelease = true;
        DO(engine, "wait --frames 2");
        DO(engine, "assert hl_editor missing");

        Close(app);
    }

    void LineRectsTileWithoutOverlap()
    {
        const f32 heights[] = { 16.0f, 16.3f, 17.5f, 18.75f };
        for (f32 lh : heights)
        {
            for (u32 firstLine : { 0u, 5u })
            {
                UI::TextCore::Block block = {};
                block.Content = { 0, 10, 400, 600 };
                block.Top = 10;
                block.LineHeight = lh;
                block.FirstLine = firstLine;
                Rect32 prev = UI::TextCore::LineRect(block, 0);
                CHECK(prev.Bottom > prev.Top);
                for (u32 i = 1; i < 30; i++)
                {
                    Rect32 cur = UI::TextCore::LineRect(block, i);
                    CHECK(cur.Top == prev.Bottom);
                    CHECK(cur.Bottom > cur.Top);
                    prev = cur;
                }
            }
        }
    }

    struct ReplaceRangeApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline f32 LineHeightMult = 0.0f;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            LineHeightMult = 0.0f;
            Editor = UI::TextEditor::MakeState(1024);
            UI::TextEditor::SetText(Editor, S("alpha\nbeta\ngamma"), 16);
        }

        static void Shutdown() { UI::TextEditor::ReleaseState(Editor); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column());
            {
                if (UI::Button::Build(S("replace_btn"), SString_Literal(frame, S("Replace"))).Activated())
                {
                    UI::TextEditor::ReplaceRange(Editor, 6, 10, S("// beta"), 7);
                    UI::TextEditor::SelectRange(Editor, 6, 13, true);
                }
                UI::TextEditor::Build(S("ed"), Editor,
                    UI::TextEditor::Options{}.FontSize(14).LineHeight(LineHeightMult).Width(UI::SizeFill()).Height(UI::SizePixels(200)));
                if (UI::Button::Build(S("shrink_after_btn"), SString_Literal(frame, S("Shrink"))).Activated())
                {
                    UI::TextEditor::ReplaceRange(Editor, 0, 19, S("ok"), 2);
                    CHECK(!UI::TextEditor::CaretRect(Editor, 0));
                }
            }
            UI::EndContainer();
        }
    };

    void TextEditorEditDeltas()
    {
        using namespace UI::TextEditor;
        Session* app = OpenFor<ReplaceRangeApp>();
        State* editor = ReplaceRangeApp::Editor;
        const u64 base = Revision(editor);
        EditDelta edits[64] = {};
        CHECK(EditsSince(editor, base, nullptr, 0).Or(UINT32_MAX) == 0);
        CHECK(!EditsSince(editor, base + 1, edits, 64));
        CHECK(!ReplaceRange(editor, 6, 6, nullptr, 0));
        CHECK(ReplaceRange(editor, 6, 11, S("a\nb\nc"), 5));
        CHECK(ReplaceRange(editor, 10, 10, S("!"), 1));
        CHECK(ReplaceRange(editor, 0, 1, S("A"), 1));
        CHECK(!EditsSince(editor, base, nullptr, 3));
        CHECK(!EditsSince(editor, base, edits, 2));
        CHECK(EditsSince(editor, base, edits, 64).Or(UINT32_MAX) == 3);
        CHECK(edits[0].Revision == base + 1 && edits[0].StartOffset == 6 && edits[0].StartLine == 1);
        CHECK(edits[0].OldLength == 5 && edits[0].NewLength == 5);
        CHECK(edits[0].OldLineCount == 1 && edits[0].NewLineCount == 2);
        CHECK(edits[1].StartLine == 3 && edits[2].StartLine == 0);
        CHECK(EditsSince(editor, base + 1, edits, 2).Or(UINT32_MAX) == 2 && edits[0].StartOffset == 10);

        const u64 beforeBulk = Revision(editor);
        CHECK(ReplaceAll(editor, S("!"), 1, S("?"), 1) == 1);
        CHECK(!EditsSince(editor, beforeBulk, edits, 64));
        const u64 beforeReset = Revision(editor);
        SetText(editor, S("new"), 3);
        CHECK(!EditsSince(editor, beforeReset, edits, 64));
        const u64 beforeClear = Revision(editor);
        Clear(editor);
        CHECK(!EditsSince(editor, beforeClear, edits, 64));
        const u64 empty = Revision(editor);
        for (u32 i = 0; i < 65; i++) CHECK(ReplaceRange(editor, i, i, S("\n"), 1));
        CHECK(!EditsSince(editor, empty, edits, 64));
        CHECK(EditsSince(editor, empty + 1, edits, 64).Or(UINT32_MAX) == 64);
        CHECK(edits[0].Revision == empty + 2 && edits[0].StartLine == 1);
        CHECK(edits[63].Revision == Revision(editor) && edits[63].StartLine == 64);

        SetText(editor, S("a\n\U0001F600\nb"), 6);
        const u64 beforeTyping = Revision(editor);
        SelectRange(editor, 2, 5);
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "type X");
        DO(app->Engine, "type Y");
        DO(app->Engine, "type Z");
        DO(app->Engine, "key --action edit.undo");
        DO(app->Engine, "key --action edit.redo");
        CHECK(EditsSince(editor, beforeTyping, edits, 5).Or(UINT32_MAX) == 5);
        CHECK(edits[0].StartOffset == 2 && edits[0].OldLength == 3 && edits[0].OldLineCount == 1);
        CHECK(edits[1].StartOffset == 3 && edits[1].StartLine == 1 && edits[1].NewLength == 1);
        CHECK(edits[2].StartOffset == 4 && edits[2].NewLength == 1);
        CHECK(edits[3].StartOffset == 3 && edits[3].OldLength == 2 && edits[3].NewLength == 0);
        CHECK(edits[4].StartOffset == 3 && edits[4].OldLength == 0 && edits[4].NewLength == 2);
        CHECK(edits[4].Revision == Revision(editor));
        Close(app);
    }

    void TextEditorReplaceRangeIsUndoable()
    {
        Session* app = OpenFor<ReplaceRangeApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        const f32 naturalLineHeight = UI::TextEditor::Viewport(ReplaceRangeApp::Editor).LineHeight;
        ReplaceRangeApp::LineHeightMult = 1.6f;
        DO(engine, "wait --frames 2");
        const f32 expandedLineHeight = UI::TextEditor::Viewport(ReplaceRangeApp::Editor).LineHeight;
        CHECK(expandedLineHeight > naturalLineHeight);
        CHECK(expandedLineHeight >= 22.0f);
        DO(engine, "click replace_btn --wait");
        CHECK(SStr_Compare(SString_Cstr(UI::TextEditor::Text(ReplaceRangeApp::Editor)), S("alpha\n// beta\ngamma")) == 0);
        DO(engine, "key --action edit.undo --wait");
        CHECK(SStr_Compare(SString_Cstr(UI::TextEditor::Text(ReplaceRangeApp::Editor)), S("alpha\nbeta\ngamma")) == 0);
        DO(engine, "key --action edit.redo --wait");
        CHECK(SStr_Compare(SString_Cstr(UI::TextEditor::Text(ReplaceRangeApp::Editor)), S("alpha\n// beta\ngamma")) == 0);
        // Mutating after TextEditor::Build in the same frame must keep the painted frame valid and stay undoable.
        DO(engine, "click shrink_after_btn --wait");
        CHECK(SStr_Compare(SString_Cstr(UI::TextEditor::Text(ReplaceRangeApp::Editor)), S("ok")) == 0);
        DO(engine, "click ed --wait");
        DO(engine, "key --action edit.undo --wait");
        CHECK(SStr_Compare(SString_Cstr(UI::TextEditor::Text(ReplaceRangeApp::Editor)), S("alpha\n// beta\ngamma")) == 0);
        Close(app);
    }

    void LiveFramePreview()
    {
        static constexpr Size32 size = { 101, 67 };
        static constexpr f32 centerX = 120.25f, centerY = 89.5f;
        static u32 pixels[size.Height][size.Width];
        static Image::Handle bitmap;
        static f32 zoom;
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = [](SArena*, SArena*, const SChar*)
        {
            zoom = 1.0f;
            for (u32 y = 0; y < size.Height; ++y)
                for (u32 x = 0; x < size.Width; ++x)
                    pixels[y][x] = ((x + y) % 2 ? 0xffff0000u : 0xff000000u) | (y << 8) | x;
            bitmap = Image::LoadFromPixels({ size.Width, size.Height, sizeof(pixels[0]), pixels },
                { .GenerateMipmaps = false }).Image;
            CHECK(Image::IsValid(bitmap));
        };
        config.Build = []
        {
            using Harness::Cli::ViewApp::Preview;
            const Preview preview(size, zoom ? zoom : Preview::FitZoom(size, { 160, 120 }));
            UI::BeginContainer(S("canvas"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            preview.Build(bitmap, Color(0x808080), { 0, 0 }, centerX, centerY);
            UI::EndContainer();
        };
        config.Shutdown = [] { Image::Release(&bitmap); };
        Session* app = OpenApp(config, { 240, 180 });
        UI::Settings::SetRoundedCornersEnabled(false);
        auto checkPixels = [&](f32 dpi, u32 multiple = 1)
        {
            DO(app->Engine, "wait --frames 1");
            const i32 w = (i32)(size.Width * multiple), h = (i32)(size.Height * multiple);
            const i32 x = (i32)roundf(centerX * dpi - (f32)w * 0.5f);
            const i32 y = (i32)roundf(centerY * dpi - (f32)h * 0.5f);
            const SArenaTemp arena = SArena_BeginScratch();
            const auto frame = Host::Offscreen::ReadFrame(app->Host, { x, y, x + w, y + h }, arena.Arena);
            if (CHECK(frame.Data && frame.Width == (u32)w && frame.Height == (u32)h))
            {
                u32 mismatches = 0;
                for (u32 row = 0; row < frame.Height; ++row)
                    for (u32 col = 0; col < frame.Width; ++col)
                        if (memcmp(frame.Data + row * frame.Stride + col * 4, &pixels[row / multiple][col / multiple], 4))
                            ++mismatches;
                CHECK(mismatches == 0);
            }
            SArena_EndScratch(arena);
        };
        checkPixels(1.0f);
        DO(app->Engine, "prefer scale 1.25");
        checkPixels(1.25f);
        DO(app->Engine, "prefer scale 1.5");
        checkPixels(1.5f);
        DO(app->Engine, "prefer scale 2");
        checkPixels(2.0f);

        zoom = 2.0f;
        checkPixels(2.0f, 2);

        zoom = 0.0f;
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert live_frame.sampling == linear");
        DO(app->Engine, "assert live_frame.geometry.border.width == 160");
        DO(app->Engine, "prefer scale 1.25");
        DO(app->Engine, "assert live_frame.geometry.border.width == 160");
        DO(app->Engine, "assert live_frame.sampling == linear");
        Close(app);
    }

    void LiveFrameTransport()
    {
        Session* app = Open<0>();
        DO(app->Engine, "resize 320x240");
        DO(app->Engine, "wait --frames 2");

        LoopTest::TempDir dir(S("live_frame"));
        CHECK(dir.Ready);
        SChar prefix[FileSystem::MaxPathLength];
        dir.Join(S("sess"), prefix, FileSystem::MaxPathLength);

        Harness::LiveFrame::Publisher pub = {};
        CHECK(pub.Open(prefix));

        const u64 nowUs = Time::GetTickCountUs();

        CHECK(!pub.ViewerActive(nowUs));
        CHECK(!pub.Publish(app->Host, true));

        Harness::LiveFrame::Subscriber sub = {};
        CHECK(sub.Open(prefix));
        CHECK(sub.LatestSeq() == 0);
        CHECK(pub.ViewerActive(Time::GetTickCountUs()));
        DO(app->Engine, "perf --reset");
        CHECK(pub.Publish(app->Host, true));
        DO(app->Engine, "perf frames == 0");

        SArena* subArena = SArena_Create({ .Name = "live_frame_sub", .Reserve = 16ull << 20 });
        SArena* refArena = SArena_Create({ .Name = "live_frame_ref", .Reserve = 16ull << 20 });
        Harness::LiveFrame::Frame got = {};
        CHECK(sub.Read(&got, subArena));
        CHECK(got.Width == 320 && got.Height == 240);
        const auto currentFrame = [&]() { return Host::Offscreen::GetLastOutput(app->Host).Frame; };
        CHECK(got.FrameNumber == currentFrame() && got.Pid == Harness::Platform::CurrentProcessID() && got.Dark);
        const Image::Pixels ref = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, refArena);
        CHECK(ref.Width == got.Width && ref.Height == got.Height && ref.Stride == got.Stride);
        CHECK(memcmp(ref.Data, got.Pixels, (size_t)ref.Stride * ref.Height) == 0);

        CHECK(!sub.Read(&got, subArena));
        DO(app->Engine, "wait --frames 1");
        CHECK(pub.Publish(app->Host, true));
        SArena_Reset(subArena);
        CHECK(sub.Read(&got, subArena));
        CHECK(got.FrameNumber == currentFrame());

        DO(app->Engine, "resize 1600x1000");
        DO(app->Engine, "wait --frames 1");
        CHECK(pub.Publish(app->Host, true));
        SArena_Reset(subArena);
        CHECK(sub.Read(&got, subArena));
        CHECK(got.Width == 1600 && got.Height == 1000 && got.FrameNumber == currentFrame());

        pub.Close();
        Harness::LiveFrame::Publisher pub2 = {};
        CHECK(pub2.Open(prefix));
        sub.TouchHeartbeat(Time::GetTickCountUs());
        DO(app->Engine, "wait --frames 1");
        CHECK(pub2.Publish(app->Host, true));
        SArena_Reset(subArena);
        CHECK(sub.Read(&got, subArena));
        CHECK(got.FrameNumber == currentFrame() && got.Width == 1600 && got.Height == 1000);

        pub2.Close();
        sub.Close();
        SArena_Release(subArena);
        SArena_Release(refArena);
        Close(app);
    }

    struct StrongIDsApp
    {
        static inline bool EmitEphemeral = true;
        static inline UI::ElementID SavedID = {};
        static inline bool LiveTextMatches = false;
        static inline bool InvalidTextNull = false;
        static inline bool PrunedTextNull = false;
        static inline bool FloatingRootsValid = false;

        static void Build()
        {
            static_assert(sizeof(UI::ElementID) == 8);
            static_assert(sizeof(UI::ElementState) == 32);
            static_assert(!std::is_convertible_v<u64, UI::ElementID>);
            static_assert(!std::is_convertible_v<int, UI::ElementID>);
            static_assert(!std::is_convertible_v<UI::ElementID, u64>);
            static_assert(sizeof(UI::Toast::Handle) == 4);
            static_assert(!std::is_convertible_v<u32, UI::Toast::Handle>);
            static_assert(!std::is_convertible_v<UI::Toast::Handle, u32>);
            static_assert(sizeof(Http::RequestId) == 4);
            static_assert(!std::is_convertible_v<u32, Http::RequestId>);
            static_assert(!std::is_convertible_v<Http::RequestId, u32>);
            static_assert(!std::is_same_v<UI::Toast::Handle, Http::RequestId>);
            static_assert(!std::is_convertible_v<UI::Toast::Handle, Http::RequestId>);

            InvalidTextNull = UI::GetElement({}) == nullptr && UI::GetElementIDText({}) == nullptr;

            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            if (EmitEphemeral)
            {
                UI::Element& e = UI::MakeElement(S("ephemeral"));
                SavedID = e.ID;
                const SChar* text = UI::GetElementIDText(SavedID);
                LiveTextMatches = SavedID.IsValid() && text && SStr_Compare(text, S("ephemeral")) == 0;
            }
            else if (SavedID.IsValid())
            {
                PrunedTextNull = UI::GetElementIDText(SavedID) == nullptr;
            }

            UI::BeginFloatingLayer(UI::Layer::Popup);
            UI::Element& outer = UI::BeginContainer(S("outer_float"));
            UI::BeginFloatingLayer(UI::Layer::Modal);
            UI::Element& inner = UI::MakeElement(S("inner_float"));
            UI::EndFloatingLayer();
            UI::Element& outerChild = UI::MakeElement(S("outer_child"));
            UI::EndContainer();
            UI::EndFloatingLayer();

            FloatingRootsValid = outer.State.FloatingRootID == outer.ID
                && inner.State.FloatingRootID == inner.ID
                && inner.State.FloatingRootID != outer.ID
                && outerChild.State.FloatingRootID == outer.ID;

            UI::EndContainer();
        }
    };

    void StrongIDsAndElementIDText()
    {
        CHECK(UI::GetElement({}) == nullptr);
        CHECK(UI::GetElementIDText({}) == nullptr);

        StrongIDsApp::EmitEphemeral = true;
        StrongIDsApp::SavedID = {};
        StrongIDsApp::LiveTextMatches = false;
        StrongIDsApp::InvalidTextNull = false;
        StrongIDsApp::PrunedTextNull = false;
        StrongIDsApp::FloatingRootsValid = false;

        Session* app = OpenFor<StrongIDsApp>({ 320, 200 });
        DO(app->Engine, "wait --frames 1");
        CHECK(StrongIDsApp::InvalidTextNull);
        CHECK(StrongIDsApp::LiveTextMatches);
        CHECK(StrongIDsApp::FloatingRootsValid);

        StrongIDsApp::EmitEphemeral = false;
        DO(app->Engine, "wait --frames 3");
        CHECK(StrongIDsApp::PrunedTextNull);

        Close(app);
    }

    struct PinnedTabsAlignmentApp
    {
        static inline UI::Tabs::State* Attached = nullptr;
        static inline UI::Tabs::State* Detached = nullptr;
        static inline UI::Tabs::State* Tight = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Attached = UI::Tabs::MakeState();
            Detached = UI::Tabs::MakeState();
            Tight = UI::Tabs::MakeState();
        }

        static void Shutdown()
        {
            UI::Tabs::ReleaseState(Attached);
            UI::Tabs::ReleaseState(Detached);
            UI::Tabs::ReleaseState(Tight);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(UI::Sp(8)));
            {
                UI::Tabs::Item item = {};
                item.StableID = 1;
                item.Label = SString_Literal(frame, S("Tab"));

                UI::Tabs::Options attachedOpts = UI::Tabs::Options{}.Small().Width(UI::SizeFill()).Height(UI::SizePixels(90));
                attachedOpts.Bar.Height = 48;
                UI::Tabs::Begin(S("attached"), Attached, attachedOpts);
                UI::Tabs::BuildBar(Attached, &item, 1, 0);
                UI::Tabs::BeginContent(Attached, S("attached_content"));
                UI::Tabs::EndContent(Attached);
                UI::Tabs::End(Attached);

                UI::Tabs::Options detachedOpts = UI::Tabs::Options{}.Small().ShowCoverStrip(false).Width(UI::SizeFill()).Height(UI::SizePixels(90));
                detachedOpts.Bar.Height = 48;
                UI::Tabs::Begin(S("detached"), Detached, detachedOpts);
                UI::Tabs::BuildBar(Detached, &item, 1, 0);
                UI::Tabs::BeginContent(Detached, S("detached_content"));
                UI::Tabs::EndContent(Detached);
                UI::Tabs::End(Detached);

                UI::Tabs::Options tightOpts = UI::Tabs::Options{}.Small().ShowCoverStrip(false).Width(UI::SizeFill()).Height(UI::SizePixels(60));
                tightOpts.Bar.Height = 24;
                UI::Tabs::Begin(S("tight"), Tight, tightOpts);
                UI::Tabs::BuildBar(Tight, &item, 1, 0);
                UI::Tabs::BeginContent(Tight, S("tight_content"));
                UI::Tabs::EndContent(Tight);
                UI::Tabs::End(Tight);
            }
            UI::EndContainer();
        }
    };

    void PinnedTabsBarAlignment()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = PinnedTabsAlignmentApp::Initialize;
        config.Build = PinnedTabsAlignmentApp::Build;
        config.Shutdown = PinnedTabsAlignmentApp::Shutdown;
        Session* app = OpenApp(config, { 640, 480 });
        DO(app->Engine, "wait --frames 2");

        auto Border = [&](const SChar* line, const SChar* field) { return QueryNumber(app->Engine, line, { S("geometry"), S("border"), field }); };

        const u64 attBarTop = Border(S("query --id __tabs_bar --in attached --fields geometry.border"), S("y"));
        const u64 attBarH = Border(S("query --id __tabs_bar --in attached --fields geometry.border"), S("height"));
        const u64 attBarBottom = attBarTop + attBarH;
        const u64 attTabTop = Border(S("query --id __tabs_item:1 --in attached --fields geometry.border"), S("y"));
        const u64 attTabH = Border(S("query --id __tabs_item:1 --in attached --fields geometry.border"), S("height"));
        const u64 attTabBottom = attTabTop + attTabH;
        CHECK(attBarH == 48);
        CHECK(attTabH > 0 && attTabH < attBarH);
        CHECK(attTabBottom == attBarBottom);
        CHECK(attTabTop > attBarTop);

        const u64 detBarTop = Border(S("query --id __tabs_bar --in detached --fields geometry.border"), S("y"));
        const u64 detBarH = Border(S("query --id __tabs_bar --in detached --fields geometry.border"), S("height"));
        const u64 detBarBottom = detBarTop + detBarH;
        const u64 detTabTop = Border(S("query --id __tabs_item:1 --in detached --fields geometry.border"), S("y"));
        const u64 detTabH = Border(S("query --id __tabs_item:1 --in detached --fields geometry.border"), S("height"));
        const u64 detTabBottom = detTabTop + detTabH;
        const i64 detTopGap = (i64)detTabTop - (i64)detBarTop;
        const i64 detBottomGap = (i64)detBarBottom - (i64)detTabBottom;
        CHECK(detBarH == 48);
        CHECK(detTabH > 0 && detTabH < detBarH);
        CHECK(detTopGap > 0 && detBottomGap > 0);
        CHECK(detTopGap - detBottomGap >= -1 && detTopGap - detBottomGap <= 1);

        const u64 tightBarTop = Border(S("query --id __tabs_bar --in tight --fields geometry.border"), S("y"));
        const u64 tightBarH = Border(S("query --id __tabs_bar --in tight --fields geometry.border"), S("height"));
        const u64 tightBarBottom = tightBarTop + tightBarH;
        const u64 tightTabTop = Border(S("query --id __tabs_item:1 --in tight --fields geometry.border"), S("y"));
        const u64 tightTabH = Border(S("query --id __tabs_item:1 --in tight --fields geometry.border"), S("height"));
        const u64 tightTabBottom = tightTabTop + tightTabH;
        CHECK(tightBarH == 24);
        CHECK(tightTabH > 0 && tightTabTop >= tightBarTop && tightTabBottom <= tightBarBottom);

        Close(app);
    }

    struct IconButtonSquareApp
    {
        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Start).Gap(UI::Sp(8)));
            {
                UI::Button::BuildIcon(S("default_btn"), UI::IconId::Add, UI::Button::Options{}.Ghost());
                UI::Button::BuildIcon(S("uniform_pad"), UI::IconId::Search, UI::Button::Options{}.Ghost().Padding(UI::Padding(UI::Sp(4))));
                UI::Button::BuildIcon(S("zero_pad"), UI::IconId::ArrowLeft, UI::Button::Options{}.Ghost().Padding(UI::Padding(0)));
                UI::Button::BuildIcon(S("asym_pad"), UI::IconId::Add, UI::Button::Options{}.Ghost().Padding(UI::Padding(UI::Sp(2), UI::Sp(16))));
                UI::Button::BuildIcon(S("explicit_w"), UI::IconId::Add, UI::Button::Options{}.Ghost().Padding(UI::Padding(UI::Sp(4))).Width(UI::SizePixels(60)));
            }
            UI::EndContainer();
        }
    };

    void IconButtonUniformPaddingStaysSquare()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = IconButtonSquareApp::Build;
        Session* app = OpenApp(config, { 400, 200 });
        DO(app->Engine, "wait --frames 2");

        auto Border = [&](const SChar* line, const SChar* field) { return QueryNumber(app->Engine, line, { S("geometry"), S("border"), field }); };

        CHECK(Border(S("query default_btn --fields geometry.border"), S("width")) == Border(S("query default_btn --fields geometry.border"), S("height")));
        CHECK(Border(S("query uniform_pad --fields geometry.border"), S("width")) == Border(S("query uniform_pad --fields geometry.border"), S("height")));
        CHECK(Border(S("query zero_pad --fields geometry.border"), S("width")) == Border(S("query zero_pad --fields geometry.border"), S("height")));
        CHECK(Border(S("query asym_pad --fields geometry.border"), S("width")) > Border(S("query asym_pad --fields geometry.border"), S("height")));
        CHECK(Border(S("query explicit_w --fields geometry.border"), S("width")) == 60);
        CHECK(Border(S("query explicit_w --fields geometry.border"), S("width")) > Border(S("query explicit_w --fields geometry.border"), S("height")));

        Close(app);
    }

    struct IconCenteringApp
    {
        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Padding(UI::Padding(16)).Gap(16));
            {
                UI::Icon(S("close_icon"), UI::IconId::Close, UI::IconOptions{}.Width(UI::SizePixels(64)).Height(UI::SizePixels(64)).FontSize(48));
                UI::Icon(S("info_icon"), UI::IconId::Info, UI::IconOptions{}.Width(UI::SizePixels(64)).Height(UI::SizePixels(64)).FontSize(48));
                UI::Icon(S("remove_icon"), UI::IconId::Remove, UI::IconOptions{}.Width(UI::SizePixels(64)).Height(UI::SizePixels(64)).FontSize(48));
            }
            UI::EndContainer();
        }
    };

    void IconInkCentersVertically()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = IconCenteringApp::Build;
        Session* app = OpenApp(config, { 320, 120 });
        DO(app->Engine, "wait --frames 2");

        const SChar* ids[] = { S("close_icon"), S("info_icon"), S("remove_icon") };
        for (const SChar* id : ids)
        {
            SChar q[64], inkCmd[64];
            SStr_Format(q, S("query %s --fields geometry.border"), id);
            SStr_Format(inkCmd, S("ink %s"), id);
            const i64 boxX = (i64)QueryNumber(app->Engine, q, { S("geometry"), S("border"), S("x") });
            const i64 boxY = (i64)QueryNumber(app->Engine, q, { S("geometry"), S("border"), S("y") });
            const i64 boxW = (i64)QueryNumber(app->Engine, q, { S("geometry"), S("border"), S("width") });
            const i64 boxH = (i64)QueryNumber(app->Engine, q, { S("geometry"), S("border"), S("height") });

            const Json::Value* bounds = Json::Get(Automation::Result(Automation::Run(app->Engine, inkCmd)), S("bounds"));
            CHECK(Json::IsObject(bounds));
            const i64 inkX = (i64)Json::AsUInt(Json::Get(bounds, S("x")), 0);
            const i64 inkY = (i64)Json::AsUInt(Json::Get(bounds, S("y")), 0);
            const i64 inkW = (i64)Json::AsUInt(Json::Get(bounds, S("width")), 0);
            const i64 inkH = (i64)Json::AsUInt(Json::Get(bounds, S("height")), 0);
            CHECK(inkW > 0 && inkH > 0);

            const i64 leftMargin = inkX - boxX;
            const i64 rightMargin = (boxX + boxW) - (inkX + inkW);
            const i64 topMargin = inkY - boxY;
            const i64 bottomMargin = (boxY + boxH) - (inkY + inkH);
            CHECK(leftMargin - rightMargin >= -1 && leftMargin - rightMargin <= 1);
            CHECK(topMargin - bottomMargin >= -1 && topMargin - bottomMargin <= 1);
        }

        Close(app);
    }

    struct TextCenteringApp
    {
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Padding(UI::Padding(16)).Gap(16));
            {
                UI::Text(S("sans_cap"), SString_Literal(frame, S("H")),
                    UI::TextOptions{}
                        .Width(UI::SizePixels(80))
                        .Height(UI::SizePixels(80))
                        .FontSize(48)
                        .TextAlign(Renderer::TextAlign::Center));
                UI::Text(S("mono_cap"), SString_Literal(frame, S("H")),
                    UI::TextOptions{}
                        .Width(UI::SizePixels(80))
                        .Height(UI::SizePixels(80))
                        .FontFamily(UI::Theme::MonoFontFamily())
                        .FontSize(48)
                        .TextAlign(Renderer::TextAlign::Center));
            }
            UI::EndContainer();
        }
    };

    void TextCapHeightCentersVertically()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = TextCenteringApp::Build;
        Session* app = OpenApp(config, { 240, 120 });
        DO(app->Engine, "wait --frames 2");

        const SChar* ids[] = { S("sans_cap"), S("mono_cap") };
        for (const SChar* id : ids)
        {
            SChar q[64], inkCmd[64];
            SStr_Format(q, S("query %s --fields geometry.border"), id);
            SStr_Format(inkCmd, S("ink %s"), id);
            const i64 boxY = (i64)QueryNumber(app->Engine, q, { S("geometry"), S("border"), S("y") });
            const i64 boxH = (i64)QueryNumber(app->Engine, q, { S("geometry"), S("border"), S("height") });

            const Json::Value* bounds = Json::Get(Automation::Result(Automation::Run(app->Engine, inkCmd)), S("bounds"));
            CHECK(Json::IsObject(bounds));
            const i64 inkY = (i64)Json::AsUInt(Json::Get(bounds, S("y")), 0);
            const i64 inkH = (i64)Json::AsUInt(Json::Get(bounds, S("height")), 0);
            CHECK(inkH > 0);

            const i64 topMargin = inkY - boxY;
            const i64 bottomMargin = (boxY + boxH) - (inkY + inkH);
            CHECK(topMargin - bottomMargin >= -1 && topMargin - bottomMargin <= 1);
        }

        Close(app);
    }

    struct Phase1ControlsApp
    {
        static inline UI::Checkbox::CheckState Check = UI::Checkbox::CheckState::Indeterminate;
        static inline bool Toggled = false;
        static inline u32 LoadingClicks = 0;
        static inline bool ClearedFired = false;
        static inline UI::TextInput::State* Text = nullptr;
        static inline UI::NumberField::State* Number = nullptr;
        static inline f64 NumValue = 10.0;
        static inline UI::TagInput::State* Tags = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Check = UI::Checkbox::CheckState::Indeterminate;
            Toggled = false;
            LoadingClicks = 0;
            ClearedFired = false;
            Text = UI::TextInput::MakeState(64);
            Number = UI::NumberField::MakeState();
            NumValue = 10.0;
            Tags = UI::TagInput::MakeState(0, 16);
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(Text);
            UI::NumberField::ReleaseState(Number);
            UI::TagInput::ReleaseState(Tags);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(8).Padding(UI::Padding(12)));
            {
                UI::BeginContainer(S("row1"), UI::ElementOptions{}.Row().Gap(8).AlignItems(UI::AlignItems::Center));
                {
                    const UI::Checkbox::Result cb = UI::Checkbox::Build(S("cb_ind"), Check, SString_Literal(frame, S("Select all")));
                    if (cb.Toggled) Check = (Check == UI::Checkbox::CheckState::Checked) ? UI::Checkbox::CheckState::Unchecked : UI::Checkbox::CheckState::Checked;

                    UI::Checkbox::Build(S("cb_framed"), false, SString_Literal(frame, S("Starred")), UI::Checkbox::Options{}.Framed());
                    UI::Checkbox::Build(S("cb_framed_left"), false, SString_Literal(frame, S("Pinned")),
                        UI::Checkbox::Options{}.Framed().LabelSide(UI::Checkbox::LabelSide::Left));

                    if (UI::Button::Build(S("btn_load"), SString_Literal(frame, S("Saving")), UI::Button::Options{}.Primary().Loading()).Activated())
                        ++LoadingClicks;
                    if (UI::Button::Build(S("btn_tog"), SString_Literal(frame, S("Bold")), UI::Button::Options{}.Toggled(Toggled)).Activated())
                        Toggled = !Toggled;

                    UI::Badge::Build(S("bd_ok"), SString_Literal(frame, S("OK")), UI::Badge::Options{}.Success());
                    UI::Badge::Build(S("bd_warn"), SString_Literal(frame, S("Warn")), UI::Badge::Options{}.Warning());
                    UI::Badge::Build(S("bd_info"), SString_Literal(frame, S("Info")), UI::Badge::Options{}.Info());
                    UI::Badge::Build(S("bd_dot"), SString{}, UI::Badge::Options{}.Danger().Dot());
                    UI::Badge::BuildCount(S("bd_cnt"), 120, 99, UI::Badge::Options{}.Accent());
                }
                UI::EndContainer();

                UI::BeginContainer(S("row2"), UI::ElementOptions{}.Row().Gap(8).AlignItems(UI::AlignItems::Center));
                {
                    const UI::TextInput::Result ti = UI::TextInput::Build(S("ti"), Text,
                        UI::TextInput::Options{}.Width(UI::SizePixels(220)).Status(UI::ValidationState::Error).Clearable().Prefix(S("$")).Suffix(S("USD")));
                    if (ti.Cleared) ClearedFired = true;

                    const UI::NumberField::Result nf = UI::NumberField::Build(S("nf"), Number, NumValue,
                        UI::NumberField::Options{}.Range(0.0, 100.0).Step(2.0).Status(UI::ValidationState::Warning).Prefix(S("$")).Suffix(S("kg")));
                    if (nf.Changed) NumValue = nf.Value;
                }
                UI::EndContainer();

                UI::TagInput::Build(S("tags"), Tags,
                    UI::TagInput::Options{}.Width(UI::SizePixels(360)).Status(UI::ValidationState::Success).Delimiters(S(",;")));
            }
            UI::EndContainer();
        }
    };

    void Phase1ControlsAndInputs()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = Phase1ControlsApp::Initialize;
        config.Shutdown = Phase1ControlsApp::Shutdown;
        config.Build = Phase1ControlsApp::Build;
        Session* app = OpenApp(config, { 720, 420 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");

        // Tri-state checkbox
        DO(engine, "assert cb_ind.indeterminate == true");
        DO(engine, "assert cb_ind.checkState == indeterminate");
        DO(engine, "assert cb_ind.checked == false");
        DO(engine, "click cb_ind --wait");
        DO(engine, "assert cb_ind.indeterminate == false");
        DO(engine, "assert cb_ind.checkState == checked");
        DO(engine, "assert cb_ind.checked == true");

        // Framed checkbox aligns box-side inset with equal top/bottom box insets
        {
            const u64 gap = QueryNumber(engine, S("query cb_ind --fields layout.columnGap"), { S("layout"), S("columnGap") });
            const u64 indBX = QueryNumber(engine, S("query cb_ind --fields geometry.border"), { S("geometry"), S("border"), S("x") });
            const u64 indCX = QueryNumber(engine, S("query cb_ind --fields geometry.content"), { S("geometry"), S("content"), S("x") });
            const u64 box = (indCX - indBX) - gap;

            const u64 bX = QueryNumber(engine, S("query cb_framed --fields geometry.border"), { S("geometry"), S("border"), S("x") });
            const u64 bH = QueryNumber(engine, S("query cb_framed --fields geometry.border"), { S("geometry"), S("border"), S("height") });
            const u64 cX = QueryNumber(engine, S("query cb_framed --fields geometry.content"), { S("geometry"), S("content"), S("x") });
            const u64 innerH = bH - 2;
            const u64 topInset = (innerH - box) / 2;
            const u64 bottomInset = innerH - box - topInset;
            const u64 leftInset = (cX - bX - 1) - box - gap;
            CHECK(topInset == bottomInset);
            CHECK(leftInset == topInset);

            const u64 lbX = QueryNumber(engine, S("query cb_framed_left --fields geometry.border"), { S("geometry"), S("border"), S("x") });
            const u64 lbW = QueryNumber(engine, S("query cb_framed_left --fields geometry.border"), { S("geometry"), S("border"), S("width") });
            const u64 lcX = QueryNumber(engine, S("query cb_framed_left --fields geometry.content"), { S("geometry"), S("content"), S("x") });
            const u64 lcW = QueryNumber(engine, S("query cb_framed_left --fields geometry.content"), { S("geometry"), S("content"), S("width") });
            const u64 rightInset = (lbX + lbW - 1) - (lcX + lcW) - gap - box;
            CHECK(rightInset == topInset);
        }

        // Button loading (non-activatable, looping spinner does not block settle) & toggled
        DO(engine, "assert btn_load.loading == true");
        FAILS(engine, "click btn_load", "disabled_target");
        CHECK(Phase1ControlsApp::LoadingClicks == 0);
        DO(engine, "assert btn_tog.toggled == false");
        DO(engine, "click btn_tog --wait");
        DO(engine, "assert btn_tog.toggled == true");

        // Semantic badges, dot badge, and count cap badge
        DO(engine, "assert bd_ok.variant == success");
        DO(engine, "assert bd_warn.variant == warning");
        DO(engine, "assert bd_info.variant == info");
        DO(engine, "assert bd_dot.dot == true");
        DO(engine, "assert bd_cnt.label == 99+");

        // TextInput validation status, prefix/suffix, and clearable button
        DO(engine, "assert ti.status == error");
        DO(engine, "assert --in ti __prefix");
        DO(engine, "assert --in ti __suffix");
        DO(engine, "type ti 42 --wait");
        DO(engine, "assert ti.value == 42");
        DO(engine, "click --in ti __text_input_clear_button --wait");
        DO(engine, "assert ti.value == ''");
        CHECK(Phase1ControlsApp::ClearedFired);

        // NumberField status, prefix/suffix, and focused mouse-wheel stepping (unfocused does not steal scroll)
        DO(engine, "assert nf.status == warning");
        DO(engine, "assert --in nf __prefix");
        DO(engine, "assert --in nf __suffix");
        FAILS(engine, "scroll nf --by 0,-3", "unsupported_target");
        DO(engine, "click --in nf __field --wait");
        DO(engine, "scroll nf --by 0,-3 --wait");
        DO(engine, "assert nf.value == 12");
        DO(engine, "scroll nf --by 0,3 --wait");
        DO(engine, "assert nf.value == 10");

        auto* queue = Host::Offscreen::GetEvents(app->Host);
        for (int i = 0; i < 5; ++i) DO(engine, "key arrow-down --wait");
        DO(engine, "assert nf.value == 0");
        EventQueue::PostKey(queue, Input::Keys::ArrowDown, Input::KeyPhase::Press, 0);
        EventQueue::PostKey(queue, Input::Keys::ArrowUp, Input::KeyPhase::Press, 0);
        DO(engine, "wait --frames 1");
        DO(engine, "assert nf.value == 2");

        // TagInput status, custom delimiters, and growable capacity (maxTags == 0)
        DO(engine, "assert tags.status == success");
        DO(engine, "type --in tags __tag_input_field 'alpha;beta,' --wait");
        DO(engine, "assert tags.count == 2");
        EventQueue::PostText(queue, u'x');
        EventQueue::PostKey(queue, Input::Keys::Backspace, Input::KeyPhase::Press, 0);
        DO(engine, "wait --frames 1");
        DO(engine, "assert tags.count == 2");
        DO(engine, "key backspace --wait");
        DO(engine, "assert tags.count == 1");
        DO(engine, "type --in tags __tag_input_field 'beta,' --wait");
        for (u32 i = 0; i < 20; ++i)
        {
            SChar buf[16];
            const u32 len = SStr_Format(buf, S("t%u"), i);
            CHECK(UI::TagInput::Add(Phase1ControlsApp::Tags, buf, len));
        }
        CHECK(UI::TagInput::Count(Phase1ControlsApp::Tags) == 22);

        Close(app);
    }

    struct Phase1InteractiveApp
    {
        static inline i32 SegSingle = 0;
        static inline bool SegMulti[3] = { true, false, false };
        static inline f32 VertVal = 40.0f;
        static inline f32 VertLow = 20.0f;
        static inline f32 VertHigh = 80.0f;
        static inline UI::SplitView::State* Split = nullptr;
        static inline UI::RichText::State* Rich = nullptr;
        static inline i32 RichClicked = -1;
        static inline bool BreadcrumbOverflow = false;
        static inline i32 BreadcrumbClicked = -1;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            SegSingle = 0;
            SegMulti[0] = true;
            SegMulti[1] = false;
            SegMulti[2] = false;
            VertVal = 40.0f;
            VertLow = 20.0f;
            VertHigh = 80.0f;
            Split = UI::SplitView::MakeState(0.4f);
            Rich = UI::RichText::MakeState();
            const UI::RichText::Span spans[] = {
                { .Start = 0, .Length = 5, .LinkId = 0u },
                { .Start = 10, .Length = 6, .LinkId = 1u },
            };
            const SArenaTemp scratch = SArena_BeginScratch();
            UI::RichText::Set(Rich, SString_Literal(scratch.Arena, S("First and Second links")), spans, 2);
            SArena_EndScratch(scratch);
            RichClicked = -1;
            BreadcrumbOverflow = false;
            BreadcrumbClicked = -1;
        }

        static void Shutdown()
        {
            UI::SplitView::ReleaseState(Split);
            UI::RichText::ReleaseState(Rich);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(8).Padding(UI::Padding(10)));
            {
                // SegmentedButton (disabled item + arrow nav) and SegmentedButtonMulti
                UI::BeginContainer(S("seg_row"), UI::ElementOptions{}.Row().Gap(12).AlignItems(UI::AlignItems::Center));
                {
                    UI::SegmentedButton::Item items[] = {
                        { SString_Literal(frame, S("Day")), {}, false },
                        { SString_Literal(frame, S("Week")), {}, true },
                        { SString_Literal(frame, S("Month")), {}, false },
                    };
                    const UI::SegmentedButton::Result sr = UI::SegmentedButton::Build(S("seg_single"), items, 3, SegSingle);
                    if (sr.ClickedIndex >= 0) SegSingle = sr.ClickedIndex;

                    UI::SegmentedButton::Item multiItems[] = {
                        { SString_Literal(frame, S("B")) },
                        { SString_Literal(frame, S("I")) },
                        { SString_Literal(frame, S("U")) },
                    };
                    const UI::SegmentedButton::Result mr = UI::SegmentedButton::BuildMulti(S("seg_multi"), multiItems, 3, SegMulti);
                    if (mr.ClickedIndex >= 0) SegMulti[mr.ClickedIndex] = !SegMulti[mr.ClickedIndex];
                }
                UI::EndContainer();

                // Vertical Slider + Vertical RangeSlider + Vertical Toolbar + Image fallback + Avatar fallback
                UI::BeginContainer(S("mid_row"), UI::ElementOptions{}.Row().Gap(12).AlignItems(UI::AlignItems::Start));
                {
                    VertVal = UI::Slider::Build(S("v_slider"), VertVal, UI::Slider::Options{}.Vertical().ShowTicks().TickInterval(20.0f).ShowValue().Height(UI::SizePixels(120))).Value;
                    const UI::Slider::RangeResult vr = UI::Slider::BuildRange(S("v_range"), VertLow, VertHigh, UI::Slider::Options{}.Vertical().ShowValue().Height(UI::SizePixels(120)));
                    VertLow = vr.Low;
                    VertHigh = vr.High;

                    UI::Toolbar::Begin(S("v_toolbar"), UI::Toolbar::Options{}.Column().Framed().Height(UI::SizePixels(120)));
                    UI::Button::BuildIcon(S("tb_a"), Icons::Id::Add);
                    UI::Toolbar::Separator(S("tb_sep"));
                    UI::Button::BuildIcon(S("tb_b"), Icons::Id::Remove);
                    UI::Toolbar::End();

                    UI::Image(S("img_fallback"), ::Image::Handle{},
                        UI::ImageOptions{}.Width(UI::SizePixels(48)).Height(UI::SizePixels(48)).FallbackIcon(Icons::Id::Picture));
                    UI::Avatar::Build(S("av_fallback"), SString_Literal(frame, S("Ada Lovelace")), UI::Avatar::Options{}.Image(::Image::Handle{}));

                    const UI::RichText::Result rr = UI::RichText::Build(S("rt"), Rich, UI::RichText::Options{}.Width(UI::SizePixels(220)));
                    if (rr.ClickedLink) RichClicked = (i32)*rr.ClickedLink;
                }
                UI::EndContainer();

                // Collapsible SplitView
                UI::SplitView::Begin(S("sv"), Split, UI::SplitView::Options{}.Width(UI::SizePixels(320)).Height(UI::SizePixels(60)).Collapsible());
                UI::SplitView::BeginItem(Split, 0);
                UI::Text(S("sv_p0"), SString_Literal(frame, S("Pane 0")));
                UI::SplitView::EndItem(Split);
                UI::SplitView::BeginItem(Split, 1);
                UI::Text(S("sv_p1"), SString_Literal(frame, S("Pane 1")));
                UI::SplitView::EndItem(Split);
                UI::SplitView::End(Split);

                // Exact-track Grid (3 columns, 320px width, 10px gap -> 100px each)
                UI::BeginGrid(S("grid3"), UI::GridOptions{}.Columns(3).Gap(10).Width(UI::SizePixels(320)));
                for (u32 i = 0; i < 3; ++i)
                    UI::MakeElement(UI::KeyedID(S("gcell"), i), UI::ElementOptions{}.Height(UI::SizePixels(20)));
                UI::EndGrid();

                // Collapsible Breadcrumb with custom separator
                const UI::Breadcrumb::Item crumbs[] = {
                    { SString_Literal(frame, S("Root")) },
                    { SString_Literal(frame, S("A")) },
                    { SString_Literal(frame, S("B")) },
                    { SString_Literal(frame, S("C")) },
                    { SString_Literal(frame, S("Leaf")) },
                };
                const UI::Breadcrumb::Result bc = UI::Breadcrumb::Build(S("bc"), crumbs, 5,
                    UI::Breadcrumb::Options{}.MaxItems(3).Separator(Icons::Id::ArrowRight));
                if (bc.OverflowClicked) BreadcrumbOverflow = true;
                if (bc.Clicked >= 0) BreadcrumbClicked = bc.Clicked;
            }
            UI::EndContainer();
        }
    };

    void Phase1InteractiveAndLayout()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = Phase1InteractiveApp::Initialize;
        config.Shutdown = Phase1InteractiveApp::Shutdown;
        config.Build = Phase1InteractiveApp::Build;
        Session* app = OpenApp(config, { 760, 560 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 3");

        auto Border = [&](const SChar* line, const SChar* field) { return QueryNumber(engine, line, { S("geometry"), S("border"), field }); };

        // SegmentedButton disabled item & roving keyboard navigation + multi-select
        FAILS(engine, "click --in seg_single __segment:1", "disabled_target");
        DO(engine, "assert seg_single.activeIndex == 0");
        DO(engine, "key arrow-right --wait");
        DO(engine, "key enter --wait");
        DO(engine, "assert seg_single.activeIndex == 2");

        DO(engine, "click --in seg_multi __segment:2 --wait");
        CHECK(Phase1InteractiveApp::SegMulti[0] && !Phase1InteractiveApp::SegMulti[1] && Phase1InteractiveApp::SegMulti[2]);
        DO(engine, "click --in seg_multi __segment:0 --wait");
        CHECK(!Phase1InteractiveApp::SegMulti[0] && Phase1InteractiveApp::SegMulti[2]);

        // Vertical Slider & RangeSlider
        DO(engine, "assert v_slider.vertical == true");
        DO(engine, "assert v_range.vertical == true");
        CHECK(Border(S("query v_slider --fields geometry.border"), S("height")) > Border(S("query v_slider --fields geometry.border"), S("width")));
        DO(engine, "click v_slider --wait");
        const u64 afterClickVal = QueryNumber(engine, S("query v_slider --fields data"), { S("data"), S("value") });
        DO(engine, "key arrow-up --wait");
        const u64 afterUpVal = QueryNumber(engine, S("query v_slider --fields data"), { S("data"), S("value") });
        CHECK(afterUpVal > afterClickVal);

        // Vertical Toolbar separator flips horizontally
        CHECK(Border(S("query tb_sep --fields geometry.border"), S("width")) > Border(S("query tb_sep --fields geometry.border"), S("height")));

        // Image fallback renders placeholder surface + icon ink; Avatar falls back cleanly
        DO(engine, "assert img_fallback.ready == false");
        const Json::Value* imgInk = Automation::Result(DO(engine, "ink img_fallback"));
        CHECK(imgInk && Json::AsUInt(Json::Get(Json::Get(imgInk, S("bounds")), S("width")), 0) > 0);
        DO(engine, "assert av_fallback.initials == AL");

        // RichText keyboard focusable links (Tab from tb_b lands on rt)
        DO(engine, "click tb_b --wait");
        DO(engine, "key tab --wait");
        DO(engine, "assert rt.focusedLink == 0");
        DO(engine, "key enter --wait");
        CHECK(Phase1InteractiveApp::RichClicked == 0);
        DO(engine, "key arrow-right --wait");
        DO(engine, "assert rt.focusedLink == 1");
        DO(engine, "key enter --wait");
        CHECK(Phase1InteractiveApp::RichClicked == 1);

        // Collapsible SplitView: collapse pane 0 programmatically, restore via divider double-click
        UI::SplitView::ToggleCollapse(Phase1InteractiveApp::Split, 0);
        DO(engine, "wait --frames 2");
        DO(engine, "assert sv.collapsedPane == 0");
        CHECK(UI::SplitView::IsCollapsed(Phase1InteractiveApp::Split, 0));
        DO(engine, "click --count 2 --in sv __handle --wait");
        DO(engine, "assert sv.collapsedPane == null");
        CHECK(!UI::SplitView::IsCollapsed(Phase1InteractiveApp::Split, 0));

        // Exact-track Grid: 3 cols in 320px with 10px gap -> 100px each
        CHECK(Border(S("query gcell:0 --fields geometry.border"), S("width")) == 100);
        CHECK(Border(S("query gcell:1 --fields geometry.border"), S("width")) == 100);
        CHECK(Border(S("query gcell:2 --fields geometry.border"), S("width")) == 100);

        // Collapsible Breadcrumb
        DO(engine, "assert bc.collapsedCount == 2");
        DO(engine, "click --in bc __ellipsis --wait");
        CHECK(Phase1InteractiveApp::BreadcrumbOverflow);
        DO(engine, "click --in bc __crumb:0 --wait");
        CHECK(Phase1InteractiveApp::BreadcrumbClicked == 0);

        Close(app);
    }

    struct Phase2PickersApp
    {
        static constexpr const SChar* c_fruits[] = { S("Apple"), S("Apricot"), S("Banana"), S("Blueberry"), S("Cherry") };
        static inline UI::ComboBox::State* Combo = nullptr;
        static inline UI::Calendar::State* RangeCal = nullptr;
        static inline UI::DatePicker::State* RangePicker = nullptr;
        static inline UI::DatePicker::State* ErrDate = nullptr;
        static inline UI::TimePicker::State* WarnTime = nullptr;
        static inline UI::ColorPicker::State* OkColor = nullptr;
        static inline UI::TextEditor::State* ErrEditor = nullptr;
        static inline UI::Calendar::DateRange CalRange = {};
        static inline UI::Calendar::DateRange PickerRange = {};
        static inline UI::Calendar::Date ErrDateVal = { 2024, 5, 17 };
        static inline UI::TimePicker::TimeOfDay WarnTimeVal = { 9, 30 };
        static inline Color OkColorVal = Color(0x0090FF);
        static inline bool ComboCleared = false;
        static inline i64 ComboLastFiltered = -1;

        static SString FruitAt(i64 index, void*) { return SString_FromCStr(UI::GetArena(), c_fruits[index]); }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Combo = UI::ComboBox::MakeState();
            UI::ComboBox::SetSelectedIndex(Combo, 2);
            RangeCal = UI::Calendar::MakeState();
            UI::Calendar::SetCursor(RangeCal, { 2024, 5, 10 });
            RangePicker = UI::DatePicker::MakeState();
            ErrDate = UI::DatePicker::MakeState();
            WarnTime = UI::TimePicker::MakeState();
            OkColor = UI::ColorPicker::MakeState();
            ErrEditor = UI::TextEditor::MakeState(256);
            CalRange = {};
            PickerRange = { { 2024, 5, 10 }, {} };
            ErrDateVal = { 2024, 5, 17 };
            WarnTimeVal = { 9, 30 };
            OkColorVal = Color(0x0090FF);
            ComboCleared = false;
            ComboLastFiltered = -1;
        }

        static void Shutdown()
        {
            UI::ComboBox::ReleaseState(Combo);
            UI::Calendar::ReleaseState(RangeCal);
            UI::DatePicker::ReleaseState(RangePicker);
            UI::DatePicker::ReleaseState(ErrDate);
            UI::TimePicker::ReleaseState(WarnTime);
            UI::ColorPicker::ReleaseState(OkColor);
            UI::TextEditor::ReleaseState(ErrEditor);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(16)).Gap(10));
            {
                UI::BeginContainer(S("row"), UI::ElementOptions{}.Row().Gap(10).AlignItems(UI::AlignItems::Center));
                {
                    const i64 sel = UI::ComboBox::SelectedIndex(Combo);
                    const SString selLabel = sel >= 0 ? SString_FromCStr(frame, c_fruits[sel]) : SString{};
                    UI::ComboBox::Params cbParams = { .ItemCount = 5, .PopupMaxRows = 5, .LabelAt = FruitAt };
                    UI::ComboBox::BuildTrigger(S("cb"), Combo, cbParams,
                        UI::ComboBox::TriggerOptions{}
                            .Width(UI::SizePixels(180))
                            .SelectedLabel(selLabel)
                            .Placeholder(SString_Literal(frame, S("Pick fruit")))
                            .Clearable()
                            .Status(UI::ValidationState::Error));
                    UI::ComboBox::Begin(S("cb_popup"), Combo,
                        UI::ComboBox::Options{}.Searchable().SearchPlaceholder(S("Filter fruits...")));
                    if (UI::ComboBox::AcceptsContent(Combo))
                    {
                        ComboLastFiltered = UI::ComboBox::FilteredCount(Combo);
                        for (i64 row = UI::ComboBox::FirstVisibleRow(Combo); row < UI::ComboBox::LastVisibleRow(Combo); ++row)
                        {
                            const i64 idx = UI::ComboBox::ItemIndex(Combo, row);
                            if (idx >= 0) UI::ComboBox::BuildItem(Combo, row, SString_FromCStr(frame, c_fruits[idx]));
                        }
                    }
                    const UI::ComboBox::Result cbRes = UI::ComboBox::End(Combo);
                    if (cbRes.Cleared) ComboCleared = true;

                    UI::DatePicker::BuildRange(S("dp_range"), RangePicker, &PickerRange,
                        UI::DatePicker::Options{}.Placeholder(SString_Literal(frame, S("Pick range"))).Status(UI::ValidationState::Success));
                    UI::DatePicker::Build(S("dp_err"), ErrDate, &ErrDateVal, UI::DatePicker::Options{}.Status(UI::ValidationState::Error));
                    UI::TimePicker::Build(S("tp_warn"), WarnTime, &WarnTimeVal, UI::TimePicker::Options{}.Status(UI::ValidationState::Warning));
                    UI::ColorPicker::Build(S("cp_ok"), OkColor, &OkColorVal, UI::ColorPicker::Options{}.Status(UI::ValidationState::Success));
                }
                UI::EndContainer();

                UI::BeginContainer(S("row2"), UI::ElementOptions{}.Row().Gap(12).AlignItems(UI::AlignItems::Start));
                {
                    UI::Calendar::BuildRange(S("range_cal"), RangeCal, &CalRange);
                    UI::TextEditor::Build(S("ed_err"), ErrEditor,
                        UI::TextEditor::Options{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(80)).Status(UI::ValidationState::Error));
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void Phase2PickersAndDateRange()
    {
        // Calendar::DateRange utility checks
        const UI::Calendar::DateRange reversed = { { 2024, 5, 20 }, { 2024, 5, 10 } };
        const UI::Calendar::DateRange normalized = UI::Calendar::Normalize(reversed);
        CHECK(normalized.Start == (UI::Calendar::Date{ 2024, 5, 10 }) && normalized.End == (UI::Calendar::Date{ 2024, 5, 20 }));
        CHECK(UI::Calendar::IsComplete(normalized));
        CHECK(!UI::Calendar::IsComplete({ { 2024, 5, 10 }, {} }));

        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = Phase2PickersApp::Initialize;
        config.Build = Phase2PickersApp::Build;
        config.Shutdown = Phase2PickersApp::Shutdown;
        Session* app = OpenApp(config, { 960, 640 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        // Validation statuses across all pickers and TextEditor
        DO(engine, "assert cb.status == error");
        DO(engine, "assert dp_range.status == success");
        DO(engine, "assert dp_err.status == error");
        DO(engine, "assert tp_warn.status == warning");
        DO(engine, "assert cp_ok.status == success");
        DO(engine, "assert ed_err.status == error");

        // Clearable ComboBox clears via inline clear button without opening popup
        DO(engine, "assert cb.selectedIndex == 2");
        DO(engine, "click --in cb __clear --wait");
        DO(engine, "assert cb.selectedIndex == -1");
        DO(engine, "assert cb.expanded == false");
        CHECK(Phase2PickersApp::ComboCleared);

        // Searchable ComboBox filters case-insensitively and maps row -> real index
        DO(engine, "click cb --wait");
        DO(engine, "assert cb.expanded == true");
        DO(engine, "type __cb_search blu --wait");
        CHECK(Phase2PickersApp::ComboLastFiltered == 1);
        CHECK(UI::ComboBox::FilteredCount(Phase2PickersApp::Combo) == 1);
        CHECK(UI::ComboBox::ItemIndex(Phase2PickersApp::Combo, 0) == 3);
        CHECK(UI::ComboBox::ItemIndex(Phase2PickersApp::Combo, 1) == -1);
        DO(engine, "key enter --wait");
        DO(engine, "assert cb.expanded == false");
        DO(engine, "assert cb.selectedIndex == 3");
        CHECK(SString_IsEmpty(UI::ComboBox::SearchText(Phase2PickersApp::Combo)));

        // Delete key also clears Clearable ComboBox
        DO(engine, "click cb --wait");
        DO(engine, "key escape --wait");
        DO(engine, "key delete --wait");
        DO(engine, "assert cb.selectedIndex == -1");

        // Search with no matches renders empty state safely
        DO(engine, "click cb --wait");
        DO(engine, "type __cb_search zzz --wait");
        DO(engine, "assert __cb_empty");
        CHECK(UI::ComboBox::FilteredCount(Phase2PickersApp::Combo) == 0);
        CHECK(UI::ComboBox::ItemIndex(Phase2PickersApp::Combo, 0) == -1);

        // A backdrop dismissal bypasses ComboBox::Close. Reopening must show all items.
        DO(engine, "pointer move 2,2");
        DO(engine, "pointer down 2,2");
        DO(engine, "pointer up 2,2");
        DO(engine, "wait");
        DO(engine, "assert cb.expanded == false");
        CHECK(SString_IsEmpty(UI::ComboBox::SearchText(Phase2PickersApp::Combo)));
        DO(engine, "click cb --wait");
        CHECK(UI::ComboBox::FilteredCount(Phase2PickersApp::Combo) == 5);

        // Reopening mid-exit-animation after backdrop dismissal must also clear the stale search.
        DO(engine, "prefer motion full");
        DO(engine, "type __cb_search zzz --wait");
        DO(engine, "assert __cb_empty");
        DO(engine, "pointer move 2,2");
        DO(engine, "pointer down 2,2");
        DO(engine, "pointer up 2,2");
        DO(engine, "wait --frames 1");
        CHECK(!SString_IsEmpty(UI::ComboBox::SearchText(Phase2PickersApp::Combo)));
        UI::ComboBox::Open(Phase2PickersApp::Combo);
        DO(engine, "wait");
        CHECK(SString_IsEmpty(UI::ComboBox::SearchText(Phase2PickersApp::Combo)));
        CHECK(UI::ComboBox::FilteredCount(Phase2PickersApp::Combo) == 5);
        DO(engine, "prefer motion reduced");
        DO(engine, "key escape --wait");

        // Calendar::BuildRange: 2-click reversed selection normalizes and marks inRange days
        DO(engine, "click range_cal:20240518 --wait");
        CHECK(Phase2PickersApp::CalRange.Start == (UI::Calendar::Date{ 2024, 5, 18 }) && !UI::Calendar::IsValid(Phase2PickersApp::CalRange.End));
        DO(engine, "click range_cal:20240512 --wait");
        CHECK(Phase2PickersApp::CalRange.Start == (UI::Calendar::Date{ 2024, 5, 12 }) && Phase2PickersApp::CalRange.End == (UI::Calendar::Date{ 2024, 5, 18 }));
        DO(engine, "assert range_cal:20240512.selected == true");
        DO(engine, "assert range_cal:20240515.inRange == true");
        DO(engine, "assert range_cal:20240515.selected == false");
        DO(engine, "assert range_cal:20240518.selected == true");
        DO(engine, "assert range_cal:20240520.inRange == false");
        // Third click starts a fresh range
        DO(engine, "click range_cal:20240522 --wait");
        CHECK(Phase2PickersApp::CalRange.Start == (UI::Calendar::Date{ 2024, 5, 22 }) && !UI::Calendar::IsValid(Phase2PickersApp::CalRange.End));

        // DatePicker::BuildRange: first click stays open, second click commits & closes, Delete clears
        DO(engine, "click dp_range --wait");
        DO(engine, "assert dp_range.expanded == true");
        DO(engine, "click dp_range_calendar:20240514 --wait");
        DO(engine, "assert dp_range.expanded == false");
        DO(engine, "assert dp_range.start == 2024-05-10");
        DO(engine, "assert dp_range.end == 2024-05-14");
        DO(engine, "key delete --wait");
        DO(engine, "assert dp_range.start == null");
        DO(engine, "assert dp_range.end == null");

        Close(app);
    }

    struct Phase2TabsToastApp
    {
        static inline UI::Tabs::State* Tabs = nullptr;
        static inline UI::Toast::State* Toasts = nullptr;
        static inline UI::Toast::Handle ToastHandle = {};
        static inline i32 ActiveTab = 0;
        static inline i32 ClosedTab = -1;
        static inline bool UpdatedOk = false;
        static inline bool UpdatedAfterDismiss = true;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Tabs = UI::Tabs::MakeState();
            Toasts = UI::Toast::MakeState(4);
            ToastHandle = {};
            ActiveTab = 0;
            ClosedTab = -1;
            UpdatedOk = false;
            UpdatedAfterDismiss = true;
        }

        static void Shutdown()
        {
            UI::Tabs::ReleaseState(Tabs);
            UI::Toast::ReleaseState(Toasts);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(16)).Gap(12));
            {
                UI::Tabs::Item items[3] = {};
                items[0] = { .Label = SString_Literal(frame, S("Pinned")), .StableID = 1, .Icon = UI::IconId::Home, .Closable = true, .Pinned = true };
                items[1] = { .Label = SString_Literal(frame, S("Disabled")), .StableID = 2, .Closable = true, .Disabled = true };
                items[2] = { .Label = SString_Literal(frame, S("Regular")), .StableID = 3, .Closable = true };

                UI::Tabs::Begin(S("tabs"), Tabs,
                    UI::Tabs::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(120)).ShowCloseButtons().AllowReorder());
                const UI::Tabs::BarResult bar = UI::Tabs::BuildBar(Tabs, items, 3, ActiveTab);
                if (bar.ClickedIndex >= 0) ActiveTab = bar.ClickedIndex;
                if (bar.ClosedIndex >= 0) ClosedTab = bar.ClosedIndex;
                UI::Tabs::BeginContent(Tabs, S("tab_body"));
                UI::Text(S("tab_text"), SString_Literal(frame, S("Body")));
                UI::Tabs::EndContent(Tabs);
                UI::Tabs::End(Tabs);

                UI::BeginContainer(S("toast_btns"), UI::ElementOptions{}.Row().Gap(8));
                if (UI::Button::Build(S("show_toast"), SString_Literal(frame, S("Show"))).Activated())
                {
                    ToastHandle = UI::Toast::Show(Toasts,
                        { .Title = SString_Literal(frame, S("Saving...")), .Message = SString_Literal(frame, S("Working")), .Kind = UI::Toast::Kind::Info, .DurationMs = 5000 });
                }
                if (UI::Button::Build(S("update_toast"), SString_Literal(frame, S("Update"))).Activated())
                {
                    UpdatedOk = UI::Toast::Update(Toasts, ToastHandle,
                        { .Title = SString_Literal(frame, S("Saved")), .Message = SString_Literal(frame, S("All done")), .Kind = UI::Toast::Kind::Success, .DurationMs = 5000 });
                }
                if (UI::Button::Build(S("dismiss_toast"), SString_Literal(frame, S("Dismiss"))).Activated())
                {
                    UI::Toast::Dismiss(Toasts, ToastHandle);
                    UpdatedAfterDismiss = UI::Toast::Update(Toasts, ToastHandle, { .Title = SString_Literal(frame, S("Late")) });
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            UI::Toast::Build(S("toasts"), Toasts);
        }
    };

    void Phase2TabsToastAndEditorFind()
    {
        // TextEditor FindNext / FindPrevious / CountMatches / ReplaceAll
        UI::TextEditor::State* ed = UI::TextEditor::MakeState(1024);
        const SChar* sample = S("cat Catalog cat_1 CAT cat");
        UI::TextEditor::SetText(ed, sample, (u32)SStr_Length(sample));
        CHECK(UI::TextEditor::CountMatches(ed, S("cat"), 3) == 5);
        CHECK(UI::TextEditor::CountMatches(ed, S("cat"), 3, { .CaseSensitive = true }) == 3);
        CHECK(UI::TextEditor::CountMatches(ed, S("cat"), 3, { .WholeWord = true }) == 3);
        CHECK(UI::TextEditor::CountMatches(ed, S("cat"), 3, { .CaseSensitive = true, .WholeWord = true }) == 2);

        const UI::TextEditor::Match m1 = UI::TextEditor::FindNext(ed, S("cat"), 3, 0, { .CaseSensitive = true, .WholeWord = true });
        CHECK(m1.Found && m1.Start == 0 && m1.End == 3);
        const UI::TextEditor::Match m2 = UI::TextEditor::FindNext(ed, S("cat"), 3, m1.End, { .CaseSensitive = true, .WholeWord = true });
        CHECK(m2.Found && m2.Start == 22 && m2.End == 25);
        const UI::TextEditor::Match mWrap = UI::TextEditor::FindNext(ed, S("cat"), 3, m2.End, { .CaseSensitive = true, .WholeWord = true, .WrapAround = true });
        CHECK(mWrap.Found && mWrap.Start == 0);
        const UI::TextEditor::Match mNoWrap = UI::TextEditor::FindNext(ed, S("cat"), 3, m2.End, { .CaseSensitive = true, .WholeWord = true, .WrapAround = false });
        CHECK(!mNoWrap.Found);
        const UI::TextEditor::Match prev = UI::TextEditor::FindPrevious(ed, S("cat"), 3, m2.Start, { .CaseSensitive = true, .WholeWord = true });
        CHECK(prev.Found && prev.Start == 0);
        const UI::TextEditor::Match prevWrap = UI::TextEditor::FindPrevious(ed, S("cat"), 3, 0, { .CaseSensitive = true, .WholeWord = true, .WrapAround = true });
        CHECK(prevWrap.Found && prevWrap.Start == 22);

        // ReplaceAll where replacement contains the query must terminate cleanly
        const u32 replaced = UI::TextEditor::ReplaceAll(ed, S("cat"), 3, S("cats"), 4, { .CaseSensitive = true, .WholeWord = true });
        CHECK(replaced == 2);
        CHECK(SStr_Compare(SString_Cstr(UI::TextEditor::Text(ed)), S("cats Catalog cat_1 CAT cats")) == 0);
        UI::TextEditor::ReleaseState(ed);

        // Tabs disabled & pinned + Toast::Update
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = Phase2TabsToastApp::Initialize;
        config.Build = Phase2TabsToastApp::Build;
        config.Shutdown = Phase2TabsToastApp::Shutdown;
        Session* app = OpenApp(config, { 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        // Pinned tab has no close button, is compact, and cannot be closed
        DO(engine, "assert __tabs_item:1.pinned == true");
        DO(engine, "assert __tabs_item:1.closable == false");
        DO(engine, "assert __tabs_item:2.disabled == true");
        DO(engine, "assert __tabs_item:3.closable == true");
        const u64 pinnedW = QueryNumber(engine, S("query __tabs_item:1 --fields geometry.border"), { S("geometry"), S("border"), S("width") });
        const u64 regularW = QueryNumber(engine, S("query __tabs_item:3 --fields geometry.border"), { S("geometry"), S("border"), S("width") });
        CHECK(pinnedW < regularW);

        // Disabled tab cannot be clicked and NextTab hotkey skips it from 0 -> 2
        FAILS(engine, "click __tabs_item:2", "disabled_target");
        CHECK(Phase2TabsToastApp::ActiveTab == 0);
        DO(engine, "click __tabs_item:1 --wait");
        DO(engine, "key --action tabs.next --wait");
        CHECK(Phase2TabsToastApp::ActiveTab == 2);
        // CloseTab on pinned tab does not close it
        DO(engine, "click __tabs_item:1 --wait");
        DO(engine, "key --action tabs.close --wait");
        CHECK(Phase2TabsToastApp::ClosedTab == -1);

        // Toast::Update updates active toast in-place without changing count
        DO(engine, "click show_toast --wait");
        DO(engine, "assert toasts.count == 1");
        DO(engine, "assert toast:1.title == \"Saving...\"");
        DO(engine, "assert toast:1.kind == info");
        DO(engine, "click update_toast --wait");
        CHECK(Phase2TabsToastApp::UpdatedOk);
        DO(engine, "assert toasts.count == 1");
        DO(engine, "assert toast:1.title == Saved");
        DO(engine, "assert toast:1.kind == success");
        DO(engine, "click dismiss_toast --wait");
        CHECK(!Phase2TabsToastApp::UpdatedAfterDismiss);
        CHECK(!UI::Toast::Update(Phase2TabsToastApp::Toasts, UI::Toast::Handle{}, {}));

        Close(app);
    }

    struct Phase3GridTableApp
    {
        static inline UI::TableView::State* Table = nullptr;
        static inline u32 Order[4] = { 0, 1, 2, 3 };
        static inline const u64 RowIDs[4] = { 1, 2, 3, 4 };
        static inline bool HideSecond = true;
        static inline i32 LastReorderFrom = -1;
        static inline i32 LastReorderTo = -1;
        static inline u32 ReorderCount = 0, SortCount = 0;

        static void Initialize(SArena*, SArena*, const SChar*) { Table = UI::TableView::MakeState(); }
        static void Shutdown()
        {
            UI::TableView::ReleaseState(Table);
            Table = nullptr;
        }

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            const SChar* names[4] = { S("Col0"), S("Col1"), S("Col2"), S("Col3") };
            Collections::Column cols[4] = {};
            for (u32 i = 0; i < 4; i++)
            {
                const u32 id = Order[i];
                cols[i].Header = names[id];
                cols[i].Sortable = true;
                cols[i].ColumnKey = id + 1;
                cols[i].SizeKind = Collections::ColumnSizeKind::Pixels;
                cols[i].PixelWidth = 120;
                cols[i].Hidden = (id == 1) && HideSecond;
            }

            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(16)).Gap(8));

            BeginContainer(S("actions"), ElementOptions{}.Row().Gap(8).Height(SizeFit()));
            if (Button::Build(S("select_all"), SString_Literal(arena, S("Select All"))).Activated()) TableView::SelectAll(Table);
            if (Button::Build(S("clear_sel"), SString_Literal(arena, S("Clear"))).Activated()) TableView::ClearSelection(Table);
            if (Button::Build(S("toggle_hide"), SString_Literal(arena, S("Toggle Hide"))).Activated()) HideSecond = !HideSecond;
            EndContainer();

            TableView::Params params = {};
            params.Columns = cols;
            params.ColumnCount = 4;
            params.ItemCount = 4;
            params.RowIDs = RowIDs;
            params.MultiSelect = true;
            params.FrozenColumnCount = 1;
            params.AllowColumnReorder = true;

            TableView::Begin(S("tbl"), Table, params, TableView::Options{}.Width(SizeFill()).Height(SizePixels(240)));
            for (i64 r = TableView::FirstVisibleRow(Table); r < TableView::LastVisibleRow(Table); r++)
            {
                TableView::BeginRow(Table, r, RowIDs[r]);
                for (u32 c = 0; c < 4; c++)
                {
                    TableView::BeginCell(Table, c);
                    SChar buf[24] = {};
                    SStr_Format(buf, S("R%uC%u"), (u32)r, Order[c]);
                    Text(S("v"), SString_FromCStr(arena, buf));
                    TableView::EndCell(Table);
                }
                TableView::EndRow(Table);
            }
            const TableView::Result endRes = TableView::End(Table);
            if (endRes.SortChanged) SortCount++;
            if (endRes.ColumnsReordered && endRes.ReorderFromColumn >= 0 && endRes.ReorderToColumn >= 0)
            {
                LastReorderFrom = endRes.ReorderFromColumn;
                LastReorderTo = endRes.ReorderToColumn;
                ReorderCount++;
                const u32 from = (u32)endRes.ReorderFromColumn;
                const u32 to = (u32)endRes.ReorderToColumn;
                const u32 moved = Order[from];
                if (from < to)
                {
                    for (u32 i = from; i < to; i++) Order[i] = Order[i + 1];
                }
                else
                {
                    for (u32 i = from; i > to; i--) Order[i] = Order[i - 1];
                }
                Order[to] = moved;
            }

            EndContainer();
        }
    };

    void Phase3GridAndTable()
    {
        Phase3GridTableApp::Order[0] = 0;
        Phase3GridTableApp::Order[1] = 1;
        Phase3GridTableApp::Order[2] = 2;
        Phase3GridTableApp::Order[3] = 3;
        Phase3GridTableApp::HideSecond = true;
        Phase3GridTableApp::LastReorderFrom = -1;
        Phase3GridTableApp::LastReorderTo = -1;
        Phase3GridTableApp::ReorderCount = Phase3GridTableApp::SortCount = 0;

        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = Phase3GridTableApp::Initialize;
        config.Build = Phase3GridTableApp::Build;
        config.Shutdown = Phase3GridTableApp::Shutdown;
        Session* app = OpenApp(config, { 720, 420 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        // Hidden column 1 should not emit a header cell, while 0, 2, 3 are present.
        DO(engine, "assert __col_hdr:0.geometry.border.width > 0");
        DO(engine, "assert __col_hdr:1 missing");
        DO(engine, "assert __col_hdr:2.geometry.border.width > 0");
        DO(engine, "assert __col_hdr:3.geometry.border.width > 0");

        // SelectAll and ClearSelection.
        DO(engine, "click select_all");
        CHECK(UI::TableView::SelectionCount(Phase3GridTableApp::Table) == 4);
        DO(engine, "click clear_sel");
        CHECK(UI::TableView::SelectionCount(Phase3GridTableApp::Table) == 0);

        DragBurst(app, S("__col_hdr:2"), 2, 0);
        CHECK(Phase3GridTableApp::SortCount == 1);
        DragBurst(app, S("__col_hdr:2"), 20, 0, true);
        CHECK(Phase3GridTableApp::SortCount == 1 && !Phase3GridTableApp::ReorderCount);

        // Dragging unfrozen header 2 onto unfrozen header 3 reorders columns 2 <-> 3.
        DO(engine, "drag __col_hdr:2 --to __col_hdr:3");
        CHECK(Phase3GridTableApp::ReorderCount == 1);
        CHECK(Phase3GridTableApp::LastReorderFrom == 2);
        CHECK(Phase3GridTableApp::LastReorderTo == 3);
        CHECK(Phase3GridTableApp::Order[2] == 3);
        CHECK(Phase3GridTableApp::Order[3] == 2);

        // Frozen boundary: dragging frozen column 0 over unfrozen column 2 must NOT reorder.
        DO(engine, "drag __col_hdr:0 --to __col_hdr:2");
        CHECK(Phase3GridTableApp::ReorderCount == 1);
        CHECK(Phase3GridTableApp::Order[0] == 0);
        DragBurst(app, S("__col_hdr:3"), -120, 0);
        CHECK((Host::Offscreen::GetLastOutput(app->Host).Reasons & UI::FrameReason::Input) != 0);
        CHECK(Phase3GridTableApp::ReorderCount == 2 && Phase3GridTableApp::SortCount == 1);

        // Unhiding column 1 makes its header appear.
        DO(engine, "click toggle_hide");
        DO(engine, "assert __col_hdr:1 exists");
        DO(engine, "assert __col_hdr:1.geometry.border.width > 0");

        Close(app);
    }

    struct Phase3RadioSheetFindApp
    {
        static inline i32 RadioSel = 0;
        static inline UI::Sheet::State* TopSheet = nullptr;
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline UI::TextEditor::FindBarState* FindBar = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            TopSheet = UI::Sheet::MakeState();
            Editor = UI::TextEditor::MakeState();
            FindBar = UI::TextEditor::MakeFindBarState();
            const SChar* doc = S("foo Foo foobar foo");
            UI::TextEditor::SetText(Editor, doc, (u32)SStr_Length(doc));
        }

        static void Shutdown()
        {
            UI::Sheet::ReleaseState(TopSheet);
            UI::TextEditor::ReleaseFindBarState(FindBar);
            UI::TextEditor::ReleaseState(Editor);
            TopSheet = nullptr;
            FindBar = nullptr;
            Editor = nullptr;
        }

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(16)).Gap(10));

            const RadioGroup::Item items[] = {
                { .Label = SString_Literal(arena, S("Fast")), .Description = SString_Literal(arena, S("Runs locally in milliseconds")) },
                { .Label = SString_Literal(arena, S("Thorough")), .Description = SString_Literal(arena, S("Full verification suite")) },
            };
            const RadioGroup::Result rr = RadioGroup::Build(S("modes"), items, 2, RadioSel);
            if (rr.Changed) RadioSel = rr.Selected;

            BeginContainer(S("bar_btns"), ElementOptions{}.Row().Gap(8).Height(SizeFit()));
            if (Button::Build(S("open_sheet"), SString_Literal(arena, S("Top Sheet"))).Activated()) Sheet::Open(TopSheet);
            if (Button::Build(S("open_find"), SString_Literal(arena, S("Find"))).Activated()) TextEditor::OpenFindBar(FindBar, false);
            EndContainer();

            TextEditor::BuildFindBar(S("find_bar"), Editor, FindBar);
            TextEditor::Build(S("editor"), Editor, TextEditor::Options{}.Width(SizeFill()).Height(SizePixels(160)));

            Sheet::Begin(S("top_sheet"), TopSheet, Sheet::Options{}.Side(Sheet::Side::Top).Title(S("Announcements")).Height(SizePixels(140)));
            if (Sheet::AcceptsContent(TopSheet))
            {
                Text(S("sheet_msg"), SString_Literal(arena, S("Anchored to top")));
            }
            Sheet::End(TopSheet);

            EndContainer();
        }
    };

    void Phase3RadioSheetAndFindBar()
    {
        Phase3RadioSheetFindApp::RadioSel = 0;

        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = Phase3RadioSheetFindApp::Initialize;
        config.Build = Phase3RadioSheetFindApp::Build;
        config.Shutdown = Phase3RadioSheetFindApp::Shutdown;
        Session* app = OpenApp(config, { 760, 520 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        // RadioGroup item descriptions captured and selectable.
        DO(engine, "assert __item:0.description == \"Runs locally in milliseconds\"");
        DO(engine, "assert __item:1.description == \"Full verification suite\"");
        DO(engine, "click __item:1");
        CHECK(Phase3RadioSheetFindApp::RadioSel == 1);

        // Sheet::Side::Top opens anchored to top edge and spans full width.
        DO(engine, "click open_sheet --wait");
        DO(engine, "assert top_sheet.open == true");
        DO(engine, "assert top_sheet.side == top");
        DO(engine, "assert top_sheet.geometry.border.y == 0");
        DO(engine, "assert top_sheet.geometry.border.width == 760");
        DO(engine, "click __close --in top_sheet --wait");
        DO(engine, "assert top_sheet missing");

        // TextEditor FindBar: open, type query, navigate next/prev, toggle Aa & W, replace & replace all, Escape closes.
        CHECK(!UI::TextEditor::IsFindBarOpen(Phase3RadioSheetFindApp::FindBar));
        DO(engine, "click open_find");
        CHECK(UI::TextEditor::IsFindBarOpen(Phase3RadioSheetFindApp::FindBar));
        DO(engine, "type __find_query foo");
        DO(engine, "assert find_bar.matchCount == 4");
        DO(engine, "assert find_bar.currentMatch == 1");

        // Enter advances to match 2; Shift+Enter returns to match 1 (including live counter text).
        DO(engine, "key Enter --wait");
        DO(engine, "assert find_bar.currentMatch == 2");
        DO(engine, "assert __find_count.text == \"2 of 4\"");
        DO(engine, "key Shift+Enter --wait");
        DO(engine, "assert find_bar.currentMatch == 1");
        DO(engine, "assert __find_count.text == \"1 of 4\"");

        // Case-sensitive narrows 4 -> 3 ("foo", "foobar", "foo"); WholeWord narrows 3 -> 2 ("foo", "foo").
        DO(engine, "click __find_case");
        DO(engine, "assert find_bar.caseSensitive == true");
        DO(engine, "assert find_bar.matchCount == 3");
        DO(engine, "click __find_word");
        DO(engine, "assert find_bar.wholeWord == true");
        DO(engine, "assert find_bar.matchCount == 2");

        // Expand replace row, replace one match, then replace remaining via All.
        DO(engine, "click __toggle_replace");
        DO(engine, "assert find_bar.showReplace == true");
        DO(engine, "type __replace_input baz");
        DO(engine, "click __replace_one");
        DO(engine, "assert find_bar.matchCount == 1");
        CHECK(SStr_Compare(SString_Cstr(UI::TextEditor::Text(Phase3RadioSheetFindApp::Editor)), S("baz Foo foobar foo")) == 0);
        DO(engine, "click __replace_all");
        DO(engine, "assert find_bar.matchCount == 0");
        CHECK(SStr_Compare(SString_Cstr(UI::TextEditor::Text(Phase3RadioSheetFindApp::Editor)), S("baz Foo foobar baz")) == 0);

        // Escape closes FindBar and returns focus to editor; reopening with showReplace=false collapses replace row.
        DO(engine, "click __find_query");
        DO(engine, "key Escape --wait");
        CHECK(!UI::TextEditor::IsFindBarOpen(Phase3RadioSheetFindApp::FindBar));
        DO(engine, "assert find_bar missing");
        DO(engine, "click open_find");
        DO(engine, "assert find_bar.showReplace == false");

        Close(app);
    }

    struct MidFrameReleaseApp
    {
        static constexpr const SChar* c_items[] = { S("One"), S("Two") };
        static inline UI::Accordion::State* Acc = nullptr;
        static inline UI::TableView::State* Table = nullptr;
        static inline UI::TreeView::State* Tree = nullptr;
        static inline UI::DropdownMenu::State* Menu = nullptr;
        static inline UI::MenuBar::State* Bar = nullptr;
        static inline UI::ColorPicker::State* PickerColor = nullptr;
        static inline UI::ComboBox::State* Combo = nullptr;
        static inline UI::DatePicker::State* PickerDate = nullptr;
        static inline UI::TimePicker::State* PickerTime = nullptr;
        static inline Color Col = Color(0x3366CC);
        static inline UI::Calendar::Date DateVal = { 2024, 5, 17 };
        static inline UI::TimePicker::TimeOfDay TimeVal = { 10, 15 };
        static inline bool Alive = true;
        static inline bool ReleaseNextFrame = false;

        static SString ItemAt(i64 i, void*) { return SString_FromCStr(UI::GetArena(), c_items[i]); }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Acc = UI::Accordion::MakeState();
            Table = UI::TableView::MakeState();
            Tree = UI::TreeView::MakeState();
            Menu = UI::DropdownMenu::MakeState();
            Bar = UI::MenuBar::MakeState();
            PickerColor = UI::ColorPicker::MakeState();
            Combo = UI::ComboBox::MakeState();
            PickerDate = UI::DatePicker::MakeState();
            PickerTime = UI::TimePicker::MakeState();
            Alive = true;
            ReleaseNextFrame = false;
            UI::DropdownMenu::Open(Menu);
            UI::ColorPicker::Open(PickerColor);
            UI::ComboBox::Open(Combo);
            UI::DatePicker::Open(PickerDate);
            UI::TimePicker::Open(PickerTime);
        }

        static void ReleaseAll()
        {
            if (!Alive) return;
            Alive = false;
            UI::Accordion::ReleaseState(Acc); Acc = nullptr;
            UI::TableView::ReleaseState(Table); Table = nullptr;
            UI::TreeView::ReleaseState(Tree); Tree = nullptr;
            UI::DropdownMenu::ReleaseState(Menu); Menu = nullptr;
            UI::MenuBar::ReleaseState(Bar); Bar = nullptr;
            UI::ColorPicker::ReleaseState(PickerColor); PickerColor = nullptr;
            UI::ComboBox::ReleaseState(Combo); Combo = nullptr;
            UI::DatePicker::ReleaseState(PickerDate); PickerDate = nullptr;
            UI::TimePicker::ReleaseState(PickerTime); PickerTime = nullptr;
        }

        static void Shutdown() { ReleaseAll(); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(UI::Sp(4)));
            if (Alive)
            {
                UI::MenuBar::Begin(S("bar"), Bar);
                {
                    UI::MenuBar::BeginMenu(S("file"), Bar, SString_Literal(frame, S("File")));
                    UI::DropdownMenu::State* fileMenu = UI::MenuBar::Menu(Bar);
                    UI::DropdownMenu::BuildItem(S("new"), fileMenu, SString_Literal(frame, S("New")));
                    UI::MenuBar::EndMenu(Bar);
                }
                UI::MenuBar::End(Bar);

                UI::Accordion::Begin(S("acc"), Acc, UI::Accordion::Options{}.Width(UI::SizePixels(200)));
                UI::Accordion::BeginItem(Acc, 1);
                UI::Accordion::BuildHeader(Acc, SString_Literal(frame, S("Section")), UI::Accordion::ItemOptions{}.Expanded(true));
                if (UI::Accordion::AcceptsContent(Acc))
                {
                    UI::Text(S("sec_body"), SString_Literal(frame, S("Body")));
                }
                UI::Accordion::EndItem(Acc);
                UI::Accordion::End(Acc);

                static UI::TableView::Column cols[] = { { S("Col"), 100.0f } };
                static const u64 rowIds[] = { 1, 2 };
                UI::TableView::Params tp = {};
                tp.Columns = cols;
                tp.ColumnCount = 1;
                tp.ItemCount = 2;
                tp.RowIDs = rowIds;
                UI::TableView::Begin(S("tbl"), Table, tp, UI::TableView::Options{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(80)));
                for (i64 r = UI::TableView::FirstVisibleRow(Table); r < UI::TableView::LastVisibleRow(Table); ++r)
                {
                    UI::TableView::BeginRow(Table, r, rowIds[r]);
                    UI::TableView::BeginCell(Table, 0);
                    UI::Text(S("cell"), SString_Literal(frame, S("Row")));
                    UI::TableView::EndCell(Table);
                    UI::TableView::EndRow(Table);
                }
                UI::TableView::End(Table);

                static UI::TreeView::Node nodes[] = { { 1, 0, true }, { 2, 1, false } };
                UI::TreeView::Params trp = {};
                trp.Nodes = nodes;
                trp.NodeCount = 2;
                trp.ForceExpanded = true;
                UI::TreeView::Begin(S("tree"), Tree, trp, UI::TreeView::Options{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(80)));
                for (i64 r = UI::TreeView::FirstVisibleRow(Tree); r < UI::TreeView::LastVisibleRow(Tree); ++r)
                {
                    UI::TreeView::BeginRow(Tree, r);
                    UI::Text(S("node"), SString_Literal(frame, S("Node")));
                    UI::TreeView::EndRow(Tree);
                }
                UI::TreeView::End(Tree);

                UI::ColorPicker::Build(S("cp"), PickerColor, Col);
                UI::ComboBox::Params cbp = { .ItemCount = 2, .LabelAt = ItemAt };
                UI::ComboBox::BuildTrigger(S("cb_trig"), Combo, cbp);
                UI::ComboBox::Begin(S("cb"), Combo, UI::ComboBox::Options{}.Searchable());
                if (UI::ComboBox::AcceptsContent(Combo))
                {
                    for (i64 r = UI::ComboBox::FirstVisibleRow(Combo); r < UI::ComboBox::LastVisibleRow(Combo); ++r)
                        UI::ComboBox::BuildItem(Combo, r, ItemAt(UI::ComboBox::ItemIndex(Combo, r), nullptr));
                }
                UI::ComboBox::End(Combo);
                UI::DatePicker::Build(S("dp"), PickerDate, DateVal);
                UI::TimePicker::Build(S("tp"), PickerTime, TimeVal);

                UI::DropdownMenu::Begin(S("dd"), Menu, {});
                UI::DropdownMenu::BuildItem(S("dd_a"), Menu, SString_Literal(frame, S("Alpha")));
                UI::DropdownMenu::BeginSubmenu(S("dd_sub"), Menu, SString_Literal(frame, S("More")));
                UI::DropdownMenu::BuildItem(S("dd_b"), Menu, SString_Literal(frame, S("Beta")));
                UI::DropdownMenu::EndSubmenu(Menu);
                UI::DropdownMenu::End(Menu);

                // Release every state mid-Build right after referencing them in frame data.
                if (ReleaseNextFrame) ReleaseAll();
            }
            UI::EndContainer();
        }
    };

    void MidFrameStateRelease()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = MidFrameReleaseApp::Initialize;
        config.Shutdown = MidFrameReleaseApp::Shutdown;
        config.Build = MidFrameReleaseApp::Build;
        Session* app = OpenApp(config, { 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");
        CHECK(MidFrameReleaseApp::Alive);
        MidFrameReleaseApp::ReleaseNextFrame = true;
        DO(engine, "wait --frames 3");
        CHECK(!MidFrameReleaseApp::Alive);
        Close(app);
    }

    struct FormAndDropApp
    {
        static inline UI::TextInput::State* Email = nullptr;
        static inline bool HasError = false;
        static inline u32 BrowseClicks = 0;
        static inline u32 DirectBrowseClicks = 0;
        static inline u32 LastAccepted = 0;
        static inline u32 LastRejected = 0;
        static inline SChar LastAcceptedFile[64] = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Email = UI::TextInput::MakeState(64);
            HasError = false;
            BrowseClicks = 0;
            DirectBrowseClicks = 0;
            LastAccepted = 0;
            LastRejected = 0;
            LastAcceptedFile[0] = 0;
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(Email);
            Email = nullptr;
        }

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(16)).Gap(12));

            if (Button::Build(S("toggle_err"), SString_Literal(arena, S("Toggle Error"))).Activated()) HasError = !HasError;

            FormField::Options fOpts = FormField::Options{}
                                         .Label(SString_Literal(arena, S("Email")))
                                         .HelperText(SString_Literal(arena, S("Work address")))
                                         .Required();
            if (HasError) fOpts.Status(ValidationState::Error).Message(SString_Literal(arena, S("Invalid email")));

            FormField::Begin(S("email_field"), fOpts);
            TextInput::Build(S("email_input"), Email,
                TextInput::Options{}.Width(SizeFill()).Status(HasError ? ValidationState::Error : ValidationState::None));
            FormField::End();

            FormField::Begin(S("horiz_field"),
                FormField::Options{}
                    .Label(SString_Literal(arena, S("Theme")))
                    .Horizontal()
                    .LabelWidth(SizePixels(100))
                    .HelperText(SString_Literal(arena, S("Applied immediately"))));
            Text(S("horiz_val"), SString_Literal(arena, S("Dark")));
            FormField::End();

            const FileDropZone::Result dz = FileDropZone::Build(S("drop_zone"),
                FileDropZone::Options{}
                    .Title(SString_Literal(arena, S("Drop images")))
                    .Description(SString_Literal(arena, S("PNG or JPG")))
                    .BrowseLabel(SString_Literal(arena, S("Browse...")))
                    .AcceptExtensions(SString_Literal(arena, S(".png, jpg"))));
            if (dz.BrowseClicked) BrowseClicks++;
            if (dz.Dropped())
            {
                LastAccepted = dz.FileCount;
                LastRejected = dz.RejectedCount;
                if (dz.FileCount > 0 && dz.Files) SStr_Copy(LastAcceptedFile, dz.Files[0]);
            }

            const FileDropZone::Result direct = FileDropZone::Build(S("direct_zone"),
                FileDropZone::Options{}.Title(SString_Literal(arena, S("Click or drop"))));
            if (direct.BrowseClicked) DirectBrowseClicks++;

            EndContainer();
        }
    };

    void FormFieldAndFileDropZone()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = FormAndDropApp::Initialize;
        config.Shutdown = FormAndDropApp::Shutdown;
        config.Build = FormAndDropApp::Build;
        Session* app = OpenApp(config, { 640, 560 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        // FormField vertical & horizontal data + validation message override.
        DO(engine, "assert email_field.label == Email");
        DO(engine, "assert email_field.required == true");
        DO(engine, "assert email_field.status == none");
        DO(engine, "assert email_field.message == \"Work address\"");
        DO(engine, "assert horiz_field.horizontal == true");

        DO(engine, "click toggle_err --wait");
        DO(engine, "assert email_field.status == error");
        DO(engine, "assert email_field.message == \"Invalid email\"");

        // FileDropZone browse actions.
        DO(engine, "click __browse --in drop_zone --wait");
        CHECK(FormAndDropApp::BrowseClicks == 1);
        DO(engine, "click direct_zone --wait");
        CHECK(FormAndDropApp::DirectBrowseClicks == 1);

        // FileDropZone drag-over feedback + extension filtering.
        DO(engine, "drop drop_zone --files C:/img/photo.PNG,C:/docs/readme.txt,C:/img/banner.jpg --hold");
        DO(engine, "assert drop_zone.dragActive == true");
        DO(engine, "assert drop_zone.dragOver == true");
        DO(engine, "drop drop_zone");
        CHECK(FormAndDropApp::LastAccepted == 2);
        CHECK(FormAndDropApp::LastRejected == 1);
        CHECK(SStr_Compare(FormAndDropApp::LastAcceptedFile, S("C:/img/photo.PNG")) == 0);

        Close(app);
    }

    struct PaginationStepperApp
    {
        static inline u32 Page = 1;
        static inline u32 ActiveStep = 1;
        static inline i32 LastStepClick = -1;
        static inline bool AllowFuture = false;

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(16)).Gap(14));

            const Pagination::Result p = Pagination::Build(S("pager"), Page, 10, Pagination::Options{}.ShowEdges());
            if (p.Changed) Page = p.Page;

            const Pagination::Result compact = Pagination::Build(S("compact_pager"), Page, 10, Pagination::Options{}.Compact());
            if (compact.Changed) Page = compact.Page;

            const Stepper::Item steps[3] = {
                { .Label = SString_Literal(arena, S("Account")), .Description = SString_Literal(arena, S("Create login")) },
                { .Label = SString_Literal(arena, S("Profile")), .Description = SString_Literal(arena, S("Add details")) },
                { .Label = SString_Literal(arena, S("Finish")), .Description = SString_Literal(arena, S("Confirm")) },
            };
            const Stepper::Result sr = Stepper::Build(S("stepper"), steps, 3, ActiveStep,
                Stepper::Options{}.Interactive().AllowFutureNavigation(AllowFuture));
            if (sr.Clicked >= 0)
            {
                LastStepClick = sr.Clicked;
                ActiveStep = (u32)sr.Clicked;
            }

            const Stepper::Item vSteps[2] = {
                { .Label = SString_Literal(arena, S("Build")), .State = Stepper::StepState::Completed },
                { .Label = SString_Literal(arena, S("Deploy")), .State = Stepper::StepState::Error },
            };
            Stepper::Build(S("vstepper"), vSteps, 2, 1, Stepper::Options{}.Column());

            EndContainer();
        }
    };

    void PaginationAndStepper()
    {
        PaginationStepperApp::Page = 1;
        PaginationStepperApp::ActiveStep = 1;
        PaginationStepperApp::LastStepClick = -1;
        PaginationStepperApp::AllowFuture = false;

        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = PaginationStepperApp::Build;
        Session* app = OpenApp(config, { 720, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        // Pagination initial state & navigation.
        DO(engine, "assert pager.page == 1");
        DO(engine, "assert pager.pageCount == 10");
        DO(engine, "assert compact_pager.compact == true");
        DO(engine, "assert __summary.text == \"1 / 10\"");
        DO(engine, "click __next --in pager --wait");
        CHECK(PaginationStepperApp::Page == 2);
        DO(engine, "click __last --in pager --wait");
        CHECK(PaginationStepperApp::Page == 10);
        DO(engine, "click __first --in pager --wait");
        CHECK(PaginationStepperApp::Page == 1);
        const auto nextX = [&] { return QueryNumber(engine, S("query --path root/pager/__next --fields geometry.border"), { S("geometry"), S("border"), S("x") }); };
        const u64 nextXPage1 = nextX();
        DO(engine, "click __page:5 --in pager --wait");
        CHECK(PaginationStepperApp::Page == 5);
        // Page 5 of 10 shows both left and right ellipses: 1 ... 4 5 6 ... 10.
        DO(engine, "assert __ellipsis:0 exists");
        DO(engine, "assert __ellipsis:1 exists");
        // Ellipses match button width so navigation buttons do not jump horizontally across pages.
        CHECK(nextX() == nextXPage1);

        // Stepper states & interactive navigation rules.
        DO(engine, "assert stepper.activeStep == 1");
        DO(engine, "assert --path root/stepper/__step:0 .data.state == completed");
        DO(engine, "assert --path root/stepper/__step:1 .data.state == active");
        DO(engine, "assert --path root/stepper/__step:2 .data.state == pending");
        DO(engine, "assert vstepper.vertical == true");
        DO(engine, "assert --path root/vstepper/__step:1 .data.state == error");

        // Completed step 0 is clickable when AllowFutureNavigation == false; pending step 2 is not.
        // Step geometry must stay pixel-identical across activeStep transitions (no Bold width jitter).
        const auto step1X = [&] { return QueryNumber(engine, S("query --path root/stepper/__step:1 --fields geometry.border"), { S("geometry"), S("border"), S("x") }); };
        const auto step1W = [&] { return QueryNumber(engine, S("query --path root/stepper/__step:1 --fields geometry.border"), { S("geometry"), S("border"), S("width") }); };
        const u64 xBefore = step1X();
        const u64 wBefore = step1W();
        FAILS(engine, "click --path root/stepper/__step:2", "unsupported_target");
        DO(engine, "click --path root/stepper/__step:0 --wait");
        CHECK(PaginationStepperApp::ActiveStep == 0 && PaginationStepperApp::LastStepClick == 0);
        CHECK(step1X() == xBefore && step1W() == wBefore);

        PaginationStepperApp::AllowFuture = true;
        DO(engine, "wait --frames 1");
        DO(engine, "click --path root/stepper/__step:2 --wait");
        CHECK(PaginationStepperApp::ActiveStep == 2 && PaginationStepperApp::LastStepClick == 2);
        CHECK(step1X() == xBefore && step1W() == wBefore);

        Close(app);
    }

    struct LargePickerApp
    {
        static inline UI::MultiSelect::State* Multi;
        static inline UI::TreeSelect::State* Tree;
        static inline UI::TreeSelect::Node Nodes[70];
        static inline u64 Labels;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Multi = UI::MultiSelect::MakeState();
            Tree = UI::TreeSelect::MakeState();
            // Child before parent, with the only match more than 64 ancestors from the root.
            for (u64 id = 1; id <= 70; ++id) Nodes[70 - id] = { id, id - 1, id < 70 };
            UI::TreeSelect::ExpandAll(Tree);
        }

        static void Shutdown()
        {
            UI::MultiSelect::ReleaseState(Multi);
            UI::TreeSelect::ReleaseState(Tree);
        }

        static SString LabelAt(i64 i, void*)
        {
            ++Labels;
            return i == 0 ? SString_Literal(UI::GetArena(), S("Leaf")) : SString_Literal(UI::GetArena(), S("Entry"));
        }

        static void Build()
        {
            using namespace UI;
            Labels = 0;
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()));
            MultiSelect::Build(S("multi"), Multi, { .ItemCount = 10000, .PopupMaxRows = 5, .LabelAt = LabelAt }, MultiSelect::Options{}.Searchable());
            TreeSelect::Build(S("tree"), Tree, { .Nodes = Nodes, .NodeCount = 70, .PopupMaxRows = 5, .LabelAt = LabelAt }, TreeSelect::Options{}.Searchable());
            EndContainer();
        }
    };

    void PickerVisibleRows()
    {
        Session* app = OpenFor<LargePickerApp>();
        auto* engine = app->Engine;
        auto checkRange = [&](const SChar* query, bool scrolled) {
            const u64 first = QueryNumber(engine, query, { S("data"), S("firstVisibleRow") });
            const u64 last = QueryNumber(engine, query, { S("data"), S("lastVisibleRow") });
            CHECK((scrolled ? first > 0 : first == 0) && first < last && last < 70);
            CHECK(LargePickerApp::Labels == last - first);
        };
        DO(engine, "wait");
        DO(engine, "click multi --wait");
        checkRange(S("query __ms_list --fields data"), false);
        DO(engine, "scroll __ms_list --by 0,500 --wait");
        checkRange(S("query __ms_list --fields data"), true);
        DO(engine, "key Escape --wait");
        DO(engine, "click tree --wait");
        checkRange(S("query __ts_tree --fields data"), false);
        DO(engine, "type __ts_search Leaf --wait");
        DO(engine, "assert __ts_tree.count == 70");
        // Keep the same query but interleave ancestors: the path now visits indices 0, 2, 1, 3, ...
        auto* nodes = LargePickerApp::Nodes;
        const auto parent = nodes[1];
        nodes[1] = nodes[2];
        nodes[2] = parent;
        DO(engine, "wait --frames 2");
        DO(engine, "assert __ts_tree.count == 70");
        DO(engine, "type __ts_search Missing --wait");
        DO(engine, "assert __ts_empty");
        UI::TreeSelect::ClearSearch(LargePickerApp::Tree);
        DO(engine, "wait --frames 2");
        DO(engine, "assert __ts_tree.count == 70");
        Close(app);
    }

    struct MultiAndTreeSelectApp
    {
        static constexpr const SChar* c_fruits[5] = { S("Apple"), S("Apricot"), S("Banana"), S("Cherry"), S("Date") };
        static constexpr UI::TreeSelect::Node c_nodes[4] = {
            { 1, 0, true },
            { 2, 1, true },
            { 3, 2, false },
            { 4, 0, false },
        };
        static constexpr const SChar* c_nodeLabels[4] = { S("Engineering"), S("Platform"), S("UI"), S("Design") };

        static inline UI::MultiSelect::State* Multi = nullptr;
        static inline UI::TreeSelect::State* Tree = nullptr;
        static inline bool SelectParents = false;
        static inline bool ReleaseMidFrame = false;
        static inline bool Alive = true;

        static SString FruitAt(i64 i, void*) { return SString_FromCStr(UI::GetArena(), c_fruits[i]); }
        static SString NodeLabelAt(i64 i, void*) { return SString_FromCStr(UI::GetArena(), c_nodeLabels[i]); }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Multi = UI::MultiSelect::MakeState();
            Tree = UI::TreeSelect::MakeState();
            SelectParents = false;
            ReleaseMidFrame = false;
            Alive = true;
        }

        static void ReleaseAll()
        {
            if (!Alive) return;
            Alive = false;
            UI::MultiSelect::ReleaseState(Multi);
            Multi = nullptr;
            UI::TreeSelect::ReleaseState(Tree);
            Tree = nullptr;
        }

        static void Shutdown() { ReleaseAll(); }

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(16)).Gap(16));
            if (Alive)
            {
                MultiSelect::Params mp = { .ItemCount = 5, .PopupMaxRows = 5, .LabelAt = FruitAt };
                MultiSelect::Build(S("fruits"), Multi, mp,
                    MultiSelect::Options{}
                        .Width(SizePixels(280))
                        .Placeholder(SString_Literal(arena, S("Pick fruits")))
                        .MaxVisibleChips(2)
                        .Clearable()
                        .Searchable()
                        .ShowSelectAll());

                TreeSelect::Params tp = { .Nodes = c_nodes, .NodeCount = 4, .PopupMaxRows = 6, .LabelAt = NodeLabelAt };
                TreeSelect::Build(S("org"), Tree, tp,
                    TreeSelect::Options{}
                        .Width(SizePixels(280))
                        .Placeholder(SString_Literal(arena, S("Pick team")))
                        .Clearable()
                        .Searchable()
                        .ShowPath()
                        .SelectParents(SelectParents));

                if (ReleaseMidFrame) ReleaseAll();
            }
            EndContainer();
        }
    };

    void MultiSelectAndTreeSelect()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Initialize = MultiAndTreeSelectApp::Initialize;
        config.Shutdown = MultiAndTreeSelectApp::Shutdown;
        config.Build = MultiAndTreeSelectApp::Build;
        Session* app = OpenApp(config, { 700, 520 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        // MultiSelect: open, toggle 3 items while staying open, see 2 chips + "+1" badge.
        const u64 fruitsHeightEmpty = QueryNumber(engine, S("query fruits --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        DO(engine, "click fruits --wait");
        DO(engine, "assert fruits.expanded == true");
        DO(engine, "click __row:1 --in fruits_flyout --wait");
        DO(engine, "click __row:3 --in fruits_flyout --wait");
        DO(engine, "click __row:4 --in fruits_flyout --wait");
        DO(engine, "assert fruits.expanded == true");
        CHECK(UI::MultiSelect::SelectionCount(MultiAndTreeSelectApp::Multi) == 3);
        CHECK(UI::MultiSelect::IsSelected(MultiAndTreeSelectApp::Multi, 0));
        CHECK(UI::MultiSelect::IsSelected(MultiAndTreeSelectApp::Multi, 2));
        CHECK(UI::MultiSelect::IsSelected(MultiAndTreeSelectApp::Multi, 3));
        DO(engine, "assert __more.label == \"+1\"");
        CHECK(QueryNumber(engine, S("query fruits --fields geometry.border"), { S("geometry"), S("border"), S("height") }) == fruitsHeightEmpty);

        // Search inside MultiSelect and toggle filtered item via Enter.
        const auto* popupHeight = S("query fruits_flyout --fields geometry.border");
        const u64 height = QueryNumber(engine, popupHeight, { S("geometry"), S("border"), S("height") });
        DO(engine, "type __ms_search Date --wait");
        CHECK(height != UINT64_MAX && QueryNumber(engine, popupHeight, { S("geometry"), S("border"), S("height") }) == height);
        DO(engine, "key Enter --wait");
        CHECK(UI::MultiSelect::IsSelected(MultiAndTreeSelectApp::Multi, 4));
        CHECK(UI::MultiSelect::SelectionCount(MultiAndTreeSelectApp::Multi) == 4);

        // Select all & Clear inside flyout actions bar, then Escape closes and resets search text.
        DO(engine, "click __select_all --in fruits_flyout --wait");
        CHECK(UI::MultiSelect::SelectionCount(MultiAndTreeSelectApp::Multi) == 5);
        DO(engine, "key Escape --wait");
        DO(engine, "assert fruits.expanded == false");
        CHECK(SString_IsEmpty(UI::MultiSelect::SearchText(MultiAndTreeSelectApp::Multi)));

        // Removing a chip directly from the trigger removes that item without opening flyout.
        DO(engine, "click --path root/fruits/__chips/__chip:0/__remove --wait");
        CHECK(!UI::MultiSelect::IsSelected(MultiAndTreeSelectApp::Multi, 0));
        CHECK(UI::MultiSelect::SelectionCount(MultiAndTreeSelectApp::Multi) == 4);
        DO(engine, "assert fruits.expanded == false");

        // Trigger clear button clears all selections.
        DO(engine, "click __clear --in fruits --wait");
        CHECK(UI::MultiSelect::SelectionCount(MultiAndTreeSelectApp::Multi) == 0);

        // TreeSelect: open, SelectParents=false expands parent node 1 instead of closing.
        DO(engine, "click org --wait");
        DO(engine, "assert org.expanded == true");
        DO(engine, "click __row:1 --in org_flyout --wait");
        DO(engine, "assert org.expanded == true");
        CHECK(UI::TreeSelect::IsExpanded(MultiAndTreeSelectApp::Tree, 1));
        CHECK(UI::TreeSelect::SelectedNodeID(MultiAndTreeSelectApp::Tree) == 0);

        // Search for leaf "UI": auto-expands ancestors Engineering -> Platform -> UI and selects on click.
        DO(engine, "type __ts_search UI --wait");
        DO(engine, "click __row:3 --in org_flyout --wait");
        CHECK(UI::TreeSelect::SelectedNodeID(MultiAndTreeSelectApp::Tree) == 3);
        DO(engine, "assert org.expanded == false");
        DO(engine, "assert org.selectedLabel == \"Engineering / Platform / UI\"");
        const u64 orgRight = QueryNumber(engine, S("query org --fields geometry.border"), { S("geometry"), S("border"), S("x") })
            + QueryNumber(engine, S("query org --fields geometry.border"), { S("geometry"), S("border"), S("width") });
        const u64 chevronRight = QueryNumber(engine, S("query --path root/org/__icon --fields geometry.border"), { S("geometry"), S("border"), S("x") })
            + QueryNumber(engine, S("query --path root/org/__icon --fields geometry.border"), { S("geometry"), S("border"), S("width") });
        CHECK(chevronRight <= orgRight);

        // Clearable resets selection.
        DO(engine, "click __clear --in org --wait");
        CHECK(UI::TreeSelect::SelectedNodeID(MultiAndTreeSelectApp::Tree) == 0);

        // Mid-frame StatePool release while both pickers are open does not crash or leak.
        UI::MultiSelect::Open(MultiAndTreeSelectApp::Multi);
        UI::TreeSelect::Open(MultiAndTreeSelectApp::Tree);
        DO(engine, "wait --frames 2");
        MultiAndTreeSelectApp::ReleaseMidFrame = true;
        DO(engine, "wait --frames 3");
        CHECK(!MultiAndTreeSelectApp::Alive);

        Close(app);
    }

    struct CommandPaletteFilterHeightApp
    {
        static inline UI::CommandPalette::State* Palette = nullptr;
        static inline UI::TextInput::State* BareClearable = nullptr;
        static inline bool ShowCloseButton = true;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Palette = UI::CommandPalette::MakeState();
            BareClearable = UI::TextInput::MakeState(64);
            ShowCloseButton = true;
            UI::CommandPalette::Open(Palette, 0);
        }

        static void Shutdown()
        {
            UI::CommandPalette::ReleaseState(Palette);
            UI::TextInput::ReleaseState(BareClearable);
        }

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(16)).Gap(8));
            TextInput::Build(S("bare_clearable"), BareClearable,
                TextInput::Options{}.Bare().Clearable().Width(SizePixels(240)).Border(Border(0, 0, 1, 0)));
            EndContainer();

            const bool tall = CommandPalette::CurrentPage(Palette) == 1;
            const u32 count = tall ? 20 : 2;
            ListView::RowInfo* rows = SArena_PushArray<ListView::RowInfo>(arena, count);
            for (u32 i = 0; i < count; ++i)
            {
                rows[i] = { .Key = i + 1, .Height = ListView::DefaultRowHeight(ComponentSize::Medium) };
            }

            CommandPalette::Params params = {};
            params.Rows = { rows, count };
            params.MaxHeightPx = 180;
            CommandPalette::Begin(S("palette"), Palette, params,
                    CommandPalette::Options{}.ShowCloseButton(ShowCloseButton));
            if (CommandPalette::AcceptsContent(Palette))
            {
                ListView::State* list = CommandPalette::List(Palette);
                for (i64 row = ListView::FirstVisibleRow(list); row < ListView::LastVisibleRow(list) && row < (i64)count; ++row)
                {
                    ListView::BeginRow(list, row);
                    Text(S("label"), SString_Literal(arena, S("Item")));
                    ListView::EndRow(list);
                }
            }
            CommandPalette::End(Palette);
        }
    };

    void CommandPaletteFilterHeightStable()
    {
        Session* app = OpenFor<CommandPaletteFilterHeightApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        DO(engine, "assert __cp_filter.layout.flexShrink == 0");
        const u64 filterHeight = QueryBorderDim(engine, S("__cp_filter"), S("height"));
        CHECK(filterHeight != UINT64_MAX && filterHeight > 0);

        UI::CommandPalette::DrillIn(CommandPaletteFilterHeightApp::Palette, 1);
        DO(engine, "wait --frames 2");
        CHECK(QueryBorderDim(engine, S("__cp_filter"), S("height")) == filterHeight);
        CHECK(QueryBorderDim(engine, S("__cp_content"), S("height")) == 180);

        CommandPaletteFilterHeightApp::ShowCloseButton = false;
        UI::CommandPalette::DrillOut(CommandPaletteFilterHeightApp::Palette);
        DO(engine, "wait --frames 2");
        CHECK(QueryBorderDim(engine, S("__cp_filter"), S("height")) == filterHeight);

        UI::CommandPalette::DrillIn(CommandPaletteFilterHeightApp::Palette, 1);
        DO(engine, "wait --frames 2");
        CHECK(QueryBorderDim(engine, S("__cp_filter"), S("height")) == filterHeight);

        UI::CommandPalette::Close(CommandPaletteFilterHeightApp::Palette);
        DO(engine, "wait --frames 2");
        CHECK(QueryBorderDim(engine, S("bare_clearable"), S("height")) == filterHeight);
        DO(engine, "type bare_clearable hello --wait");
        CHECK(QueryBorderDim(engine, S("bare_clearable"), S("height")) == filterHeight);

        Close(app);
    }

    struct PopupFocusRingApp
    {
        static constexpr const SChar* c_labels[] = { S("Alpha"), S("Beta") };
        static inline UI::DropdownMenu::State* Menu = nullptr;
        static inline UI::ComboBox::State* Combo = nullptr;
        static inline UI::MultiSelect::State* Multi = nullptr;
        static inline UI::TreeSelect::State* Tree = nullptr;
        static inline UI::CommandPalette::State* Palette = nullptr;
        static inline UI::TreeView::Node Nodes[2] = { { 1, 0, true }, { 2, 1, false } };
        static inline UI::ListView::RowInfo Rows[2] = { { .Key = 1, .Height = 28.0f, .Selectable = true }, { .Key = 2, .Height = 28.0f, .Selectable = true } };
        static inline bool AllowRing = false;
        static inline const SChar* FocusedName = nullptr;
        static inline bool FocusedSuppressed = false;

        static SString LabelAt(i64 index, void*) { return SString_FromCStr(UI::GetArena(), c_labels[index]); }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Menu = UI::DropdownMenu::MakeState();
            Combo = UI::ComboBox::MakeState();
            Multi = UI::MultiSelect::MakeState();
            Tree = UI::TreeSelect::MakeState();
            Palette = UI::CommandPalette::MakeState();
            AllowRing = FocusedSuppressed = false;
            FocusedName = nullptr;
        }

        static void Shutdown()
        {
            UI::DropdownMenu::ReleaseState(Menu);
            UI::ComboBox::ReleaseState(Combo);
            UI::MultiSelect::ReleaseState(Multi);
            UI::TreeSelect::ReleaseState(Tree);
            UI::CommandPalette::ReleaseState(Palette);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(16)).Gap(8));
            const UI::Button::Result menuBtn = UI::Button::Build(S("open_menu"), SString_Literal(frame, S("Menu")));
            if (menuBtn.Activated()) UI::DropdownMenu::Open(Menu);
            UI::ComboBox::BuildTrigger(S("combo"), Combo, { .ItemCount = 2, .LabelAt = LabelAt }, UI::ComboBox::TriggerOptions{}.Width(UI::SizePixels(180)));
            UI::MultiSelect::Build(S("multi"), Multi, { .ItemCount = 2, .LabelAt = LabelAt }, UI::MultiSelect::Options{}.Width(UI::SizePixels(180)));
            UI::TreeSelect::Build(S("tree"), Tree, { .Nodes = Nodes, .NodeCount = 2, .LabelAt = LabelAt }, UI::TreeSelect::Options{}.Width(UI::SizePixels(180)));
            if (UI::Button::Build(S("open_palette"), SString_Literal(frame, S("Palette"))).Activated()) UI::CommandPalette::Open(Palette);
            UI::EndContainer();

            UI::DropdownMenu::Options menuOpts = {};
            if (AllowRing) menuOpts.SuppressKeyboardFocusRing(false);
            UI::DropdownMenu::Begin(S("menu"), Menu, UI::DropdownMenu::Params::FromResult(menuBtn), menuOpts);
            UI::DropdownMenu::BuildItem(S("m1"), Menu, SString_Literal(frame, S("One")));
            UI::DropdownMenu::End(Menu);

            UI::ComboBox::Options comboOpts = {};
            if (AllowRing) comboOpts.SuppressKeyboardFocusRing(false);
            UI::ComboBox::Begin(S("combo_flyout"), Combo, comboOpts);
            for (i64 i = UI::ComboBox::FirstVisibleRow(Combo); i < UI::ComboBox::LastVisibleRow(Combo); ++i) UI::ComboBox::BuildItem(Combo, i, LabelAt(i, nullptr));
            UI::ComboBox::End(Combo);

            UI::CommandPalette::Options paletteOpts = {};
            if (AllowRing) paletteOpts.SuppressKeyboardFocusRing(false);
            UI::CommandPalette::Begin(S("palette"), Palette, { .Rows = { Rows, 2 } }, paletteOpts);
            if (UI::CommandPalette::AcceptsContent(Palette))
            {
                UI::ListView::State* list = UI::CommandPalette::List(Palette);
                for (i64 i = 0; i < UI::ListView::VisibleRowCount(list); ++i)
                {
                    const i64 row = UI::ListView::VisibleRowIndex(list, i);
                    UI::ListView::BeginRow(list, row);
                    UI::Text(S("label"), LabelAt(row, nullptr));
                    UI::ListView::EndRow(list);
                }
            }
            UI::CommandPalette::End(Palette);

            const UI::KeyboardFocusInfo focus = UI::GetKeyboardFocus();
            const UI::Element* target = focus.TargetID.IsValid() ? UI::GetElement(focus.TargetID) : nullptr;
            FocusedName = target ? UI::GetElementIDText(target->ID) : nullptr;
            FocusedSuppressed = target && target->Behavior.SuppressKeyboardFocusRing;
        }
    };

    void PopupFocusRingsSuppressedByDefault()
    {
        Session* app = OpenFor<PopupFocusRingApp>({ 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        auto CheckPopup = [&](const SChar* openCmd, const SChar* expectedID, bool supportsOptIn)
        {
            Do(engine, openCmd, __LINE__);
            CHECK(PopupFocusRingApp::FocusedName && !SStr_Compare(PopupFocusRingApp::FocusedName, expectedID));
            CHECK(PopupFocusRingApp::FocusedSuppressed);
            if (supportsOptIn)
            {
                PopupFocusRingApp::AllowRing = true;
                DO(engine, "wait --frames 2");
                CHECK(PopupFocusRingApp::FocusedName && !SStr_Compare(PopupFocusRingApp::FocusedName, expectedID));
                CHECK(!PopupFocusRingApp::FocusedSuppressed);
                PopupFocusRingApp::AllowRing = false;
            }
            DO(engine, "key escape --wait");
        };

        CheckPopup(S("click open_menu --wait"), S("__dm_content"), true);
        CheckPopup(S("click combo --wait"), S("__lv_scroll_content"), true);
        CheckPopup(S("click multi --wait"), S("__lv_scroll_content"), false);
        CheckPopup(S("click tree --wait"), S("__tv_scroll_content"), false);
        UI::TreeSelect::Close(PopupFocusRingApp::Tree);
        DO(engine, "wait --frames 2");
        DO(engine, "click open_palette --wait");
        const u64 filterX = QueryNumber(engine, S("query __cp_filter --fields geometry.border"), { S("geometry"), S("border"), S("x") })
            + QueryNumber(engine, S("query __cp_filter --fields geometry.border"), { S("geometry"), S("border"), S("width") }) / 2;
        const u64 filterBottom = QueryNumber(engine, S("query __cp_filter --fields geometry.border"), { S("geometry"), S("border"), S("y") })
            + QueryNumber(engine, S("query __cp_filter --fields geometry.border"), { S("geometry"), S("border"), S("height") }) - 1;
        auto SampleFilterEdge = [&]()
        {
            SChar cmd[64];
            SStr_Format(cmd, S("ink --at %llu,%llu"), (unsigned long long)filterX, (unsigned long long)filterBottom);
            const Json::Value* c = Json::Get(Automation::Result(Automation::Run(engine, cmd)), S("color"));
            u64 h = 0;
            for (const SChar* s = c && Json::IsString(c) ? Json::AsString(c) : S(""); *s; ++s) h = h * 31 + (u64)*s;
            return h;
        };
        const u64 suppressedEdge = SampleFilterEdge();
        PopupFocusRingApp::AllowRing = true;
        DO(engine, "wait --frames 2");
        const u64 focusedEdge = SampleFilterEdge();
        CHECK(suppressedEdge != focusedEdge);
        PopupFocusRingApp::AllowRing = false;
        DO(engine, "wait --frames 2");
        CHECK(SampleFilterEdge() == suppressedEdge);
        CheckPopup(S("key tab --wait"), S("__lv_scroll_content"), true);

        Close(app);
    }

    struct FieldSurfaceBareShadowApp
    {
        static inline UI::TextInput::State* OutlinedInput = nullptr;
        static inline UI::TextInput::State* TransparentInput = nullptr;
        static inline UI::TextEditor::State* BareEditor = nullptr;
        static inline UI::TagInput::State* BareTags = nullptr;
        static inline bool OptionsMergeOk = false;
        static inline bool ElementStylesOk = false;
        static inline Color BareEditorBorder = {};
        static inline Color BareTagsBorder = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            OutlinedInput = UI::TextInput::MakeState(64);
            TransparentInput = UI::TextInput::MakeState(64);
            BareEditor = UI::TextEditor::MakeState(256);
            BareTags = UI::TagInput::MakeState(8, 32);
            OptionsMergeOk = false;
            ElementStylesOk = false;
            BareEditorBorder = {};
            BareTagsBorder = {};
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(OutlinedInput);
            UI::TextInput::ReleaseState(TransparentInput);
            UI::TextEditor::ReleaseState(BareEditor);
            UI::TagInput::ReleaseState(BareTags);
        }

        static void Build()
        {
            const UI::Theme::ElevationShadow ctrlShadow = UI::Theme::Shadow(UI::Theme::Elevation::Control);
            const UI::ElementOptions opaqueDefaults = UI::ElementOptions{}
                                                          .BackgroundColor(Color(0x222229))
                                                          .BoxShadow(ctrlShadow);
            const UI::ElementOptions frostDefaults = UI::ElementOptions{}
                                                         .BackgroundColor(Color(0x1c1c23))
                                                         .Frost()
                                                         .BoxShadow(ctrlShadow);

            const UI::ElementOptions transparentMerged = UI::ElementOptions{}.BackgroundColor(Color{}).WithDefaults(opaqueDefaults);
            const UI::ElementOptions translucentMerged =
                UI::ElementOptions{}.BackgroundColor(Color(255, 255, 255, 40)).WithDefaults(opaqueDefaults);
            const UI::ElementOptions explicitShadowMerged =
                UI::ElementOptions{}.BackgroundColor(Color{}).BoxShadow(ctrlShadow).WithDefaults(opaqueDefaults);
            const UI::ElementOptions frostMerged = UI::ElementOptions{}.BackgroundColor(Color{}).WithDefaults(frostDefaults);
            const UI::ElementOptions opaqueMerged = UI::ElementOptions{}.WithDefaults(opaqueDefaults);

            OptionsMergeOk = !transparentMerged.Style.Shadow.Set
                && !translucentMerged.Style.Shadow.Set
                && explicitShadowMerged.Style.Shadow.Set
                && frostMerged.Style.Shadow.Set
                && opaqueMerged.Style.Shadow.Set;

            SArena* frame = UI::GetArena();
            const UI::Element* sec = nullptr;
            const UI::Element* outlined = nullptr;
            const UI::Element* transparent = nullptr;
            const UI::Element* bareEd = nullptr;
            const UI::Element* bareTg = nullptr;

            UI::BeginContainer(S("root"),
                UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizeFill())
                    .Column()
                    .Padding(UI::Padding(16))
                    .Gap(12)
                    .BackgroundColor(Color(200, 200, 200, 255)));
            {
                sec = UI::Button::Build(S("sec_btn"), SString_Literal(frame, S("Action")), UI::Button::Options{}.Secondary()).Box;
                outlined = UI::TextInput::Build(S("outlined_input"), OutlinedInput, UI::TextInput::Options{}.Width(UI::SizePixels(180))).Box;
                transparent = UI::TextInput::Build(S("transparent_input"), TransparentInput,
                    UI::TextInput::Options{}.Width(UI::SizePixels(180)).BackgroundColor(Color{}).Border(UI::Border(0)))
                                  .Box;
                bareEd = UI::TextEditor::Build(S("bare_editor"), BareEditor,
                    UI::TextEditor::Options{}.Bare().Width(UI::SizePixels(180)).Height(UI::SizePixels(44)))
                             .Box;
                bareTg = UI::TagInput::Build(S("bare_tags"), BareTags,
                    UI::TagInput::Options{}.Bare().Width(UI::SizePixels(180)))
                             .Box;

                UI::BeginContainer(S("shadow_cutout"),
                    UI::ElementOptions{}
                        .Width(UI::SizePixels(100))
                        .Height(UI::SizePixels(40))
                        .BackgroundColor(Color{})
                        .BorderRadius(UI::BorderRadius(6))
                        .BoxShadow(Renderer::ShadowStyle{ Color(0, 0, 0, 200), 8.0f, 0.0f, 4.0f, 0.0f }));
                UI::EndContainer();
            }
            UI::EndContainer();

            const Color surfaceControl = UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceControl);
            const bool expectControlShadow = surfaceControl.A == 255;
            ElementStylesOk = sec && outlined && transparent && bareEd && bareTg
                && sec->Style.BackgroundColor == surfaceControl && sec->Style.HasShadow == expectControlShadow
                && outlined->Style.BackgroundColor == surfaceControl && outlined->Style.HasShadow == expectControlShadow
                && transparent->Style.BackgroundColor.A == 0 && !transparent->Style.HasShadow
                && bareEd->Style.BackgroundColor.A == 0 && !bareEd->Style.HasShadow
                && bareTg->Style.BackgroundColor.A == 0 && !bareTg->Style.HasShadow;

            if (bareEd) BareEditorBorder = bareEd->Style.BorderColor;
            if (bareTg) BareTagsBorder = bareTg->Style.BorderColor;
        }
    };

    void FieldSurfaceBareAndShadowCutout()
    {
        Session* app = OpenFor<FieldSurfaceBareShadowApp>({ 400, 360 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        CHECK(FieldSurfaceBareShadowApp::OptionsMergeOk);
        CHECK(FieldSurfaceBareShadowApp::ElementStylesOk);
        CHECK(FieldSurfaceBareShadowApp::BareEditorBorder.A == 0);
        CHECK(FieldSurfaceBareShadowApp::BareTagsBorder.A == 0);

        DO(engine, "click bare_editor --wait");
        CHECK(FieldSurfaceBareShadowApp::BareEditorBorder.A == 0);
        DO(engine, "click bare_tags --wait");
        CHECK(FieldSurfaceBareShadowApp::BareTagsBorder.A == 0);

        const u64 sx = QueryNumber(engine, S("query shadow_cutout --fields geometry.border"), { S("geometry"), S("border"), S("x") });
        const u64 sy = QueryNumber(engine, S("query shadow_cutout --fields geometry.border"), { S("geometry"), S("border"), S("y") });
        const u64 sw = QueryNumber(engine, S("query shadow_cutout --fields geometry.border"), { S("geometry"), S("border"), S("width") });
        const u64 sh = QueryNumber(engine, S("query shadow_cutout --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        {
            const SArenaTemp readArena = SArena_BeginScratch();
            const Image::Pixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 400, 360 }, readArena.Arena);
            auto sampleR = [&](u64 x, u64 y) { return frame.Data[y * frame.Stride + x * 4 + 2]; };
            const u8 interior = sampleR(sx + sw / 2, sy + sh / 2);
            const u8 outsideShadow = sampleR(sx + sw / 2, sy + sh + 3);
            CHECK(interior >= 198 && interior <= 202);
            CHECK(outsideShadow < 170);
            SArena_EndScratch(readArena);
        }

        DO(engine, "prefer theme light --wait");
        CHECK(FieldSurfaceBareShadowApp::ElementStylesOk);

        Close(app);
    }

    struct EmphasizedControlChromeApp
    {
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Padding(UI::Padding(24)).Gap(16));
            {
                UI::Button::Build(S("primary"), SString_Literal(frame, S("Primary")), UI::Button::Options{}.Primary().Width(UI::SizePixels(120)));
                UI::Button::Build(S("danger"), SString_Literal(frame, S("Delete")), UI::Button::Options{}.Danger().Width(UI::SizePixels(120)));
                UI::Button::Build(S("ghost"), SString_Literal(frame, S("Ghost")), UI::Button::Options{}.Ghost().Width(UI::SizePixels(120)));
                UI::Toggle::Build(S("toggle_on"), true, SString_Literal(frame, S("On")));
            }
            UI::EndContainer();
        }
    };

    void EmphasizedControlChrome()
    {
        Session* app = OpenFor<EmphasizedControlChromeApp>({ 560, 160 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "prefer motion reduced --wait");
        DO(engine, "prefer theme dark --wait");

        auto lumaAt = [](const Image::Pixels& frame, u64 x, u64 y) {
            const u8* px = frame.Data + y * frame.Stride + x * 4;
            return (i32)px[0] + (i32)px[1] + (i32)px[2];
        };

        auto boxOf = [&](const SChar* query) {
            struct Box { u64 X, Y, W, H; };
            return Box{
                QueryNumber(engine, query, { S("geometry"), S("border"), S("x") }),
                QueryNumber(engine, query, { S("geometry"), S("border"), S("y") }),
                QueryNumber(engine, query, { S("geometry"), S("border"), S("width") }),
                QueryNumber(engine, query, { S("geometry"), S("border"), S("height") }),
            };
        };

        const auto pBox = boxOf(S("query primary --fields geometry.border"));
        const auto dBox = boxOf(S("query danger --fields geometry.border"));
        const auto tBox = boxOf(S("query --path root/toggle_on/__toggle_track --fields geometry.border"));

        auto withFrame = [&](auto&& fn) {
            const SArenaTemp readArena = SArena_BeginScratch();
            fn(Host::Offscreen::ReadFrame(app->Host, { 0, 0, 560, 160 }, readArena.Arena));
            SArena_EndScratch(readArena);
        };

        // Dark mode: Neutral Primary (#ececf0) top rim + Danger (#b5333c) border & top rim.
        i32 pRestMid = 0, dRestMid = 0, dRestEdge = 0, dtRest = 0;
        withFrame([&](const Image::Pixels& frame) {
            pRestMid = lumaAt(frame, pBox.X + 12, pBox.Y + pBox.H / 2);
            CHECK(lumaAt(frame, pBox.X + pBox.W / 2, pBox.Y + 1) > pRestMid + 15);
            dRestMid = lumaAt(frame, dBox.X + 12, dBox.Y + dBox.H / 2);
            dRestEdge = lumaAt(frame, dBox.X + dBox.W / 2, dBox.Y);
            CHECK(dRestEdge > dRestMid + 20);
            CHECK(lumaAt(frame, dBox.X + dBox.W / 2, dBox.Y + 1) > dRestMid + 30);
            dtRest = lumaAt(frame, tBox.X + 6, tBox.Y + tBox.H / 2);
        });

        DO(engine, "hover primary --wait");
        withFrame([&](const Image::Pixels& frame) { CHECK(lumaAt(frame, pBox.X + 12, pBox.Y + pBox.H / 2) < pRestMid - 30); });

        DO(engine, "hover danger --wait");
        withFrame([&](const Image::Pixels& frame) {
            CHECK(lumaAt(frame, dBox.X + 12, dBox.Y + dBox.H / 2) > dRestMid + 15);
            CHECK(lumaAt(frame, dBox.X + dBox.W / 2, dBox.Y) > dRestEdge + 25);
        });

        DO(engine, "hover toggle_on --wait");
        withFrame([&](const Image::Pixels& frame) { CHECK(lumaAt(frame, tBox.X + 6, tBox.Y + tBox.H / 2) < dtRest - 20); });

        // Light mode: Neutral Primary (#1c1c21) & Danger (#b52d36) framing borders, top rims, and hover lift.
        DO(engine, "hover ghost --wait");
        DO(engine, "prefer theme light --wait");
        i32 lpRestMid = 0, ltRest = 0;
        withFrame([&](const Image::Pixels& frame) {
            lpRestMid = lumaAt(frame, pBox.X + 12, pBox.Y + pBox.H / 2);
            CHECK(lumaAt(frame, pBox.X + pBox.W / 2, pBox.Y + 1) > lpRestMid + 40);
            const i32 ldRestMid = lumaAt(frame, dBox.X + 12, dBox.Y + dBox.H / 2);
            CHECK(lumaAt(frame, dBox.X + dBox.W / 2, dBox.Y) < ldRestMid - 10);
            CHECK(lumaAt(frame, dBox.X + dBox.W / 2, dBox.Y + 1) > ldRestMid + 40);
            ltRest = lumaAt(frame, tBox.X + 6, tBox.Y + tBox.H / 2);
        });

        DO(engine, "hover primary --wait");
        withFrame([&](const Image::Pixels& frame) { CHECK(lumaAt(frame, pBox.X + 12, pBox.Y + pBox.H / 2) > lpRestMid + 30); });

        DO(engine, "hover toggle_on --wait");
        withFrame([&](const Image::Pixels& frame) { CHECK(lumaAt(frame, tBox.X + 6, tBox.Y + tBox.H / 2) > ltRest + 20); });

        Close(app);
    }

    struct EditorGapsGutterScrollApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline Rect32 LeftEdgeLane = {};
        static inline Rect32 LeftEdgeBand = {};
        static inline Rect32 BeforeNumLane = {};
        static inline Rect32 AfterNumLane = {};
        static inline Rect32 Line0Rect = {};
        static inline Rect32 Line1Rect = {};
        static inline Rect32 Line2Rect = {};
        static inline Rect32 Line9Rect = {};
        static inline i32 Bnd0 = 0;
        static inline i32 BndEnd = 0;
        static inline u32 DrawCalls = 0;
        static inline u32 DrawOrderMask = 0;
        static inline bool ShowLineNumbers = true;
        static inline bool OnlyLeftEdge = false;
        static inline bool OnlyBeforeNum = false;
        static inline bool PinOutOfRangeScroll = false;
        static inline bool Wrap = false;
        static inline Opt<Rect32> Anchor = {};
        static inline Opt<u32> Hit = {};

        static void DrawLeftEdge(void*, const UI::TextEditor::GutterDrawContext& ctx)
        {
            LeftEdgeLane = ctx.LaneRect;
            LeftEdgeBand = ctx.BandRect;
            Renderer::FillRect(ctx.LaneRect, Color(16, 192, 64, 255));
            DrawOrderMask = (DrawOrderMask << 4) | 1u;
            DrawCalls++;
        }

        static void DrawBeforeNum(void*, const UI::TextEditor::GutterDrawContext& ctx)
        {
            BeforeNumLane = ctx.LaneRect;
            DrawOrderMask = (DrawOrderMask << 4) | 2u;
            DrawCalls++;
        }

        static void DrawAfterNum(void*, const UI::TextEditor::GutterDrawContext& ctx)
        {
            AfterNumLane = ctx.LaneRect;
            Line0Rect = ctx.LineRect(0);
            Line1Rect = ctx.LineRect(1);
            Line2Rect = ctx.LineRect(2);
            Line9Rect = ctx.LineRect(9);
            Bnd0 = ctx.BoundaryY(0);
            BndEnd = ctx.BoundaryY(ctx.LineCount);
            DrawOrderMask = (DrawOrderMask << 4) | 3u;
            DrawCalls++;
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Editor = UI::TextEditor::MakeState(1024);
            const SChar* text = S(
                "line0_with_a_very_long_horizontal_tail_that_exceeds_the_editor_viewport_width_by_far\n"
                "line1\nline2\nline3\nline4\nline5\nline6\nline7\nline8\nline9");
            UI::TextEditor::SetText(Editor, text, SStr_Length(text));
            LeftEdgeLane = {};
            LeftEdgeBand = {};
            BeforeNumLane = {};
            AfterNumLane = {};
            Line0Rect = {};
            Line1Rect = {};
            Line2Rect = {};
            Line9Rect = {};
            Bnd0 = 0;
            BndEnd = 0;
            DrawCalls = 0;
            DrawOrderMask = 0;
            ShowLineNumbers = true;
            OnlyLeftEdge = false;
            OnlyBeforeNum = false;
            PinOutOfRangeScroll = false;
            Wrap = false;
        }

        static void Shutdown()
        {
            UI::TextEditor::ReleaseState(Editor);
            Editor = nullptr;
        }

        static void Build()
        {
            const UI::TextEditor::LineGap gaps[] = {
                { 0, 1, Color(40, 40, 40, 255) },
                { 2, 2, Color(50, 50, 50, 255) },
                { 10, 1, Color(60, 60, 60, 255) },
            };
            const UI::TextEditor::GutterColumn allCols[] = {
                { UI::TextEditor::GutterSide::BeforeNumbers, 10, 4, DrawBeforeNum, nullptr },
                { UI::TextEditor::GutterSide::AfterNumbers, 8, 6, DrawAfterNum, nullptr },
                { UI::TextEditor::GutterSide::LeftEdge, 0, 0, DrawLeftEdge, nullptr },
            };
            const UI::TextEditor::GutterColumn leftOnly[] = {
                { UI::TextEditor::GutterSide::LeftEdge, 0, 0, DrawLeftEdge, nullptr },
            };
            const UI::TextEditor::GutterColumn beforeOnly[] = {
                { UI::TextEditor::GutterSide::BeforeNumbers, 10, 12, DrawBeforeNum, nullptr },
                { UI::TextEditor::GutterSide::LeftEdge, 0, 0, DrawLeftEdge, nullptr },
            };
            const UI::TextEditor::GutterColumn* cols = OnlyLeftEdge ? leftOnly : (OnlyBeforeNum ? beforeOnly : allCols);
            const u32 colCount = OnlyLeftEdge ? 1u : (OnlyBeforeNum ? 2u : 3u);

            DrawOrderMask = 0;
            if (PinOutOfRangeScroll) UI::TextEditor::SetScroll(Editor, 99999.0f, 99999.0f);

            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Overflow(UI::Overflow::Scroll));
            UI::TextEditor::Build(S("ed"), Editor,
                UI::TextEditor::Options{}
                    .FlexShrink(0)
                    .Width(UI::SizePixels(360))
                    .Height(UI::SizePixels(120))
                    .WrapText(Wrap)
                    .LineNumbers(ShowLineNumbers)
                    .GutterPadding(4, 4)
                    .HideScrollbar(true)
                    .ScrollPastEnd(false)
                    .LineGaps(gaps, 3)
                    .GutterColumns(cols, colCount));
            Anchor = UI::TextEditor::CaretRect(Editor, Wrap ? 62 : 18);
            if (Anchor)
            {
                const i32 y = Anchor->Bottom - 3;
                Hit = UI::TextEditor::OffsetAtPoint(Editor, { Anchor->Left, y });
                if (!Wrap && !OnlyLeftEdge)
                {
                    CHECK(!UI::TextEditor::OffsetAtPoint(Editor, { BeforeNumLane.Left, y }));
                    CHECK(!UI::TextEditor::OffsetAtPoint(Editor, { Anchor->Left, Anchor->Top - 2 }));
                }
                CHECK(!UI::TextEditor::CaretRect(Editor, UINT32_MAX));
            }
            UI::BeginContainer(S("tail"), UI::ElementOptions{}.Height(UI::SizePixels(200)).FlexShrink(0));
            UI::EndContainer();
            UI::EndContainer();

            if (PinOutOfRangeScroll) UI::TextEditor::SetScroll(Editor, 99999.0f, 99999.0f);
        }
    };

    void TextEditorLineGapsGutterColumnsAndScroll()
    {
        {
            const SArenaTemp scratch = SArena_BeginScratch();
            UI::TextCore::Layout fakeLayout = {};
            UI::TextCore::Line lines[4] = {};
            for (u32 i = 0; i < 4; i++) { lines[i].ParagraphIndex = i; lines[i].HardBreak = 1; }
            fakeLayout.Lines = lines;
            fakeLayout.LineCount = 4;
            fakeLayout.ParagraphCount = 4;
            fakeLayout.LineHeight = 20.0f;

            const UI::TextCore::LineMap idMap = UI::TextCore::BuildLineMap(scratch.Arena, &fakeLayout);
            CHECK(idMap.IsIdentity() && idMap.TotalRows() == 4);
            CHECK(UI::TextCore::VisualRowOfLine(idMap, 2) == 2);

            const UI::TextLineGap gaps[] = { { 2, 3, {} }, { 0, 1, {} }, { 4, 2, {} } };
            const UI::TextCore::LineMap gapMap = UI::TextCore::BuildLineMap(scratch.Arena, &fakeLayout, gaps, 3);
            CHECK(!gapMap.IsIdentity() && gapMap.GapCount == 3 && gapMap.TotalGapRows == 6 && gapMap.TotalRows() == 10);
            CHECK(UI::TextCore::VisualRowOfLine(gapMap, 0) == 1);
            CHECK(UI::TextCore::VisualRowOfLine(gapMap, 1) == 2);
            CHECK(UI::TextCore::VisualRowOfLine(gapMap, 2) == 6);
            CHECK(UI::TextCore::VisualRowOfLine(gapMap, 3) == 7);

            const UI::TextCore::LineHit hitAbove = UI::TextCore::LineAtVisualRow(gapMap, -1, 4);
            CHECK(!hitAbove.InGap && hitAbove.BeforeFirst && hitAbove.WrappedLine == 0);
            const UI::TextCore::LineHit hitGap0 = UI::TextCore::LineAtVisualRow(gapMap, 0, 4);
            CHECK(hitGap0.InGap && hitGap0.BeforeFirst && hitGap0.WrappedLine == 0);
            const UI::TextCore::LineHit hitLine2 = UI::TextCore::LineAtVisualRow(gapMap, 6, 4);
            CHECK(!hitLine2.InGap && !hitLine2.BeforeFirst && hitLine2.WrappedLine == 2);
            const UI::TextCore::LineHit hitMidGap = UI::TextCore::LineAtVisualRow(gapMap, 4, 4);
            CHECK(hitMidGap.InGap && !hitMidGap.BeforeFirst && hitMidGap.WrappedLine == 1);
            const UI::TextCore::LineHit hitTrailGap = UI::TextCore::LineAtVisualRow(gapMap, 8, 4);
            CHECK(hitTrailGap.InGap && !hitTrailGap.BeforeFirst && hitTrailGap.WrappedLine == 3);
            const UI::TextCore::LineHit hitPastEnd = UI::TextCore::LineAtVisualRow(gapMap, 10, 4);
            CHECK(!hitPastEnd.InGap && !hitPastEnd.BeforeFirst && hitPastEnd.WrappedLine == 3);

            u32 visFirst = 0, visLast = 0;
            UI::TextCore::VisibleLineRange(gapMap, 2, 7, 4, &visFirst, &visLast);
            CHECK(visFirst == 1 && visLast == 3);
            SArena_EndScratch(scratch);
        }

        Session* app = OpenFor<EditorGapsGutterScrollApp>({ 480, 240 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");
        DO(engine, "assert ed.lineGaps == 3");
        DO(engine, "assert ed.gutterColumns == 3");
        DO(engine, "assert ed.lineNumbers == true");

        const UI::TextEditor::ViewportInfo vp0 = UI::TextEditor::Viewport(EditorGapsGutterScrollApp::Editor);
        CHECK(vp0.TotalVisualRows == 14);
        CHECK(vp0.LineHeight > 0.0f);
        CHECK(vp0.ContentHeight >= vp0.LineHeight * 13.5f);
        CHECK(EditorGapsGutterScrollApp::DrawCalls >= 3);
        CHECK(EditorGapsGutterScrollApp::DrawOrderMask == 0x123u);
        CHECK(EditorGapsGutterScrollApp::LeftEdgeLane.Left <= EditorGapsGutterScrollApp::BeforeNumLane.Left);
        CHECK(EditorGapsGutterScrollApp::LeftEdgeBand.Right == EditorGapsGutterScrollApp::LeftEdgeLane.Right);
        CHECK(EditorGapsGutterScrollApp::BeforeNumLane.Right < EditorGapsGutterScrollApp::AfterNumLane.Left);
        CHECK(EditorGapsGutterScrollApp::AfterNumLane.Right - EditorGapsGutterScrollApp::AfterNumLane.Left == 8);
        CHECK(EditorGapsGutterScrollApp::Bnd0 == EditorGapsGutterScrollApp::Line0Rect.Top);
        const auto anchor = EditorGapsGutterScrollApp::Anchor;
        CHECK(anchor && anchor->Top == EditorGapsGutterScrollApp::Line0Rect.Top);
        CHECK(anchor->Left > EditorGapsGutterScrollApp::AfterNumLane.Right);
        CHECK(EditorGapsGutterScrollApp::Hit.Or(UINT32_MAX) == 18);
        CHECK(EditorGapsGutterScrollApp::Line2Rect.Top > EditorGapsGutterScrollApp::Line1Rect.Bottom);
        const i32 trailGapPx = EditorGapsGutterScrollApp::BndEnd - EditorGapsGutterScrollApp::Line9Rect.Bottom;
        CHECK(trailGapPx >= (i32)floorf(vp0.LineHeight) && trailGapPx <= (i32)ceilf(vp0.LineHeight));

        // Scroll to a fractional row offset (ScrollOffsetY > 0) and verify the gutter fill reaches the bottom without a strip.
        UI::TextEditor::SetScrollY(EditorGapsGutterScrollApp::Editor, vp0.LineHeight * 1.5f);
        DO(engine, "wait --frames 2");
        const UI::TextEditor::ViewportInfo vpFrac = UI::TextEditor::Viewport(EditorGapsGutterScrollApp::Editor);
        CHECK(vpFrac.ScrollOffsetY > 1.0f);
        {
            const i32 probeX = EditorGapsGutterScrollApp::LeftEdgeLane.Left + 3;
            const i32 probeY = EditorGapsGutterScrollApp::LeftEdgeLane.Bottom - (i32)ceilf(vpFrac.ScrollOffsetY) - 2;
            SChar cmd[64] = {};
            SStr_Format(cmd, S("ink --at %d,%d"), probeX, probeY);
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(engine, cmd)), S("color"));
            CHECK(color && Json::IsString(color) && SStr_Compare(Json::AsString(color), S("#10c040ff")) == 0);
        }

        // Small (< 0.25px) vertical scroll adjustments and horizontal scrolling apply accurately.
        const f32 smallTarget = vpFrac.ScrollY + 0.15f;
        UI::TextEditor::SetScroll(EditorGapsGutterScrollApp::Editor, smallTarget, 60.0f);
        DO(engine, "wait --frames 2");
        const UI::TextEditor::ViewportInfo vpSmall = UI::TextEditor::Viewport(EditorGapsGutterScrollApp::Editor);
        CHECK(fabsf(vpSmall.ScrollY - smallTarget) < 0.05f);
        CHECK(fabsf(vpSmall.ScrollX - 60.0f) < 0.5f);
        const auto scrolled = EditorGapsGutterScrollApp::Anchor;
        CHECK(scrolled && scrolled->Left == anchor->Left - 60);
        CHECK(abs(scrolled->Top - anchor->Top + (i32)roundf(vpSmall.ScrollY)) <= 1);
        CHECK(EditorGapsGutterScrollApp::Hit.Or(UINT32_MAX) == 18);

        // Clamped out-of-range SetScroll called every frame must settle cleanly without an infinite redraw loop.
        EditorGapsGutterScrollApp::PinOutOfRangeScroll = true;
        DO(engine, "wait --max-frames 8");
        const UI::TextEditor::ViewportInfo vpMax = UI::TextEditor::Viewport(EditorGapsGutterScrollApp::Editor);
        CHECK(vpMax.ScrollY > vpFrac.ScrollY && vpMax.ScrollY <= vpMax.ContentHeight);
        CHECK(vpMax.ScrollX > 0.0f);
        EditorGapsGutterScrollApp::PinOutOfRangeScroll = false;

        // BeforeNumbers without LineNumbers or AfterNumbers must not add a stray trailing Gap.
        EditorGapsGutterScrollApp::ShowLineNumbers = false;
        EditorGapsGutterScrollApp::OnlyBeforeNum = true;
        DO(engine, "wait --frames 2");
        CHECK(EditorGapsGutterScrollApp::LeftEdgeBand.Right - EditorGapsGutterScrollApp::BeforeNumLane.Right == 4);

        // LeftEdge with Width == 0 and no dedicated gutter columns stays clipped to left padding, not the text area.
        EditorGapsGutterScrollApp::OnlyBeforeNum = false;
        EditorGapsGutterScrollApp::OnlyLeftEdge = true;
        DO(engine, "wait --frames 2");
        CHECK(EditorGapsGutterScrollApp::LeftEdgeLane.Right < 40);
        {
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(engine, S("ink --at 120,40"))), S("color"));
            CHECK(!color || !Json::IsString(color) || SStr_Compare(Json::AsString(color), S("#10c040ff")) != 0);
        }

        UI::TextEditor::SetScroll(EditorGapsGutterScrollApp::Editor, 0.0f, 0.0f);
        DO(engine, "wait --frames 2");
        CHECK(UI::TextEditor::Viewport(EditorGapsGutterScrollApp::Editor).ScrollY < 0.5f);
        CHECK(UI::TextEditor::Viewport(EditorGapsGutterScrollApp::Editor).ScrollX < 0.5f);

        EditorGapsGutterScrollApp::Wrap = true;
        DO(engine, "wait --frames 3");
        CHECK(EditorGapsGutterScrollApp::Anchor && EditorGapsGutterScrollApp::Anchor->Top > anchor->Top);
        CHECK(EditorGapsGutterScrollApp::Hit.Or(UINT32_MAX) == 62);
        const i32 wrappedTop = EditorGapsGutterScrollApp::Anchor->Top;
        DO(engine, "scroll root --by 0,12 --unit pixel --wait");
        DO(engine, "assert root.scroll.y == 12");
        DO(engine, "wait --frames 1");
        CHECK(EditorGapsGutterScrollApp::Anchor && EditorGapsGutterScrollApp::Anchor->Top == wrappedTop - 12);
        CHECK(EditorGapsGutterScrollApp::Hit.Or(UINT32_MAX) == 62);

        Close(app);
    }

    constexpr LoopTest::Case c_tests[] = {
        { "ClickAndActions", ClickAndActions },
        { "TypingAndClipboard", TypingAndClipboard },
        { "SubmenuDismissesInPlace", SubmenuDismissesInPlace },
        { "ReducedMotionSnaps", ReducedMotionSnaps },
        { "ModalReopensMidClose", ModalReopensMidClose },
        { "FlyoutReopensMidClose", FlyoutReopensMidClose },
        { "GridColumnResizeSticks", GridColumnResizeSticks },
        { "MultilineFieldScrolls", MultilineFieldScrolls },
        { "FlyoutAnchorFlipsWhenCramped", FlyoutAnchorFlipsWhenCramped },
        { "CustomAccent", CustomAccent },
        { "AccentedOverride", AccentedOverride },
        { "InvalidAppThemes", InvalidAppThemes },
        { "TypographyOverride", TypographyOverride },
        { "KeyBursts", KeyBursts },
        { "SpaceBurstStorage", SpaceBurstStorage },
        { "ComposedContent", ComposedContent },
        { "ComposedFields", ComposedFields },
        { "ComposedItems", ComposedItems },
        { "ImmediateDrag", ImmediateDrag },
        { "ThresholdDrag", ThresholdDrag },
        { "PointerLeavesWindow", PointerLeavesWindow },
        { "DropsLandOnTheDeepestTarget", DropsLandOnTheDeepestTarget },
        { "DropHoverFollowsTheDrag", DropHoverFollowsTheDrag },
        { "DropBlockedByModal", DropBlockedByModal },
        { "DropThroughTheEventQueue", DropThroughTheEventQueue },
        { "DropKindsFilterAndDynamicTarget", DropKindsFilterAndDynamicTarget },
        { "HotkeyRebinding", HotkeyRebinding },
        { "HotkeyCapture", HotkeyCapture },
        { "HotkeyDispatch", HotkeyDispatch },
        { "HotkeyPersistence", HotkeyPersistence },
        { "HotkeyBuiltinDefaults", HotkeyBuiltinDefaults },
        { "ManualClock", ManualClock },
        { "AnimationFollowsFrameTime", AnimationFollowsFrameTime },
        { "TaskCompletion", TaskCompletion },
        { "CssFlexLayout", CssFlexLayout },
        { "TextStyleInherits", TextStyleInherits },
        { "TextPartOptions", TextPartOptions },
        { "FontWeights", FontWeights },
        { "MaxLinesAndMultilineEllipsis", MaxLinesAndMultilineEllipsis },
        { "TypographyExtendedFeatures", TypographyExtendedFeatures },
        { "FontRegistryAndCacheInvalidation", FontRegistryAndCacheInvalidation },
        { "DecorationStyleAndFontFallback", DecorationStyleAndFontFallback },
        { "GridCellTextDefaults", GridCellTextDefaults },
        { "Enhancements", Enhancements },
        { "ClosedMenuBuildsNothing", ClosedMenuBuildsNothing },
        { "AppBarSpacerAndPerfScope", AppBarSpacerAndPerfScope },
        { "AgentTrialFixes", AgentTrialFixes },
        { "SemanticIconCatalog", SemanticIconCatalog },
        { "IconCatalogFamilies", IconCatalogFamilies },
        { "ImageIconResolution", ImageIconResolution },
        { "IconSizeIgnoresDisplayScale", IconSizeIgnoresDisplayScale },
        { "TaskCompletionWhileAnimating", TaskCompletionWhileAnimating },
        { "BackgroundWorkPerContext", BackgroundWorkPerContext },
        { "PropertyPaths", PropertyPaths },
        { "Conditions", Conditions },
        { "TargetErrors", TargetErrors },
        { "WaitReportsSettling", WaitReportsSettling },
        { "LoopingAnimationsDoNotBlockSettle", LoopingAnimationsDoNotBlockSettle },
        { "SpinnerRing", SpinnerRing },
        { "Resize", Resize },
        { "Prefer", Prefer },
        { "TimersFollowVirtualTime", TimersFollowVirtualTime },
        { "ClockMovesWithFrameTime", ClockMovesWithFrameTime },
        { "BuildDiagnosticsAreRead", BuildDiagnosticsAreRead },
        { "ListKeepsViewportWhileAway", ListKeepsViewportWhileAway },
        { "ListMaxScrollBeforeLayout", ListMaxScrollBeforeLayout },
        { "FitHeightListGrowsWithoutEmptyBottom", FitHeightListGrowsWithoutEmptyBottom },
        { "OffscreenHasNoWindow", OffscreenHasNoWindow },
        { "ContextIsolation", ContextIsolation },
        { "RandomInput", RandomInput },
        { "FeedbackHelpers", FeedbackHelpers },
        { "PasswordMasking", PasswordMasking },
        { "TextInputMutatedBetweenBeginAndEnd", TextInputMutatedBetweenBeginAndEnd },
        { "TextEditorLargeDocument", TextEditorLargeDocument },
        { "TextEditorStopsAtEnd", TextEditorStopsAtEnd },
        { "ColorClusterStaysCached", ColorClusterStaysCached },
        { "ShapeCacheFillsMidFrame", ShapeCacheFillsMidFrame },
        { "EllipseEdgesAndGradientAngles", EllipseEdgesAndGradientAngles },
        { "RoundedClipSplitAndOpaqueFill", RoundedClipSplitAndOpaqueFill },
        { "OutOfViewElements", OutOfViewElements },
        { "AbsoluteTextWrapsToRoom", AbsoluteTextWrapsToRoom },
        { "ElementPoolHoldsManyElements", ElementPoolHoldsManyElements },
        { "TreeExpandAllReachesUnseenNodes", TreeExpandAllReachesUnseenNodes },
        { "TreeSupportsArbitraryNodeOrder", TreeSupportsArbitraryNodeOrder },
        { "TreeDropsColumns", TreeDropsColumns },
        { "ComboBoxLosesTrigger", ComboBoxLosesTrigger },
        { "LargeDocumentHoldsFewArenas", LargeDocumentHoldsFewArenas },
        { "EditorKeepsItsFontAcrossLayouts", EditorKeepsItsFontAcrossLayouts },
        { "PreparedRangeOutlivesItsState", PreparedRangeOutlivesItsState },
        { "ReusedLinesFollowTheirParagraphs", ReusedLinesFollowTheirParagraphs },
        { "LayoutGrowsPastItsFirstReserve", LayoutGrowsPastItsFirstReserve },
        { "TruncatedLabelsKeepTheirShapes", TruncatedLabelsKeepTheirShapes },
        { "ChangingLabelsStayBounded", ChangingLabelsStayBounded },
        { "HiddenLabelsKeepTheirShapes", HiddenLabelsKeepTheirShapes },
        { "ListRowsRevision", ListRowsRevision },
        { "ListAnchorScroll", ListAnchorScroll },
        { "ToastStackAndLockedSheet", ToastStackAndLockedSheet },
        { "ToastWindowMarginsAndCustomItems", ToastWindowMarginsAndCustomItems },
        { "AccordionPresetAndStatusBar", AccordionPresetAndStatusBar },
        { "AccordionOwnedHeaders", AccordionOwnedHeaders },
        { "AccordionNestedFocusLeaves", AccordionNestedFocusLeaves },
        { "RailSwapsAtMidpoint", RailSwapsAtMidpoint },
        { "RailOutlineFollowsScroll", RailOutlineFollowsScroll },
        { "EngagedHoldsThroughPress", EngagedHoldsThroughPress },
        { "PointerGestures", PointerGestures },
        { "NewTabFollowsTabs", NewTabFollowsTabs },
        { "TabTearOutReportsOutside", TabTearOutReportsOutside },
        { "TabReorderUsesCurrentItems", TabReorderUsesCurrentItems },
        { "DraggedTabKeepsContentWhileScrolling", DraggedTabKeepsContentWhileScrolling },
        { "FocusScrollsIntoView", FocusScrollsIntoView },
        { "EmptyFocusScopeTabTerminates", EmptyFocusScopeTabTerminates },
        { "ScrollingBehaviour", ScrollingBehaviour },
        { "MenuTypeAhead", MenuTypeAhead },
        { "MenuStructure", MenuStructure },
        { "MenuBarKeyboard", MenuBarKeyboard },
        { "MenuPressDragRelease", MenuPressDragRelease },
        { "CollectionTypeAhead", CollectionTypeAhead },
        { "CustomScrollbar", CustomScrollbar },
        { "ScrollbarIgnoresPadding", ScrollbarIgnoresPadding },
        { "CollectionDragBursts", CollectionDragBursts },
        { "Collections", Collections },
        { "TablePageUpLandsOnFirstVisibleRow", TablePageUpLandsOnFirstVisibleRow },
        { "ReleaseBlockerRegressions", ReleaseBlockerRegressions },
        { "DiagnosticsFilterAndExplicitZero", DiagnosticsFilterAndExplicitZero },
        { "AgentDiagnosticsAndInteractiveQuery", AgentDiagnosticsAndInteractiveQuery },
        { "InputUseInBeginAndPaletteReseed", InputUseInBeginAndPaletteReseed },
        { "OverflowScrollSinglePassLayout", OverflowScrollSinglePassLayout },
        { "TouchpadGesturesAndMagnify", TouchpadGesturesAndMagnify },
        { "TouchGesturesAndTouchAction", TouchGesturesAndTouchAction },
        { "PerfCounts", PerfCounts },
        { "PerfStatesAndPools", PerfStatesAndPools },
        { "CustomComponentHelpers", CustomComponentHelpers },
        { "RichTextComponent", RichTextComponent },
        { "RichTextViewportCullingAndCaching", RichTextViewportCullingAndCaching },
        { "LiveFramePreview", LiveFramePreview },
        { "LiveFrameTransport", LiveFrameTransport },
        { "DesktopRequests", DesktopRequests },
        { "OverlayPrimitivesAndNativeHandle", OverlayPrimitivesAndNativeHandle },
        { "ImageCacheRecovery", ImageCacheRecovery },
        { "MaterialBackdropBounds", MaterialBackdropBounds },
        { "FlatAlphaFills", FlatAlphaFills },
        { "ImageDrawingAndLifetime", ImageDrawingAndLifetime },
        { "PixelSnappingAndQuadAA", PixelSnappingAndQuadAA },
        { "SameFrameReleaseAndMutation", SameFrameReleaseAndMutation },
        { "TextHighlightsAndSharedFlattening", TextHighlightsAndSharedFlattening },
        { "StrongIDsAndElementIDText", StrongIDsAndElementIDText },
        { "LineRectsTileWithoutOverlap", LineRectsTileWithoutOverlap },
        { "TextEditorReplaceRangeIsUndoable", TextEditorReplaceRangeIsUndoable },
        { "TextEditorEditDeltas", TextEditorEditDeltas },
        { "TextEditorLineGapsGutterColumnsAndScroll", TextEditorLineGapsGutterColumnsAndScroll },
        { "PinnedTabsBarAlignment", PinnedTabsBarAlignment },
        { "IconButtonUniformPaddingStaysSquare", IconButtonUniformPaddingStaysSquare },
        { "IconInkCentersVertically", IconInkCentersVertically },
        { "TextCapHeightCentersVertically", TextCapHeightCentersVertically },
        { "Phase1ControlsAndInputs", Phase1ControlsAndInputs },
        { "Phase1InteractiveAndLayout", Phase1InteractiveAndLayout },
        { "Phase2PickersAndDateRange", Phase2PickersAndDateRange },
        { "Phase2TabsToastAndEditorFind", Phase2TabsToastAndEditorFind },
        { "Phase3GridAndTable", Phase3GridAndTable },
        { "Phase3RadioSheetAndFindBar", Phase3RadioSheetAndFindBar },
        { "MidFrameStateRelease", MidFrameStateRelease },
        { "FormFieldAndFileDropZone", FormFieldAndFileDropZone },
        { "PaginationAndStepper", PaginationAndStepper },
        { "PickerVisibleRows", PickerVisibleRows },
        { "MultiSelectAndTreeSelect", MultiSelectAndTreeSelect },
        { "CommandPaletteFilterHeightStable", CommandPaletteFilterHeightStable },
        { "PopupFocusRingsSuppressedByDefault", PopupFocusRingsSuppressedByDefault },
        { "FieldSurfaceBareAndShadowCutout", FieldSurfaceBareAndShadowCutout },
        { "EmphasizedControlChrome", EmphasizedControlChrome },
        { "Options", RunOptionsTests },
    };
}

int main(int argc, char** argv)
{
    const char* only = nullptr;
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (!strcmp(argv[i], "--seed")) g_seed = strtoull(argv[i + 1], nullptr, 10);
        else if (!strcmp(argv[i], "--only")) only = argv[i + 1];
    }
    Host::InitializeProcess({ S("LoopUIUiTests"), nullptr, nullptr, true });
    const int result = LoopTest::RunCases(c_tests, (u32)(sizeof(c_tests) / sizeof(c_tests[0])), only);
    Host::ShutdownProcess();
    return result;
}
