#include "tests/unit/support.h"
#include "loopui/platform/image/image_internal.h"

namespace UnitTests
{
    void Image_DiscardAfterUpload_ReportsLostPixelsOnlyOnce()
    {
        Image::Initialize(g_arena);
        const byte pixel[4] = { 10, 20, 30, 255 };
        Image::Internal::PixelView view = {};
        Image::Error error = Image::Error::None;

        Image::Handle kept = Image::LoadFromPixels(1, 1, 4, pixel, Image::PixelFormat::BGRA8Premultiplied).Image;
        Image::Internal::AcquirePixels(kept, &view, nullptr, nullptr);
        Image::Internal::ReleasePixels(kept, true);
        Expect(Image::Internal::AcquirePixels(kept, &view, nullptr, nullptr), "kept pixels can be uploaded again");
        Image::Internal::ReleasePixels(kept, true);

        Image::LoadOptions options = {};
        options.DiscardPixels = true;
        Image::Handle discarded = Image::LoadFromPixels(1, 1, 4, pixel, Image::PixelFormat::BGRA8Premultiplied, options).Image;
        Image::Internal::AcquirePixels(discarded, &view, nullptr, nullptr);
        Image::Internal::ReleasePixels(discarded, false);
        Expect(Image::Internal::AcquirePixels(discarded, &view, nullptr, nullptr), "failed upload keeps pixels");
        Image::Internal::ReleasePixels(discarded, true);
        Expect(Image::GetStatus(discarded) == Image::Status::Ready, "an uploaded image with discarded pixels is ready");

        const u32 lost = Image::LostCount();
        Expect(!Image::Internal::AcquirePixels(discarded, &view, &error, nullptr) && error == Image::Error::PixelsDiscarded,
            "discarded pixels can't be uploaded again");
        Image::Internal::AcquirePixels(discarded, &view, nullptr, nullptr);
        Expect(Image::GetStatus(discarded) == Image::Status::Lost && Image::LostCount() == lost + 1, "the image turns Lost, counted once");

        Image::Release(&kept);
        Image::Release(&discarded);
    }

    void Image_PngRoundTrip_PreservesTopRowAndValidatesOutputs()
    {
        const u8 pixels[] = { 0, 0, 255, 255, 0, 0, 255, 255, 255, 0, 0, 255, 255, 0, 0, 255 };
        SArena* arena = SArena_Create({ .Name = "image rows" });
        u8* png = nullptr;
        u32 size = 0;
        Image::Pixels decoded = {};
        const bool ok = Image::EncodePng(arena, 2, 2, 8, pixels, Image::PixelFormat::BGRA8Straight, &png, &size)
            && Image::DecodePixels(arena, png, size, &decoded) && decoded.Width == 2 && decoded.Height == 2;
        Expect(ok, "a 2x2 image encodes and decodes");
        if (ok)
        {
            const u8* top = decoded.Data;
            const u8* bottom = decoded.Data + decoded.Stride;
            Expect(top[2] > 200 && top[0] < 50 && bottom[0] > 200 && bottom[2] < 50, "a decoded image's first row is its top row");
        }

        u8* untouchedPng = (u8*)1;
        u32 untouchedSize = 42;
        Expect(!Image::EncodePng(arena, 2, 2, 8, pixels, Image::PixelFormat::BGRA8Straight, nullptr, &untouchedSize) && untouchedSize == 0,
            "EncodePng rejects null outData and zeroes outSize");
        Expect(!Image::EncodePng(arena, 2, 2, 8, pixels, Image::PixelFormat::BGRA8Straight, &untouchedPng, nullptr) && untouchedPng == nullptr,
            "EncodePng rejects null outSize and zeroes outData");
        Expect(!Image::EncodePng(arena, 2, 2, 8, pixels, Image::PixelFormat::BGRA8Straight, nullptr, nullptr),
            "EncodePng rejects both null outputs");
        SArena_Release(arena);
    }
}
