#include "tests/ui/interaction_app.h"
#include "tests/controls/src/automation.h"
#include "loopui/runtime/clipboard.h"
#include "harness/cli/view/activity.h"
#include "harness/cli/view/preview.h"
#include "loopui/entry_internal.h"
#include "loopui/automation/live_frame_internal.h"
#include "loopui/runtime/tasks_internal.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/platform/windowing/windowing_internal.h"

namespace UiTests
{
    void Tasks_SubmittedWork_ReportsCompletion()
    {
        Session* app = Open<0>();
        DO(app->Engine, "click submit_task");
        DO(app->Engine, "wait completions text == 1");
        Close(app);
    }

    void Tasks_SpinnerActive_DeliversCompletion()
    {
        Session* app = Open<0>({ 640, 480 }, false);
        DO(app->Engine, "click submit_spinning_task");
        DO(app->Engine, "assert busy");
        DO(app->Engine, "wait completions text == 1");
        DO(app->Engine, "assert busy missing");
        Close(app);
    }

    void Host_ParallelContexts_IsolateBackgroundWork()
    {
        Session* a = Open<0>();
        Session* b = Open<1>();
        int dataA = 11, dataB = 22;
        Host::BindContext(Host::GetContext(a->Host));
        CHECK(Host::GetAppData() == nullptr);
        CHECK(Host::GetAppData<int>() == nullptr);
        Host::SetAppData(&dataA);
        Host::BindContext(Host::GetContext(b->Host));
        CHECK(Host::GetAppData<int>() == nullptr);
        Host::SetAppData(&dataB);
        Host::BindContext(Host::GetContext(a->Host));
        CHECK(Host::GetAppData() == &dataA);
        CHECK(Host::GetAppData<int>() == &dataA);
        Host::BindContext(Host::GetContext(b->Host));
        CHECK(Host::GetAppData<int>() == &dataB);
        DO(a->Engine, "click submit_slow_task");
        CHECK(Tasks::Internal::Snapshot(Host::GetEvents(a->Host)).InFlight == 1);
        CHECK(Tasks::Internal::Snapshot(Host::GetEvents(b->Host)).InFlight == 0);
        DO(b->Engine, "wait --timeout-ms 1000");
        Close(a);
        DO(b->Engine, "click submit_task");
        DO(b->Engine, "wait completions text == 1");
        Close(b);
    }

    void Host_ContextShutdown_RejectsAsyncWorkUntilReplacement()
    {
        Host::Config config = {};
        config.Build = [] {};
        config.Shutdown = []
        {
            CHECK(!Tasks::IsValid(Tasks::SubmitDelayed(nullptr, nullptr, nullptr, 1)));
            CHECK(!Http::Start({ .Url = S("https://example.test/closed") }));
            CHECK(!Desktop::PickFolder({}, nullptr).IsValid());
            CHECK(EventQueue::DrainCalls(EventQueue::Current()) == 0);
        };
        auto* host = Host::CreateOffscreen({});
        Host::AppServices services = {};
        services.Runtime.Http.Send = [](void*, Http::RequestId, const Http::Request&) { return true; };
        Host::CreateApp(host, &config, nullptr, services);
        bool invoked = false;
        EventQueue::Call(Host::GetEvents(host), [](void* data) { *static_cast<bool*>(data) = true; }, &invoked);
        Host::DestroyApp(host);
        config.Shutdown = nullptr;
        Host::CreateApp(host, &config, nullptr, services);
        Host::Step(host, 16667);
        CHECK(!invoked);
        CHECK(Tasks::IsValid(Tasks::SubmitDelayed(nullptr, nullptr, nullptr, 1)));
        CHECK(Http::Start({ .Url = S("https://example.test/open") }).IsValid());
        CHECK(Desktop::PickFolder({}, nullptr).IsValid());
        Host::Destroy(host);
    }

    void Host_RepostedCallbacks_WaitForNextFrame()
    {
        auto* app = Open<0>();
        auto* queue = Host::GetEvents(app->Host);
        bool nested = false;
        bool sibling = false;
        EventQueue::Call(queue, [](void* data)
        {
            EventQueue::Call(EventQueue::Current(), [](void* flag) { *static_cast<bool*>(flag) = true; }, data);
        }, &nested);
        EventQueue::Call(queue, [](void* flag) { *static_cast<bool*>(flag) = true; }, &sibling);
        Host::Step(app->Host, 16667);
        CHECK(sibling && !nested);
        Host::Step(app->Host, 16667);
        CHECK(nested);
        Close(app);
    }

    void Host_MixedInput_DeliversInOrderWithoutHoldingNativeEvents()
    {
        Session* app = Open<0>();
        DO(app->Engine, "click name");
        auto* queue = Host::GetEvents(app->Host);
        EventQueue::Sink(queue).Text(u'b');
        CHECK(EventQueue::Post(queue, { .Kind = Input::EventKind::Text, .CodePoint = u'a' }, true));
        EventQueue::Sink(queue).Text(u'c');
        Host::Step(app->Host, 16667);
        DO(app->Engine, "assert name value == bac");
        DO(app->Engine, "type d");
        DO(app->Engine, "assert name value == bacd");
        const auto driver = Host::GetAutomationState();
        CHECK(!driver.Authorized && !driver.Connected && !driver.HasPointer);
        FAILS(app->Engine, "wait --user-idle", "invalid_arguments");
        Close(app);
    }

