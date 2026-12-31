#include "loopui/pch_platform.h"
#include "loopui/platform/image/codec.h"
#include "loopui/platform/image/codec_internal.h"
#include <wincodec.h>

namespace Image
{
    namespace
    {
        using namespace Internal;
        using Win32::ComApartment;
        using Win32::ComObject;

        u16 ReadExifOrientation(IWICBitmapFrameDecode* frame)
        {
            ComObject<IWICMetadataQueryReader> reader;
            HRESULT hr = frame->GetMetadataQueryReader(reader.Out());
            if (FAILED(hr)) return 1;

            static const SChar* queries[] = {
                S("/app1/ifd/{ushort=274}"),
                S("/ifd/{ushort=274}"),
            };

            for (u32 i = 0; i < ARRAYSIZE(queries); i++)
            {
                PROPVARIANT value;
                ::PropVariantInit(&value);
                hr = reader->GetMetadataByName(ToWide(queries[i]), &value);
                if (SUCCEEDED(hr))
                {
                    u16 orientation = 1;
                    if (value.vt == VT_UI2) orientation = value.uiVal;
                    else if (value.vt == VT_UI4) orientation = (u16)value.ulVal;
                    ::PropVariantClear(&value);
                    if (orientation >= 1 && orientation <= 8) return orientation;
                }
                else
                {
                    ::PropVariantClear(&value);
                }
            }

            return 1;
        }

        HRESULT CreateFactory(IWICImagingFactory** outFactory)
        {
            HRESULT hr = ::CoCreateInstance(CLSID_WICImagingFactory2, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(outFactory));
            if (SUCCEEDED(hr)) return hr;

            return ::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(outFactory));
        }

        HRESULT SelectFrameIndex(IWICBitmapDecoder* decoder, const WICPixelFormatGUID& containerFormat, u32* outFrameIndex)
        {
            *outFrameIndex = 0;
            if (!::IsEqualGUID(containerFormat, GUID_ContainerFormatIco)) return S_OK;

            UINT frameCount = 0;
            HRESULT hr = decoder->GetFrameCount(&frameCount);
            if (FAILED(hr)) return hr;
            if (frameCount == 0) return WINCODEC_ERR_FRAMEMISSING;

            u64 bestArea = 0;
            u32 bestIndex = 0;
            for (UINT i = 0; i < frameCount; i++)
            {
                ComObject<IWICBitmapFrameDecode> candidate;
                hr = decoder->GetFrame(i, candidate.Out());
                if (FAILED(hr)) return hr;

                UINT width = 0;
                UINT height = 0;
                hr = candidate->GetSize(&width, &height);
                if (FAILED(hr)) return hr;
                if (width == 0 || height == 0 || width > c_maxImageDimension || height > c_maxImageDimension)
                {
                    continue;
                }

                u64 area = (u64)width * (u64)height;
                if (area > bestArea)
                {
                    bestArea = area;
                    bestIndex = i;
                }
            }

            if (bestArea == 0) return WINCODEC_ERR_BADIMAGE;
            *outFrameIndex = bestIndex;
            return S_OK;
        }

        bool IsSupportedContainer(const GUID& containerFormat)
        {
            return ::IsEqualGUID(containerFormat, GUID_ContainerFormatBmp) || ::IsEqualGUID(containerFormat, GUID_ContainerFormatGif)
                   || ::IsEqualGUID(containerFormat, GUID_ContainerFormatIco) || ::IsEqualGUID(containerFormat, GUID_ContainerFormatJpeg)
                   || ::IsEqualGUID(containerFormat, GUID_ContainerFormatPng) || ::IsEqualGUID(containerFormat, GUID_ContainerFormatTiff);
        }

        bool IsOutOfMemory(HRESULT hr) { return hr == E_OUTOFMEMORY || hr == HRESULT_FROM_WIN32(ERROR_NOT_ENOUGH_MEMORY); }

        struct ColorPipeline
        {
            ComObject<IWICColorContext> Source;
            ComObject<IWICColorContext> Destination;
            ComObject<IWICFormatConverter> Converter;
            ComObject<IWICColorTransform> Transform;
        };

