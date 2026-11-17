#include "loopui/pch.h"
#include "loopui/platform/renderer/image_cache.h"

#include "loopui/platform/logging/logger.h"

namespace Renderer
{
    namespace
    {
        struct ImageTexture
        {
            TextureHandle Texture = nullptr;
            // Zero means unused; otherwise the generation this texture was uploaded
            // for, which is how a recycled slot is detected.
            u32 HandleGeneration = 0;
            // Stops a permanently unusable image retrying every frame. Only meaningful
            // while HandleGeneration still matches.
            u8 UploadFailed : 1 = false;
        };

        struct ImageResourceState
        {
            ImageTexture Textures[Image::Internal::c_maxImageCount] = {};
        };

        static_assert(std::is_trivially_destructible_v<ImageResourceState>);

        ImageResourceState* g_imageResources = nullptr;

        void ReleaseTexture(ImageTexture* texture)
        {
            Backend::DestroyImageTexture(&texture->Texture);
            texture->HandleGeneration = 0;
            texture->UploadFailed = false;
        }
    } // namespace

    void InitializeImageResources(SArena* permanentArena)
    {
        g_imageResources = SArena_PushAndZeroStruct(permanentArena, ImageResourceState);
    }

    void ReleaseImageResources()
    {
        if (!g_imageResources) return;
        for (u32 i = 0; i < Image::Internal::c_maxImageCount; i++)
        {
            ReleaseTexture(&g_imageResources->Textures[i]);
        }
        g_imageResources = nullptr;
    }

    void OnImageDeviceLoss()
    {
        if (!g_imageResources) return;
        for (u32 i = 0; i < Image::Internal::c_maxImageCount; i++)
        {
            ReleaseTexture(&g_imageResources->Textures[i]);
        }
    }

    void CollectReleasedImageResources()
    {
        if (!g_imageResources) return;
        for (u32 index = 0; index < Image::Internal::c_maxImageCount; index++)
        {
            ImageTexture* texture = &g_imageResources->Textures[index];
            if (texture->HandleGeneration == 0) continue;

            Image::Handle handle = { index, texture->HandleGeneration };
            if (!Image::Internal::IsAlive(handle))
            {
                ReleaseTexture(texture);
            }
        }
    }

    TextureHandle GetImageTexture(Image::Handle image, Image::Info* outInfo)
    {
        if (outInfo) *outInfo = {};
        if (!g_imageResources || !Image::IsValid(image) || image.Index >= Image::Internal::c_maxImageCount)
        {
            return nullptr;
        }

        ImageTexture* texture = &g_imageResources->Textures[image.Index];
        // The slot has been recycled by a different image; the old texture is stale.
        if (texture->HandleGeneration != 0 && texture->HandleGeneration != image.Generation)
        {
            ReleaseTexture(texture);
        }

        if (texture->Texture)
        {
            if (outInfo) Image::GetInfo(image, outInfo);
            return texture->Texture;
        }
        if (texture->UploadFailed && texture->HandleGeneration == image.Generation)
        {
            return nullptr;
        }

        Image::Internal::PixelView pixels = {};
        Image::Error acquireError = Image::Error::None;
        Image::PlatformError platformError = {};
        if (!Image::Internal::AcquirePixels(image, &pixels, &acquireError, &platformError))
        {
            return nullptr;
        }

        texture->HandleGeneration = image.Generation;

        const u32 maximumDimension = Backend::MaxImageTextureDimension();
        if (pixels.Width > maximumDimension || pixels.Height > maximumDimension)
        {
            texture->UploadFailed = true;
            Image::Internal::SetRendererError(image, Image::Error::TextureTooLarge, Backend::ImageTooLargeError());
            Image::Internal::ReleasePixels(image, false);
            Log::Error("Image upload rejected: %ux%u exceeds this device's %u-pixel limit", pixels.Width, pixels.Height, maximumDimension);
            return nullptr;
        }

        Image::PlatformError uploadError = {};
        TextureHandle created = Backend::CreateImageTexture(pixels, &uploadError);
        if (!created)
        {
            ReleaseTexture(texture);
            texture->HandleGeneration = image.Generation;
            texture->UploadFailed = true;
            Image::Internal::SetRendererError(image, Image::Error::UploadFailed, uploadError);
            Image::Internal::ReleasePixels(image, false);
            Log::Error("Image texture creation failed (code %lld)", (long long)uploadError.Code);
            return nullptr;
        }

        texture->Texture = created;
        Image::Internal::ReleasePixels(image, pixels.DiscardAfterUpload);
        Image::Internal::SetRendererReady(image);
        if (outInfo)
        {
            outInfo->Width = pixels.Width;
            outInfo->Height = pixels.Height;
            Image::GetInfo(image, outInfo);
        }
        return created;
    }
}
