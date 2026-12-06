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

    inline u32 MaxEncodedBytes(const Image::LoadOptions& options)
    {
        return options.MaxEncodedBytes ? options.MaxEncodedBytes : c_defaultMaxEncodedBytes;
    }

    inline u64 MaxDecodedBytes(const Image::LoadOptions& options)
    {
        return options.MaxDecodedBytes ? options.MaxDecodedBytes : c_defaultMaxDecodedBytes;
    }

    u8* AllocateBuffer(u64 byteCount);
    void FreeBuffer(void** buffer);

    bool ValidateDimensions(u32 width, u32 height, const Image::LoadOptions& options, u32* outStride, u32* outByteCount,
        Image::Error* outError);

    bool ApplyOrientation(u8** pixels, u32* width, u32* height, u32* stride, u32 byteCount, u16 orientation);

    struct DecodedImage
    {
        u8* Pixels = nullptr;
        u32 PixelByteCount = 0;
        u32 Stride = 0;
        Image::Info Info = {};
    };

    bool DecodeEncodedImage(const u8* encodedBytes, u32 encodedByteCount, const Image::LoadOptions& options, DecodedImage* outImage,
        Image::Error* outError, Image::PlatformError* outPlatform);

    struct PixelView
    {
        const u8* Pixels = nullptr;
        u32 Width = 0;
        u32 Height = 0;
        u32 Stride = 0;
        u8 GenerateMipmaps : 1 = true;
    };

    void BeginShutdown();
    void BindContext(void* owner);
    void ReleaseOwnedBy(void* owner);

    bool AcquirePixels(Image::Handle image, PixelView* outView, Image::Error* outError, Image::PlatformError* outPlatform);
    void ReleasePixels(Image::Handle image, bool uploadSucceeded);
    bool IsAlive(Image::Handle image);
    void SetRendererError(Image::Handle image, Image::Error error, const Image::PlatformError& platformError);
    void SetRendererReady(Image::Handle image);
}
