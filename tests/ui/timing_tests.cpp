#include "tests/ui/interaction_app.h"
#include "loopui/platform/tasks/tasks_internal.h"
#include "loopui/platform/event_queue/event_queue_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/calendar.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"

namespace UiTests
{
    static u64 NumberText(Automation::Engine* engine, const SChar* line)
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

    struct TimerSchedulingApp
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
    };

    void Clock_ExplicitFrameDelta_AdvancesExactMicroseconds()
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

    struct AnimationFrameTimeApp
    {
        static inline UI::Animation::Float Moving = {};
        static inline UI::Animation::Float Skipped = {};
        static inline f32 MovingTarget = 0.0f;
        static inline bool AnimateSkipped = true;

        static void Build()
        {
            UI::Animation::To(&Moving, MovingTarget, 120.0f);
            if (AnimateSkipped) UI::Animation::To(&Skipped, MovingTarget > 0.0f ? 1.0f : 0.0f, 120.0f);
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::EndContainer();
        }
    };

    void Animation_SkippedFrames_CatchesUpToFrameTime()
    {
        Session* app = OpenFor<AnimationFrameTimeApp>({ 320, 240 }, false);
        Host::Step(app->Host, 16667);

        for (int frame = 1; frame <= 8; ++frame)
        {
            AnimationFrameTimeApp::MovingTarget = 1.0f + (f32)frame * 0.001f;
            AnimationFrameTimeApp::AnimateSkipped = frame == 1;
            Host::Step(app->Host, 16667);
        }
        CHECK(AnimationFrameTimeApp::Moving.Value > 0.5f);
        CHECK(AnimationFrameTimeApp::Skipped.Value == 0.0f);

        AnimationFrameTimeApp::AnimateSkipped = true;
        Host::Step(app->Host, 16667);
        CHECK(AnimationFrameTimeApp::Skipped.Finished && AnimationFrameTimeApp::Skipped.Value == 1.0f);
        Close(app);
    }

    struct AnimationRetargetApp
    {
        static inline UI::Animation::Float Position;
        static inline f32 Target = 0.0f;
        static inline f32 Duration = 100.0f;

        static void Build() { UI::Animation::To(&Position, Target, Duration, UI::Animation::Easing::SmoothStep); }
    };

    void Animation_Retargeting_SamplesOnceAndStopsAtTarget()
    {
        using App = AnimationRetargetApp;
        Session* app = OpenFor<App>({ 320, 240 }, false);
        App::Target = 1.0f;
        CHECK(Host::Step(app->Host, 1).Reasons & UI::FrameReason::Animation);
        App::Target = 0.0f;
        Host::Step(app->Host, 25000);
        CHECK(App::Position.Value == 0.15625f);
        Host::Step(app->Host, 50000);
        CHECK(App::Position.Value == 0.078125f);
        CHECK(!(Host::Step(app->Host, 50000).Reasons & UI::FrameReason::Animation));
        CHECK(App::Position.Finished && App::Position.Value == 0.0f);
        App::Target = 1.0f;
        App::Duration = 0.0f;
        CHECK(!(Host::Step(app->Host, 1).Reasons & UI::FrameReason::Animation));
        CHECK(App::Position.Finished && App::Position.Value == 1.0f);
        Close(app);
    }

    struct AnimationDecorativeApp
    {
        static inline UI::Animation::Float Fade = { .Kind = UI::Animation::Kind::Decorative };
        static inline u64 StartUs = 0;
        static inline f32 Progress = 0, Phase = 0;

        static void Build()
        {
            if (!StartUs) return;
            if (!Fade.Initialized) UI::Animation::From(&Fade, 0.0f, 1.0f, 1000.0f);
            else UI::Animation::To(&Fade, 1.0f, 1000.0f);
            Progress = UI::Animation::Progress(StartUs + 50000, 100.0f, UI::Animation::Kind::Decorative);
            Phase = UI::Animation::Phase(500.0f, 0.5f);
        }
    };

    void Animation_DecorativeEffects_RespectReducedMotionAndSettle()
    {
        using App = AnimationDecorativeApp;
        Session* app = OpenFor<App>({ 320, 240 }, false);
        App::StartUs = UI::GetFrameTimeUs() + 1;
        const auto& first = Host::Step(app->Host, 1);
        CHECK((first.Reasons & UI::FrameReason::Decorative) && !(first.Reasons & UI::FrameReason::Animation));
        CHECK(App::Progress == 0.0f);
        const f32 phase = App::Phase;
        Host::Step(app->Host, 100000);
        CHECK(App::Progress == 0.5f && App::Phase != phase);
        DO(app->Engine, "wait --max-frames 2");
        CHECK(App::Fade.Value > 0.0f && App::Fade.Value < 1.0f);
        Host::SetReducedMotion(app->Host, true);
        const auto& reduced = Host::Step(app->Host, 1);
        CHECK(!(reduced.Reasons & (UI::FrameReason::Decorative | UI::FrameReason::Animation)));
        CHECK(App::Fade.Finished && App::Fade.Value == 1.0f && App::Progress == 1.0f && App::Phase == 0.5f);
        Close(app);
    }

    static bool StartsWith(const SChar* text, const SChar* prefix)
    {
        for (; *prefix; ++text, ++prefix)
            if (*text != *prefix) return false;
        return true;
    }

    static const SChar* ClockNow(Automation::Engine* engine)
    {
        const Json::Value* now = Json::Get(Automation::Result(Automation::Run(engine, S("clock"))), S("now"));
        return now && Json::IsString(now) ? Json::AsString(now) : S("");
    }

    static u32 FramesTaken(const Json::Value& reply)
    {
        const Json::Value* frames = Json::Get(Automation::Result(reply), S("frames"));
        return frames ? Json::AsUInt(frames) : UINT32_MAX;
    }

    void Timers_VirtualTime_FiresAndCancelsScheduledWork()
    {
        Session* app = OpenFor<TimerSchedulingApp>();
        EventQueue::Queue* events = Host::GetEvents(app->Host);
        DO(app->Engine, "clock set 2026-01-15T09:30");
        DO(app->Engine, "click delay");
        CHECK(Tasks::Internal::Waiting(events, nullptr) == 1 && Tasks::InFlight(events) == 0);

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

    void Clock_FrameTime_AdvancesAcrossLeapDay()
    {
        Session* app = OpenFor<TimerSchedulingApp>();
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
}
