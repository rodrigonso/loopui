#pragma once

#include "loopui/core/compiler.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/types/schar.h"
#include <charconv> // std::to_chars
#include <cmath>
#include <locale.h>
#include <stdlib.h>
#include <string.h> // memcpy
#if S_PLATFORM_MACOS
#include <xlocale.h>
#endif

namespace Json
{

    enum class Type : u8
    {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object
    };

    struct Member;

    struct Value
    {
        Json::Type Type;

        union
        {
            bool BoolValue;
            f64 NumberValue;
            struct
            {
                const SChar* Chars;
                u32 Length;
            } StringValue;
            struct
            {
                Value* Items;
                u32 Count;
                u32 Capacity;
            } ArrayValue;
            struct
            {
                Member* Members;
                u32 Count;
                u32 Capacity;
            } ObjectValue;
        };
    };

    struct Member
    {
        const SChar* Key;
        u32 KeyLength;
        Json::Value Value;
    };

    // Whether the double stored at `value` is neither NaN nor infinite, read from its bits in
    // memory. This header is compiled into apps, and an app built with finite-math-only (as
    // -ffast-math alone gives) may assume no double is NaN or infinite: that folds std::isfinite
    // to true, and even a test of the bits of an f64 passed by value. LoopUI's own builds keep NaN
    // and infinity, but a pointer to stored bits holds up either way.
    inline bool IsFinite(const f64* value)
    {
        u64 bits;
        memcpy(&bits, value, sizeof(bits));
        return (bits & 0x7FF0000000000000ull) != 0x7FF0000000000000ull;
    }

    // ── Type queries ──────────────────────────────────────────────────────

    inline bool IsNull(const Value* v) { return v->Type == Type::Null; }
    inline bool IsObject(const Value* v) { return v->Type == Type::Object; }
    inline bool IsArray(const Value* v) { return v->Type == Type::Array; }
    inline bool IsString(const Value* v) { return v->Type == Type::String; }
    inline bool IsNumber(const Value* v) { return v->Type == Type::Number; }
    inline bool IsBool(const Value* v) { return v->Type == Type::Bool; }

    // ── Typed accessors ───────────────────────────────────────────────────

    inline bool AsBool(const Value* v, bool fallback = false)
    {
        if (v->Type == Type::Bool) return v->BoolValue;
        return fallback;
    }

    // A number that fits in a u32, with any fraction dropped. A negative, too large or NaN
    // number gives the fallback, as a value of another type does.
    inline u32 AsUInt(const Value* v, u32 fallback = 0)
    {
        if (v->Type == Type::Number && IsFinite(&v->NumberValue) && v->NumberValue >= 0.0 && v->NumberValue < 4294967296.0)
            return (u32)v->NumberValue;
        return fallback;
    }

    inline const SChar* AsString(const Value* v, const SChar* fallback = S(""))
    {
        if (v->Type == Type::String) return v->StringValue.Chars;
        return fallback;
    }

    // ── Object member lookup ──────────────────────────────────────────────

    inline const Value* Get(const Value* v, const SChar* key)
    {
        if (v->Type != Type::Object || !key) return nullptr;
        for (u32 i = 0; i < v->ObjectValue.Count; i++)
        {
            if (SStr_Compare(v->ObjectValue.Members[i].Key, key) == 0)
            {
                return &v->ObjectValue.Members[i].Value;
            }
        }
        return nullptr;
    }

