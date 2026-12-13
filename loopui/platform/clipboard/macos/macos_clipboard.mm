#include "loopui/pch_platform.h"
#include "loopui/platform/clipboard/clipboard_internal.h"
#include "loopui/macos.h"
#import <AppKit/AppKit.h>

bool Clipboard::Internal::Write(void*, const SChar* text, u32 length)
{
    __block bool success = false;
    MacOS::OnMainThreadSync(^{
        NSString* value = [[NSString alloc] initWithCharacters:(const unichar*)text length:(NSUInteger)length];
        NSPasteboard* pasteboard = [NSPasteboard generalPasteboard];
        [pasteboard clearContents];
        success = [pasteboard setString:value forType:NSPasteboardTypeString];
    });
    return success;
}

SChar* Clipboard::Internal::Read(SArena* arena, u32* outLength)
{
    __block NSString* pasteboardText = nil;
    MacOS::OnMainThreadSync(^{
        pasteboardText = [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString];
        pasteboardText = [pasteboardText copy];
    });
    if (outLength) *outLength = (u32)pasteboardText.length;
    return MacOS::CopyString(arena, pasteboardText);
}
