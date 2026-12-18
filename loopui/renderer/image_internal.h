#pragma once
#include "loopui/renderer/image.h"
#include "loopui/platform/image/codec_internal.h"

namespace Image
{
    void Initialize(SArena* permanentArena);
    void Shutdown();
}

namespace Image::Internal
{
    inline constexpr u32 c_maxImageCount = 4096;

    void BeginShutdown();
    void BindContext(void* owner);
    void ReleaseOwnedBy(void* owner);

    // A non-empty view pins the image until FinishUpload, including on upload failure.
    PixelView AcquirePixels(Image::Handle image, bool* generateMipmaps = nullptr);
    void FinishUpload(Image::Handle image, Image::Error error, Image::PlatformError platform = {});
}
