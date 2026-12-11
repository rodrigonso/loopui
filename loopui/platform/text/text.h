#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

namespace Renderer::Typography
{
    enum class FontRole : u8
    {
        UI = 0,
        Emoji,
        Monospace,
        Serif,
    };

    inline constexpr const SChar* SystemUIFamilyToken = LOOPUI_S("system-ui");
    inline constexpr const SChar* SansSerifFamilyToken = LOOPUI_S("sans-serif");
    inline constexpr const SChar* SerifFamilyToken = LOOPUI_S("serif");
    inline constexpr const SChar* MonospaceFamilyToken = LOOPUI_S("monospace");
    inline constexpr const SChar* EmojiFamilyToken = LOOPUI_S("emoji");

    const SChar* FamilyName(FontRole role);

    inline const SChar* ResolveFamily(const SChar* requested)
    {
        if (!requested || requested[0] == u'\0') return FamilyName(FontRole::UI);
        if (SStr_CompareIgnoreCaseAscii(requested, SystemUIFamilyToken) == 0
            || SStr_CompareIgnoreCaseAscii(requested, SansSerifFamilyToken) == 0)
        {
            return FamilyName(FontRole::UI);
        }
        if (SStr_CompareIgnoreCaseAscii(requested, MonospaceFamilyToken) == 0) return FamilyName(FontRole::Monospace);
        if (SStr_CompareIgnoreCaseAscii(requested, SerifFamilyToken) == 0) return FamilyName(FontRole::Serif);
        if (SStr_CompareIgnoreCaseAscii(requested, EmojiFamilyToken) == 0) return FamilyName(FontRole::Emoji);
        return requested;
    }

    inline bool HasFamilyFallbackList(const SChar* familyList)
    {
        if (!familyList) return false;
        for (const SChar* p = familyList; *p != u'\0'; ++p)
        {
            if (*p == u',') return true;
        }
        return false;
    }

    // Parses the next comma-separated font family token from *cursor, trims ASCII whitespace
    // and matching outer quotes ('...' or "..."), resolves generic tokens, and writes to outToken.
    inline bool NextFontFamilyToken(const SChar** cursor, SChar* outToken, u32 outCapacity)
    {
        if (!cursor || !*cursor || !outToken || outCapacity < 2) return false;
        const SChar* p = *cursor;
        auto isSpace = [](SChar c) { return c == u' ' || c == u'\t' || c == u'\r' || c == u'\n'; };

        while (*p != u'\0')
        {
            while (*p == u',' || isSpace(*p)) ++p;
            if (*p == u'\0') break;

            const SChar* start = p;
            while (*p != u'\0' && *p != u',') ++p;
            const SChar* end = p;
            if (*p == u',') ++p;

            while (end > start && isSpace(*(end - 1))) --end;
            if (end - start >= 2 && ((start[0] == u'"' && *(end - 1) == u'"') || (start[0] == u'\'' && *(end - 1) == u'\'')))
            {
                ++start;
                --end;
            }
            if (end <= start) continue;

            const u32 len = (u32)(end - start);
            const u32 copyLen = len < (outCapacity - 1) ? len : (outCapacity - 1);
            for (u32 i = 0; i < copyLen; ++i) outToken[i] = start[i];
            outToken[copyLen] = u'\0';

            const SChar* resolved = ResolveFamily(outToken);
            if (resolved != outToken)
            {
                SStr_CopyCounted(outToken, outCapacity, resolved, SStr_Length(resolved));
            }
            *cursor = p;
            return true;
        }

        *cursor = p;
        outToken[0] = u'\0';
        return false;
    }

    // Zero-allocation, trivially-destructible cache key for font family names or fallback chains of any length.
    struct FontFamilyKey
    {
        u64 Hash;
        u32 Length;
        SChar Prefix[MAX_FONT_FAMILY_NAME];

        static FontFamilyKey Make(const SChar* str)
        {
            FontFamilyKey key = {};
            if (!str) return key;
            u64 hash = 14695981039346656037ull;
            u32 len = 0;
            while (str[len] != u'\0')
            {
                hash = (hash ^ (u64)(u16)str[len]) * 1099511628211ull;
                if (len + 1 < MAX_FONT_FAMILY_NAME) key.Prefix[len] = str[len];
                ++len;
            }
            key.Prefix[len < MAX_FONT_FAMILY_NAME ? len : MAX_FONT_FAMILY_NAME - 1] = u'\0';
            key.Hash = hash;
            key.Length = len;
            return key;
        }

        bool Matches(const FontFamilyKey& other) const
        {
            return Hash == other.Hash && Length == other.Length && SStr_Compare(Prefix, other.Prefix) == 0;
        }

        bool Matches(const SChar* str) const
        {
            if (!str) return Length == 0;
            if (Length < MAX_FONT_FAMILY_NAME) return SStr_Compare(Prefix, str) == 0;
            u64 hash = 14695981039346656037ull;
            u32 len = 0;
            while (str[len] != u'\0')
            {
                if (len + 1 < MAX_FONT_FAMILY_NAME && Prefix[len] != str[len]) return false;
                hash = (hash ^ (u64)(u16)str[len]) * 1099511628211ull;
                ++len;
            }
            return len == Length && hash == Hash;
        }
    };

    struct FontFamily
    {
        const SChar* Name = nullptr;
        u8 IsMonospaced : 1 = false;
    };

    u32 GetInstalledFamilies(const FontFamily** outFamilies);
}
