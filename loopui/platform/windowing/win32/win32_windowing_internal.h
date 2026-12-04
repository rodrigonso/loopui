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

    bool InitializeDirectManipulation(void* window, Runtime::EventQueue::Queue* events, u32 updateMsg, uintptr_t timerId);
    void ShutdownDirectManipulation(void* window);
    void ResizeDirectManipulation(u32 width, u32 height);
    bool HandleDirectManipulationHitTest(void* window, u32 pointerId);
    void UpdateDirectManipulation();
    void StopDirectManipulation();
    void NotifyDirectManipulationFramePresented(void* window);
}
