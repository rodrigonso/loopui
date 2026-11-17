#pragma once

// The image cache: which images have a texture, and when to throw one away.
//
// A fixed table indexed by image handle. Slots are matched by generation as well as
// index, so an image freed and another loaded into the same slot cannot inherit the
// old texture. Only creating and destroying a texture is per-platform.

#include "loopui/core/types/arena.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/renderer/draw_list.h"

namespace Renderer
{
    void InitializeImageResources(SArena* permanentArena);
    void ReleaseImageResources();

    // Uploads on first use; nullptr if the image is unknown or cannot be uploaded.
    TextureHandle GetImageTexture(Image::Handle image, Image::Info* outInfo);

    // Drops every texture but keeps the table, so the next draw re-uploads. Only D3D
    // calls this; a Metal device is not lost the way a D3D one is.
    void OnImageDeviceLoss();

    // Releases textures whose image has been freed. Once per frame, before recording.
    void CollectReleasedImageResources();

    namespace Backend
    {
        u32 MaxImageTextureDimension();

        // nullptr on failure, with *outError filled in for the diagnostic.
        TextureHandle CreateImageTexture(const Image::Internal::PixelView& pixels, Image::PlatformError* outError);

        void DestroyImageTexture(TextureHandle* texture);

        Image::PlatformError ImageTooLargeError();
    }
}
