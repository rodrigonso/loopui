#include "loopui/pch.h"
#include "loopui/platform/app_resources/app_resources.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/image/image_internal.h"

#include <stdlib.h>

namespace Image
{
    using namespace Internal;

    namespace
    {
        constexpr u32 c_imageBlockSize = 64;
        constexpr u32 c_imageBlockCount = Internal::c_maxImageCount / c_imageBlockSize;

        enum class ImageSourceKind : u8
        {
            Encoded,
            Pixels,
        };

        struct ImageRecord
        {
            byte* EncodedBytes = nullptr;
            u32 EncodedByteCount = 0;
            byte* Pixels = nullptr;
            u32 PixelByteCount = 0;
            u32 Stride = 0;
            Image::Info Info = {};
            Image::LoadOptions Options = {};
            Image::Error Error = Image::Error::None;
            Image::PlatformError Platform = {};
            u32 Generation = 1;
            u32 PinCount = 0;
            ImageSourceKind SourceKind = ImageSourceKind::Encoded;
            u8 Live : 1 = false;
            u8 PendingRelease : 1 = false;
        };

        struct ImageSystem
        {
            ImageRecord* Blocks[c_imageBlockCount] = {};
            u32 FreeList[Internal::c_maxImageCount] = {};
            u32 FreeCount = 0;
            u32 NextIndex = 0;
            u32 ShuttingDown = 0;
            u32 LostCount = 0;

            SLock Lock = {};
        };

        ImageSystem* g_imageSystem = nullptr;

        bool IsShuttingDown() { return g_imageSystem && SAtomicLoad(&g_imageSystem->ShuttingDown) != 0; }

        Image::LoadResult MakeError(Image::Error error, Image::PlatformError platformError = {})
        {
            Image::LoadResult result = {};
            result.Error = error;
            result.Platform = platformError;
            return result;
        }

    }

    namespace Internal
    {
        void FreeBuffer(void** buffer)
        {
            if (!buffer || !*buffer) return;
            free(*buffer);
            *buffer = nullptr;
        }

        byte* AllocateBuffer(u64 byteCount)
        {
            if (byteCount == 0 || byteCount > SIZE_MAX) return nullptr;
            return (byte*)malloc((size_t)byteCount);
        }

        bool ValidateDimensions(u32 width, u32 height, const Image::LoadOptions& options, u32* outStride, u32* outByteCount,
            Image::Error* outError)
        {
            if (width == 0 || height == 0 || width > c_maxImageDimension || height > c_maxImageDimension)
            {
                if (outError) *outError = Image::Error::InvalidDimensions;
                return false;
            }

            u64 stride = (u64)width * 4ull;
            u64 byteCount = stride * (u64)height;
            if (stride > 0xFFFFFFFFull || byteCount > 0xFFFFFFFFull || byteCount > MaxDecodedBytes(options))
            {
                if (outError) *outError = Image::Error::DecodedDataTooLarge;
                return false;
            }

            if (outStride) *outStride = (u32)stride;
            if (outByteCount) *outByteCount = (u32)byteCount;
            return true;
        }

