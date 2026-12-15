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

    inline SChar FoldedPathChar(SChar c) { return c == u'\\' ? u'/' : SChar_ToLowerAscii(c); }

    // Whether path is in directory, ignoring case and slash direction; rest gets what follows it.
    inline bool Under(const SChar* path, const SChar* directory, const SChar** rest)
    {
        if (!path || !directory || !directory[0]) return false;
        u32 i = 0;
        for (; directory[i]; ++i)
            if (FoldedPathChar(path[i]) != FoldedPathChar(directory[i])) return false;
        const bool closed = i && FoldedPathChar(directory[i - 1]) == u'/';
        if (!closed && FoldedPathChar(path[i]) != u'/') return false;
        if (rest) *rest = path + i + (closed ? 0 : 1);
        return true;
    }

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
