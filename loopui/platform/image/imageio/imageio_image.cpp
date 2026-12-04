#include "loopui/pch_platform.h"
#include "loopui/platform/image/image_internal.h"

#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>

#include <errno.h>

namespace Image
{
    namespace
    {
        using namespace Internal;

        constexpr const SChar* c_imageIODomain = S("ImageIO");
        constexpr const SChar* c_imageSourceStatusDomain = S("CGImageSourceStatus");
        constexpr const SChar* c_coreGraphicsDomain = S("CoreGraphics");
        constexpr const SChar* c_posixDomain = S("posix");

        enum class ImageIOCode : i64
        {
            InvalidArgument = 1,
            EncodedDataTooLarge,
            SourceCreationFailed,
            MissingProperties,
            MissingDimensions,
            UnsupportedType,
            NoValidFrame,
            ImageCreationFailed,
            ColorSpaceCreationFailed,
            BitmapContextCreationFailed,
        };

        void SetFailure(Image::Error error, const SChar* domain, i64 code, Image::Error* outError, Image::PlatformError* outPlatform)
        {
            if (outError) *outError = error;
            if (outPlatform) *outPlatform = { domain, code };
        }

        i64 SourceStatusCode(CGImageSourceRef source) { return source ? (i64)::CGImageSourceGetStatus(source) : 0; }

        bool ReadUnsignedProperty(CFDictionaryRef properties, CFStringRef key, u32* outValue)
        {
            CFTypeRef value = ::CFDictionaryGetValue(properties, key);
            if (!value || ::CFGetTypeID(value) != ::CFNumberGetTypeID()) return false;

            i64 number = 0;
            if (!::CFNumberGetValue((CFNumberRef)value, kCFNumberSInt64Type, &number)) return false;
            if (number < 0 || number > UINT32_MAX) return false;

            *outValue = (u32)number;
            return true;
        }

        bool ReadPositiveProperty(CFDictionaryRef properties, CFStringRef key, u32* outValue)
        {
            return ReadUnsignedProperty(properties, key, outValue) && *outValue > 0;
        }

        bool TypeEquals(CFStringRef type, CFStringRef expected)
        {
            return type && ::CFStringCompare(type, expected, 0) == kCFCompareEqualTo;
        }

        bool IsSupportedType(CFStringRef type)
        {
            return TypeEquals(type, CFSTR("public.png")) || TypeEquals(type, CFSTR("public.jpeg"))
                   || TypeEquals(type, CFSTR("com.microsoft.bmp")) || TypeEquals(type, CFSTR("public.tiff"))
                   || TypeEquals(type, CFSTR("com.microsoft.ico")) || TypeEquals(type, CFSTR("com.compuserve.gif"));
        }

