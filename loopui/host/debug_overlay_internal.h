#pragma once
#include "loopui/core/types/basictypes.h"

struct SArena;

namespace Host::DebugOverlay
{
    struct State;
    State* Create(SArena* arena);
    void Build(State* state);
    void RecordFrame(State* state, u64 frameStartTick);
}