    void Automation_UserIntervenes_RequiresIdleThenFreshObservation()
    {
        using Host::AutomationActivity;
        auto* app = OpenAttachedFor<HarnessInteractionApp<0>>();
        auto* engine = app->Engine;
        auto* queue = Host::GetEvents(app->Host);
        EventQueue::Sink(queue).PointerMove(10, 10);
        DO(engine, "click name");
        EventQueue::Sink(queue).Text(u'x');
        const auto& busy = FAILS(engine, "type y", "user_active");
        CHECK(Json::AsBool(ErrorDetail(busy, S("userActive"))));
        CHECK(Contains(Json::AsString(ErrorDetail(busy, S("message"))), S("wait --user-idle")));
        CHECK(Host::GetAutomationState().Activity == AutomationActivity::Yielding);
        DO(engine, "query name");
        const auto& lastBusyFrame = Host::Step(app->Host, 499999);
        CHECK(lastBusyFrame.WakeAtUs == UI::GetFrameTimeUs() + 1);
        FAILS(engine, "type y", "user_active");
        Host::Step(app->Host, 1);
        CHECK(Host::GetAutomationState().Activity == AutomationActivity::Observing);
        const auto& observe = FAILS(engine, "type y", "observation_required");
        CHECK(Contains(Json::AsString(ErrorDetail(observe, S("message"))), S("query --interactive")));
        DO(engine, "assert name value == x");
        FAILS(engine, "type y", "observation_required");
        CHECK(!Json::Get(&DO(engine, "query name"), S("hint")));
        CHECK(Host::GetAutomationState().Activity == AutomationActivity::Idle);
        DO(engine, "type y");
        DO(engine, "assert name value == xy");

        EventQueue::Sink(queue).PointerButton(Input::PointerButton::Left, true, 0);
        Host::Step(app->Host, 16667);
        Host::Step(app->Host, 600000);
        FAILS(engine, "wait --user-idle --timeout-ms 1", "user_active");
        FAILS(engine, "click increment", "user_active");
        EventQueue::Sink(queue).PointerButton(Input::PointerButton::Left, false, 0);
        const auto& idle = DO(engine, "wait --user-idle");
        CHECK(Json::AsBool(Json::Get(Json::Get(&idle, S("hint")), S("observationRequired"))));
        FAILS(engine, "click increment", "observation_required");
        DO(engine, "query increment");
        DO(engine, "click increment");
        DO(engine, "assert count text == 1");
        FAILS(engine, "wait --user-idle name", "invalid_arguments");
        Close(app);
    }

    void Automation_ObservedWait_RequiresAQuietMatchingSnapshot()
    {
        auto* app = OpenAttachedFor<HarnessInteractionApp<0>>();
        auto* engine = app->Engine;
        FAILS(engine, "step 1 --observe name", "attach_unsupported");
        DO(engine, "click name");
        EventQueue::Sink(Host::GetEvents(app->Host)).Text(u'x');
        const auto& busy = DO(engine, "wait name --observe name");
        CHECK(Json::IsNull(Json::Get(Automation::Result(busy), S("observed"))));
        CHECK(Json::AsBool(Json::Get(Json::Get(&busy, S("hint")), S("userActive"))));
        FAILS(engine, "wait --user-idle --observe name --timeout-ms 1", "user_active");
        DO(engine, "wait --user-idle --observe absent");
        FAILS(engine, "type y --observe name", "observation_required");
        EventQueue::Sink(Host::GetEvents(app->Host)).Text(u'z');
        const auto& idle = DO(engine, "wait --user-idle --observe name");
        CHECK(!Json::Get(&idle, S("hint")));
        const auto* editor = Json::Get(Automation::Result(idle), S("observed"));
        CHECK(IsText(Json::Get(editor, S("value")), S("xz")));
        DO(engine, "type y");
        DO(engine, "assert name value == xzy");
        Close(app);
    }

    void Automation_NativeInputDuringPress_CancelsWithoutClicking()
    {
        auto* app = OpenAttachedFor<HarnessInteractionApp<0>>([](void*) {
            if (UI::IsMouseButtonDown(Input::PointerButton::Left))
                EventQueue::Sink(EventQueue::Current()).Key(Input::Keys::Escape, Input::KeyPhase::Press, 0);
        });
        FAILS(app->Engine, "click increment --observe count", "interrupted");
        CHECK(!UI::IsMouseButtonDown(Input::PointerButton::Left));
        const auto driver = Host::GetAutomationState();
        CHECK(driver.Activity == Host::AutomationActivity::Yielding && !driver.PointerButtons);
        DO(app->Engine, "assert count text == 0");
        Host::Step(app->Host, 600000);
        FAILS(app->Engine, "click increment", "user_active");
        EventQueue::Sink(Host::GetEvents(app->Host)).InputReset();
        DO(app->Engine, "wait --user-idle");
        Close(app);
    }

    void Automation_StrayRelease_LeavesTheActionRunning()
    {
        auto* app = OpenAttachedFor<HarnessInteractionApp<0>>([](void*) {
            if (!UI::IsMouseButtonDown(Input::PointerButton::Left)) return;
            const auto sink = EventQueue::Sink(EventQueue::Current());
            sink.PointerButton(Input::PointerButton::Left, false, 0);
            sink.Key(Input::Keys::Enter, Input::KeyPhase::Release, 0);
            sink.Touch(Input::EventKind::TouchUp, 1, 1, 1, 0);
        });
        DO(app->Engine, "click increment");
        DO(app->Engine, "assert count text == 1");
        CHECK(Host::GetAutomationState().Activity == Host::AutomationActivity::Idle);
        Close(app);
    }

    void Automation_LostKeyRelease_ReturnsControlToTheAgent()
    {
        using Input::KeyPhase;
        auto* app = OpenAttachedFor<HarnessInteractionApp<0>>();
        const auto sink = EventQueue::Sink(Host::GetEvents(app->Host));
        const auto a = Input::Keys::Character(u'a'), c = Input::Keys::Character(u'c');
        sink.Key(a, KeyPhase::Press, 0);
        sink.Key(a, KeyPhase::Press, 0);
        sink.Key(c, KeyPhase::Press, 0);
        sink.Key(a, KeyPhase::Release, 0);
        FAILS(app->Engine, "wait --user-idle --timeout-ms 1000", "user_active");
        sink.Key(c, KeyPhase::Release, 0);
        DO(app->Engine, "wait --user-idle");

        sink.Key(Input::Keys::SuperLeft, KeyPhase::Press, Input::Modifier::Super);
        sink.Key(c, KeyPhase::Press, Input::Modifier::Super);
        FAILS(app->Engine, "wait --user-idle --timeout-ms 1000", "user_active");
        sink.Key(Input::Keys::SuperLeft, KeyPhase::Release, 0);
        DO(app->Engine, "wait --user-idle");
        Close(app);
    }

