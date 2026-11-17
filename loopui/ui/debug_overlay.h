#pragma once
#include "loopui/core/types/basictypes.h"

struct SArena;

// Runtime diagnostics drawn over the app: frame rate, CPU and GPU time, layout phases, the hot,
// active and focused elements, and the element pool. Primary+` toggles it.
namespace UI::Internal::DebugOverlay
{
    // Registers the toggle among the framework's own actions.
    struct State;
    State* Create(SArena* permanentArena);
    void Bind(State* state);

    // Toggles on its action, and draws over the frame while shown. After the app's Build.
    void Build();
    // At the end of the frame, which began at frameStartTick, in Time::GetHighResTicks. Its CPU
    // time is the time since, less the time the renderer spent waiting on the GPU or compositor.
    void RecordFrame(u64 frameStartTick);
}
