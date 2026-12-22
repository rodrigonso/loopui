#include "tests/ui/interaction_app.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/progress.h"
#include "loopui/ui/components/primitives/spinner.h"
#include "loopui/ui/components/composites/collections/tree_view.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/overlays/modal.h"
#include "loopui/ui/components/composites/fields/number_field.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/settings.h"
#include <thread>

namespace UiTests
{
    void Harness_PropertyPaths_ResolveFieldsAndSuggestCorrections()
    {
        Session* app = Open<0>();
        CHECK(QueryCount(app->Engine, S("query root")) == 1);
        CHECK(QueryCount(app->Engine, S("query root --depth 1")) == 12);
        CHECK(QueryCount(app->Engine, S("query time --depth 1000")) == 1);
        DO(app->Engine, "assert increment style.opacity == 1");
        DO(app->Engine, "assert increment variant == secondary");
        DO(app->Engine, "assert name readOnly == false");
        DO(app->Engine, "assert name selectionStart == null");
        DO(app->Engine, "assert count data.style == []");
        FAILS(app->Engine, "assert increment variant == primary", "assertion_failed");

        const Json::Value& typo = FAILS(app->Engine, "wait name valeu == x", "unknown_property");
        CHECK(IsText(ErrorDetail(typo, S("property")), S("data.valeu")));
        CHECK(IsText(ErrorDetail(typo, S("suggestion")), S("value")));
        CHECK(Json::AsBool(Json::Get(&typo, S("fatal"))));
        const Json::Value& field = FAILS(app->Engine, "assert increment styel.opacity == 1", "unknown_property");
        CHECK(IsText(ErrorDetail(field, S("property")), S("data.styel.opacity")));
        CHECK(IsText(ErrorDetail(field, S("suggestion")), S("style")));
        CHECK(IsText(ErrorDetail(FAILS(app->Engine, "assert root stlye == 1", "unknown_property"), S("suggestion")), S("style")));
        FAILS(app->Engine, "assert increment geometry.border.x.y == 1", "unknown_property");

        const Json::Value& action = FAILS(app->Engine, "key --action edit.undoo", "unknown_action");
        CHECK(IsText(ErrorDetail(action, S("action")), S("edit.undoo")));
        CHECK(Json::AsBool(Json::Get(&action, S("fatal"))));
        FAILS(app->Engine, "key enter --action edit.undo", "invalid_arguments");
        FAILS(app->Engine, "key enter --modifiers Shift", "invalid_arguments");
        Close(app);
    }