        bool ApplyOrientation(byte** pixels, u32* width, u32* height, u32* stride, u32 byteCount, u16 orientation)
        {
            if (orientation <= 1 || orientation > 8) return true;

            u32 sourceWidth = *width;
            u32 sourceHeight = *height;
            u32 destinationWidth = orientation >= 5 ? sourceHeight : sourceWidth;
            u32 destinationHeight = orientation >= 5 ? sourceWidth : sourceHeight;
            u32 destinationStride = destinationWidth * 4;

            byte* destination = AllocateBuffer(byteCount);
            if (!destination) return false;

            const u32* sourcePixels = (const u32*)*pixels;
            u32 sourcePitch = *stride / 4;
            u32* destinationPixels = (u32*)destination;
            u32 destinationPitch = destinationStride / 4;

            for (u32 y = 0; y < destinationHeight; y++)
            {
                for (u32 x = 0; x < destinationWidth; x++)
                {
                    u32 sourceX = x;
                    u32 sourceY = y;
                    switch (orientation)
                    {
                    case 2:
                        sourceX = sourceWidth - 1 - x;
                        sourceY = y;
                        break;
                    case 3:
                        sourceX = sourceWidth - 1 - x;
                        sourceY = sourceHeight - 1 - y;
                        break;
                    case 4:
                        sourceX = x;
                        sourceY = sourceHeight - 1 - y;
                        break;
                    case 5:
                        sourceX = y;
                        sourceY = x;
                        break;
                    case 6:
                        sourceX = y;
                        sourceY = sourceHeight - 1 - x;
                        break;
                    case 7:
                        sourceX = sourceWidth - 1 - y;
                        sourceY = sourceHeight - 1 - x;
                        break;
                    case 8:
                        sourceX = sourceWidth - 1 - y;
                        sourceY = x;
                        break;
                    default:
                        break;
                    }
                    destinationPixels[y * destinationPitch + x] = sourcePixels[sourceY * sourcePitch + sourceX];
                }
            }

            FreeBuffer((void**)pixels);
            *pixels = destination;
            *width = destinationWidth;
            *height = destinationHeight;
            *stride = destinationStride;
            return true;
        }
    }

    namespace
    {
        ImageRecord* RecordAt(u32 index)
        {
            if (!g_imageSystem || index >= Internal::c_maxImageCount) return nullptr;
            u32 blockIndex = index / c_imageBlockSize;
            u32 slotIndex = index % c_imageBlockSize;
            ImageRecord* block = g_imageSystem->Blocks[blockIndex];
            return block ? &block[slotIndex] : nullptr;
        }

        ImageRecord* LookupRecord(Image::Handle image, bool allowPendingRelease = false)
        {
            if (!Image::IsValid(image)) return nullptr;
            ImageRecord* record = RecordAt(image.Index);
            if (!record || !record->Live || record->Generation != image.Generation) return nullptr;
            if (!allowPendingRelease && record->PendingRelease) return nullptr;
            return record;
        }

        ImageRecord* EnsureRecord(u32 index)
        {
            u32 blockIndex = index / c_imageBlockSize;
            if (!g_imageSystem->Blocks[blockIndex])
            {
                size_t bytes = sizeof(ImageRecord) * c_imageBlockSize;
                ImageRecord* block = (ImageRecord*)calloc(1, bytes);
                if (!block) return nullptr;
                for (u32 i = 0; i < c_imageBlockSize; i++) block[i].Generation = 1;
                g_imageSystem->Blocks[blockIndex] = block;
            }
            return RecordAt(index);
        }

        bool AllocateRecord(u32* outIndex, ImageRecord** outRecord)
        {
            u32 index = 0;
            if (g_imageSystem->FreeCount > 0)
            {
                index = g_imageSystem->FreeList[--g_imageSystem->FreeCount];
            }
            else
            {
                if (g_imageSystem->NextIndex >= Internal::c_maxImageCount) return false;
                index = g_imageSystem->NextIndex++;
            }

            ImageRecord* record = EnsureRecord(index);
            if (!record)
            {
                g_imageSystem->FreeList[g_imageSystem->FreeCount++] = index;
                return false;
            }

            *outIndex = index;
            *outRecord = record;
            return true;
        }

        void FinalizeRecord(u32 index, ImageRecord* record)
        {
            FreeBuffer((void**)&record->EncodedBytes);
            FreeBuffer((void**)&record->Pixels);

            u32 nextGeneration = record->Generation + 1;
            if (nextGeneration == 0) nextGeneration = 1;
            *record = {};
            record->Generation = nextGeneration;
            g_imageSystem->FreeList[g_imageSystem->FreeCount++] = index;
        }