    // Deep equality. Objects are equal when they have the same keys with equal values, in any order.
    inline bool Equal(const Value* a, const Value* b)
    {
        if (!a || !b || a->Type != b->Type) return false;
        switch (a->Type)
        {
        case Type::Null: return true;
        case Type::Bool: return a->BoolValue == b->BoolValue;
        case Type::Number: return a->NumberValue == b->NumberValue;
        case Type::String:
            return a->StringValue.Length == b->StringValue.Length
                && memcmp(a->StringValue.Chars, b->StringValue.Chars, a->StringValue.Length * sizeof(SChar)) == 0;
        case Type::Array:
            if (a->ArrayValue.Count != b->ArrayValue.Count) return false;
            for (u32 i = 0; i < a->ArrayValue.Count; i++)
            {
                if (!Equal(&a->ArrayValue.Items[i], &b->ArrayValue.Items[i])) return false;
            }
            return true;
        case Type::Object:
            if (a->ObjectValue.Count != b->ObjectValue.Count) return false;
            for (u32 i = 0; i < a->ObjectValue.Count; i++)
            {
                if (!Equal(&a->ObjectValue.Members[i].Value, Get(b, a->ObjectValue.Members[i].Key))) return false;
            }
            return true;
        }
        return false;
    }

    // ── Builder helpers ───────────────────────────────────────────────────

    inline Value MakeNull()
    {
        Value v = {};
        v.Type = Type::Null;
        return v;
    }

    inline Value MakeBool(bool value)
    {
        Value v = {};
        v.Type = Type::Bool;
        v.BoolValue = value;
        return v;
    }

    inline Value MakeNumber(f64 value)
    {
        Value v = {};
        v.Type = Type::Number;
        v.NumberValue = value;
        return v;
    }

    inline Value MakeString(SArena* arena, const SChar* str)
    {
        u32 len = (u32)SStr_Length(str);
        SChar* copy = (SChar*)SArena_Alloc(arena, (len + 1) * sizeof(SChar), alignof(SChar));
        memcpy(copy, str, (len + 1) * sizeof(SChar));

        Value v = {};
        v.Type = Type::String;
        v.StringValue.Chars = copy;
        v.StringValue.Length = len;
        return v;
    }

    inline Value MakeArray(SArena* arena, u32 capacity)
    {
        Value v = {};
        v.Type = Type::Array;
        v.ArrayValue.Items = capacity > 0 ? (Value*)SArena_Alloc(arena, capacity * sizeof(Value), alignof(Value)) : nullptr;
        v.ArrayValue.Count = 0;
        v.ArrayValue.Capacity = capacity;
        return v;
    }

    inline Value MakeObject(SArena* arena, u32 capacity)
    {
        Value v = {};
        v.Type = Type::Object;
        v.ObjectValue.Members = capacity > 0 ? (Member*)SArena_Alloc(arena, capacity * sizeof(Member), alignof(Member)) : nullptr;
        v.ObjectValue.Count = 0;
        v.ObjectValue.Capacity = capacity;
        return v;
    }

    // Grows the array's backing storage (arena bump allocation, so the old
    // buffer is simply abandoned) whenever Count would exceed Capacity.
    inline void ArrayPush(SArena* arena, Value* array, const Value& item)
    {
        if (!array || array->Type != Type::Array) return;

        if (array->ArrayValue.Count >= array->ArrayValue.Capacity)
        {
            u32 newCapacity = array->ArrayValue.Capacity > 0 ? array->ArrayValue.Capacity * 2 : 4;
            Value* newItems = (Value*)SArena_Alloc(arena, newCapacity * sizeof(Value), alignof(Value));
            if (array->ArrayValue.Count > 0)
            {
                memcpy(newItems, array->ArrayValue.Items, array->ArrayValue.Count * sizeof(Value));
            }
            array->ArrayValue.Items = newItems;
            array->ArrayValue.Capacity = newCapacity;
        }

        array->ArrayValue.Items[array->ArrayValue.Count] = item;
        array->ArrayValue.Count++;
    }