    void Harness_QueryFields_ResolvePropertiesAndSuggestPaths()
    {
        Session* app = Open<0>();
        auto* engine = app->Engine;
        DO(engine, "type name Hello");
        const auto& reply = DO(engine, "query name --interactive --depth 0 --fields value,data.value,readOnly,selectionStart,style.opacity");
        CHECK(!Json::Get(&reply, S("hint")));
        const auto* input = SingleResult(reply);
        CHECK(IsText(Json::Get(input, S("value")), S("Hello")));
        CHECK(IsText(Json::Get(Json::Get(input, S("data")), S("value")), S("Hello")));
        CHECK(!Json::AsBool(Json::Get(input, S("readOnly")), true));
        CHECK(Json::IsNull(Json::Get(input, S("selectionStart"))));
        CHECK(Json::AsNumber(Json::Get(Json::Get(input, S("style")), S("opacity"))) == 1);

        const auto* count = SingleResult(DO(engine, "query count --fields text,data.style,geometry.content,geometry.border"));
        CHECK(IsText(Json::Get(count, S("text")), S("0")));
        CHECK(Json::IsArray(Json::Get(Json::Get(count, S("data")), S("style"))));
        const auto* geometry = Json::Get(count, S("geometry"));
        CHECK(Json::IsObject(Json::Get(geometry, S("content"))));
        CHECK(Json::Equal(Json::Get(geometry, S("content")), Json::Get(geometry, S("border"))));

        const auto& mixed = DO(engine, "query --depth 2 --fields text,value,variant,valeu");
        const auto* mixedHint = Json::Get(&mixed, S("hint"));
        const auto* missing = Json::Get(mixedHint, S("unknownFields"));
        CHECK(Json::IsArray(missing) && missing->ArrayValue.Count == 1 && IsText(missing->ArrayValue.Items, S("valeu")));
        CHECK(IsText(Json::Get(Json::Get(mixedHint, S("suggestions")), S("valeu")), S("value")));
        const auto* rows = Json::Get(Automation::Result(mixed), S("elements"));
        CHECK(Json::IsArray(rows) && rows->ArrayValue.Count && !Json::Get(rows->ArrayValue.Items, S("value")));
        const auto* button = SingleResult(DO(engine, "query increment --fields data.variant,data"));
        CHECK(IsText(Json::Get(Json::Get(button, S("data")), S("variant")), S("secondary")));

        const auto& bad = DO(engine, "query name --fields value,valeu,bounds,geometry.broder.width,data.valeu,valeu,text");
        CHECK(IsText(Json::Get(SingleResult(bad), S("value")), S("Hello")));
        const auto* hint = Json::Get(&bad, S("hint"));
        const auto* unknown = Json::Get(hint, S("unknownFields"));
        CHECK(Json::IsArray(unknown) && unknown->ArrayValue.Count == 5);
        const auto* suggestions = Json::Get(hint, S("suggestions"));
        CHECK(IsText(Json::Get(suggestions, S("valeu")), S("value")));
        CHECK(IsText(Json::Get(suggestions, S("data.valeu")), S("data.value")));
        CHECK(IsText(Json::Get(suggestions, S("bounds")), S("geometry.border")));
        CHECK(IsText(Json::Get(suggestions, S("text")), S("value")));
        CHECK(IsText(Json::Get(suggestions, S("geometry.broder.width")), S("geometry.border.width")));
        CHECK(!Json::Get(hint, S("availableFields")));
        Close(app);
    }

    void Harness_Observe_ReturnsPostActionStateWithoutReplacingResults()
    {
        Session* app = Open<0>();
        auto* engine = app->Engine;
        FAILS(engine, "click increment --observe --wait", "invalid_arguments");
        FAILS(engine, "query count --observe name", "invalid_arguments");

        const auto* clicked = Automation::Result(DO(engine, "click increment --wait --observe count"));
        CHECK(Json::AsBool(Json::Get(clicked, S("settled"))));
        CHECK(IsText(Json::Get(Json::Get(clicked, S("observed")), S("text")), S("1")));
        const auto* editor = Json::Get(Automation::Result(DO(engine, "type name Hello --observe name")), S("observed"));
        CHECK(IsText(Json::Get(editor, S("value")), S("Hello")));
        CHECK(IsText(Json::Get(editor, S("keyboardFocus")), S("active")));
        CHECK(Json::AsUInt(Json::Get(editor, S("caret"))) == 5);
        const auto* waited = Automation::Result(DO(engine, "wait count text == 1 --observe name"));
        CHECK(Json::Get(waited, S("frames")));
        CHECK(IsText(Json::Get(Json::Get(waited, S("observed")), S("value")), S("Hello")));

        auto checkProblem = [](const Json::Value& reply, const SChar* code)
        {
            CHECK(Json::IsNull(Json::Get(Automation::Result(reply), S("observed"))));
            const auto* problem = Json::Get(Json::Get(&reply, S("hint")), S("observation"));
            CHECK(IsText(Json::Get(problem, S("code")), code));
        };
        checkProblem(DO(engine, "click increment --observe absent"), S("missing_target"));
        checkProblem(DO(engine, "step 1 --observe __text_input_text_area"), S("ambiguous_target"));
        DO(engine, "assert count text == 2");
        CHECK(!Json::Get(Automation::Result(DO(engine, "click increment --wait")), S("observed")));
        Close(app);
    }

