#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

// Font resolution. This header answers "which font"; rasterization is the renderer's job.
//
// Two neighbouring concerns need no backend and so are not here: emoji cluster segmentation
// lives in core/emoji.h, and UTF-8 conversion in core/types/schar.h — both are pure
// computation, and asking a platform for them only invites the platforms to disagree.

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

        // Reserved family names meaning "whatever this platform calls its UI font" and "its
        // monospaced font". Themes and theme JSON carry them around as ordinary family names;
        // ResolveFamily is what turns them into something a font system can look up.
        inline constexpr const SChar* SystemUIFamilyToken = S("system-ui");
        inline constexpr const SChar* MonospaceFamilyToken = S("monospace");

        // Never null; the returned bytes remain stable for the process lifetime.
        const SChar* FamilyName(FontRole role);

        // Maps the tokens above onto the native families; null or empty means the UI family. Any
        // other name passes through untouched.
        const SChar* ResolveFamily(const SChar* requested);

        struct FontFamily
        {
            const SChar* Name = nullptr;
            u8 IsMonospaced : 1 = false;
        };

        // Process-lifetime, name-sorted snapshot of installed OS families. The first call
        // enumerates every family and may be expensive.
        u32 GetInstalledFamilies(const FontFamily** outFamilies);
    }
}
