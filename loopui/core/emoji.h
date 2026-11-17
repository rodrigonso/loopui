#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

// Emoji cluster segmentation: where one user-perceived emoji starts and ends in a UTF-16
// string, per the Unicode emoji grammar (ZWJ sequences, regional indicator pairs, keycaps,
// skin-tone modifiers, variation selectors).
//
// Not part of the Text contract: there is no OS to ask, so nothing here varies by platform.

namespace Emoji
{
    inline constexpr u32 c_maxEmojiClusterUnits = 24;

    inline bool DecodeUtf16(const SChar* s, u32 len, u32 i, u32* outCp, u32* outUnits)
    {
        if (i >= len) return false;
        u32 c = (u32)(u16)s[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < len)
        {
            u32 lo = (u32)(u16)s[i + 1];
            if (lo >= 0xDC00 && lo <= 0xDFFF)
            {
                *outCp = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
                *outUnits = 2;
                return true;
            }
        }
        *outCp = c;
        *outUnits = 1;
        return true;
    }

    inline bool IsZWJ(u32 c) { return c == 0x200D; }
    inline bool IsVS16(u32 c) { return c == 0xFE0F; }
    inline bool IsVS15(u32 c) { return c == 0xFE0E; }
    inline bool IsRegionalIndicator(u32 c) { return c >= 0x1F1E6 && c <= 0x1F1FF; }
    inline bool IsSkinToneModifier(u32 c) { return c >= 0x1F3FB && c <= 0x1F3FF; }
    inline bool IsKeycapBase(u32 c) { return c == 0x23 || c == 0x2A || (c >= 0x30 && c <= 0x39); }

    inline void ConsumeEmojiModifiers(const SChar* s, u32 len, u32* offset, u32* consumed)
    {
        u32 cp, units;
        if (DecodeUtf16(s, len, *offset, &cp, &units) && IsVS16(cp))
        {
            *consumed += units;
            *offset += units;
        }
        if (DecodeUtf16(s, len, *offset, &cp, &units) && IsSkinToneModifier(cp))
        {
            *consumed += units;
            *offset += units;
        }
    }

    namespace Internal
    {
        struct Range
        {
            u32 Lo, Hi;
        };

        // Code points that render as emoji with no variation selector. This list stays the
        // authoritative, readable form; the lookup below is derived from it at compile time.
        inline constexpr Range c_presentationRanges[] = {
            { 0x231A, 0x231B },
            { 0x23E9, 0x23EC },
            { 0x23F0, 0x23F0 },
            { 0x23F3, 0x23F3 },
            { 0x25FD, 0x25FE },
            { 0x2614, 0x2615 },
            { 0x2648, 0x2653 },
            { 0x267F, 0x267F },
            { 0x2693, 0x2693 },
            { 0x26A1, 0x26A1 },
            { 0x26AA, 0x26AB },
            { 0x26BD, 0x26BE },
            { 0x26C4, 0x26C5 },
            { 0x26CE, 0x26CE },
            { 0x26D4, 0x26D4 },
            { 0x26EA, 0x26EA },
            { 0x26F2, 0x26F3 },
            { 0x26F5, 0x26F5 },
            { 0x26FA, 0x26FA },
            { 0x26FD, 0x26FD },
            { 0x2705, 0x2705 },
            { 0x270A, 0x270B },
            { 0x2728, 0x2728 },
            { 0x274C, 0x274C },
            { 0x274E, 0x274E },
            { 0x2753, 0x2755 },
            { 0x2757, 0x2757 },
            { 0x2795, 0x2797 },
            { 0x27B0, 0x27B0 },
            { 0x27BF, 0x27BF },
            { 0x2B1B, 0x2B1C },
            { 0x2B50, 0x2B50 },
            { 0x2B55, 0x2B55 },
            { 0x1F004, 0x1F004 },
            { 0x1F0CF, 0x1F0CF },
            { 0x1F18E, 0x1F18E },
            { 0x1F191, 0x1F19A },
            { 0x1F1E6, 0x1F1FF },
            { 0x1F201, 0x1F201 },
            { 0x1F21A, 0x1F21A },
            { 0x1F22F, 0x1F22F },
            { 0x1F232, 0x1F236 },
            { 0x1F238, 0x1F23A },
            { 0x1F250, 0x1F251 },
            { 0x1F300, 0x1F320 },
            { 0x1F32D, 0x1F335 },
            { 0x1F337, 0x1F37C },
            { 0x1F37E, 0x1F393 },
            { 0x1F3A0, 0x1F3CA },
            { 0x1F3CF, 0x1F3D3 },
            { 0x1F3E0, 0x1F3F0 },
            { 0x1F3F4, 0x1F3F4 },
            { 0x1F3F8, 0x1F43E },
            { 0x1F440, 0x1F440 },
            { 0x1F442, 0x1F4FC },
            { 0x1F4FF, 0x1F53D },
            { 0x1F54B, 0x1F54E },
            { 0x1F550, 0x1F567 },
            { 0x1F57A, 0x1F57A },
            { 0x1F595, 0x1F596 },
            { 0x1F5A4, 0x1F5A4 },
            { 0x1F5FB, 0x1F64F },
            { 0x1F680, 0x1F6C5 },
            { 0x1F6CC, 0x1F6CC },
            { 0x1F6D0, 0x1F6D2 },
            { 0x1F6D5, 0x1F6D7 },
            { 0x1F6DC, 0x1F6DF },
            { 0x1F6EB, 0x1F6EC },
            { 0x1F6F4, 0x1F6FC },
            { 0x1F7E0, 0x1F7EB },
            { 0x1F7F0, 0x1F7F0 },
            { 0x1F90C, 0x1F93A },
            { 0x1F93C, 0x1F945 },
            { 0x1F947, 0x1F9FF },
            { 0x1FA70, 0x1FAFF },
        };

