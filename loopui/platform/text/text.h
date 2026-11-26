#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

namespace Text
{
    namespace Typography
    {
        enum class FontRole : u8
        {
            UI = 0,
            Emoji,
            Monospace,
        };

        inline constexpr const SChar* SystemUIFamilyToken = LOOPUI_S("system-ui");
        inline constexpr const SChar* MonospaceFamilyToken = LOOPUI_S("monospace");

        const SChar* FamilyName(FontRole role);

        const SChar* ResolveFamily(const SChar* requested);

        struct FontFamily
        {
            const SChar* Name = nullptr;
            u8 IsMonospaced : 1 = false;
        };

        u32 GetInstalledFamilies(const FontFamily** outFamilies);
    }
}