    // Grows the object's backing storage (arena bump allocation, so the old
    // buffer is simply abandoned) whenever Count would exceed Capacity.
    inline void ObjectSet(SArena* arena, Value* object, const SChar* key, const Value& value)
    {
        if (!object || object->Type != Type::Object) return;

        for (u32 i = 0; i < object->ObjectValue.Count; i++)
        {
            if (SStr_Compare(object->ObjectValue.Members[i].Key, key) == 0)
            {
                object->ObjectValue.Members[i].Value = value;
                return;
            }
        }

        if (object->ObjectValue.Count >= object->ObjectValue.Capacity)
        {
            u32 newCapacity = object->ObjectValue.Capacity > 0 ? object->ObjectValue.Capacity * 2 : 4;
            Member* newMembers = (Member*)SArena_Alloc(arena, newCapacity * sizeof(Member), alignof(Member));
            if (object->ObjectValue.Count > 0)
            {
                memcpy(newMembers, object->ObjectValue.Members, object->ObjectValue.Count * sizeof(Member));
            }
            object->ObjectValue.Members = newMembers;
            object->ObjectValue.Capacity = newCapacity;
        }

        u32 idx = object->ObjectValue.Count;
        u32 keyLen = (u32)SStr_Length(key);
        SChar* keyCopy = (SChar*)SArena_Alloc(arena, (keyLen + 1) * sizeof(SChar), alignof(SChar));
        memcpy(keyCopy, key, (keyLen + 1) * sizeof(SChar));

        object->ObjectValue.Members[idx].Key = keyCopy;
        object->ObjectValue.Members[idx].KeyLength = keyLen;
        object->ObjectValue.Members[idx].Value = value;
        object->ObjectValue.Count++;
    }

    // ── Internal parser / serializer ──────────────────────────────────────

    namespace Internal
    {
        struct Parser
        {
            SArena* Alloc;
            const SChar* Src;
            u32 Pos;
            u32 Len;
            u32 Depth;
            bool Error;
        };

        // Arrays and objects nested deeper than this fail to parse. Each level is a recursive
        // call, so without a limit a document of a few thousand ['s, from a file or a server,
        // would overflow the stack.
        inline constexpr u32 c_maxDepth = 256;

        // The C library's strtod, in the "C" locale whatever the process's locale is, so a
        // decimal point is always '.'. It rounds correctly, which adding up digits does not:
        // 0.3 must read as the double nearest 0.3, the one a C++ literal 0.3 is.
        inline f64 ParseDouble(const char* text)
        {
#if S_PLATFORM_WINDOWS
            static const _locale_t s_locale = _create_locale(LC_NUMERIC, "C");
            return _strtod_l(text, nullptr, s_locale);
#else
            static const locale_t s_locale = newlocale(LC_NUMERIC_MASK, "C", (locale_t)0);
            return strtod_l(text, nullptr, s_locale);
#endif
        }

        inline void SkipWhitespace(Parser& p)
        {
            while (p.Pos < p.Len)
            {
                SChar c = p.Src[p.Pos];
                if (c == u' ' || c == u'\t' || c == u'\n' || c == u'\r')
                {
                    p.Pos++;
                }
                else
                {
                    break;
                }
            }
        }

        inline SChar Peek(Parser& p)
        {
            SkipWhitespace(p);
            if (p.Pos >= p.Len) return 0;
            return p.Src[p.Pos];
        }

        inline SChar Advance(Parser& p)
        {
            if (p.Pos >= p.Len)
            {
                p.Error = true;
                return 0;
            }
            return p.Src[p.Pos++];
        }

        inline bool MatchLiteral(Parser& p, const SChar* literal)
        {
            u32 len = (u32)SStr_Length(literal);
            if (p.Pos + len > p.Len) return false;
            for (u32 i = 0; i < len; i++)
            {
                if (p.Src[p.Pos + i] != literal[i]) return false;
            }
            p.Pos += len;
            return true;
        }

        inline Value ParseValue(Parser& p);

