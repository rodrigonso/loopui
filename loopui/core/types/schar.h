#pragma once
#include "loopui/core/types/basictypes.h"
#include <stdarg.h>

// LoopUI's character type: UTF-16, written with the S("...") literal macro.
//
// char16_t rather than wchar_t, which is 32-bit on clang/macOS — UTF-16 assumptions would
// break silently there instead of failing to compile. UTF-16 itself is deliberate: both text
// backends consume UTF-16 code units, and caret, selection and emoji-cluster logic is indexed
// in them. Data at the edges (JSON, HTTP, logs) is UTF-8, converted by Text.

using SChar = char16_t;

#define S(str) u##str

u32 SStr_Length(const SChar* str);

// strcmp-style ordering: <0, 0, >0.
i32 SStr_Compare(const SChar* a, const SChar* b);

// Case-insensitive for ASCII only; other code units compare verbatim.
i32 SStr_CompareIgnoreCaseAscii(const SChar* a, const SChar* b);

// The writing functions below truncate rather than overflow, always null-terminate when
// capacity > 0, and return the count written excluding the terminator.

u32 SStr_Copy(SChar* dest, u32 capacity, const SChar* src);
u32 SStr_CopyCounted(SChar* dest, u32 capacity, const SChar* src, u32 srcLength);
u32 SStr_Append(SChar* dest, u32 capacity, const SChar* src);

void SStr_ToLowerAscii(SChar* str);

// Supports %s %c %d %i %u %x %X %o %f %F %e %E %g %G %p %% with the usual flags, width,
// precision and l/ll/h/hh/z/j/t modifiers.
//
// No standard printf exists for char16_t, so this walks the format itself and hands numeric
// conversions to narrow snprintf before widening the result — which keeps %f, %g and precision
// correct without reimplementing them.
u32 SStr_Format(SChar* buffer, u32 capacity, const SChar* format, ...);
u32 SStr_FormatV(SChar* buffer, u32 capacity, const SChar* format, va_list args);

// Array overloads, so fixed buffers keep capacity safety without restating it.
template <u32 N> inline u32 SStr_Copy(SChar (&dest)[N], const SChar* src) { return SStr_Copy(dest, N, src); }

template <u32 N> inline u32 SStr_Append(SChar (&dest)[N], const SChar* src) { return SStr_Append(dest, N, src); }

template <u32 N, typename... Args> inline u32 SStr_Format(SChar (&buffer)[N], const SChar* format, Args... args)
{
    return SStr_Format(buffer, N, format, args...);
}

// A code point outside the BMP is stored as a high/low surrogate pair. Code that splits or
// truncates a run of code units must not cut between them, or it produces a lone surrogate —
// which is not a character and renders as .notdef.
inline bool SChar_IsHighSurrogate(SChar c) { return c >= 0xD800 && c <= 0xDBFF; }
inline bool SChar_IsLowSurrogate(SChar c) { return c >= 0xDC00 && c <= 0xDFFF; }

// Encodes one Unicode scalar value. `out` needs room for 2; returns the units written — 1 for
// the BMP, 2 above it.
inline u32 SChar_EncodeUtf16(u32 codePoint, SChar* out)
{
    if (codePoint < 0x10000)
    {
        out[0] = (SChar)codePoint;
        return 1;
    }

    u32 offset = codePoint - 0x10000;
    out[0] = (SChar)(0xD800 + (offset >> 10));
    out[1] = (SChar)(0xDC00 + (offset & 0x3FF));
    return 2;
}

// The inverse: the scalar value a surrogate pair stands for. Callers must have established
// that the units really are a high/low pair.
inline u32 SChar_DecodeSurrogatePair(SChar high, SChar low) { return 0x10000 + (((u32)high - 0xD800) << 10) + ((u32)low - 0xDC00); }

// UTF-8 conversion at the edges — JSON, HTTP and log payloads are UTF-8, everything inside
// LoopUI is UTF-16.
//
// Portable by nature: this is arithmetic over bytes, with no OS involved, so every platform
// treats malformed input the same.
//
// Return the units written, or the units required when `out` is null and `outCapacity` 0.
// Return 0 if the result would not fit, writing nothing. Neither writes a terminator.
//
// Ill-formed input never fails: each bad sequence becomes U+FFFD. That includes overlong
// encodings, truncated sequences, values above U+10FFFF, and surrogates — encoded surrogates
// on the way in, unpaired ones on the way out.
u32 SStr_FromUtf8(const char* utf8, u32 utf8Length, SChar* out, u32 outCapacity);
u32 SStr_ToUtf8(const SChar* utf16, u32 utf16Length, char* out, u32 outCapacity);

// ASCII-only by design: these back identifiers and labels, not locale-aware text.
inline bool SChar_IsSpaceAscii(SChar c) { return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == u'\v' || c == u'\f'; }

inline SChar SChar_ToUpperAscii(SChar c) { return (c >= u'a' && c <= u'z') ? (SChar)(c - (u'a' - u'A')) : c; }

inline SChar SChar_ToLowerAscii(SChar c) { return (c >= u'A' && c <= u'Z') ? (SChar)(c + (u'a' - u'A')) : c; }

inline void SStr_CopyRaw(SChar* dest, const SChar* src, u32 count)
{
    for (u32 i = 0; i < count; i++) dest[i] = src[i];
}
