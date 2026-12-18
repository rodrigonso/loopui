#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Image
{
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

    struct PlatformError
    {
        const SChar* Domain = nullptr;
        i64 Code = 0;
    };

    struct DecodeOptions
    {
        u32 MaxEncodedBytes = 0;
        u64 MaxDecodedBytes = 0;
        u8 ApplyOrientation : 1 = true;
        u8 ManageColor : 1 = true;
    };

    bool EncodePng(SArena* arena, const PixelView& pixels, u8** outData, u32* outSize);
    bool DecodePixels(SArena* arena, const void* encodedBytes, u32 encodedByteCount, Pixels* outPixels);
}
