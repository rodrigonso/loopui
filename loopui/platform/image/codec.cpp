#include "loopui/pch_platform.h"
#include "loopui/platform/image/codec_internal.h"
#include <stdlib.h>

namespace Image
{
    using namespace Internal;

    namespace Internal
    {
        void FreeBuffer(void** buffer)
        {
            if (!buffer || !*buffer) return;
            free(*buffer);
            *buffer = nullptr;
        }

        byte* AllocateBuffer(u64 byteCount)
        {
            if (byteCount == 0 || byteCount > SIZE_MAX) return nullptr;
            return (byte*)malloc((size_t)byteCount);
        }

        bool ValidateDimensions(u32 width, u32 height, u64 maxDecodedBytes, u32* outStride, u32* outByteCount,
            Image::Error* outError)
        {
            if (width == 0 || height == 0 || width > c_maxImageDimension || height > c_maxImageDimension)
            {
                if (outError) *outError = Image::Error::InvalidDimensions;
                return false;
            }

            u64 stride = (u64)width * 4ull;
            u64 byteCount = stride * (u64)height;
            const u64 limit = maxDecodedBytes ? maxDecodedBytes : c_defaultMaxDecodedBytes;
            if (stride > UINT32_MAX || byteCount > UINT32_MAX || byteCount > limit)
            {
                if (outError) *outError = Image::Error::DecodedDataTooLarge;
                return false;
            }

            if (outStride) *outStride = (u32)stride;
            if (outByteCount) *outByteCount = (u32)byteCount;
            return true;
        }

        bool ApplyOrientation(byte** pixels, u32* width, u32* height, u32* stride, u32 byteCount, u16 orientation)
        {
            if (orientation <= 1 || orientation > 8) return true;

            u32 sourceWidth = *width;
            u32 sourceHeight = *height;
            u32 destinationWidth = orientation >= 5 ? sourceHeight : sourceWidth;
            u32 destinationHeight = orientation >= 5 ? sourceWidth : sourceHeight;
            u32 destinationStride = destinationWidth * 4;

            byte* destination = AllocateBuffer(byteCount);
            if (!destination) return false;

            const u32* sourcePixels = (const u32*)*pixels;
            u32 sourcePitch = *stride / 4;
            u32* destinationPixels = (u32*)destination;
            u32 destinationPitch = destinationStride / 4;

            for (u32 y = 0; y < destinationHeight; y++)
            {
                for (u32 x = 0; x < destinationWidth; x++)
                {
                    u32 sourceX = x;
                    u32 sourceY = y;
                    switch (orientation)
                    {
                    case 2:
                        sourceX = sourceWidth - 1 - x;
                        sourceY = y;
                        break;
                    case 3:
                        sourceX = sourceWidth - 1 - x;
                        sourceY = sourceHeight - 1 - y;
                        break;
                    case 4:
                        sourceX = x;
                        sourceY = sourceHeight - 1 - y;
                        break;
                    case 5:
                        sourceX = y;
                        sourceY = x;
                        break;
                    case 6:
                        sourceX = y;
                        sourceY = sourceHeight - 1 - x;
                        break;
                    case 7:
                        sourceX = sourceWidth - 1 - y;
                        sourceY = sourceHeight - 1 - x;
                        break;
                    case 8:
                        sourceX = sourceWidth - 1 - y;
                        sourceY = x;
                        break;
                    default:
                        break;
                    }
                    destinationPixels[y * destinationPitch + x] = sourcePixels[sourceY * sourcePitch + sourceX];
                }
            }

            FreeBuffer((void**)pixels);
            *pixels = destination;
            *width = destinationWidth;
            *height = destinationHeight;
            *stride = destinationStride;
            return true;
        }

        Error ValidatePixels(const PixelView& pixels, u64 limit)
        {
            if (!pixels.Data) return Error::InvalidArgument;
            if (pixels.Format > PixelFormat::RGBA8Straight) return Error::UnsupportedFormat;

            u32 rowBytes = 0;
            Error error = Error::None;
            if (!ValidateDimensions(pixels.Width, pixels.Height, limit, &rowBytes, nullptr, &error)) return error;
            if (pixels.Stride < rowBytes) return Error::InvalidArgument;
            if ((u64)pixels.Stride * pixels.Height > UINT32_MAX) return Error::DecodedDataTooLarge;
            return Error::None;
        }

        u8 Premultiply(u8 color, u8 alpha) { return (u8)(((u32)color * (u32)alpha + 127u) / 255u); }

        void CopyPixels(const PixelView& source, byte* destination)
        {
            const u32 rowBytes = source.Width * 4;
            const auto* data = static_cast<const byte*>(source.Data);
            if (source.Format == PixelFormat::BGRA8Premultiplied)
            {
                if (source.Stride == rowBytes) memcpy(destination, data, (size_t)rowBytes * source.Height);
                else
                {
                    for (u32 y = 0; y < source.Height; ++y)
                        memcpy(destination + (size_t)y * rowBytes, data + (size_t)y * source.Stride, rowBytes);
                }
                return;
            }

            const bool rgba = source.Format == PixelFormat::RGBA8Premultiplied || source.Format == PixelFormat::RGBA8Straight;
            const bool straight = source.Format == PixelFormat::BGRA8Straight || source.Format == PixelFormat::RGBA8Straight;
            for (u32 y = 0; y < source.Height; ++y)
            {
                const byte* p = data + (size_t)y * source.Stride;
                for (u32 x = 0; x < source.Width; ++x, p += 4, destination += 4)
                {
                    const byte blue = p[rgba ? 2 : 0];
                    const byte red = p[rgba ? 0 : 2];
                    destination[0] = straight ? Premultiply(blue, p[3]) : blue;
                    destination[1] = straight ? Premultiply(p[1], p[3]) : p[1];
                    destination[2] = straight ? Premultiply(red, p[3]) : red;
                    destination[3] = p[3];
                }
            }
        }
    }

    Pixels Internal::CopyToArena(SArena* arena, const PixelView& pixels)
    {
        if (!arena || ValidatePixels(pixels, UINT32_MAX) != Error::None) return {};
        const u32 stride = pixels.Width * 4;
        auto* data = (byte*)SArena_AllocRaw(arena, (size_t)stride * pixels.Height, 16);
        if (!data) return {};
        CopyPixels(pixels, data);
        return { pixels.Width, pixels.Height, stride, data };
    }

    bool EncodePng(SArena* arena, const PixelView& pixels, u8** outData, u32* outSize)
    {
        if (outData) *outData = nullptr;
        if (outSize) *outSize = 0;
        if (!arena || !outData || !outSize || ValidatePixels(pixels, UINT32_MAX) != Error::None) return false;
        return Internal::EncodePlatformPng(arena, pixels, outData, outSize);
    }

    bool DecodePixels(SArena* arena, const void* encodedBytes, u32 encodedByteCount, Pixels* outPixels)
    {
        if (!outPixels) return false;
        *outPixels = {};
        if (!arena || !encodedBytes || !encodedByteCount) return false;
        const DecodeOptions options = { .ApplyOrientation = false, .ManageColor = false };
        Pixels decoded = {};
        Error error = Error::None;
        if (!DecodeEncodedImage((const byte*)encodedBytes, encodedByteCount, options, &decoded, &error, nullptr)) return false;
        *outPixels = CopyToArena(arena, decoded);
        FreeBuffer((void**)&decoded.Data);
        return outPixels->Data != nullptr;
    }
}
