#pragma once
#include "loopui/core/types/schar.h"
#include "loopui/platform/icons/icons.h"

namespace Icons
{
    enum class Catalog : u32
    {
        None = 0,
        Semantic = 1,
    };

    constexpr Catalog GetCatalog(Icon icon) { return (Catalog)(icon.Encoded >> 32); }

    constexpr u32 GetValue(Icon icon) { return (u32)icon.Encoded; }

    Symbol Resolve(Icon icon);

    namespace Internal
    {
        struct State;
        State* Create(SArena* arena);
        void Bind(State* state);
        Symbol ResolveSemantic(u32 id);
    }
}
