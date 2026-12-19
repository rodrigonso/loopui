#pragma once
#include "loopui/platform/input/sink_internal.h"
#include "loopui/platform/input/drop.h"

namespace Windowing::Internal
{
    // Far enough outside that scaling to logical pixels can't bring it back onto the window.
    constexpr i32 c_pointerOutside = -32768;

    struct PointerTracker
    {
        Point32 LastPosition = {};
        bool HasLastPosition = false;
        bool TrackingClientLeave = false;
        bool TrackingNonClientLeave = false;

        bool PostMove(Input::Sink events, i32 x, i32 y);
        bool PostLeave(Input::Sink events, bool isNonClient, bool hasCapture);
        void Invalidate();
    };

    bool PostPointerMove(Input::Sink events, i32 x, i32 y);
    f32 GetScaleFactor();

    bool RegisterDropTarget(void* window, Input::Sink events);
    void RevokeDropTarget(void* window);

    Input::DropSummary SummarizeDropData(void* dataObject);
    Input::DropPayload* ReadDropData(void* dataObject, u32 wantedKinds = Input::DropKind::All);

    bool InitializeDirectManipulation(void* window, Input::Sink events, u32 updateMsg, uintptr_t timerId);
    void ShutdownDirectManipulation(void* window);
    void ResizeDirectManipulation(u32 width, u32 height);
    bool HandleDirectManipulationHitTest(void* window, u32 pointerId);
    void UpdateDirectManipulation();
    void StopDirectManipulation();
    void NotifyDirectManipulationFramePresented(void* window);
}
