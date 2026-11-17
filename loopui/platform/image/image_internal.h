#pragma once
#include "loopui/platform/image/image.h"

// Framework-internal — apps use image.h.
//
// image_internal.cpp owns handles, lifetimes, pinning and the record table (portable);
// wic/wic_image.cpp turns encoded bytes into BGRA pixels. This is everything they share.

namespace Image::Internal
{
    inline constexpr u32 c_maxImageCount = 4096;

    // Largest accepted width or height, in pixels.
    inline constexpr u32 c_maxImageDimension = 16384;

    // Applied when Image::LoadOptions leaves the corresponding limit at 0.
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

    // Pixel buffers cross the boundary — the decoder allocates, the registry frees — so both
    // sides must go through these rather than allocating directly.
    byte* AllocateBuffer(u64 byteCount);
    void FreeBuffer(void** buffer);

    // Also computes the tightly packed BGRA stride and total byte count.
    bool ValidateDimensions(u32 width, u32 height, const Image::LoadOptions& options, u32* outStride, u32* outByteCount,
        Image::Error* outError);

    // Rotates or mirrors tightly packed BGRA by an EXIF orientation (1-8), replacing the buffer.
    bool ApplyOrientation(byte** pixels, u32* width, u32* height, u32* stride, u32 byteCount, u16 orientation);

    // Tightly packed BGRA, owned by the caller.
    struct DecodedImage
    {
        byte* Pixels = nullptr;
        u32 PixelByteCount = 0;
        u32 Stride = 0;
        Image::Info Info = {};
    };

    // Decodes into premultiplied BGRA. On success `outImage->Pixels` is an AllocateBuffer
    // block the caller owns; on failure, a portable Error plus a backend code for diagnostics.
    bool DecodeEncodedImage(const byte* encodedBytes, u32 encodedByteCount, const Image::LoadOptions& options, DecodedImage* outImage,
        Image::Error* outError, Image::PlatformError* outPlatform);

    struct PixelView
    {
        const byte* Pixels = nullptr;
        u32 Width = 0;
        u32 Height = 0;
        u32 Stride = 0;
        u8 GenerateMipmaps : 1 = true;
        u8 DiscardAfterUpload : 1 = false;
    };

    void BeginShutdown();

    bool AcquirePixels(Image::Handle image, PixelView* outView, Image::Error* outError, Image::PlatformError* outPlatform);
    void ReleasePixels(Image::Handle image, bool uploadSucceeded);
    bool IsAlive(Image::Handle image);
    void SetRendererError(Image::Handle image, Image::Error error, const Image::PlatformError& platformError);
    void SetRendererReady(Image::Handle image);
}
