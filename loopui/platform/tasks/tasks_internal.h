#pragma once
#include "loopui/platform/tasks/tasks.h"

// What each platform's backend provides. tasks.cpp builds the public API on it, and keeps the
// timers of a queue on virtual time (the harness's) itself, firing them as plain tasks when due.
namespace Tasks::Backend
{
    // Fires after delayMs, then every periodMs when that isn't 0.
    Handle Submit(Fn work, CompletionFn done, void* context, u32 delayMs, u32 periodMs);
    void Cancel(Handle h);
    u32 InFlight(Runtime::EventQueue::Queue* queue);
    void ReleaseQueue(Runtime::EventQueue::Queue* queue);
}
