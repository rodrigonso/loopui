#include "loopui/pch.h"
#include "harness/automation/automation.h"
#include "harness/platform.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/tasks/tasks.h"
#include "loopui/platform/windowing/windowing.h"
#include "loopui/runtime/offscreen_host.h"
#include "loopui/runtime/process.h"
#include "loopui/runtime/runtime.h"
#include "loopui/ui/components/accordion.h"
#include "loopui/ui/components/avatar.h"
#include "loopui/ui/components/badge.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/card.h"
#include "loopui/ui/components/slider.h"
#include "loopui/ui/components/spinner.h"
#include "loopui/ui/components/calendar.h"
#include "loopui/ui/components/collections/list_core.h"
#include "loopui/ui/components/collections/list_view.h"
#include "loopui/ui/components/collections/table_view.h"
#include "loopui/ui/components/collections/tree_view.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/flyouts/color_picker.h"
#include "loopui/ui/components/flyouts/dropdown_menu.h"
#include "loopui/ui/components/modal.h"
#include "loopui/ui/components/sheet.h"
#include "loopui/ui/components/tabs/tabs.h"
#include "loopui/ui/components/text/tag_input.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/text/text_editor.h"
#include "loopui/ui/components/text/text_input.h"
#include "loopui/ui/components/toast.h"
#include "loopui/ui/components/toolbar.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Interaction tests: small apps run in offscreen hosts and driven by the automation engine, with
// the commands an agent gives the loopui CLI.
namespace
{
    namespace Automation = Harness::Automation;
    using Runtime::Offscreen::Host;

    int g_failures = 0;
    const char* g_test = "";
    // RandomInput's seed; --seed N replays a run.
    u64 g_seed = 0x5EED;

    void Print(const Json::Value& value)
    {
        SArena arena = SArena_MakeSmall();
        const SChar* text = Json::Serialize(&arena, value, false);
        const u32 units = SStr_Length(text);
        const u32 bytes = SStr_ToUtf8(text, units, nullptr, 0);
        auto* utf8 = (char*)SArena_Alloc(&arena, (size_t)bytes + 1, 1);
        SStr_ToUtf8(text, units, utf8, bytes);
        utf8[bytes] = 0;
        printf("%s\n", utf8);
        SArena_Release(&arena);
    }

    bool Expect(bool ok, const char* what, int line)
    {
        if (ok) return true;
        ++g_failures;
        printf("  FAIL %s, line %d: %s\n", g_test, line, what);
        return false;
    }
#define CHECK(expression) Expect((expression), #expression, __LINE__)

    // Runs a command and expects it to succeed.
    const Json::Value& Do(Automation::Engine* engine, const SChar* line, int sourceLine)
    {
        const Json::Value& reply = Automation::Run(engine, line);
        if (!Automation::Succeeded(reply))
        {
            ++g_failures;
            printf("  FAIL %s, line %d: ", g_test, sourceLine);
            Print(reply);
        }
        return reply;
    }
#define DO(engine, line) Do(engine, S(line), __LINE__)

    // Runs a command and expects it to fail with code.
    const Json::Value& Fails(Automation::Engine* engine, const SChar* line, const SChar* code, int sourceLine)
    {
        const Json::Value& reply = Automation::Run(engine, line);
        const SChar* actual = Automation::ErrorCode(reply);
        if (actual && !SStr_Compare(actual, code)) return reply;
        ++g_failures;
        printf("  FAIL %s, line %d: expected an error; got ", g_test, sourceLine);
        Print(reply);
        return reply;
    }
#define FAILS(engine, line, code) Fails(engine, S(line), S(code), __LINE__)

    // The text of a text element.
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

    // How many elements a query matches.
    u32 QueryCount(Automation::Engine* engine, const SChar* line)
    {
        const Json::Value* result = Automation::Result(Automation::Run(engine, line));
        return result && Json::IsArray(result) ? result->ArrayValue.Count : 0;
    }

