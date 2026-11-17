#include "loopui/pch_platform.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/image/image_internal.h"
#include <wincodec.h>
#include <propvarutil.h>

// Windows image decoding via WIC: encoded bytes to premultiplied BGRA. Knows nothing about
// handles, lifetimes or the record table — those live in image_internal.cpp, and the contract
// between the two is image_internal.h.

namespace Image
{
    namespace
    {
        // Shared registry/decoder helpers (buffer allocation, limits, validation).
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

        bool ConfigureColorSource(IWICImagingFactory* factory, IWICBitmapFrameDecode* frame, const Image::LoadOptions& options,
            IWICBitmapSource** outSource, ComObject<IWICColorContext>* sourceContext, ComObject<IWICColorContext>* destinationContext,
            ComObject<IWICColorTransform>* colorTransform, Image::Error* outError, HRESULT* outNativeError)
        {
            *outSource = frame;
            if (!options.ManageColor) return true;

            UINT contextCount = 0;
            HRESULT hr = frame->GetColorContexts(0, nullptr, &contextCount);
            if (hr == WINCODEC_ERR_UNSUPPORTEDOPERATION) return true;
            if (FAILED(hr))
            {
                *outError = Image::Error::ColorProfileFailed;
                *outNativeError = hr;
                return false;
            }
            if (contextCount == 0) return true;

            hr = factory->CreateColorContext(sourceContext->Out());
            if (FAILED(hr))
            {
                *outError = Image::Error::ColorProfileFailed;
                *outNativeError = hr;
                return false;
            }

            IWICColorContext* contexts[1] = { sourceContext->Get() };
            UINT actualCount = 0;
            hr = frame->GetColorContexts(1, contexts, &actualCount);
            if (FAILED(hr) || actualCount == 0)
            {
                *outError = Image::Error::ColorProfileFailed;
                *outNativeError = FAILED(hr) ? hr : E_FAIL;
                return false;
            }

            hr = factory->CreateColorContext(destinationContext->Out());
            if (SUCCEEDED(hr))
            {
                hr = destinationContext->Get()->InitializeFromExifColorSpace(1);
            }

            if (FAILED(hr))
            {
                *outError = Image::Error::ColorProfileFailed;
                *outNativeError = hr;
                return false;
            }

            hr = factory->CreateColorTransformer(colorTransform->Out());
            if (SUCCEEDED(hr))
            {
                hr =
                    colorTransform->Get()->Initialize(frame, sourceContext->Get(), destinationContext->Get(), GUID_WICPixelFormat32bppBGRA);
            }

            if (FAILED(hr))
            {
                *outError = Image::Error::ColorProfileFailed;
                *outNativeError = hr;
                return false;
            }

            *outSource = colorTransform->Get();
            return true;
        }

        bool DecodeEncoded(const byte* encodedBytes, u32 encodedByteCount, const Image::LoadOptions& options, DecodedImage* outImage,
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
            if (!ValidateDimensions(sourceWidth, sourceHeight, options, &stride, &byteCount, outError))
            {
                *outNativeError = E_INVALIDARG;
                return false;
            }

            IWICBitmapSource* source = frame.Get();
            ComObject<IWICColorContext> sourceContext;
            ComObject<IWICColorContext> destinationContext;
            ComObject<IWICColorTransform> colorTransform;
            if (!ConfigureColorSource(factory.Get(), frame.Get(), options, &source, &sourceContext, &destinationContext, &colorTransform,
                    outError, outNativeError))
            {
                return false;
            }

            ComObject<IWICFormatConverter> converter;
            hr = factory->CreateFormatConverter(converter.Out());
            if (SUCCEEDED(hr))
            {
                hr = converter->Initialize(source, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                    WICBitmapPaletteTypeCustom);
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
                FreeBuffer((void**)&pixels);
                *outError = Image::Error::DecodeFailed;
                *outNativeError = hr;
                return false;
            }

            u32 orientedWidth = sourceWidth;
            u32 orientedHeight = sourceHeight;
            u16 orientation = options.ApplyOrientation ? ReadExifOrientation(frame.Get()) : 1;
            if (!ApplyOrientation(&pixels, &orientedWidth, &orientedHeight, &stride, byteCount, orientation))
            {
                FreeBuffer((void**)&pixels);
                *outError = Image::Error::OutOfMemory;
                *outNativeError = E_OUTOFMEMORY;
                return false;
            }

            outImage->Pixels = pixels;
            outImage->PixelByteCount = byteCount;
            outImage->Stride = stride;
            outImage->Info.Width = orientedWidth;
            outImage->Info.Height = orientedHeight;
            return true;
        }
    } // namespace

    // ── Portable decoder entry point ─────────────────────────────────────

    bool Internal::DecodeEncodedImage(const byte* encodedBytes, u32 encodedByteCount, const Image::LoadOptions& options,
        Internal::DecodedImage* outImage, Image::Error* outError, Image::PlatformError* outPlatform)
    {
        HRESULT hr = S_OK;
        bool ok = DecodeEncoded(encodedBytes, encodedByteCount, options, outImage, outError, &hr);

        // "hresult", not "win32": WIC reports HRESULTs, which are a different numbering space
        // from the Win32 error codes that GetLastError returns. Labelling both "win32" would
        // make the code unlookupable, since 0x88982F50 and 12029 need different tables.
        if (outPlatform) *outPlatform = ok ? Image::PlatformError{} : Image::PlatformError{ S("hresult"), (i64)hr };
        return ok;
    }

    bool EncodePng(SArena* arena, u32 width, u32 height, u32 stride, const void* pixels, PixelFormat format, byte** outData, u32* outSize)
    {
        *outData = nullptr;
        *outSize = 0;
        if (!arena || !pixels || !width || !height || width > Internal::c_maxImageDimension || height > Internal::c_maxImageDimension
            || stride < width * 4)
            return false;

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
        byte* data = (byte*)SArena_Alloc(arena, size, 1);
        memcpy(data, encoded, size);
        ::GlobalUnlock(memory);
        *outData = data;
        *outSize = size;
        return true;
    }

} // namespace Image
