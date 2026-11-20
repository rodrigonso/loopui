#include "loopui/pch.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/tasks/tasks.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/runtime/hosts.h"
#include "loopui/runtime/runtime.h"
#include <stdio.h>

namespace
{
    constexpr u32 c_tasks = 3;

    struct State
    {
        u32 Begins = 0;
        u32 Completions = 0;
        u64 LastTimeUs = 0;
        bool TimeMonotonic = true;
        bool Submitted = true;

        Tasks::Handle Self = Tasks::InvalidHandle;
        u32 SelfPublished = 0;
        u32 SelfReturned = 0;
        bool CanceledInWork = false;
        bool SelfCompleted = false;
        bool SelfFreed = false;
        Tasks::Handle Poller = Tasks::InvalidHandle;
        u32 Polls = 0;
        u32 PollsAfterCancel = 0;
        bool PollerCanceled = false;
    };
    State g;

    void Work(void*) {}

    // Cancels itself from its own work: it must not wait on itself, and must still be freed.
    void CancelsItself(void*)
    {
        while (!SAtomicLoad(&g.SelfPublished)) {}
        Tasks::Cancel(g.Self);
        g.CanceledInWork = Tasks::IsCanceled();
        SAtomicStore(&g.SelfReturned, 1);
    }

    void SelfCompleted(void*) { g.SelfCompleted = true; }

    // A periodic task that ends by cancelling itself from its own completion.
    void Poll(void*)
    {
        if (g.PollerCanceled)
        {
            ++g.PollsAfterCancel;
            return;
        }
        ++g.Polls;
        g.SelfFreed = SAtomicLoad(&g.SelfReturned) && Tasks::InFlight(Runtime::EventQueue::Current()) == 0;
        if (!g.SelfFreed && g.Polls < 2000) return;
        Tasks::Cancel(g.Poller);
        g.PollerCanceled = true;
        Runtime::RequestShutdown();
    }

    void Completed(void*)
    {
        if (++g.Completions < c_tasks)
        {
            g.Submitted = g.Submitted && Tasks::IsValid(Tasks::Submit(Work, Completed, nullptr));
            return;
        }
        g.Self = Tasks::Submit(CancelsItself, SelfCompleted, nullptr);
        SAtomicStore(&g.SelfPublished, 1);
        g.Poller = Tasks::SubmitPeriodic(nullptr, Poll, nullptr, 5);
        g.Submitted = g.Submitted && Tasks::IsValid(g.Self) && Tasks::IsValid(g.Poller);
    }

    void Initialize(SArena*, SArena*, const SChar*) { g.Submitted = Tasks::IsValid(Tasks::Submit(Work, Completed, nullptr)); }

    void Begin()
    {
        ++g.Begins;
        const u64 now = Runtime::GetFrameTimeUs();
        if (now < g.LastTimeUs) g.TimeMonotonic = false;
        g.LastTimeUs = now;
    }
}

int main(int, char**)
{
    Runtime::Config config = {};
    config.AppName = S("LoopUIHeadlessTests");
    config.AppDataDirectory = S("headless-test-data");
    config.Initialize = Initialize;
    config.Begin = Begin;
    const int result = Runtime::RunHeadless(config);

    const bool selfCancel = g.CanceledInWork && !g.SelfCompleted && g.SelfFreed && g.PollsAfterCancel == 0;
    const bool passed = result == 0 && g.Submitted && g.Completions == c_tasks && g.Begins >= c_tasks && g.TimeMonotonic && selfCancel;
    printf("%s Headless: result %d, %u completions, %u frames%s\n", passed ? "pass" : "FAIL", result, g.Completions, g.Begins,
        g.TimeMonotonic ? "" : ", time went backwards");
    if (!selfCancel)
        printf("FAIL a task cancelling itself: cancelled in work %d, completed %d, freed %d after %u polls, polled after cancel %u\n",
            g.CanceledInWork, g.SelfCompleted, g.SelfFreed, g.Polls, g.PollsAfterCancel);
    return passed ? 0 : 1;
}