    void Automation_WindowLosesFocus_InterruptsOnlyHeldInput()
    {
        bool losesFocus = false;
        auto* app = OpenAttachedFor<HarnessInteractionApp<0>>([](void* user) {
            if (*static_cast<bool*>(user) && UI::IsMouseButtonDown(Input::PointerButton::Left))
                EventQueue::Sink(EventQueue::Current()).InputReset();
        }, &losesFocus);
        DO(app->Engine, "click name");
        EventQueue::Sink(Host::GetEvents(app->Host)).InputReset();
        DO(app->Engine, "type x");
        DO(app->Engine, "assert name value == x");
        losesFocus = true;
        FAILS(app->Engine, "click increment", "interrupted");
        CHECK(!UI::IsMouseButtonDown(Input::PointerButton::Left));
        DO(app->Engine, "assert count text == 0");
        Close(app);
    }

    void Automation_LivePointer_TracksOnlyDriverInputUntilGrantExpires()
    {
        Host::AutomationState press;
        auto* app = OpenAttachedFor<HarnessInteractionApp<0>>([](void* user) {
            if (UI::IsMouseButtonDown(Input::PointerButton::Left))
                *static_cast<Host::AutomationState*>(user) = Host::GetAutomationState();
        }, &press);
        const auto initial = Host::GetAutomationState();
        CHECK(initial.Authorized && initial.Connected && !initial.HasPointer);
        Host::Resize(app->Host, { 640, 480 }, 2);
        Host::Step(app->Host, 16667);
        DO(app->Engine, "click increment");
        CHECK(press.Activity == Host::AutomationActivity::Acting && press.IsPointerDown(Input::PointerButton::Left));
        CHECK(press.HasPointer && press.PointerPosition.X == UI::GetMousePosition().X && press.PointerPosition.Y == UI::GetMousePosition().Y);

        EventQueue::Sink(Host::GetEvents(app->Host)).PointerMove(2, 2);
        Host::Step(app->Host, 16667);
        const auto idle = Host::GetAutomationState();
        CHECK(idle.Activity == Host::AutomationActivity::Idle && idle.HasPointer && !idle.PointerButtons);
        CHECK(UI::GetMousePosition().X == 2 && idle.PointerPosition.X == press.PointerPosition.X && idle.PointerPosition.Y == press.PointerPosition.Y);

        app->Driver.ExpiresUs = UI::GetFrameTimeUs() + 100000;
        CHECK(Host::Step(app->Host, 99999).WakeAtUs == app->Driver.ExpiresUs);
        CHECK(Host::GetAutomationState().Authorized);
        Host::Step(app->Host, 1);
        const auto expired = Host::GetAutomationState();
        CHECK(!expired.Authorized && !expired.Connected && !expired.HasPointer);
        Close(app);
    }

    void Automation_LiveCommands_ReportResolvedActionsOnce()
    {
        using Kind = Host::AutomationActionKind;
        using App = AutomationActionsApp<HarnessInteractionApp<0>>;
        App::Count = 0;
        auto* app = OpenAttachedFor<App>();
        auto* engine = app->Engine;
        const auto& last = App::Last;
        DO(engine, "hover increment");
        CHECK(last.Kind == Kind::Hover && last.Hover.Position.X == Host::GetAutomationState().PointerPosition.X);
        const auto button = last.Target;
        CHECK(button.IsValid() && !SStr_Compare(UI::GetElementIDText(button), S("increment")));
        DO(engine, "click increment --count 2");
        CHECK(last.Kind == Kind::Click && last.Target == button && last.Click.Button == Input::PointerButton::Left && last.Click.Count == 2);
        DO(engine, "drag increment --by 15,0");
        CHECK(last.Kind == Kind::Drag && last.Target == button && last.Drag.To.X - last.Drag.From.X == 15);
        DO(engine, "type name a\U0001F600");
        CHECK(last.Kind == Kind::Type && last.Type.CharacterCount == 2 && last.Target != button);
        CHECK(last.Target.IsValid() && !SStr_Compare(UI::GetElementIDText(last.Target), S("name")));
        DO(engine, "key --action test.increment");
        CHECK(last.Kind == Kind::Key && last.Key == Input::Key::Character(u'i') && last.Modifiers == Input::GetPrimaryModifier());
        CHECK(App::Count == 5);

        FAILS(engine, "click absent", "missing_target");
        FAILS(engine, "pointer move 1,2", "attach_unsupported");
        EventQueue::Sink(Host::GetEvents(app->Host)).Text(u'x');
        FAILS(engine, "click increment", "user_active");
        CHECK(App::Count == 5);
        DO(engine, "wait --user-idle");
        CHECK(last.Kind == Kind::Wait);
        FAILS(engine, "type y", "observation_required");
        DO(engine, "query increment");
        CHECK(last.Kind == Kind::Query && !last.Target && App::Count == 7);
        Close(app);

        app = OpenFor<App>();
        DO(app->Engine, "click increment");
        DO(app->Engine, "query increment");
        CHECK(App::Count == 7);
        Close(app);
    }

    struct AutomationPermissionApp
    {
        static inline Controls::PermissionDialog Prompt;
        static void Initialize(SArena*, SArena*, const SChar*) { Prompt = { UI::Modal::MakeState() }; }
        static void Build() { Prompt.Build(Host::GetAutomationState().PendingRequest); }
        static void Shutdown() { UI::Modal::ReleaseState(Prompt.Dialog); }
    };

