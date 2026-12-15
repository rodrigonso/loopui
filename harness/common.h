#pragma once
#include "loopui/automation/common_internal.h"

namespace Harness
{
    using Automation::Contains;
    using Automation::Field;
    using Automation::Is;
    using Automation::String;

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
}
