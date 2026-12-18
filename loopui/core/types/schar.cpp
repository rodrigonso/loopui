#include "loopui/pch_core.h"
#include "loopui/core/types/schar.h"

#include <stdarg.h>
#include <stdio.h>

u32 SStr_Length(const SChar* str)
{
    if (!str) return 0;
    u32 length = 0;
    while (str[length]) length++;
    return length;
}

i32 SStr_Compare(const SChar* a, const SChar* b)
{
    if (a == b) return 0;
    if (!a) return -1;
    if (!b) return 1;

    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return (i32)((u32)*a - (u32)*b);
}

namespace
{
    inline SChar ToLowerAscii(SChar c) { return (c >= u'A' && c <= u'Z') ? (SChar)(c + (u'a' - u'A')) : c; }
}

i32 SStr_CompareIgnoreCaseAscii(const SChar* a, const SChar* b)
{
    if (a == b) return 0;
    if (!a) return -1;
    if (!b) return 1;

    while (*a)
    {
        SChar ca = ToLowerAscii(*a);
        SChar cb = ToLowerAscii(*b);
        if (ca != cb) return (i32)((u32)ca - (u32)cb);
        a++;
        b++;
    }
    return (i32)(0u - (u32)ToLowerAscii(*b));
}

u32 SStr_CopyCounted(SChar* dest, u32 capacity, const SChar* src, u32 srcLength)
{
    if (!dest || capacity == 0) return 0;
    if (!src)
    {
        dest[0] = 0;
        return 0;
    }

    u32 toCopy = srcLength < (capacity - 1) ? srcLength : (capacity - 1);
    for (u32 i = 0; i < toCopy; i++) dest[i] = src[i];
    dest[toCopy] = 0;
    return toCopy;
}

u32 SStr_Copy(SChar* dest, u32 capacity, const SChar* src) { return SStr_CopyCounted(dest, capacity, src, SStr_Length(src)); }

u32 SStr_Append(SChar* dest, u32 capacity, const SChar* src)
{
    if (!dest || capacity == 0) return 0;

    u32 existing = SStr_Length(dest);
    if (existing >= capacity - 1)
    {
        dest[capacity - 1] = 0;
        return capacity - 1;
    }

    u32 appended = SStr_CopyCounted(dest + existing, capacity - existing, src, SStr_Length(src));
    return existing + appended;
}

void SStr_ToLowerAscii(SChar* str)
{
    if (!str) return;
    for (u32 i = 0; str[i]; i++) str[i] = ToLowerAscii(str[i]);
}

namespace
{
    inline void PushChar(SChar* buffer, u32 capacity, u32& length, SChar c)
    {
        if (length < capacity - 1) buffer[length] = c;
        length++;
    }

    inline void PushAscii(SChar* buffer, u32 capacity, u32& length, const char* ascii)
    {
        for (const char* p = ascii; *p; p++) PushChar(buffer, capacity, length, (SChar)(u8)*p);
    }

    u32 DecodeUtf8(const u8* bytes, u32 length, u32* index);

    const char* ArgName(SFormatArg arg)
    {
        switch (arg)
        {
        case SFormatArg::Int32: return "a 32-bit integer";
        case SFormatArg::Int64: return "a 64-bit integer";
        case SFormatArg::Double: return "a float or double";
        case SFormatArg::WideString: return "a const SChar*";
        case SFormatArg::NarrowString: return "a const char*";
        case SFormatArg::Pointer: return "a pointer";
        case SFormatArg::Null: return "nullptr";
        case SFormatArg::Other: break;
        }
        return "a value that can't be formatted";
    }

#if defined(_DEBUG)
    constexpr bool c_failOnMismatch = true;
#else
    constexpr bool c_failOnMismatch = false;
#endif

    [[noreturn, maybe_unused]] S_NOINLINE void FailFormat(const SChar* format, u32 index, const char* problem, const char* hint)
    {
        static SChar s_message[512];
        u32 length = 0;
        constexpr u32 capacity = (u32)(sizeof(s_message) / sizeof(s_message[0]));
        char place[48];
        snprintf(place, sizeof(place), "SStr_Format argument %u ", index + 1);
        PushAscii(s_message, capacity, length, place);
        PushAscii(s_message, capacity, length, problem);
        if (hint)
        {
            PushAscii(s_message, capacity, length, ". ");
            PushAscii(s_message, capacity, length, hint);
        }
        PushAscii(s_message, capacity, length, ". Format: \"");
        for (const SChar* f = format; *f; f++) PushChar(s_message, capacity, length, *f);
        PushChar(s_message, capacity, length, u'"');
        s_message[length < capacity - 1 ? length : capacity - 1] = 0;
        S_FAIL(s_message);
        __builtin_unreachable();
    }