        WICPixelFormatGUID ColorTransformInputFormat(const WICPixelFormatGUID& format)
        {
            struct Conversion
            {
                const WICPixelFormatGUID& From;
                const WICPixelFormatGUID& To;
            };
            const Conversion conversions[] = {
                { GUID_WICPixelFormat1bppIndexed, GUID_WICPixelFormat32bppBGRA },
                { GUID_WICPixelFormat2bppIndexed, GUID_WICPixelFormat32bppBGRA },
                { GUID_WICPixelFormat4bppIndexed, GUID_WICPixelFormat32bppBGRA },
                { GUID_WICPixelFormat8bppIndexed, GUID_WICPixelFormat32bppBGRA },
                { GUID_WICPixelFormatBlackWhite, GUID_WICPixelFormat8bppGray },
                { GUID_WICPixelFormat2bppGray, GUID_WICPixelFormat8bppGray },
                { GUID_WICPixelFormat4bppGray, GUID_WICPixelFormat8bppGray },
                { GUID_WICPixelFormat48bppRGB, GUID_WICPixelFormat48bppBGR },
            };
            for (const Conversion& conversion : conversions)
            {
                if (::IsEqualGUID(format, conversion.From)) return conversion.To;
            }
            return format;
        }

        HRESULT InitializeConverter(IWICFormatConverter* converter, IWICBitmapSource* source, const WICPixelFormatGUID& format)
        {
            return converter->Initialize(source, format, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
        }

        HRESULT ConfigureColorSource(IWICImagingFactory* factory, IWICBitmapFrameDecode* frame, ColorPipeline* color,
            IWICBitmapSource** outSource)
        {
            *outSource = frame;

            UINT contextCount = 0;
            HRESULT hr = frame->GetColorContexts(0, nullptr, &contextCount);
            if (IsOutOfMemory(hr)) return hr;
            if (FAILED(hr) || contextCount == 0) return S_OK;

            WICPixelFormatGUID frameFormat = {};
            hr = frame->GetPixelFormat(&frameFormat);
            if (SUCCEEDED(hr)) hr = factory->CreateColorContext(color->Source.Out());
            if (SUCCEEDED(hr)) hr = factory->CreateColorContext(color->Destination.Out());
            if (SUCCEEDED(hr)) hr = color->Destination->InitializeFromExifColorSpace(1);
            if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(color->Converter.Out());
            if (SUCCEEDED(hr)) hr = factory->CreateColorTransformer(color->Transform.Out());
            if (FAILED(hr)) return hr;

            IWICColorContext* context = color->Source.Get();
            UINT actualCount = 0;
            hr = frame->GetColorContexts(1, &context, &actualCount);
            if (SUCCEEDED(hr) && actualCount == 0) return S_OK;

            IWICBitmapSource* input = frame;
            const WICPixelFormatGUID inputFormat = ColorTransformInputFormat(frameFormat);
            if (SUCCEEDED(hr) && !::IsEqualGUID(inputFormat, frameFormat))
            {
                hr = InitializeConverter(color->Converter.Get(), frame, inputFormat);
                input = color->Converter.Get();
            }

            if (SUCCEEDED(hr))
            {
                hr = color->Transform->Initialize(input, context, color->Destination.Get(), GUID_WICPixelFormat32bppBGRA);
            }

            if (IsOutOfMemory(hr)) return hr;
            if (SUCCEEDED(hr)) *outSource = color->Transform.Get();
            return S_OK;
        }

        bool DecodeEncoded(const byte* encodedBytes, u32 encodedByteCount, const Image::DecodeOptions& options, Pixels* outImage,
            Image::Error* outError, HRESULT* outNativeError)
        {
            *outImage = {};
            *outError = Image::Error::None;
            *outNativeError = S_OK;

            if (!encodedBytes || encodedByteCount == 0)
            {
                *outError = Image::Error::InvalidArgument;
                *outNativeError = E_INVALIDARG;
                return false;
            }

            if (encodedByteCount > MaxEncodedBytes(options))
            {
                *outError = Image::Error::EncodedDataTooLarge;
                *outNativeError = HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
                return false;
            }

            ComApartment apartment;
            if (!apartment.Ready)
            {
                *outError = Image::Error::DecodeFailed;
                *outNativeError = apartment.Result;
                return false;
            }

            ComObject<IWICImagingFactory> factory;
            HRESULT hr = CreateFactory(factory.Out());
            if (FAILED(hr))
            {
                *outError = Image::Error::DecodeFailed;
                *outNativeError = hr;
                return false;
            }

            ComObject<IWICStream> stream;
            hr = factory->CreateStream(stream.Out());
            if (SUCCEEDED(hr))
            {
                hr = stream->InitializeFromMemory((BYTE*)encodedBytes, encodedByteCount);
            }

            if (FAILED(hr))
            {
                *outError = Image::Error::DecodeFailed;
                *outNativeError = hr;
                return false;
            }

            ComObject<IWICBitmapDecoder> decoder;
            hr = factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.Out());
            if (FAILED(hr))
            {
                *outError = hr == WINCODEC_ERR_COMPONENTNOTFOUND ? Image::Error::UnsupportedFormat : Image::Error::DecodeFailed;
                *outNativeError = hr;
                return false;
            }

            WICPixelFormatGUID containerFormat = {};
            hr = decoder->GetContainerFormat(&containerFormat);
            if (FAILED(hr))
            {
                *outError = Image::Error::DecodeFailed;
                *outNativeError = hr;
                return false;
            }

            if (!IsSupportedContainer(containerFormat))
            {
                *outError = Image::Error::UnsupportedFormat;
                *outNativeError = WINCODEC_ERR_COMPONENTNOTFOUND;
                return false;
            }

            u32 frameIndex = 0;
            hr = SelectFrameIndex(decoder.Get(), containerFormat, &frameIndex);
            if (FAILED(hr))
            {
                *outError = Image::Error::DecodeFailed;
                *outNativeError = hr;
                return false;
            }

            ComObject<IWICBitmapFrameDecode> frame;
            hr = decoder->GetFrame(frameIndex, frame.Out());
            if (FAILED(hr))
            {
                *outError = Image::Error::DecodeFailed;
                *outNativeError = hr;
                return false;
            }

            UINT sourceWidth = 0;
            UINT sourceHeight = 0;
            hr = frame->GetSize(&sourceWidth, &sourceHeight);
            if (FAILED(hr))
            {
                *outError = Image::Error::DecodeFailed;
                *outNativeError = hr;
                return false;
            }

            u32 stride = 0;
            u32 byteCount = 0;
            if (!ValidateDimensions(sourceWidth, sourceHeight, options.MaxDecodedBytes, &stride, &byteCount, outError))
            {
                *outNativeError = E_INVALIDARG;
                return false;
            }

            IWICBitmapSource* source = frame.Get();
            ColorPipeline color;
            if (options.ManageColor)
            {
                hr = ConfigureColorSource(factory.Get(), frame.Get(), &color, &source);
                if (FAILED(hr))
                {
                    *outError = Image::Error::ColorProfileFailed;
                    *outNativeError = hr;
                    return false;
                }
            }

            ComObject<IWICBitmap> profileFree;
            ComObject<IWICFormatConverter> converter;
            hr = factory->CreateFormatConverter(converter.Out());
            if (SUCCEEDED(hr))
            {
                hr = InitializeConverter(converter.Get(), source, GUID_WICPixelFormat32bppPBGRA);
                if (FAILED(hr) && !IsOutOfMemory(hr) && source == frame.Get())
                {
                    hr = factory->CreateBitmapFromSource(source, WICBitmapCacheOnLoad, profileFree.Out());
                    if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(converter.Out());
                    if (SUCCEEDED(hr)) hr = InitializeConverter(converter.Get(), profileFree.Get(), GUID_WICPixelFormat32bppPBGRA);
                }
            }

            if (FAILED(hr))
            {
                *outError = Image::Error::DecodeFailed;
                *outNativeError = hr;
                return false;
            }

            byte* pixels = AllocateBuffer(byteCount);
            if (!pixels)
            {
                *outError = Image::Error::OutOfMemory;
                *outNativeError = E_OUTOFMEMORY;
                return false;
            }

            hr = converter->CopyPixels(nullptr, stride, byteCount, pixels);
            if (FAILED(hr))
            {
                FreeBuffer(pixels);
                *outError = Image::Error::DecodeFailed;
                *outNativeError = hr;
                return false;
            }

            u32 orientedWidth = sourceWidth;
            u32 orientedHeight = sourceHeight;
            u16 orientation = options.ApplyOrientation ? ReadExifOrientation(frame.Get()) : 1;
            if (!ApplyOrientation(&pixels, &orientedWidth, &orientedHeight, &stride, byteCount, orientation))
            {
                FreeBuffer(pixels);
                *outError = Image::Error::OutOfMemory;
                *outNativeError = E_OUTOFMEMORY;
                return false;
            }

            *outImage = { orientedWidth, orientedHeight, stride, pixels };
            return true;
        }
    }

    bool Internal::DecodeEncodedImage(const byte* encodedBytes, u32 encodedByteCount, const Image::DecodeOptions& options,
        Pixels* outImage, Image::Error* outError, Image::PlatformError* outPlatform)
    {
        HRESULT hr = S_OK;
        bool ok = DecodeEncoded(encodedBytes, encodedByteCount, options, outImage, outError, &hr);

        if (outPlatform) *outPlatform = ok ? Image::PlatformError{} : Image::PlatformError{ S("hresult"), (i64)hr };
        return ok;
    }

    bool Internal::EncodePlatformPng(SArena* arena, const PixelView& view, byte** outData, u32* outSize)
    {
        const auto& [width, height, stride, pixels, format] = view;
        WICPixelFormatGUID source = GUID_WICPixelFormat32bppPBGRA;
        switch (format)
        {
        case PixelFormat::BGRA8Premultiplied: source = GUID_WICPixelFormat32bppPBGRA; break;
        case PixelFormat::BGRA8Straight: source = GUID_WICPixelFormat32bppBGRA; break;
        case PixelFormat::RGBA8Premultiplied: source = GUID_WICPixelFormat32bppPRGBA; break;
        case PixelFormat::RGBA8Straight: source = GUID_WICPixelFormat32bppRGBA; break;
        }

        ComApartment apartment;
        if (!apartment.Ready) return false;

        ComObject<IWICImagingFactory> factory;
        ComObject<IWICBitmap> bitmap;
        ComObject<IWICFormatConverter> converter;
        ComObject<IStream> stream;
        ComObject<IWICBitmapEncoder> encoder;
        ComObject<IWICBitmapFrameEncode> frame;
        WICPixelFormatGUID target = GUID_WICPixelFormat32bppBGRA;
        HRESULT hr = CreateFactory(factory.Out());
        if (SUCCEEDED(hr)) hr = factory->CreateBitmapFromMemory(width, height, source, stride, stride * height, (BYTE*)pixels, bitmap.Out());
        if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(converter.Out());
        if (SUCCEEDED(hr))
            hr = converter->Initialize(bitmap.Get(), target, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
        if (SUCCEEDED(hr)) hr = ::CreateStreamOnHGlobal(nullptr, TRUE, stream.Out());
        if (SUCCEEDED(hr)) hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.Out());
        if (SUCCEEDED(hr)) hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
        if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(frame.Out(), nullptr);
        if (SUCCEEDED(hr)) hr = frame->Initialize(nullptr);
        if (SUCCEEDED(hr)) hr = frame->SetSize(width, height);
        if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&target);
        if (SUCCEEDED(hr)) hr = frame->WriteSource(converter.Get(), nullptr);
        if (SUCCEEDED(hr)) hr = frame->Commit();
        if (SUCCEEDED(hr)) hr = encoder->Commit();

        STATSTG stat = {};
        if (SUCCEEDED(hr)) hr = stream->Stat(&stat, STATFLAG_NONAME);
        HGLOBAL memory = nullptr;
        if (SUCCEEDED(hr)) hr = ::GetHGlobalFromStream(stream.Get(), &memory);
        if (FAILED(hr) || stat.cbSize.QuadPart == 0 || stat.cbSize.QuadPart > UINT32_MAX) return false;

        const u32 size = (u32)stat.cbSize.QuadPart;
        const void* encoded = ::GlobalLock(memory);
        if (!encoded) return false;
        byte* data = SArena_PushCopy<byte>(arena, (const byte*)encoded, size);
        ::GlobalUnlock(memory);
        *outData = data;
        *outSize = size;
        return true;
    }

}