    void Harness_Conditions_CompareTypedValuesAndReportErrors()
    {
        Session* app = Open<0>();
        DO(app->Engine, "click increment");
        DO(app->Engine, "assert count text != 0");
        DO(app->Engine, "assert count text >= 1");
        DO(app->Engine, "assert count text < 2");
        DO(app->Engine, "assert increment label contains crem");
        FAILS(app->Engine, "assert increment label contains CREM", "assertion_failed");
        const Json::Value& failed = FAILS(app->Engine, "assert count text > 1", "assertion_failed");
        CHECK(IsText(ErrorDetail(failed, S("operator")), S(">")) && IsText(ErrorDetail(failed, S("actual")), S("1")));
        CHECK(IsText(ErrorDetail(failed, S("expected")), S("1")));
        DO(app->Engine, "assert --type button --name Increment behavior.disabled == false");
        DO(app->Engine, "assert count exists");
        DO(app->Engine, "wait --id dialog missing");

        DO(app->Engine, "assert --id count text == 1");
        FAILS(app->Engine, "assert count.text", "assertion_failed");

        FAILS(app->Engine, "assert count.text == 1", "invalid_arguments");
        FAILS(app->Engine, "assert count text = 1", "invalid_arguments");
        FAILS(app->Engine, "assert count text > one", "invalid_arguments");
        FAILS(app->Engine, "assert count .text == 1", "invalid_arguments");
        FAILS(app->Engine, "assert count gone", "invalid_arguments");
        FAILS(app->Engine, "assert text == 1", "invalid_arguments");
        FAILS(app->Engine, "click increment --timeout-ms 50", "invalid_arguments");
        FAILS(app->Engine, "wait count missing --delta-us 2", "invalid_arguments");
        Close(app);
    }

    void Harness_TargetErrors_IdentifyMatchesAndBlockers()
    {
        Session* app = Open<0>();
        const Json::Value& missing = FAILS(app->Engine, "click incremnt", "missing_target");
        const Json::Value* suggestions = ErrorDetail(missing, S("suggestions"));
        CHECK(suggestions && Json::IsArray(suggestions) && suggestions->ArrayValue.Count
            && IsText(Json::Get(&suggestions->ArrayValue.Items[0], S("id")), S("increment"))
            && IsText(Json::Get(&suggestions->ArrayValue.Items[0], S("path")), S("root/increment")));
        const Json::Value& absent = FAILS(app->Engine, "assert incremnt", "assertion_failed");
        CHECK(ErrorDetail(absent, S("suggestions")));
        FAILS(app->Engine, "assert incremnt label == x", "missing_target");
        const auto& timeout = FAILS(app->Engine, "wait incremnt label == x --timeout-ms 1", "condition_timeout");
        CHECK(Json::IsArray(ErrorDetail(timeout, S("reasons"))) && !ErrorDetail(timeout, S("suggestions")));
        FAILS(app->Engine, "assert --type button missing", "ambiguous_target");

        const Json::Value& ambiguous = FAILS(app->Engine, "wait --type button label == x", "ambiguous_target");
        const Json::Value* count = ErrorDetail(ambiguous, S("count"));
        const Json::Value* matches = ErrorDetail(ambiguous, S("matches"));
        CHECK(count && matches && Json::IsArray(matches) && Json::AsUInt(count) >= 2 && matches->ArrayValue.Count == Json::AsUInt(count)
            && Json::Get(&matches->ArrayValue.Items[0], S("path")));

        DO(app->Engine, "click open_dialog --wait");
        const Json::Value* blocker = ErrorDetail(FAILS(app->Engine, "click increment", "blocked_target"), S("blockedBy"));
        CHECK(blocker && Json::IsObject(blocker) && Json::Get(blocker, S("path")) && Json::Get(blocker, S("type")));
        Close(app);
    }