        inline Value ParseString(Parser& p)
        {
            p.Pos++;

            u32 startPos = p.Pos;
            u32 strLen = 0;
            while (p.Pos < p.Len && p.Src[p.Pos] != u'"')
            {
                if (p.Src[p.Pos] == u'\\')
                {
                    p.Pos++;
                    if (p.Pos >= p.Len)
                    {
                        p.Error = true;
                        return MakeNull();
                    }

                    if (p.Src[p.Pos] == u'u')
                    {
                        if (p.Pos + 4 >= p.Len)
                        {
                            p.Error = true;
                            return MakeNull();
                        }
                        p.Pos += 5;
                    }
                    else
                    {
                        p.Pos++;
                    }
                }
                else
                {
                    p.Pos++;
                }
                strLen++;
            }

            if (p.Pos >= p.Len)
            {
                p.Error = true;
                return MakeNull();
            }
            p.Pos++;

            SChar* buf = (SChar*)SArena_Alloc(p.Alloc, (strLen + 1) * sizeof(SChar), alignof(SChar));
            u32 srcPos = startPos;
            u32 dstPos = 0;
            while (dstPos < strLen)
            {
                if (p.Src[srcPos] == u'\\')
                {
                    srcPos++;
                    switch (p.Src[srcPos])
                    {
                    case u'"':
                        buf[dstPos] = u'"';
                        break;
                    case u'\\':
                        buf[dstPos] = u'\\';
                        break;
                    case u'/':
                        buf[dstPos] = u'/';
                        break;
                    case u'b':
                        buf[dstPos] = u'\b';
                        break;
                    case u'f':
                        buf[dstPos] = u'\f';
                        break;
                    case u'n':
                        buf[dstPos] = u'\n';
                        break;
                    case u'r':
                        buf[dstPos] = u'\r';
                        break;
                    case u't':
                        buf[dstPos] = u'\t';
                        break;
                    case u'u':
                    {
                        u32 codepoint = 0;
                        bool valid = true;
                        for (int i = 0; i < 4; i++)
                        {
                            srcPos++;
                            SChar hc = p.Src[srcPos];
                            u32 digit;
                            if (hc >= u'0' && hc <= u'9') digit = hc - u'0';
                            else if (hc >= u'a' && hc <= u'f') digit = 10 + (hc - u'a');
                            else if (hc >= u'A' && hc <= u'F') digit = 10 + (hc - u'A');
                            else
                            {
                                valid = false;
                                digit = 0;
                            }
                            codepoint = (codepoint << 4) | digit;
                        }

                        if (!valid)
                        {
                            p.Error = true;
                            return MakeNull();
                        }
                        buf[dstPos] = (SChar)codepoint;
                        break;
                    }
                    default:
                        p.Error = true;
                        return MakeNull();
                    }
                    srcPos++;
                }
                else
                {
                    buf[dstPos] = p.Src[srcPos];
                    srcPos++;
                }
                dstPos++;
            }
            buf[strLen] = u'\0';

            Value result = {};
            result.Type = Type::String;
            result.StringValue.Chars = buf;
            result.StringValue.Length = strLen;
            return result;
        }

        inline Value ParseNumber(Parser& p)
        {
            const u32 start = p.Pos;
            if (p.Src[p.Pos] == u'-') p.Pos++;
            if (p.Pos >= p.Len || p.Src[p.Pos] < u'0' || p.Src[p.Pos] > u'9')
            {
                p.Error = true;
                return MakeNull();
            }
            if (p.Src[p.Pos] == u'0' && p.Pos + 1 < p.Len && p.Src[p.Pos + 1] >= u'0' && p.Src[p.Pos + 1] <= u'9')
            {
                p.Error = true;
                return MakeNull();
            }

            while (p.Pos < p.Len && p.Src[p.Pos] >= u'0' && p.Src[p.Pos] <= u'9') p.Pos++;

            if (p.Pos < p.Len && p.Src[p.Pos] == u'.')
            {
                p.Pos++;
                if (p.Pos >= p.Len || p.Src[p.Pos] < u'0' || p.Src[p.Pos] > u'9')
                {
                    p.Error = true;
                    return MakeNull();
                }
                while (p.Pos < p.Len && p.Src[p.Pos] >= u'0' && p.Src[p.Pos] <= u'9') p.Pos++;
            }

            if (p.Pos < p.Len && (p.Src[p.Pos] == u'e' || p.Src[p.Pos] == u'E'))
            {
                p.Pos++;
                if (p.Pos < p.Len && (p.Src[p.Pos] == u'+' || p.Src[p.Pos] == u'-')) p.Pos++;
                if (p.Pos >= p.Len || p.Src[p.Pos] < u'0' || p.Src[p.Pos] > u'9')
                {
                    p.Error = true;
                    return MakeNull();
                }
                while (p.Pos < p.Len && p.Src[p.Pos] >= u'0' && p.Src[p.Pos] <= u'9') p.Pos++;
            }

            // The text is checked to be a JSON number, all ASCII, so strtod reads exactly it.
            const u32 length = p.Pos - start;
            char small[64];
            char* text = length < sizeof(small) ? small : (char*)SArena_Alloc(p.Alloc, length + 1, 1);
            for (u32 i = 0; i < length; i++) text[i] = (char)p.Src[start + i];
            text[length] = '\0';

            Value result = {};
            result.Type = Type::Number;
            result.NumberValue = ParseDouble(text);
            return result;
        }

