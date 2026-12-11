#include "loopui/pch_platform.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/time.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/renderer/internal/glyph_atlas.h"
#include "loopui/platform/renderer/internal/material.h"
#include "loopui/platform/renderer/internal/text.h"
#include "loopui/platform/renderer/d3d11/d3d11_renderer_internal.h"
#include "loopui/platform/text/text_internal.h"

#define S_CLOSEHANDLE_AND_NULL(handle)                                                                                                     \
    do                                                                                                                                     \
    {                                                                                                                                      \
        if (handle && handle != 0)                                                                                                         \
        {                                                                                                                                  \
            ::CloseHandle(handle);                                                                                                         \
            handle = nullptr;                                                                                                              \
        }                                                                                                                                  \
    } while (0)

#include "quad_vs.h"
#include "quad_ps.h"
#include "quad_alpha_ps.h"
#include "quad_opaque_ps.h"
#include "path_vs.h"
#include "path_ps.h"

namespace Renderer
{
    // The draw list holds a reference for as long as it names a texture, so a page
    // freed mid-frame cannot be sampled.
    namespace Backend
    {
        TextureHandle RetainTexture(TextureHandle texture)
        {
            if (texture && g_rendererState) ((ID3D11ShaderResourceView*)texture)->AddRef();
            return texture;
        }

        void ReleaseTexture(TextureHandle* retained)
        {
            if (!retained || !*retained) return;
            if (g_rendererState) ((ID3D11ShaderResourceView*)*retained)->Release();
            *retained = nullptr;
        }
    }

    namespace
    {
        void CalculateGammaRatios(f32 gamma, f32 out[4])
        {
            static constexpr f32 ratios[13][4] = {
                { 0.0000f, 0.0000f, 0.0000f, 0.0000f },
                { 0.0166f, -0.0807f, 0.2227f, -0.0751f },
                { 0.0350f, -0.1760f, 0.4325f, -0.1370f },
                { 0.0543f, -0.2821f, 0.6302f, -0.1876f },
                { 0.0739f, -0.3963f, 0.8167f, -0.2287f },
                { 0.0933f, -0.5161f, 0.9926f, -0.2616f },
                { 0.1121f, -0.6395f, 1.1588f, -0.2877f },
                { 0.1300f, -0.7649f, 1.3159f, -0.3080f },
                { 0.1469f, -0.8911f, 1.4644f, -0.3234f },
                { 0.1627f, -1.0170f, 1.6051f, -0.3347f },
                { 0.1773f, -1.1420f, 1.7385f, -0.3426f },
                { 0.1908f, -1.2652f, 1.8650f, -0.3476f },
                { 0.2031f, -1.3864f, 1.9851f, -0.3501f },
            };

            i32 index = (i32)(gamma * 10.0f + 0.5f) - 10;
            if (index < 0) index = 0;
            if (index > 12) index = 12;

            static constexpr f32 norm13 = 65536.0f / 65025.0f;
            static constexpr f32 norm24 = 256.0f / 255.0f;
            out[0] = ratios[index][0] * norm13;
            out[1] = ratios[index][1] * norm24;
            out[2] = ratios[index][2] * norm13;
            out[3] = ratios[index][3] * norm24;
        }

        void ReleaseTextRenderingState(TextRenderingState* state)
        {
            S_RELEASE_AND_NULL(state->RenderingParams);
            state->Monitor = nullptr;
            state->Dirty = true;
        }

        bool RefreshTextRenderingState(Target* target)
        {
            HMONITOR monitor = target->NativeWindow ? ::MonitorFromWindow(target->NativeWindow, MONITOR_DEFAULTTONEAREST) : nullptr;
            TextRenderingState* state = &target->TextRendering;
            if (!state->Dirty && state->Monitor == monitor) return false;

            IDWriteRenderingParams3* renderingParams = nullptr;
            if (monitor)
            {
                IDWriteRenderingParams* baseParams = nullptr;
                S_FAIL_IF_FAILED(g_rendererState->ProcessResources.DWriteFactory->CreateMonitorRenderingParams(monitor, &baseParams));
                S_FAIL_IF_FAILED(baseParams->QueryInterface(IID_PPV_ARGS(&renderingParams)));
                baseParams->Release();
            }
            else
            {
                S_FAIL_IF_FAILED(g_rendererState->ProcessResources.DWriteFactory->CreateCustomRenderingParams(1.8f, 0.5f, 1.0f, 0.0f,
                    DWRITE_PIXEL_GEOMETRY_FLAT, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC, DWRITE_GRID_FIT_MODE_DEFAULT, &renderingParams));
            }

            S_RELEASE_AND_NULL(state->RenderingParams);
            state->RenderingParams = renderingParams;
            state->Monitor = monitor;
            state->ClearTypeEnhancedContrast = renderingParams->GetEnhancedContrast();
            state->GrayscaleEnhancedContrast = renderingParams->GetGrayscaleEnhancedContrast();
            state->ClearTypeLevel = renderingParams->GetClearTypeLevel();
            state->PixelGeometry = renderingParams->GetPixelGeometry();
            CalculateGammaRatios(renderingParams->GetGamma(), state->GammaRatios);
            state->Generation++;
            state->Dirty = false;
            return true;
        }

        D3D11_TEXTURE2D_DESC Make2DTextureDesc(u32 width, u32 height, bool presented)
        {
            D3D11_TEXTURE2D_DESC textureDesc = {};
            textureDesc.Width = width;
            textureDesc.Height = height;
            textureDesc.MipLevels = 1;
            textureDesc.ArraySize = 1;
            textureDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            textureDesc.SampleDesc.Count = 1;
            textureDesc.SampleDesc.Quality = 0;
            textureDesc.Usage = D3D11_USAGE_DEFAULT;
            textureDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
            textureDesc.MiscFlags = presented ? D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE : 0;
            textureDesc.CPUAccessFlags = 0;
            return textureDesc;
        }

        D3D11_VIEWPORT MakeViewport(u32 width, u32 height)
        {
            D3D11_VIEWPORT viewport = {};
            viewport.Width = (f32)width;
            viewport.Height = (f32)height;
            viewport.MinDepth = 0.0f;
            viewport.MaxDepth = 1.0f;
            viewport.TopLeftX = 0;
            viewport.TopLeftY = 0;
            return viewport;
        }

        u32 BucketDimension(u32 dim)
        {
            const u32 withHeadroom = dim + c_presentationBufferHeadroomPixels;
            return ((withHeadroom + c_presentationBufferBucketPixels - 1) / c_presentationBufferBucketPixels)
                   * c_presentationBufferBucketPixels;
        }

        Size32 DesiredBufferSize(Size32 size, bool window)
        {
            return window ? Size32{ BucketDimension(size.Width), BucketDimension(size.Height) } : size;
        }

        void EnsureQuadInstanceBufferCapacity(u32 requiredCount)
        {
            if (requiredCount == 0) requiredCount = 1;

            QuadPipeline& pl = g_rendererState->Pipeline;

            ResizeAction action =
                ShouldResize1D(pl.InstanceBufferCapacity, requiredCount, pl.InstanceBuffer != nullptr, g_frameState->ShrinkTriggered);
            if (action == ResizeAction::None) return;

            if (action == ResizeAction::Shrink)
            {
                pl.InstanceBufferCapacity = ShrinkCapacity(requiredCount, c_initialDrawInstanceCapacity);
            }
            else
            {
                pl.InstanceBufferCapacity = GrowBufferCapacity(pl.InstanceBufferCapacity, c_initialDrawInstanceCapacity, requiredCount);
            }

            S_RELEASE_AND_NULL(pl.InstanceBuffer);

            D3D11_BUFFER_DESC instDesc = {};
            instDesc.ByteWidth = pl.InstanceBufferCapacity * sizeof(DrawInstance);
            instDesc.Usage = D3D11_USAGE_DYNAMIC;
            instDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            instDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            S_FAIL_IF_FAILED(g_rendererState->DeviceResources.Device->CreateBuffer(&instDesc, nullptr, &pl.InstanceBuffer));
        }

