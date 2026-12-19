#pragma once
#include "loopui/core/types/schar.h"
#include "loopui/renderer/icons/icons.h"

namespace Icons
{
    Symbol Resolve(Icon icon);

    namespace Internal
    {
        struct State;
        State* Create(SArena* arena);
        void Bind(State* state);
        void BeginFrame();
        bool EndFrame();
        u32 CatalogGeneration(Icon icon);
        Symbol ResolveSemantic(u32 id);
    }
}