        inline Value ParseArray(Parser& p)
        {
            p.Pos++;

            u32 capacity = 16;
            Value* items = (Value*)SArena_Alloc(p.Alloc, capacity * sizeof(Value), alignof(Value));
            u32 count = 0;

            while (!p.Error)
            {
                SkipWhitespace(p);
                if (p.Pos >= p.Len)
                {
                    p.Error = true;
                    break;
                }

                if (p.Src[p.Pos] == u']')
                {
                    p.Pos++;
                    break;
                }

                if (count > 0)
                {
                    SkipWhitespace(p);
                    if (p.Pos >= p.Len || p.Src[p.Pos] != u',')
                    {
                        p.Error = true;
                        break;
                    }
                    p.Pos++;
                }

                if (count >= capacity)
                {
                    u32 newCap = capacity * 2;
                    Value* newItems = (Value*)SArena_Alloc(p.Alloc, newCap * sizeof(Value), alignof(Value));
                    memcpy(newItems, items, count * sizeof(Value));
                    items = newItems;
                    capacity = newCap;
                }

                items[count] = ParseValue(p);
                count++;
            }

            Value result = {};
            result.Type = Type::Array;
            result.ArrayValue.Items = items;
            result.ArrayValue.Count = count;
            result.ArrayValue.Capacity = capacity;
            return result;
        }

        inline Value ParseObject(Parser& p)
        {
            p.Pos++;

            u32 capacity = 16;
            Member* members = (Member*)SArena_Alloc(p.Alloc, capacity * sizeof(Member), alignof(Member));
            u32 count = 0;

            while (!p.Error)
            {
                SkipWhitespace(p);
                if (p.Pos >= p.Len)
                {
                    p.Error = true;
                    break;
                }
                if (p.Src[p.Pos] == u'}')
                {
                    p.Pos++;
                    break;
                }

                if (count > 0)
                {
                    SkipWhitespace(p);
                    if (p.Pos >= p.Len || p.Src[p.Pos] != u',')
                    {
                        p.Error = true;
                        break;
                    }
                    p.Pos++;
                }

                SkipWhitespace(p);
                if (p.Pos >= p.Len || p.Src[p.Pos] != u'"')
                {
                    p.Error = true;
                    break;
                }

                Value keyVal = ParseString(p);
                if (p.Error) break;

                SkipWhitespace(p);
                if (p.Pos >= p.Len || p.Src[p.Pos] != u':')
                {
                    p.Error = true;
                    break;
                }
                p.Pos++;

                Value val = ParseValue(p);
                if (p.Error) break;

                if (count >= capacity)
                {
                    u32 newCap = capacity * 2;
                    Member* newMembers = (Member*)SArena_Alloc(p.Alloc, newCap * sizeof(Member), alignof(Member));
                    memcpy(newMembers, members, count * sizeof(Member));
                    members = newMembers;
                    capacity = newCap;
                }

                members[count].Key = keyVal.StringValue.Chars;
                members[count].KeyLength = keyVal.StringValue.Length;
                members[count].Value = val;
                count++;
            }

            Value result = {};
            result.Type = Type::Object;
            result.ObjectValue.Members = members;
            result.ObjectValue.Count = count;
            result.ObjectValue.Capacity = capacity;
            return result;
        }

