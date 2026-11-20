#include "loopui/pch.h"
#include "loopui/platform/tasks/tasks.h"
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
    };
    State g;

    void Work(void*) {}

    void Completed(void*)
    {
        if (++g.Completions < c_tasks) g.Submitted = g.Submitted && Tasks::IsValid(Tasks::Submit(Work, Completed, nullptr));
        else Runtime::RequestShutdown();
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

    const bool passed = result == 0 && g.Submitted && g.Completions == c_tasks && g.Begins >= c_tasks && g.TimeMonotonic;
    printf("%s Headless: result %d, %u completions, %u frames%s\n", passed ? "pass" : "FAIL", result, g.Completions, g.Begins,
        g.TimeMonotonic ? "" : ", time went backwards");
    return passed ? 0 : 1;
}
