#pragma once
#include "loopui/core/types/schar.h"
#include "loopui/platform/icons/icons.h"

namespace Icons
{
    constexpr CatalogId GetCatalog(Icon icon) { return (CatalogId)(icon.Encoded >> 32); }
    constexpr u32 GetValue(Icon icon) { return (u32)icon.Encoded; }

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