        inline Value ParseValue(Parser& p)
        {
            SkipWhitespace(p);
            if (p.Pos >= p.Len || p.Error) return MakeNull();

            SChar c = p.Src[p.Pos];

            if (c == u'"') return ParseString(p);
            if (c == u'{' || c == u'[')
            {
                if (p.Depth == c_maxDepth)
                {
                    p.Error = true;
                    return MakeNull();
                }
                p.Depth++;
                Value nested = c == u'{' ? ParseObject(p) : ParseArray(p);
                p.Depth--;
                return nested;
            }
            if (c == u'-' || (c >= u'0' && c <= u'9')) return ParseNumber(p);

            if (MatchLiteral(p, S("true"))) return MakeBool(true);
            if (MatchLiteral(p, S("false"))) return MakeBool(false);
            if (MatchLiteral(p, S("null"))) return MakeNull();

            p.Error = true;
            return MakeNull();
        }

        // ── Serializer ────────────────────────────────────────────────────

        struct Writer
        {
            SArena* Alloc;
            SChar* Buf;
            u32 Pos;
            u32 Cap;
        };

        inline void WriterGrow(Writer& w, u32 needed)
        {
            if (w.Pos + needed <= w.Cap) return;
            u32 newCap = (w.Cap * 2 > w.Pos + needed) ? w.Cap * 2 : w.Pos + needed + 1024;
            SChar* newBuf = (SChar*)SArena_Alloc(w.Alloc, newCap * sizeof(SChar), alignof(SChar));
            if (w.Buf) memcpy(newBuf, w.Buf, w.Pos * sizeof(SChar));
            w.Buf = newBuf;
            w.Cap = newCap;
        }

        inline void WriteChar(Writer& w, SChar c)
        {
            WriterGrow(w, 2);
            w.Buf[w.Pos++] = c;
        }

        inline void WriteStr(Writer& w, const SChar* s)
        {
            u32 len = (u32)SStr_Length(s);
            WriterGrow(w, len + 1);
            memcpy(w.Buf + w.Pos, s, len * sizeof(SChar));
            w.Pos += len;
        }

        inline void WriteIndent(Writer& w, u32 depth)
        {
            for (u32 i = 0; i < depth; i++)
            {
                WriteChar(w, u' ');
                WriteChar(w, u' ');
                WriteChar(w, u' ');
                WriteChar(w, u' ');
            }
        }

        inline void WriteEscapedString(Writer& w, const SChar* s, u32 length)
        {
            WriteChar(w, u'"');
            for (u32 i = 0; i < length; ++i)
            {
                SChar c = s[i];
                switch (c)
                {
                case u'"':
                    WriteStr(w, S("\\\""));
                    break;
                case u'\\':
                    WriteStr(w, S("\\\\"));
                    break;
                case u'\b':
                    WriteStr(w, S("\\b"));
                    break;
                case u'\f':
                    WriteStr(w, S("\\f"));
                    break;
                case u'\n':
                    WriteStr(w, S("\\n"));
                    break;
                case u'\r':
                    WriteStr(w, S("\\r"));
                    break;
                case u'\t':
                    WriteStr(w, S("\\t"));
                    break;
                default:
                    if (c < 0x20)
                    {
                        SChar buf[8];
                        SStr_Format(buf, S("\\u%04x"), (unsigned)c);
                        WriteStr(w, buf);
                    }
                    else
                    {
                        WriteChar(w, c);
                    }
                    break;
                }
            }
            WriteChar(w, u'"');
        }

