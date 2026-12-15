#pragma once

#include "loopui/core/compiler.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/types/schar.h"
#include <string.h>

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

    // Reads the bits from memory: under finite-math-only, isfinite and a test of an f64 passed by
    // value can fold to true.
    inline bool IsFinite(const f64* value)
    {
        u64 bits;
        memcpy(&bits, value, sizeof(bits));
        return (bits & 0x7FF0000000000000ull) != 0x7FF0000000000000ull;
    }

    inline bool IsNull(const Value* v) { return v && v->Type == Type::Null; }
    inline bool IsObject(const Value* v) { return v && v->Type == Type::Object; }
    inline bool IsArray(const Value* v) { return v && v->Type == Type::Array; }
    inline bool IsString(const Value* v) { return v && v->Type == Type::String; }
    inline bool IsNumber(const Value* v) { return v && v->Type == Type::Number; }
    inline bool IsBool(const Value* v) { return v && v->Type == Type::Bool; }

    inline bool AsBool(const Value* v, bool fallback = false)
    {
        if (v && v->Type == Type::Bool) return v->BoolValue;
        return fallback;
    }

    inline f64 AsNumber(const Value* v, f64 fallback = 0.0)
    {
        if (v && v->Type == Type::Number) return v->NumberValue;
        return fallback;
    }

    inline u32 AsUInt(const Value* v, u32 fallback = 0)
    {
        if (v && v->Type == Type::Number && IsFinite(&v->NumberValue) && v->NumberValue >= 0.0 && v->NumberValue < 4294967296.0)
            return (u32)v->NumberValue;
        return fallback;
    }

    inline const SChar* AsString(const Value* v, const SChar* fallback = LOOPUI_S(""))
    {
        if (v && v->Type == Type::String) return v->StringValue.Chars;
        return fallback;
    }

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

    // The member's value, matching the key's every unit, so a key holding \u0000 isn't matched by its prefix.
    Member* FindMember(const Value* v, const SChar* key, u32 keyLength);
    const Value* Get(const Value* v, const SChar* key);
    bool Equal(const Value* a, const Value* b);

    Value MakeString(SArena* arena, const SChar* str);
    Value MakeArray(SArena* arena, u32 capacity);
    Value MakeObject(SArena* arena, u32 capacity);
    void ArrayPush(SArena* arena, Value* array, const Value& item);
    void ObjectSet(SArena* arena, Value* object, const SChar* key, const Value& value);

    Value Parse(SArena* arena, const SChar* json, u32 length, bool* outSuccess = nullptr);
    const SChar* Serialize(SArena* arena, const Value& value, bool pretty = true);

    // UTF-8 text, as files and connections carry it. ToUtf8 ends the text with a newline.
    bool FromUtf8(SArena* arena, const char* bytes, u32 length, Value* value);
    char* ToUtf8(SArena* arena, const Value& value, u32* length, bool pretty);
}
