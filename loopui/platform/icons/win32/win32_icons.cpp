#include "loopui/pch_platform.h"
#include "loopui/platform/icons/icons_internal.h"

namespace
{
    constexpr u32 c_fluentCodepoints[] = {
#include "loopui/platform/icons/win32/generated/fluent_codepoints.inc"
    };
    static_assert(sizeof(c_fluentCodepoints) / sizeof(c_fluentCodepoints[0]) == (u32)Icons::Id::Count);
}

Icons::Symbol Icons::Internal::ResolveSemantic(u32 id)
{
    static const Font::Family family = Font::FamilyOf(S("Segoe Fluent Icons"));
    const u32 codepoint = c_fluentCodepoints[id];
    return codepoint == 0 ? Icons::Symbol{} : Icons::Glyph{ family, codepoint };
}
