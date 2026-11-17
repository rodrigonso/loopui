#pragma once
#include "loopui/core/types/schar.h"
#include "loopui/platform/icons/icons.h"

namespace Icons
{
    // The high half of Icon::Encoded. Semantic is the framework's own vocabulary; anything at
    // or above Icons::FirstAppCatalog is an app catalog and is resolved from the registry in
    // icons.cpp rather than by a backend.
    enum class Catalog : u32
    {
        None = 0,
        Semantic = 1,
    };

    constexpr Catalog GetCatalog(Icon icon) { return (Catalog)(icon.Encoded >> 32); }

    constexpr u32 GetValue(Icon icon) { return (u32)icon.Encoded; }

    // Portable dispatch: Semantic goes to the backend, app catalogs to the registry.
    Symbol Resolve(Icon icon);

    namespace Internal
    {
        // The backend's whole icon contract: map one Icons::Id to the platform's symbol.
        // `id` has already been range-checked against Id::Count.
        Symbol ResolveSemantic(u32 id);
    }
}