        Image::LoadResult StoreImage(byte* encodedBytes, u32 encodedByteCount, DecodedImage* decoded, ImageSourceKind sourceKind,
            const Image::LoadOptions& options)
        {
            SLockAcquire(&g_imageSystem->Lock);
            if (IsShuttingDown())
            {
                SLockRelease(&g_imageSystem->Lock);
                FreeBuffer((void**)&encodedBytes);
                FreeBuffer((void**)&decoded->Pixels);
                return MakeError(Image::Error::NotInitialized);
            }

            u32 index = 0;
            ImageRecord* record = nullptr;
            if (!AllocateRecord(&index, &record))
            {
                SLockRelease(&g_imageSystem->Lock);
                FreeBuffer((void**)&encodedBytes);
                FreeBuffer((void**)&decoded->Pixels);
                return MakeError(Image::Error::CapacityExceeded);
            }

            record->EncodedBytes = encodedBytes;
            record->EncodedByteCount = encodedByteCount;
            record->Pixels = decoded->Pixels;
            record->PixelByteCount = decoded->PixelByteCount;
            record->Stride = decoded->Stride;
            record->Info = decoded->Info;
            record->Options = options;
            record->Error = Image::Error::None;
            record->Platform = {};
            record->PinCount = 0;
            record->SourceKind = sourceKind;
            record->Live = true;
            record->PendingRelease = false;

            Image::LoadResult result = {};
            result.Image = { index, record->Generation };
            SLockRelease(&g_imageSystem->Lock);

            decoded->Pixels = nullptr;
            return result;
        }

        Image::LoadResult LoadOwnedEncoded(byte* encodedBytes, u32 encodedByteCount, const Image::LoadOptions& options)
        {
            if (!g_imageSystem || IsShuttingDown())
            {
                FreeBuffer((void**)&encodedBytes);
                return MakeError(Image::Error::NotInitialized);
            }

            DecodedImage decoded = {};
            Image::Error error = Image::Error::None;
            Image::PlatformError platformError = {};
            if (!Internal::DecodeEncodedImage(encodedBytes, encodedByteCount, options, &decoded, &error, &platformError))
            {
                FreeBuffer((void**)&encodedBytes);
                return MakeError(error, platformError);
            }

            return StoreImage(encodedBytes, encodedByteCount, &decoded, ImageSourceKind::Encoded, options);
        }

        u8 Premultiply(u8 color, u8 alpha) { return (u8)(((u32)color * (u32)alpha + 127u) / 255u); }
    }

    void Initialize(SArena* permanentArena)
    {
        if (g_imageSystem) return;
        g_imageSystem = SArena_PushAndZeroStruct(permanentArena, ImageSystem);
    }

    Image::LoadResult LoadFromMemory(const void* encodedBytes, u32 encodedByteCount, const Image::LoadOptions& options)
    {
        if (!encodedBytes || encodedByteCount == 0)
        {
            return MakeError(Image::Error::InvalidArgument);
        }

        if (encodedByteCount > MaxEncodedBytes(options))
        {
            return MakeError(Image::Error::EncodedDataTooLarge);
        }

        byte* ownedBytes = AllocateBuffer(encodedByteCount);
        if (!ownedBytes) return MakeError(Image::Error::OutOfMemory);
        memcpy(ownedBytes, encodedBytes, encodedByteCount);
        return LoadOwnedEncoded(ownedBytes, encodedByteCount, options);
    }

    Image::LoadResult LoadFromAppResource(const SChar* relativePath, const Image::LoadOptions& options)
    {
        AppResources::OpenResult opened = AppResources::Open(relativePath);
        if (!opened.Succeeded())
        {
            switch (opened.Error)
            {
            case AppResources::Error::InvalidArgument:
            case AppResources::Error::InvalidPath:
                return MakeError(Image::Error::InvalidArgument);
            case AppResources::Error::NotFound:
                return MakeError(Image::Error::ResourceNotFound);
            case AppResources::Error::Empty:
            case AppResources::Error::OpenFailed:
                return MakeError(Image::Error::ResourceReadFailed);
            case AppResources::Error::None:
                break;
            }
            return MakeError(Image::Error::ResourceReadFailed);
        }

        if (!opened.Resource.Data || opened.Resource.Size == 0)
        {
            AppResources::Close(&opened.Resource);
            return MakeError(Image::Error::ResourceReadFailed);
        }

        if (opened.Resource.Size > MaxEncodedBytes(options))
        {
            AppResources::Close(&opened.Resource);
            return MakeError(Image::Error::EncodedDataTooLarge);
        }

        Image::LoadResult result = LoadFromMemory(opened.Resource.Data, (u32)opened.Resource.Size, options);
        AppResources::Close(&opened.Resource);
        return result;
    }