    struct Conversion
    {
        SFormatArg Wanted[4];
        u32 WantedCount;
        const char* What;
    };

    [[maybe_unused]] const char* HintFor(SFormatArg given, SFormatArg wanted)
    {
        if (given == SFormatArg::NarrowString) return "Use %hs for a UTF-8 const char*";
        if (given == SFormatArg::WideString) return "Use %s for a const SChar*";
        if (given == SFormatArg::Int64) return "Use %lld, %llu or %zu for a 64-bit integer";
        if (given == SFormatArg::Int32 && wanted == SFormatArg::Int64) return "Drop the l, ll, z, j or t, or cast to a 64-bit type";
        if (given == SFormatArg::Double) return "Use %f or %g for a float or double";
        return nullptr;
    }

    u32 Format(SChar* buffer, u32 capacity, const SChar* format, const SFormatArg* types, u32 typeCount, va_list args)
    {
        if (!buffer || capacity == 0) return 0;
        if (!format)
        {
            buffer[0] = 0;
            return 0;
        }

        u32 length = 0;
        u32 argIndex = 0;

        auto mark = [&](const char* what, const char* problem)
        {
            PushChar(buffer, capacity, length, u'<');
            PushAscii(buffer, capacity, length, what);
            PushChar(buffer, capacity, length, u' ');
            PushAscii(buffer, capacity, length, problem);
            PushChar(buffer, capacity, length, u'>');
        };

        auto skip = [&]()
        {
            if (argIndex >= typeCount) return;
            switch (types[argIndex++])
            {
            case SFormatArg::Int32: (void)va_arg(args, int); break;
            case SFormatArg::Int64: (void)va_arg(args, long long); break;
            case SFormatArg::Double: (void)va_arg(args, double); break;
            default: (void)va_arg(args, void*); break;
            }
        };

        auto take = [&](const Conversion& conversion) -> bool
        {
            if (!types) return true;
            if (argIndex >= typeCount)
            {
                if constexpr (c_failOnMismatch) FailFormat(format, argIndex, "is missing: the format has more conversions than arguments", nullptr);
                mark(conversion.What, "missing");
                return false;
            }
            const SFormatArg given = types[argIndex];
            for (u32 i = 0; i < conversion.WantedCount; i++)
            {
                if (conversion.Wanted[i] != given) continue;
                argIndex++;
                return true;
            }
            if constexpr (c_failOnMismatch)
            {
                char problem[160];
                snprintf(problem, sizeof(problem), "is %s, but its conversion %s takes %s", ArgName(given), conversion.What,
                    ArgName(conversion.Wanted[0]));
                FailFormat(format, argIndex, problem, HintFor(given, conversion.Wanted[0]));
            }
            char problem[48];
            snprintf(problem, sizeof(problem), "got %s", ArgName(given));
            mark(conversion.What, problem);
            skip();
            return false;
        };

        for (const SChar* p = format; *p;)
        {
            if (*p != u'%')
            {
                PushChar(buffer, capacity, length, *p++);
                continue;
            }

            p++;
            if (*p == u'%')
            {
                PushChar(buffer, capacity, length, u'%');
                p++;
                continue;
            }

            char spec[32];
            u32 specLen = 0;
            spec[specLen++] = '%';

            while (*p && specLen < sizeof(spec) - 2)
            {
                SChar c = *p;
                bool isSpecChar = (c == u'-' || c == u'+' || c == u' ' || c == u'#' || c == u'0' || c == u'.' || c == u'*'
                                   || (c >= u'0' && c <= u'9') || c == u'l' || c == u'h' || c == u'z' || c == u'j' || c == u't' || c == u'L');
                if (!isSpecChar) break;
                spec[specLen++] = (char)c;
                p++;
            }

            if (!*p) break;
            SChar conversion = *p++;
            spec[specLen++] = (char)conversion;
            spec[specLen] = '\0';

            char what[8] = {};
            for (u32 i = 0; i < specLen && i < sizeof(what) - 1; i++) what[i] = spec[i];

            bool isWide = false;
            bool isShort = false;
            bool hasStar = false;
            for (u32 i = 0; i < specLen; i++)
            {
                if (spec[i] == 'l' || spec[i] == 'z' || spec[i] == 'j' || spec[i] == 't') isWide = true;
                if (spec[i] == 'h') isShort = true;
                if (spec[i] == '*') hasStar = true;
            }

            if (hasStar && types)
            {
                if constexpr (c_failOnMismatch)
                    FailFormat(format, argIndex, "is for a `*` width or precision, which SStr_Format doesn't take", "Write the width as digits");
                mark(what, "has a * width");
                skip();
                continue;
            }

            switch (conversion)
            {
            case u's':
            {
                if (isShort)
                {
                    if (!take({{SFormatArg::NarrowString, SFormatArg::Null}, 2, "%hs"})) break;
                    const char* str = va_arg(args, const char*);
                    if (!str) str = "(null)";
                    const u8* bytes = (const u8*)str;
                    const u32 byteCount = (u32)strlen(str);
                    for (u32 i = 0; i < byteCount;)
                    {
                        SChar units[2];
                        const u32 unitCount = SChar_EncodeUtf16(DecodeUtf8(bytes, byteCount, &i), units);
                        for (u32 u = 0; u < unitCount; u++) PushChar(buffer, capacity, length, units[u]);
                    }
                    break;
                }
                if (!take({{SFormatArg::WideString, SFormatArg::Null}, 2, "%s"})) break;
                const SChar* str = va_arg(args, const SChar*);
                if (!str) str = S("(null)");
                for (const SChar* s = str; *s; s++) PushChar(buffer, capacity, length, *s);
                break;
            }
            case u'c':
            {
                if (!take({{SFormatArg::Int32}, 1, "%c"})) break;
                SChar c = (SChar)va_arg(args, int);
                PushChar(buffer, capacity, length, c);
                break;
            }
            default:
            {
                char narrow[128];
                int written = 0;

                bool isFloat = (conversion == u'f' || conversion == u'F' || conversion == u'e' || conversion == u'E' || conversion == u'g'
                                || conversion == u'G' || conversion == u'a' || conversion == u'A');
                bool isInteger = (conversion == u'd' || conversion == u'i' || conversion == u'u' || conversion == u'x' || conversion == u'X'
                                  || conversion == u'o');

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wformat-nonliteral"
#endif
                if (isFloat)
                {
                    if (!take({{SFormatArg::Double}, 1, what})) break;
                    written = snprintf(narrow, sizeof(narrow), spec, va_arg(args, double));
                }
                else if (conversion == u'p')
                {
                    if (!take({{SFormatArg::Pointer, SFormatArg::WideString, SFormatArg::NarrowString, SFormatArg::Null}, 4, what})) break;
                    written = snprintf(narrow, sizeof(narrow), spec, va_arg(args, void*));
                }
                else if (isInteger && isWide)
                {
                    if (!take({{SFormatArg::Int64}, 1, what})) break;
                    written = snprintf(narrow, sizeof(narrow), spec, va_arg(args, long long));
                }
                else if (isInteger)
                {
                    if (!take({{SFormatArg::Int32}, 1, what})) break;
                    written = snprintf(narrow, sizeof(narrow), spec, va_arg(args, int));
                }
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
                else if (types)
                {
                    if constexpr (c_failOnMismatch) FailFormat(format, argIndex, "has a conversion SStr_Format doesn't know", nullptr);
                    mark(what, "is unknown");
                    skip();
                    break;
                }
                else break;

                if (written > 0) PushAscii(buffer, capacity, length, narrow);
                break;
            }
            }
        }

        if constexpr (c_failOnMismatch)
            if (types && argIndex < typeCount) FailFormat(format, argIndex, "is one too many: the format has fewer conversions than arguments", nullptr);

        u32 terminator = length < capacity - 1 ? length : capacity - 1;
        buffer[terminator] = 0;
        return terminator;
    }
}

