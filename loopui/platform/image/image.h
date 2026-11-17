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
    };

    enum class Status : u8
    {
        Invalid,
        Ready,
        UploadFailed,
    };

    struct Info
    {
        u32 Width = 0;
        u32 Height = 0;
    };

    // Why a load failed, in the platform's own terms. Portable code branches on Error; this is
    // what makes a bug report actionable. Modelled on NSError: a code is meaningless without
    // the namespace it belongs to.
    struct PlatformError
    {
        // Names the numbering system Code belongs to, not the API that raised it — "hresult"
        // and "win32" are different spaces even though both come from Windows. Null when the
        // failure was detected by portable code and has no platform error behind it.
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

    // Tightly packed, top-down, premultiplied BGRA.
    struct Pixels
    {
        u32 Width = 0;
        u32 Height = 0;
        u32 Stride = 0;
        byte* Data = nullptr;
    };

    // Encodes pixels as a PNG in arena memory. Does not require Initialize.
    bool EncodePng(SArena* arena, u32 width, u32 height, u32 stride, const void* pixels, PixelFormat format, byte** outData, u32* outSize);
    // Decodes an encoded image into arena memory exactly as stored, without colour management or
    // orientation. Does not require Initialize.
    bool DecodePixels(SArena* arena, const void* encodedBytes, u32 encodedByteCount, Pixels* outPixels);
}