    Image::LoadResult LoadFromFile(const SChar* path, const Image::LoadOptions& options)
    {
        if (!path || !*path)
        {
            return MakeError(Image::Error::InvalidArgument);
        }

        u64 fileSize = FileSystem::GetSize(path);
        if (fileSize == 0)
        {
            return MakeError(Image::Error::FileOpenFailed);
        }

        if (fileSize > MaxEncodedBytes(options))
        {
            return MakeError(Image::Error::EncodedDataTooLarge);
        }

        u32 byteCount = (u32)fileSize;
        byte* ownedBytes = AllocateBuffer(byteCount);
        if (!ownedBytes)
        {
            return MakeError(Image::Error::OutOfMemory);
        }

        if (FileSystem::ReadInto(path, ownedBytes, byteCount) != byteCount)
        {
            FreeBuffer((void**)&ownedBytes);
            return MakeError(Image::Error::FileReadFailed);
        }

        return LoadOwnedEncoded(ownedBytes, byteCount, options);
    }

    Image::LoadResult LoadFromPixels(u32 width, u32 height, u32 stride, const void* pixels, Image::PixelFormat format,
        const Image::LoadOptions& options)
    {
        if (!g_imageSystem || IsShuttingDown())
        {
            return MakeError(Image::Error::NotInitialized);
        }

        if (!pixels)
        {
            return MakeError(Image::Error::InvalidArgument);
        }

        u32 destinationStride = 0;
        u32 byteCount = 0;
        Image::Error validationError = Image::Error::None;
        if (!ValidateDimensions(width, height, options, &destinationStride, &byteCount, &validationError) || stride < destinationStride)
        {
            return MakeError(stride < destinationStride ? Image::Error::InvalidArgument : validationError);
        }

        byte* destination = AllocateBuffer(byteCount);
        if (!destination) return MakeError(Image::Error::OutOfMemory);

        const byte* source = (const byte*)pixels;
        for (u32 y = 0; y < height; y++)
        {
            const byte* sourceRow = source + (u64)y * stride;
            byte* destinationRow = destination + (u64)y * destinationStride;
            for (u32 x = 0; x < width; x++)
            {
                const byte* sourcePixel = sourceRow + x * 4;
                byte* destinationPixel = destinationRow + x * 4;

                u8 red = 0;
                u8 green = sourcePixel[1];
                u8 blue = 0;
                u8 alpha = sourcePixel[3];
                if (format == Image::PixelFormat::BGRA8Premultiplied || format == Image::PixelFormat::BGRA8Straight)
                {
                    blue = sourcePixel[0];
                    red = sourcePixel[2];
                }
                else
                {
                    red = sourcePixel[0];
                    blue = sourcePixel[2];
                }

                bool premultiplied = format == Image::PixelFormat::BGRA8Premultiplied || format == Image::PixelFormat::RGBA8Premultiplied;
                destinationPixel[0] = premultiplied ? blue : Premultiply(blue, alpha);
                destinationPixel[1] = premultiplied ? green : Premultiply(green, alpha);
                destinationPixel[2] = premultiplied ? red : Premultiply(red, alpha);
                destinationPixel[3] = alpha;
            }
        }

        DecodedImage decoded = {};
        decoded.Pixels = destination;
        decoded.PixelByteCount = byteCount;
        decoded.Stride = destinationStride;
        decoded.Info = { width, height };
        return StoreImage(nullptr, 0, &decoded, ImageSourceKind::Pixels, options);
    }

