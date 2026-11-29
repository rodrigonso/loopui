#pragma once
#include "loopui/platform/input/drop.h"

namespace Runtime::EventQueue
{
    struct Queue;
}

namespace Windowing::Internal
{
    bool RegisterDropTarget(void* window, Runtime::EventQueue::Queue* events);
    void RevokeDropTarget(void* window);

    Input::DropSummary SummarizeDropData(void* dataObject);
    Input::DropPayload* ReadDropData(void* dataObject, u32 wantedKinds = Input::DropKind::All);
}