u32 SStr_FormatV(SChar* buffer, u32 capacity, const SChar* format, va_list args) { return Format(buffer, capacity, format, nullptr, 0, args); }

u32 SStrInternal::FormatCheckedV(SChar* buffer, u32 capacity, const SChar* format, const SFormatArg* args, u32 count, va_list list)
{
    return Format(buffer, capacity, format, args, count, list);
}

u32 SStrInternal::FormatChecked(SChar* buffer, u32 capacity, const SChar* format, const SFormatArg* args, u32 count, ...)
{
    va_list list;
    va_start(list, count);
    u32 result = Format(buffer, capacity, format, args, count, list);
    va_end(list);
    return result;
}

namespace
{
    constexpr u32 c_replacementCharacter = 0xFFFD;

    u32 DecodeUtf8(const u8* bytes, u32 length, u32* index)
    {
        u32 start = *index;
        u8 lead = bytes[start];

        if (lead < 0x80)
        {
            *index = start + 1;
            return lead;
        }

        u32 continuations;
        u32 codePoint;
        u32 smallestLegal;

        if (lead >= 0xC2 && lead <= 0xDF)
        {
            continuations = 1;
            codePoint = lead & 0x1Fu;
            smallestLegal = 0x80;
        }
        else if (lead >= 0xE0 && lead <= 0xEF)
        {
            continuations = 2;
            codePoint = lead & 0x0Fu;
            smallestLegal = 0x800;
        }
        else if (lead >= 0xF0 && lead <= 0xF4)
        {
            continuations = 3;
            codePoint = lead & 0x07u;
            smallestLegal = 0x10000;
        }
        else
        {
            *index = start + 1;
            return c_replacementCharacter;
        }

        u32 consumed = 1;
        for (; consumed <= continuations; consumed++)
        {
            if (start + consumed >= length) break;

            u8 byte = bytes[start + consumed];
            if ((byte & 0xC0) != 0x80) break;

            codePoint = (codePoint << 6) | (byte & 0x3Fu);
        }

        *index = start + consumed;

        if (consumed != continuations + 1) return c_replacementCharacter;

        bool isSurrogate = codePoint >= 0xD800 && codePoint <= 0xDFFF;
        if (codePoint < smallestLegal || codePoint > 0x10FFFF || isSurrogate) return c_replacementCharacter;

        return codePoint;
    }