    // The test app's submenu panel: the one dropdownMenu element besides the root `menu`. Closed,
    // it is a zero-sized placeholder.
    struct Panel
    {
        bool Open = false;
        f64 X = 0;
        f64 Y = 0;
        f64 Opacity = 1; // snapshots omit the default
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
            if (x && Json::IsNumber(x)) panel.X = x->NumberValue;
            if (y && Json::IsNumber(y)) panel.Y = y->NumberValue;
            if (opacity && Json::IsNumber(opacity)) panel.Opacity = opacity->NumberValue;
            return panel;
        }
        return panel;
    }

    // A small app. Each instance number is a separate app with its own state, so two can run at once.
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
            g = SArena_PushAndZeroStruct(permanentArena, State);
            *g = {};
            g->Increment = UI::Input::RegisterAction(S("test.increment"),
                UI::Input::ActionOptions{}.Label(S("Increment")).Default(Input::PrimaryChord(Input::Keys::Character(u'i'))));
            // Reaches the dialog while its backdrop still covers the button.
            g->OpenDialog = UI::Input::RegisterAction(S("test.open_dialog"),
                UI::Input::ActionOptions{}.Label(S("Open dialog")).Default(Input::PrimaryChord(Input::Keys::Character(u'o'))));
            g->Name = UI::TextInput::MakeState(permanentArena, 64);
            g->Copy = UI::TextInput::MakeState(permanentArena, 64);
            g->Dialog = UI::Modal::MakeState(permanentArena);
            g->Menu = UI::DropdownMenu::MakeState(permanentArena);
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
                if (UI::Button(S("increment"), SString_Literal(frame, S("Increment"))).Activated()) ++g->Clicks;
                if (UI::Button(S("submit_task"), SString_Literal(frame, S("Submit task"))).Activated())
                    g->TaskSubmitted = Tasks::IsValid(Tasks::Submit(Work, Completed, nullptr));
                if (UI::Button(S("submit_slow_task"), SString_Literal(frame, S("Submit slow task"))).Activated())
                    g->TaskSubmitted = Tasks::IsValid(Tasks::Submit(SlowWork, Completed, nullptr));
                if (UI::Button(S("open_dialog"), SString_Literal(frame, S("Open dialog"))).Activated()) UI::Modal::Open(g->Dialog);
                Text(S("count"), g->Clicks);
                Text(S("completions"), g->Completions);
                Text(S("time"), Runtime::GetFrameTimeUs());
                UI::TextInput::Build(S("name"), g->Name, UI::TextInput::Options{}.Width(UI::SizePixels(240)));
                UI::TextInput::Build(S("copy"), g->Copy, UI::TextInput::Options{}.Width(UI::SizePixels(240)));
                openMenu = UI::Button(S("open_menu"), SString_Literal(frame, S("Open menu")));
                if (openMenu.Activated()) UI::DropdownMenu::Open(g->Menu);
                if (UI::Button(S("submit_spinning_task"), SString_Literal(frame, S("Submit spinning task"))).Activated())
                    g->SpinningTask = Tasks::IsValid(Tasks::Submit(VerySlowWork, SpinningCompleted, nullptr));
                // An endless animation while the task runs, as a loading state shows.
                if (g->SpinningTask) UI::Spinner(S("busy"));
            }
            UI::EndContainer();
            UI::DropdownMenu::BeginBuild(S("menu"), g->Menu, UI::DropdownMenu::Params::FromResult(openMenu));
            {
                UI::DropdownMenu::Item(S("menu_item"), g->Menu, SString_Literal(frame, S("Item")));
                UI::DropdownMenu::BeginSubmenu(S("menu_more"), g->Menu, SString_Literal(frame, S("More")));
                UI::DropdownMenu::Item(S("menu_more_item"), g->Menu, SString_Literal(frame, S("Nested item")));
                UI::DropdownMenu::EndSubmenu(g->Menu);
            }
            UI::DropdownMenu::EndBuild(g->Menu);
            // IsOpen stays true through the close animation.
            if (UI::Modal::IsOpen(g->Dialog))
                UI::Modal::Build(S("dialog"), g->Dialog, UI::Modal::Options{}.Title(S("Dialog")).Message(S("Press escape to close.")));
        }

        static Runtime::Config Config()
        {
            Runtime::Config config = {};
            config.AppName = S("LoopUIUiTests");
            config.Initialize = Initialize;
            config.Build = Build;
            return config;
        }
    };

    // A virtualized list 200 pixels tall that a test can take away and bring back, as an app
    // swapping out a view does.
    struct ListApp
    {
        static constexpr i64 c_rows = 100;
        static constexpr f32 c_rowHeight = 20.0f;

        struct State
        {
            UI::ListCore::State* List = nullptr;
            // Off until a test shows it, so the test sees its first frame.
            bool Shown = false;
            // Scrolls to the end right after the list is built, and records where that landed.
            bool RevealEnd = false;
            f32 Scroll = 0.0f;
            f32 Max = 0.0f;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_PushAndZeroStruct(permanentArena, State);
            *g = {};
            g->List = UI::ListCore::MakeState(permanentArena);
        }

        static void Shutdown() { UI::ListCore::ReleaseState(g->List); }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            if (g->Shown)
            {
                UI::BeginContainer(S("frame"), UI::ElementOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(200)).Row());
                UI::ListCore::BeginBuild(S("list"), g->List, { .ItemCount = c_rows, .RowHeight = c_rowHeight });
                for (i64 row = UI::ListCore::FirstVisibleRow(g->List); row < UI::ListCore::LastVisibleRow(g->List); ++row)
                {
                    UI::BeginContainer(UI::KeyedID(S("row"), (u64)row), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels((u16)c_rowHeight)));
                    UI::EndContainer();
                }
                UI::ListCore::EndBuild(g->List, S("list_scrollbar"));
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

        static Runtime::Config Config()
        {
            Runtime::Config config = {};
            config.AppName = S("LoopUIUiTests");
            config.Initialize = Initialize;
            config.Build = Build;
            config.Shutdown = Shutdown;
            return config;
        }
    };

    struct Session
    {
        Runtime::Config App = {};
        Host* Host = nullptr;
        Automation::Engine* Engine = nullptr;
    };

    // Motion is reduced unless a test is about motion, so every change lands in one frame.
    Session* OpenApp(const Runtime::Config& app, Size32 size = { 640, 480 }, bool reducedMotion = true,
        const SChar* dataDirectory = nullptr)
    {
        auto* session = new Session();
        session->App = app;
        Runtime::Offscreen::HostDesc desc = {};
        desc.App = &session->App;
        desc.AppDataDirectory = dataDirectory;
        desc.Size = size;
        desc.ReducedMotion = reducedMotion;
        session->Host = Runtime::Offscreen::Create(desc);
        session->Engine = Automation::Create({ session->Host });
        return session;
    }

    template <int Instance>
    Session* Open(Size32 size = { 640, 480 }, bool reducedMotion = true)
    {
        return OpenApp(TestApp<Instance>::Config(), size, reducedMotion);
    }

    void Close(Session* session)
    {
        Automation::Destroy(session->Engine);
        Runtime::Offscreen::Destroy(session->Host);
        delete session;
    }

    // ── Tests ────────────────────────────────────────────────────────────

    void ClickAndActions()
    {
        Session* app = Open<0>();
        DO(app->Engine, "click increment --wait");
        DO(app->Engine, "assert count.text == 1");
        DO(app->Engine, "key Primary+i --wait");
        DO(app->Engine, "assert count.text == 2");
        FAILS(app->Engine, "click missing_button", "missing_target");
        FAILS(app->Engine, "click --wait", "invalid_arguments");
        Close(app);
    }

    // The engine types as a native backend would, and the host keeps a clipboard of its own.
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

    void ModalClosesOnEscape()
    {
        Session* app = Open<0>();
        DO(app->Engine, "assert dialog missing");
        DO(app->Engine, "click open_dialog --wait");
        DO(app->Engine, "assert dialog");
        DO(app->Engine, "key escape --wait");
        DO(app->Engine, "assert dialog missing");
        Close(app);
    }

    // Clicking outside a menu dismisses its open submenu with it, in place, rather than leaving it
    // open until its parent has gone and then in the window's top-left corner, anchored to a
    // trigger row that is no longer laid out.
    void SubmenuDismissesInPlace()
    {
        Session* app = Open<0>({ 640, 480 }, false);
        DO(app->Engine, "click open_menu --wait");
        DO(app->Engine, "click menu_more --wait");
        const Panel opened = SubmenuPanel(app->Engine);
        CHECK(opened.Open && opened.Opacity == 1.0);

        DO(app->Engine, "pointer move 620 20");
        DO(app->Engine, "pointer down 620 20");
        DO(app->Engine, "pointer up 620 20");
        for (u32 frame = 0; frame < 30; ++frame)
        {
            const Panel panel = SubmenuPanel(app->Engine);
            if (panel.Open && panel.Opacity > 0.0 && !CHECK(panel.X == opened.X && panel.Y == opened.Y)) break;
            DO(app->Engine, "wait --frames 1");
        }
        DO(app->Engine, "assert menu.open == false");
        Close(app);
    }

    // A dialog leaves over Motion::Exit, or in the frame it closes under reduced motion.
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

    // A dialog opened again while it closes turns back and takes the keyboard again, so Escape
    // still closes it.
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

    // A fresh context colours the built-in themes with the default accent.
    void DefaultAccent()
    {
        Session* app = Open<0>();
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Settings::GetAccent() == UI::Theme::DefaultAccent);
        CHECK(UI::Theme::GetAccent() == UI::Theme::DefaultAccent);
        CHECK(!UI::Settings::GetCustomAccent());
        Close(app);
    }

    // Any colour can be the accent: it colours the built-ins, is saved as hex for the next
    // context, and a preset replaces it.
    void CustomAccent()
    {
        // Relative to the test's working directory, so the test leaves nothing in the user's app data.
        const SChar* directory = S("ui-test-accent-data");
        SChar config[FileSystem::MaxPathLength] = {};
        FileSystem::MakeDirectory(directory);
        FileSystem::JoinPath(directory, S("config.json"), config, FileSystem::MaxPathLength);
        FileSystem::RemoveFile(config);

        const Color custom = Color(0x3366cc);
        Session* app = OpenApp(TestApp<0>::Config(), { 640, 480 }, true, directory);
        DO(app->Engine, "wait --frames 1");
        UI::Settings::SetCustomAccent(custom);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Settings::GetCustomAccent() && *UI::Settings::GetCustomAccent() == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::FocusRing) == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::AccentForeground) == Color(0xffffff));

        // A pale accent takes a deep shade of itself for text, as the tuned presets do.
        const Color pale = Color(0xf0e68c);
        UI::Theme::SetCustomAccent(pale);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::AccentForeground) == pale.Darken(0.125f));
        Close(app);

        app = OpenApp(TestApp<0>::Config(), { 640, 480 }, true, directory);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Settings::GetCustomAccent() && *UI::Settings::GetCustomAccent() == custom);
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == custom);
        UI::Settings::SetAccent(UI::Theme::Accent::Blue);
        DO(app->Engine, "wait --frames 1");
        CHECK(!UI::Settings::GetCustomAccent() && !UI::Theme::GetCustomAccent());
        CHECK(UI::Theme::GetColor(UI::Theme::ColorToken::Accent) == UI::Theme::GetAccentSwatch(UI::Theme::Accent::Blue).Fill);
        Close(app);
        FileSystem::RemoveFile(config);
    }

    // Time moves only when the engine steps the host, by exactly the step.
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

    // A query returns what its target matches, and with --depth their descendants that many levels down.
    void QueryDepth()
    {
        Session* app = Open<0>();
        CHECK(QueryCount(app->Engine, S("query root")) == 1);
        CHECK(QueryCount(app->Engine, S("query root --depth 1")) == 12);
        CHECK(QueryCount(app->Engine, S("query time --depth 1000")) == 1);
        Close(app);
    }

    // A task's completion runs in a frame of the context that submitted it.
    void TaskCompletion()
    {
        Session* app = Open<0>();
        DO(app->Engine, "click submit_task");
        DO(app->Engine, "wait completions.text == 1");
        Close(app);
    }

    // A conditional wait reaches a task's result while a spinner animates: frames wait for real
    // time while the task runs, rather than using up the frame limit before it is done.
    void TaskCompletionWhileAnimating()
    {
        // Full motion, so the spinner animates.
        Session* app = Open<0>({ 640, 480 }, false);
        DO(app->Engine, "click submit_spinning_task");
        DO(app->Engine, "assert busy");
        DO(app->Engine, "wait completions.text == 1");
        DO(app->Engine, "assert busy missing");
        Close(app);
    }

    // One context's background work neither holds up another's settling nor outlives it.
    void BackgroundWorkPerContext()
    {
        Session* a = Open<0>();
        Session* b = Open<1>();
        DO(a->Engine, "click submit_slow_task");
        CHECK(Tasks::InFlight(Runtime::Offscreen::GetEvents(a->Host)) == 1);
        CHECK(Tasks::InFlight(Runtime::Offscreen::GetEvents(b->Host)) == 0);
        DO(b->Engine, "wait --timeout-ms 1000");
        // Destroyed while its task still runs: the completion must not reach the freed queue.
        Close(a);
        DO(b->Engine, "click submit_task");
        DO(b->Engine, "wait completions.text == 1");
        Close(b);
    }

    void DebugOverlayToggles()
    {
        Session* app = Open<0>();
        DO(app->Engine, "assert __debug_overlay missing");
        // Shown, it redraws every frame, so it never settles.
        DO(app->Engine, "key Primary+`");
        DO(app->Engine, "assert __debug_overlay");
        DO(app->Engine, "key Primary+`");
        DO(app->Engine, "assert __debug_overlay missing");
        Close(app);
    }

    bool IsText(const Json::Value* value, const SChar* text) { return value && Json::IsString(value) && !SStr_Compare(Json::AsString(value), text); }

    // A detail of a failed command's error, or null.
    const Json::Value* ErrorDetail(const Json::Value& reply, const SChar* key)
    {
        const Json::Value* error = Json::Get(&reply, S("error"));
        return error && Json::IsObject(error) ? Json::Get(error, key) : nullptr;
    }

    // A property path is checked against what the element's type reports, and a property the
    // snapshot leaves out reads as its real default.
    void PropertyPaths()
    {
        Session* app = Open<0>();
        DO(app->Engine, "assert increment.style.opacity == 1");
        DO(app->Engine, "assert increment.variant == secondary");
        DO(app->Engine, "assert name.readOnly == false");
        DO(app->Engine, "assert name.selectionStart == null");
        DO(app->Engine, "assert count.data.style == []");
        FAILS(app->Engine, "assert increment.variant == primary", "assertion_failed");

        // A typo fails at once, rather than waiting out the timeout for a value that can't appear.
        const Json::Value& typo = FAILS(app->Engine, "wait name.valeu == x", "unknown_property");
        CHECK(IsText(ErrorDetail(typo, S("property")), S("data.valeu")));
        CHECK(IsText(ErrorDetail(typo, S("suggestion")), S("value")));
        CHECK(Automation::IsFatal(S("unknown_property")));
        // A misspelt element field is read from data, so the suggestion includes the element's own fields.
        const Json::Value& field = FAILS(app->Engine, "assert increment.styel.opacity == 1", "unknown_property");
        CHECK(IsText(ErrorDetail(field, S("property")), S("data.styel.opacity")));
        CHECK(IsText(ErrorDetail(field, S("suggestion")), S("style")));
        CHECK(IsText(ErrorDetail(FAILS(app->Engine, "assert root.stlye == 1", "unknown_property"), S("suggestion")), S("style")));
        FAILS(app->Engine, "assert increment.geometry.border.x.y == 1", "unknown_property");
        Close(app);
    }

    // A condition's operators, and its forms: an id with a path, target options with .path, and
    // missing or exists. A malformed condition fails before it runs.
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

    // A target that matches nothing names what it may have meant, one that matches several lists
    // them, and a click that something covers names what covers it.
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

    // An action given --wait says whether the app settled. One that never settles still happened,
    // so it isn't an error; a plain wait for the app to settle is.
    void WaitReportsSettling()
    {
        Session* app = Open<0>();
        const Json::Value* result = Automation::Result(DO(app->Engine, "key Primary+i --wait"));
        CHECK(result && Json::AsBool(Json::Get(result, S("settled"))));
        // The debug overlay redraws every frame.
        DO(app->Engine, "key Primary+`");
        result = Automation::Result(DO(app->Engine, "key Primary+i --wait"));
        const Json::Value* reasons = result ? Json::Get(result, S("reasons")) : nullptr;
        CHECK(result && !Json::AsBool(Json::Get(result, S("settled"))) && reasons && Json::IsArray(reasons) && reasons->ArrayValue.Count);
        DO(app->Engine, "assert count.text == 2");
        FAILS(app->Engine, "wait --max-frames 5", "settle_timeout");
        Close(app);
    }

    void Resize()
    {
        Session* app = Open<0>();
        const Json::Value& reply = DO(app->Engine, "resize 320 200 --wait");
        const Json::Value* result = Automation::Result(reply);
        CHECK(result && Json::AsUInt(Json::Get(result, S("width"))) == 320 && Json::AsUInt(Json::Get(result, S("height"))) == 200);
        SArena pixels = SArena_Make();
        const Renderer::FramePixels frame = Runtime::Offscreen::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, &pixels);
        CHECK(frame.Width == 320 && frame.Height == 200);
        SArena_Release(&pixels);
        Close(app);
    }

    // A list away for a few frames comes back with the viewport it had, rather than scrolling for
    // a frame as if it filled the window, which would pull a list at its end back short of it.
    void ListKeepsViewportWhileAway()
    {
        Session* app = OpenApp(ListApp::Config());
        UI::ListCore::State* list = ListApp::g->List;
        ListApp::g->Shown = true;
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "wait");
        const f32 viewport = UI::ListCore::ViewportExtent(list, UI::FlexDirection::Column);
        CHECK(viewport == 200.0f);
        DO(app->Engine, "scroll list --y 5000 --wait");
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

    // Before its first layout a list scrolls as if it filled the window, and reports the maximum
    // it scrolls to.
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

    void OffscreenHasNoWindow()
    {
        Session* app = Open<0>();
        DO(app->Engine, "wait --frames 1");
        CHECK(!Windowing::GetMainWindow().IsValid());
        Close(app);
    }

    // Each context owns its UI, focus, actions and clipboard: two apps run side by side, and one
    // created after another starts afresh.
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

    // Random input must never break the app: every command either runs or fails as a command.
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
        for (u32 i = 0; i < 400 && !g_failures; ++i)
        {
            switch (next(7))
            {
            case 0: SStr_Format(line, S("pointer move %u %u"), next(640), next(480)); break;
            case 1: SStr_Format(line, S("pointer %s %u %u --button %s"), next(2) ? S("down") : S("up"), next(640), next(480),
                        next(4) ? S("left") : S("right"));
                break;
            case 2: SStr_Format(line, S("key %s"), c_keys[next(sizeof(c_keys) / sizeof(c_keys[0]))]); break;
            case 3: SStr_Format(line, S("type \"r%u\""), next(1000)); break;
            case 4: SStr_Format(line, S("click %s"), c_targets[next(sizeof(c_targets) / sizeof(c_targets[0]))]); break;
            case 5: SStr_Format(line, S("scroll root --y %d"), (i32)next(400) - 200); break;
            default: SStr_Format(line, S("wait --frames %u"), 1 + next(5)); break;
            }
            const Json::Value& reply = Automation::Run(app->Engine, line);
            const SChar* code = Automation::ErrorCode(reply);
            if (code && Automation::IsFatal(code))
            {
                ++g_failures;
                printf("  FAIL %s, command %u: ", g_test, i);
                Print(reply);
            }
        }
        DO(app->Engine, "pointer up 1 1");
        DO(app->Engine, "query --depth 1");
        Close(app);
    }

    // The rules behind an avatar's initials and a tag input's tags, which the Gallery can only show.
    void FeedbackHelpers()
    {
        SArena arena = SArena_MakeSmall();
        auto initials = [&](const SChar* name, const SChar* expected)
        {
            SChar out[5];
            const u32 count = UI::AvatarInitials(SString_FromCStr(&arena, name), out);
            return count == SStr_Length(expected) && !SStr_Compare(out, expected);
        };
        CHECK(initials(S("Ada Lovelace"), S("AL")));
        CHECK(initials(S("  grace   brewster hopper "), S("GH")));
        CHECK(initials(S("linus"), S("L")));
        CHECK(initials(S("   "), S("")));
        CHECK(initials(S("\u00e9mile zola"), S("\u00c9Z")));
        CHECK(initials(S("\U0001F600 smile"), S("\U0001F600S")));

        auto add = [](UI::TagInput::State* state, const SChar* text) { return UI::TagInput::Add(state, text, SStr_Length(text)); };
        auto is = [](UI::TagInput::State* state, u32 index, const SChar* text) { return !SStr_Compare(SString_Cstr(UI::TagInput::Get(state, index)), text); };
        UI::TagInput::State* tags = UI::TagInput::MakeState(&arena, 3, 5);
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
        SArena_Release(&arena);
    }

    template <int Instance>
    struct PasswordApp
    {
        static inline UI::TextInput::State* Secret = nullptr;
        static inline UI::TextInput::State* Plain = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            Secret = UI::TextInput::MakeState(permanentArena, 64);
            Plain = UI::TextInput::MakeState(permanentArena, 64);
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

    // A password field shows bullets on screen and to the harness, keeps its text out of the
    // clipboard, and still takes a paste.
    void PasswordMasking()
    {
        auto* app = new Session();
        app->App.AppName = S("LoopUIUiTests");
        app->App.Initialize = PasswordApp<40>::Initialize;
        app->App.Build = PasswordApp<40>::Build;
        Runtime::Offscreen::HostDesc desc = {};
        desc.App = &app->App;
        desc.Size = { 640, 480 };
        desc.ReducedMotion = true;
        app->Host = Runtime::Offscreen::Create(desc);
        app->Engine = Automation::Create({ app->Host });
        UI::TextInput::State* secret = PasswordApp<40>::Secret;

        DO(app->Engine, "type secret \"hunter2 x\" --wait");
        DO(app->Engine, "assert secret.value == \"\u2022\u2022\u2022\u2022\u2022\u2022\u2022\u2022\u2022\"");
        DO(app->Engine, "assert secret.masked == true");
        if (const Json::Value* tree = Automation::Result(DO(app->Engine, "query")))
        {
            SArena arena = SArena_MakeSmall();
            CHECK(!Contains(Json::Serialize(&arena, *tree, false), S("hunter2")));
            SArena_Release(&arena);
        }
        // The whole text is one word.
        DO(app->Engine, "key Primary+arrow-left --wait");
        DO(app->Engine, "assert secret.caret == 0");
        DO(app->Engine, "key Primary+arrow-right --wait");
        DO(app->Engine, "assert secret.caret == 9");
        // Copy and cut do nothing.
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "key Primary+c --wait");
        DO(app->Engine, "key Primary+x --wait");
        CHECK(!SStr_Compare(SString_Cstr(UI::TextInput::GetText(secret)), S("hunter2 x")));
        DO(app->Engine, "click plain --wait");
        DO(app->Engine, "key Primary+v --wait");
        DO(app->Engine, "assert plain.value == \"\"");
        // Paste still works.
        DO(app->Engine, "type plain pasted --wait");
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "key Primary+c --wait");
        DO(app->Engine, "click secret --wait");
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "key Primary+v --wait");
        CHECK(!SStr_Compare(SString_Cstr(UI::TextInput::GetText(secret)), S("pasted")));
        DO(app->Engine, "click __text_input_trailing_button --wait");
        DO(app->Engine, "assert secret.value == pasted");
        Close(app);
    }

    struct EditorApp
    {
        static inline UI::TextEditor::State* Document = nullptr;
        static inline size_t BuildBytes = 0;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            Document = UI::TextEditor::MakeState(permanentArena);
        }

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

    // An editor's frame doesn't copy its document, and the harness still reads the whole text.
    void TextEditorLargeDocument()
    {
        auto* app = new Session();
        app->App.AppName = S("LoopUIUiTests");
        app->App.Initialize = EditorApp::Initialize;
        app->App.Build = EditorApp::Build;
        Runtime::Offscreen::HostDesc desc = {};
        desc.App = &app->App;
        desc.Size = { 640, 480 };
        desc.ReducedMotion = true;
        app->Host = Runtime::Offscreen::Create(desc);
        app->Engine = Automation::Create({ app->Host });
        UI::TextEditor::State* document = EditorApp::Document;

        constexpr u32 c_length = 256 * 1024;
        SArena arena = SArena_Make();
        auto* text = (SChar*)SArena_Alloc(&arena, c_length * sizeof(SChar), alignof(SChar));
        for (u32 i = 0; i < c_length; ++i) text[i] = i % 64 == 63 ? u'\n' : (SChar)(u'a' + i % 26);
        UI::TextEditor::SetText(document, text, c_length);
        SArena_Release(&arena);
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
        Close(app);
    }

    struct OutputApp
    {
        static constexpr u16 c_viewport = 100;
        static inline UI::TextEditor::State* Output = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            Output = UI::TextEditor::MakeState(permanentArena);
        }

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

    // Read-only output in a scrolling page: while it fits, the wheel over it scrolls the page, and
    // once it doesn't, the editor scrolls until its final line rests at the bottom.
    void TextEditorStopsAtEnd()
    {
        auto* app = new Session();
        app->App.AppName = S("LoopUIUiTests");
        app->App.Initialize = OutputApp::Initialize;
        app->App.Build = OutputApp::Build;
        Runtime::Offscreen::HostDesc desc = {};
        desc.App = &app->App;
        desc.Size = { 640, 480 };
        desc.ReducedMotion = true;
        app->Host = Runtime::Offscreen::Create(desc);
        app->Engine = Automation::Create({ app->Host });
        UI::TextEditor::State* output = OutputApp::Output;

        UI::TextEditor::SetText(output, S("one\ntwo"), 7);
        DO(app->Engine, "wait --frames 2");
        const Json::Value* scrolled = ErrorDetail(FAILS(app->Engine, "scroll output --y 300", "blocked_target"), S("blockedBy"));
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
        DO(app->Engine, "scroll output --y 10000 --wait");
        DO(app->Engine, "assert page.scroll.y == 0");
        const UI::TextEditor::Viewport view = UI::TextEditor::GetViewport(output);
        const f32 below = (f32)c_lines * view.LineHeight
            - ((f32)view.FirstVisibleLine * view.LineHeight + view.ScrollOffsetY);
        CHECK(view.LineHeight > 0.0f && below > 2.0f * view.LineHeight && below <= (f32)OutputApp::c_viewport);
        Close(app);
    }

    // The calendar's date maths: proleptic Gregorian leap years, month lengths, weekdays, and
    // month steps that clamp to the shorter month.
    void DateMaths()
    {
        CHECK(UI::IsLeapYear(2000) && UI::IsLeapYear(2024) && UI::IsLeapYear(1600));
        CHECK(!UI::IsLeapYear(1900) && !UI::IsLeapYear(2023) && !UI::IsLeapYear(2100));
        CHECK(UI::DaysInMonth(2024, 2) == 29 && UI::DaysInMonth(2023, 2) == 28 && UI::DaysInMonth(2024, 4) == 30);
        CHECK(UI::DaysInMonth(2024, 12) == 31 && UI::DaysInMonth(2024, 13) == 0);
        CHECK(UI::IsValid({ 2024, 2, 29 }) && !UI::IsValid({ 2023, 2, 29 }) && !UI::IsValid({ 2024, 0, 1 }));
        CHECK(UI::DayOfWeek({ 2024, 5, 17 }) == UI::Weekday::Friday);
        CHECK(UI::DayOfWeek({ 2000, 1, 1 }) == UI::Weekday::Saturday);
        CHECK(UI::DayOfWeek({ 1970, 1, 1 }) == UI::Weekday::Thursday);
        CHECK(UI::DayOfWeek({ 1582, 10, 15 }) == UI::Weekday::Friday);
        CHECK((UI::AddMonths({ 2024, 1, 31 }, 1) == UI::Date{ 2024, 2, 29 }));
        CHECK((UI::AddMonths({ 2023, 1, 31 }, 1) == UI::Date{ 2023, 2, 28 }));
        CHECK((UI::AddMonths({ 2024, 11, 30 }, 3) == UI::Date{ 2025, 2, 28 }));
        CHECK((UI::AddMonths({ 2024, 3, 15 }, -14) == UI::Date{ 2023, 1, 15 }));
        CHECK((UI::AddDays({ 2023, 12, 31 }, 1) == UI::Date{ 2024, 1, 1 }));
        CHECK((UI::AddDays({ 2024, 3, 1 }, -1) == UI::Date{ 2024, 2, 29 }));
        CHECK((UI::AddDays({ 2024, 1, 1 }, 366) == UI::Date{ 2025, 1, 1 }));
        CHECK(UI::Compare({ 2024, 5, 17 }, { 2024, 6, 1 }) < 0 && UI::Compare({ 2024, 5, 17 }, { 2024, 5, 17 }) == 0);

        SChar text[32];
        UI::FormatDateIso({ 2024, 5, 7 }, text, 32);
        CHECK(SStr_Compare(text, S("2024-05-07")) == 0);
        UI::FormatDateLong({ 2024, 5, 7 }, text, 32);
        CHECK(SStr_Compare(text, S("May 7, 2024")) == 0);
        UI::Date parsed = {};
        CHECK((UI::ParseDateIso(S("2024-02-29"), 10, &parsed) && parsed == UI::Date{ 2024, 2, 29 }));
        CHECK(!UI::ParseDateIso(S("2023-02-29"), 10, &parsed) && !UI::ParseDateIso(S("2024-5-17"), 9, &parsed));
    }

    // The colour picker's conversions: RGB survives a trip through HSV, and hex parses leniently.
    void ColorConversions()
    {
        bool exact = true;
        for (u32 r = 0; r < 256; r += 15)
            for (u32 g = 0; g < 256; g += 15)
                for (u32 b = 0; b < 256; b += 15)
                {
                    const Color color((u8)r, (u8)g, (u8)b, 200);
                    exact &= UI::HsvToRgb(UI::RgbToHsv(color), 200) == color;
                }
        CHECK(exact);
        const UI::Hsv blue = UI::RgbToHsv(Color(0, 0, 255));
        CHECK(blue.H > 239.9f && blue.H < 240.1f && blue.S == 1.0f && blue.V == 1.0f);
        CHECK(UI::RgbToHsv(Color(128, 128, 128)).S == 0.0f);
        CHECK(UI::HsvToRgb({ 120.0f, 1.0f, 1.0f }) == Color(0, 255, 0));
        CHECK(UI::HsvToRgb({ 360.0f, 1.0f, 1.0f }) == Color(255, 0, 0));
        CHECK(UI::HsvToRgb({ -60.0f, 1.0f, 1.0f }) == Color(255, 0, 255));

        Color parsed = {};
        CHECK(UI::ParseColorHex(S(" #1A2b3C "), 9, &parsed) && parsed == Color(0x1A, 0x2B, 0x3C, 255));
        CHECK(UI::ParseColorHex(S("f0a8"), 4, &parsed) && parsed == Color(0xFF, 0x00, 0xAA, 0x88));
        CHECK(!UI::ParseColorHex(S("#12345"), 6, &parsed) && !UI::ParseColorHex(S("#12345g"), 7, &parsed));
        SChar text[16];
        UI::FormatColorHex(Color(0x1A, 0x2B, 0x3C, 0x80), true, text, 16);
        CHECK(SStr_Compare(text, S("#1A2B3C80")) == 0);
    }

    // Overlays: a toast stack that holds two, and a sheet that only its own button closes.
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
            g = SArena_PushAndZeroStruct(permanentArena, State);
            *g = {};
            g->Toasts = UI::Toast::MakeState(permanentArena, 2);
            g->Locked = UI::Sheet::MakeState(permanentArena);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            {
                if (UI::Button(S("show"), SString_Literal(frame, S("Show toast"))).Activated())
                {
                    SChar title[160];
                    u32 length = SStr_Format(title, S("Toast %u"), ++g->Shown);
                    // The third reuses the first's slot, with more than the title limit of 127 characters.
                    if (g->Shown == 3)
                    {
                        while (length < 150) title[length++] = u'x';
                        title[length] = 0;
                    }
                    UI::Toast::Params params = {};
                    // A frame string, gone next frame: the stack keeps its own copy.
                    params.Title = SString_FromCStr(frame, title);
                    params.DurationMs = 0;
                    UI::Toast::Show(g->Toasts, params);
                }
                if (UI::Button(S("open_locked"), SString_Literal(frame, S("Open sheet"))).Activated()) UI::Sheet::Open(g->Locked);
            }
            UI::EndContainer();
            if (UI::Sheet::BeginBuild(S("locked"), g->Locked, UI::Sheet::Options{}.Title(S("Locked")).Dismissable(false)))
            {
                if (UI::Button(S("done"), SString_Literal(frame, S("Done"))).Activated()) UI::Sheet::Close(g->Locked);
            }
            UI::Sheet::EndBuild(g->Locked);
            UI::Toast::Build(S("toasts"), g->Toasts);
        }

        static Session* Open()
        {
            auto* session = new Session();
            session->App = {};
            session->App.AppName = S("LoopUIUiTests");
            session->App.Initialize = Initialize;
            session->App.Build = Build;
            Runtime::Offscreen::HostDesc desc = {};
            desc.App = &session->App;
            desc.Size = { 640, 480 };
            desc.ReducedMotion = true;
            session->Host = Runtime::Offscreen::Create(desc);
            session->Engine = Automation::Create({ session->Host });
            return session;
        }
    };

    // A full stack drops its oldest toast for a new one; a sheet that isn't dismissable ignores
    // Escape and its scrim.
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
        DO(app->Engine, "pointer down 20 100");
        DO(app->Engine, "pointer up 20 100");
        DO(app->Engine, "wait");
        DO(app->Engine, "assert locked.open == true");
        DO(app->Engine, "click done --wait");
        DO(app->Engine, "assert locked missing");
        Close(app);
    }

    // Accordions given sections to open before their first build, and two sizes of status bar.
    template <int Instance>
    struct LayoutTestApp
    {
        static inline UI::Accordion::State* Multi = nullptr;
        static inline UI::Accordion::State* Single = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            Multi = UI::Accordion::MakeState(permanentArena);
            Single = UI::Accordion::MakeState(permanentArena);
            UI::Accordion::SetExpanded(Multi, 1, true);
            UI::Accordion::SetExpanded(Multi, 2, true);
            UI::Accordion::SetExpanded(Single, 3, true);
            UI::Accordion::SetExpanded(Single, 4, true);
        }

        static void BuildAccordion(const SChar* id, UI::Accordion::State* state, u64 firstKey, const UI::Accordion::Options& options)
        {
            SArena* frame = UI::GetArena();
            UI::Accordion::BeginBuild(id, state, options);
            for (u64 key = firstKey; key < firstKey + 2; ++key)
            {
                if (UI::Accordion::BeginItem(state, key, SString_Literal(frame, S("Section")))) UI::Text(S("body"), SString_Literal(frame, S("Body")));
                UI::Accordion::EndItem(state);
            }
            UI::Accordion::EndBuild(state);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            {
                BuildAccordion(S("multi"), Multi, 1, UI::Accordion::Options{}.AllowMultiple());
                BuildAccordion(S("single"), Single, 3, {});

                UI::BeginStatusBar(S("small_bar"));
                UI::StatusBarItem(S("small_item"), SString_Literal(frame, S("Item")));
                UI::StatusBarText(S("ellipsized"), SString_Literal(frame, S("Status")));
                UI::StatusBarText(S("clipped"), SString_Literal(frame, S("Status")), UI::TextOptions{}.TextOverflow(Renderer::TextOverflow::Hidden));
                UI::EndStatusBar();

                UI::BeginStatusBar(S("large_bar"), UI::StatusBarOptions{}.Size(UI::ComponentSize::Large));
                UI::StatusBarItem(S("large_item"), SString_Literal(frame, S("Item")));
                UI::EndStatusBar();

                // A reversed column taller than 65535 pixels, which a u16 extent would wrap.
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

    // A number field of the one element a query returns, or UINT64_MAX; a field left out is zero.
    u64 QueryNumber(Automation::Engine* engine, const SChar* line, std::initializer_list<const SChar*> path)
    {
        const Json::Value* result = Automation::Result(Automation::Run(engine, line));
        if (!result || !Json::IsArray(result) || result->ArrayValue.Count != 1) return UINT64_MAX;
        const Json::Value* value = &result->ArrayValue.Items[0];
        for (const SChar* key : path) value = value ? Json::Get(value, key) : nullptr;
        return value ? Json::AsUInt(value) : 0;
    }

    // perf counts the app's frames and the work in them, for the whole UI or an element's subtree,
    // but not the engine's own snapshots, and checks a count without ever checking a time.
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

    // Several sections opened before the first build stay open where several may be, and only the
    // last where one may. A status bar's items take its size, and its text keeps an overflow the
    // caller sets. A reversed column taller than 65535 pixels stacks from its end.
    void AccordionPresetAndStatusBar()
    {
        auto* app = new Session();
        app->App.AppName = S("LoopUIUiTests");
        app->App.Initialize = LayoutTestApp<60>::Initialize;
        app->App.Build = LayoutTestApp<60>::Build;
        Runtime::Offscreen::HostDesc desc = {};
        desc.App = &app->App;
        desc.Size = { 640, 480 };
        desc.ReducedMotion = true;
        app->Host = Runtime::Offscreen::Create(desc);
        app->Engine = Automation::Create({ app->Host });

        DO(app->Engine, "assert multi.expandedCount == 2");
        DO(app->Engine, "assert single.expandedCount == 1");
        DO(app->Engine, "assert __item:3.expanded == false");
        DO(app->Engine, "assert __item:4.expanded == true");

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

    // An accordion whose caller draws the headers and owns which sections are open, with a row
    // that never opens and no dividers or animation between them.
    template <int Instance>
    struct OwnedAccordionTestApp
    {
        static inline UI::Accordion::State* Owned = nullptr;
        static inline bool Open = false;
        static inline u32 Toggles = 0;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            Owned = UI::Accordion::MakeState(permanentArena);
            Open = false;
            Toggles = 0;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))));
            {
                UI::Accordion::BeginBuild(S("owned"), Owned,
                    UI::Accordion::Options{}.Bare().AllowMultiple().Dividers(false).Instant().Content(UI::ElementOptions{}.Padding(UI::Padding(0)).Gap(0)));
                const UI::ElementOptions header = UI::ElementOptions{}.Height(UI::SizePixels(24)).MinHeight(UI::SizePixels(0)).Padding(UI::Padding(0));

                UI::Accordion::BeginHeader(Owned, 1, UI::Accordion::ItemOptions{ header }.Expanded(Open));
                UI::Text(S("owned_title"), SString_Literal(frame, S("Owned")));
                UI::Accordion::Chevron(Owned);
                if (UI::Accordion::EndHeader(Owned)) UI::MakeElement(S("owned_body"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(40)));
                if (UI::Accordion::EndItem(Owned).Toggled)
                {
                    Open = !Open;
                    ++Toggles;
                }

                UI::Accordion::BeginHeader(Owned, 2, UI::Accordion::ItemOptions{ header }.Static());
                UI::Text(S("static_title"), SString_Literal(frame, S("Static")));
                UI::Accordion::Chevron(Owned);
                if (UI::Accordion::EndHeader(Owned)) UI::MakeElement(S("static_body"), UI::ElementOptions{}.Height(UI::SizePixels(40)));
                UI::Accordion::EndItem(Owned);
                UI::Accordion::EndBuild(Owned);
            }
            UI::EndContainer();
        }
    };

    // A section the caller owns opens when the caller says so, all at once, and leaves the
    // accordion's own record alone. A static row takes no clicks and draws no chevron.
    void AccordionOwnedHeaders()
    {
        using App = OwnedAccordionTestApp<61>;
        auto* app = new Session();
        app->App.AppName = S("LoopUIUiTests");
        app->App.Initialize = App::Initialize;
        app->App.Build = App::Build;
        Runtime::Offscreen::HostDesc desc = {};
        desc.App = &app->App;
        desc.Size = { 640, 480 };
        desc.ReducedMotion = false;
        app->Host = Runtime::Offscreen::Create(desc);
        app->Engine = Automation::Create({ app->Host });

        DO(app->Engine, "wait");
        DO(app->Engine, "assert __item:1.expanded == false");
        DO(app->Engine, "assert --path root/owned/__item:2/__header .behavior.clickable == false");
        CHECK(QueryCount(app->Engine, S("query __chevron")) == 1);
        CHECK(QueryCount(app->Engine, S("query static_body")) == 0);
        const u64 headerHeight = QueryNumber(app->Engine, S("query --path root/owned/__item:1/__header --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(headerHeight == 24);
        // Without a divider the second row's header starts at the top of its row.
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

    // An accordion inside another's open section, built ahead of a field beside them.
    template <int Instance>
    struct NestedAccordionTestApp
    {
        static inline UI::Accordion::State* Outer = nullptr;
        static inline UI::Accordion::State* Inner = nullptr;
        static inline UI::TextInput::State* Field = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            Outer = UI::Accordion::MakeState(permanentArena);
            Inner = UI::Accordion::MakeState(permanentArena);
            Field = UI::TextInput::MakeState(permanentArena, 64);
            UI::Accordion::SetExpanded(Outer, 1, true);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            UI::Accordion::BeginBuild(S("outer"), Outer, UI::Accordion::Options{}.Bare().Instant());
            if (UI::Accordion::BeginItem(Outer, 1, SString_Literal(frame, S("Group"))))
            {
                UI::Accordion::BeginBuild(S("inner"), Inner, UI::Accordion::Options{}.Bare().Instant());
                if (UI::Accordion::BeginItem(Inner, 2, SString_Literal(frame, S("Tool"))))
                {
                    UI::MakeElement(S("inner_body"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(40)));
                }
                UI::Accordion::EndItem(Inner);
                UI::Accordion::EndBuild(Inner);
            }
            UI::Accordion::EndItem(Outer);
            UI::Accordion::EndBuild(Outer);
            UI::TextInput::Build(S("field"), Field, UI::TextInput::Options{}.Width(UI::SizePixels(240)));
            UI::EndContainer();
        }
    };

    // Focus that leaves a header nested two accordions deep stays with the field it went to.
    void AccordionNestedFocusLeaves()
    {
        using App = NestedAccordionTestApp<62>;
        auto* app = new Session();
        app->App.AppName = S("LoopUIUiTests");
        app->App.Initialize = App::Initialize;
        app->App.Build = App::Build;
        Runtime::Offscreen::HostDesc desc = {};
        desc.App = &app->App;
        desc.Size = { 640, 480 };
        desc.ReducedMotion = true;
        app->Host = Runtime::Offscreen::Create(desc);
        app->Engine = Automation::Create({ app->Host });

        DO(app->Engine, "wait");
        DO(app->Engine, "click --path root/outer/__item:1/__clip/__content/inner/__item:2/__header --wait");
        CHECK(QueryCount(app->Engine, S("query inner_body")) == 1);
        DO(app->Engine, "click field --wait");
        DO(app->Engine, "wait --frames 2");
        CHECK(UI::TextInput::IsFocused(App::Field));
        DO(app->Engine, "type field typed --wait");
        CHECK(!SStr_Compare(SString_Cstr(UI::TextInput::GetText(App::Field)), S("typed")));
        Close(app);
    }

    // A vertical tab rail that collapses to icons, toggled from outside it.
    template <int Instance>
    struct RailTestApp
    {
        static inline UI::Tabs::State* Rail = nullptr;
        static inline bool Collapsed = false;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            Rail = UI::Tabs::MakeState(permanentArena);
            Collapsed = false;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Row().Width(UI::SizeFill()).Height(UI::SizeFill()).Gap(UI::Sp(8)));
            {
                if (UI::Button(S("collapse"), SString_Literal(frame, S("Collapse"))).Activated()) Collapsed = !Collapsed;
                UI::Tabs::Item items[2] = {};
                items[0].Label = SString_Literal(frame, S("Home"));
                items[0].StableID = 1;
                items[0].Icon = UI::IconId::Home;
                items[1].Label = SString_Literal(frame, S("Settings"));
                items[1].StableID = 2;
                items[1].Icon = UI::IconId::Settings;
                UI::Tabs::BeginBuild(S("rail"), Rail,
                    UI::Tabs::Options{}.Orientation(UI::Tabs::Orientation::Vertical).Collapsed(Collapsed).AutoExpandOnHover(false));
                UI::Tabs::BeginBar(Rail, items, 2, 0);
                UI::Tabs::EndBar(Rail);
                UI::Tabs::BeginContent(Rail, S("content"));
                UI::Tabs::EndContent(Rail);
                UI::Tabs::EndBuild(Rail);
            }
            UI::EndContainer();
        }
    };

    // A collapsing rail swaps its labels for icons halfway through its travel, not at the end.
    void RailSwapsAtMidpoint()
    {
        auto* app = new Session();
        app->App.AppName = S("LoopUIUiTests");
        app->App.Initialize = RailTestApp<70>::Initialize;
        app->App.Build = RailTestApp<70>::Build;
        Runtime::Offscreen::HostDesc desc = {};
        desc.App = &app->App;
        desc.Size = { 640, 480 };
        desc.ReducedMotion = false;
        app->Host = Runtime::Offscreen::Create(desc);
        app->Engine = Automation::Create({ app->Host });

        const SChar* width = S("query __tabs_bar --fields geometry.border");
        DO(app->Engine, "wait");
        const u64 expanded = QueryNumber(app->Engine, width, { S("geometry"), S("border"), S("width") });
        CHECK(QueryCount(app->Engine, S("query __label")) == 2);
        DO(app->Engine, "click collapse");

        // Record the width and whether labels show on each frame of the collapse.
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

    // A button that counts each kind of click it gets and says whether the pointer rests on it, and
    // a slider 200 pixels wide with a marker three quarters of the way along it.
    template <int Instance>
    struct GestureTestApp
    {
        static inline u32 Left = 0, Right = 0, Middle = 0, Double = 0, Triple = 0, Shifted = 0;
        static inline bool Hovered = false;
        static inline f32 Value = 0.0f;

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(16)).Gap(16));
            const UI::ButtonResult target = UI::Button(S("target"), SString_Literal(UI::GetArena(), S("Target")));
            Left += target.MouseClicked(UI::MouseButton::Left);
            Right += target.MouseClicked(UI::MouseButton::Right);
            Middle += target.MouseClicked(UI::MouseButton::Middle);
            Double += target.MouseDoubleClicked(UI::MouseButton::Left);
            Triple += target.MouseTripleClicked(UI::MouseButton::Left);
            Shifted += target.MouseClicked(UI::MouseButton::Left) && (target.Modifiers & ::Input::Modifier::Shift);
            Hovered = target.Hovering();
            Value = UI::Slider(S("slider"), Value, UI::SliderOptions{}.Width(UI::SizePixels(200))).Value;
            UI::BeginContainer(S("marker"), UI::ElementOptions{}.Width(UI::SizePixels(10)).Height(UI::SizePixels(10)).Margin(UI::Margin(0, 0, 0, 145)));
            UI::EndContainer();
            UI::EndContainer();
        }
    };

    // hover rests the pointer on a target, click takes another button, a count and modifiers, and
    // drag carries a slider's thumb to an element or by an offset. Each aims at a point the target
    // holds, and refuses one it does not.
    void PointerGestures()
    {
        using App = GestureTestApp<72>;
        Runtime::Config config = {};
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
        // A triple-click's second and third releases are double-clicks as well.
        CHECK(App::Double == 3 && App::Triple == 1);
        DO(app->Engine, "wait --frames 60");
        DO(app->Engine, "click target --modifiers Shift");
        CHECK(App::Shifted == 1);

        // Two quick clicks on one element, too far apart to be one double-click.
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

    // A button that records, on every frame, how far into its hovered-or-pressed look it is.
    template <int Instance>
    struct EngagedTestApp
    {
        static inline f32 Engaged = 0.0f;

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))));
            Engaged = UI::Button(S("target"), SString_Literal(UI::GetArena(), S("Target"))).Box->State.EngagedT();
            UI::EndContainer();
        }
    };

    // Hover handing over to press and back keeps the shared look whole, and it still eases out
    // once the pointer leaves. The larger of HotT and ActiveT dipped to about a half at each.
    void EngagedHoldsThroughPress()
    {
        using App = EngagedTestApp<71>;
        auto* app = new Session();
        app->App.AppName = S("LoopUIUiTests");
        app->App.Build = App::Build;
        Runtime::Offscreen::HostDesc desc = {};
        desc.App = &app->App;
        desc.Size = { 640, 480 };
        desc.ReducedMotion = false;
        app->Host = Runtime::Offscreen::Create(desc);
        app->Engine = Automation::Create({ app->Host });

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
        SStr_Format(down, S("pointer down %llu %llu"), cx, cy);
        SStr_Format(up, S("pointer up %llu %llu"), cx, cy);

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

        DO(app->Engine, "pointer move 620 460");
        DO(app->Engine, "wait --frames 2");
        CHECK(App::Engaged > 0.0f && App::Engaged < 1.0f);
        DO(app->Engine, "wait");
        CHECK(App::Engaged == 0.0f);
        Close(app);
    }

    // A container's text style reaches the texts and icons inside it, as CSS inherits color and
    // font: a text's own option wins, a nearer container wins over a further one, the style ends
    // with its container, and a component's own text keeps its styling.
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
                UI::BeginContainer(S("inner"), UI::ElementOptions{}.FontSize(16));
                UI::Text(S("nested"), SString_Literal(frame, S("Nested")));
                UI::EndContainer();
                UI::Icon(S("glyph"), Icons::Icon(Icons::Id::Save));
                UI::Badge(S("badge"), SString_Literal(frame, S("Badge")));
                UI::BeginCard(S("card"), UI::CardOptions{}.FontColor(Color(0x00FF00)));
                UI::Text(S("in_card"), SString_Literal(frame, S("In card")));
                UI::EndCard();
                UI::EndContainer();

                UI::Text(S("outside"), SString_Literal(frame, S("Outside")));
            }
            UI::EndContainer();
        }
    };

    void TextStyleInherits()
    {
        auto* app = new Session();
        app->App.AppName = S("LoopUIUiTests");
        app->App.Initialize = InheritApp::Initialize;
        app->App.Build = InheritApp::Build;
        Runtime::Offscreen::HostDesc desc = {};
        desc.App = &app->App;
        desc.Size = { 640, 600 };
        desc.ReducedMotion = true;
        app->Host = Runtime::Offscreen::Create(desc);
        app->Engine = Automation::Create({ app->Host });
        DO(app->Engine, "wait --frames 2");

        DO(app->Engine, "assert plain.color == #ff0000ff");
        DO(app->Engine, "assert plain.fontSize == 20");
        DO(app->Engine, "assert plain.data.style contains bold");
        DO(app->Engine, "assert plain.wrap == false");

        DO(app->Engine, "assert own.color == #0000ffff");
        DO(app->Engine, "assert own.fontSize == 12");
        DO(app->Engine, "assert own.data.style contains bold");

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

    // Flexbox as CSS has it: auto sizes on both axes, children stretched across the line, auto
    // items that shrink to their min-content size, and text that wraps between words.
    struct CssLayoutApp
    {
        static void Initialize(SArena*, SArena*, const SChar*) {}

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            {
                // A row in a tall column is as tall as its content, not the column.
                UI::BeginContainer(S("buttons"), UI::ElementOptions{}.Row().Gap(8));
                UI::Button(S("one"), SString_Literal(frame, S("One")));
                UI::Button(S("two"), SString_Literal(frame, S("Two")));
                UI::EndContainer();

                // Two texts side by side too long for their row shrink and wrap.
                UI::BeginContainer(S("narrow"), UI::ElementOptions{}.Width(UI::SizePixels(300)));
                UI::BeginContainer(S("texts"), UI::ElementOptions{}.Row().Gap(8));
                UI::Text(S("left"), SString_Literal(frame, S("The quick brown fox jumps over the lazy dog again and again")));
                UI::Text(S("right"), SString_Literal(frame, S("Pack my box with five dozen liquor jugs and then some more")));
                UI::EndContainer();
                UI::EndContainer();

                // A column in a row is its content's width.
                UI::BeginContainer(S("side"), UI::ElementOptions{}.Row());
                UI::Text(S("caption"), SString_Literal(frame, S("Caption")));
                UI::BeginContainer(S("info"), UI::ElementOptions{});
                UI::Text(S("info_text"), SString_Literal(frame, S("Info")));
                UI::EndContainer();
                UI::EndContainer();

                // Stretched across the column, and a size of its own kept.
                UI::Text(S("short"), SString_Literal(frame, S("Short")));
                UI::BeginContainer(S("fixed"), UI::ElementOptions{}.Width(UI::SizePixels(50)).Height(UI::SizePixels(10)));
                UI::EndContainer();

                // A word longer than its box overflows it whole, on one line.
                UI::BeginContainer(S("tiny"), UI::ElementOptions{}.Width(UI::SizePixels(60)));
                UI::Text(S("long_word"), SString_Literal(frame, S("Supercalifragilisticexpialidocious")));
                UI::EndContainer();

                // Absolute children are placed against the padding box: Inset(0) covers it, and a
                // negative inset reaches outside it.
                UI::BeginContainer(S("box"), UI::ElementOptions{}.Margin(UI::Margin(20)).Width(UI::SizePixels(100)).Height(UI::SizePixels(40)).Padding(UI::Padding(10)).Border(UI::Border(2)));
                UI::BeginContainer(S("cover"), UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(0)));
                UI::EndContainer();
                UI::BeginContainer(S("badge"), UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(-5, UI::InsetAuto, UI::InsetAuto, -5)).Width(UI::SizePixels(8)).Height(UI::SizePixels(8)));
                UI::EndContainer();
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void CssFlexLayout()
    {
        auto* app = new Session();
        app->App.AppName = S("LoopUIUiTests");
        app->App.Initialize = CssLayoutApp::Initialize;
        app->App.Build = CssLayoutApp::Build;
        Runtime::Offscreen::HostDesc desc = {};
        desc.App = &app->App;
        desc.Size = { 640, 600 };
        desc.ReducedMotion = true;
        app->Host = Runtime::Offscreen::Create(desc);
        app->Engine = Automation::Create({ app->Host });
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
        Close(app);
    }

    // A horizontal strip of Count tabs with a new-tab button, hit-testing the button's trailing
    // end against the last completed layout.
    template <int Instance, u32 Count, bool Divider, u32 Active>
    struct TabStripTestApp
    {
        static inline UI::Tabs::State* Strip = nullptr;
        static inline UI::Tabs::HitTestResult NewTabHit = {};

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            Strip = UI::Tabs::MakeState(permanentArena);
            NewTabHit = {};
        }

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
            UI::Tabs::BeginBuild(S("strip"), Strip, UI::Tabs::Options{}.Width(UI::SizeFill()).Height(UI::SizeFill()).ShowCloseButtons().ShowNewTabButton().ShowNewTabDivider(Divider));
            UI::Tabs::BeginBar(Strip, items, Count, (i32)Active);
            UI::Tabs::BarResult bar = UI::Tabs::EndBar(Strip);
            if (bar.Geometry.TabsEnd > bar.Geometry.List.Left)
                NewTabHit = UI::Tabs::HitTestBar(Strip, { bar.Geometry.TabsEnd - 2, bar.Geometry.List.Bottom - UI::Tabs::TabHeight() / 2 });
            UI::Tabs::BeginContent(Strip, S("content"));
            UI::Tabs::EndContent(Strip);
            UI::Tabs::EndBuild(Strip);
            UI::EndContainer();
        }
    };

    // A horizontal strip's new-tab button follows its last tab rather than sitting at the strip's
    // end, stays in the strip once the tabs overflow it, hit-tests as the bar, not a tab, and is
    // square by default. A divider, when shown, sits midway between the last tab's close glyph
    // and the button's, and is left out while the last tab is active. Returns the gap between
    // the last tab and the button.
    template <int Instance, u32 Count, bool Divider = false, u32 Active = 0>
    u64 CheckNewTabFollowsTabs(bool overflows)
    {
        using App = TabStripTestApp<Instance, Count, Divider, Active>;
        auto* app = new Session();
        app->App.AppName = S("LoopUIUiTests");
        app->App.Initialize = App::Initialize;
        app->App.Build = App::Build;
        Runtime::Offscreen::HostDesc desc = {};
        desc.App = &app->App;
        desc.Size = { 640, 480 };
        desc.ReducedMotion = true;
        app->Host = Runtime::Offscreen::Create(desc);
        app->Engine = Automation::Create({ app->Host });
        // Geometry is a frame old, so the hit test needs a build after the first layout.
        DO(app->Engine, "wait --frames 2");

        SChar lastTab[64] = {};
        SStr_Format(lastTab, S("query __tabs_item:%u --fields geometry.border"), Count);
        const SChar* newTab = S("query __tabs_newtab --fields geometry.border");
        const SChar* bar = S("query __tabs_bar --fields geometry.border");
        auto Border = [&](const SChar* line, const SChar* field) { return QueryNumber(app->Engine, line, { S("geometry"), S("border"), field }); };

        const u64 tabRight = Border(lastTab, S("x")) + Border(lastTab, S("width"));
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
            // Every tab has a close button; the last tab's is the rightmost.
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
            CHECK(dividerLeft > tabRight && closeRight > 0 && dividerLeft - closeRight == glyphLeft - dividerRight);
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
        // With the last tab active the divider gives way and the button sits as it would without one.
        const u64 lastActiveGap = CheckNewTabFollowsTabs<83, 2, true, 1>(false);
        CHECK(lastActiveGap == plainGap);
    }

    // A reorderable list over an app-owned order, trees with and without a row height, and a
    // multi-select table whose rows the app can drop.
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
        };
        static inline State* g = nullptr;

        static i64 IndexOf(u64 key)
        {
            for (i64 i = 0; i < c_listRows; ++i)
                if (g->Order[i] == key) return i;
            return -1;
        }

        static void Apply(const UI::ReorderCore::Move& move)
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
            g = SArena_PushAndZeroStruct(permanentArena, State);
            *g = {};
            g->List = UI::ListView::MakeState(permanentArena);
            g->Tree = UI::TreeView::MakeState(permanentArena);
            g->SizedTree = UI::TreeView::MakeState(permanentArena);
            g->Table = UI::TableView::MakeState(permanentArena);
            for (i64 i = 0; i < c_listRows; ++i) g->Order[i] = (u64)i + 1;
            for (i64 i = 0; i < c_tableRows; ++i) g->TableIDs[i] = 5001 + (u64)i;
            // Keys stay unique across collections, so `__row:<key>` names one row.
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
            UI::TreeView::BeginBuild(id, tree, params, UI::TreeView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(120)));
            for (i64 row = UI::TreeView::FirstVisibleRow(tree); row < UI::TreeView::LastVisibleRow(tree); ++row)
            {
                UI::TreeView::BeginRow(tree);
                Label(frame, UI::TreeView::RowNodeID(tree, row));
                UI::TreeView::EndRow(tree);
            }
            UI::TreeView::EndBuild(tree);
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
                listParams.AllowReorder = true;
                UI::ListView::BeginBuild(S("list"), g->List, listParams, UI::ListView::Options{}.Width(UI::SizePixels(260)).Height(UI::SizePixels(300)));
                const i64 count = UI::ListView::BuildRowCount(g->List);
                for (i64 i = 0; i < count; ++i)
                {
                    const i64 row = UI::ListView::BuildRowIndex(g->List, i);
                    UI::ListView::BeginRow(g->List, row);
                    Label(frame, g->Rows[row].Key);
                    UI::ListView::EndRow(g->List);
                }
                const UI::ListView::Result list = UI::ListView::EndBuild(g->List);
                if (list.Reorder.Valid) Apply(list.Reorder);

                UI::BeginContainer(S("side"), UI::ElementOptions{}.Column().Width(UI::SizeFill()).Height(UI::SizeFill()).Gap(UI::Sp(8)));
                {
                    UI::BeginContainer(S("buttons"), UI::ElementOptions{}.Row().Gap(UI::Sp(4)));
                    if (UI::Button(S("select_tree"), SString_Literal(frame, S("All"))).Activated()) UI::TreeView::SelectAll(g->Tree);
                    if (UI::Button(S("drop_rows"), SString_Literal(frame, S("Drop"))).Activated()) g->TableCount = 40;
                    if (UI::Button(S("restore_rows"), SString_Literal(frame, S("Restore"))).Activated()) g->TableCount = c_tableRows;
                    if (UI::Button(S("bogus_cursor"), SString_Literal(frame, S("Bogus"))).Activated()) UI::TableView::SetCursorRowID(g->Table, 999);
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
                    UI::TableView::BeginBuild(S("table"), g->Table, tableParams, UI::TableView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(120)));
                    for (i64 row = UI::TableView::FirstVisibleRow(g->Table); row < UI::TableView::LastVisibleRow(g->Table); ++row)
                    {
                        UI::TableView::BeginRow(g->Table, g->TableIDs[row]);
                        UI::TableView::BeginCell(g->Table);
                        Label(frame, g->TableIDs[row]);
                        UI::TableView::EndCell(g->Table);
                        UI::TableView::EndRow(g->Table);
                    }
                    UI::TableView::EndBuild(g->Table);
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        static Session* Open()
        {
            auto* session = new Session();
            session->App = {};
            session->App.AppName = S("LoopUIUiTests");
            session->App.Initialize = Initialize;
            session->App.Build = Build;
            Runtime::Offscreen::HostDesc desc = {};
            desc.App = &session->App;
            desc.Size = { 800, 600 };
            desc.ReducedMotion = true;
            session->Host = Runtime::Offscreen::Create(desc);
            session->Engine = Automation::Create({ session->Host });
            return session;
        }
    };

    u64 RowNumber(Automation::Engine* engine, u64 key, const SChar* field, std::initializer_list<const SChar*> path)
    {
        SChar line[96];
        SStr_Format(line, S("query __row:%llu --fields %s"), (unsigned long long)key, field);
        return QueryNumber(engine, line, path);
    }

    // A row's top as drawn: its layout position plus its displacement.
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

    // Drags a list row by dy with the pointer, checking mid-drag that it follows the pointer and the
    // row it passes has moved into its place.
    void DragRow(Automation::Engine* engine, u64 key, u64 passedKey, i32 dy)
    {
        const u64 x = RowNumber(engine, key, S("geometry.border"), { S("geometry"), S("border"), S("x") });
        const u64 y = RowNumber(engine, key, S("geometry.border"), { S("geometry"), S("border"), S("y") });
        const u64 h = RowNumber(engine, key, S("geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(x != UINT64_MAX && y != UINT64_MAX && h != UINT64_MAX);
        const i32 cx = (i32)x + 20, cy = (i32)(y + h / 2);
        SChar line[64];
        SStr_Format(line, S("pointer down %d %d"), cx, cy);
        Do(engine, line, __LINE__);
        for (i32 step = 1; step <= 4; ++step)
        {
            SStr_Format(line, S("pointer move %d %d"), cx, cy + dy * step / 4);
            Do(engine, line, __LINE__);
        }
        DO(engine, "wait --frames 10");
        CHECK(RowTop(engine, key) == (f64)y + dy);
        CHECK(RowTop(engine, passedKey) == (f64)y);
        SStr_Format(line, S("pointer up %d %d"), cx, cy + dy);
        Do(engine, line, __LINE__);
        DO(engine, "wait");
    }

    // A long list reorders by pointer near its top and far down, and by keyboard; a tree without
    // a row height gets the default one; a table keeps its selection while its rows stay, and
    // drops what goes.
    void Collections()
    {
        using App = CollectionsTestApp<80>;
        Session* app = App::Open();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");

        // Key 2 (32 px) passes the middle of key 3 (40 px) but not key 4.
        DragRow(engine, 2, 3, 40);
        CHECK(App::g->Moves == 1);
        CHECK(App::IndexOf(2) == 2 && App::IndexOf(3) == 1);
        DO(engine, "assert __row:2.index == 2");

        DO(engine, "scroll list --y 10000");
        DO(engine, "scroll list --y 10000");
        DO(engine, "scroll list --y 10000");
        DO(engine, "wait");
        const u64 first = QueryNumber(engine, S("query list --fields data.firstVisibleRow"), { S("data"), S("firstVisibleRow") });
        CHECK(first != UINT64_MAX && first > 500);
        const u64 farKey = App::g->Order[first + 3];
        const u64 nextKey = App::g->Order[first + 4];
        DragRow(engine, farKey, nextKey, 40);
        CHECK(App::g->Moves == 2);
        CHECK(App::IndexOf(farKey) == (i64)first + 4 && App::IndexOf(nextKey) == (i64)first + 3);

        // The cursor's row moves one down by keyboard.
        const u64 keyboardKey = App::g->Order[first + 6];
        SChar line[64];
        SStr_Format(line, S("click __row:%llu"), (unsigned long long)keyboardKey);
        Do(engine, line, __LINE__);
        DO(engine, "key Alt+arrow-down");
        DO(engine, "wait");
        CHECK(App::g->Moves == 3);
        CHECK(App::IndexOf(keyboardKey) == (i64)first + 7);
        for (i64 i = 0; i < App::c_listRows; ++i) CHECK(App::IndexOf((u64)i + 1) >= 0);

        // Both trees show every row at the default height.
        const u64 defaultHeight = RowNumber(engine, 3001, S("geometry.border"), { S("geometry"), S("border"), S("height") });
        const u64 sizedHeight = RowNumber(engine, 4001, S("geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(sizedHeight != UINT64_MAX && sizedHeight > 0);
        CHECK(defaultHeight == sizedHeight);
        DO(engine, "assert tree.count == 5");

        // Select All reads the rows of the frame before.
        DO(engine, "click select_tree --wait");
        DO(engine, "assert tree.selectionCount == 5");
        for (u64 key = 3001; key <= 3005; ++key)
        {
            SStr_Format(line, S("assert __row:%llu.selected == true"), (unsigned long long)key);
            Do(engine, line, __LINE__);
        }

        // The table keeps its selection while its rows stay, and loses what its rows drop.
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

    struct Test
    {
        const char* Name;
        void (*Run)();
    };
    constexpr Test c_tests[] = {
        { "ClickAndActions", ClickAndActions },
        { "TypingAndClipboard", TypingAndClipboard },
        { "ModalClosesOnEscape", ModalClosesOnEscape },
        { "SubmenuDismissesInPlace", SubmenuDismissesInPlace },
        { "ReducedMotionSnaps", ReducedMotionSnaps },
        { "ModalReopensMidClose", ModalReopensMidClose },
        { "DefaultAccent", DefaultAccent },
        { "CustomAccent", CustomAccent },
        { "ManualClock", ManualClock },
        { "QueryDepth", QueryDepth },
        { "TaskCompletion", TaskCompletion },
        { "CssFlexLayout", CssFlexLayout },
        { "TextStyleInherits", TextStyleInherits },
        { "TaskCompletionWhileAnimating", TaskCompletionWhileAnimating },
        { "BackgroundWorkPerContext", BackgroundWorkPerContext },
        { "DebugOverlayToggles", DebugOverlayToggles },
        { "PropertyPaths", PropertyPaths },
        { "Conditions", Conditions },
        { "TargetErrors", TargetErrors },
        { "WaitReportsSettling", WaitReportsSettling },
        { "Resize", Resize },
        { "ListKeepsViewportWhileAway", ListKeepsViewportWhileAway },
        { "ListMaxScrollBeforeLayout", ListMaxScrollBeforeLayout },
        { "OffscreenHasNoWindow", OffscreenHasNoWindow },
        { "ContextIsolation", ContextIsolation },
        { "RandomInput", RandomInput },
        { "FeedbackHelpers", FeedbackHelpers },
        { "PasswordMasking", PasswordMasking },
        { "TextEditorLargeDocument", TextEditorLargeDocument },
        { "TextEditorStopsAtEnd", TextEditorStopsAtEnd },
        { "DateMaths", DateMaths },
        { "ColorConversions", ColorConversions },
        { "ToastStackAndLockedSheet", ToastStackAndLockedSheet },
        { "AccordionPresetAndStatusBar", AccordionPresetAndStatusBar },
        { "AccordionOwnedHeaders", AccordionOwnedHeaders },
        { "AccordionNestedFocusLeaves", AccordionNestedFocusLeaves },
        { "RailSwapsAtMidpoint", RailSwapsAtMidpoint },
        { "EngagedHoldsThroughPress", EngagedHoldsThroughPress },
        { "PointerGestures", PointerGestures },
        { "NewTabFollowsTabs", NewTabFollowsTabs },
        { "Collections", Collections },
        { "PerfCounts", PerfCounts },
    };
}

int main(int argc, char** argv)
{
    for (int i = 1; i + 1 < argc; ++i)
        if (!strcmp(argv[i], "--seed")) g_seed = strtoull(argv[i + 1], nullptr, 10);
    Runtime::InitializeProcess({ S("LoopUIUiTests"), nullptr, nullptr, true });
    int failed = 0;
    for (const Test& test : c_tests)
    {
        g_test = test.Name;
        const int before = g_failures;
        test.Run();
        const bool passed = g_failures == before;
        if (!passed) ++failed;
        printf("%s %s\n", passed ? "pass" : "FAIL", test.Name);
    }
    Runtime::ShutdownProcess();
    printf("%d of %d tests failed\n", failed, (int)(sizeof(c_tests) / sizeof(c_tests[0])));
    return failed ? 1 : 0;
}
