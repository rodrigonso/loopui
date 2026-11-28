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
    };

    struct PlatformError
    {
        const SChar* Domain = nullptr;
        i64 Code = 0;
    };

    struct LoadOptions
    {
        u32 MaxEncodedBytes = 0;
        u64 MaxDecodedBytes = 0;
        u8 ApplyOrientation : 1 = true;
        u8 ManageColor : 1 = true;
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

    void Initialize(SArena* permanentArena);

    LoadResult LoadFromFile(const SChar* path, const LoadOptions& options = {});
    LoadResult LoadFromMemory(const void* encodedBytes, u32 encodedByteCount, const LoadOptions& options = {});
    LoadResult LoadFromAppResource(const SChar* relativePath, const LoadOptions& options = {});
    LoadResult LoadFromPixels(u32 width, u32 height, u32 stride, const void* pixels, PixelFormat format, const LoadOptions& options = {});

    bool GetInfo(Handle image, Info* outInfo);
    Status GetStatus(Handle image);
    Error GetError(Handle image, PlatformError* outPlatform = nullptr);
    void Release(Handle* image);
    u32 LostCount();

    struct Pixels
    {
        u32 Width = 0;
        u32 Height = 0;
        u32 Stride = 0;
        u8* Data = nullptr;
    };

    bool EncodePng(SArena* arena, u32 width, u32 height, u32 stride, const void* pixels, PixelFormat format, u8** outData, u32* outSize);
    bool DecodePixels(SArena* arena, const void* encodedBytes, u32 encodedByteCount, Pixels* outPixels);

    // Tone and colour changes made as an image is drawn, on its encoded (sRGB) values, in this
    // order: levels, contrast, saturation. The defaults leave the image as it is.
    struct Adjustments
    {
        f32 Black = 0.0f;      // the input level that becomes black, 0 to 1
        f32 White = 1.0f;      // the input level that becomes white, above Black
        f32 Midtones = 1.0f;   // the gamma between them: above 1 brightens, below 1 darkens
        f32 Contrast = 1.0f;   // scales about middle grey: 0 is flat grey, 2 doubles it
        f32 Saturation = 1.0f; // 0 is greyscale, 2 doubles it

        constexpr bool operator==(const Adjustments&) const = default;
    };

    constexpr bool IsIdentity(const Adjustments& adjustments) { return adjustments == Adjustments{}; }

    // Makes the same changes to pixels in memory as the renderer makes when it draws them, to save
    // what is shown. Premultiplied formats keep their alpha.
    void ApplyAdjustments(const Adjustments& adjustments, u32 width, u32 height, u32 stride, void* pixels, PixelFormat format);
}
