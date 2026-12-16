#pragma once
#include "loopui/platform/image/image.h"

namespace Image
{
    void Initialize(SArena* permanentArena);
}

namespace Image::Internal
{
    inline constexpr u32 c_maxImageCount = 4096;

    inline constexpr u32 c_maxImageDimension = 16384;

    inline constexpr u32 c_defaultMaxEncodedBytes = 256u * 1024u * 1024u;
    inline constexpr u64 c_defaultMaxDecodedBytes = 512ull * 1024ull * 1024ull;

    inline u32 MaxEncodedBytes(const Image::DecodeOptions& options)
    {
        return options.MaxEncodedBytes ? options.MaxEncodedBytes : c_defaultMaxEncodedBytes;
    }

    u8* AllocateBuffer(u64 byteCount);
    void FreeBuffer(void** buffer);

    bool ValidateDimensions(u32 width, u32 height, u64 maxDecodedBytes, u32* outStride, u32* outByteCount,
        Image::Error* outError);

    bool ApplyOrientation(u8** pixels, u32* width, u32* height, u32* stride, u32 byteCount, u16 orientation);

    bool DecodeEncodedImage(const u8* encodedBytes, u32 encodedByteCount, const Image::DecodeOptions& options, Pixels* outImage,
        Image::Error* outError, Image::PlatformError* outPlatform);
    bool EncodePlatformPng(SArena* arena, const PixelView& pixels, u8** outData, u32* outSize);
    Pixels CopyToArena(SArena* arena, const PixelView& pixels);

    void BeginShutdown();
    void BindContext(void* owner);
    void ReleaseOwnedBy(void* owner);

    // A non-empty view pins the image until FinishUpload, including on upload failure.
    PixelView AcquirePixels(Image::Handle image, bool* generateMipmaps = nullptr, u64* revision = nullptr);
    void FinishUpload(Image::Handle image, Image::Error error, Image::PlatformError platform = {});
}
