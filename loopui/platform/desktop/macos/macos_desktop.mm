#include "loopui/pch_platform.h"
#include "loopui/macos.h"
#include "loopui/platform/windowing/macos/macos_windowing_internal.h"
#include "loopui/platform/desktop/desktop_internal.h"
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

namespace Desktop::Internal
{
    using MacOS::String;

    static void Selected(Request* r, NSArray<NSURL*>* urls)
    {
        if (!urls.count || urls.count > MaxPaths) return Complete(r, Status::Failed);
        const u32 count = (u32)urls.count;
        auto** paths = SArena_PushArray<const SChar*>(r->Arena, count);
        for (u32 i = 0; i < count; ++i)
        {
            NSString* path = urls[i].path;
            auto* copy = AllocatePath(r->Arena, path.length);
            if (!urls[i].isFileURL || !copy) return Complete(r, Status::Failed);
            [path getCharacters:(unichar*)copy range:NSMakeRange(0, path.length)];
            paths[i] = copy;
        }
        r->Output.Paths = paths;
        r->Output.PathCount = count;
        Complete(r, Status::Accepted);
    }

    static void Files(Request* r, NSWindow* owner)
    {
        const Options& o = r->Input;
        NSOpenPanel* open = o.Op == Operation::SaveFile ? nil : [NSOpenPanel openPanel];
        NSSavePanel* panel = open ? (NSSavePanel*)open : [NSSavePanel savePanel];
        if (open)
        {
            open.canChooseDirectories = o.Op == Operation::PickFolder;
            open.canChooseFiles = !open.canChooseDirectories;
            open.allowsMultipleSelection = o.Multiple;
        }
        if (o.Title) panel.message = String(o.Title);
        if (o.Directory) panel.directoryURL = [NSURL fileURLWithPath:String(o.Directory) isDirectory:YES];
        if (o.Name) panel.nameFieldStringValue = String(o.Name);
        NSMutableArray<UTType*>* types = [NSMutableArray array];
        if (o.Extension)
        {
            UTType* type = [UTType typeWithFilenameExtension:String(o.Extension)];
            if (type) [types addObject:type];
        }
        for (u32 i = 0; i < o.FilterCount; ++i)
        {
            const FileFilter& filter = o.Filters[i];
            for (u32 j = 0; j < filter.ExtensionCount; ++j)
            {
                UTType* type = [UTType typeWithFilenameExtension:String(filter.Extensions[j])];
                if (type && ![types containsObject:type]) [types addObject:type];
            }
        }
        if (types.count) panel.allowedContentTypes = types;
        panel.allowsOtherFileTypes = o.AllowOtherTypes;
        r->Dialog = (__bridge void*)panel;
        Windowing::Internal::SheetBegan();
        [panel beginSheetModalForWindow:owner completionHandler:^(NSModalResponse response) {
            r->Dialog = nullptr;
            if (response != NSModalResponseOK) Complete(r, Status::Cancelled);
            else if (open) Selected(r, open.URLs);
            else if (panel.URL) Selected(r, @[ panel.URL ]);
            else Complete(r, Status::Failed);
            Windowing::Internal::SheetEnded();
        }];
    }

    static void Message(Request* r, NSWindow* owner)
    {
        const auto& m = r->Input.Message;
        NSAlert* alert = [[NSAlert alloc] init];
        alert.messageText = String(m.Title ? m.Title : m.Message);
        NSString* info = m.Title ? String(m.Message) : @"";
        if (m.Detail) info = info.length ? [info stringByAppendingFormat:@"\n%@", String(m.Detail)] : String(m.Detail);
        alert.informativeText = info;
        alert.alertStyle = m.Kind == MessageKind::Error ? NSAlertStyleCritical :
            m.Kind == MessageKind::Warning ? NSAlertStyleWarning : NSAlertStyleInformational;
        for (u32 i = 0; i < m.ButtonCount; ++i)
        {
            NSButton* button = [alert addButtonWithTitle:String(m.Buttons[i].Label)];
            button.hasDestructiveAction = m.Buttons[i].Role == ButtonRole::Destructive;
            button.keyEquivalent = i == m.DefaultButton ? @"\r" : m.Buttons[i].Role == ButtonRole::Cancel ? @"\033" : @"";
        }
        r->Dialog = (__bridge void*)alert.window;
        Windowing::Internal::SheetBegan();
        [alert beginSheetModalForWindow:owner completionHandler:^(NSModalResponse response) {
            r->Dialog = nullptr;
            if (response < NSAlertFirstButtonReturn) Complete(r, Status::Cancelled);
            else
            {
                r->Output.ButtonIndex = (u32)(response - NSAlertFirstButtonReturn);
                Complete(r, Status::Accepted);
            }
            Windowing::Internal::SheetEnded();
        }];
    }

    void Present(Request* r)
    {
        NSWindow* owner = (__bridge NSWindow*)r->Owner.Value;
        const auto& o = r->Input;
        switch (o.Op)
        {
        case Operation::Message: return Message(r, owner);
        case Operation::OpenUrl:
        case Operation::OpenPath:
        case Operation::RevealPath:
        {
            NSString* target = String(o.Target);
            NSURL* url = o.Op == Operation::OpenUrl ? [NSURL URLWithString:target] : [NSURL fileURLWithPath:target];
            if (!url) return Complete(r, Status::Failed);
            if (o.Op == Operation::RevealPath)
            {
                if (![url checkResourceIsReachableAndReturnError:nullptr]) return Complete(r, Status::Failed);
                [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[ url ]];
                return Complete(r, Status::Accepted);
            }
            return Complete(r, [NSWorkspace.sharedWorkspace openURL:url] ? Status::Accepted : Status::Failed);
        }
        default: return Files(r, owner);
        }
    }

    void Dismiss(Request* r)
    {
        NSWindow* sheet = (__bridge NSWindow*)r->Dialog;
        if (r->Input.Op == Operation::Message) [sheet.sheetParent endSheet:sheet returnCode:NSModalResponseCancel];
        else [(NSSavePanel*)sheet cancel:nil];
    }
}
