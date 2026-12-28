#pragma once
#include "loopui/platform/input/sink_internal.h"
#include "loopui/platform/input/drop.h"

namespace Windowing::Internal
{
    struct TouchContacts
    {
        static constexpr u32 Capacity = 8;
        u32 Ids[Capacity] = {};
        u32 Count = 0;

        bool Track(u32 id, Input::EventKind kind)
        {
            using Input::EventKind;
            for (u32 i = 0; i < Count; ++i)
            {
                if (Ids[i] != id) continue;
                if (kind == EventKind::TouchUp || kind == EventKind::TouchCancel) Ids[i] = Ids[--Count];
                return kind != EventKind::TouchDown;
            }
            if (kind != EventKind::TouchDown || Count == Capacity) return false;
            Ids[Count++] = id;
            return true;
        }
    };

    void PostPointerMove(Physical::Point point);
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