    void Harness_Wait_ReportsSettleRequesters()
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
        DO(app->Engine, "assert count text == 2");
        const Json::Value& timeout = FAILS(app->Engine, "wait --timeout-ms 50", "settle_timeout");
        const Json::Value* timeoutRequesters = ErrorDetail(timeout, S("requesters"));
        CHECK(timeoutRequesters && Json::IsArray(timeoutRequesters) && timeoutRequesters->ArrayValue.Count
            && IsText(Json::Get(&timeoutRequesters->ArrayValue.Items[0], S("id")), S("__debug_overlay")));
        Close(app);
    }

    // Work on the app's own thread, reported with Tasks::Begin or not.
    struct AppOwnedWorkApp
    {
        struct Job
        {
            EventQueue::Queue* Events = nullptr;
            Tasks::Handle Work = Tasks::InvalidHandle;
            SEvent Release = {};
            std::thread Thread;
        };
        static inline Job* g_job = nullptr;
        static inline u32 g_finished = 0;

        static void Initialize(SArena*, SArena*, const SChar*) { g_finished = 0; }
        static void Start(bool reported, u32 delayMs)
        {
            g_job->Events = EventQueue::Current();
            g_job->Work = reported ? Tasks::Begin(S("indexing")) : Tasks::InvalidHandle;
            CHECK(Tasks::IsValid(g_job->Work) == reported);
            g_job->Thread = std::thread([job = g_job, delayMs]
            {
                if (delayMs) SThreadSleep(delayMs);
                else SEventWait(&job->Release);
                EventQueue::Call(job->Events, [](void*) { ++g_finished; }, nullptr);
                Tasks::End(job->Work);
            });
        }
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            {
                if (UI::Button::Build(S("job.report"), SString_Literal(frame, S("Report"))).Activated()) Start(true, 0);
                if (UI::Button::Build(S("job.hide"), SString_Literal(frame, S("Hide"))).Activated()) Start(false, 500);
                ShowNumber(S("job.finished"), g_finished);
            }
            UI::EndContainer();
        }
    };

    void Harness_AppOwnedWork_HoldsWaitsUntilItsResultArrives()
    {
        auto namesWork = [](const Json::Value* work)
        {
            CHECK(Json::IsArray(work) && work->ArrayValue.Count == 1 && IsText(work->ArrayValue.Items, S("indexing")));
        };
        AppOwnedWorkApp::Job reported, hidden;
        Session* app = OpenFor<AppOwnedWorkApp>();
        auto* engine = app->Engine;

        AppOwnedWorkApp::g_job = &reported;
        const auto* clicked = Automation::Result(DO(engine, "click job.report --wait --timeout-ms 50"));
        CHECK(!Json::AsBool(Json::Get(clicked, S("settled")), true));
        namesWork(Json::Get(clicked, S("work")));
        namesWork(ErrorDetail(FAILS(engine, "wait --timeout-ms 50", "settle_timeout"), S("work")));
        SEventSignal(&reported.Release);
        DO(engine, "wait");
        DO(engine, "assert job.finished text == 1");
        reported.Thread.join();

        // Nothing reports this one, so only a condition can wait for it, however many idle frames pass.
        AppOwnedWorkApp::g_job = &hidden;
        DO(engine, "click job.hide --wait");
        DO(engine, "assert job.finished text == 1");
        DO(engine, "wait job.finished text == 2");
        hidden.Thread.join();
        Close(app);
    }

    void Harness_BetweenCommands_RunsOnlyDueFramesAndLeavesPerfAlone()
    {
        AppOwnedWorkApp::Job job;
        Session* app = OpenFor<AppOwnedWorkApp>();
        auto* engine = app->Engine;
        AppOwnedWorkApp::g_job = &job;
        DO(engine, "click job.report");
        DO(engine, "step 60");
        CHECK(Automation::RunIdle(engine, 60000000) == UINT64_MAX);
        DO(engine, "perf --reset");

        SEventSignal(&job.Release);
        job.Thread.join();
        const u64 rest = Automation::RunIdle(engine, 0);
        CHECK(rest && rest != UINT64_MAX);
        CHECK(Automation::RunIdle(engine, 3000000) == 0);
        DO(engine, "assert job.finished text == 1");
        DO(engine, "perf frames == 0");
        Close(app);
    }

    struct PressCanceledApp
    {
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            {
                UI::Button::Build(S("steady"), SString_Literal(frame, S("Steady")));
                UI::Button::Build(S("canceled"), SString_Literal(frame, S("Canceled")),
                    UI::Button::Options{}.Disabled(UI::GetActiveID(Input::PointerButton::Left).IsValid()));
            }
            UI::EndContainer();
        }
    };

    void Harness_Activated_ReportsWhetherTheControlReceivedTheClick()
    {
        Session* app = OpenFor<PressCanceledApp>();
        auto* engine = app->Engine;
        auto activated = [](const Json::Value& reply)
        {
            const auto* value = Json::Get(Automation::Result(reply), S("activated"));
            CHECK(value);
            return Json::AsBool(value);
        };
        CHECK(activated(DO(engine, "click steady")));
        CHECK(activated(DO(engine, "click steady --count 2 --wait")));
        CHECK(!activated(DO(engine, "click canceled")));

        CHECK(!Json::Get(Automation::Result(DO(engine, "pointer down 24,24")), S("activated")));
        CHECK(activated(DO(engine, "pointer up 24,24")));
        DO(engine, "pointer down 24,24");
        CHECK(!activated(DO(engine, "pointer up 600,440")));
        Close(app);
    }

    void Harness_DecorativeAnimations_DoNotBlockSettle()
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
        CHECK(Automation::RunIdle(app->Engine, 60000000) == UINT64_MAX);
        const Json::Value* decorative = result ? Json::Get(result, S("decorative")) : nullptr;
        if (CHECK(decorative && Json::IsArray(decorative) && decorative->ArrayValue.Count == 2))
        {
            const auto* first = Json::Get(&decorative->ArrayValue.Items[0], S("id"));
            const auto* second = Json::Get(&decorative->ArrayValue.Items[1], S("id"));
            CHECK((IsText(first, S("busy_spinner")) && IsText(second, S("busy_progress")))
                || (IsText(first, S("busy_progress")) && IsText(second, S("busy_spinner"))));
        }

        DO(app->Engine, "pointer move 500,400 --wait");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "step 2");
        DO(app->Engine, "perf requested.decorative >= 2");
        DO(app->Engine, "perf requested.animation == 0");

        result = Automation::Result(DO(app->Engine, "click pulse --wait"));
        CHECK(result && Json::AsBool(Json::Get(result, S("settled"))) && s_finiteFrames == 0 && !Json::Get(result, S("decorative")));
        DO(app->Engine, "perf requested.animation >= 3");
        Close(app);
    }

    void Spinner_ReducedMotion_DrawsArcAndTrackWithoutPaths()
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
        DO(engine, "step 1");
        DO(engine, "perf draw.pathTriangles == 0");
        DO(engine, "perf requested.decorative == 0");
        auto inkColor = [](const Json::Value& reply) { return Json::Get(Automation::Result(reply), S("color")); };
        CHECK(IsText(inkColor(DO(engine, "ink --at 34,4")), S("#ff0000ff")));
        CHECK(IsText(inkColor(DO(engine, "ink --at 32,60")), S("#ff0000ff")));
        CHECK(IsText(inkColor(DO(engine, "ink --at 51,12")), S("#00ff00ff")));
        Close(app);
    }

    void Harness_Resize_UpdatesReplyAndFrameSize()
    {
        Session* app = Open<0>();
        const Json::Value& reply = DO(app->Engine, "resize 320x200 --wait");
        const Json::Value* result = Automation::Result(reply);
        CHECK(result && Json::AsUInt(Json::Get(result, S("width"))) == 320 && Json::AsUInt(Json::Get(result, S("height"))) == 200);
        {
            const SArenaTemp pixels = SArena_BeginScratch();
            const Image::Pixels frame = Host::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
            CHECK(frame.Width == 320 && frame.Height == 200);
            SArena_EndScratch(pixels);
        }
        Close(app);
    }

    void Harness_Preferences_RespectThemeScaleAndMotion()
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
        CHECK(!Host::GetLastOutput(app->Host).Appearance.Dark);

        CHECK(UI::Settings::SetTheme(UI::Theme::Dark));
        result = Automation::Result(DO(app->Engine, "prefer theme light --wait"));
        CHECK(text(result, S("systemTheme"), S("light")) && text(result, S("effectiveTheme"), S("dark"))
            && Json::AsBool(Json::Get(result, S("themeOverridden"))) && text(result, S("appTheme"), S("Dark")));
        CHECK(UI::Settings::SetTheme(UI::Theme::System));

        DO(app->Engine, "resize 320x200");
        result = Automation::Result(DO(app->Engine, "prefer scale 1.5"));
        CHECK(result && Json::AsNumber(Json::Get(result, S("scale"))) == 1.5);
        {
            const SArenaTemp pixels = SArena_BeginScratch();
            const Image::Pixels frame = Host::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
            CHECK(frame.Width == 480 && frame.Height == 300);
            SArena_EndScratch(pixels);
        }

        result = Automation::Result(DO(app->Engine, "prefer motion full"));
        CHECK(text(result, S("motion"), S("full")) && !Host::GetEnvironment(app->Host).ReducedMotion);

        FAILS(app->Engine, "prefer scale 0.75", "invalid_arguments");
        FAILS(app->Engine, "prefer scale 1.255", "invalid_arguments");
        FAILS(app->Engine, "prefer scale 2.", "invalid_arguments");
        FAILS(app->Engine, "prefer theme", "invalid_arguments");
        FAILS(app->Engine, "prefer motion slow", "invalid_arguments");
        Close(app);
    }

    void RandomInput_SeededCommands_KeepHarnessResponsive()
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
            case 2: SStr_Format(line, S("key %s"), c_keys[next(LoopUI::ArrayCount(c_keys))]); break;
            case 3: SStr_Format(line, S("type \"r%u\""), next(1000)); break;
            case 4: SStr_Format(line, S("click %s"), c_targets[next(LoopUI::ArrayCount(c_targets))]); break;
            case 5: SStr_Format(line, S("scroll root --by 0,%d"), (i32)next(400) - 200); break;
            default: SStr_Format(line, S("step %u"), 1 + next(5)); break;
            }
            const Json::Value& reply = Automation::Run(app->Engine, line);
            if (Json::AsBool(Json::Get(&reply, S("fatal"))))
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

    struct HarnessInteractionTargetsApp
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

    static void CheckBareFieldInk(Automation::Engine* engine)
    {
        const u64 x = QueryBorderDim(engine, S("bare"), S("x"));
        const u64 y = QueryBorderDim(engine, S("bare"), S("y"));
        const u64 h = QueryBorderDim(engine, S("bare"), S("height"));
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
        DO(engine, "step 30");
        colorAt(hovered);
        SChar down[48];
        SStr_Format(down, S("pointer down %llu,%llu"), (unsigned long long)(x + 4), (unsigned long long)(y + h / 2));
        Do(engine, down, __LINE__);
        DO(engine, "step 30");
        colorAt(pressed);
        SStr_Format(down, S("pointer up %llu,%llu"), (unsigned long long)(x + 4), (unsigned long long)(y + h / 2));
        Do(engine, down, __LINE__);
        CHECK(!SStr_Compare(rest, hovered) && !SStr_Compare(rest, pressed));
    }

    static void CheckSubmissionModifiers(Automation::Engine* engine, HarnessInteractionTargetsApp::State* g)
    {
        DO(engine, "click field");
        DO(engine, "key Primary+enter");
        CHECK(g->Submits == 1 && Input::HasPrimaryModifier(g->SubmitModifiers));
        DO(engine, "key enter");
        CHECK(g->Submits == 2 && g->SubmitModifiers == 0);
    }

    static void CheckMovingTarget(Automation::Engine* engine, HarnessInteractionTargetsApp::State* g)
    {
        DO(engine, "click arm");
        FAILS(engine, "click jump", "moved_target");
        CHECK(g->Shifted && g->Jumps == 0);
        DO(engine, "click jump");
        CHECK(g->Jumps == 1);
    }

    static void CheckModalMessageWrap(Automation::Engine* engine)
    {
        DO(engine, "click confirm --wait");
        DO(engine, "assert __message wrap == true");
        DO(engine, "assert __message truncated == false");
        DO(engine, "key escape --wait");
    }

    static void CheckTreeSelectionAndReveal(Automation::Engine* engine, HarnessInteractionTargetsApp::State* g)
    {
        DO(engine, "click --type collectionRow --text \"Row 2\" --in tree");
        CHECK(UI::TreeView::IsSelected(g->Tree, 2));
        DO(engine, "assert --text \"Row 2\"");
        FAILS(engine, "click --in tree", "invalid_arguments");

        const u32 revision = UI::TreeView::ExpansionRevision(g->Tree);
        DO(engine, "assert __row:102 missing");
        DO(engine, "click reveal --wait");
        DO(engine, "assert __row:102");
        DO(engine, "assert __row:102 selected == true");
        CHECK(UI::TreeView::IsExpanded(g->Tree, 100) && UI::TreeView::IsExpanded(g->Tree, 101));
        CHECK(UI::TreeView::ExpansionRevision(g->Tree) != revision);
        CHECK(g->Toggled == 0);

        DO(engine, "click __row:101");
        DO(engine, "key arrow-left --wait");
        CHECK(g->Toggled == 101 && !g->Expanded);
        DO(engine, "assert __row:102 missing");

        DO(engine, "click __tv_chevron --in __row:101 --wait");
        CHECK(g->Toggled == 101 && g->Expanded);
        DO(engine, "assert __row:102");
    }

    void Harness_CompositeTargets_ReportInputAndRevealTreeRows()
    {
        Session* app = OpenFor<HarnessInteractionTargetsApp>({ 640, 600 });
        Automation::Engine* engine = app->Engine;
        auto* g = HarnessInteractionTargetsApp::g;
        DO(engine, "wait");
        CHECK(g->Automated);

        CheckBareFieldInk(engine);
        CheckSubmissionModifiers(engine, g);
        CheckMovingTarget(engine, g);
        CheckModalMessageWrap(engine);
        CheckTreeSelectionAndReveal(engine, g);
        Close(app);
    }

    struct HarnessBoundaryInputsApp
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

    void Harness_BoundaryValues_HandleExtremeNumbersCyclesAndEmptyFrames()
    {
        Session* app = OpenFor<HarnessBoundaryInputsApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");

        DO(engine, "assert nan_num value == 5");
        DO(engine, "assert huge_num value == 1000000000000000");

        const Json::Value* numField = Automation::Result(DO(engine, "query --id __field --in nan_num --depth 0"));
        CHECK(numField && numField->ArrayValue.Count == 1 && !Json::Get(&numField->ArrayValue.Items[0], S("name")));

        const Json::Value& numType = FAILS(engine, "type nan_num 12", "not_text_target");
        const Json::Value* textTargets = ErrorDetail(numType, S("textTargets"));
        CHECK(textTargets && Json::IsArray(textTargets) && textTargets->ArrayValue.Count == 1
            && IsText(Json::Get(&textTargets->ArrayValue.Items[0], S("id")), S("__field")));
        DO(engine, "type --in nan_num __field 12");
        FAILS(engine, "type --in nan_num 12", "invalid_arguments");

        DO(engine, "assert __row:3 missing");
        DO(engine, "click reveal --wait");
        DO(engine, "assert __row:3");
        CHECK(UI::TreeView::IsExpanded(HarnessBoundaryInputsApp::Tree, 1) && UI::TreeView::IsExpanded(HarnessBoundaryInputsApp::Tree, 2));
        DO(engine, "click reveal_cycle --wait");

        Renderer::Target* target = Renderer::CreateTarget();
        Renderer::BeginFrame(target, { 0, 0 }, 1.0f, {});
        Renderer::EndFrame();
        Renderer::DestroyTarget(target);

        Close(app);
    }
}
