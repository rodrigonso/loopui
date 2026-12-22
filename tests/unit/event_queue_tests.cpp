#include "tests/unit/support.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/runtime/context_internal.h"
#include "loopui/runtime/tasks_internal.h"
#include <thread>

namespace UnitTests
{
    namespace Queue = EventQueue;

    void Tasks_SelfCanceledWork_ExternalCancelWaitsForReturn()
    {
        struct State
        {
            Tasks::Handle Task;
            SEvent Published;
            SEvent Canceled;
            SEvent OwnerReturned;
            u32 Finished = 0;
        } state = {};
        auto* queue = Queue::Create(g_arena);
        Runtime::Context context = { .Events = queue };
        Runtime::Bind(&context);
        Tasks::Initialize(g_arena);
        state.Task = Tasks::Submit([](void* data)
        {
            auto& worker = *static_cast<State*>(data);
            SEventWait(&worker.Published);
            Tasks::Cancel(worker.Task);
            SEventSignal(&worker.Canceled);
            SEventWaitFor(&worker.OwnerReturned, 50);
            SAtomicStore(&worker.Finished, 1);
        }, nullptr, &state);
        SEventSignal(&state.Published);
        if (Expect(Tasks::IsValid(state.Task) && SEventWaitFor(&state.Canceled, 5000), "worker canceled itself"))
        {
            Tasks::Cancel(state.Task);
            Expect(SAtomicLoad(&state.Finished) != 0, "owner waited for the self-canceled worker to return");
            Expect(!Tasks::Internal::Snapshot(queue).InFlight, "the worker's slot was reclaimed");
        }
        SEventSignal(&state.OwnerReturned);
        Tasks::Shutdown();
        Expect(Queue::IsEmpty(queue), "self-canceled work posts no completion");
        Runtime::Bind(nullptr);
        Queue::Destroy(queue);
    }

    void Tasks_CancelQueuedTimer_DropsStaleCompletionBeforeSlotReuse()
    {
        struct Clock
        {
            u64 Now = 0;
            SEvent Posted = {};
        } clock;
        auto* queue = Queue::Create(g_arena, {
            .User = &clock,
            .Clock = [](void* user) { return static_cast<Clock*>(user)->Now; },
            .Wake = [](void* user) { SEventSignal(&static_cast<Clock*>(user)->Posted); },
            .VirtualTime = true,
        });
        Runtime::Context context = { .Events = queue };
        Runtime::Bind(&context);
        Tasks::Initialize(g_arena);
        const auto done = [](void* data) { ++*static_cast<u32*>(data); };
        u32 canceled = 0, completed = 0;
        const auto first = Tasks::SubmitPeriodic(nullptr, done, &canceled, 1);
        const auto waiting = Tasks::Internal::Snapshot(queue);
        Expect(!waiting.InFlight && !waiting.Waiting && waiting.NextDueUs == 1000, "periodic timers set a deadline without blocking idle");
        clock.Now = 1000;
        Tasks::Internal::Advance(queue);
        Expect(SEventWaitFor(&clock.Posted, 5000), "first timer posted its completion");
        Tasks::Cancel(first);
        Expect(!Tasks::Internal::Snapshot(queue).InFlight, "cancellation releases dispatch capacity before the queue drains");

        const auto next = Tasks::SubmitDelayed(nullptr, done, &completed, 1);
        Expect(Tasks::IsValid(next), "a replacement timer can be scheduled");
        Tasks::Cancel(first);
        clock.Now = 2000;
        Tasks::Internal::Advance(queue);
        Expect(SEventWaitFor(&clock.Posted, 5000), "replacement timer posted its completion");
        Queue::DrainCalls(queue);
        Expect(!canceled && completed == 1, "only the replacement completion ran");
        Expect(Tasks::Internal::Snapshot(queue).NextDueUs == UINT64_MAX, "the canceled periodic task did not rearm");
        Tasks::BeginShutdown();
        Expect(!Tasks::IsValid(Tasks::SubmitDelayed(nullptr, done, &completed, 1)), "virtual timers reject work at shutdown");
        Tasks::Shutdown();
        Runtime::Bind(nullptr);
        Queue::Destroy(queue);
    }

