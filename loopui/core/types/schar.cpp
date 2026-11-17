#include "loopui/pch.h"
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

// ── Formatting ───────────────────────────────────────────────────────────

namespace
{
    // Appends one code unit if it fits; always tracks the true length so callers can
    // detect truncation.
    inline void PushChar(SChar* buffer, u32 capacity, u32& length, SChar c)
    {
        if (length < capacity - 1) buffer[length] = c;
        length++;
    }

    inline void PushAscii(SChar* buffer, u32 capacity, u32& length, const char* ascii)
    {
        for (const char* p = ascii; *p; p++) PushChar(buffer, capacity, length, (SChar)(u8)*p);
    }
}

u32 SStr_FormatV(SChar* buffer, u32 capacity, const SChar* format, va_list args)
{
    if (!buffer || capacity == 0) return 0;
    if (!format)
    {
        buffer[0] = 0;
        return 0;
    }

    u32 length = 0;

    for (const SChar* p = format; *p;)
    {
        if (*p != u'%')
        {
            PushChar(buffer, capacity, length, *p++);
            continue;
        }

        p++; // consume '%'
        if (*p == u'%')
        {
            PushChar(buffer, capacity, length, u'%');
            p++;
            continue;
        }

        // Copy the conversion spec into an ASCII buffer so snprintf can execute it.
        // Everything in a spec (flags, width, precision, length modifiers) is ASCII.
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

        if (!*p) break; // malformed trailing spec
        SChar conversion = *p++;
        spec[specLen++] = (char)conversion;
        spec[specLen] = '\0';

        switch (conversion)
        {
        case u's':
        {
            // LoopUI strings are SChar; copy directly rather than via snprintf.
            const SChar* str = va_arg(args, const SChar*);
            if (!str) str = S("(null)");
            for (const SChar* s = str; *s; s++) PushChar(buffer, capacity, length, *s);
            break;
        }
        case u'c':
        {
            SChar c = (SChar)va_arg(args, int); // promoted through varargs
            PushChar(buffer, capacity, length, c);
            break;
        }
        default:
        {
            // Delegate every numeric/pointer conversion to the CRT, then widen. The
            // result is always ASCII, so widening is a byte-wise cast.
            char narrow[128];
            int written = 0;

            bool isFloat = (conversion == u'f' || conversion == u'F' || conversion == u'e' || conversion == u'E' || conversion == u'g'
                            || conversion == u'G' || conversion == u'a' || conversion == u'A');

            bool isWide = false;  // ll / l / z / j / t
            bool isShort = false; // h / hh
            for (u32 i = 0; i < specLen; i++)
            {
                if (spec[i] == 'l' || spec[i] == 'z' || spec[i] == 'j' || spec[i] == 't') isWide = true;
                if (spec[i] == 'h') isShort = true;
            }
            (void)isShort; // short values arrive promoted to int

            if (isFloat) written = snprintf(narrow, sizeof(narrow), spec, va_arg(args, double));
            else if (conversion == u'p') written = snprintf(narrow, sizeof(narrow), spec, va_arg(args, void*));
            else if (isWide) written = snprintf(narrow, sizeof(narrow), spec, va_arg(args, long long));
            else written = snprintf(narrow, sizeof(narrow), spec, va_arg(args, int));

            if (written > 0) PushAscii(buffer, capacity, length, narrow);
            break;
        }
        }
    }

    u32 terminator = length < capacity - 1 ? length : capacity - 1;
    buffer[terminator] = 0;
    return terminator;
}

u32 SStr_Format(SChar* buffer, u32 capacity, const SChar* format, ...)
{
    va_list args;
    va_start(args, format);
    u32 result = SStr_FormatV(buffer, capacity, format, args);
    va_end(args);
    return result;
}

// ── UTF-8 conversion ─────────────────────────────────────────────────────
namespace
{
    constexpr u32 c_replacementCharacter = 0xFFFD;

    // Decodes the scalar starting at bytes[*index] and advances *index past it.
    //
    // Ill-formed input yields U+FFFD and consumes the maximal valid subpart, so *index always
    // advances by at least one — a malformed byte can neither stall the loop nor read past
    // `length`.
    u32 DecodeUtf8(const u8* bytes, u32 length, u32* index)
    {
        u32 start = *index;
        u8 lead = bytes[start];

        if (lead < 0x80)
        {
            *index = start + 1;
            return lead;
        }

        u32 continuations; // trailing bytes this lead promises
        u32 codePoint;
        u32 smallestLegal; // anything below this is an overlong encoding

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
            // 0x80-0xC1 is a stray continuation or an overlong two-byte lead; 0xF5-0xFF can
            // only encode above U+10FFFF. Neither can begin a sequence.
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

        // Truncated, or interrupted by something that was not a continuation byte.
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
            // A lone surrogate is not a scalar value, so it has no UTF-8 form.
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
