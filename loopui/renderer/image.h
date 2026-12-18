#pragma once
#include "loopui/platform/image/codec.h"

namespace Image
{
    struct Handle
    {
        u32 Index = 0xFFFFFFFFu;
        u32 Generation = 0;

        constexpr bool operator==(const Handle&) const = default;
    };

    constexpr bool IsValid(Handle image) { return image.Index != 0xFFFFFFFFu && image.Generation != 0; }

    enum class Sampling : u8
    {
        Linear,
        Nearest,
    };

    enum class Status : u8
    {
        Invalid,
        Ready,
        UploadFailed,
        Lost,
    };

    struct Info
    {
        u32 Width = 0;
        u32 Height = 0;
        Image::Status Status = Image::Status::Invalid;
        Image::Error Error = Image::Error::None;
        PlatformError Platform = {};
    };

    struct LoadOptions
    {
        DecodeOptions Decode = {};
        u8 GenerateMipmaps : 1 = true;
    };

    struct PixelOptions
    {
        u64 MaxDecodedBytes = 0;
        u8 GenerateMipmaps : 1 = true;
        u8 DiscardPixels : 1 = false;
    };

    struct LoadResult
    {
        Handle Image = {};
        Image::Error Error = Image::Error::None;
        PlatformError Platform = {};

        bool Succeeded() const { return IsValid(Image); }
    };

    LoadResult LoadFromFile(const SChar* path, const LoadOptions& options = {});
    LoadResult LoadFromMemory(const void* encodedBytes, u32 encodedByteCount, const LoadOptions& options = {});
    LoadResult LoadFromResource(const SChar* relativePath, const LoadOptions& options = {});
    LoadResult LoadFromPixels(const PixelView& pixels, const PixelOptions& options = {});

    Info GetInfo(Handle image);
    void Release(Handle* image);
    u32 LostCount();
}
