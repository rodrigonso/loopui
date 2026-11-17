#include "loopui/pch_platform.h"
#include "loopui/platform/icons/icons_internal.h"

// Windows draws the semantic catalog out of Segoe Fluent Icons. The table is generated from
// tools/icon_catalog.txt, so adding an icon is a catalog edit rather than a change here.
//
// App catalogs never reach this file — icons.cpp resolves those from the registry, since a
// font family and a codepoint need nothing from the OS.

namespace
{
    constexpr const SChar* c_iconFamily = S("Segoe Fluent Icons");

    constexpr u32 c_fluentCodepoints[] = {
#include "loopui/platform/icons/win32/generated/fluent_codepoints.inc"
    };
    static_assert(sizeof(c_fluentCodepoints) / sizeof(c_fluentCodepoints[0]) == (u32)Icons::Id::Count);
}

Icons::Symbol Icons::Internal::ResolveSemantic(u32 id)
{
    u32 codepoint = c_fluentCodepoints[id];

    // A catalog entry can legitimately have no glyph on this platform; drawing nothing is the
    // right answer, not an error.
    return codepoint == 0 ? Icons::Symbol{} : Icons::GlyphSymbol(c_iconFamily, codepoint);
}
