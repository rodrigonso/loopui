#pragma once

#if !defined(__APPLE__)
#error "loopui/macos.h is for macOS backends only"
#endif

#include <CoreFoundation/CoreFoundation.h>
#if defined(__OBJC__)
#import <Foundation/Foundation.h>
#include "loopui/core/types/arena.h"
#endif

#include "loopui/core/types/schar.h"

static_assert(sizeof(SChar) == sizeof(UniChar), "macOS backend requires UTF-16 SChar");

namespace MacOS
{
#if defined(__OBJC__)
    inline NSString* String(const SChar* text)
    {
        return text ? [NSString stringWithCharacters:(const unichar*)text length:SStr_Length(text)] : nil;
    }

    inline SChar* CopyString(SArena* arena, NSString* text)
    {
        if (!text.length) return nullptr;
        auto* result = SArena_PushArrayRaw<SChar>(arena, text.length + 1);
        [text getCharacters:(unichar*)result range:NSMakeRange(0, text.length)];
        result[text.length] = 0;
        return result;
    }

    inline void OnMainThreadSync(dispatch_block_t block)
    {
        if ([NSThread isMainThread]) block();
        else dispatch_sync(dispatch_get_main_queue(), block);
    }
#endif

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
