#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

namespace Typography
{
    enum class FontRole : u8
    {
        UI = 0,
        Emoji,
        Monospace,
        Serif,
    };

    const SChar* FamilyName(FontRole role);

    struct FontFamily
    {
        const SChar* Name = nullptr;
        u8 IsMonospaced : 1 = false;
    };

    u32 GetInstalledFamilies(const FontFamily** outFamilies);
}
