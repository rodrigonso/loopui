#include "tests/unit/support.h"
#include "loopui/core/types/arena_internal.h"
#include "loopui/renderer/image_internal.h"
#include <string.h>
#if S_PLATFORM_WINDOWS
#include "loopui/win32.h"
#include <wincodec.h>
#endif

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
        Image::Shutdown();
    }

    void Image_RegistryGrowth_CommitsOnDemandAndPreservesHandles()
    {
        const u32 live = SArena_LiveCount();
        Image::Initialize(g_arena);
        const byte pixel[] = { 10, 20, 30, 255 };
        const Image::PixelView input = { 1, 1, 4, pixel };
        const auto first = Image::LoadFromPixels(input).Image;
        const auto pinned = Image::Internal::AcquirePixels(first);
        const i64 initial = SArena_TotalCommitted();
        for (u32 i = 1; i < Image::Internal::c_maxImageCount; ++i)
            Expect(Image::LoadFromPixels(input).Succeeded(), "the registry accepts images up to its limit");
        Expect(SArena_TotalCommitted() > initial, "a single image doesn't commit the entire registry");
        Expect(Image::LoadFromPixels(input).Error == Image::Error::CapacityExceeded, "the full registry rejects another image");
        Expect(Image::GetInfo(first).Status == Image::Status::Ready && pinned.Data && !memcmp(pinned.Data, pixel, sizeof(pixel)),
            "growth preserves the first handle and its pinned pixels");
        if (pinned.Data) Image::Internal::FinishUpload(first, Image::Error::None);

        auto released = first;
        Image::Release(&released);
        const auto replacement = Image::LoadFromPixels(input);
        Expect(replacement.Succeeded() && Image::GetInfo(first).Status == Image::Status::Invalid,
            "the full registry reuses a released slot without reviving its old handle");
        Image::Shutdown();
        Expect(SArena_LiveCount() == live, "shutdown releases registry storage");
    }

    void Image_OwnerReleasedDuringUploads_KeepsPixelsUntilLastUpload()
    {
        Image::Initialize(g_arena);
        byte pixel[] = { 10, 20, 30, 255 };
        const Image::PixelView input = { 1, 1, 4, pixel };
        Image::Internal::BindContext(pixel);
        const auto image = Image::LoadFromPixels(input).Image;
        Image::Internal::BindContext(nullptr);
        const auto first = Image::Internal::AcquirePixels(image);
        const auto second = Image::Internal::AcquirePixels(image);
        Image::Internal::ReleaseOwnedBy(pixel);
        Expect(Image::GetInfo(image).Status == Image::Status::Invalid && !Image::Internal::AcquirePixels(image).Data,
            "releasing the owner prevents new uploads");
        if (first.Data) Image::Internal::FinishUpload(image, Image::Error::None);
        Expect(second.Data && !memcmp(second.Data, pixel, sizeof(pixel)), "the second upload still owns its view");
        if (second.Data) Image::Internal::FinishUpload(image, Image::Error::UploadFailed);

        auto replacement = Image::LoadFromPixels(input).Image;
        Expect(Image::GetInfo(replacement).Status == Image::Status::Ready && Image::GetInfo(image).Status == Image::Status::Invalid,
            "a replacement image inherits neither the failed upload nor the stale handle");
        Image::Release(&replacement);
        Image::Shutdown();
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
        Image::Shutdown();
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

    struct ByteWriter
    {
        byte Data[4096] = {};
        u32 Count = 0;

        void Add(const void* bytes, u32 count)
        {
            S_FAIL_IF(count > sizeof(Data) - Count);
            memcpy(Data + Count, bytes, count);
            Count += count;
        }

        void Add8(u32 value)
        {
            const byte bytes[] = { (byte)value };
            Add(bytes, sizeof(bytes));
        }

        void Add16(u32 value)
        {
            Add8(value >> 8);
            Add8(value);
        }

        void Add32(u32 value)
        {
            Add16(value >> 16);
            Add16(value);
        }

        void Set32(u32 offset, u32 value)
        {
            for (u32 i = 0; i < 4; ++i) Data[offset + i] = (byte)(value >> (24 - i * 8));
        }
    };

    static ByteWriter ProfileText(const char* type)
    {
        ByteWriter text;
        text.Add(type, 4);
        text.Add32(0);
        if (!strcmp(type, "desc"))
        {
            text.Add32(5);
            text.Add("test", 5);
            text.Count += 78;
        }
        else text.Add("none", 5);
        return text;
    }

    static ByteWriter ProfileXyz(u32 x, u32 y, u32 z)
    {
        ByteWriter xyz;
        xyz.Add("XYZ ", 4);
        xyz.Add32(0);
        xyz.Add32(x);
        xyz.Add32(y);
        xyz.Add32(z);
        return xyz;
    }

    static ByteWriter ProfileLinearCurve()
    {
        ByteWriter curve;
        curve.Add("curv", 4);
        curve.Add32(0);
        curve.Add32(1);
        curve.Add16(0x100);
        return curve;
    }

    static void AddProfileTag(ByteWriter* profile, const char* name, const ByteWriter& tag)
    {
        const u32 index = profile->Data[131]++;
        memcpy(profile->Data + 132 + index * 12, name, 4);
        profile->Set32(136 + index * 12, profile->Count);
        profile->Set32(140 + index * 12, tag.Count);
        profile->Add(tag.Data, tag.Count);
        while (profile->Count % 4) profile->Add8(0);
        profile->Set32(0, profile->Count);
    }

    static ByteWriter StartProfile(const char* deviceClass, const char* space, const char* connection, u32 tagCapacity)
    {
        ByteWriter profile;
        profile.Count = 132 + tagCapacity * 12;
        profile.Set32(8, 0x02100000);
        memcpy(profile.Data + 12, deviceClass, 4);
        memcpy(profile.Data + 16, space, 4);
        memcpy(profile.Data + 20, connection, 4);
        profile.Set32(24, 0x07E80001);
        profile.Set32(28, 0x00010000);
        memcpy(profile.Data + 36, "acsp", 4);
        profile.Set32(68, 0xF6D6);
        profile.Set32(72, 0x10000);
        profile.Set32(76, 0xD32D);
        AddProfileTag(&profile, "desc", ProfileText("desc"));
        AddProfileTag(&profile, "cprt", ProfileText("text"));
        AddProfileTag(&profile, "wtpt", ProfileXyz(0xF6D6, 0x10000, 0xD32D));
        return profile;
    }

    static ByteWriter SwappedLinearRgbProfile()
    {
        ByteWriter profile = StartProfile("mntr", "RGB ", "XYZ ", 9);
        AddProfileTag(&profile, "rXYZ", ProfileXyz(25236, 46981, 6364));
        AddProfileTag(&profile, "gXYZ", ProfileXyz(28579, 14582, 913));
        AddProfileTag(&profile, "bXYZ", ProfileXyz(9377, 3973, 46804));
        AddProfileTag(&profile, "rTRC", ProfileLinearCurve());
        AddProfileTag(&profile, "gTRC", ProfileLinearCurve());
        AddProfileTag(&profile, "bTRC", ProfileLinearCurve());
        return profile;
    }

    static void AddPngChunk(ByteWriter* png, const char* type, const ByteWriter& chunk)
    {
        png->Add32(chunk.Count);
        const u32 start = png->Count;
        png->Add(type, 4);
        png->Add(chunk.Data, chunk.Count);
        u32 crc = 0xFFFFFFFFu;
        for (u32 i = start; i < png->Count; ++i)
        {
            crc ^= png->Data[i];
            for (u32 bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320u : 0);
        }
        png->Add32(~crc);
    }

    static void AddStoredZlib(ByteWriter* out, const void* bytes, u32 count)
    {
        const byte header[] = { 0x78, 1, 1, (byte)count, (byte)(count >> 8), (byte)~count, (byte)(~count >> 8) };
        out->Add(header, sizeof(header));
        out->Add(bytes, count);
        u32 a = 1;
        u32 b = 0;
        for (u32 i = 0; i < count; ++i)
        {
            a = (a + static_cast<const byte*>(bytes)[i]) % 65521;
            b = (b + a) % 65521;
        }
        out->Add32(b << 16 | a);
    }

    constexpr byte c_palette[] = { 255, 0, 0, 0, 128, 0, 0, 0, 255, 255, 0, 0 };
    constexpr byte c_paletteAlpha[] = { 255, 255, 255, 128 };

    template <size_t N>
    static ByteWriter MakePng(u32 width, u32 depth, u32 colorType, const byte (&row)[N], const ByteWriter& profile)
    {
        ByteWriter png;
        png.Add("\x89PNG\r\n\x1A\n", 8);
        ByteWriter header;
        header.Add32(width);
        header.Add32(1);
        header.Add8(depth);
        header.Add8(colorType);
        header.Add8(0);
        header.Add16(0);
        AddPngChunk(&png, "IHDR", header);

        ByteWriter color;
        color.Add("test\0", 6);
        AddStoredZlib(&color, profile.Data, profile.Count);
        AddPngChunk(&png, "iCCP", color);
        if (colorType == 3)
        {
            ByteWriter palette;
            palette.Add(c_palette, sizeof(c_palette));
            AddPngChunk(&png, "PLTE", palette);
            ByteWriter alpha;
            alpha.Add(c_paletteAlpha, sizeof(c_paletteAlpha));
            AddPngChunk(&png, "tRNS", alpha);
        }

        byte filtered[N + 1] = {};
        memcpy(filtered + 1, row, N);
        ByteWriter data;
        AddStoredZlib(&data, filtered, sizeof(filtered));
        AddPngChunk(&png, "IDAT", data);
        AddPngChunk(&png, "IEND", {});
        return png;
    }

    template <size_t N>
    static void ExpectDecodes(const ByteWriter& encoded, const byte (&expected)[N], const char* what, i32 tolerance = 3)
    {
        Image::Initialize(g_arena);
        const auto loaded = Image::LoadFromMemory(encoded.Data, encoded.Count);
        const auto view = Image::Internal::AcquirePixels(loaded.Image);
        bool matches = view.Data && view.Width * 4 >= N;
        for (size_t i = 0; matches && i < N; ++i)
        {
            const i32 difference = (i32)static_cast<const byte*>(view.Data)[i] - expected[i];
            matches = difference >= -tolerance && difference <= tolerance;
        }
        if (!Expect(matches, what))
        {
            printf("  error %u, platform 0x%08X, BGRA", (u32)loaded.Error, (u32)loaded.Platform.Code);
            for (size_t i = 0; view.Data && i < N && i < view.Width * 4; ++i)
                printf(" %u", static_cast<const byte*>(view.Data)[i]);
            printf("\n");
        }
        if (view.Data) Image::Internal::FinishUpload(loaded.Image, Image::Error::None);
        Image::Shutdown();
    }

    void Image_PngPaletteProfile_ManagesColorAndKeepsTransparency()
    {
        const ByteWriter profile = SwappedLinearRgbProfile();
        const byte expected[] = { 0, 255, 0, 255, 0, 0, 188, 255, 255, 0, 0, 255, 0, 128, 0, 128 };
        const byte bytes[] = { 0, 1, 2, 3 };
        const byte packed[] = { 0x1B };
        ExpectDecodes(MakePng(4, 8, 3, bytes, profile), expected, "an 8-bit palette follows its profile and keeps its alpha");
        ExpectDecodes(MakePng(4, 2, 3, packed, profile), expected, "a 2-bit palette follows its profile and keeps its alpha");
    }

    void Image_Png16BitRgbProfile_ManagesColor()
    {
        const byte row[] = { 255, 255, 0, 0, 0, 0, 0, 0, 128, 128, 0, 0 };
        const byte expected[] = { 0, 255, 0, 255, 0, 0, 188, 255 };
        ExpectDecodes(MakePng(2, 16, 2, row, SwappedLinearRgbProfile()), expected, "16-bit RGB follows its profile");
    }

#if S_PLATFORM_WINDOWS
    static ByteWriter LinearGrayProfile()
    {
        ByteWriter profile = StartProfile("mntr", "GRAY", "XYZ ", 4);
        AddProfileTag(&profile, "kTRC", ProfileLinearCurve());
        return profile;
    }

    static ByteWriter CyanIsRedCmykProfile()
    {
        ByteWriter table;
        table.Add("mft1", 4);
        table.Add32(0);
        const byte shape[] = { 4, 3, 2, 0 };
        table.Add(shape, sizeof(shape));
        for (u32 i = 0; i < 9; ++i) table.Add32(i % 4 ? 0 : 0x10000);
        for (u32 i = 0; i < 4 * 256; ++i) table.Add8(i);
        for (u32 i = 0; i < 16; ++i)
        {
            const bool cyan = (i & 8) != 0;
            const bool black = (i & 1) != 0;
            const byte paper[] = { 255, 128, 128 };
            const byte red[] = { 138, 209, 198 };
            const byte ink[] = { 0, 128, 128 };
            table.Add(black ? ink : cyan ? red : paper, 3);
        }
        for (u32 i = 0; i < 3 * 256; ++i) table.Add8(i);
        ByteWriter profile = StartProfile("scnr", "CMYK", "Lab ", 4);
        AddProfileTag(&profile, "A2B0", table);
        return profile;
    }

    static ByteWriter MalformedProfile()
    {
        ByteWriter profile;
        for (u32 i = 0; i < 200; ++i) profile.Add8(0x5A);
        return profile;
    }

    static ByteWriter ProfileWithoutPrimaries() { return StartProfile("mntr", "RGB ", "XYZ ", 3); }

    template <size_t N>
    static ByteWriter MakeWithWic(const GUID& container, const GUID& format, const byte (&pixel)[N], const ByteWriter& profile)
    {
        constexpr u32 c_size = 8;
        byte pixels[c_size * c_size * N];
        for (size_t i = 0; i < sizeof(pixels); ++i) pixels[i] = pixel[i % N];

        Win32::ComApartment apartment;
        Win32::ComObject<IWICImagingFactory> factory;
        Win32::ComObject<IStream> stream;
        Win32::ComObject<IWICBitmapEncoder> encoder;
        Win32::ComObject<IWICBitmapFrameEncode> frame;
        Win32::ComObject<IWICColorContext> color;
        WICPixelFormatGUID target = format;
        IWICColorContext* colors[1] = {};
        HRESULT hr = ::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.Out()));
        if (SUCCEEDED(hr)) hr = ::CreateStreamOnHGlobal(nullptr, TRUE, stream.Out());
        if (SUCCEEDED(hr)) hr = factory->CreateEncoder(container, nullptr, encoder.Out());
        if (SUCCEEDED(hr)) hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
        if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(frame.Out(), nullptr);
        if (SUCCEEDED(hr)) hr = frame->Initialize(nullptr);
        if (SUCCEEDED(hr)) hr = frame->SetSize(c_size, c_size);
        if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&target);
        if (SUCCEEDED(hr)) hr = factory->CreateColorContext(color.Out());
        if (SUCCEEDED(hr)) hr = color->InitializeFromMemory(profile.Data, profile.Count);
        colors[0] = color.Get();
        if (SUCCEEDED(hr)) hr = frame->SetColorContexts(1, colors);
        if (SUCCEEDED(hr)) hr = frame->WritePixels(c_size, c_size * N, sizeof(pixels), pixels);
        if (SUCCEEDED(hr)) hr = frame->Commit();
        if (SUCCEEDED(hr)) hr = encoder->Commit();

        ByteWriter encoded;
        ULONG read = 0;
        const LARGE_INTEGER start = {};
        if (SUCCEEDED(hr)) hr = stream->Seek(start, STREAM_SEEK_SET, nullptr);
        if (SUCCEEDED(hr)) hr = stream->Read(encoded.Data, sizeof(encoded.Data), &read);
        Expect(SUCCEEDED(hr) && ::IsEqualGUID(target, format) && read < sizeof(encoded.Data), "WIC encodes the test image");
        encoded.Count = read;
        return encoded;
    }

    void Image_GrayProfile_ManagesEveryBitDepth()
    {
        const ByteWriter profile = LinearGrayProfile();
        const byte bits1[] = { 0x40 };
        const byte bits2[] = { 0x60 };
        const byte bits4[] = { 0x8F };
        const byte bits8[] = { 128, 255 };
        const byte bits16[] = { 128, 128, 255, 255 };
        const byte expected1[] = { 0, 0, 0, 255, 255, 255, 255, 255 };
        const byte expected2[] = { 156, 156, 156, 255, 213, 213, 213, 255 };
        const byte expected4[] = { 193, 193, 193, 255, 255, 255, 255, 255 };
        const byte expected8[] = { 188, 188, 188, 255, 255, 255, 255, 255 };
        ExpectDecodes(MakePng(2, 1, 0, bits1, profile), expected1, "1-bit greyscale loads with its profile");
        ExpectDecodes(MakePng(2, 2, 0, bits2, profile), expected2, "2-bit greyscale follows its profile");
        ExpectDecodes(MakePng(2, 4, 0, bits4, profile), expected4, "4-bit greyscale follows its profile");
        ExpectDecodes(MakePng(2, 8, 0, bits8, profile), expected8, "8-bit greyscale follows its profile");
        ExpectDecodes(MakePng(2, 16, 0, bits16, profile), expected8, "16-bit greyscale follows its profile");
    }

    void Image_UnusableProfile_DecodesWithoutColorManagement()
    {
        const byte rgb[] = { 255, 0, 0, 0, 128, 0 };
        const byte rgb16[] = { 255, 255, 0, 0, 0, 0, 0, 0, 128, 128, 0, 0 };
        const byte palette[] = { 0, 1, 2, 3 };
        const byte gray[] = { 128, 255 };
        const byte grayAlpha[] = { 128, 255, 128, 128 };
        const byte expectedRgb[] = { 0, 0, 255, 255, 0, 128, 0, 255 };
        const byte expectedPalette[] = { 0, 0, 255, 255, 0, 128, 0, 255, 255, 0, 0, 255, 0, 0, 128, 128 };
        const byte expectedGray[] = { 128, 128, 128, 255, 255, 255, 255, 255 };
        const byte expectedGrayAlpha[] = { 128, 128, 128, 255, 64, 64, 64, 128 };
        const ByteWriter malformed = MalformedProfile();
        const ByteWriter incomplete = ProfileWithoutPrimaries();
        const ByteWriter grayProfile = LinearGrayProfile();
        const ByteWriter rgbProfile = SwappedLinearRgbProfile();
        ExpectDecodes(MakePng(2, 8, 2, rgb, malformed), expectedRgb, "RGB keeps its own colours with a malformed profile");
        ExpectDecodes(MakePng(2, 8, 2, rgb, incomplete), expectedRgb, "RGB keeps its own colours with an incomplete profile");
        ExpectDecodes(MakePng(2, 8, 2, rgb, grayProfile), expectedRgb, "RGB ignores a greyscale profile");
        ExpectDecodes(MakePng(2, 16, 2, rgb16, malformed), expectedRgb, "16-bit RGB keeps its own colours with a malformed profile");
        ExpectDecodes(MakePng(4, 8, 3, palette, malformed), expectedPalette, "a palette keeps its colours and alpha with a malformed profile");
        ExpectDecodes(MakePng(2, 8, 0, gray, rgbProfile), expectedGray, "greyscale ignores an RGB profile");
        ExpectDecodes(MakePng(2, 8, 4, grayAlpha, grayProfile), expectedGrayAlpha, "greyscale with alpha loads and keeps its alpha");
    }

    void Image_JpegProfile_ManagesColorOrIgnoresUnusableProfile()
    {
        const byte red[] = { 0, 0, 255 };
        const byte gray[] = { 128 };
        const byte cyan[] = { 255, 0, 0, 0 };
        const byte expectedRed[] = { 0, 0, 255, 255 };
        const byte expectedGreen[] = { 0, 255, 0, 255 };
        const byte expectedGray[] = { 128, 128, 128, 255 };
        const byte expectedManagedGray[] = { 188, 188, 188, 255 };
        const byte expectedCyan[] = { 214, 158, 0, 255 };
        const ByteWriter malformed = MalformedProfile();
        const ByteWriter rgbProfile = SwappedLinearRgbProfile();
        const auto jpeg = [](const GUID& format, const auto& pixel, const ByteWriter& profile)
        {
            return MakeWithWic(GUID_ContainerFormatJpeg, format, pixel, profile);
        };
        ExpectDecodes(jpeg(GUID_WICPixelFormat24bppBGR, red, rgbProfile), expectedGreen, "an RGB JPEG follows its profile");
        ExpectDecodes(jpeg(GUID_WICPixelFormat24bppBGR, red, malformed), expectedRed, "an RGB JPEG loads with a malformed profile");
        ExpectDecodes(jpeg(GUID_WICPixelFormat8bppGray, gray, LinearGrayProfile()), expectedManagedGray,
            "a greyscale JPEG follows its profile");
        ExpectDecodes(jpeg(GUID_WICPixelFormat8bppGray, gray, rgbProfile), expectedGray, "a greyscale JPEG ignores an RGB profile");
        ExpectDecodes(jpeg(GUID_WICPixelFormat32bppCMYK, cyan, CyanIsRedCmykProfile()), expectedRed, "a CMYK JPEG follows its profile");

        const ByteWriter malformedCmyk = jpeg(GUID_WICPixelFormat32bppCMYK, cyan, malformed);
        ExpectDecodes(malformedCmyk, expectedCyan, "a CMYK JPEG loads with a malformed profile", 40);
        ExpectDecodes(jpeg(GUID_WICPixelFormat32bppCMYK, cyan, rgbProfile), expectedCyan, "a CMYK JPEG ignores an RGB profile", 40);

        const SArenaTemp scratch = SArena_BeginScratch();
        Image::Pixels pixels = {};
        Expect(Image::DecodePixels(scratch.Arena, malformedCmyk.Data, malformedCmyk.Count, &pixels) && pixels.Width == 8,
            "a CMYK JPEG with a malformed profile decodes with colour management off");
        SArena_EndScratch(scratch);
    }

    void Image_UnusableProfile_StillReportsDecodeFailures()
    {
        const byte red[] = { 0, 0, 255 };
        const ByteWriter profiles[] = { SwappedLinearRgbProfile(), MalformedProfile() };
        Image::Initialize(g_arena);
        for (const ByteWriter& profile : profiles)
        {
            ByteWriter tiff = MakeWithWic(GUID_ContainerFormatTiff, GUID_WICPixelFormat24bppBGR, red, profile);
            auto intact = Image::LoadFromMemory(tiff.Data, tiff.Count);
            Expect(intact.Succeeded(), "the intact TIFF loads");
            Image::Release(&intact.Image);
            Expect(Image::LoadFromMemory(tiff.Data, tiff.Count, { .Decode = { .MaxDecodedBytes = 255 } }).Error
                == Image::Error::DecodedDataTooLarge, "the size limit applies whatever the profile");

            u32 directory = 0;
            memcpy(&directory, tiff.Data + 4, sizeof(directory));
            u16 entries = 0;
            if (Expect(directory <= tiff.Count - sizeof(entries), "the TIFF directory is in the file"))
                memcpy(&entries, tiff.Data + directory, sizeof(entries));
            bool moved = false;
            for (u32 i = 0; i < entries; ++i)
            {
                constexpr u16 c_stripOffsets = 273;
                byte* entry = tiff.Data + directory + 2 + i * 12;
                if (memcmp(entry, &c_stripOffsets, sizeof(c_stripOffsets))) continue;
                const u32 outside = 0x7FFFFFF0;
                memcpy(entry + 8, &outside, sizeof(outside));
                moved = true;
            }
            Expect(moved, "the TIFF has a strip to lose");
            const auto broken = Image::LoadFromMemory(tiff.Data, tiff.Count);
            Expect(!broken.Succeeded() && broken.Error == Image::Error::DecodeFailed && broken.Platform.Code < 0,
                "missing pixel data fails whatever the profile");
        }
        Image::Shutdown();
    }
#endif
}