    bool GetInfo(Image::Handle image, Image::Info* outInfo)
    {
        if (!g_imageSystem || !outInfo) return false;
        SLockAcquire(&g_imageSystem->Lock);
        ImageRecord* record = LookupRecord(image);
        if (record) *outInfo = record->Info;
        SLockRelease(&g_imageSystem->Lock);
        return record != nullptr;
    }

    Image::Status GetStatus(Image::Handle image)
    {
        if (!g_imageSystem) return Image::Status::Invalid;
        SLockAcquire(&g_imageSystem->Lock);
        ImageRecord* record = LookupRecord(image);
        Image::Status status = Image::Status::Invalid;
        if (record)
        {
            switch (record->Error)
            {
            case Image::Error::UploadFailed:
            case Image::Error::TextureTooLarge: status = Image::Status::UploadFailed; break;
            case Image::Error::PixelsDiscarded: status = Image::Status::Lost; break;
            default: status = Image::Status::Ready; break;
            }
        }
        SLockRelease(&g_imageSystem->Lock);
        return status;
    }

    Image::Error GetError(Image::Handle image, Image::PlatformError* outPlatform)
    {
        if (outPlatform) *outPlatform = {};
        if (!g_imageSystem) return Image::Error::NotInitialized;

        SLockAcquire(&g_imageSystem->Lock);
        ImageRecord* record = LookupRecord(image);
        Image::Error error = record ? record->Error : Image::Error::InvalidArgument;
        if (record && outPlatform) *outPlatform = record->Platform;
        SLockRelease(&g_imageSystem->Lock);
        return error;
    }

    void Release(Image::Handle* image)
    {
        if (!image) return;
        Image::Handle handle = *image;
        *image = {};
        if (!g_imageSystem || !Image::IsValid(handle)) return;

        SLockAcquire(&g_imageSystem->Lock);
        ImageRecord* record = LookupRecord(handle);
        if (record)
        {
            if (record->PinCount > 0)
            {
                record->PendingRelease = true;
            }
            else
            {
                FinalizeRecord(handle.Index, record);
            }
        }
        SLockRelease(&g_imageSystem->Lock);
    }

    u32 LostCount() { return g_imageSystem ? SAtomicLoad(&g_imageSystem->LostCount) : 0; }

    bool DecodePixels(SArena* arena, const void* encodedBytes, u32 encodedByteCount, Pixels* outPixels)
    {
        *outPixels = {};
        if (!arena || !encodedBytes || !encodedByteCount) return false;
        Image::LoadOptions options = {};
        options.ApplyOrientation = false;
        options.ManageColor = false;
        DecodedImage decoded = {};
        Image::Error error = Image::Error::None;
        if (!DecodeEncodedImage((const byte*)encodedBytes, encodedByteCount, options, &decoded, &error, nullptr)) return false;
        auto* data = (byte*)SArena_Alloc(arena, decoded.PixelByteCount, 16);
        if (data) memcpy(data, decoded.Pixels, decoded.PixelByteCount);
        FreeBuffer((void**)&decoded.Pixels);
        if (!data) return false;
        *outPixels = { decoded.Info.Width, decoded.Info.Height, decoded.Stride, data };
        return true;
    }

    namespace
    {
        f32 Clamp01(f32 value) { return fminf(fmaxf(value, 0.0f), 1.0f); }

        // Levels then contrast on one channel, as the quad shaders' AdjustImage makes them.
        struct ToneCurve
        {
            f32 Black;
            f32 Range;
            f32 Exponent;
            f32 Contrast;

            f32 Apply(f32 value) const
            {
                f32 level = Clamp01((value - Black) / Range);
                if (level > 0.0f) level = powf(level, Exponent);
                return Clamp01((level - 0.5f) * Contrast + 0.5f);
            }
        };
    }