    void Tasks_NamedWork_StaysActiveUntilTheQueueHandlesItsEnd()
    {
        auto* queue = Queue::Create(g_arena);
        Runtime::Context context = { .Events = queue };
        Runtime::Bind(&context);
        Tasks::Initialize(g_arena);
        const auto active = [queue] { return Tasks::Internal::Snapshot(queue).NamedCount; };

        const auto first = Tasks::Begin(S("first"));
        std::thread([first] { Tasks::End(first); Tasks::End(first); }).join();
        Expect(active() == 1, "ended work counts until the frame thread handles it");
        Expect(Queue::DrainCalls(queue) == 1 && !active(), "a second End is ignored");

        const auto second = Tasks::Begin(S("second"));
        Tasks::End(first);
        Tasks::Cancel(second);
        Tasks::End(second);
        Expect(Queue::IsEmpty(queue) && !active(), "stale and canceled handles end nothing");

        for (u32 i = 0; i < Tasks::Internal::c_maxNamed; ++i) Tasks::Begin(S("many"));
        const auto extra = Tasks::Begin(S("extra"));
        Tasks::End(extra);
        Expect(!Tasks::IsValid(extra) && active() == Tasks::Internal::c_maxNamed, "a full table ignores more work");
        Expect(Tasks::IsValid(Tasks::Submit(nullptr, nullptr, nullptr)), "named work takes no task slots");

        Tasks::Shutdown();
        Tasks::End(second);
        Runtime::Bind(nullptr);
        Queue::Destroy(queue);
    }

    void EventQueue_LongStall_CoalescesMovesWithoutDroppingButtonsOrCalls()
    {
        Queue::Queue* queue = Queue::Create(g_arena);

        Queue::Sink(queue).PointerButton(Input::PointerButton::Left, true, 0);
        for (i32 i = 0; i < 20000; i++) Queue::Sink(queue).PointerMove(i, i);
        Queue::Sink(queue).PointerButton(Input::PointerButton::Left, false, 0);
        u32 invoked = 0;
        for (u32 i = 0; i < 1000; i++) Queue::Call(queue, [](void* data) { ++*(u32*)data; }, &invoked);

        u32 moves = 0, buttons = 0, calls = 0;
        bool ordered = true;
        i32 lastX = -1;
        Queue::Event event;
        while (Queue::Pop(queue, &event))
        {
            if (event.Fn)
            {
                ordered = ordered && buttons == 2;
                event.Fn(event.Data);
                calls++;
            }
            else if (event.Input.Kind == Input::EventKind::MouseMove)
            {
                ordered = ordered && event.Input.Position.X > lastX && buttons == 1;
                lastX = event.Input.Position.X;
                moves++;
            }
            else if (event.Input.Kind == Input::EventKind::PointerDown || event.Input.Kind == Input::EventKind::PointerUp)
            {
                ordered = ordered && (buttons == 0 ? event.Input.Kind == Input::EventKind::PointerDown
                                                   : event.Input.Kind == Input::EventKind::PointerUp);
                buttons++;
            }
        }
        Expect(buttons == 2 && calls == 1000 && invoked == 1000, "a long stall keeps every press, release and call");
        Expect(ordered, "a long stall keeps events in order");
        Expect(lastX == 19999, "the last pointer move is kept");
        Expect(moves == 127, "moves are merged once the queue is half full");
        Queue::Destroy(queue);
    }

    void EventQueue_WrappedGrowth_PreservesOrderAndUsesFullCapacity()
    {
        auto* queue = Queue::Create(g_arena);
        Queue::Event event;
        const auto post = [queue](u32 value) { return Queue::Post(queue, { .Kind = Input::EventKind::Text, .CodePoint = value }); };
        for (u32 i = 0; i < 200; ++i) post(i);
        for (u32 i = 0; i < 100; ++i) Queue::Pop(queue, &event);

        constexpr u32 end = 100 + 65536;
        u32 next = 200;
        while (next < end && post(next)) ++next;
        Expect(next == end && !post(end), "all 65536 slots are usable before rejecting input");
        Expect(Queue::Pop(queue, &event) && event.Input.CodePoint == 100 && post(end), "popping one event restores capacity");
        u32 expected = 101;
        while (Queue::Pop(queue, &event) && event.Input.CodePoint == expected) ++expected;
        Expect(expected == end + 1 && Queue::IsEmpty(queue), "wrapped events survive growth and refill in FIFO order");
        Queue::Destroy(queue);
    }