    u32 Utf8Length(u32 codePoint)
    {
        if (codePoint < 0x80) return 1;
        if (codePoint < 0x800) return 2;
        if (codePoint < 0x10000) return 3;
        return 4;
    }

    void EncodeUtf8(u32 codePoint, char* out)
    {
        if (codePoint < 0x80)
        {
            out[0] = (char)codePoint;
        }
        else if (codePoint < 0x800)
        {
            out[0] = (char)(0xC0 | (codePoint >> 6));
            out[1] = (char)(0x80 | (codePoint & 0x3F));
        }
        else if (codePoint < 0x10000)
        {
            out[0] = (char)(0xE0 | (codePoint >> 12));
            out[1] = (char)(0x80 | ((codePoint >> 6) & 0x3F));
            out[2] = (char)(0x80 | (codePoint & 0x3F));
        }
        else
        {
            out[0] = (char)(0xF0 | (codePoint >> 18));
            out[1] = (char)(0x80 | ((codePoint >> 12) & 0x3F));
            out[2] = (char)(0x80 | ((codePoint >> 6) & 0x3F));
            out[3] = (char)(0x80 | (codePoint & 0x3F));
        }
    }
}

u32 SStr_FromUtf8(const char* utf8, u32 utf8Length, SChar* out, u32 outCapacity)
{
    if (!utf8 || utf8Length == 0) return 0;

    const u8* bytes = (const u8*)utf8;
    u32 written = 0;

    for (u32 i = 0; i < utf8Length;)
    {
        u32 codePoint = DecodeUtf8(bytes, utf8Length, &i);

        SChar units[2];
        u32 unitCount = SChar_EncodeUtf16(codePoint, units);

        if (out)
        {
            if (written + unitCount > outCapacity) return 0;
            for (u32 unit = 0; unit < unitCount; unit++) out[written + unit] = units[unit];
        }
        written += unitCount;
    }

    return written;
}

u32 SStr_ToUtf8(const SChar* utf16, u32 utf16Length, char* out, u32 outCapacity)
{
    if (!utf16 || utf16Length == 0) return 0;

    u32 written = 0;

    for (u32 i = 0; i < utf16Length;)
    {
        SChar unit = utf16[i];
        u32 codePoint;

        if (SChar_IsHighSurrogate(unit) && i + 1 < utf16Length && SChar_IsLowSurrogate(utf16[i + 1]))
        {
            codePoint = SChar_DecodeSurrogatePair(unit, utf16[i + 1]);
            i += 2;
        }
        else
        {
            bool isUnpairedSurrogate = SChar_IsHighSurrogate(unit) || SChar_IsLowSurrogate(unit);
            codePoint = isUnpairedSurrogate ? c_replacementCharacter : (u32)unit;
            i += 1;
        }

        u32 byteCount = Utf8Length(codePoint);
        if (out)
        {
            if (written + byteCount > outCapacity) return 0;
            EncodeUtf8(codePoint, out + written);
        }
        written += byteCount;
    }

    return written;
}
