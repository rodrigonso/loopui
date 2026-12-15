#pragma once
#include "loopui/core/json.h"
#include "loopui/core/types/schar.h"

namespace Automation
{
    inline bool Is(const SChar* a, const SChar* b) { return a && b && !SStr_Compare(a, b); }

    inline const Json::Value* Field(const Json::Value* value, const SChar* name)
    {
        return value && Json::IsObject(value) ? Json::Get(value, name) : nullptr;
    }

    inline bool String(const Json::Value* value) { return value && Json::IsString(value); }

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
