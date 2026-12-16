#pragma once

#include "loopui/core/types/arena.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/renderer/internal/draw_list.h"

namespace Renderer
{
    using ImageShaderHandle = void*;

    void InitializeImageResources(SArena* permanentArena);
    void ClearImageResources();
    void ReleaseImageResources();

    TextureHandle GetImageTexture(Image::Handle image, u64 revision);
    ImageShaderHandle GetImageShader(const ImageShader& shader);

    // Releases textures whose image has been freed. Once per frame, before recording.
    void CollectReleasedImageResources();

    namespace Backend
    {
        u32 MaxImageTextureDimension();

        TextureHandle CreateImageTexture(const Image::PixelView& pixels, bool mipmaps, Image::PlatformError* outError);
        bool UploadImageTexture(TextureHandle texture, const Image::PixelView& pixels, Image::PlatformError* outError);
        ImageShaderHandle CreateImageShader(const ImageShader& shader);
        void ReleaseImageShader(ImageShaderHandle shader);

        Image::PlatformError ImageTooLargeError();
    }
}
