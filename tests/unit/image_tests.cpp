#include "tests/unit/support.h"
#include "loopui/platform/image/image_internal.h"
#include <string.h>

namespace UnitTests
{
    void Image_PixelViews_NormalizeFormatsAndValidateRows()
    {
        Image::Initialize(g_arena);
        using Format = Image::PixelFormat;
        const byte expected[] = { 5, 10, 15, 128, 1, 2, 3, 255 };
        const byte bgra[] = { 10, 20, 30, 128, 99, 99, 99, 99, 1, 2, 3, 255, 0, 0, 0, 0 };
        const byte rgba[] = { 30, 20, 10, 128, 3, 2, 1, 255 };
        const byte premul[] = { 15, 10, 5, 128, 3, 2, 1, 255 };
        const byte padded[] = { 5, 10, 15, 128, 99, 99, 99, 99, 1, 2, 3, 255, 0, 0, 0, 0 };
        const Image::PixelView inputs[] = {
            { 1, 2, 4, expected }, { 1, 2, 8, padded }, { 1, 2, 8, bgra, Format::BGRA8Straight },
            { 1, 2, 4, rgba, Format::RGBA8Straight }, { 1, 2, 4, premul, Format::RGBA8Premultiplied },
        };
        for (const auto& input : inputs)
        {
            auto loaded = Image::LoadFromPixels(input);
            const auto info = Image::GetInfo(loaded.Image);
            Expect(info.Status == Image::Status::Ready && info.Width == 1 && info.Height == 2, "pixel image snapshot has dimensions");
            const auto view = Image::Internal::AcquirePixels(loaded.Image);
            Expect(view.Data && view.Data != input.Data && view.Stride == 4 && view.Format == Format::BGRA8Premultiplied
                && !memcmp(view.Data, expected, sizeof(expected)), "upload owns tightly packed premultiplied BGRA rows");
            if (view.Data) Image::Internal::FinishUpload(loaded.Image, Image::Error::None);
            Image::Release(&loaded.Image);
        }

        const Image::PixelView shortRow = { 2, 1, 4, expected };
        Expect(Image::LoadFromPixels(shortRow).Error == Image::Error::InvalidArgument, "loading rejects a short row");
        byte* png = nullptr;
        u32 size = 0;
        Expect(!Image::EncodePng(g_arena, shortRow, &png, &size), "PNG encoding rejects a short row");
        Expect(Image::LoadFromPixels(inputs[1], { .MaxDecodedBytes = 7 }).Error == Image::Error::DecodedDataTooLarge,
            "the pixel limit applies to packed output");
    }

    void Image_UpdatePixels_ValidatesAndPreservesPinnedData()
    {
        Image::Initialize(g_arena);
        const byte initial[8] = {};
        byte rgba[] = { 30, 20, 10, 128, 99, 99, 99, 99, 3, 2, 1, 255, 0, 0, 0, 0 };
        const Image::PixelView update = { 1, 2, 8, rgba, Image::PixelFormat::RGBA8Straight };
        auto image = Image::LoadFromPixels({ 1, 2, 4, initial }, { .GenerateMipmaps = false }).Image;
        const u64 revision = Image::GetInfo(image).Revision;
        Expect(Image::UpdatePixels(image, { 2, 1, 8, initial }) == Image::Error::InvalidDimensions, "updates cannot reshape the image");
        Expect(Image::UpdatePixels(image, { 1, 2, 3, initial }) == Image::Error::InvalidArgument, "updates validate row length");
        Expect(Image::UpdatePixels(image, { 1, 2, 4, initial, (Image::PixelFormat)255 }) == Image::Error::UnsupportedFormat,
            "updates reject unknown formats");
        const auto pinned = Image::Internal::AcquirePixels(image);
        Expect(Image::UpdatePixels(image, update) == Image::Error::UploadInProgress, "an upload cannot be overwritten");
        Expect(pinned.Data && !memcmp(pinned.Data, initial, sizeof(initial)) && Image::GetInfo(image).Revision == revision,
            "failed updates leave contents and revision unchanged");
        Image::Internal::FinishUpload(image, Image::Error::None);

        Expect(Image::UpdatePixels(image, update) == Image::Error::None, "a completed upload can be updated");
        memset(rgba, 0, sizeof(rgba));
        bool mipmaps = true;
        const auto next = Image::Internal::AcquirePixels(image, &mipmaps);
        const byte expected[] = { 5, 10, 15, 128, 1, 2, 3, 255 };
        Expect(next.Data && next.Data == pinned.Data && !memcmp(next.Data, expected, sizeof(expected)),
            "updates reuse owned memory and normalize padded input immediately");
        Expect(!mipmaps && Image::GetInfo(image).Revision == revision + 1, "an update preserves the mipmap policy");
        Image::Internal::FinishUpload(image, Image::Error::None);
        const auto stale = image;
        Image::Release(&image);
        Expect(Image::UpdatePixels(stale, update) == Image::Error::InvalidArgument, "updates reject a released handle");
    }

