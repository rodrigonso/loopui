#pragma once

// Shared macOS backend helpers. Portable code must not include this header: CoreFoundation
// types are intentionally confined to native backend translation units.

#if !defined(__APPLE__)
#error "loopui/macos.h is for macOS backends only"
#endif

#include <CoreFoundation/CoreFoundation.h>

#include "loopui/core/types/schar.h"

static_assert(sizeof(SChar) == sizeof(UniChar), "macOS backend requires UTF-16 SChar");

namespace MacOS
{
    inline CFStringRef CreateString(const SChar* text)
    {
        if (!text) return nullptr;

        u32 length = SStr_Length(text);
        return ::CFStringCreateWithCharacters(kCFAllocatorDefault, reinterpret_cast<const UniChar*>(text), (CFIndex)length);
    }

    inline bool CopyString(CFStringRef text, SChar* outText, u32 capacity)
    {
        if (!text || !outText || capacity == 0) return false;

        CFIndex length = ::CFStringGetLength(text);
        if (length < 0 || (u64)length >= capacity)
        {
            outText[0] = 0;
            return false;
        }

        if (length > 0)
        {
            ::CFStringGetCharacters(text, CFRangeMake(0, length), reinterpret_cast<UniChar*>(outText));
        }
        outText[length] = 0;
        return true;
    }
}