        void EnsureClipBufferCapacity(u32 requiredCount)
        {
            if (requiredCount == 0) requiredCount = 1;

            QuadPipeline& pl = g_rendererState->Pipeline;
            ResizeAction action = ShouldResize1D(pl.ClipBufferCapacity, requiredCount, pl.ClipBuffer != nullptr, g_frameState->ShrinkTriggered);
            if (action == ResizeAction::None) return;

            pl.ClipBufferCapacity = action == ResizeAction::Shrink ? ShrinkCapacity(requiredCount, c_initialClipCapacity)
                                                                   : GrowBufferCapacity(pl.ClipBufferCapacity, c_initialClipCapacity, requiredCount);
            S_RELEASE_AND_NULL(pl.ClipBufferSRV);
            S_RELEASE_AND_NULL(pl.ClipBuffer);

            D3D11_BUFFER_DESC desc = {};
            desc.ByteWidth = pl.ClipBufferCapacity * sizeof(ClipData);
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
            desc.StructureByteStride = sizeof(ClipData);
            ID3D11Device* device = g_rendererState->DeviceResources.Device;
            S_FAIL_IF_FAILED(device->CreateBuffer(&desc, nullptr, &pl.ClipBuffer));
            S_FAIL_IF_FAILED(device->CreateShaderResourceView(pl.ClipBuffer, nullptr, &pl.ClipBufferSRV));
        }

        void EnsurePathBufferCapacity(u32 requiredVertexCount, u32 requiredIndexCount)
        {
            PathPipeline& pp = g_rendererState->PathPipeline;

            ResizeAction vbAction =
                ShouldResize1D(pp.VertexBufferCapacity, requiredVertexCount, pp.VertexBuffer != nullptr, g_frameState->ShrinkTriggered);
            if (vbAction != ResizeAction::None)
            {
                if (vbAction == ResizeAction::Shrink)
                {
                    pp.VertexBufferCapacity = ShrinkCapacity(requiredVertexCount, c_initialPathVertexCapacity);
                }
                else
                {
                    pp.VertexBufferCapacity = GrowBufferCapacity(pp.VertexBufferCapacity, c_initialPathVertexCapacity, requiredVertexCount);
                }
                S_RELEASE_AND_NULL(pp.VertexBuffer);

                D3D11_BUFFER_DESC vbDesc = {};
                vbDesc.ByteWidth = pp.VertexBufferCapacity * sizeof(PathInternal::MeshVertex);
                vbDesc.Usage = D3D11_USAGE_DYNAMIC;
                vbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
                vbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
                S_FAIL_IF_FAILED(g_rendererState->DeviceResources.Device->CreateBuffer(&vbDesc, nullptr, &pp.VertexBuffer));
            }

            ResizeAction ibAction =
                ShouldResize1D(pp.IndexBufferCapacity, requiredIndexCount, pp.IndexBuffer != nullptr, g_frameState->ShrinkTriggered);
            if (ibAction != ResizeAction::None)
            {
                if (ibAction == ResizeAction::Shrink)
                {
                    pp.IndexBufferCapacity = ShrinkCapacity(requiredIndexCount, c_initialPathIndexCapacity);
                }
                else
                {
                    pp.IndexBufferCapacity = GrowBufferCapacity(pp.IndexBufferCapacity, c_initialPathIndexCapacity, requiredIndexCount);
                }
                S_RELEASE_AND_NULL(pp.IndexBuffer);

                D3D11_BUFFER_DESC ibDesc = {};
                ibDesc.ByteWidth = pp.IndexBufferCapacity * sizeof(u32);
                ibDesc.Usage = D3D11_USAGE_DYNAMIC;
                ibDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
                ibDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
                S_FAIL_IF_FAILED(g_rendererState->DeviceResources.Device->CreateBuffer(&ibDesc, nullptr, &pp.IndexBuffer));
            }
        }

        void ReleasePipeline()
        {
            QuadPipeline& pl = g_rendererState->Pipeline;
            S_RELEASE_AND_NULL(pl.VS);
            S_RELEASE_AND_NULL(pl.PS);
            S_RELEASE_AND_NULL(pl.AlphaPS);
            S_RELEASE_AND_NULL(pl.OpaquePS);
            S_RELEASE_AND_NULL(pl.InputLayout);
            S_RELEASE_AND_NULL(pl.VertexBuffer);
            S_RELEASE_AND_NULL(pl.IndexBuffer);
            S_RELEASE_AND_NULL(pl.InstanceBuffer);
            S_RELEASE_AND_NULL(pl.ClipBufferSRV);
            S_RELEASE_AND_NULL(pl.ClipBuffer);
            S_RELEASE_AND_NULL(pl.ConstantBuffer);
            S_RELEASE_AND_NULL(pl.BlendState);
            S_RELEASE_AND_NULL(pl.AlphaBlendState);
            S_RELEASE_AND_NULL(pl.OpaqueBlendState);
            S_RELEASE_AND_NULL(pl.RasterizerState);
            S_RELEASE_AND_NULL(pl.Sampler);
            S_RELEASE_AND_NULL(pl.BackdropSampler);
            S_RELEASE_AND_NULL(pl.NoiseSampler);
            S_RELEASE_AND_NULL(pl.ImageSampler);
            S_RELEASE_AND_NULL(pl.WhiteTextureSRV);
            S_RELEASE_AND_NULL(pl.WhiteTexture);
            S_RELEASE_AND_NULL(pl.NoiseTextureSRV);
            S_RELEASE_AND_NULL(pl.NoiseTexture);
            pl.InstanceBufferCapacity = 0;
            pl.ClipBufferCapacity = 0;
            pl.Initialized = false;
        }

        void ReleasePathPipeline()
        {
            PathPipeline& pipeline = g_rendererState->PathPipeline;
            S_RELEASE_AND_NULL(pipeline.VS);
            S_RELEASE_AND_NULL(pipeline.PS);
            S_RELEASE_AND_NULL(pipeline.InputLayout);
            S_RELEASE_AND_NULL(pipeline.VertexBuffer);
            S_RELEASE_AND_NULL(pipeline.IndexBuffer);
            S_RELEASE_AND_NULL(pipeline.ConstantBuffer);
            pipeline.VertexBufferCapacity = 0;
            pipeline.IndexBufferCapacity = 0;
            pipeline.Initialized = false;
        }

        void EnsurePathPipeline()
        {
            if (g_rendererState->PathPipeline.Initialized) return;

            ID3D11Device* device = g_rendererState->DeviceResources.Device;
            PathPipeline& pipeline = g_rendererState->PathPipeline;

            S_FAIL_IF_FAILED(device->CreateVertexShader(g_path_vs, sizeof(g_path_vs), nullptr, &pipeline.VS));

            D3D11_INPUT_ELEMENT_DESC layout[] = {
                { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(PathInternal::MeshVertex, X), D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "COLOR", 0, DXGI_FORMAT_R32_UINT, 0, offsetof(PathInternal::MeshVertex, Color), D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "CLIP", 0, DXGI_FORMAT_R32_UINT, 0, offsetof(PathInternal::MeshVertex, ClipIndex), D3D11_INPUT_PER_VERTEX_DATA, 0 },
            };
            S_FAIL_IF_FAILED(device->CreateInputLayout(layout, _countof(layout), g_path_vs, sizeof(g_path_vs), &pipeline.InputLayout));
            S_FAIL_IF_FAILED(device->CreatePixelShader(g_path_ps, sizeof(g_path_ps), nullptr, &pipeline.PS));

            pipeline.VertexBufferCapacity = c_initialPathVertexCapacity;
            D3D11_BUFFER_DESC vertexDesc = {};
            vertexDesc.ByteWidth = pipeline.VertexBufferCapacity * sizeof(PathInternal::MeshVertex);
            vertexDesc.Usage = D3D11_USAGE_DYNAMIC;
            vertexDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            vertexDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            S_FAIL_IF_FAILED(device->CreateBuffer(&vertexDesc, nullptr, &pipeline.VertexBuffer));

            pipeline.IndexBufferCapacity = c_initialPathIndexCapacity;
            D3D11_BUFFER_DESC indexDesc = {};
            indexDesc.ByteWidth = pipeline.IndexBufferCapacity * sizeof(u32);
            indexDesc.Usage = D3D11_USAGE_DYNAMIC;
            indexDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
            indexDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            S_FAIL_IF_FAILED(device->CreateBuffer(&indexDesc, nullptr, &pipeline.IndexBuffer));

            D3D11_BUFFER_DESC constantDesc = {};
            constantDesc.ByteWidth = 16;
            constantDesc.Usage = D3D11_USAGE_DYNAMIC;
            constantDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            constantDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            S_FAIL_IF_FAILED(device->CreateBuffer(&constantDesc, nullptr, &pipeline.ConstantBuffer));

            pipeline.Initialized = true;
        }

