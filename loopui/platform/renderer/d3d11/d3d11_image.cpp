#include "loopui/pch_platform.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/renderer/d3d11/d3d11_renderer.h"
#include "loopui/platform/renderer/image_cache.h"

// The D3D11 half of the image cache: uploads only. Which images keep a texture is
// decided in renderer/image_cache.cpp.
namespace Renderer
{
    namespace
    {
        HRESULT CreateTexture(const Image::Internal::PixelView& pixels, ID3D11ShaderResourceView** outSRV)
        {
            *outSRV = nullptr;

            ID3D11Device* device = g_rendererState->DeviceResources.Device;
            ID3D11DeviceContext* context = g_rendererState->DeviceResources.Context;
            bool generateMipmaps = pixels.GenerateMipmaps && (pixels.Width > 1 || pixels.Height > 1);
            if (generateMipmaps)
            {
                UINT formatSupport = 0;
                HRESULT supportResult = device->CheckFormatSupport(DXGI_FORMAT_B8G8R8A8_UNORM, &formatSupport);
                UINT requiredSupport = D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE
                                       | D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_MIP_AUTOGEN;
                generateMipmaps = SUCCEEDED(supportResult) && (formatSupport & requiredSupport) == requiredSupport;
            }

            D3D11_TEXTURE2D_DESC textureDesc = {};
            textureDesc.Width = pixels.Width;
            textureDesc.Height = pixels.Height;
            textureDesc.MipLevels = generateMipmaps ? 0 : 1;
            textureDesc.ArraySize = 1;
            textureDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            textureDesc.SampleDesc.Count = 1;
            textureDesc.Usage = generateMipmaps ? D3D11_USAGE_DEFAULT : D3D11_USAGE_IMMUTABLE;
            textureDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            if (generateMipmaps)
            {
                textureDesc.BindFlags |= D3D11_BIND_RENDER_TARGET;
                textureDesc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
            }

            ID3D11Texture2D* texture = nullptr;
            HRESULT hr = S_OK;
            if (generateMipmaps)
            {
                hr = device->CreateTexture2D(&textureDesc, nullptr, &texture);
                if (SUCCEEDED(hr))
                {
                    context->UpdateSubresource(texture, 0, nullptr, pixels.Pixels, pixels.Stride, 0);
                }
            }
            else
            {
                D3D11_SUBRESOURCE_DATA initialData = {};
                initialData.pSysMem = pixels.Pixels;
                initialData.SysMemPitch = pixels.Stride;
                hr = device->CreateTexture2D(&textureDesc, &initialData, &texture);
            }
            if (FAILED(hr)) return hr;

            D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
            srvDesc.Format = textureDesc.Format;
            srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            srvDesc.Texture2D.MostDetailedMip = 0;
            srvDesc.Texture2D.MipLevels = generateMipmaps ? UINT(-1) : 1;
            hr = device->CreateShaderResourceView(texture, &srvDesc, outSRV);
            if (FAILED(hr))
            {
                texture->Release();
                return hr;
            }

            if (generateMipmaps) context->GenerateMips(*outSRV);
            // The cache stores and releases the view; the resource dies with it.
            texture->Release();
            return S_OK;
        }
    } // namespace

    u32 Backend::MaxImageTextureDimension()
    {
        D3D_FEATURE_LEVEL level = g_rendererState->DeviceResources.Device->GetFeatureLevel();
        if (level >= D3D_FEATURE_LEVEL_11_0) return 16384;
        if (level >= D3D_FEATURE_LEVEL_10_0) return 8192;
        if (level >= D3D_FEATURE_LEVEL_9_3) return 4096;
        return 2048;
    }

    TextureHandle Backend::CreateImageTexture(const Image::Internal::PixelView& pixels, Image::PlatformError* outError)
    {
        ID3D11ShaderResourceView* srv = nullptr;
        HRESULT hr = CreateTexture(pixels, &srv);
        if (FAILED(hr))
        {
            if (outError) *outError = { S("hresult"), (i64)hr };
            return nullptr;
        }
        return srv;
    }

    void Backend::DestroyImageTexture(TextureHandle* texture)
    {
        if (!texture || !*texture) return;
        ((ID3D11ShaderResourceView*)*texture)->Release();
        *texture = nullptr;
    }

    Image::PlatformError Backend::ImageTooLargeError() { return { S("hresult"), (i64)E_INVALIDARG }; }
}
