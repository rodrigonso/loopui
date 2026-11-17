#include "loopui/pch_platform.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/renderer/metal/metal_renderer.h"
#include "loopui/platform/renderer/image_cache.h"

// The Metal half of the image cache: uploads only. Which images keep a texture is
// decided in renderer/image_cache.cpp.
namespace Renderer
{
    namespace
    {
        static_assert(Image::Internal::c_maxImageDimension <= 16384);

        u32 MipmapLevelCount(u32 width, u32 height)
        {
            u32 levels = 1;
            u32 dimension = max(width, height);
            while (dimension > 1)
            {
                dimension >>= 1;
                levels++;
            }
            return levels;
        }

        id<MTLTexture> CreateMetalImageTexture(const Image::Internal::PixelView& pixels, i64* outErrorCode)
        {
            LoopUIMetalOwner* owner = MetalOwner();
            const bool generateMipmaps = pixels.GenerateMipmaps && (pixels.Width > 1 || pixels.Height > 1);

            MTLTextureDescriptor* descriptor = [[MTLTextureDescriptor alloc] init];
            descriptor.textureType = MTLTextureType2D;
            descriptor.pixelFormat = MTLPixelFormatBGRA8Unorm;
            descriptor.width = pixels.Width;
            descriptor.height = pixels.Height;
            descriptor.depth = 1;
            descriptor.mipmapLevelCount = generateMipmaps ? MipmapLevelCount(pixels.Width, pixels.Height) : 1;
            descriptor.arrayLength = 1;
            descriptor.sampleCount = 1;
            descriptor.storageMode = MTLStorageModeShared;
            descriptor.usage = MTLTextureUsageShaderRead | (generateMipmaps ? MTLTextureUsageRenderTarget : 0);

            id<MTLTexture> texture = [owner.Device newTextureWithDescriptor:descriptor];
            if (!texture)
            {
                *outErrorCode = -2;
                return nil;
            }
            texture.label = @"LoopUI image";
            [texture replaceRegion:MTLRegionMake2D(0, 0, pixels.Width, pixels.Height)
                       mipmapLevel:0
                         withBytes:pixels.Pixels
                       bytesPerRow:pixels.Stride];

            if (generateMipmaps)
            {
                id<MTLCommandBuffer> commandBuffer = [owner.CommandQueue commandBuffer];
                if (!commandBuffer)
                {
                    *outErrorCode = -3;
                    return nil;
                }
                commandBuffer.label = @"LoopUI image mip upload";
                id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
                if (!blit)
                {
                    *outErrorCode = -4;
                    return nil;
                }
                [blit generateMipmapsForTexture:texture];
                [blit endEncoding];
                [commandBuffer commit];
            }
            *outErrorCode = 0;
            return texture;
        }
    }

    u32 Backend::MaxImageTextureDimension()
    {
        // The macOS target is arm64/macOS 14, whose supported Apple GPU
        // families expose the 16K 2D-texture tier. Keep a conservative
        // fallback for an unexpected device instead of querying a
        // nonexistent MTLDevice dimension property.
        id<MTLDevice> device = MetalOwner().Device;
        if ([device supportsFamily:MTLGPUFamilyApple7] || [device supportsFamily:MTLGPUFamilyMac2])
        {
            return Image::Internal::c_maxImageDimension;
        }
        return 8192;
    }

    TextureHandle Backend::CreateImageTexture(const Image::Internal::PixelView& pixels, Image::PlatformError* outError)
    {
        @autoreleasepool
        {
            i64 errorCode = 0;
            id<MTLTexture> texture = CreateMetalImageTexture(pixels, &errorCode);
            if (!texture)
            {
                if (outError) *outError = { S("metal"), errorCode };
                return nullptr;
            }
            // Handed to the cache with a +1 retain, matched by DestroyImageTexture.
            return MetalRetainObject(texture);
        }
    }

    void Backend::DestroyImageTexture(TextureHandle* texture) { MetalReleaseObject(texture); }

    Image::PlatformError Backend::ImageTooLargeError() { return { S("metal"), -1 }; }
}
