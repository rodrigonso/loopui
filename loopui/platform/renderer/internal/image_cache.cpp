#include "loopui/pch.h"
#include "loopui/platform/renderer/internal/image_cache.h"

#include "loopui/platform/logging/logger.h"

namespace Renderer
{
    namespace
    {
        struct ImageTexture
        {
            TextureHandle Texture = nullptr;
            u64 Revision = 0;
            u32 HandleGeneration = 0;
            u32 LastDrawFrame = 0;
        };

        struct CachedShader
        {
            u64 Key;
            ImageShaderHandle Pipeline;
        };

        struct ImageResourceState
        {
            ImageTexture Textures[Image::Internal::c_maxImageCount] = {};
            SArray<CachedShader> Shaders = {};
        };

        static_assert(std::is_trivially_destructible_v<ImageResourceState>);

        ImageResourceState* g_imageResources = nullptr;

        void ReleaseTexture(ImageTexture& entry)
        {
            Backend::ReleaseTexture(&entry.Texture);
            entry = {};
        }
    }

    void InitializeImageResources(SArena* permanentArena)
    {
        g_imageResources = SArena_Push<ImageResourceState>(permanentArena);
        g_imageResources->Shaders = SArray_Make<CachedShader>(permanentArena, 4);
    }

    void ReleaseImageResources()
    {
        ClearImageResources();
        g_imageResources = nullptr;
    }

    void ClearImageResources()
    {
        if (!g_imageResources) return;
        for (auto& entry : g_imageResources->Textures) ReleaseTexture(entry);
        auto& shaders = g_imageResources->Shaders;
        for (u32 i = 0; i < shaders.Count; ++i) Backend::ReleaseImageShader(shaders.Data[i].Pipeline);
        SArray_Clear(&shaders);
    }

    ImageShaderHandle GetImageShader(const ImageShader& shader)
    {
        auto& shaders = g_imageResources->Shaders;
        for (u32 i = 0; i < shaders.Count; ++i)
            if (shaders.Data[i].Key == shader.Key) return shaders.Data[i].Pipeline;

        ImageShaderHandle pipeline = Backend::CreateImageShader(shader);
        SArray_Push(&shaders, CachedShader{ shader.Key, pipeline });
        return pipeline;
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

    TextureHandle GetImageTexture(Image::Handle image, u64 revision)
    {
        if (!g_imageResources || !Image::IsValid(image) || image.Index >= Image::Internal::c_maxImageCount)
        {
            return nullptr;
        }

        ImageTexture& entry = g_imageResources->Textures[image.Index];
        if (entry.HandleGeneration != image.Generation) ReleaseTexture(entry);
        else if (entry.LastDrawFrame == g_frameState->FrameCounter) return entry.Texture;

        entry.LastDrawFrame = g_frameState->FrameCounter;
        if (entry.Revision == revision) return entry.Texture;

        bool mipmaps = false;
        const auto view = Image::Internal::AcquirePixels(image, &mipmaps, &entry.Revision);
        if (!view.Data) return nullptr;

        entry.HandleGeneration = image.Generation;
        Image::PlatformError error = {};
        if (!entry.Texture)
        {
            const u32 limit = Backend::MaxImageTextureDimension();
            if (view.Width > limit || view.Height > limit)
            {
                Image::Internal::FinishUpload(image, Image::Error::TextureTooLarge, Backend::ImageTooLargeError());
                Log::Error("Image upload rejected: %ux%u exceeds this device's %u-pixel limit", view.Width, view.Height, limit);
                return nullptr;
            }

            entry.Texture = Backend::CreateImageTexture(view, mipmaps && (view.Width > 1 || view.Height > 1), &error);
        }
        else if (!Backend::UploadImageTexture(entry.Texture, view, &error))
        {
            Backend::ReleaseTexture(&entry.Texture);
        }

        Image::Internal::FinishUpload(image, entry.Texture ? Image::Error::None : Image::Error::UploadFailed, error);
        if (!entry.Texture) Log::Error("Image texture upload failed (code %lld)", (long long)error.Code);
        return entry.Texture;
    }
}