        HRESULT CreateImageTextureSRV(const Image::Internal::PixelView& pixels, ID3D11ShaderResourceView** outSRV)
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
            texture->Release();
            return S_OK;
        }

        void EnsurePipeline()
        {
            if (g_rendererState->Pipeline.Initialized) return;

            ID3D11Device* device = g_rendererState->DeviceResources.Device;

            S_FAIL_IF_FAILED(device->CreateVertexShader(g_quad_vs, sizeof(g_quad_vs), nullptr, &g_rendererState->Pipeline.VS));

            D3D11_INPUT_ELEMENT_DESC layout[] = {
                { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                { "INST_POS", 0, DXGI_FORMAT_R32G32_FLOAT, 1, offsetof(DrawInstance, PosX), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
                { "INST_SIZE", 0, DXGI_FORMAT_R32G32_FLOAT, 1, offsetof(DrawInstance, SizeW), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
                { "INST_TEXPOS", 0, DXGI_FORMAT_R32G32_FLOAT, 1, offsetof(DrawInstance, TexX), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
                { "INST_TEXSIZE", 0, DXGI_FORMAT_R32G32_FLOAT, 1, offsetof(DrawInstance, TexW), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
                { "INST_COLOR", 0, DXGI_FORMAT_R32_UINT, 1, offsetof(DrawInstance, Color), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
                { "INST_ENDCOLOR", 0, DXGI_FORMAT_R32_UINT, 1, offsetof(DrawInstance, Color2), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
                { "INST_RADII", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(DrawInstance, CornerRadii), D3D11_INPUT_PER_INSTANCE_DATA,
                    1 },
                { "INST_BORDER", 0, DXGI_FORMAT_R32_FLOAT, 1, offsetof(DrawInstance, BorderThickness), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
                { "INST_FLAGS", 0, DXGI_FORMAT_R32_UINT, 1, offsetof(DrawInstance, Flags), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
                { "INST_CLIP", 0, DXGI_FORMAT_R32_UINT, 1, offsetof(DrawInstance, ClipIndex), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            };

            S_FAIL_IF_FAILED(
                device->CreateInputLayout(layout, _countof(layout), g_quad_vs, sizeof(g_quad_vs), &g_rendererState->Pipeline.InputLayout));

            S_FAIL_IF_FAILED(device->CreatePixelShader(g_quad_ps, sizeof(g_quad_ps), nullptr, &g_rendererState->Pipeline.PS));
            S_FAIL_IF_FAILED(device->CreatePixelShader(g_quad_alpha_ps, sizeof(g_quad_alpha_ps), nullptr, &g_rendererState->Pipeline.AlphaPS));
            S_FAIL_IF_FAILED(
                device->CreatePixelShader(g_quad_opaque_ps, sizeof(g_quad_opaque_ps), nullptr, &g_rendererState->Pipeline.OpaquePS));

            f32 quadVerts[] = { 0, 0, 1, 0, 1, 1, 0, 1 };
            D3D11_BUFFER_DESC vbDesc = {};
            vbDesc.ByteWidth = sizeof(quadVerts);
            vbDesc.Usage = D3D11_USAGE_IMMUTABLE;
            vbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA vbData = { quadVerts, 0, 0 };
            S_FAIL_IF_FAILED(device->CreateBuffer(&vbDesc, &vbData, &g_rendererState->Pipeline.VertexBuffer));

            u16 quadIndices[] = { 0, 1, 2, 0, 2, 3 };
            D3D11_BUFFER_DESC ibDesc = {};
            ibDesc.ByteWidth = sizeof(quadIndices);
            ibDesc.Usage = D3D11_USAGE_IMMUTABLE;
            ibDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA ibData = { quadIndices, 0, 0 };
            S_FAIL_IF_FAILED(device->CreateBuffer(&ibDesc, &ibData, &g_rendererState->Pipeline.IndexBuffer));

            EnsureQuadInstanceBufferCapacity(c_initialDrawInstanceCapacity);
            EnsureClipBufferCapacity(c_initialClipCapacity);

            D3D11_BUFFER_DESC cbDesc = {};
            cbDesc.ByteWidth = 48;
            cbDesc.Usage = D3D11_USAGE_DYNAMIC;
            cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            S_FAIL_IF_FAILED(device->CreateBuffer(&cbDesc, nullptr, &g_rendererState->Pipeline.ConstantBuffer));

            D3D11_BLEND_DESC blendDesc = {};
            blendDesc.RenderTarget[0].BlendEnable = TRUE;
            blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
            blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC1_COLOR;
            blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
            blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
            blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC1_ALPHA;
            blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
            blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            S_FAIL_IF_FAILED(device->CreateBlendState(&blendDesc, &g_rendererState->Pipeline.BlendState));

            D3D11_BLEND_DESC alphaBlendDesc = blendDesc;
            alphaBlendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            alphaBlendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
            S_FAIL_IF_FAILED(device->CreateBlendState(&alphaBlendDesc, &g_rendererState->Pipeline.AlphaBlendState));

            D3D11_BLEND_DESC opaqueBlendDesc = {};
            opaqueBlendDesc.RenderTarget[0].BlendEnable = FALSE;
            opaqueBlendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            S_FAIL_IF_FAILED(device->CreateBlendState(&opaqueBlendDesc, &g_rendererState->Pipeline.OpaqueBlendState));

            D3D11_RASTERIZER_DESC rastDesc = {};
            rastDesc.FillMode = D3D11_FILL_SOLID;
            rastDesc.CullMode = D3D11_CULL_NONE;
            rastDesc.ScissorEnable = FALSE;
            rastDesc.DepthClipEnable = TRUE;
            S_FAIL_IF_FAILED(device->CreateRasterizerState(&rastDesc, &g_rendererState->Pipeline.RasterizerState));

            D3D11_SAMPLER_DESC sampDesc = {};
            sampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
            sampDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
            sampDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
            sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            S_FAIL_IF_FAILED(device->CreateSamplerState(&sampDesc, &g_rendererState->Pipeline.Sampler));

            D3D11_SAMPLER_DESC linSampDesc = {};
            linSampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            linSampDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
            linSampDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
            linSampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            linSampDesc.MaxLOD = D3D11_FLOAT32_MAX;
            S_FAIL_IF_FAILED(device->CreateSamplerState(&linSampDesc, &g_rendererState->Pipeline.BackdropSampler));
            S_FAIL_IF_FAILED(device->CreateSamplerState(&linSampDesc, &g_rendererState->Pipeline.ImageSampler));

            u32 whitePixel = 0xFFFFFFFF;
            D3D11_TEXTURE2D_DESC whiteDesc = {};
            whiteDesc.Width = 1;
            whiteDesc.Height = 1;
            whiteDesc.MipLevels = 1;
            whiteDesc.ArraySize = 1;
            whiteDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            whiteDesc.SampleDesc.Count = 1;
            whiteDesc.Usage = D3D11_USAGE_IMMUTABLE;
            whiteDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA whiteData = {};
            whiteData.pSysMem = &whitePixel;
            whiteData.SysMemPitch = sizeof(whitePixel);
            S_FAIL_IF_FAILED(device->CreateTexture2D(&whiteDesc, &whiteData, &g_rendererState->Pipeline.WhiteTexture));
            S_FAIL_IF_FAILED(device->CreateShaderResourceView(g_rendererState->Pipeline.WhiteTexture, nullptr,
                &g_rendererState->Pipeline.WhiteTextureSRV));

            D3D11_SAMPLER_DESC noiseSampDesc = {};
            noiseSampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
            noiseSampDesc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
            noiseSampDesc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
            noiseSampDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
            S_FAIL_IF_FAILED(device->CreateSamplerState(&noiseSampDesc, &g_rendererState->Pipeline.NoiseSampler));

            g_rendererState->Pipeline.Initialized = true;
        }

        void EnsureNoiseTexture()
        {
            if (g_rendererState->Pipeline.NoiseTextureSRV) return;

            ID3D11Device* device = g_rendererState->DeviceResources.Device;
            u8 noisePixels[c_noiseTextureDimension * c_noiseTextureDimension];
            FillNoiseTexture(noisePixels, c_noiseTextureDimension);

            D3D11_TEXTURE2D_DESC noiseDesc = {};
            noiseDesc.Width = c_noiseTextureDimension;
            noiseDesc.Height = c_noiseTextureDimension;
            noiseDesc.MipLevels = 1;
            noiseDesc.ArraySize = 1;
            noiseDesc.Format = DXGI_FORMAT_R8_UNORM;
            noiseDesc.SampleDesc.Count = 1;
            noiseDesc.Usage = D3D11_USAGE_IMMUTABLE;
            noiseDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA noiseData = {};
            noiseData.pSysMem = noisePixels;
            noiseData.SysMemPitch = c_noiseTextureDimension;
            S_FAIL_IF_FAILED(device->CreateTexture2D(&noiseDesc, &noiseData, &g_rendererState->Pipeline.NoiseTexture));
            S_FAIL_IF_FAILED(device->CreateShaderResourceView(g_rendererState->Pipeline.NoiseTexture, nullptr,
                &g_rendererState->Pipeline.NoiseTextureSRV));
        }

        void ReleaseColorBuffer(ColorBuffer* buffer)
        {
            S_CLOSEHANDLE_AND_NULL(buffer->AvailableEvent);
            S_RELEASE_AND_NULL(buffer->PresentationBuffer);
            S_RELEASE_AND_NULL(buffer->RTV);
            S_RELEASE_AND_NULL(buffer->Texture);
            buffer->AllocatedWidth = 0;
            buffer->AllocatedHeight = 0;
        }

        void InitializeColorBuffer(const Target* target, ColorBuffer* buffer, u32 allocateWidth, u32 allocateHeight)
        {
            ReleaseColorBuffer(buffer);

            const bool presented = target->NativeWindow != nullptr;
            DeviceResources* deviceResources = &g_rendererState->DeviceResources;
            D3D11_TEXTURE2D_DESC textureDesc = Make2DTextureDesc(allocateWidth, allocateHeight, presented);
            S_FAIL_IF_FAILED(deviceResources->Device->CreateTexture2D(&textureDesc, nullptr, &buffer->Texture));
            if (presented)
            {
                S_FAIL_IF_FAILED(deviceResources->PresentationManager->AddBufferFromResource(buffer->Texture, &buffer->PresentationBuffer));
                S_FAIL_IF_FAILED(buffer->PresentationBuffer->GetAvailableEvent(&buffer->AvailableEvent));
            }
            S_FAIL_IF_FAILED(deviceResources->Device->CreateRenderTargetView(buffer->Texture, nullptr, &buffer->RTV));

            buffer->AllocatedWidth = allocateWidth;
            buffer->AllocatedHeight = allocateHeight;
        }

        void EnsurePresentation()
        {
            DeviceResources* deviceResources = &g_rendererState->DeviceResources;
            if (deviceResources->PresentationManager) return;

            S_FAIL_IF_FAILED(DCompositionCreateDevice(nullptr, IID_PPV_ARGS(&deviceResources->DCompDevice)));
            S_FAIL_IF_FAILED(CreatePresentationFactory(deviceResources->Device, IID_PPV_ARGS(&deviceResources->PresentationFactory)));

            if (deviceResources->PresentationFactory->IsPresentationSupportedWithIndependentFlip())
            {
                Log::Info("Renderer: Using presentation manager with independent flip");
            }
            else if (deviceResources->PresentationFactory->IsPresentationSupported())
            {
                Log::Info("Renderer: Independent flip not supported, using presentation manager without iflip");
            }
            else
            {
                S_FAIL(S("Renderer: this system cannot present composition swap chains"));
            }
            S_FAIL_IF_FAILED(deviceResources->PresentationFactory->CreatePresentationManager(&deviceResources->PresentationManager));
        }

        void InitializeWindowPresentation(Target* target, u32 width, u32 height)
        {
            EnsurePresentation();
            DeviceResources* deviceResources = &g_rendererState->DeviceResources;
            S_FAIL_IF_FAILED(deviceResources->DCompDevice->CreateTargetForHwnd(target->NativeWindow, TRUE, &target->DCompTarget));

            IDCompositionVisual* dcompVisual = nullptr;
            S_FAIL_IF_FAILED(deviceResources->DCompDevice->CreateVisual(&dcompVisual));
            S_FAIL_IF_FAILED(target->DCompTarget->SetRoot(dcompVisual));
            S_FAIL_IF_FAILED(DCompositionCreateSurfaceHandle(COMPOSITIONOBJECT_ALL_ACCESS, nullptr, &target->DCompSurfaceHandle));

            S_FAIL_IF_FAILED(deviceResources->PresentationManager->CreatePresentationSurface(target->DCompSurfaceHandle, &target->PresentationSurface));
            S_FAIL_IF_FAILED(target->PresentationSurface->SetAlphaMode(DXGI_ALPHA_MODE_IGNORE));

            IUnknown* dcompSurface = nullptr;
            S_FAIL_IF_FAILED(deviceResources->DCompDevice->CreateSurfaceFromHandle(target->DCompSurfaceHandle, &dcompSurface));
            S_FAIL_IF_FAILED(dcompVisual->SetContent(dcompSurface));
            dcompSurface->Release();

            InitializeColorBuffer(target, &target->Buffers[0], width, height);

            S_FAIL_IF_FAILED(deviceResources->DCompDevice->Commit());
            dcompVisual->Release();
        }

        void ReleaseTargetResources(Target* target)
        {
            for (ColorBuffer& buffer : target->Buffers)
            {
                ReleaseColorBuffer(&buffer);
            }
            target->Current = nullptr;
            ReleaseTextRenderingState(&target->TextRendering);
            S_RELEASE_AND_NULL(target->PresentationSurface);
            S_CLOSEHANDLE_AND_NULL(target->DCompSurfaceHandle);
            S_RELEASE_AND_NULL(target->DCompTarget);
            target->AllocatedSize = {};
            target->HasCompletedFrame = false;
        }

        Target* AllocateTarget(HWND window)
        {
            S_FAIL_IF(!g_rendererState, S("Render targets need a process initialized with graphics"));
            for (Target& target : g_rendererState->Targets)
            {
                if (target.InUse) continue;
                target = {};
                target.InUse = true;
                target.NativeWindow = window;
                return &target;
            }
            S_FAIL(S("Renderer: ran out of render targets"));
        }

        void AddWaitSince(u64 startTick)
        {
            const f64 ticksToMs = 1000.0 / (f64)Time::GetHighResTickFrequency();
            g_rendererState->Timings.WaitMs += (f32)((f64)(Time::GetHighResTicks() - startTick) * ticksToMs);
        }

        void AcquirePresentationBuffer(Target* target, bool recordWait)
        {
            HANDLE availableEvents[c_presentationBuffersPerWindow] = {};
            u32 initializedCount = 0;
            for (u32 i = 0; i < c_presentationBuffersPerWindow; i++)
            {
                if (!target->Buffers[i].AvailableEvent) break;
                availableEvents[initializedCount++] = target->Buffers[i].AvailableEvent;
            }
            S_FAIL_IF(initializedCount == 0);

            if (initializedCount < c_presentationBuffersPerWindow)
            {
                const DWORD probe = ::WaitForMultipleObjects(initializedCount, availableEvents, FALSE, 0);
                if (probe < initializedCount)
                {
                    target->Current = &target->Buffers[probe];
                    return;
                }
                S_FAIL_IF(probe != WAIT_TIMEOUT);

                ColorBuffer* next = &target->Buffers[initializedCount];
                InitializeColorBuffer(target, next, target->AllocatedSize.Width, target->AllocatedSize.Height);
                target->Current = next;
                return;
            }

            const u64 waitStart = recordWait ? Time::GetHighResTicks() : 0;
            DWORD waitResult = ::WaitForMultipleObjects(initializedCount, availableEvents, FALSE, INFINITE);
            if (recordWait) AddWaitSince(waitStart);

            S_FAIL_IF(waitResult == WAIT_FAILED);
            S_FAIL_IF(waitResult >= WAIT_ABANDONED_0 && waitResult < WAIT_ABANDONED_0 + initializedCount);
            S_FAIL_IF(waitResult >= initializedCount);

            target->Current = &target->Buffers[waitResult];
        }

        bool EnsureInMemoryFontFileLoader(ProcessResources* processResources)
        {
            if (!processResources) return false;
            if (processResources->InMemoryFontFileLoader) return true;
            if (!processResources->DWriteFactory5)
            {
                Log::Error("Renderer: DirectWrite in-memory font APIs are unavailable");
                return false;
            }

            HRESULT hr = processResources->DWriteFactory5->CreateInMemoryFontFileLoader(&processResources->InMemoryFontFileLoader);
            if (FAILED(hr) || !processResources->InMemoryFontFileLoader)
            {
                Log::Error("Renderer: Could not create DirectWrite in-memory font loader: 0x%08X", (u32)hr);
                return false;
            }

            hr = processResources->DWriteFactory->RegisterFontFileLoader(processResources->InMemoryFontFileLoader);
            if (FAILED(hr))
            {
                Log::Error("Renderer: Could not register DirectWrite in-memory font loader: 0x%08X", (u32)hr);
                S_RELEASE_AND_NULL(processResources->InMemoryFontFileLoader);
                return false;
            }

            return true;
        }

        bool RebuildAppFontCollection(ProcessResources* processResources)
        {
            if (!processResources || !processResources->DWriteFactory5) return false;
            if (processResources->AppFontFiles.Count == 0) return false;

            IDWriteFontSetBuilder1* builder = nullptr;
            HRESULT hr = processResources->DWriteFactory5->CreateFontSetBuilder(&builder);
            if (FAILED(hr) || !builder)
            {
                Log::Error("Renderer: Could not create DirectWrite font-set builder: 0x%08X", (u32)hr);
                return false;
            }

            for (u32 i = 0; i < processResources->AppFontFiles.Count; i++)
            {
                hr = builder->AddFontFile(processResources->AppFontFiles.Data[i]);
                if (FAILED(hr))
                {
                    Log::Error("Renderer: Could not add bundled font file to DirectWrite font set: 0x%08X", (u32)hr);
                    builder->Release();
                    return false;
                }
            }

            IDWriteFontSet* fontSet = nullptr;
            hr = builder->CreateFontSet(&fontSet);
            builder->Release();
            if (FAILED(hr) || !fontSet)
            {
                Log::Error("Renderer: Could not create DirectWrite font set: 0x%08X", (u32)hr);
                return false;
            }

            IDWriteFontCollection1* collection = nullptr;
            hr = processResources->DWriteFactory5->CreateFontCollectionFromFontSet(fontSet, &collection);
            fontSet->Release();
            if (FAILED(hr) || !collection)
            {
                Log::Error("Renderer: Could not create DirectWrite app font collection: 0x%08X", (u32)hr);
                return false;
            }

            S_RELEASE_AND_NULL(processResources->AppFontCollection);
            processResources->AppFontCollection = collection;
            ReleaseFontFallbackCache(processResources);
            Typography::Internal::RefreshInstalledFamilies(collection);
            return true;
        }

        void InitializeProcessResources(ProcessResources* processResources)
        {
            S_FAIL_IF_FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory3),
                reinterpret_cast<IUnknown**>(&processResources->DWriteFactory)));
            HRESULT factory5Hr =
                processResources->DWriteFactory->QueryInterface(__uuidof(IDWriteFactory5), (void**)&processResources->DWriteFactory5);
            if (FAILED(factory5Hr))
            {
                Log::Error("Renderer: DirectWrite factory does not support app-private in-memory fonts: 0x%08X", (u32)factory5Hr);
            }
            S_FAIL_IF_FAILED(processResources->DWriteFactory->GetSystemFontCollection(&processResources->SystemFontCollection, false));
        }

        void ReleaseDeviceResources(DeviceResources* deviceResources)
        {
            ReleasePipeline();
            MaterialReleaseResources();
            ReleasePathPipeline();

            for (auto& frame : g_rendererState->GpuTiming)
            {
                S_RELEASE_AND_NULL(frame.Disjoint);
                S_RELEASE_AND_NULL(frame.TimestampBegin);
                S_RELEASE_AND_NULL(frame.TimestampEnd);
                frame.Issued = false;
            }
            g_rendererState->GpuTimingWriteIndex = 0;
            g_rendererState->Timings.GpuMs = 0.0f;

            S_RELEASE_AND_NULL(deviceResources->PresentationManager);
            S_RELEASE_AND_NULL(deviceResources->PresentationFactory);
            S_RELEASE_AND_NULL(deviceResources->DCompDevice);
            S_RELEASE_AND_NULL(deviceResources->Context);
            S_RELEASE_AND_NULL(deviceResources->Device);
            S_RELEASE_AND_NULL(deviceResources->DXGIFactory);
            deviceResources->FontMetricsCount = 0;
        }

        void InitializeDeviceResources(DeviceResources* deviceResources)
        {
            ReleaseDeviceResources(deviceResources);

            IDXGIFactory2* dxgiFactory2 = nullptr;
            S_FAIL_IF_FAILED(CreateDXGIFactory2(0, __uuidof(IDXGIFactory2), (void**)&dxgiFactory2));
            S_FAIL_IF_FAILED(dxgiFactory2->QueryInterface(__uuidof(IDXGIFactory7), (void**)&deviceResources->DXGIFactory));
            S_RELEASE_AND_NULL(dxgiFactory2);

            IDXGIAdapter1* dxgiAdapter1 = nullptr;
            S_FAIL_IF_FAILED(deviceResources->DXGIFactory->EnumAdapters1(0, &dxgiAdapter1));

            IDXGIAdapter4* dxgiAdapter4 = nullptr;
            S_FAIL_IF_FAILED(dxgiAdapter1->QueryInterface(__uuidof(IDXGIAdapter4), (void**)&dxgiAdapter4));
            S_RELEASE_AND_NULL(dxgiAdapter1);

            D3D_FEATURE_LEVEL levelResult;

            constexpr D3D_FEATURE_LEVEL c_d3dFeatureLevels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };

            constexpr UINT deviceCreationFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED
                                                 | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;

            S_FAIL_IF_FAILED(D3D11CreateDevice(dxgiAdapter4, D3D_DRIVER_TYPE_UNKNOWN, 0, deviceCreationFlags, c_d3dFeatureLevels,
                ARRAYSIZE(c_d3dFeatureLevels), D3D11_SDK_VERSION, &deviceResources->Device, &levelResult, &deviceResources->Context));
            S_RELEASE_AND_NULL(dxgiAdapter4);
        }

        void EnsureGpuTimingQueries(DeviceResources* deviceResources)
        {
            if (g_rendererState->GpuTiming[0].Disjoint) return;
            for (auto& frame : g_rendererState->GpuTiming)
            {
                D3D11_QUERY_DESC disjointDesc = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
                D3D11_QUERY_DESC timestampDesc = { D3D11_QUERY_TIMESTAMP, 0 };
                S_FAIL_IF_FAILED(deviceResources->Device->CreateQuery(&disjointDesc, &frame.Disjoint));
                S_FAIL_IF_FAILED(deviceResources->Device->CreateQuery(&timestampDesc, &frame.TimestampBegin));
                S_FAIL_IF_FAILED(deviceResources->Device->CreateQuery(&timestampDesc, &frame.TimestampEnd));
            }
        }

        void OnDeviceLoss()
        {
            OnGlyphAtlasDeviceLoss();
            OnImageDeviceLoss();

            for (Target& target : g_rendererState->Targets)
            {
                if (target.InUse) ReleaseTargetResources(&target);
            }

            ReleaseDeviceResources(&g_rendererState->DeviceResources);
            InitializeDeviceResources(&g_rendererState->DeviceResources);
        }
    }

    void Initialize(SArena* permanentArena)
    {
        g_rendererState = SArena_Push<RendererState>(permanentArena);
        Internal::InitializeFrameState(permanentArena);

        InitializeProcessResources(&g_rendererState->ProcessResources);
        InitializeDeviceResources(&g_rendererState->DeviceResources);

        InitializeGlyphAtlas(permanentArena);
        InitializeImageResources(permanentArena);
    }

    bool RegisterFontData(const void* fontData, u32 fontDataSize)
    {
        if (!g_rendererState || !fontData || fontDataSize == 0) return false;

        ProcessResources* processResources = &g_rendererState->ProcessResources;
        if (!EnsureInMemoryFontFileLoader(processResources)) return false;

        IDWriteFontFile* fontFile = nullptr;
        HRESULT hr = processResources->InMemoryFontFileLoader->CreateInMemoryFontFileReference(processResources->DWriteFactory, fontData,
            fontDataSize, nullptr, &fontFile);
        if (FAILED(hr) || !fontFile)
        {
            Log::Error("Renderer: Could not create DirectWrite in-memory font file: 0x%08X", (u32)hr);
            return false;
        }

        if (!processResources->AppFontFiles.OwnedArena)
        {
            processResources->AppFontFiles = SArray_MakeOwned<IDWriteFontFile*>(16, "app font files");
        }
        SArray_Push(&processResources->AppFontFiles, fontFile);

        if (!RebuildAppFontCollection(processResources))
        {
            SArray_Pop(&processResources->AppFontFiles);
            fontFile->Release();
            return false;
        }

        g_rendererState->DeviceResources.FontMetricsCount = 0;
        Text::OnFontsChanged();
        return true;
    }

    void Shutdown()
    {
        if (!g_rendererState) return;

        CancelFrame();
        Text::ClearCache();
        ShutdownGlyphAtlas();
        ReleaseImageResources();
        for (Target& target : g_rendererState->Targets)
        {
            if (target.InUse) ReleaseTargetResources(&target);
        }
        ReleaseDeviceResources(&g_rendererState->DeviceResources);
        ReleaseFontFallbackCache(&g_rendererState->ProcessResources);
        Typography::Internal::RefreshInstalledFamilies(nullptr);
        S_RELEASE_AND_NULL(g_rendererState->ProcessResources.AppFontCollection);
        for (u32 i = 0; i < g_rendererState->ProcessResources.AppFontFiles.Count; i++)
        {
            S_RELEASE_AND_NULL(g_rendererState->ProcessResources.AppFontFiles.Data[i]);
        }
        SArray_ReleaseOwned(&g_rendererState->ProcessResources.AppFontFiles);
        if (g_rendererState->ProcessResources.InMemoryFontFileLoader)
        {
            if (g_rendererState->ProcessResources.DWriteFactory)
            {
                g_rendererState->ProcessResources.DWriteFactory->UnregisterFontFileLoader(
                    g_rendererState->ProcessResources.InMemoryFontFileLoader);
            }
            S_RELEASE_AND_NULL(g_rendererState->ProcessResources.InMemoryFontFileLoader);
        }
        S_RELEASE_AND_NULL(g_rendererState->ProcessResources.DWriteFactory5);
        S_RELEASE_AND_NULL(g_rendererState->ProcessResources.SystemFontCollection);
        S_RELEASE_AND_NULL(g_rendererState->ProcessResources.DWriteFactory);
        Internal::ShutdownFrameState();
        g_rendererState = nullptr;
    }

    Target* CreateWindowTarget(Windowing::Handle window) { return AllocateTarget((HWND)window.Value); }

    Target* CreateTextureTarget() { return AllocateTarget(nullptr); }

    void DestroyTarget(Target* target)
    {
        S_FAIL_IF(target == g_rendererState->CurrentTarget, S("A render target cannot be destroyed while it records a frame"));
        ReleaseTargetResources(target);
        *target = {};
    }

    void WaitForTarget(Target* target)
    {
        if (!g_rendererState || !target || !target->NativeWindow || !target->Buffers[0].Texture || target->Current) return;
        AcquirePresentationBuffer(target, false);
    }

    void BeginFrame(Target* target, Size32 size, f32 scale, Color clearColor)
    {
        S_FAIL_IF(g_rendererState->CurrentTarget, S("A frame is already being recorded"));
        g_frameState->DpiScale = scale > 0.0f ? scale : 1.0f;
        g_rendererState->Timings.WaitMs = 0.0f;

        Internal::BeginRecording(size);
        if (target) target->HasCompletedFrame = false;
        if (size.Width == 0 || size.Height == 0) return;

        g_rendererState->CurrentTarget = target;
        const bool window = target->NativeWindow != nullptr;
        const Size32 desired = DesiredBufferSize(size, window);
        if (!target->Buffers[0].Texture)
        {
            target->AllocatedSize = desired;
            if (window) InitializeWindowPresentation(target, desired.Width, desired.Height);
            else InitializeColorBuffer(target, &target->Buffers[0], desired.Width, desired.Height);
        }
        DeviceResources* deviceResources = &g_rendererState->DeviceResources;

        if (RefreshTextRenderingState(target))
        {
            OnGlyphAtlasRenderingParamsChange();
        }

        if (target->AllocatedSize.Width < size.Width || target->AllocatedSize.Height < size.Height)
        {
            target->AllocatedSize.Width = window ? max(target->AllocatedSize.Width, desired.Width) : desired.Width;
            target->AllocatedSize.Height = window ? max(target->AllocatedSize.Height, desired.Height) : desired.Height;
        }
        else if (ShouldResize2D(target->AllocatedSize.Width, target->AllocatedSize.Height, desired.Width, desired.Height, true,
                     g_frameState->ShrinkTriggered)
                 == ResizeAction::Shrink)
        {
            target->AllocatedSize = desired;
        }

        if (window)
        {
            if (!target->Current) AcquirePresentationBuffer(target, true);
        }
        else
        {
            target->Current = &target->Buffers[0];
        }

        ColorBuffer* current = target->Current;
        if (current->AllocatedWidth != target->AllocatedSize.Width || current->AllocatedHeight != target->AllocatedSize.Height)
        {
            InitializeColorBuffer(target, current, target->AllocatedSize.Width, target->AllocatedSize.Height);
        }

        D3D11_VIEWPORT viewport = MakeViewport(size.Width, size.Height);
        deviceResources->Context->RSSetViewports(1, &viewport);

        ProcessPendingRasterizations();
        CollectReleasedImageResources();

        f32* clear = g_rendererState->ClearColor;
        clear[0] = clearColor.R / 255.0f;
        clear[1] = clearColor.G / 255.0f;
        clear[2] = clearColor.B / 255.0f;
        clear[3] = 1.0f;
    }

    bool EndFrame()
    {
        if (!g_rendererState || !g_rendererState->CurrentTarget)
        {
            Internal::DiscardRecordedFrame();
            return true;
        }
        DeviceResources* deviceResources = &g_rendererState->DeviceResources;
        ID3D11DeviceContext* ctx = deviceResources->Context;
        Target* target = g_rendererState->CurrentTarget;

        const bool recordGpuTiming = Perf::IsEnabled() || g_rendererState->GpuTimingEnabled;
        if (recordGpuTiming)
        {
            EnsureGpuTimingQueries(deviceResources);
            auto& writeFrame = g_rendererState->GpuTiming[g_rendererState->GpuTimingWriteIndex];
            if (writeFrame.Issued)
            {
                const u64 waitStart = Time::GetHighResTicks();
                auto WaitForQuery = [ctx](ID3D11Query* query, void* data, UINT size)
                {
                    HRESULT hr;
                    while ((hr = ctx->GetData(query, data, size, 0)) == S_FALSE) ::SwitchToThread();
                    return hr == S_OK;
                };
                D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint = {};
                UINT64 tsBegin = 0, tsEnd = 0;
                if (WaitForQuery(writeFrame.Disjoint, &disjoint, sizeof(disjoint)) && WaitForQuery(writeFrame.TimestampBegin, &tsBegin, sizeof(tsBegin))
                    && WaitForQuery(writeFrame.TimestampEnd, &tsEnd, sizeof(tsEnd)) && !disjoint.Disjoint && disjoint.Frequency > 0)
                {
                    g_rendererState->Timings.GpuMs = (f32)((f64)(tsEnd - tsBegin) / (f64)disjoint.Frequency * 1000.0);
                }
                writeFrame.Issued = false;
                AddWaitSince(waitStart);
            }

            ctx->Begin(writeFrame.Disjoint);
            ctx->End(writeFrame.TimestampBegin);
        }
        else
        {
            for (auto& frame : g_rendererState->GpuTiming) frame.Issued = false;
        }

        ctx->ClearRenderTargetView(target->Current->RTV, g_rendererState->ClearColor);

        GlyphAtlas::EndFrame();

        Size32 sz = g_frameState->CurrentFrameSize;
        CountFrameDraws();
        SubmitFramePasses(sz.Width, sz.Height);
        ReleaseRetainedTextures();

        if (recordGpuTiming)
        {
            const u32 writeIdx = g_rendererState->GpuTimingWriteIndex;
            auto& writeFrame = g_rendererState->GpuTiming[writeIdx];
            ctx->End(writeFrame.TimestampEnd);
            ctx->End(writeFrame.Disjoint);
            writeFrame.Issued = true;
            g_rendererState->GpuTimingWriteIndex = (writeIdx + 1) % RendererState::c_gpuTimingFrames;
        }

        if (target->NativeWindow)
        {
            S_FAIL_IF_FAILED(target->PresentationSurface->SetBuffer(target->Current->PresentationBuffer));
            RECT sourceRect = { 0, 0, (LONG)sz.Width, (LONG)sz.Height };
            target->PresentationSurface->SetSourceRect(&sourceRect);
        }

        bool presented = true;
        const HRESULT hrSubmit = target->NativeWindow ? deviceResources->PresentationManager->Present()
                                                      : deviceResources->Device->GetDeviceRemovedReason();
        if (hrSubmit == DXGI_ERROR_DEVICE_REMOVED || hrSubmit == DXGI_ERROR_DEVICE_RESET)
        {
            OnDeviceLoss();
            presented = false;
        }
        else
        {
            S_FAIL_IF_FAILED(hrSubmit);
            if (!target->NativeWindow)
            {
                target->CompletedSize = sz;
                target->HasCompletedFrame = true;
            }
        }

        SArena_Reset(g_frameState->PathScratchArena);
        target->Current = nullptr;
        g_rendererState->CurrentTarget = nullptr;
        return presented;
    }

    void CancelFrame()
    {
        if (!g_rendererState) return;
        if (!g_rendererState->CurrentTarget)
        {
            Internal::DiscardRecordedFrame();
            return;
        }

        GlyphAtlas::EndFrame();
        Internal::DiscardRecordedFrame();
        g_rendererState->CurrentTarget = nullptr;
    }

    FrameTimings GetFrameTimings() { return g_rendererState->Timings; }

    void SetGpuTimingEnabled(bool enabled)
    {
        if (!g_rendererState) return;
        g_rendererState->GpuTimingEnabled = enabled;
        if (!enabled) g_rendererState->Timings.GpuMs = 0.0f;
    }

    FramePixels ReadTarget(Target* target, Rect32 region, SArena* arena)
    {
        FramePixels result = {};
        if (g_rendererState->CurrentTarget || !target->HasCompletedFrame || !arena) return result;
        const ColorBuffer* buffer = &target->Buffers[0];

        const Size32 size = target->CompletedSize;
        const i32 left = region.Left > 0 ? region.Left : 0;
        const i32 top = region.Top > 0 ? region.Top : 0;
        const i32 right = region.Right < (i32)size.Width ? region.Right : (i32)size.Width;
        const i32 bottom = region.Bottom < (i32)size.Height ? region.Bottom : (i32)size.Height;
        if (right <= left || bottom <= top) return result;
        const u32 width = (u32)(right - left);
        const u32 height = (u32)(bottom - top);

        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        DeviceResources* deviceResources = &g_rendererState->DeviceResources;
        ID3D11Texture2D* staging = nullptr;
        if (FAILED(deviceResources->Device->CreateTexture2D(&desc, nullptr, &staging))) return result;

        const D3D11_BOX box = { (UINT)left, (UINT)top, 0, (UINT)right, (UINT)bottom, 1 };
        deviceResources->Context->CopySubresourceRegion(staging, 0, 0, 0, 0, buffer->Texture, 0, &box);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (SUCCEEDED(deviceResources->Context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped)))
        {
            result = { width, height, width * 4, (byte*)SArena_AllocRaw(arena, (size_t)width * 4 * height, 4) };
            for (u32 y = 0; y < height; y++)
            {
                memcpy(result.Pixels + (size_t)y * result.Stride, (const byte*)mapped.pData + (size_t)y * mapped.RowPitch, result.Stride);
            }
            deviceResources->Context->Unmap(staging, 0);
        }
        staging->Release();
        return result;
    }

    void InvalidateTextRenderingParameters()
    {
        for (Target& target : g_rendererState->Targets)
        {
            if (target.InUse && target.NativeWindow) target.TextRendering.Dirty = true;
        }
    }

    void SubmitFramePasses(u32 viewportW, u32 viewportH)
    {
        const DrawList& dl = g_frameState->DrawList;
        if (dl.Commands.Count == 0) return;

        Target* target = g_rendererState->CurrentTarget;
        if (!target || !target->Current || !target->Current->RTV) return;

        EnsurePipeline();
        QuadPipeline& pl = g_rendererState->Pipeline;
        PathPipeline& pp = g_rendererState->PathPipeline;
        ID3D11DeviceContext* ctx = g_rendererState->DeviceResources.Context;

        auto Upload = [&](ID3D11Buffer* buffer, const void* data, size_t size)
        {
            if (size == 0) return;
            D3D11_MAPPED_SUBRESOURCE mapped;
            S_FAIL_IF_FAILED(ctx->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
            memcpy(mapped.pData, data, size);
            ctx->Unmap(buffer, 0);
        };

        EnsureQuadInstanceBufferCapacity(dl.Instances.Count);
        EnsureClipBufferCapacity(dl.Clips.Count);
        Upload(pl.InstanceBuffer, dl.Instances.Data, dl.Instances.Count * sizeof(DrawInstance));
        Upload(pl.ClipBuffer, dl.Clips.Data, dl.Clips.Count * sizeof(ClipData));

        const bool hasPath = dl.PathIndices.Count > 0;
        if (hasPath)
        {
            EnsurePathPipeline();
            EnsurePathBufferCapacity(dl.PathVertices.Count, dl.PathIndices.Count);
            Upload(pp.VertexBuffer, dl.PathVertices.Data, dl.PathVertices.Count * sizeof(PathInternal::MeshVertex));
            Upload(pp.IndexBuffer, dl.PathIndices.Data, dl.PathIndices.Count * sizeof(u32));

            struct
            {
                f32 viewW, viewH, pad0, pad1;
            } pathConstants = { (f32)viewportW, (f32)viewportH, 0.0f, 0.0f };
            Upload(pp.ConstantBuffer, &pathConstants, sizeof(pathConstants));
        }

        struct alignas(16) QuadCB
        {
            f32 viewW, viewH, pad0, pad1;
            f32 gammaRatios[4];
            f32 clearTypeEnhancedContrast;
            f32 grayscaleEnhancedContrast;
            f32 clearTypeLevel;
            u32 pixelGeometry;
        };
        const TextRenderingState& textRendering = target->TextRendering;
        const QuadCB quadConstants = {
            (f32)viewportW,
            (f32)viewportH,
            0.0f,
            0.0f,
            {
                textRendering.GammaRatios[0],
                textRendering.GammaRatios[1],
                textRendering.GammaRatios[2],
                textRendering.GammaRatios[3],
            },
            textRendering.ClearTypeEnhancedContrast,
            textRendering.GrayscaleEnhancedContrast,
            textRendering.ClearTypeLevel,
            (u32)textRendering.PixelGeometry,
        };
        Upload(pl.ConstantBuffer, &quadConstants, sizeof(quadConstants));

        ID3D11RenderTargetView* rtv = target->Current->RTV;
        ctx->OMSetRenderTargets(1, &rtv, nullptr);
        const D3D11_VIEWPORT viewport = { 0, 0, (f32)viewportW, (f32)viewportH, 0, 1 };
        ctx->RSSetViewports(1, &viewport);
        ctx->RSSetState(pl.RasterizerState);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShaderResources(4, 1, &pl.ClipBufferSRV);
        ctx->PSSetShaderResources(4, 1, &pl.ClipBufferSRV);
        ID3D11ShaderResourceView* white[4] = { pl.WhiteTextureSRV, nullptr, nullptr, pl.WhiteTextureSRV };
        ctx->PSSetShaderResources(0, 4, white);

        enum class BoundPipeline : u8
        {
            None,
            Quad,
            Path
        } bound = BoundPipeline::None;
        enum class QuadPassMode : u8
        {
            None,
            Opaque,
            Alpha,
            DualSource
        } quadMode = QuadPassMode::None;
        ID3D11ShaderResourceView* boundTextures[4] = { pl.WhiteTextureSRV, nullptr, nullptr, pl.WhiteTextureSRV };

        auto BindQuadPipeline = [&](QuadPassMode mode)
        {
            if (bound != BoundPipeline::Quad)
            {
                ctx->IASetInputLayout(pl.InputLayout);
                ctx->IASetIndexBuffer(pl.IndexBuffer, DXGI_FORMAT_R16_UINT, 0);
                const UINT strides[2] = { sizeof(f32) * 2, sizeof(DrawInstance) };
                const UINT offsets[2] = { 0, 0 };
                ID3D11Buffer* vbs[2] = { pl.VertexBuffer, pl.InstanceBuffer };
                ctx->IASetVertexBuffers(0, 2, vbs, strides, offsets);
                ctx->VSSetShader(pl.VS, nullptr, 0);
                ctx->VSSetConstantBuffers(0, 1, &pl.ConstantBuffer);
                ctx->PSSetConstantBuffers(0, 1, &pl.ConstantBuffer);
                ID3D11SamplerState* samplers[4] = { pl.Sampler, pl.BackdropSampler, pl.NoiseSampler, pl.ImageSampler };
                ctx->PSSetSamplers(0, 4, samplers);
                bound = BoundPipeline::Quad;
                quadMode = QuadPassMode::None;
            }
            if (quadMode == mode) return;
            switch (mode)
            {
            case QuadPassMode::Opaque:
                ctx->OMSetBlendState(pl.OpaqueBlendState, nullptr, 0xFFFFFFFF);
                ctx->PSSetShader(pl.OpaquePS, nullptr, 0);
                break;
            case QuadPassMode::Alpha:
                ctx->OMSetBlendState(pl.AlphaBlendState, nullptr, 0xFFFFFFFF);
                ctx->PSSetShader(pl.AlphaPS, nullptr, 0);
                break;
            case QuadPassMode::DualSource:
            default:
                ctx->OMSetBlendState(pl.BlendState, nullptr, 0xFFFFFFFF);
                ctx->PSSetShader(pl.PS, nullptr, 0);
                break;
            }
            quadMode = mode;
        };

        auto BindPathPipeline = [&]()
        {
            if (bound == BoundPipeline::Path) return;
            ctx->OMSetBlendState(pl.AlphaBlendState, nullptr, 0xFFFFFFFF);
            ctx->IASetInputLayout(pp.InputLayout);
            ctx->IASetIndexBuffer(pp.IndexBuffer, DXGI_FORMAT_R32_UINT, 0);
            const UINT stride = sizeof(PathInternal::MeshVertex);
            const UINT offset = 0;
            ctx->IASetVertexBuffers(0, 1, &pp.VertexBuffer, &stride, &offset);
            ctx->VSSetShader(pp.VS, nullptr, 0);
            ctx->VSSetConstantBuffers(0, 1, &pp.ConstantBuffer);
            ctx->PSSetShader(pp.PS, nullptr, 0);
            bound = BoundPipeline::Path;
            quadMode = QuadPassMode::None;
        };

        auto BindTexture = [&](u32 slot, ID3D11ShaderResourceView* texture)
        {
            if (!texture || boundTextures[slot] == texture) return;
            ctx->PSSetShaderResources(slot, 1, &texture);
            boundTextures[slot] = texture;
        };

        for (u32 commandIndex = 0; commandIndex < dl.Commands.Count; commandIndex++)
        {
            const DrawCommand& command = dl.Commands.Data[commandIndex];
            switch (command.Kind)
            {
            case DrawCommandKind::Quads:
            {
                const QuadPassMode mode = command.Blend == QuadBlend::Opaque
                                              ? QuadPassMode::Opaque
                                              : (command.GlyphTexture ? QuadPassMode::DualSource : QuadPassMode::Alpha);
                BindQuadPipeline(mode);
                BindTexture(0, (ID3D11ShaderResourceView*)command.Texture);
                BindTexture(3, (ID3D11ShaderResourceView*)command.GlyphTexture);
                ctx->DrawIndexedInstanced(6, command.Count, 0, 0, command.Start);
                break;
            }

            case DrawCommandKind::Paths:
                BindPathPipeline();
                ctx->DrawIndexed(command.Count, command.Start, 0);
                break;

            case DrawCommandKind::Material:
            {
                const MaterialPassData& pass = dl.MaterialPasses.Data[command.Start];
                SubmitMaterialPass(pass);
                EnsureNoiseTexture();
                BindQuadPipeline(QuadPassMode::Alpha);
                BindTexture(1, g_rendererState->Material.BlurOutputSRV);
                BindTexture(2, pl.NoiseTextureSRV);
                ctx->DrawIndexedInstanced(6, 1, 0, 0, pass.InstanceIndex);
                ID3D11ShaderResourceView* none = nullptr;
                ctx->PSSetShaderResources(1, 1, &none);
                boundTextures[1] = nullptr;
                break;
            }
            }
        }

        ID3D11ShaderResourceView* none[5] = {};
        ctx->PSSetShaderResources(0, 5, none);
        ctx->VSSetShaderResources(4, 1, none);
        ID3D11RenderTargetView* nullRTV = nullptr;
        ctx->OMSetRenderTargets(1, &nullRTV, nullptr);
    }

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
        HRESULT hr = CreateImageTextureSRV(pixels, &srv);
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
