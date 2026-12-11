#pragma once
#include "loopui/core/types/basictypes.h"
#include <stdarg.h>
#include <type_traits>

u32 SStr_Length(const SChar* str);

i32 SStr_Compare(const SChar* a, const SChar* b);

i32 SStr_CompareIgnoreCaseAscii(const SChar* a, const SChar* b);

u32 SStr_Copy(SChar* dest, u32 capacity, const SChar* src);
u32 SStr_CopyCounted(SChar* dest, u32 capacity, const SChar* src, u32 srcLength);
u32 SStr_Append(SChar* dest, u32 capacity, const SChar* src);

void SStr_ToLowerAscii(SChar* str);

// %s takes a const SChar*, %hs a UTF-8 const char*, %lld/%llu/%zu a 64-bit value. A mismatch fails in
// Debug and is marked in the text in Release. SStr_FormatV takes a va_list and checks nothing.
u32 SStr_FormatV(SChar* buffer, u32 capacity, const SChar* format, va_list args);

enum class SFormatArg : u8
{
    Int32,
    Int64,
    Double,
    WideString,
    NarrowString,
    Pointer,
    Null,
    Other,
};

namespace SStrInternal
{
    template <typename T> constexpr SFormatArg FormatArgOf()
    {
        if constexpr (std::is_null_pointer_v<T>) return SFormatArg::Null;
        else if constexpr (std::is_pointer_v<T>)
        {
            using Pointee = std::remove_cv_t<std::remove_pointer_t<T>>;
            if constexpr (std::is_same_v<Pointee, SChar>) return SFormatArg::WideString;
            else if constexpr (std::is_same_v<Pointee, char> || std::is_same_v<Pointee, char8_t>) return SFormatArg::NarrowString;
            else return SFormatArg::Pointer;
        }
        else if constexpr (std::is_integral_v<T> || std::is_enum_v<T>) return sizeof(T) <= 4 ? SFormatArg::Int32 : SFormatArg::Int64;
        else if constexpr (std::is_same_v<T, float> || std::is_same_v<T, double>) return SFormatArg::Double;
        else return SFormatArg::Other;
    }

    u32 FormatChecked(SChar* buffer, u32 capacity, const SChar* format, const SFormatArg* args, u32 count, ...);
    u32 FormatCheckedV(SChar* buffer, u32 capacity, const SChar* format, const SFormatArg* args, u32 count, va_list list);
}

template <typename... Args> inline u32 SStr_Format(SChar* buffer, u32 capacity, const SChar* format, Args... args)
{
    static_assert(((SStrInternal::FormatArgOf<Args>() != SFormatArg::Other) && ...),
        "SStr_Format takes numbers, pointers and strings. For an SString, pass SString_Cstr(s).");
    static constexpr SFormatArg c_args[sizeof...(Args) + 1] = {SStrInternal::FormatArgOf<Args>()..., SFormatArg::Other};
    return SStrInternal::FormatChecked(buffer, capacity, format, c_args, (u32)sizeof...(Args), args...);
}

template <u32 N> inline u32 SStr_Copy(SChar (&dest)[N], const SChar* src) { return SStr_Copy(dest, N, src); }

template <u32 N> inline u32 SStr_Append(SChar (&dest)[N], const SChar* src) { return SStr_Append(dest, N, src); }

template <u32 N, typename... Args> inline u32 SStr_Format(SChar (&buffer)[N], const SChar* format, Args... args)
{
    return SStr_Format(buffer, N, format, args...);
}

inline bool SChar_IsHighSurrogate(SChar c) { return c >= 0xD800 && c <= 0xDBFF; }
inline bool SChar_IsLowSurrogate(SChar c) { return c >= 0xDC00 && c <= 0xDFFF; }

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

inline u32 SChar_DecodeSurrogatePair(SChar high, SChar low) { return 0x10000 + (((u32)high - 0xD800) << 10) + ((u32)low - 0xDC00); }

u32 SStr_FromUtf8(const char* utf8, u32 utf8Length, SChar* out, u32 outCapacity);
u32 SStr_ToUtf8(const SChar* utf16, u32 utf16Length, char* out, u32 outCapacity);

inline bool SChar_IsSpaceAscii(SChar c) { return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == u'\v' || c == u'\f'; }

inline SChar SChar_ToUpperAscii(SChar c) { return (c >= u'a' && c <= u'z') ? (SChar)(c - (u'a' - u'A')) : c; }

inline SChar SChar_ToLowerAscii(SChar c) { return (c >= u'A' && c <= u'Z') ? (SChar)(c + (u'a' - u'A')) : c; }

inline void SStr_CopyRaw(SChar* dest, const SChar* src, u32 count)
{
    for (u32 i = 0; i < count; i++) dest[i] = src[i];
}

inline bool SStr_EqualsCounted(const SChar* a, u32 aLength, const SChar* b, u32 bLength, bool caseSensitive = true)
{
    if (aLength != bLength) return false;
    if (aLength == 0) return true;
    if (!a || !b) return false;
    for (u32 i = 0; i < aLength; ++i)
    {
        SChar ca = a[i];
        SChar cb = b[i];
        if (!caseSensitive)
        {
            ca = SChar_ToLowerAscii(ca);
            cb = SChar_ToLowerAscii(cb);
        }
        if (ca != cb) return false;
    }
    return true;
}

inline bool SStr_EqualsCountedIgnoreCaseAscii(const SChar* a, u32 aLength, const SChar* b, u32 bLength)
{
    return SStr_EqualsCounted(a, aLength, b, bLength, false);
}

inline bool SStr_ContainsCountedIgnoreCaseAscii(const SChar* haystack, u32 haystackLength, const SChar* needle, u32 needleLength)
{
    if (needleLength == 0) return true;
    if (!haystack || !needle || needleLength > haystackLength) return false;
    for (u32 i = 0; i <= haystackLength - needleLength; ++i)
    {
        if (SStr_EqualsCountedIgnoreCaseAscii(haystack + i, needleLength, needle, needleLength)) return true;
    }
    return false;
}
