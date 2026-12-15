#pragma once

#include "loopui/core/types/arena.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/renderer/internal/draw_list.h"

namespace Renderer
{
    void InitializeImageResources(SArena* permanentArena);
    void ReleaseImageResources();

    TextureHandle GetImageTexture(Image::Handle image);

    void ClearImageTextures();

    // Releases textures whose image has been freed. Once per frame, before recording.
    void CollectReleasedImageResources();

    namespace Backend
    {
        u32 MaxImageTextureDimension();

        struct ImageAllocation
        {
            TextureHandle Texture = nullptr;
            // Immutable resources require the first upload as part of allocation.
            bool Initialized = false;
        };

        ImageAllocation AllocateImageTexture(const Image::PixelView& initial, bool mipmaps, Image::PlatformError* outError);
        bool UploadImageTexture(TextureHandle texture, const Image::PixelView& pixels, Image::PlatformError* outError);

        Image::PlatformError ImageTooLargeError();
    }
}