        bool SelectFrameIndex(CGImageSourceRef source, bool isIcon, size_t* outFrameIndex, ImageIOCode* outFailureCode)
        {
            *outFrameIndex = 0;
            if (!isIcon) return true;

            size_t frameCount = ::CGImageSourceGetCount(source);
            u64 bestArea = 0;
            size_t bestIndex = 0;
            for (size_t i = 0; i < frameCount; i++)
            {
                CFDictionaryRef properties = ::CGImageSourceCopyPropertiesAtIndex(source, i, nullptr);
                if (!properties)
                {
                    *outFailureCode = ImageIOCode::MissingProperties;
                    return false;
                }

                u32 width = 0;
                u32 height = 0;
                bool hasDimensions = ReadUnsignedProperty(properties, kCGImagePropertyPixelWidth, &width)
                                     && ReadUnsignedProperty(properties, kCGImagePropertyPixelHeight, &height);
                ::CFRelease(properties);
                if (!hasDimensions)
                {
                    *outFailureCode = ImageIOCode::MissingDimensions;
                    return false;
                }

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

            if (bestArea == 0)
            {
                *outFailureCode = ImageIOCode::NoValidFrame;
                return false;
            }

            *outFrameIndex = bestIndex;
            return true;
        }

        u16 ReadOrientation(CFDictionaryRef properties)
        {
            CFTypeRef value = ::CFDictionaryGetValue(properties, kCGImagePropertyOrientation);
            if (!value || ::CFGetTypeID(value) != ::CFNumberGetTypeID()) return 1;

            i32 orientation = 1;
            if (!::CFNumberGetValue((CFNumberRef)value, kCFNumberSInt32Type, &orientation))
            {
                return 1;
            }
            return orientation >= 1 && orientation <= 8 ? (u16)orientation : 1;
        }

        bool IsUnknownImageType(CGImageSourceRef source)
        {
            if (!source) return false;
            CGImageSourceStatus status = ::CGImageSourceGetStatus(source);
            return status == kCGImageStatusUnknownType || ::CGImageSourceGetType(source) == nullptr;
        }

        bool Decode(const byte* encodedBytes, u32 encodedByteCount, const Image::LoadOptions& options, Internal::DecodedImage* outImage,
            Image::Error* outError, Image::PlatformError* outPlatform)
        {
            if (outImage) *outImage = {};
            if (outError) *outError = Image::Error::None;
            if (outPlatform) *outPlatform = {};

            if (!encodedBytes || encodedByteCount == 0 || !outImage || !outError)
            {
                SetFailure(Image::Error::InvalidArgument, c_imageIODomain, (i64)ImageIOCode::InvalidArgument, outError, outPlatform);
                return false;
            }
            if (encodedByteCount > MaxEncodedBytes(options))
            {
                SetFailure(Image::Error::EncodedDataTooLarge, c_imageIODomain, (i64)ImageIOCode::EncodedDataTooLarge, outError,
                    outPlatform);
                return false;
            }

            CFDataRef data = ::CFDataCreateWithBytesNoCopy(kCFAllocatorDefault, encodedBytes, (CFIndex)encodedByteCount, kCFAllocatorNull);
            if (!data)
            {
                SetFailure(Image::Error::OutOfMemory, c_posixDomain, ENOMEM, outError, outPlatform);
                return false;
            }

            const void* optionKeys[] = { kCGImageSourceShouldCache };
            const void* optionValues[] = { kCFBooleanFalse };
            CFDictionaryRef sourceOptions = ::CFDictionaryCreate(kCFAllocatorDefault, optionKeys, optionValues, 1,
                &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
            if (!sourceOptions)
            {
                ::CFRelease(data);
                SetFailure(Image::Error::OutOfMemory, c_posixDomain, ENOMEM, outError, outPlatform);
                return false;
            }

            CGImageSourceRef source = ::CGImageSourceCreateWithData(data, sourceOptions);
            ::CFRelease(sourceOptions);
            ::CFRelease(data);

            if (!source)
            {
                SetFailure(Image::Error::UnsupportedFormat, c_imageIODomain, (i64)ImageIOCode::SourceCreationFailed, outError, outPlatform);
                return false;
            }

            if (IsUnknownImageType(source))
            {
                i64 status = SourceStatusCode(source);
                ::CFRelease(source);
                SetFailure(Image::Error::UnsupportedFormat, c_imageSourceStatusDomain, status, outError, outPlatform);
                return false;
            }

            CFStringRef sourceType = ::CGImageSourceGetType(source);
            if (!IsSupportedType(sourceType))
            {
                ::CFRelease(source);
                SetFailure(Image::Error::UnsupportedFormat, c_imageIODomain, (i64)ImageIOCode::UnsupportedType, outError, outPlatform);
                return false;
            }

            if (::CGImageSourceGetCount(source) == 0)
            {
                i64 status = SourceStatusCode(source);
                ::CFRelease(source);
                SetFailure(Image::Error::DecodeFailed, status == 0 ? c_imageIODomain : c_imageSourceStatusDomain,
                    status == 0 ? (i64)ImageIOCode::MissingProperties : status, outError, outPlatform);
                return false;
            }

            size_t frameIndex = 0;
            ImageIOCode frameFailureCode = ImageIOCode::NoValidFrame;
            bool isIcon = TypeEquals(sourceType, CFSTR("com.microsoft.ico"));
            if (!SelectFrameIndex(source, isIcon, &frameIndex, &frameFailureCode))
            {
                ::CFRelease(source);
                SetFailure(Image::Error::DecodeFailed, c_imageIODomain, (i64)frameFailureCode, outError, outPlatform);
                return false;
            }

            CFDictionaryRef properties = ::CGImageSourceCopyPropertiesAtIndex(source, frameIndex, nullptr);
            if (!properties)
            {
                i64 status = SourceStatusCode(source);
                ::CFRelease(source);
                SetFailure(Image::Error::DecodeFailed, status == 0 ? c_imageIODomain : c_imageSourceStatusDomain,
                    status == 0 ? (i64)ImageIOCode::MissingProperties : status, outError, outPlatform);
                return false;
            }

            u32 propertyWidth = 0;
            u32 propertyHeight = 0;
            u16 orientation = options.ApplyOrientation ? ReadOrientation(properties) : 1;
            bool hasDimensions = ReadPositiveProperty(properties, kCGImagePropertyPixelWidth, &propertyWidth)
                                 && ReadPositiveProperty(properties, kCGImagePropertyPixelHeight, &propertyHeight);
            ::CFRelease(properties);

            if (!hasDimensions)
            {
                ::CFRelease(source);
                SetFailure(Image::Error::InvalidDimensions, c_imageIODomain, (i64)ImageIOCode::MissingDimensions, outError, outPlatform);
                return false;
            }

            u32 propertyStride = 0;
            u32 propertyByteCount = 0;
            if (!ValidateDimensions(propertyWidth, propertyHeight, options, &propertyStride, &propertyByteCount, outError))
            {
                ::CFRelease(source);
                if (outPlatform) *outPlatform = {};
                return false;
            }

            const void* imageOptionKeys[] = { kCGImageSourceShouldCacheImmediately };
            const void* imageOptionValues[] = { kCFBooleanTrue };
            CFDictionaryRef imageOptions = ::CFDictionaryCreate(kCFAllocatorDefault, imageOptionKeys, imageOptionValues, 1,
                &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
            if (!imageOptions)
            {
                ::CFRelease(source);
                SetFailure(Image::Error::OutOfMemory, c_posixDomain, ENOMEM, outError, outPlatform);
                return false;
            }

            CGImageRef image = ::CGImageSourceCreateImageAtIndex(source, frameIndex, imageOptions);
            ::CFRelease(imageOptions);

            if (!image)
            {
                i64 status = SourceStatusCode(source);
                ::CFRelease(source);
                SetFailure(Image::Error::DecodeFailed, status == 0 ? c_imageIODomain : c_imageSourceStatusDomain,
                    status == 0 ? (i64)ImageIOCode::ImageCreationFailed : status, outError, outPlatform);
                return false;
            }
            ::CFRelease(source);

            size_t nativeWidth = ::CGImageGetWidth(image);
            size_t nativeHeight = ::CGImageGetHeight(image);
            if (nativeWidth > UINT32_MAX || nativeHeight > UINT32_MAX)
            {
                ::CGImageRelease(image);
                SetFailure(Image::Error::InvalidDimensions, c_imageIODomain, (i64)ImageIOCode::MissingDimensions, outError, outPlatform);
                return false;
            }

            u32 width = (u32)nativeWidth;
            u32 height = (u32)nativeHeight;
            u32 stride = 0;
            u32 byteCount = 0;
            if (!ValidateDimensions(width, height, options, &stride, &byteCount, outError))
            {
                ::CGImageRelease(image);
                if (outPlatform) *outPlatform = {};
                return false;
            }

            CGColorSpaceRef colorSpace =
                options.ManageColor ? ::CGColorSpaceCreateWithName(kCGColorSpaceSRGB) : ::CGColorSpaceCreateDeviceRGB();
            if (!colorSpace)
            {
                ::CGImageRelease(image);
                SetFailure(Image::Error::ColorProfileFailed, c_coreGraphicsDomain, (i64)ImageIOCode::ColorSpaceCreationFailed, outError,
                    outPlatform);
                return false;
            }

            CGImageRef drawImage = image;
            CGImageRef unmanagedImage = nullptr;
            CGColorSpaceRef sourceColorSpace = ::CGImageGetColorSpace(image);
            if (!options.ManageColor && sourceColorSpace && ::CGColorSpaceGetModel(sourceColorSpace) == kCGColorSpaceModelRGB)
            {
                unmanagedImage = ::CGImageCreateCopyWithColorSpace(image, colorSpace);
                if (!unmanagedImage)
                {
                    ::CGColorSpaceRelease(colorSpace);
                    ::CGImageRelease(image);
                    SetFailure(Image::Error::ColorProfileFailed, c_coreGraphicsDomain, (i64)ImageIOCode::ColorSpaceCreationFailed, outError,
                        outPlatform);
                    return false;
                }
                drawImage = unmanagedImage;
            }

            byte* pixels = AllocateBuffer(byteCount);
            if (!pixels)
            {
                if (unmanagedImage) ::CGImageRelease(unmanagedImage);
                ::CGColorSpaceRelease(colorSpace);
                ::CGImageRelease(image);
                SetFailure(Image::Error::OutOfMemory, c_posixDomain, ENOMEM, outError, outPlatform);
                return false;
            }

            CGBitmapInfo bitmapInfo = (CGBitmapInfo)kCGBitmapByteOrder32Little | (CGBitmapInfo)kCGImageAlphaPremultipliedFirst;
            CGContextRef context = ::CGBitmapContextCreate(pixels, width, height, 8, stride, colorSpace, bitmapInfo);
            ::CGColorSpaceRelease(colorSpace);
            if (!context)
            {
                FreeBuffer((void**)&pixels);
                if (unmanagedImage) ::CGImageRelease(unmanagedImage);
                ::CGImageRelease(image);
                SetFailure(Image::Error::DecodeFailed, c_coreGraphicsDomain, (i64)ImageIOCode::BitmapContextCreationFailed, outError,
                    outPlatform);
                return false;
            }

            // A bitmap context's memory holds rows top first when an image is drawn with the default
            // transform, as Image's pixels are: flipping the transform would store it upside down.
            ::CGContextSetBlendMode(context, kCGBlendModeCopy);
            ::CGContextDrawImage(context, CGRectMake(0.0, 0.0, (CGFloat)width, (CGFloat)height), drawImage);
            ::CGContextRelease(context);
            if (unmanagedImage) ::CGImageRelease(unmanagedImage);
            ::CGImageRelease(image);

            if (!ApplyOrientation(&pixels, &width, &height, &stride, byteCount, orientation))
            {
                FreeBuffer((void**)&pixels);
                SetFailure(Image::Error::OutOfMemory, c_posixDomain, ENOMEM, outError, outPlatform);
                return false;
            }

            outImage->Pixels = pixels;
            outImage->PixelByteCount = byteCount;
            outImage->Stride = stride;
            outImage->Info.Width = width;
            outImage->Info.Height = height;
            *outError = Image::Error::None;
            if (outPlatform) *outPlatform = {};
            return true;
        }
    }

    bool Internal::DecodeEncodedImage(const byte* encodedBytes, u32 encodedByteCount, const Image::LoadOptions& options,
        Internal::DecodedImage* outImage, Image::Error* outError, Image::PlatformError* outPlatform)
    {
        return Decode(encodedBytes, encodedByteCount, options, outImage, outError, outPlatform);
    }

    bool EncodePng(SArena* arena, u32 width, u32 height, u32 stride, const void* pixels, PixelFormat format, byte** outData, u32* outSize)
    {
        if (outData) *outData = nullptr;
        if (outSize) *outSize = 0;
        if (!arena || !pixels || !outData || !outSize || !width || !height || width > Internal::c_maxImageDimension
            || height > Internal::c_maxImageDimension || stride < width * 4)
            return false;

        CGBitmapInfo bitmapInfo = (CGBitmapInfo)kCGBitmapByteOrder32Little | (CGBitmapInfo)kCGImageAlphaPremultipliedFirst;
        switch (format)
        {
        case PixelFormat::BGRA8Premultiplied:
            bitmapInfo = (CGBitmapInfo)kCGBitmapByteOrder32Little | (CGBitmapInfo)kCGImageAlphaPremultipliedFirst;
            break;
        case PixelFormat::BGRA8Straight:
            bitmapInfo = (CGBitmapInfo)kCGBitmapByteOrder32Little | (CGBitmapInfo)kCGImageAlphaFirst;
            break;
        case PixelFormat::RGBA8Premultiplied:
            bitmapInfo = (CGBitmapInfo)kCGBitmapByteOrder32Big | (CGBitmapInfo)kCGImageAlphaPremultipliedLast;
            break;
        case PixelFormat::RGBA8Straight:
            bitmapInfo = (CGBitmapInfo)kCGBitmapByteOrder32Big | (CGBitmapInfo)kCGImageAlphaLast;
            break;
        }

        CGDataProviderRef provider = ::CGDataProviderCreateWithData(nullptr, pixels, (size_t)stride * height, nullptr);
        CGColorSpaceRef colorSpace = ::CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGImageRef image = provider && colorSpace
                               ? ::CGImageCreate(width, height, 8, 32, stride, colorSpace, bitmapInfo, provider, nullptr, false,
                                     kCGRenderingIntentDefault)
                               : nullptr;
        if (colorSpace) ::CGColorSpaceRelease(colorSpace);
        if (provider) ::CGDataProviderRelease(provider);
        if (!image) return false;

        bool encoded = false;
        CFMutableDataRef data = ::CFDataCreateMutable(kCFAllocatorDefault, 0);
        CGImageDestinationRef destination = data ? ::CGImageDestinationCreateWithData(data, CFSTR("public.png"), 1, nullptr) : nullptr;
        if (destination)
        {
            ::CGImageDestinationAddImage(destination, image, nullptr);
            encoded = ::CGImageDestinationFinalize(destination);
            ::CFRelease(destination);
        }
        ::CGImageRelease(image);

        const CFIndex length = encoded ? ::CFDataGetLength(data) : 0;
        if (length > 0 && (u64)length <= UINT32_MAX)
        {
            byte* copy = (byte*)SArena_Alloc(arena, (size_t)length, 1);
            memcpy(copy, ::CFDataGetBytePtr(data), (size_t)length);
            *outData = copy;
            *outSize = (u32)length;
        }
        if (data) ::CFRelease(data);
        return *outData != nullptr;
    }
}