    void Image_DiscardAfterUpload_ReportsLostPixelsOnlyOnce()
    {
        Image::Initialize(g_arena);
        const byte pixel[4] = { 10, 20, 30, 255 };

        Image::Handle kept = Image::LoadFromPixels({ 1, 1, 4, pixel, Image::PixelFormat::BGRA8Premultiplied }).Image;
        Expect(Image::Internal::AcquirePixels(kept).Data != nullptr, "pixel-backed image is uploadable");
        Image::Internal::FinishUpload(kept, Image::Error::None);
        Expect(Image::Internal::AcquirePixels(kept).Data != nullptr, "kept pixels can be uploaded again");
        Image::Internal::FinishUpload(kept, Image::Error::None);

        Image::Handle discarded = Image::LoadFromPixels({ 1, 1, 4, pixel, Image::PixelFormat::BGRA8Premultiplied },
            { .DiscardPixels = true }).Image;
        Expect(Image::Internal::AcquirePixels(discarded).Data != nullptr, "discard happens after upload");
        Image::Internal::FinishUpload(discarded, Image::Error::UploadFailed, { S("test"), -1 });
        const auto failed = Image::GetInfo(discarded);
        Expect(failed.Status == Image::Status::UploadFailed && failed.Error == Image::Error::UploadFailed && failed.Platform.Code == -1,
            "failed upload preserves the backend error");
        Expect(Image::Internal::AcquirePixels(discarded).Data != nullptr, "failed upload keeps pixels");
        Image::Internal::FinishUpload(discarded, Image::Error::None);
        const auto ready = Image::GetInfo(discarded);
        Expect(ready.Status == Image::Status::Ready && ready.Error == Image::Error::None && !ready.Platform.Domain,
            "a successful retry clears the backend error");

        const u32 lost = Image::LostCount();
        Expect(!Image::Internal::AcquirePixels(discarded).Data && Image::GetInfo(discarded).Error == Image::Error::PixelsDiscarded,
            "discarded pixels can't be uploaded again");
        Image::Internal::AcquirePixels(discarded);
        Expect(Image::GetInfo(discarded).Status == Image::Status::Lost && Image::LostCount() == lost + 1, "the image turns Lost, counted once");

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
        const Image::PixelView input = { 2, 2, 8, pixels, Image::PixelFormat::BGRA8Straight };
        const bool ok = Image::EncodePng(arena, input, &png, &size)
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
        Expect(!Image::EncodePng(arena, input, nullptr, &untouchedSize) && untouchedSize == 0,
            "EncodePng rejects null outData and zeroes outSize");
        Expect(!Image::EncodePng(arena, input, &untouchedPng, nullptr) && untouchedPng == nullptr,
            "EncodePng rejects null outSize and zeroes outData");
        Expect(!Image::EncodePng(arena, input, nullptr, nullptr),
            "EncodePng rejects both null outputs");
        SArena_Release(arena);
    }
}
