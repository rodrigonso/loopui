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
#include <string.h>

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

    inline bool ToUtf8(const SChar* text, char* out, u32 capacity)
    {
        const u32 units = SStr_Length(text);
        const u32 bytes = SStr_ToUtf8(text, units, nullptr, 0);
        if (bytes >= capacity) return false;
        SStr_ToUtf8(text, units, out, bytes);
        out[bytes] = 0;
        return true;
    }

    inline bool FromUtf8(const char* text, SChar* out, u32 capacity)
    {
        const u32 length = (u32)strlen(text);
        const u32 units = SStr_FromUtf8(text, length, nullptr, 0);
        if (units >= capacity) return false;
        SStr_FromUtf8(text, length, out, units);
        out[units] = 0;
        return true;
    }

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
