#pragma once
#include "loopui/platform/text/text.h"
#include "loopui/core/types/schar.h"

namespace Typography::Internal
{
    inline void SortFamilies(FontFamily* items, u32 count)
    {
        for (u32 i = 1; i < count; i++)
        {
            FontFamily value = items[i];
            u32 j = i;
            while (j > 0 && SStr_CompareIgnoreCaseAscii(value.Name, items[j - 1].Name) < 0)
            {
                items[j] = items[j - 1];
                j--;
            }
            items[j] = value;
        }
    }

    void RefreshInstalledFamilies(void* appCollection = nullptr);
}