    void ApplyAdjustments(const Adjustments& adjustments, u32 width, u32 height, u32 stride, void* pixels, PixelFormat format)
    {
        if (!pixels || IsIdentity(adjustments)) return;
        const ToneCurve curve = { adjustments.Black, fmaxf(adjustments.White - adjustments.Black, 1e-5f),
            1.0f / fmaxf(adjustments.Midtones, 0.01f), adjustments.Contrast };
        f32 table[256];
        for (u32 i = 0; i < 256; ++i) table[i] = curve.Apply((f32)i / 255.0f);

        const bool premultiplied = format == PixelFormat::BGRA8Premultiplied || format == PixelFormat::RGBA8Premultiplied;
        const bool bgra = format == PixelFormat::BGRA8Premultiplied || format == PixelFormat::BGRA8Straight;
        // Rec. 709 luma, in the order the channels are stored.
        const f32 weights[3] = { bgra ? 0.0722f : 0.2126f, 0.7152f, bgra ? 0.2126f : 0.0722f };
        const f32 saturation = adjustments.Saturation;
        for (u32 y = 0; y < height; ++y)
        {
            byte* p = (byte*)pixels + (size_t)y * stride;
            for (u32 x = 0; x < width; ++x, p += 4)
            {
                const u8 alpha = p[3];
                if (premultiplied && !alpha) continue;
                f32 c[3];
                if (!premultiplied || alpha == 255)
                {
                    for (u32 i = 0; i < 3; ++i) c[i] = table[p[i]];
                }
                else
                {
                    for (u32 i = 0; i < 3; ++i) c[i] = curve.Apply(fminf((f32)p[i] / (f32)alpha, 1.0f));
                }
                if (saturation != 1.0f)
                {
                    const f32 luma = c[0] * weights[0] + c[1] * weights[1] + c[2] * weights[2];
                    for (u32 i = 0; i < 3; ++i) c[i] = Clamp01(luma + (c[i] - luma) * saturation);
                }
                const f32 scale = premultiplied ? (f32)alpha : 255.0f;
                for (u32 i = 0; i < 3; ++i) p[i] = (u8)(c[i] * scale + 0.5f);
            }
        }
    }

    namespace Internal
    {
        void BeginShutdown()
        {
            if (!g_imageSystem) return;
            SAtomicStore(&g_imageSystem->ShuttingDown, 1);
        }

