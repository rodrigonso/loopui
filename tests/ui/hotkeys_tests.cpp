#include "tests/ui/support.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/controls/text_input.h"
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

    void Hotkey_Capture_UpdatesOnlyAcceptedChords()
    {
        Session* app = OpenFor<HotkeyBindingApp>();
        DO(app->Engine, "wait --frames 1");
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
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::Input::GetCaptureResult().State == UI::Input::CaptureState::Cancelled);
        EventQueue::Sink(queue).Key(Input::Keys::Escape, Input::KeyPhase::Repeat, 0);
        EventQueue::Sink(queue).Key(Input::Keys::Escape, Input::KeyPhase::Release, 0);
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert capture_field state.keyboardFocus == active");

        CHECK(UI::Input::BeginCapture(HotkeyBindingApp::s_save));
        const Input::Key key = Input::Keys::Character(u'x');
        EventQueue::Sink(queue).Key(key, Input::KeyPhase::Press, 0);
        DO(app->Engine, "wait --frames 1");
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
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert capture_field value == abcd");
        Close(app);
    }

    void Hotkey_QueuedPresses_DispatchInOrder()
    {
        Session* app = OpenFor<HotkeyBindingApp>();
        DO(app->Engine, "wait --frames 1");
        EventQueue::Queue* queue = Host::GetEvents(app->Host);
        const u16 primary = Input::GetPrimaryModifier();
        for (u32 i = 0; i < 3; i++)
        {
            EventQueue::Sink(queue).Key(Input::Keys::Character(u'j'), Input::KeyPhase::Press, primary);
            EventQueue::Sink(queue).Key(Input::Keys::Character(u'j'), Input::KeyPhase::Release, primary);
        }
        DO(app->Engine, "wait --frames 1");
        CHECK(HotkeyBindingApp::s_rawSaves == 3);
        DO(app->Engine, "wait --frames 5");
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
        DO(app->Engine, "wait --frames 1");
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
        DO(app->Engine, "wait --frames 1");
        CHECK(HotkeyBindingApp::s_saves == 1 && HotkeyBindingApp::s_finds == 0);
        DO(app->Engine, "wait --frames 1");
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
