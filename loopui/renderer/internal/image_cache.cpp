#include "loopui/pch_platform.h"
#include "loopui/renderer/internal/image_cache.h"
#include "loopui/renderer/image_internal.h"
#include "loopui/platform/logging/logger.h"
#include <type_traits>

namespace Renderer
{
    namespace
    {
        struct ImageTexture
        {
            TextureHandle Texture = nullptr;
            u32 HandleGeneration = 0;
        };

        struct ImageResourceState
        {
            ImageTexture Textures[Image::Internal::c_maxImageCount] = {};
        };

        static_assert(std::is_trivially_destructible_v<ImageResourceState>);

        ImageResourceState* g_imageResources = nullptr;

        void ReleaseTexture(ImageTexture& entry)
        {
            Backend::ReleaseTexture(&entry.Texture);
            entry.HandleGeneration = 0;
        }
    }

    void InitializeImageResources(SArena* permanentArena)
    {
        g_imageResources = SArena_Push<ImageResourceState>(permanentArena);
    }

    void ReleaseImageResources()
    {
        ClearImageTextures();
        g_imageResources = nullptr;
    }

    void ClearImageTextures()
    {
        if (!g_imageResources) return;
        for (auto& entry : g_imageResources->Textures) ReleaseTexture(entry);
    }

    void CollectReleasedImageResources()
    {
        if (!g_imageResources) return;
        for (u32 index = 0; index < Image::Internal::c_maxImageCount; index++)
        {
            ImageTexture& entry = g_imageResources->Textures[index];
            if (entry.HandleGeneration && Image::GetInfo({ index, entry.HandleGeneration }).Status == Image::Status::Invalid)
                ReleaseTexture(entry);
        }
    }

    TextureHandle GetImageTexture(Image::Handle image)
    {
        if (!g_imageResources || !Image::IsValid(image) || image.Index >= Image::Internal::c_maxImageCount)
        {
            return nullptr;
        }

        ImageTexture& entry = g_imageResources->Textures[image.Index];
        // Cache failures too, until device loss or a new handle generation.
        if (entry.HandleGeneration == image.Generation) return entry.Texture;

        bool mipmaps = false;
        const auto view = Image::Internal::AcquirePixels(image, &mipmaps);
        if (!view.Data) return nullptr;

        ReleaseTexture(entry);
        entry.HandleGeneration = image.Generation;
        const u32 limit = Backend::MaxImageTextureDimension();
        if (view.Width > limit || view.Height > limit)
        {
            Image::Internal::FinishUpload(image, Image::Error::TextureTooLarge, Backend::ImageTooLargeError());
            Log::Error("Image upload rejected: %ux%u exceeds this device's %u-pixel limit", view.Width, view.Height, limit);
            return nullptr;
        }

        Image::PlatformError error = {};
        const auto allocation = Backend::AllocateImageTexture(view, mipmaps && (view.Width > 1 || view.Height > 1), &error);
        entry.Texture = allocation.Texture;
        if (entry.Texture && !allocation.Initialized && !Backend::UploadImageTexture(entry.Texture, view, &error))
            Backend::ReleaseTexture(&entry.Texture);

        Image::Internal::FinishUpload(image, entry.Texture ? Image::Error::None : Image::Error::UploadFailed, error);
        if (!entry.Texture) Log::Error("Image texture upload failed (code %lld)", (long long)error.Code);
        return entry.Texture;
    }
}