    void Automation_AttachRequests_DenyUntilAppOptsIn()
    {
        using Mode = Host::AutomationPermissionMode;
        auto config = ConfigFor<AutomationPermissionApp>();
        config.Automation = Host::AutomationMode::Attach;
        auto* app = OpenApp(config);
        const auto denied = Host::BeginAutomationRequest(app->Host, 123, S("client"));
        CHECK(!denied.Allowed && !denied.Pending.Id);
        Host::SetAutomationPermissionMode(Mode::Allow);
        const auto allowed = Host::BeginAutomationRequest(app->Host, 123, S("client"));
        CHECK(allowed.Allowed && !allowed.Pending.Id);

        Host::SetAutomationPermissionMode(Mode::AppPrompt);
        const auto& first = Host::BeginAutomationRequest(app->Host, 123, S("client"));
        const auto request = Host::GetAutomationState().PendingRequest;
        CHECK(!first.Allowed && request.Id && request.ProcessId == 123);
        DO(app->Engine, "step 2");
        DO(app->Engine, "click --name Deny --wait");
        CHECK(!first.Pending.Id && !first.Allowed);

        const auto& second = Host::BeginAutomationRequest(app->Host, 124, S("other client"));
        const u64 id = second.Pending.Id;
        CHECK(!Host::RespondToAutomationRequest(request.Id, true));
        Host::SetAutomationPermissionMode(Mode::Deny);
        DO(app->Engine, "step 2");
        DO(app->Engine, "click --name \"Allow control\" --wait");
        CHECK(!second.Pending.Id && second.Allowed);
        CHECK(!Host::RespondToAutomationRequest(id, false));
        Close(app);
    }

    void Automation_UnansweredRequest_ExpiresInIdleWindow()
    {
        auto* app = OpenFor<AutomationPermissionApp>();
        Host::SetAutomationPermissionMode(Host::AutomationPermissionMode::AppPrompt);
        const auto& decision = Host::BeginAutomationRequest(app->Host, 123, S("client"));
        const u64 id = decision.Pending.Id;
        const u64 deadline = UI::GetFrameTimeUs() + 60000000;
        DO(app->Engine, "step 2");
        DO(app->Engine, "assert --name \"Allow control\"");
        const auto& last = Host::Step(app->Host, deadline - UI::GetFrameTimeUs() - 1);
        CHECK(last.WakeAtUs == deadline && decision.Pending.Id == id);
        Host::Step(app->Host, 1);
        CHECK(!decision.Pending.Id && !decision.Allowed);
        CHECK(!Host::RespondToAutomationRequest(id, true));
        DO(app->Engine, "assert --name \"Allow control\" missing");
        Close(app);
    }

    void Automation_ActionDelay_SpacesOnlyLiveInputsAcrossConnections()
    {
        using App = AutomationActionsApp<HarnessInteractionApp<0>>;
        auto* app = OpenAttachedFor<App>();
        auto* engine = app->Engine;
        Host::SetAutomationActionDelay(300);
        const u64 start = UI::GetFrameTimeUs();
        DO(engine, "key --action test.increment");
        CHECK(App::LastAtUs == start);
        Automation::SetConnected(engine, false);
        Host::Step(app->Host, 50000);
        Automation::SetConnected(engine, true);
        DO(engine, "query increment");
        DO(engine, "assert count text == 1");
        CHECK(UI::GetFrameTimeUs() < start + 300000);
        DO(engine, "key --action test.increment");
        CHECK(App::LastAtUs == start + 300000);

        Host::SetAutomationActionDelay(0);
        const u64 now = UI::GetFrameTimeUs();
        DO(engine, "key --action test.increment");
        CHECK(App::LastAtUs == now);
        Close(app);

        app = OpenFor<HarnessInteractionApp<0>>();
        Host::SetAutomationActionDelay(600);
        const u64 offscreen = UI::GetFrameTimeUs();
        DO(app->Engine, "key --action test.increment");
        DO(app->Engine, "key --action test.increment");
        CHECK(UI::GetFrameTimeUs() < offscreen + 600000);
        Close(app);
    }

    void Automation_ActionDelay_StopsForUserInputOrGrantExpiry()
    {
        bool intervene = false;
        auto* app = OpenAttachedFor<HarnessInteractionApp<0>>([](void* user) {
            auto& pending = *static_cast<bool*>(user);
            if (!pending) return;
            pending = false;
            EventQueue::Sink(EventQueue::Current()).Text(u'x');
        }, &intervene);
        Host::SetAutomationActionDelay(600);
        DO(app->Engine, "type name a");
        intervene = true;
        FAILS(app->Engine, "type b", "user_active");
        DO(app->Engine, "assert name value == ax");
        DO(app->Engine, "wait --user-idle");
        DO(app->Engine, "query name");
        DO(app->Engine, "type c");
        app->Driver.ExpiresUs = UI::GetFrameTimeUs() + 50000;
        FAILS(app->Engine, "type d", "authorization_expired");
        DO(app->Engine, "assert name value == axc");
        Close(app);
    }

    struct AutomationFeedbackApp : HarnessInteractionApp<0>
    {
        static inline Controls::DriverFeedback Feedback;
        static void OnAutomationAction(const Host::AutomationAction& action) { Feedback.OnAction(action); }
        static void Build()
        {
            Controls::BuildSharingStatus(Host::GetAutomationState(), Feedback);
            UI::TextInput::Build(S("field"), g->Name);
        }
    };

    void Automation_TransientFeedback_ExpiresAndYieldsToUser()
    {
        auto* app = OpenAttachedFor<AutomationFeedbackApp>();
        DO(app->Engine, "type field live");
        DO(app->Engine, "assert driver_status label == Typing");
        Host::Step(app->Host, 600000);
        DO(app->Engine, "assert driver_status label == Connected");
        DO(app->Engine, "key enter");
        DO(app->Engine, "assert driver_status label == \"Key press\"");
        EventQueue::Sink(Host::GetEvents(app->Host)).Text(u'x');
        Host::Step(app->Host, 1);
        DO(app->Engine, "assert driver_status label == \"Your turn\"");
        Close(app);
    }

    void Automation_NativeTextDuringTyping_PreservesBothInputsAndStopsNextBatch()
    {
        auto* app = OpenAttachedFor<HarnessInteractionApp<0>>([](void*) {
            if (SString_Length(UI::TextInput::Text(HarnessInteractionApp<0>::g->Name)) == 64)
                EventQueue::Sink(EventQueue::Current()).Text(u'!');
        });
        DO(app->Engine, "click name");
        const auto& interrupted = FAILS(app->Engine, "type 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdefSTOP", "interrupted");
        CHECK(Json::AsUInt(ErrorDetail(interrupted, S("completedCharacters"))) == 64);
        CHECK(Contains(Json::AsString(ErrorDetail(interrupted, S("message"))), S("query --interactive")));
        DO(app->Engine, "assert name value == 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef!");
        Close(app);
    }