        // Every range above falls inside one of these two windows, so membership is a bit test
        // rather than a search. Line breaking asks this question once per character, and a search
        // there costs more than the 640 bytes these tables occupy.
        inline constexpr u32 c_lowBase = 0x2300;
        inline constexpr u32 c_lowCount = 0x2C00 - 0x2300;
        inline constexpr u32 c_highBase = 0x1F000;
        inline constexpr u32 c_highCount = 0x1FB00 - 0x1F000;

        template <u32 Base, u32 Count> struct PresentationBits
        {
            u8 Bits[(Count + 7) / 8] = {};

            constexpr PresentationBits()
            {
                for (const Range& range : c_presentationRanges)
                {
                    if (range.Hi < Base || range.Lo >= Base + Count) continue;

                    u32 lo = range.Lo < Base ? Base : range.Lo;
                    u32 hi = range.Hi >= Base + Count ? Base + Count - 1 : range.Hi;
                    for (u32 c = lo; c <= hi; c++)
                    {
                        Bits[(c - Base) >> 3] |= (u8)(1u << ((c - Base) & 7));
                    }
                }
            }

            constexpr bool Test(u32 c) const { return ((Bits[(c - Base) >> 3] >> ((c - Base) & 7)) & 1u) != 0; }
        };

        inline constexpr PresentationBits<c_lowBase, c_lowCount> c_lowBits{};
        inline constexpr PresentationBits<c_highBase, c_highCount> c_highBits{};

        constexpr bool AllRangesCovered()
        {
            for (const Range& range : c_presentationRanges)
            {
                bool inLow = range.Lo >= c_lowBase && range.Hi < c_lowBase + c_lowCount;
                bool inHigh = range.Lo >= c_highBase && range.Hi < c_highBase + c_highCount;
                if (!inLow && !inHigh) return false;
            }
            return true;
        }

        // A range added outside both windows would otherwise be dropped silently, and the emoji
        // it covers would stop rendering as emoji. Widen a window rather than deleting this.
        static_assert(AllRangesCovered(), "An emoji presentation range falls outside both lookup windows");
    }

    inline bool IsEmojiPresentationDefault(u32 c)
    {
        using namespace Internal;
        if (c - c_lowBase < c_lowCount) return c_lowBits.Test(c);
        if (c - c_highBase < c_highCount) return c_highBits.Test(c);
        return false;
    }

    inline bool IsEmojiCapableWithVS16(u32 c)
    {
        if (c == 0x00A9 || c == 0x00AE) return true;
        if (c >= 0x2000 && c <= 0x3300) return true;
        return c >= 0x1F000 && c <= 0x1FAFF;
    }

    inline u32 MatchEmojiCluster(const SChar* s, u32 len, u32 i)
    {
        u32 cp, units;
        if (!DecodeUtf16(s, len, i, &cp, &units)) return 0;

        if (IsRegionalIndicator(cp))
        {
            u32 nextCp, nextUnits;
            if (DecodeUtf16(s, len, i + units, &nextCp, &nextUnits) && IsRegionalIndicator(nextCp)) return units + nextUnits;
            return units;
        }

        if (IsKeycapBase(cp))
        {
            u32 j = i + units;
            u32 consumed = units;
            u32 nextCp, nextUnits;
            if (DecodeUtf16(s, len, j, &nextCp, &nextUnits) && IsVS16(nextCp))
            {
                consumed += nextUnits;
                j += nextUnits;
            }
            if (DecodeUtf16(s, len, j, &nextCp, &nextUnits) && nextCp == 0x20E3) return consumed + nextUnits;
            return 0;
        }

        u32 nextCp, nextUnits;
        bool hasNext = DecodeUtf16(s, len, i + units, &nextCp, &nextUnits);
        if (hasNext && IsVS15(nextCp)) return 0;
        bool isBase = IsEmojiPresentationDefault(cp) || (hasNext && IsVS16(nextCp) && IsEmojiCapableWithVS16(cp));
        if (!isBase) return 0;

        u32 j = i + units;
        u32 consumed = units;
        ConsumeEmojiModifiers(s, len, &j, &consumed);

        for (;;)
        {
            u32 joiner, joinerUnits;
            if (!DecodeUtf16(s, len, j, &joiner, &joinerUnits) || !IsZWJ(joiner)) break;

            u32 emoji, emojiUnits;
            if (!DecodeUtf16(s, len, j + joinerUnits, &emoji, &emojiUnits)) break;
            if (!(IsEmojiPresentationDefault(emoji) || IsEmojiCapableWithVS16(emoji) || IsRegionalIndicator(emoji)))
            {
                break;
            }

            consumed += joinerUnits + emojiUnits;
            j += joinerUnits + emojiUnits;
            ConsumeEmojiModifiers(s, len, &j, &consumed);
        }

        return consumed <= c_maxEmojiClusterUnits ? consumed : 0;
    }

    inline bool StringHasEmoji(const SChar* s, u32 len)
    {
        bool candidate = false;
        for (u32 i = 0; i < len; i++)
        {
            if ((u16)s[i] >= 0x200D)
            {
                candidate = true;
                break;
            }
        }
        if (!candidate) return false;

        for (u32 i = 0; i < len;)
        {
            u32 units = MatchEmojiCluster(s, len, i);
            if (units) return true;

            u32 cp;
            if (!DecodeUtf16(s, len, i, &cp, &units)) break;
            i += units;
        }
        return false;
    }
}
