#pragma once

#include "loopui/core/types/arena.h"
#include "loopui/renderer/image.h"
#include "loopui/renderer/internal/draw_list.h"

namespace Renderer
{
    void InitializeImageResources(SArena* permanentArena);
    void ReleaseImageResources();

    TextureHandle GetImageTexture(Image::Handle image);

    void ClearImageTextures();

    void CollectReleasedImageResources();

    namespace Backend
    {
        u32 MaxImageTextureDimension();

        struct ImageAllocation
        {
            TextureHandle Texture = nullptr;
            bool Initialized = false;
        };

        ImageAllocation AllocateImageTexture(const Image::PixelView& initial, bool mipmaps, Image::PlatformError* outError);
        bool UploadImageTexture(TextureHandle texture, const Image::PixelView& pixels, Image::PlatformError* outError);

        Image::PlatformError ImageTooLargeError();
    }
}
