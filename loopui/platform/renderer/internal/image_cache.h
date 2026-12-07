#pragma once

#include "loopui/core/types/arena.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/renderer/internal/draw_list.h"

namespace Renderer
{
    void InitializeImageResources(SArena* permanentArena);
    void ReleaseImageResources();

    TextureHandle GetImageTexture(Image::Handle image, Image::Info* outInfo);

    void OnImageDeviceLoss();

    // Releases textures whose image has been freed. Once per frame, before recording.
    void CollectReleasedImageResources();

    namespace Backend
    {
        u32 MaxImageTextureDimension();

        TextureHandle CreateImageTexture(const Image::Internal::PixelView& pixels, Image::PlatformError* outError);

        void DestroyImageTexture(TextureHandle* texture);

        Image::PlatformError ImageTooLargeError();
    }
}
