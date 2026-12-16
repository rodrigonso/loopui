#include "loopui/pch.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/resources/resources.h"

#include <stdlib.h>

namespace Image
{
    using namespace Internal;

    namespace
    {
        constexpr u32 c_imageBlockSize = 64;
        constexpr u32 c_imageBlockCount = Internal::c_maxImageCount / c_imageBlockSize;

        struct ImageRecord
        {
            byte* EncodedBytes = nullptr;
            u32 EncodedByteCount = 0;
            Pixels Buffer = {};
            Image::DecodeOptions Decode = {};
            Image::Error Error = Image::Error::None;
            Image::PlatformError Platform = {};
            u32 Generation = 1;
            u32 PinCount = 0;
            u64 Revision = 0;
            void* Owner = nullptr;
            u8 GenerateMipmaps : 1 = true;
            u8 DiscardPixels : 1 = false;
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
        thread_local void* tls_owner = nullptr;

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

        bool ValidateDimensions(u32 width, u32 height, u64 maxDecodedBytes, u32* outStride, u32* outByteCount,
            Image::Error* outError)
        {
            if (width == 0 || height == 0 || width > c_maxImageDimension || height > c_maxImageDimension)
            {
                if (outError) *outError = Image::Error::InvalidDimensions;
                return false;
            }

            u64 stride = (u64)width * 4ull;
            u64 byteCount = stride * (u64)height;
            const u64 limit = maxDecodedBytes ? maxDecodedBytes : c_defaultMaxDecodedBytes;
            if (stride > UINT32_MAX || byteCount > UINT32_MAX || byteCount > limit)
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
            FreeBuffer((void**)&record->Buffer.Data);

            u32 nextGeneration = record->Generation + 1;
            if (nextGeneration == 0) nextGeneration = 1;
            *record = {};
            record->Generation = nextGeneration;
            g_imageSystem->FreeList[g_imageSystem->FreeCount++] = index;
        }

        Image::LoadResult StoreImage(byte* encodedBytes, u32 encodedByteCount, Pixels* decoded,
            const Image::PixelOptions& options, const Image::DecodeOptions& decode = {})
        {
            SLockAcquire(&g_imageSystem->Lock);
            if (IsShuttingDown())
            {
                SLockRelease(&g_imageSystem->Lock);
                FreeBuffer((void**)&encodedBytes);
                FreeBuffer((void**)&decoded->Data);
                return MakeError(Image::Error::NotInitialized);
            }

            u32 index = 0;
            ImageRecord* record = nullptr;
            if (!AllocateRecord(&index, &record))
            {
                SLockRelease(&g_imageSystem->Lock);
                FreeBuffer((void**)&encodedBytes);
                FreeBuffer((void**)&decoded->Data);
                return MakeError(Image::Error::CapacityExceeded);
            }

            record->EncodedBytes = encodedBytes;
            record->EncodedByteCount = encodedByteCount;
            record->Buffer = *decoded;
            record->Revision = 1;
            record->Decode = decode;
            record->GenerateMipmaps = options.GenerateMipmaps;
            record->DiscardPixels = options.DiscardPixels;
            record->Error = Image::Error::None;
            record->Platform = {};
            record->PinCount = 0;
            record->Owner = tls_owner;
            record->Live = true;
            record->PendingRelease = false;

            Image::LoadResult result = {};
            result.Image = { index, record->Generation };
            SLockRelease(&g_imageSystem->Lock);

            decoded->Data = nullptr;
            return result;
        }

        Image::LoadResult LoadOwnedEncoded(byte* encodedBytes, u32 encodedByteCount, const Image::LoadOptions& options)
        {
            if (!g_imageSystem || IsShuttingDown())
            {
                FreeBuffer((void**)&encodedBytes);
                return MakeError(Image::Error::NotInitialized);
            }

            Pixels decoded = {};
            Image::Error error = Image::Error::None;
            Image::PlatformError platformError = {};
            if (!Internal::DecodeEncodedImage(encodedBytes, encodedByteCount, options.Decode, &decoded, &error, &platformError))
            {
                FreeBuffer((void**)&encodedBytes);
                return MakeError(error, platformError);
            }

            return StoreImage(encodedBytes, encodedByteCount, &decoded,
                { .GenerateMipmaps = options.GenerateMipmaps, .DiscardPixels = true }, options.Decode);
        }
    }

