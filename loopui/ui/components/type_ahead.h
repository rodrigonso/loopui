#pragma once
#include "loopui/core/types/sstring.h"

namespace UI::TypeAhead
{
    struct State
    {
        SChar Buffer[32] = {};
        u32 Length = 0;
        u64 LastUs = 0;
    };

    using LabelFn = SString (*)(i64 index, void* context);

    bool Feed(State* state, SString typed);
    i64 Find(const State& state, i64 count, i64 current, LabelFn labelAt, void* context);
    void Reset(State* state);
    bool IsActive(const State& state);
}