    void Automation_PassiveMotion_DoesNotRedirectClickOrBlockHumanInput()
    {
        auto* app = OpenAttachedFor<HarnessInteractionApp<0>>([](void*) {
            if (UI::IsMouseButtonDown(Input::PointerButton::Left)) EventQueue::Sink(EventQueue::Current()).PointerMove(1, 1);
        });
        DO(app->Engine, "click increment");
        auto* queue = Host::GetEvents(app->Host);
        EventQueue::Sink(queue).PointerButton(Input::PointerButton::Left, true, 0);
        EventQueue::Sink(queue).PointerButton(Input::PointerButton::Left, false, 0);
        FAILS(app->Engine, "click increment", "user_active");
        DO(app->Engine, "assert count text == 1");
        Close(app);
    }

    void Host_OffscreenFrame_CreatesNoWindow()
    {
        Session* app = Open<0>();
        DO(app->Engine, "step 1");
        CHECK(!Windowing::GetMainWindow().IsValid());
        Close(app);
    }

    void Host_MultipleContexts_IsolateInputClipboardAndActions()
    {
        Session* a = Open<0>();
        Session* b = Open<1>({ 400, 300 });
        DO(a->Engine, "click name");
        DO(b->Engine, "click name");
        DO(a->Engine, "type alpha --wait");
        DO(b->Engine, "type beta --wait");
        DO(a->Engine, "assert name value == alpha");
        DO(b->Engine, "assert name value == beta");
        DO(a->Engine, "key Primary+a --wait");
        DO(a->Engine, "key Primary+c --wait");
        DO(b->Engine, "click copy --wait");
        DO(b->Engine, "key Primary+v --wait");
        DO(b->Engine, "assert copy value == \"\"");
        DO(a->Engine, "key Primary+i --wait");
        DO(a->Engine, "assert count text == 1");
        DO(b->Engine, "assert count text == 0");
        Close(b);
        Close(a);

        Session* again = Open<0>();
        DO(again->Engine, "assert count text == 0");
        DO(again->Engine, "assert name value == \"\"");
        DO(again->Engine, "key Primary+i --wait");
        DO(again->Engine, "assert count text == 1");
        Close(again);
    }

    void Desktop_QueuedRequests_DeliverOrderedResultsAndCancellation()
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
        DO(app->Engine, "step 1");
        CHECK(calls == 1);
        DO(app->Engine, "step 2");
        CHECK(calls == 3);
        const Desktop::MessageButton buttons[] = { { S("Okay") }, { S("Cancel"), Desktop::ButtonRole::Cancel } };
        DO(app->Engine, "desktop button 1");
        CHECK(Desktop::ShowMessage({ .Message = S("Confirm?"), .Buttons = buttons, .ButtonCount = 2 }, callback, &calls).IsValid());
        DO(app->Engine, "step 1");
        CHECK(calls == 4);