        inline void SerializeValue(Writer& w, const Value& v, bool pretty, u32 depth)
        {
            switch (v.Type)
            {
            case Type::Null:
                WriteStr(w, S("null"));
                break;

            case Type::Bool:
                WriteStr(w, v.BoolValue ? S("true") : S("false"));
                break;

            case Type::Number:
            {
                // JSON has no NaN or infinity, and writing `nan` would make the file unreadable.
                if (!IsFinite(&v.NumberValue))
                {
                    WriteStr(w, S("null"));
                    break;
                }
                // A whole number that a double holds exactly is written with all its digits, so
                // 1731860000000 stays as it is rather than becoming 1.73186e+12.
                const f64 val = v.NumberValue;
                char text[32];
                char* end;
                if (std::fabs(val) < 9007199254740992.0 && val == std::trunc(val))
                    end = std::to_chars(text, text + sizeof(text), (long long)val).ptr;
                // Otherwise the fewest digits that read back as the same double: 0.57, not
                // 0.56999999999999995, and never fewer than that, which %.6g gave.
                else
                    end = std::to_chars(text, text + sizeof(text), val).ptr;
                SChar numBuf[32];
                const u32 length = (u32)(end - text);
                for (u32 i = 0; i < length; i++) numBuf[i] = (SChar)text[i];
                numBuf[length] = 0;
                WriteStr(w, numBuf);
                break;
            }

            case Type::String:
                WriteEscapedString(w, v.StringValue.Chars, v.StringValue.Length);
                break;

            case Type::Array:
            {
                WriteChar(w, u'[');
                for (u32 i = 0; i < v.ArrayValue.Count; i++)
                {
                    if (i > 0) WriteChar(w, u',');
                    if (pretty)
                    {
                        WriteChar(w, u'\n');
                        WriteIndent(w, depth + 1);
                    }
                    SerializeValue(w, v.ArrayValue.Items[i], pretty, depth + 1);
                }
                if (pretty && v.ArrayValue.Count > 0)
                {
                    WriteChar(w, u'\n');
                    WriteIndent(w, depth);
                }
                WriteChar(w, u']');
                break;
            }

            case Type::Object:
            {
                WriteChar(w, u'{');
                for (u32 i = 0; i < v.ObjectValue.Count; i++)
                {
                    if (i > 0) WriteChar(w, u',');
                    if (pretty)
                    {
                        WriteChar(w, u'\n');
                        WriteIndent(w, depth + 1);
                    }
                    WriteEscapedString(w, v.ObjectValue.Members[i].Key, v.ObjectValue.Members[i].KeyLength);
                    WriteChar(w, u':');
                    if (pretty) WriteChar(w, u' ');
                    SerializeValue(w, v.ObjectValue.Members[i].Value, pretty, depth + 1);
                }
                if (pretty && v.ObjectValue.Count > 0)
                {
                    WriteChar(w, u'\n');
                    WriteIndent(w, depth);
                }
                WriteChar(w, u'}');
                break;
            }
            }
        }

    } // namespace Internal

    // ── Public Parse / Serialize ──────────────────────────────────────────

    inline Value Parse(SArena* arena, const SChar* json, u32 length, bool* outSuccess = nullptr)
    {
        if (outSuccess) *outSuccess = false;
        if (!json || length == 0) return MakeNull();

        Internal::Parser p = {};
        p.Alloc = arena;
        p.Src = json;
        p.Pos = 0;
        p.Len = length;
        p.Error = false;

        Value result = Internal::ParseValue(p);
        if (p.Error) return MakeNull();

        Internal::SkipWhitespace(p);
        if (p.Pos != p.Len) return MakeNull();

        if (outSuccess) *outSuccess = true;
        return result;
    }

    inline const SChar* Serialize(SArena* arena, const Value& value, bool pretty = true)
    {
        Internal::Writer w = {};
        w.Alloc = arena;
        w.Cap = 1024;
        w.Buf = (SChar*)SArena_Alloc(arena, w.Cap * sizeof(SChar), alignof(SChar));

        Internal::SerializeValue(w, value, pretty, 0);
        if (pretty) Internal::WriteChar(w, u'\n');
        Internal::WriteChar(w, u'\0');
        return w.Buf;
    }

} // namespace Json
