#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Input
{
    // What a drag from another app carries. A drag usually offers several kinds at once: a browser's
    // image offers its URL, an HTML <img>, often the image itself and a virtual file of it.
    namespace DropKind
    {
        enum : u32
        {
            // Paths of files on disk, as from a file manager.
            Files = 1 << 0,
            // Named bytes with no path, as a browser offers an image or a mail app an attachment.
            VirtualFiles = 1 << 1,
            Urls = 1 << 2,
            Text = 1 << 3,
            Html = 1 << 4,
            Image = 1 << 5,
        };
    }

    // What a drag offers while it is over the window: its kinds and counts, without the data, which
    // is read only when it is dropped.
    struct DropSummary
    {
        u32 Kinds = 0;
        u32 FileCount = 0;
        u32 VirtualFileCount = 0;

        bool Has(u32 kind) const { return (Kinds & kind) != 0; }
    };

    struct DropVirtualFile
    {
        const SChar* Name = nullptr;
        const u8* Bytes = nullptr;
        u64 Size = 0;
    };

    // An image offered as pixels, encoded as PNG whatever form the other app gave it in.
    struct DropImage
    {
        const u8* Png = nullptr;
        u32 PngSize = 0;
        u32 Width = 0;
        u32 Height = 0;
    };

    // What a drop delivered. Kinds says which members hold something; strings end with a zero.
    struct DropPayload
    {
        u32 Kinds = 0;
        const SChar* const* Files = nullptr;
        u32 FileCount = 0;
        const DropVirtualFile* VirtualFiles = nullptr;
        u32 VirtualFileCount = 0;
        const SChar* const* Urls = nullptr;
        u32 UrlCount = 0;
        const SChar* Text = nullptr;
        // The fragment that was dragged, and the page it came from when the other app says.
        const SChar* Html = nullptr;
        const SChar* HtmlSourceUrl = nullptr;
        DropImage Image = {};
        // Something was left out to keep to the caps below.
        bool Truncated = false;

        bool Has(u32 kind) const { return (Kinds & kind) != 0; }
    };

    // What one drop keeps. Past a cap the rest is left out and Truncated set, so a drag of a whole
    // disk or a huge file can't take the app's memory.
    inline constexpr u32 MaxDropFiles = 4096;
    inline constexpr u32 MaxDropUrls = 64;
    inline constexpr u32 MaxDropVirtualFiles = 64;
    // Every byte a drop copies counts: paths, URLs, text, HTML, virtual files and the image.
    inline constexpr u64 MaxDropBytes = 256ull << 20;

    // The src of the first <img> in HTML, with its character references decoded, or null. A browser
    // offers a dragged image's HTML even when it offers no file of it.
    const SChar* FindHtmlImageSource(SArena* arena, const SChar* html);
}