    void EventQueue_ShortBurst_KeepsEveryMove()
    {
        Queue::Queue* queue = Queue::Create(g_arena);
        for (i32 i = 0; i < 50; i++) Queue::Sink(queue).PointerMove(i, 0);
        u32 moves = 0;
        Queue::Event event;
        while (Queue::Pop(queue, &event)) moves++;
        Expect(moves == 50, "a short queue keeps every move");
        Queue::Destroy(queue);
    }

    void EventQueue_StandaloneDrain_WakesAndRunsReentrantCallsInOrder()
    {
        const u32 live = SArena_LiveCount();
        SArena* arena = SArena_Create({ .Name = "queue standalone" });

        Queue::Queue* plain = Queue::Create(arena);
        Expect(Queue::Now(plain) > 0, "standalone queue has a live monotonic clock");
        Expect(Queue::DrainCalls(plain) == 0, "empty standalone queue drains zero calls");
        Queue::Destroy(plain);

        struct DispatchState
        {
            Queue::Queue* Queue = nullptr;
            SEvent Wake = {};
            u64 MainThread = SCurrentThreadId();
            u32 Order[4] = {};
            u32 Count = 0;
            bool AllOnMain = true;
            bool WorkerReadClock = false;
        } state = {};
        auto* queue = Queue::Create(arena, {
            .User = &state,
            .Clock = [](void* user) -> u64
            {
                auto* dispatch = static_cast<DispatchState*>(user);
                if (SCurrentThreadId() != dispatch->MainThread) dispatch->WorkerReadClock = true;
                return 1234;
            },
            .Wake = [](void* user) { SEventSignal(&static_cast<DispatchState*>(user)->Wake); },
            .VirtualTime = true,
        });
        state.Queue = queue;
        Runtime::Context context = { .Events = queue };
        Runtime::Bind(&context);

        struct Item
        {
            DispatchState* State;
            u32 Value;
            Item* Nested = nullptr;

            static void Run(void* data)
            {
                auto& item = *(Item*)data;
                auto& state = *item.State;
                if (SCurrentThreadId() != state.MainThread) state.AllOnMain = false;
                if (state.Count < 4) state.Order[state.Count] = item.Value;
                ++state.Count;
                if (item.Nested) Queue::Call(state.Queue, Run, item.Nested);
            }
        };
        Item nested = { &state, 3 };
        Item items[] = { { &state, 1 }, { &state, 2, &nested }, { &state, 4 } };
        bool workerBound = false;
        std::thread worker([&]
        {
            workerBound = Queue::Current() != nullptr;
            for (Item& item : items) Queue::Call(queue, Item::Run, &item);
        });
        worker.join();

        Expect(!workerBound && Queue::Current() == queue, "only the frame thread has an implicit queue");
        Expect(!state.WorkerReadClock, "posting callbacks does not read the virtual input clock");
        Expect(SEventWaitFor(&state.Wake, 1000), "background Call signals the standalone wake callback");
        Expect(Queue::DrainCalls(queue) == 4, "DrainCalls runs queued and re-entrant Call callbacks");
        Expect(state.AllOnMain, "DrainCalls runs callbacks on the draining thread");
        Expect(state.Count == 4 && state.Order[0] == 1 && state.Order[1] == 2 && state.Order[2] == 4 && state.Order[3] == 3,
            "DrainCalls preserves FIFO order");
        Expect(Queue::DrainCalls(queue) == 0, "second DrainCalls returns zero when empty");
        Expect(Queue::DrainCalls(nullptr) == 0, "DrainCalls tolerates nullptr");
        Queue::Sink(queue).Text(u'a');
        Queue::Event input;
        Expect(Queue::Pop(queue, &input) && input.Input.TimestampUs == 1234, "input retains its virtual timestamp");

        Runtime::Bind(nullptr);
        Queue::Destroy(queue);
        SArena_Release(arena);
        Expect(SArena_LiveCount() == live, "standalone queue leaves no arena behind");
    }
}
