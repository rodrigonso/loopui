#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Input
{
    namespace DropKind
    {
        inline constexpr u32 Files = 1u << 0;
        inline constexpr u32 VirtualFiles = 1u << 1;
        inline constexpr u32 Urls = 1u << 2;
        inline constexpr u32 Text = 1u << 3;
        inline constexpr u32 Html = 1u << 4;
        inline constexpr u32 Image = 1u << 5;
        inline constexpr u32 All = Files | VirtualFiles | Urls | Text | Html | Image;
    }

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

    struct DropImage
    {
        const u8* Png = nullptr;
        u32 PngSize = 0;
        u32 Width = 0;
        u32 Height = 0;
    };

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
        const SChar* Html = nullptr;
        const SChar* HtmlSourceUrl = nullptr;
        DropImage Image = {};
        bool Truncated = false;

        bool Has(u32 kind) const { return (Kinds & kind) != 0; }
    };

    inline constexpr u32 MaxDropFiles = 4096;
    inline constexpr u32 MaxDropUrls = 64;
    inline constexpr u32 MaxDropVirtualFiles = 64;
    inline constexpr u64 MaxDropBytes = 256ull << 20;

    const SChar* FindHtmlImageSource(SArena* arena, const SChar* html);
}
