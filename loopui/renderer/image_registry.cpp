#include "loopui/pch_platform.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/image/codec_internal.h"
#include "loopui/renderer/image.h"
#include "loopui/renderer/image_internal.h"
#include "loopui/platform/resources/resources.h"

namespace Image
{
    using namespace Internal;

    namespace
    {
        constexpr u32 c_recordsPerBatch = 64;
        static_assert(c_maxImageCount % c_recordsPerBatch == 0);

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
            void* Owner = nullptr;
            u8 GenerateMipmaps : 1 = true;
            u8 DiscardPixels : 1 = false;
            u8 Live : 1 = false;
            u8 PendingRelease : 1 = false;
        };

        struct ImageSystem
        {
            SArena* Storage = nullptr;
            ImageRecord* Records = nullptr;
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

        LoadResult MakeError(Error error, PlatformError platformError = {})
        {
            return { .Error = error, .Platform = platformError };
        }

        ImageRecord* LookupRecord(Image::Handle image, bool allowPendingRelease = false)
        {
            if (image.Index >= g_imageSystem->NextIndex) return nullptr;
            ImageRecord* record = &g_imageSystem->Records[image.Index];
            if (!record->Live || record->Generation != image.Generation) return nullptr;
            if (!allowPendingRelease && record->PendingRelease) return nullptr;
            return record;
        }

        void ReleaseRecord(u32 index)
        {
            ImageRecord& record = g_imageSystem->Records[index];
            if (record.PinCount)
            {
                record.PendingRelease = true;
                return;
            }

            FreeBuffer(record.EncodedBytes);
            FreeBuffer(record.Buffer.Data);
            const u32 next = record.Generation + 1;
            record = { .Generation = next ? next : 1 };
            g_imageSystem->FreeList[g_imageSystem->FreeCount++] = index;
        }

        void Unpin(u32 index)
        {
            ImageRecord& record = g_imageSystem->Records[index];
            if (--record.PinCount) return;
            if (record.PendingRelease) ReleaseRecord(index);
            else if (record.Error == Error::None && record.DiscardPixels)
            {
                FreeBuffer(record.Buffer.Data);
                record.Buffer.Stride = 0;
            }
        }

        LoadResult StoreImage(ImageRecord record)
        {
            ImageSystem& system = *g_imageSystem;
            SLockAcquire(&system.Lock);
            const bool shutdown = IsShuttingDown();
            if (shutdown || (!system.FreeCount && system.NextIndex == c_maxImageCount))
            {
                SLockRelease(&system.Lock);
                FreeBuffer(record.EncodedBytes);
                FreeBuffer(record.Buffer.Data);
                return MakeError(shutdown ? Error::NotInitialized : Error::CapacityExceeded);
            }

            u32 index;
            if (system.FreeCount)
            {
                index = system.FreeList[--system.FreeCount];
                record.Generation = system.Records[index].Generation;
            }
            else
            {
                index = system.NextIndex++;
                if (index % c_recordsPerBatch == 0)
                {
                    // A pinned record can be read outside the lock, so growth must never move it.
                    const size_t bytes = sizeof(ImageRecord) * index;
                    S_FAIL_IF(!SArena_Extend(system.Storage, system.Records, bytes, bytes + sizeof(ImageRecord) * c_recordsPerBatch));
                }
            }
            record.Owner = tls_owner;
            record.Live = true;
            system.Records[index] = record;
            SLockRelease(&system.Lock);
            return { .Image = { index, record.Generation } };
        }

        Image::LoadResult LoadOwnedEncoded(byte* encodedBytes, u32 encodedByteCount, const Image::LoadOptions& options)
        {
            if (!g_imageSystem || IsShuttingDown())
            {
                FreeBuffer(encodedBytes);
                return MakeError(Image::Error::NotInitialized);
            }

            Pixels decoded = {};
            Image::Error error = Image::Error::None;
            Image::PlatformError platformError = {};
            if (!Internal::DecodeEncodedImage(encodedBytes, encodedByteCount, options.Decode, &decoded, &error, &platformError))
            {
                FreeBuffer(encodedBytes);
                return MakeError(error, platformError);
            }

            return StoreImage({ .EncodedBytes = encodedBytes, .EncodedByteCount = encodedByteCount, .Buffer = decoded,
                .Decode = options.Decode, .GenerateMipmaps = options.GenerateMipmaps, .DiscardPixels = true });
        }
    }