        Host::AppServices services = {};
        services.Runtime.Desktop = [](void*, const Desktop::Internal::Options& o, SArena*, Desktop::Result*)
        {
            CHECK(SStr_Compare(o.Title, S("Title")) == 0);
            CHECK(SStr_Compare(o.Filters[0].Extensions[0], S("png")) == 0);
        };
        Host::SetAppServices(app->Host, services);
        SChar title[] = S("Title");
        SChar ext[] = S("png");
        const SChar* extensions[] = { ext };
        const Desktop::FileFilter filter = { S("Images"), extensions, 1 };
        CHECK(Desktop::OpenFile({ .Title = title, .Filters = &filter, .FilterCount = 1 }, nullptr).IsValid());
        title[0] = ext[0] = 0;
        DO(app->Engine, "step 1");
        CHECK(Desktop::SaveFile({}, callback, &calls).IsValid());
        Close(app);
        CHECK(calls == 4);
    }

    struct LiveFrameTimelineApp
    {
        static inline Harness::Cli::ViewApp::ActivityLog* Log = nullptr;
        static inline bool Pinned = true;

        static void Initialize(SArena* arena, SArena* scratch, const SChar*)
        {
            using namespace Harness::Cli::ViewApp;
            Pinned = true;
            Log = SArena_PushArray<ActivityLog>(arena, 1);
            Log->Initialize();
            static constexpr const char* entries[] = {
                R"({"time":"10:42:15","command":"stop"})",
                R"({"time":"10:42:15","command":"start Counter"})",
                R"({"time":"10:42:15","command":"reload"})",
                R"({"time":"10:42:15","command":"assert count text == 2","frame":128})",
                R"({"time":"10:42:15","command":"screenshot"})",
                R"({"time":"10:42:15","command":"assert count text == 3","exit":1,"error":"assertion_failed","details":"{\"actual\":2}"})",
                R"({"time":"10:42:15","command":"click \"Add one\" --session demo --wait"})",
                R"({"time":"10:42:15","command":"key Enter"})",
                R"({"time":"10:42:15","command":"step 30"})",
            };
            for (const char* entry : entries) Log->AppendLine(scratch, entry, (u32)strlen(entry));
        }

        static void Build()
        {
            Log->BuildWorkspace({}, Pinned, UI::GetWindowSize().Width < UI::Sp(760), UI::Padding(0, 12, 36, 0),
                [](const Harness::Cli::ViewApp::ViewerPalette&, UI::Padding) {
                    UI::MakeElement(S("preview"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
                });
            if (UI::Button::Build(S("toggle_activity"), SString_Literal(UI::GetArena(), S("Timeline")),
                UI::Button::Options{}.Position(UI::Position::Absolute).Inset(UI::Inset(UI::InsetAuto, 0, 0, UI::InsetAuto))).Activated())
            {
                Pinned = !Pinned;
                UI::RequestNextFrame(UI::FrameReason::Layout);
            }
        }

        static void Shutdown() { Log->Release(); }
    };

    void LiveFrame_TimelineToggle_SlidesWithPreviewAndRespectsReducedMotion()
    {
        auto* app = OpenFor<LiveFrameTimelineApp>({ 1000, 720 }, false);
        auto* engine = app->Engine;
        DO(engine, "drag --in timeline_split __handle --by -70,0 --wait");
        const auto preview = [&] { return QueryBorderBox(engine, S("preview")).Right; };
        const auto open = preview();
        const auto width = QueryBorderDim(engine, S("log_panel"), S("width"));
        auto checkSlide = [&] {
            const auto panel = QueryBorderBox(engine, S("log_panel"));
            const auto edge = preview();
            CHECK(panel.Left > open && panel.Left < 1000);
            CHECK(panel.Right - panel.Left == (i32)width);
            CHECK(edge > open && edge <= panel.Left && panel.Left - edge <= 12);
        };
        DO(engine, "click toggle_activity");
        DO(engine, "step 1");
        checkSlide();
        DO(engine, "click toggle_activity");
        DO(engine, "step 1");
        checkSlide();
        const auto reversing = preview();
        DO(engine, "step 2");
        CHECK(preview() < reversing);
        DO(engine, "wait");
        CHECK(preview() == open);
        DO(engine, "click toggle_activity --wait");
        DO(engine, "assert log_panel missing");
        DO(engine, "assert timeline_split missing");
        CHECK(preview() == 988);
        DO(engine, "click toggle_activity");
        DO(engine, "step 3");
        checkSlide();
        DO(engine, "wait");
        CHECK(preview() == open);
        DO(engine, "prefer motion reduced");
        DO(engine, "click toggle_activity");
        DO(engine, "step 1");
        DO(engine, "assert log_panel missing");
        DO(engine, "click toggle_activity");
        DO(engine, "step 1");
        CHECK(preview() == open);
        DO(engine, "resize 720x720 --wait");
        DO(engine, "assert timeline_split missing");
        DO(engine, "assert log_panel missing");
        DO(engine, "resize 1200x720 --wait");
        CHECK(QueryBorderDim(engine, S("log_panel"), S("width")) == width);
        Close(app);
    }

    void LiveFrame_TimelineExpansion_RevealsDetailsAndRunsWithoutResizingContent()
    {
        auto* app = OpenFor<LiveFrameTimelineApp>({ 1000, 720 }, false);
        auto* engine = app->Engine;
        const auto entryHeight = [&] { return QueryBox(engine, S("__row:6")).Height; };
        const auto nextY = [&] { return QueryBox(engine, S("__row:5")).Y; };
        const i32 closed = entryHeight();
        const i32 start = nextY();
        DO(engine, "click __row:6");
        DO(engine, "step 3");
        const i32 opening = entryHeight();
        const i32 detail = QueryBox(engine, S("detail")).Height;
        CHECK(closed < opening && opening < closed + detail);
        CHECK(nextY() - start == opening - closed);
        DO(engine, "wait");
        CHECK(entryHeight() == closed + detail);
        DO(engine, "click --in __row:6 entry_header");
        DO(engine, "step 3");
        const i32 closing = entryHeight();
        CHECK(closed < closing && closing < closed + detail);
        CHECK(QueryBox(engine, S("detail")).Height == detail);
        DO(engine, "wait");
        DO(engine, "assert detail missing");
        CHECK(nextY() == start);

        const auto previousRunY = [&] { return QueryBox(engine, S("--text \"Run 1\"")).Y; };
        const i32 expanded = previousRunY();
        DO(engine, "click --text \"Current run\"");
        DO(engine, "step 3");
        const i32 midway = previousRunY();
        CHECK(QueryBox(engine, S("__row:9")).Height == closed);
        DO(engine, "wait");
        DO(engine, "assert __row:9 missing");
        CHECK(previousRunY() < midway && midway < expanded);
        DO(engine, "prefer motion reduced");
        DO(engine, "click --text \"Current run\"");
        DO(engine, "step 1");
        CHECK(previousRunY() == expanded);
        DO(engine, "click __row:6");
        DO(engine, "step 1");
        CHECK(entryHeight() == closed + detail);
        Close(app);
    }

    void LiveFrame_TimelineCodeBlock_KeepsScrollingInsideLongResults()
    {
        auto* app = OpenFor<LiveFrameTimelineApp>({ 1000, 540 });
        auto* engine = app->Engine;
        auto& log = *LiveFrameTimelineApp::Log;
        auto& entry = log.EntryAt(log.EntryCount - 1);
        for (u32 i = 0; i < 30; ++i) SStr_Append(entry.ResultSummary, S("row\n"));
        DO(engine, "click --text Step --wait");
        DO(engine, "scroll code_block --by 0,2000 --wait");
        DO(engine, "assert code_block scroll.y > 0");
        const f32 before = UI::ListView::ScrollPixels(log.List);
        DO(engine, "scroll code_block --by 0,60 --wait");
        CHECK(UI::ListView::ScrollPixels(log.List) == before);
        entry.ResultSummary[0] = 0;
        DO(engine, "wait code_block scroll.overflowHeight == 0");
        DO(engine, "scroll code_block --by 0,60 --wait");
        CHECK(UI::ListView::ScrollPixels(log.List) > before);
        Close(app);
    }

    void LiveFrame_TimelineEntries_ShowCommandDetailsAndStatusAcrossRuns()
    {
        auto* app = OpenFor<LiveFrameTimelineApp>({ 1000, 720 });
        auto* engine = app->Engine;
        DO(engine, "assert run_err_icon icon == Error");
        DO(engine, "assert --in log_list --text \"Current run\" exists");
        DO(engine, "assert --in __row:4 --id headline text == Assert");
        DO(engine, "assert --in __row:4 --id subtitle text == \"count text == 2\"");
        DO(engine, "assert --in __row:4 --id timestamp text == \"10:42:15\"");
        DO(engine, "assert --in __row:4 --id frame_number text == \"Frame 128\"");
        const auto time = QueryBorderBox(engine, S("--in __row:4 --id timestamp"));
        const auto frame = QueryBorderBox(engine, S("--in __row:4 --id frame_number"));
        const auto chevron = QueryBorderBox(engine, S("--in __row:4 --id entry_chevron"));
        CHECK(time.Bottom < frame.Top && time.Right == frame.Right);
        CHECK(frame.Right < chevron.Left && time.Top < chevron.Top && chevron.Top < frame.Top);
        DO(engine, "assert --in __row:4 --id event_icon icon == Trackers");
        DO(engine, "assert --in __row:5 --id timestamp text == \"10:42:15\"");
        DO(engine, "assert --in __row:5 --id frame_number missing");
        DO(engine, "assert --in __row:5 --id event_icon icon == Camera");
        DO(engine, "assert --in __row:9 --id event_icon icon == Clock");
        DO(engine, "assert --in __row:9 --id subtitle text == \"30 frames\"");
        DO(engine, "assert --in __row:7 --id subtitle text == \"Add one\"");
        auto checkConnectorGap = [&] {
            const auto icon = QueryBorderBox(engine, S("--in __row:4 --id event_icon"));
            CHECK(QueryBorderBox(engine, S("--in __row:4 --id connector_before")).Bottom == icon.Top);
            CHECK(QueryBorderBox(engine, S("--in __row:4 --id connector_after")).Top == icon.Bottom);
        };
        checkConnectorGap();
        DO(engine, "click __row:4 --wait");
        checkConnectorGap();
        DO(engine, "click --in __row:4 entry_header --wait");

        DO(engine, "click --text \"Run 1\" --wait");
        DO(engine, "assert log_list count == 11");
        DO(engine, "assert --in __row:2 --id connector_after missing");
        DO(engine, "assert --in __row:1 --id connector_before missing");
        using Token = UI::Theme::ColorToken;
        constexpr Token colors[] = {
            Token::Warning, Token::Success, Token::TextSecondary, Token::TextSecondary, Token::TextSecondary, Token::Danger
        };
        for (u32 row = 1; row <= LoopUI::ArrayCount(colors); ++row)
        {
            SChar query[96];
            SStr_Format(query, S("query --in __row:%u event_icon --fields data.color,style.backgroundColor"), row);
            const auto* node = SingleResult(Do(engine, query, __LINE__));
            CHECK(JsonColor(Json::Get(Json::Get(node, S("data")), S("color"))) == UI::Theme::GetColor(colors[row - 1]));
            CHECK(JsonColor(Json::Get(Json::Get(node, S("style")), S("backgroundColor"))) == UI::Theme::GetColor(Token::SurfaceControl));
            SStr_Format(query, S("query --in __row:%u headline --fields data.color"), row);
            const auto* title = SingleResult(Do(engine, query, __LINE__));
            CHECK(JsonColor(Json::Get(Json::Get(title, S("data")), S("color"))) == UI::Theme::GetColor(Token::Text));
        }
        const auto* line = SingleResult(DO(engine, "query --in __row:4 connector_after --fields style.backgroundColor"));
        CHECK(JsonColor(Json::Get(Json::Get(line, S("style")), S("backgroundColor"))) == UI::Theme::GetColor(Token::ControlTrack));
        DO(engine, "click __row:1 --wait");
        DO(engine, "assert --in __row:1 --id command_block text == \"$ stop\"");
        DO(engine, "assert --in __row:1 --id entry_header style.backgroundColor == \"#00000000\"");
        DO(engine, "hover --in __row:1 entry_header --wait");
        DO(engine, "assert --in __row:1 --id entry_header state.hot == true");
        DO(engine, "assert __row:1 state.hot == false");
        DO(engine, "hover command_block --wait");
        DO(engine, "assert --in __row:1 --id entry_header state.hot == false");
        DO(engine, "assert __row:1 state.hot == false");
        DO(engine, "click --in __row:1 entry_header --wait");
        DO(engine, "assert command_block missing");
        DO(engine, "click --text \"Run 1\" --wait");
        DO(engine, "assert __row:1 missing");
        Close(app);
    }

    void LiveFrame_TimelineReopened_PreservesFilterAndWidth()
    {
        auto* app = OpenFor<LiveFrameTimelineApp>({ 1000, 720 });
        auto* engine = app->Engine;
        DO(engine, "wait");
        DO(engine, "assert log_title text == Timeline");
        DO(engine, "assert log_title fontSize == 18");
        DO(engine, "assert log_header style.borderColor != \"#00000000\"");
        DO(engine, "assert log_clear variant == secondary");
        DO(engine, "assert --in log_header --id log_filter icon == Filter");
        DO(engine, "assert --in log_header --id log_clear icon == Delete");
        CHECK(QueryBorderBox(engine, S("log_filter")).Top == QueryBorderBox(engine, S("log_clear")).Top);

        const auto width = [&] { return QueryBorderDim(engine, S("log_panel"), S("width")); };
        const auto initial = width();
        const auto seam = QueryBorderBox(engine, S("preview")).Right;
        CHECK(QueryBorderDim(engine, S("--in timeline_split --id __handle"), S("height")) ==
            QueryBorderDim(engine, S("log_panel"), S("height")));
        const Color chrome = InkAt(engine, seam + 6, 4);
        CHECK(InkAt(engine, seam, 4) == chrome);
        DO(engine, "hover --in timeline_split __handle --wait");
        CHECK(InkAt(engine, seam, 4) != chrome);
        DO(engine, "hover log_title --wait");
        CHECK(InkAt(engine, seam, 4) == chrome);
        DO(engine, "drag --in timeline_split __handle --by -70,0 --wait");
        CHECK(width() == initial + 70);
        DO(engine, "key Right --wait");
        CHECK(width() < initial + 70);
        DO(engine, "key Left --wait");

        DO(engine, "click log_filter --wait");
        DO(engine, "assert filter_all checked == true");
        DO(engine, "assert filter_errors label == \"Errors (1)\"");
        DO(engine, "click filter_actions --wait");
        DO(engine, "assert log_filter toggled == true");
        DO(engine, "assert __row:9 missing");
        DO(engine, "assert --in __row:7 --id event_icon icon == Pointer");
        DO(engine, "assert --in __row:8 --id event_icon icon == Keyboard");
        DO(engine, "click log_filter --wait");
        DO(engine, "assert filter_actions checked == true");
        DO(engine, "click filter_errors --wait");
        DO(engine, "assert log_list count == 2");
        DO(engine, "click toggle_activity --wait");
        DO(engine, "assert log_panel missing");
        DO(engine, "click toggle_activity --wait");
        CHECK(width() == initial + 70);
        DO(engine, "assert log_list count == 2");
        DO(engine, "assert __row:4 missing");
        DO(engine, "assert --in __row:6 --id event_icon icon == Error");
        DO(engine, "click __row:6 --wait");
        DO(engine, "assert result_block text contains assertion_failed");
        DO(engine, "assert result_block text contains actual");
        DO(engine, "click --in __row:6 entry_header --wait");
        DO(engine, "click log_filter --wait");
        DO(engine, "assert filter_errors checked == true");
        DO(engine, "click filter_all --wait");
        DO(engine, "assert log_filter toggled == false");
        DO(engine, "click --count 2 --in timeline_split __handle --wait");
        CHECK(width() == initial);
        DO(engine, "click log_clear --wait");
        DO(engine, "assert log_clear missing");
        DO(engine, "assert log_empty_text text == \"No activity yet\"");
        DO(engine, "click log_filter --wait");
        DO(engine, "assert filter_errors label == Errors");
        DO(engine, "key Escape --wait");
        DO(engine, "assert filter_errors missing");
        Close(app);
    }

    void LiveFrame_PreviewZoom_PreservesPixelsAndFitsAcrossScales()
    {
        static constexpr Physical::Size size = { 101, 67 };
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
            const Preview preview(size, zoom ? zoom : Preview::FitZoom(size, UI::ToPhysical(Logical::Size{ 160, 120 })));
            UI::BeginContainer(S("canvas"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            preview.Build(bitmap, Color(0x808080), { 0, 0 }, UI::ToPhysical(centerX), UI::ToPhysical(centerY));
            UI::EndContainer();
        };
        config.Shutdown = [] { Image::Release(&bitmap); };
        Session* app = OpenApp(config, { 240, 180 });
        UI::Settings::SetRoundedCornersEnabled(false);
        auto checkPixels = [&](f32 dpi, u32 multiple = 1)
        {
            DO(app->Engine, "step 1");
            const i32 w = (i32)(size.Width * multiple), h = (i32)(size.Height * multiple);
            const i32 x = (i32)roundf(centerX * dpi - (f32)w * 0.5f);
            const i32 y = (i32)roundf(centerY * dpi - (f32)h * 0.5f);
            const SArenaTemp arena = SArena_BeginScratch();
            const auto frame = Host::ReadFrame(app->Host, { x, y, x + w, y + h }, arena.Arena);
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
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert live_frame sampling == linear");
        DO(app->Engine, "assert live_frame geometry.border.width == 160");
        DO(app->Engine, "prefer scale 1.25");
        DO(app->Engine, "assert live_frame geometry.border.width == 160");
        DO(app->Engine, "assert live_frame sampling == linear");
        Close(app);
    }

    void LiveFrame_PublishAndReconnect_PreservesFramePixelsAndSequence()
    {
        Session* app = Open<0>();
        DO(app->Engine, "resize 320x240");
        DO(app->Engine, "step 2");

        LoopTest::TempDir dir(S("live_frame"));
        CHECK(dir.Ready);
        SChar prefix[FileSystem::MaxPathLength];
        dir.Join(S("sess"), prefix, FileSystem::MaxPathLength);

        Automation::LiveFrame::Publisher pub = {};
        CHECK(pub.Open(prefix));

        const u64 nowUs = Time::GetTickCountUs();

        CHECK(!pub.ViewerActive(nowUs));
        CHECK(!pub.Publish(app->Host, true));

        Automation::LiveFrame::Subscriber sub = {};
        CHECK(sub.Open(prefix));
        CHECK(sub.LatestSeq() == 0);
        CHECK(pub.ViewerActive(Time::GetTickCountUs()));
        DO(app->Engine, "perf --reset");
        CHECK(pub.Publish(app->Host, true));
        DO(app->Engine, "perf frames == 0");

        SArena* subArena = SArena_Create({ .Name = "live_frame_sub", .Reserve = 16ull << 20 });
        SArena* refArena = SArena_Create({ .Name = "live_frame_ref", .Reserve = 16ull << 20 });
        Automation::LiveFrame::Frame got = {};
        CHECK(sub.Read(&got, subArena));
        CHECK(got.Width == 320 && got.Height == 240);
        const auto currentFrame = [&]() { return Host::GetLastOutput(app->Host).Frame; };
        CHECK(got.FrameNumber == currentFrame() && got.Pid == SCurrentProcessId() && got.Dark);
        const Image::Pixels ref = Host::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, refArena);
        CHECK(ref.Width == got.Width && ref.Height == got.Height && ref.Stride == got.Stride);
        CHECK(memcmp(ref.Data, got.Pixels, (size_t)ref.Stride * ref.Height) == 0);

        CHECK(!sub.Read(&got, subArena));
        DO(app->Engine, "step 1");
        CHECK(pub.Publish(app->Host, true));
        SArena_Reset(subArena);
        CHECK(sub.Read(&got, subArena));
        CHECK(got.FrameNumber == currentFrame());

        DO(app->Engine, "resize 1600x1000");
        DO(app->Engine, "step 1");
        CHECK(pub.Publish(app->Host, true));
        SArena_Reset(subArena);
        CHECK(sub.Read(&got, subArena));
        CHECK(got.Width == 1600 && got.Height == 1000 && got.FrameNumber == currentFrame());

        pub.Close();
        Automation::LiveFrame::Publisher pub2 = {};
        CHECK(pub2.Open(prefix));
        sub.TouchHeartbeat(Time::GetTickCountUs());
        DO(app->Engine, "step 1");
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

    void Harness_AutomationOff_RefusesToServe()
    {
        const LoopTest::TempDir directory(S("automation-off"));
        CHECK(directory.Ready);
        const auto makeConfig = []() { return Host::Config{}; };
        const SChar* launch[] = { S("App"), S("--harness"), S("loopui-test-automation-off"), S("--data-dir"), directory.Path };
        CHECK(Entry::Run(makeConfig, 5, launch) == Automation::DisabledExitCode);
        const SChar* incomplete[] = { S("App"), S("--harness") };
        CHECK(Entry::Run(makeConfig, 2, incomplete) == 2);
    }
}