    void Initialize(SArena* permanentArena)
    {
        if (g_imageSystem) return;
        g_imageSystem = SArena_Push<ImageSystem>(permanentArena);
    }

    Image::LoadResult LoadFromMemory(const void* encodedBytes, u32 encodedByteCount, const Image::LoadOptions& options)
    {
        if (!encodedBytes || encodedByteCount == 0)
        {
            return MakeError(Image::Error::InvalidArgument);
        }

        if (encodedByteCount > MaxEncodedBytes(options.Decode))
        {
            return MakeError(Image::Error::EncodedDataTooLarge);
        }

        byte* ownedBytes = AllocateBuffer(encodedByteCount);
        if (!ownedBytes) return MakeError(Image::Error::OutOfMemory);
        memcpy(ownedBytes, encodedBytes, encodedByteCount);
        return LoadOwnedEncoded(ownedBytes, encodedByteCount, options);
    }

    Image::LoadResult LoadFromResource(const SChar* relativePath, const Image::LoadOptions& options)
    {
        Resources::OpenResult opened = Resources::Open(relativePath);
        if (!opened.Succeeded())
        {
            switch (opened.Error)
            {
            case Resources::Error::InvalidArgument:
            case Resources::Error::InvalidPath:
                return MakeError(Image::Error::InvalidArgument);
            case Resources::Error::NotFound:
                return MakeError(Image::Error::ResourceNotFound);
            case Resources::Error::Empty:
            case Resources::Error::OpenFailed:
                return MakeError(Image::Error::ResourceReadFailed);
            case Resources::Error::None:
                break;
            }
            return MakeError(Image::Error::ResourceReadFailed);
        }

        if (!opened.Resource.Data || opened.Resource.Size == 0)
        {
            Resources::Close(&opened.Resource);
            return MakeError(Image::Error::ResourceReadFailed);
        }

        if (opened.Resource.Size > MaxEncodedBytes(options.Decode))
        {
            Resources::Close(&opened.Resource);
            return MakeError(Image::Error::EncodedDataTooLarge);
        }

        Image::LoadResult result = LoadFromMemory(opened.Resource.Data, (u32)opened.Resource.Size, options);
        Resources::Close(&opened.Resource);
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

        if (fileSize > MaxEncodedBytes(options.Decode))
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

    namespace
    {
        Error ValidatePixels(const PixelView& pixels, u64 limit)
        {
            if (!pixels.Data) return Error::InvalidArgument;
            if (pixels.Format > PixelFormat::RGBA8Straight) return Error::UnsupportedFormat;

            u32 rowBytes = 0;
            Error error = Error::None;
            if (!ValidateDimensions(pixels.Width, pixels.Height, limit, &rowBytes, nullptr, &error)) return error;
            if (pixels.Stride < rowBytes) return Error::InvalidArgument;
            if ((u64)pixels.Stride * pixels.Height > UINT32_MAX) return Error::DecodedDataTooLarge;
            return Error::None;
        }

        u8 Premultiply(u8 color, u8 alpha) { return (u8)(((u32)color * (u32)alpha + 127u) / 255u); }

        void CopyPixels(const PixelView& source, byte* destination)
        {
            const u32 rowBytes = source.Width * 4;
            const auto* data = static_cast<const byte*>(source.Data);
            if (source.Format == PixelFormat::BGRA8Premultiplied)
            {
                if (source.Stride == rowBytes) memcpy(destination, data, (size_t)rowBytes * source.Height);
                else
                {
                    for (u32 y = 0; y < source.Height; ++y)
                        memcpy(destination + (size_t)y * rowBytes, data + (size_t)y * source.Stride, rowBytes);
                }
                return;
            }

            const bool rgba = source.Format == PixelFormat::RGBA8Premultiplied || source.Format == PixelFormat::RGBA8Straight;
            const bool straight = source.Format == PixelFormat::BGRA8Straight || source.Format == PixelFormat::RGBA8Straight;
            for (u32 y = 0; y < source.Height; ++y)
            {
                const byte* p = data + (size_t)y * source.Stride;
                for (u32 x = 0; x < source.Width; ++x, p += 4, destination += 4)
                {
                    const byte blue = p[rgba ? 2 : 0];
                    const byte red = p[rgba ? 0 : 2];
                    destination[0] = straight ? Premultiply(blue, p[3]) : blue;
                    destination[1] = straight ? Premultiply(p[1], p[3]) : p[1];
                    destination[2] = straight ? Premultiply(red, p[3]) : red;
                    destination[3] = p[3];
                }
            }
        }

        bool CopyToOwnedBuffer(const PixelView& source, Pixels& buffer)
        {
            if (!buffer.Data)
            {
                const u32 stride = source.Width * 4;
                byte* data = AllocateBuffer((u64)stride * source.Height);
                if (!data) return false;
                buffer = { source.Width, source.Height, stride, data };
            }
            CopyPixels(source, buffer.Data);
            return true;
        }
    }

    Pixels Internal::CopyToArena(SArena* arena, const PixelView& pixels)
    {
        if (!arena || ValidatePixels(pixels, UINT32_MAX) != Error::None) return {};
        const u32 stride = pixels.Width * 4;
        auto* data = (byte*)SArena_AllocRaw(arena, (size_t)stride * pixels.Height, 16);
        if (!data) return {};
        CopyPixels(pixels, data);
        return { pixels.Width, pixels.Height, stride, data };
    }

    LoadResult LoadFromPixels(const PixelView& pixels, const PixelOptions& options)
    {
        if (!g_imageSystem || IsShuttingDown()) return MakeError(Error::NotInitialized);
        const Error error = ValidatePixels(pixels, options.MaxDecodedBytes);
        if (error != Error::None) return MakeError(error);

        Pixels decoded = {};
        if (!CopyToOwnedBuffer(pixels, decoded)) return MakeError(Error::OutOfMemory);
        return StoreImage(nullptr, 0, &decoded, options);
    }

    Error UpdatePixels(Handle image, const PixelView& pixels)
    {
        if (!g_imageSystem || IsShuttingDown()) return Error::NotInitialized;
        Error error = ValidatePixels(pixels, UINT32_MAX);
        if (error != Error::None) return error;

        SLockAcquire(&g_imageSystem->Lock);
        ImageRecord* record = LookupRecord(image);
        if (!record || record->EncodedBytes) error = Error::InvalidArgument;
        else if (pixels.Width != record->Buffer.Width || pixels.Height != record->Buffer.Height) error = Error::InvalidDimensions;
        else if (record->PinCount) error = Error::UploadInProgress;
        else if (!CopyToOwnedBuffer(pixels, record->Buffer)) error = Error::OutOfMemory;
        else
        {
            ++record->Revision;
            record->Error = Error::None;
            record->Platform = {};
        }
        SLockRelease(&g_imageSystem->Lock);
        return error;
    }

    Info GetInfo(Handle image)
    {
        if (!g_imageSystem) return { .Error = Error::NotInitialized };
        Info info = { .Error = Error::InvalidArgument };
        SLockAcquire(&g_imageSystem->Lock);
        if (const ImageRecord* record = LookupRecord(image))
        {
            info = { record->Buffer.Width, record->Buffer.Height, Status::Ready, record->Error, record->Platform, record->Revision };
            switch (record->Error)
            {
            case Error::UploadFailed:
            case Error::TextureTooLarge: info.Status = Status::UploadFailed; break;
            case Error::PixelsDiscarded: info.Status = Status::Lost; break;
            default: break;
            }
        }
        SLockRelease(&g_imageSystem->Lock);
        return info;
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

    bool EncodePng(SArena* arena, const PixelView& pixels, u8** outData, u32* outSize)
    {
        if (outData) *outData = nullptr;
        if (outSize) *outSize = 0;
        if (!arena || !outData || !outSize || ValidatePixels(pixels, UINT32_MAX) != Error::None) return false;
        return Internal::EncodePlatformPng(arena, pixels, outData, outSize);
    }

    bool DecodePixels(SArena* arena, const void* encodedBytes, u32 encodedByteCount, Pixels* outPixels)
    {
        if (!outPixels) return false;
        *outPixels = {};
        if (!arena || !encodedBytes || !encodedByteCount) return false;
        const DecodeOptions options = { .ApplyOrientation = false, .ManageColor = false };
        Pixels decoded = {};
        Error error = Error::None;
        if (!DecodeEncodedImage((const byte*)encodedBytes, encodedByteCount, options, &decoded, &error, nullptr)) return false;
        *outPixels = CopyToArena(arena, decoded);
        FreeBuffer((void**)&decoded.Data);
        return outPixels->Data != nullptr;
    }

    namespace Internal
    {
        void BeginShutdown()
        {
            if (!g_imageSystem) return;
            SAtomicStore(&g_imageSystem->ShuttingDown, 1);
        }

        void BindContext(void* owner) { tls_owner = owner; }

        void ReleaseOwnedBy(void* owner)
        {
            if (!g_imageSystem) return;
            SLockAcquire(&g_imageSystem->Lock);
            for (u32 i = 0; i < g_imageSystem->NextIndex; i++)
            {
                ImageRecord* record = RecordAt(i);
                if (!record || !record->Live || record->Owner != owner) continue;
                if (record->PinCount > 0) record->PendingRelease = true;
                else FinalizeRecord(i, record);
            }
            SLockRelease(&g_imageSystem->Lock);
        }

        PixelView AcquirePixels(Image::Handle image, bool* generateMipmaps, u64* revision)
        {
            if (!g_imageSystem) return {};
            SLockAcquire(&g_imageSystem->Lock);
            ImageRecord* record = LookupRecord(image);
            if (!record)
            {
                SLockRelease(&g_imageSystem->Lock);
                return {};
            }

            if (!record->Buffer.Data && !record->EncodedBytes)
            {
                if (record->Error != Image::Error::PixelsDiscarded)
                {
                    record->Error = Image::Error::PixelsDiscarded;
                    record->Platform = {};
                    SAtomicFetchAdd(&g_imageSystem->LostCount, 1);
                }
                SLockRelease(&g_imageSystem->Lock);
                return {};
            }

            record->PinCount++;
            if (!record->Buffer.Data)
            {
                // The pin keeps the record and its immutable encoded source alive while decoding.
                SLockRelease(&g_imageSystem->Lock);
                Pixels decoded = {};
                Image::Error error = Image::Error::None;
                Image::PlatformError platform = {};
                const bool ok = DecodeEncodedImage(record->EncodedBytes, record->EncodedByteCount, record->Decode,
                    &decoded, &error, &platform);
                SLockAcquire(&g_imageSystem->Lock);

                if (!ok || decoded.Width != record->Buffer.Width || decoded.Height != record->Buffer.Height
                    || record->PendingRelease)
                {
                    FreeBuffer((void**)&decoded.Data);
                    if (!record->PendingRelease)
                    {
                        record->Error = ok ? Image::Error::DecodeFailed : error;
                        record->Platform = platform;
                    }
                    record->PinCount--;
                    if (record->PendingRelease && !record->PinCount) FinalizeRecord(image.Index, record);
                    SLockRelease(&g_imageSystem->Lock);
                    return {};
                }

                if (record->Buffer.Data) FreeBuffer((void**)&decoded.Data);
                else record->Buffer = decoded;
            }

            const PixelView view = record->Buffer;
            if (generateMipmaps) *generateMipmaps = record->GenerateMipmaps;
            if (revision) *revision = record->Revision;
            SLockRelease(&g_imageSystem->Lock);
            return view;
        }

        void FinishUpload(Image::Handle image, Image::Error error, Image::PlatformError platform)
        {
            SLockAcquire(&g_imageSystem->Lock);
            ImageRecord* record = LookupRecord(image, true);
            S_FAIL_IF(!record || !record->PinCount, S("Image upload finished without a matching pixel acquisition"));
            record->Error = error;
            record->Platform = platform;
            record->PinCount--;
            if (!record->PinCount)
            {
                if (record->PendingRelease) FinalizeRecord(image.Index, record);
                else if (error == Image::Error::None && record->DiscardPixels)
                {
                    FreeBuffer((void**)&record->Buffer.Data);
                    record->Buffer.Stride = 0;
                }
            }
            SLockRelease(&g_imageSystem->Lock);
        }
    }
}