    void Initialize(SArena* permanentArena)
    {
        if (g_imageSystem) return;
        g_imageSystem = SArena_Push<ImageSystem>(permanentArena);
        g_imageSystem->Storage = SArena_Create({ .Name = "image records", .Reserve = sizeof(ImageRecord) * c_maxImageCount });
        g_imageSystem->Records = SArena_PushArrayRaw<ImageRecord>(g_imageSystem->Storage, 0);
    }

    void Shutdown()
    {
        if (!g_imageSystem) return;
        for (u32 i = 0; i < g_imageSystem->NextIndex; ++i)
        {
            ImageRecord* record = &g_imageSystem->Records[i];
            S_FAIL_IF(record->PinCount, S("Image is still pinned at shutdown"));
            if (record->Live) ReleaseRecord(i);
        }
        SArena_Release(g_imageSystem->Storage);
        g_imageSystem = nullptr;
        tls_owner = nullptr;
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
            FreeBuffer(ownedBytes);
            return MakeError(Image::Error::FileReadFailed);
        }

        return LoadOwnedEncoded(ownedBytes, byteCount, options);
    }

    LoadResult LoadFromPixels(const PixelView& pixels, const PixelOptions& options)
    {
        if (!g_imageSystem || IsShuttingDown()) return MakeError(Error::NotInitialized);
        const Error error = ValidatePixels(pixels, options.MaxDecodedBytes);
        if (error != Error::None) return MakeError(error);

        const u32 stride = pixels.Width * 4;
        Pixels decoded = { pixels.Width, pixels.Height, stride, AllocateBuffer((u64)stride * pixels.Height) };
        if (!decoded.Data) return MakeError(Error::OutOfMemory);
        CopyPixels(pixels, decoded.Data);
        return StoreImage({ .Buffer = decoded, .GenerateMipmaps = options.GenerateMipmaps, .DiscardPixels = options.DiscardPixels });
    }

    Info GetInfo(Handle image)
    {
        if (!g_imageSystem) return { .Error = Error::NotInitialized };
        Info info = { .Error = Error::InvalidArgument };
        SLockAcquire(&g_imageSystem->Lock);
        if (const ImageRecord* record = LookupRecord(image))
        {
            info = { record->Buffer.Width, record->Buffer.Height, Status::Ready, record->Error, record->Platform };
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
        if (LookupRecord(handle)) ReleaseRecord(handle.Index);
        SLockRelease(&g_imageSystem->Lock);
    }

    u32 LostCount() { return g_imageSystem ? SAtomicLoad(&g_imageSystem->LostCount) : 0; }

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
                const ImageRecord& record = g_imageSystem->Records[i];
                if (record.Live && record.Owner == owner) ReleaseRecord(i);
            }
            SLockRelease(&g_imageSystem->Lock);
        }

        PixelView AcquirePixels(Image::Handle image, bool* generateMipmaps)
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
                    FreeBuffer(decoded.Data);
                    if (!record->PendingRelease)
                    {
                        record->Error = ok ? Image::Error::DecodeFailed : error;
                        record->Platform = platform;
                    }
                    Unpin(image.Index);
                    SLockRelease(&g_imageSystem->Lock);
                    return {};
                }

                if (record->Buffer.Data) FreeBuffer(decoded.Data);
                else record->Buffer = decoded;
            }

            const PixelView view = record->Buffer;
            if (generateMipmaps) *generateMipmaps = record->GenerateMipmaps;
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
            Unpin(image.Index);
            SLockRelease(&g_imageSystem->Lock);
        }
    }
}
