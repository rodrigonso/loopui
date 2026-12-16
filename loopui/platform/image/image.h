#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Image
{
    struct Handle
    {
        u32 Index = 0xFFFFFFFFu;
        u32 Generation = 0;

        constexpr bool operator==(const Handle&) const = default;
    };

    constexpr bool IsValid(Handle image) { return image.Index != 0xFFFFFFFFu && image.Generation != 0; }

    enum class PixelFormat : u8
    {
        BGRA8Premultiplied,
        BGRA8Straight,
        RGBA8Premultiplied,
        RGBA8Straight,
    };

    // Borrowed input. Stride is in bytes, including any padding between rows.
    struct PixelView
    {
        u32 Width = 0;
        u32 Height = 0;
        u32 Stride = 0;
        const void* Data = nullptr;
        PixelFormat Format = PixelFormat::BGRA8Premultiplied;
    };

    // Writable decode and readback results belong to the caller's arena.
    struct Pixels
    {
        u32 Width = 0;
        u32 Height = 0;
        u32 Stride = 0;
        u8* Data = nullptr;
        PixelFormat Format = PixelFormat::BGRA8Premultiplied;

        constexpr operator PixelView() const { return { Width, Height, Stride, Data, Format }; }
    };

    enum class Sampling : u8
    {
        Linear,
        Nearest,
    };

    enum class Error : u8
    {
        None,
        NotInitialized,
        InvalidArgument,
        CapacityExceeded,
        FileOpenFailed,
        FileReadFailed,
        ResourceNotFound,
        ResourceReadFailed,
        EncodedDataTooLarge,
        UnsupportedFormat,
        DecodeFailed,
        ColorProfileFailed,
        InvalidDimensions,
        DecodedDataTooLarge,
        OutOfMemory,
        TextureTooLarge,
        UploadFailed,
        PixelsDiscarded,
        UploadInProgress,
    };

    enum class Status : u8
    {
        Invalid,
        Ready,
        UploadFailed,
        Lost,
    };

    struct PlatformError
    {
        const SChar* Domain = nullptr;
        i64 Code = 0;
    };

    struct Info
    {
        u32 Width = 0;
        u32 Height = 0;
        Image::Status Status = Image::Status::Invalid;
        Image::Error Error = Image::Error::None;
        PlatformError Platform = {};
        u64 Revision = 0;
    };

    struct DecodeOptions
    {
        u32 MaxEncodedBytes = 0;
        u64 MaxDecodedBytes = 0;
        u8 ApplyOrientation : 1 = true;
        u8 ManageColor : 1 = true;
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
    [[nodiscard]] Error UpdatePixels(Handle image, const PixelView& pixels);

    Info GetInfo(Handle image);
    void Release(Handle* image);
    u32 LostCount();

    bool EncodePng(SArena* arena, const PixelView& pixels, u8** outData, u32* outSize);
    bool DecodePixels(SArena* arena, const void* encodedBytes, u32 encodedByteCount, Pixels* outPixels);
}
