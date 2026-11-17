#pragma once
#include "loopui/core/json.h"
#include "loopui/core/types/schar.h"

// Small helpers every part of the harness uses: the CLI, the automation engine and the app's entry point.
namespace Harness
{
    // Whether two strings are equal; false when either is null.
    inline bool Is(const SChar* a, const SChar* b) { return a && b && !SStr_Compare(a, b); }

    // An object's member, or null when value is null or not an object.
    inline const Json::Value* Field(const Json::Value* value, const SChar* name)
    {
        return value && Json::IsObject(value) ? Json::Get(value, name) : nullptr;
    }

    // Whether value is a string; false when it is null.
    inline bool String(const Json::Value* value) { return value && Json::IsString(value); }

    // Whether part occurs in text, ignoring the case of ASCII letters unless exact. An empty part does not.
    inline bool Contains(const SChar* text, const SChar* part, bool exact = false)
    {
        const u32 length = SStr_Length(text), size = SStr_Length(part);
        for (u32 i = 0; size && i + size <= length; ++i)
        {
            u32 j = 0;
            while (j < size && (exact ? text[i + j] == part[j] : SChar_ToLowerAscii(text[i + j]) == SChar_ToLowerAscii(part[j]))) ++j;
            if (j == size) return true;
        }
        return false;
    }
}
