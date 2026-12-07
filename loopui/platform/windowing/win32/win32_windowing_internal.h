#pragma once
#include "loopui/platform/event_queue/event_queue_internal.h"
#include "loopui/platform/input/drop.h"

namespace Windowing::Internal
{
    bool RegisterDropTarget(void* window, EventQueue::Queue* events);
    void RevokeDropTarget(void* window);

    Input::DropSummary SummarizeDropData(void* dataObject);
    Input::DropPayload* ReadDropData(void* dataObject, u32 wantedKinds = Input::DropKind::All);

    bool InitializeDirectManipulation(void* window, EventQueue::Queue* events, u32 updateMsg, uintptr_t timerId);
    void ShutdownDirectManipulation(void* window);
    void ResizeDirectManipulation(u32 width, u32 height);
    bool HandleDirectManipulationHitTest(void* window, u32 pointerId);
    void UpdateDirectManipulation();
    void StopDirectManipulation();
    void NotifyDirectManipulationFramePresented(void* window);
}
