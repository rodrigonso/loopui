#include "tests/ui/support.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/controls/calendar.h"
#include "loopui/ui/components/composites/fields/markdown.h"
#include "loopui/ui/components/controls/radio_group.h"
#include "loopui/ui/components/controls/slider.h"
#include "loopui/ui/components/controls/split_view.h"
#include "loopui/ui/components/composites/collections/chat_view.h"
#include "loopui/ui/components/composites/collections/grid_view.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/composites/collections/table_view.h"
#include "loopui/ui/components/composites/collections/tree_view.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    struct HotkeyBindingApp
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
            s_save = UI::Input::RegisterAction(S("hk.save"), UI::Input::ActionOptions{}.Label(S("Save")).Default(Primary(u'j')));
            s_find = UI::Input::RegisterAction(S("hk.find"), UI::Input::ActionOptions{}.Label(S("Find")).Default(Primary(u'k')));
            s_later = s_withLater ? UI::Input::RegisterAction(S("hk.later"),
                                        UI::Input::ActionOptions{}.Label(S("Added later")).Default(Primary(u'm')))
                                  : UI::Input::ActionHandle{};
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
            ShowNumber(S("saves"), s_saves);
            ShowNumber(S("finds"), s_finds);
            ShowNumber(S("laters"), s_laters);
            UI::TextInput::Build(S("capture_field"), field, UI::TextInput::Options{}.Width(UI::SizePixels(180)));
            UI::EndContainer();
        }

        static void Shutdown() { UI::TextInput::ReleaseState(field); }
    };

    static bool BoundTo(UI::Input::ActionHandle action, Input::KeyChord chord)
    {
        const UI::Input::BindingView bindings = UI::Input::GetBindings(action);
        return bindings.Count == 1 && bindings.Items[0].Chord == chord;
    }

    void Hotkey_Rebinding_RejectsConflictsAndRestoresDefaults()
    {
        Session* app = OpenFor<HotkeyBindingApp>();
        DO(app->Engine, "key Primary+j --wait");
        DO(app->Engine, "assert saves text == 1");

        CHECK(UI::Input::SetBinding(HotkeyBindingApp::s_save, Primary(u'l')).Applied());
        DO(app->Engine, "key Primary+j --wait");
        DO(app->Engine, "key Primary+l --wait");
        DO(app->Engine, "assert saves text == 2");

        const UI::Input::BindingChangeResult taken = UI::Input::SetBinding(HotkeyBindingApp::s_save, Primary(u'k'));
        CHECK(taken.Status == UI::Input::BindingChangeStatus::Conflict && taken.Conflict.ExistingHandle == HotkeyBindingApp::s_find);
        CHECK(SStr_Compare(taken.Conflict.ExistingActionId, S("hk.find")) == 0 && BoundTo(HotkeyBindingApp::s_save, Primary(u'l')));
        const UI::Input::BindingChangeResult builtin = UI::Input::SetBinding(HotkeyBindingApp::s_save, Primary(u'c'));
        CHECK(builtin.Status == UI::Input::BindingChangeStatus::Conflict && SStr_Compare(builtin.Conflict.ExistingActionId, S("edit.copy")) == 0);

        const Input::KeyChord twice[] = { Primary(u'l'), Primary(u'l') };
        CHECK(UI::Input::SetBindings(HotkeyBindingApp::s_save, twice).Status == UI::Input::BindingChangeStatus::DuplicateBinding);
        CHECK(UI::Input::SetBinding(HotkeyBindingApp::s_save, Primary(u'L')).Status == UI::Input::BindingChangeStatus::InvalidBinding);
        CHECK(UI::Input::SetBinding(HotkeyBindingApp::s_save, { Input::Key::FromCode(Input::KeyCode::ShiftLeft), 0 }).Status
              == UI::Input::BindingChangeStatus::InvalidBinding);
        CHECK(UI::Input::SetBinding(UI::Input::Builtins::Copy, Primary(u'l')).Status == UI::Input::BindingChangeStatus::Locked);
        CHECK(!UI::Input::BeginCapture(UI::Input::Builtins::Copy));
        CHECK(UI::Input::SetBinding(UI::Input::Builtins::CloseTab, Primary(u'q')).Applied());
        CHECK(BoundTo(UI::Input::Builtins::CloseTab, Primary(u'q')));
        CHECK(UI::Input::ResetBindings(UI::Input::Builtins::CloseTab).Applied() && BoundTo(UI::Input::Builtins::CloseTab, Primary(u'w')));

        CHECK(UI::Input::ClearBindings(HotkeyBindingApp::s_save).Applied() && UI::Input::GetBindings(HotkeyBindingApp::s_save).Count == 0);
        DO(app->Engine, "key Primary+l --wait");
        DO(app->Engine, "assert saves text == 2");
        CHECK(UI::Input::ResetBindings(HotkeyBindingApp::s_save).Applied() && BoundTo(HotkeyBindingApp::s_save, Primary(u'j')));

        CHECK(UI::Input::SetBinding(HotkeyBindingApp::s_find, Primary(u'm')).Applied());
        UI::Input::ResetAllBindings();
        CHECK(BoundTo(HotkeyBindingApp::s_find, Primary(u'k')));
        Close(app);
    }

    struct LetterHotkeyApp
    {
        static inline UI::Input::ActionHandle Reply = {};
        static inline UI::Markdown::State* Document = nullptr;
        static inline UI::ChatView::State* Chat = nullptr;
        static inline UI::TextInput::State* Field = nullptr;
        static inline UI::TextInput::State* Fixed = nullptr;
        static inline UI::TextEditor::State* Viewer = nullptr;
        static inline u32 Replies = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Reply = UI::Input::RegisterAction(S("letters.reply"), UI::Input::ActionOptions{}.Label(S("Reply")).Default(Input::KeyChord{ Input::Keys::Character(u'r'), 0 }));
            Document = UI::Markdown::MakeState();
            UI::Markdown::SetText(Document, S("markdown"), 8);
            Chat = UI::ChatView::MakeState();
            Field = UI::TextInput::MakeState();
            Fixed = UI::TextInput::MakeState();
            Viewer = UI::TextEditor::MakeState();
            Replies = 0;
        }
        static void Shutdown()
        {
            UI::Markdown::ReleaseState(Document);
            UI::ChatView::ReleaseState(Chat);
            UI::TextInput::ReleaseState(Field);
            UI::TextInput::ReleaseState(Fixed);
            UI::TextEditor::ReleaseState(Viewer);
        }
        static void Build()
        {
            using namespace UI;
            if (UI::Input::Use(Reply)) ++Replies;
            BeginContainer(S("root"), ElementOptions{}.Width(SizeFill()).Height(SizeFill()).Column().Gap(8));
            Text(S("text"), SString_Literal(GetArena(), S("text")), TextOptions{}.Selectable());
            Markdown::Build(S("markdown"), Document, Markdown::Options{}.Mode(Markdown::Mode::ReadOnly));
            TextInput::Build(S("fixed"), Fixed, TextInput::Options{}.ReadOnly());
            TextEditor::Build(S("viewer"), Viewer, TextEditor::Options{}.ReadOnly().Height(SizePixels(60)));
            ChatView::Begin(S("chat"), Chat, {}, ChatView::Options{}.Height(SizePixels(60)));
            ChatView::End(Chat);
            TextInput::Build(S("field"), Field);
            EndContainer();
        }
    };

    void Hotkey_PlainLetter_FiresUnlessTheFocusTakesText()
    {
        using App = LetterHotkeyApp;
        Session* app = OpenFor<App>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");
        const SChar* readOnly[] = { S("text"), S("markdown"), S("fixed"), S("viewer"), S("chat") };
        for (u32 i = 0; i < LoopUI::ArrayCount(readOnly); ++i)
        {
            SChar line[64];
            SStr_Format(line, S("click %s"), readOnly[i]);
            Do(engine, line, __LINE__);
            DO(engine, "key r --wait");
            CHECK(App::Replies == i + 1);
        }
        const u32 before = App::Replies;
        DO(engine, "type field r");
        DO(engine, "assert field value == r");
        CHECK(App::Replies == before);
        Close(app);
    }

    struct UnusedKeysApp
    {
        enum : u32 { OnSlider, OnSplit, OnRadio, OnCalendar, OnList, OnTree, OnTable, OnGrid, Count };

        static inline UI::Input::ActionHandle Reply = {};
        static inline UI::SplitView::State* SplitState = nullptr;
        static inline UI::Calendar::State* CalendarState = nullptr;
        static inline UI::ListView::State* ListState = nullptr;
        static inline UI::TreeView::State* TreeState = nullptr;
        static inline UI::TableView::State* TableState = nullptr;
        static inline UI::GridView::State* GridState = nullptr;
        static inline UI::ElementID Page = {};
        static inline u32 Shown = 0;
        static inline u32 Replies = 0;
        static inline u32 Undos = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Reply = UI::Input::RegisterAction(S("unused.reply"), UI::Input::ActionOptions{}.Label(S("Reply")).Default(Input::KeyChord{ Input::Keys::Character(u'r'), 0 }));
            SplitState = UI::SplitView::MakeState();
            CalendarState = UI::Calendar::MakeState();
            ListState = UI::ListView::MakeState();
            TreeState = UI::TreeView::MakeState();
            TableState = UI::TableView::MakeState();
            GridState = UI::GridView::MakeState();
            Shown = Replies = Undos = 0;
        }

        static void Shutdown()
        {
            UI::SplitView::ReleaseState(SplitState);
            UI::Calendar::ReleaseState(CalendarState);
            UI::ListView::ReleaseState(ListState);
            UI::TreeView::ReleaseState(TreeState);
            UI::TableView::ReleaseState(TableState);
            UI::GridView::ReleaseState(GridState);
        }

        static void Build()
        {
            if (UI::Input::Use(Reply)) ++Replies;
            Page = UI::BeginContainer(S("page"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Overflow(UI::Overflow::Auto)).ID;
            BuildShown();
            UI::MakeElement(S("rest"), UI::ElementOptions{}.Width(UI::SizePixels(3000)).Height(UI::SizePixels(3000)).FlexShrink(0));
            UI::EndContainer();
            if (UI::Input::Use(UI::Input::Builtins::Undo)) ++Undos;
        }

    private:
        static void BuildShown()
        {
            using namespace UI;
            const auto width = SizePixels(300);
            const auto height = SizePixels(120);
            switch (Shown)
            {
            case OnSlider: UI::Slider::Build(S("slider"), 0.5f, UI::Slider::Options{}.Width(width).FlexShrink(0)); break;
            case OnSplit:
                SplitView::Begin(S("split"), SplitState, SplitView::Options{}.Width(width).Height(height).FlexShrink(0));
                for (u32 i = 0; i < 2; ++i)
                {
                    SplitView::BeginItem(SplitState, i);
                    SplitView::EndItem(SplitState);
                }
                SplitView::End(SplitState);
                break;
            case OnRadio:
            {
                const RadioGroup::Item items[] = { { SString_Literal(GetArena(), S("One")) }, { SString_Literal(GetArena(), S("Two")) } };
                RadioGroup::Build(S("radio"), items, 2, 0);
                break;
            }
            case OnCalendar: UI::Calendar::Build(S("calendar"), CalendarState, UI::Calendar::Date{ 2026, 5, 10 }); break;
            case OnList:
            {
                static ListView::RowInfo rows[] = { { .Key = 1, .Height = UI::SizePixels(24) }, { .Key = 2, .Height = UI::SizePixels(24) } };
                ListView::Begin(S("list"), ListState, { .Rows = { rows, 2 } }, ListView::Options{}.Width(width).Height(height).FlexShrink(0));
                for (i64 row = 0; row < 2; ++row)
                {
                    ListView::BeginRow(ListState, row);
                    ListView::EndRow(ListState);
                }
                ListView::End(ListState);
                break;
            }
            case OnTree:
            {
                static const TreeView::Node nodes[] = { { 1, 0, false }, { 2, 0, false } };
                TreeView::Begin(S("tree"), TreeState, { .Nodes = nodes, .NodeCount = 2, .ShowHeader = false }, TreeView::Options{}.Width(width).Height(height).FlexShrink(0));
                for (i64 row = TreeView::FirstVisibleRow(TreeState); row < TreeView::LastVisibleRow(TreeState); ++row)
                {
                    TreeView::BeginRow(TreeState, row);
                    TreeView::EndRow(TreeState);
                }
                TreeView::End(TreeState);
                break;
            }
            case OnTable:
            {
                static const u64 ids[] = { 1, 2 };
                TableView::Column column = { .Header = S("Name") };
                TableView::Begin(S("table"), TableState, { .ItemCount = 2, .RowIDs = ids, .RowHeight = UI::SizePixels(24), .Columns = &column, .ColumnCount = 1 }, TableView::Options{}.Width(width).Height(height).FlexShrink(0));
                for (i64 row = TableView::FirstVisibleRow(TableState); row < TableView::LastVisibleRow(TableState); ++row)
                {
                    TableView::BeginRow(TableState, row, ids[row]);
                    TableView::EndRow(TableState);
                }
                TableView::End(TableState);
                break;
            }
            case OnGrid:
            {
                static const GridView::ItemInfo items[] = { { .Key = 1 }, { .Key = 2 } };
                GridView::Begin(S("grid"), GridState, { .Items = items, .ItemCount = 2, .Columns = 2, .ItemHeight = UI::SizePixels(40) }, GridView::Options{}.Width(width).Height(height).FlexShrink(0));
                for (i64 i = GridView::FirstVisibleItem(GridState); i < GridView::LastVisibleItem(GridState); ++i)
                {
                    GridView::BeginItem(GridState, i);
                    GridView::EndItem(GridState);
                }
                GridView::End(GridState);
                break;
            }
            }
        }
    };

    void Hotkey_KeysAControlDoesNotUse_ReachShortcutsAndScrolling()
    {
        using App = UnusedKeysApp;
        Session* app = OpenFor<App>();
        Automation::Engine* engine = app->Engine;
        struct Case
        {
            const SChar* Click;
            const SChar* Scrolls[2];
            const SChar* Keeps;
        };
        const Case cases[App::Count] = {
            { S("click slider"), { S("space") }, S("arrow-down") },
            { S("click --in split __handle"), { S("space"), S("arrow-down") }, S("arrow-right") },
            { S("click --in radio __item:0"), {}, S("space") },
            { S("click --in calendar calendar:20260512"), {}, S("space") },
            { S("click --in list __row:1"), { S("space"), S("arrow-right") }, S("arrow-down") },
            { S("click --in tree __row:1"), { S("space") }, S("arrow-right") },
            { S("click --in table __row:1"), { S("space"), S("arrow-right") }, S("arrow-down") },
            { S("click --in grid __item:1"), {}, S("space") },
        };
        const auto press = [&](const Case& test, const SChar* key) {
            UI::ScrollTo(App::Page, {});
            DO(engine, "step 2");
            Do(engine, test.Click, __LINE__);
            DO(engine, "step 2");
            SChar line[64];
            SStr_Format(line, S("key %s --wait"), key);
            Do(engine, line, __LINE__);
            const UI::Element* page = UI::GetElement(App::Page);
            return page->Scroll.TargetX != 0.0f || page->Scroll.TargetY != 0.0f;
        };
        for (u32 i = 0; i < App::Count; ++i)
        {
            App::Shown = i;
            press(cases[i], S("r"));
            CHECK(App::Replies == i + 1);
            press(cases[i], S("Primary+z"));
            CHECK(App::Undos == i + 1);
            for (const SChar* key : cases[i].Scrolls)
                if (key) CHECK(press(cases[i], key));
            CHECK(!press(cases[i], cases[i].Keeps));
        }
        const auto hold = [&] {
            EventQueue::Queue* queue = Host::GetEvents(app->Host);
            EventQueue::Sink(queue).Key(Input::Keys::Space, Input::KeyPhase::Press, 0);
            for (u32 i = 0; i < 3; ++i) EventQueue::Sink(queue).Key(Input::Keys::Space, Input::KeyPhase::Repeat, 0);
            DO(engine, "step 10");
            EventQueue::Sink(queue).Key(Input::Keys::Space, Input::KeyPhase::Release, 0);
            DO(engine, "step 2");
            return UI::GetElement(App::Page)->Scroll.TargetY;
        };
        CHECK(hold() == 0.0f);
        App::Shown = App::OnSlider;
        press(cases[App::OnSlider], S("arrow-right"));
        const f32 page = UI::GetElement(App::Page)->Geometry.ContentRect.Bottom - UI::GetElement(App::Page)->Geometry.ContentRect.Top;
        CHECK(hold() > page);
        Close(app);
    }

    void Hotkey_Capture_UpdatesOnlyAcceptedChords()
    {
        Session* app = OpenFor<HotkeyBindingApp>();
        DO(app->Engine, "step 1");
        CHECK(UI::Input::BeginCapture(HotkeyBindingApp::s_save));
        DO(app->Engine, "key Primary+l --wait");
        UI::Input::CaptureResult result = UI::Input::GetCaptureResult();
        CHECK(result.State == UI::Input::CaptureState::Applied && result.Chord == Primary(u'l') && BoundTo(HotkeyBindingApp::s_save, Primary(u'l')));
        DO(app->Engine, "assert saves text == 0");

        CHECK(UI::Input::BeginCapture(HotkeyBindingApp::s_save));
        DO(app->Engine, "key escape --wait");
        CHECK(UI::Input::GetCaptureResult().State == UI::Input::CaptureState::Cancelled && BoundTo(HotkeyBindingApp::s_save, Primary(u'l')));

        CHECK(UI::Input::BeginCapture(HotkeyBindingApp::s_save));
        DO(app->Engine, "key Primary+k --wait");
        result = UI::Input::GetCaptureResult();
        CHECK(result.State == UI::Input::CaptureState::Rejected && result.Change.Status == UI::Input::BindingChangeStatus::Conflict);
        CHECK(BoundTo(HotkeyBindingApp::s_save, Primary(u'l')));

        CHECK(UI::Input::BeginCapture(HotkeyBindingApp::s_save));
        UI::Input::CancelCapture();
        CHECK(UI::Input::GetCaptureResult().State == UI::Input::CaptureState::Cancelled);

        CHECK(UI::Input::BeginCapture(HotkeyBindingApp::s_save, 1));
        DO(app->Engine, "key Primary+m --wait");
        UI::Input::BindingView bindings = UI::Input::GetBindings(HotkeyBindingApp::s_save);
        CHECK(bindings.Count == 2 && bindings.Items[0].Chord == Primary(u'l') && bindings.Items[1].Chord == Primary(u'm'));
        CHECK(UI::Input::BeginCapture(HotkeyBindingApp::s_save, 0));
        DO(app->Engine, "key Primary+u --wait");
        bindings = UI::Input::GetBindings(HotkeyBindingApp::s_save);
        CHECK(bindings.Count == 2 && bindings.Items[0].Chord == Primary(u'u') && bindings.Items[1].Chord == Primary(u'm'));
        CHECK(!UI::Input::BeginCapture(HotkeyBindingApp::s_save, 3));

        DO(app->Engine, "type capture_field a");
        EventQueue::Queue* queue = Host::GetEvents(app->Host);
        CHECK(UI::Input::BeginCapture(HotkeyBindingApp::s_save));
        EventQueue::Sink(queue).Key(Input::Keys::Escape, Input::KeyPhase::Press, 0);
        DO(app->Engine, "step 1");
        CHECK(UI::Input::GetCaptureResult().State == UI::Input::CaptureState::Cancelled);
        EventQueue::Sink(queue).Key(Input::Keys::Escape, Input::KeyPhase::Repeat, 0);
        EventQueue::Sink(queue).Key(Input::Keys::Escape, Input::KeyPhase::Release, 0);
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert capture_field state.keyboardFocus == active");

        CHECK(UI::Input::BeginCapture(HotkeyBindingApp::s_save));
        const Input::Key key = Input::Keys::Character(u'x');
        EventQueue::Sink(queue).Key(key, Input::KeyPhase::Press, 0);
        DO(app->Engine, "step 1");
        CHECK(UI::Input::GetCaptureResult().State == UI::Input::CaptureState::Applied);
        EventQueue::Sink(queue).Text(u'x');
        EventQueue::Sink(queue).Key(key, Input::KeyPhase::Repeat, 0);
        EventQueue::Sink(queue).Text(u'x');
        EventQueue::Sink(queue).Key(key, Input::KeyPhase::Release, 0);
        EventQueue::Sink(queue).Text(u'b');
        DO(app->Engine, "wait");
        DO(app->Engine, "assert capture_field value == ab");
        EventQueue::Sink(queue).Text(u'c');
        EventQueue::Sink(queue).Key(Input::Keys::Character(u't'), Input::KeyPhase::Press, Input::GetPrimaryModifier());
        EventQueue::Sink(queue).Text(u'd');
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert capture_field value == abcd");
        Close(app);
    }

    void Hotkey_QueuedPresses_DispatchInOrder()
    {
        Session* app = OpenFor<HotkeyBindingApp>();
        DO(app->Engine, "step 1");
        EventQueue::Queue* queue = Host::GetEvents(app->Host);
        const u16 primary = Input::GetPrimaryModifier();
        for (u32 i = 0; i < 3; i++)
        {
            EventQueue::Sink(queue).Key(Input::Keys::Character(u'j'), Input::KeyPhase::Press, primary);
            EventQueue::Sink(queue).Key(Input::Keys::Character(u'j'), Input::KeyPhase::Release, primary);
        }
        DO(app->Engine, "step 1");
        CHECK(HotkeyBindingApp::s_rawSaves == 3);
        DO(app->Engine, "step 5");
        DO(app->Engine, "assert saves text == 3");

        HotkeyBindingApp::s_disableFindFirst = true;
        DO(app->Engine, "key Primary+k --wait");
        DO(app->Engine, "assert finds text == 1");
        HotkeyBindingApp::s_disableFindFirst = false;

        for (u32 i = 0; i < 2; i++)
        {
            EventQueue::Sink(queue).Key(Input::Keys::Character(u'j'), Input::KeyPhase::Press, primary);
            EventQueue::Sink(queue).Key(Input::Keys::Character(u'j'), Input::KeyPhase::Release, primary);
        }
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert saves text == 4");
        CHECK(UI::Input::BeginCapture(HotkeyBindingApp::s_find));
        DO(app->Engine, "wait");
        CHECK(UI::Input::GetCaptureResult().State == UI::Input::CaptureState::Rejected);
        DO(app->Engine, "assert saves text == 4");
        Close(app);
    }

    void Hotkey_RepeatedBeforeTab_FiresBeforeFocusMoves()
    {
        Session* app = OpenFor<HotkeyBindingApp>();
        auto* queue = Host::GetEvents(app->Host);
        for (u32 i = 0; i < 2; ++i)
        {
            EventQueue::Sink(queue).Key(Input::Keys::Character(u'j'), Input::KeyPhase::Press, Input::GetPrimaryModifier());
            EventQueue::Sink(queue).Key(Input::Keys::Character(u'j'), Input::KeyPhase::Release, Input::GetPrimaryModifier());
        }
        EventQueue::Sink(queue).Key(Input::Keys::Character(u'k'), Input::KeyPhase::Press, Input::GetPrimaryModifier());
        EventQueue::Sink(queue).Key(Input::Keys::Tab, Input::KeyPhase::Press, 0);
        EventQueue::Sink(queue).Text(u'x');
        DO(app->Engine, "step 1");
        CHECK(HotkeyBindingApp::s_saves == 1 && HotkeyBindingApp::s_finds == 0);
        DO(app->Engine, "step 1");
        CHECK(HotkeyBindingApp::s_saves == 2 && HotkeyBindingApp::s_finds == 1);
        DO(app->Engine, "assert capture_field state.keyboardFocus == none");
        DO(app->Engine, "wait");
        DO(app->Engine, "assert capture_field value == x");
        Close(app);
    }

    static Json::Value ReadConfigJson(SArena* arena, const SChar* path)
    {
        byte* bytes = nullptr;
        u64 size = 0;
        if (!FileSystem::ReadEntireFile(path, arena, &bytes, &size, 1 << 20)) return {};
        SChar* text = SArena_PushArrayRaw<SChar>(arena, size + 1);
        const u32 units = SStr_FromUtf8((const char*)bytes, (u32)size, text, (u32)size);
        return Json::Parse(arena, text, units);
    }

    void Hotkey_PersistedBindings_SurviveDefaultChanges()
    {
        LoopTest::TempDir directory(S("hotkey"));
        SChar config[FileSystem::MaxPathLength];
        if (!CHECK(directory.Ready && directory.Join(S("config.json"), config, FileSystem::MaxPathLength))) return;
        HotkeyBindingApp::s_withLater = false;

        Session* app = OpenFor<HotkeyBindingApp>(directory);
        CHECK(UI::Input::SetBinding(HotkeyBindingApp::s_save, Primary(u'l')).Applied());
        CHECK(UI::Input::ClearBindings(HotkeyBindingApp::s_find).Applied());
        Close(app);

        app = OpenFor<HotkeyBindingApp>(directory);
        CHECK(BoundTo(HotkeyBindingApp::s_save, Primary(u'l')) && UI::Input::GetBindings(HotkeyBindingApp::s_find).Count == 0);
        DO(app->Engine, "key Primary+l --wait");
        DO(app->Engine, "assert saves text == 1");
        CHECK(UI::Input::SetBinding(HotkeyBindingApp::s_save, Primary(u'm')).Applied());
        Close(app);

        HotkeyBindingApp::s_withLater = true;
        app = OpenFor<HotkeyBindingApp>(directory);
        CHECK(BoundTo(HotkeyBindingApp::s_save, Primary(u'm')) && UI::Input::GetBindings(HotkeyBindingApp::s_later).Count == 0);
        CHECK(UI::Input::SetBinding(HotkeyBindingApp::s_save, Primary(u'l')).Applied());
        Close(app);

        app = OpenFor<HotkeyBindingApp>(directory);
        CHECK(BoundTo(HotkeyBindingApp::s_later, Primary(u'm')));
        Close(app);
        HotkeyBindingApp::s_withLater = false;

        const char* uppercase = "{\"hotkeys\":{\"hk.save\":[{\"character\":\"L\",\"modifiers\":[\"primary\"]}]}}";
        if (!CHECK(FileSystem::WriteEntireFileAtomic(config, uppercase, strlen(uppercase)))) return;
        app = OpenFor<HotkeyBindingApp>(directory);
        CHECK(BoundTo(HotkeyBindingApp::s_save, Primary(u'j')));
        Close(app);

        const char* stale = "{\"hotkeys\":{\"hk.gone\":[{\"character\":\"g\",\"modifiers\":[\"primary\"]}]}}";
        if (!CHECK(FileSystem::WriteEntireFileAtomic(config, stale, strlen(stale)))) return;
        app = OpenFor<HotkeyBindingApp>(directory);
        CHECK(UI::Input::SetBinding(HotkeyBindingApp::s_save, Primary(u'l')).Applied());
        Close(app);
        {
            const SArenaTemp arena = SArena_BeginScratch();
            const Json::Value root = ReadConfigJson(arena.Arena, config);
            const Json::Value* hotkeys = Json::Get(&root, S("hotkeys"));
            CHECK(Json::IsArray(Json::Get(hotkeys, S("hk.save"))) && !Json::Get(hotkeys, S("hk.gone")));
            SArena_EndScratch(arena);
        }
    }

    struct HotkeyReclaimedTabsApp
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
            ShowNumber(S("closes"), s_closes);
            ShowNumber(S("symbols"), s_symbols);
            ShowNumber(S("groups"), s_groups);
            UI::EndContainer();
        }
    };

    void Hotkey_ReclaimedDefaults_FreeBuiltInChords()
    {
        HotkeyReclaimedTabsApp::s_reclaim = false;
        Session* app = OpenFor<HotkeyReclaimedTabsApp>();
        DO(app->Engine, "key Primary+w --wait");
        DO(app->Engine, "assert closes text == 1");
        Close(app);

        LoopTest::TempDir directory(S("reclaimed-tabs"));
        SChar config[FileSystem::MaxPathLength];
        if (!CHECK(directory.Ready && directory.Join(S("config.json"), config, FileSystem::MaxPathLength))) return;

        HotkeyReclaimedTabsApp::s_reclaim = true;
        app = OpenFor<HotkeyReclaimedTabsApp>(directory);
        CHECK(UI::Input::GetDefaultBindings(UI::Input::Builtins::CloseTab).Count == 0);
        CHECK(UI::Input::GetBindings(UI::Input::Builtins::CloseTab).Count == 0);
        CHECK(UI::Input::GetDefaultBindings(UI::Input::Builtins::NewTab).Count == 0);
        CHECK(UI::Input::GetDefaultBindings(UI::Input::Builtins::SelectTab[0]).Count == 0);

        DO(app->Engine, "key Primary+w --wait");
        DO(app->Engine, "key Primary+t --wait");
        DO(app->Engine, "key Primary+1 --wait");
        DO(app->Engine, "assert closes text == 1");
        DO(app->Engine, "assert symbols text == 1");
        DO(app->Engine, "assert groups text == 1");

        CHECK(UI::Input::SetBinding(HotkeyReclaimedTabsApp::s_close, Primary(u'q')).Applied());
        UI::Input::ResetAllBindings();
        CHECK(BoundTo(HotkeyReclaimedTabsApp::s_close, Primary(u'w')));
        CHECK(UI::Input::GetBindings(UI::Input::Builtins::CloseTab).Count == 0);
        Close(app);

        {
            const SArenaTemp arena = SArena_BeginScratch();
            const Json::Value root = ReadConfigJson(arena.Arena, config);
            const Json::Value* hotkeys = Json::Get(&root, S("hotkeys"));
            CHECK(!hotkeys || !Json::Get(hotkeys, S("tabs.close")));
            SArena_EndScratch(arena);
        }
        HotkeyReclaimedTabsApp::s_reclaim = false;
    }
}
