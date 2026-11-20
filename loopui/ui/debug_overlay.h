#pragma once
#include "loopui/core/types/basictypes.h"

struct SArena;

namespace UI::Internal::DebugOverlay
{
    struct State;
    State* Create(SArena* permanentArena);
    void Bind(State* state);

    void Build();
    void RecordFrame(u64 frameStartTick);
}