        bool AcquirePixels(Image::Handle image, PixelView* outView, Image::Error* outError, Image::PlatformError* outPlatform)
        {
            if (outView) *outView = {};
            if (outError) *outError = Image::Error::None;
            if (outPlatform) *outPlatform = {};
            if (!g_imageSystem || !outView) return false;

            SLockAcquire(&g_imageSystem->Lock);
            ImageRecord* record = LookupRecord(image);
            if (!record)
            {
                SLockRelease(&g_imageSystem->Lock);
                if (outError) *outError = Image::Error::InvalidArgument;
                if (outPlatform) *outPlatform = {};
                return false;
            }

            if (record->Pixels)
            {
                record->PinCount++;
                outView->Pixels = record->Pixels;
                outView->Width = record->Info.Width;
                outView->Height = record->Info.Height;
                outView->Stride = record->Stride;
                outView->GenerateMipmaps = record->Options.GenerateMipmaps;
                SLockRelease(&g_imageSystem->Lock);
                return true;
            }

            if (!record->EncodedBytes)
            {
                if (record->Error != Image::Error::PixelsDiscarded)
                {
                    record->Error = Image::Error::PixelsDiscarded;
                    record->Platform = {};
                    SAtomicFetchAdd(&g_imageSystem->LostCount, 1);
                }
                SLockRelease(&g_imageSystem->Lock);
                if (outError) *outError = Image::Error::PixelsDiscarded;
                return false;
            }

            const byte* encodedBytes = record->EncodedBytes;
            u32 encodedByteCount = record->EncodedByteCount;
            Image::LoadOptions options = record->Options;
            Image::Info expectedInfo = record->Info;
            record->PinCount++;
            SLockRelease(&g_imageSystem->Lock);

            DecodedImage decoded = {};
            Image::Error error = Image::Error::None;
            Image::PlatformError platformError = {};
            bool decodedSuccessfully =
                Internal::DecodeEncodedImage(encodedBytes, encodedByteCount, options, &decoded, &error, &platformError);

            SLockAcquire(&g_imageSystem->Lock);
            record = LookupRecord(image, true);
            if (!record)
            {
                SLockRelease(&g_imageSystem->Lock);
                FreeBuffer((void**)&decoded.Pixels);
                if (outError) *outError = Image::Error::InvalidArgument;
                if (outPlatform) *outPlatform = {};
                return false;
            }

            if (!decodedSuccessfully || decoded.Info.Width != expectedInfo.Width || decoded.Info.Height != expectedInfo.Height)
            {
                if (decodedSuccessfully)
                {
                    error = Image::Error::DecodeFailed;
                    platformError = {};
                }

                FreeBuffer((void**)&decoded.Pixels);
                record->Error = error;
                record->Platform = platformError;
                record->PinCount--;
                bool finalize = record->PendingRelease && record->PinCount == 0;
                if (finalize) FinalizeRecord(image.Index, record);
                SLockRelease(&g_imageSystem->Lock);
                if (outError) *outError = error;
                if (outPlatform) *outPlatform = platformError;
                return false;
            }

            if (record->PendingRelease)
            {
                FreeBuffer((void**)&decoded.Pixels);
                record->PinCount--;
                if (record->PinCount == 0) FinalizeRecord(image.Index, record);
                SLockRelease(&g_imageSystem->Lock);
                if (outError) *outError = Image::Error::InvalidArgument;
                if (outPlatform) *outPlatform = {};
                return false;
            }

            if (record->Pixels)
            {
                FreeBuffer((void**)&decoded.Pixels);
            }
            else
            {
                record->Pixels = decoded.Pixels;
                record->PixelByteCount = decoded.PixelByteCount;
                record->Stride = decoded.Stride;
            }
            outView->Pixels = record->Pixels;
            outView->Width = record->Info.Width;
            outView->Height = record->Info.Height;
            outView->Stride = record->Stride;
            outView->GenerateMipmaps = record->Options.GenerateMipmaps;
            SLockRelease(&g_imageSystem->Lock);
            return true;
        }

        void ReleasePixels(Image::Handle image, bool uploadSucceeded)
        {
            if (!g_imageSystem) return;

            SLockAcquire(&g_imageSystem->Lock);
            ImageRecord* record = LookupRecord(image, true);
            if (record && record->PinCount > 0)
            {
                record->PinCount--;
                bool discard = record->SourceKind == ImageSourceKind::Encoded || record->Options.DiscardPixels;
                if (uploadSucceeded && discard && record->PinCount == 0)
                {
                    FreeBuffer((void**)&record->Pixels);
                    record->PixelByteCount = 0;
                    record->Stride = 0;
                }

                if (record->PendingRelease && record->PinCount == 0)
                {
                    FinalizeRecord(image.Index, record);
                }
            }
            SLockRelease(&g_imageSystem->Lock);
        }

        bool IsAlive(Image::Handle image)
        {
            if (!g_imageSystem) return false;
            SLockAcquire(&g_imageSystem->Lock);
            bool alive = LookupRecord(image) != nullptr;
            SLockRelease(&g_imageSystem->Lock);
            return alive;
        }

        void SetRendererError(Image::Handle image, Image::Error error, const Image::PlatformError& platformError)
        {
            if (!g_imageSystem) return;
            SLockAcquire(&g_imageSystem->Lock);
            ImageRecord* record = LookupRecord(image);
            if (record)
            {
                record->Error = error;
                record->Platform = platformError;
            }
            SLockRelease(&g_imageSystem->Lock);
        }

        void SetRendererReady(Image::Handle image)
        {
            if (!g_imageSystem) return;
            SLockAcquire(&g_imageSystem->Lock);
            ImageRecord* record = LookupRecord(image);
            if (record)
            {
                record->Error = Image::Error::None;
                record->Platform = {};
            }
            SLockRelease(&g_imageSystem->Lock);
        }
    }
}
