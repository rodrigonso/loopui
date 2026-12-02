#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/ui/components/scroll_core.h"

namespace UI::VirtualizationCore
{
    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    void Resize(State* state, i64 itemCount);
    void SetExtent(State* state, i64 index, f32 extent);
    void Rebuild(State* state);

    f32 ItemStart(const State* state, i64 index);
    f32 ContentExtent(const State* state);
    i64 ItemAtPixel(const State* state, f32 pixel);

    ScrollCore::Metrics MakeScrollMetrics(const State* state, f32 viewportExtent);
}
