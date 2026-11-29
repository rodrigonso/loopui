#pragma once
#include "loopui/platform/input/drop.h"

namespace Runtime::EventQueue
{
    struct Queue;
}

namespace Windowing::Internal
{
    // Takes drops from other apps on the window, through OLE, which the window's thread must have
    // started with OleInitialize. What a drag offers and what it drops are posted to the queue.
    bool RegisterDropTarget(void* window, Runtime::EventQueue::Queue* events);
    void RevokeDropTarget(void* window);

    // What an OLE data object offers, and what dropping it delivers, read as a drag's is.
    Input::DropSummary SummarizeDropData(void* dataObject);
    Input::DropPayload* ReadDropData(void* dataObject, u32 wantedKinds = Input::DropKind::All);
}
