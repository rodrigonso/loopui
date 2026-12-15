#include "loopui/pch_platform.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/renderer/d3d11/d3d11_renderer_internal.h"
#include "loopui/platform/renderer/internal/material.h"

#include "kawase_blur_cs.h"
#include "compose_cs.h"
#include "downscale_cs.h"

namespace Renderer
{
    bool Backend::CanCaptureBackdrop()
    {
        if (!g_rendererState) return false;
        const Target* target = g_rendererState->CurrentTarget;
        return target && target->Current;
    }

    namespace
    {
        void MaterialEnsureResources(ID3D11Device* device, u32 reqW, u32 reqH)
        {
            if (!g_rendererState->Material.KawaseBlurCS)
            {
                S_FAIL_IF_FAILED(device->CreateComputeShader(g_kawase_blur_cs, sizeof(g_kawase_blur_cs), nullptr,
                    &g_rendererState->Material.KawaseBlurCS));
            }

            if (!g_rendererState->Material.ComposeCS)
            {
                S_FAIL_IF_FAILED(device->CreateComputeShader(g_compose_cs, sizeof(g_compose_cs), nullptr, &g_rendererState->Material.ComposeCS));
            }

            if (!g_rendererState->Material.DownscaleCS)
            {
                S_FAIL_IF_FAILED(
                    device->CreateComputeShader(g_downscale_cs, sizeof(g_downscale_cs), nullptr, &g_rendererState->Material.DownscaleCS));
            }

            auto EnsureConstants = [&](ID3D11Buffer*& buffer, UINT size)
            {
                if (buffer) return;
                D3D11_BUFFER_DESC cbDesc = {};
                cbDesc.ByteWidth = size;
                cbDesc.Usage = D3D11_USAGE_DYNAMIC;
                cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
                cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
                S_FAIL_IF_FAILED(device->CreateBuffer(&cbDesc, nullptr, &buffer));
            };
            EnsureConstants(g_rendererState->Material.BlurConstBuffer, sizeof(LoopUIKawaseParams));
            EnsureConstants(g_rendererState->Material.ComposeConstBuffer, sizeof(LoopUIComposeParams));
            EnsureConstants(g_rendererState->Material.DownscaleConstBuffer, sizeof(LoopUIDownscaleParams));

            ResizeAction blurTempAction = ShouldResize2D(g_rendererState->Material.BlurTexWidth, g_rendererState->Material.BlurTexHeight,
                reqW, reqH, g_rendererState->Material.BlurTempTexture != nullptr, g_frameState->ShrinkTriggered);

            if (blurTempAction != ResizeAction::None)
            {
                u32 allocW = (blurTempAction == ResizeAction::Shrink) ? reqW : max(reqW, g_rendererState->Material.BlurTexWidth);
                u32 allocH = (blurTempAction == ResizeAction::Shrink) ? reqH : max(reqH, g_rendererState->Material.BlurTexHeight);

                S_RELEASE_AND_NULL(g_rendererState->Material.BlurTempSRV);
                S_RELEASE_AND_NULL(g_rendererState->Material.BlurTempTexture);

                D3D11_TEXTURE2D_DESC texDesc = {};
                texDesc.Width = allocW;
                texDesc.Height = allocH;
                texDesc.MipLevels = 1;
                texDesc.ArraySize = 1;
                texDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                texDesc.SampleDesc.Count = 1;
                texDesc.Usage = D3D11_USAGE_DEFAULT;
                texDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

                S_FAIL_IF_FAILED(device->CreateTexture2D(&texDesc, nullptr, &g_rendererState->Material.BlurTempTexture));
                S_FAIL_IF_FAILED(device->CreateShaderResourceView(g_rendererState->Material.BlurTempTexture, nullptr,
                    &g_rendererState->Material.BlurTempSRV));

                g_rendererState->Material.BlurTexWidth = allocW;
                g_rendererState->Material.BlurTexHeight = allocH;
            }

            u32 downW = (reqW + 3) / 4;
            u32 downH = (reqH + 3) / 4;
            ResizeAction blurDownAction = ShouldResize2D(g_rendererState->Material.BlurDownWidth, g_rendererState->Material.BlurDownHeight,
                downW, downH, g_rendererState->Material.BlurDownTexture != nullptr, g_frameState->ShrinkTriggered);

            if (blurDownAction != ResizeAction::None)
            {
                u32 allocDownW = (blurDownAction == ResizeAction::Shrink) ? downW : max(downW, g_rendererState->Material.BlurDownWidth);
                u32 allocDownH = (blurDownAction == ResizeAction::Shrink) ? downH : max(downH, g_rendererState->Material.BlurDownHeight);

                S_RELEASE_AND_NULL(g_rendererState->Material.BlurDownSRV);
                S_RELEASE_AND_NULL(g_rendererState->Material.BlurDownUAV);
                S_RELEASE_AND_NULL(g_rendererState->Material.BlurDownTexture);
                S_RELEASE_AND_NULL(g_rendererState->Material.BlurOutputSRV);
                S_RELEASE_AND_NULL(g_rendererState->Material.BlurOutputUAV);
                S_RELEASE_AND_NULL(g_rendererState->Material.BlurOutputTexture);

                D3D11_TEXTURE2D_DESC texDesc = {};
                texDesc.Width = allocDownW;
                texDesc.Height = allocDownH;
                texDesc.MipLevels = 1;
                texDesc.ArraySize = 1;
                // Half floats: eight blur passes and the compose would each round a dark backdrop
                // to a handful of 8-bit levels, which shows as bands.
                texDesc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
                texDesc.SampleDesc.Count = 1;
                texDesc.Usage = D3D11_USAGE_DEFAULT;
                texDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;

                S_FAIL_IF_FAILED(device->CreateTexture2D(&texDesc, nullptr, &g_rendererState->Material.BlurDownTexture));
                S_FAIL_IF_FAILED(device->CreateTexture2D(&texDesc, nullptr, &g_rendererState->Material.BlurOutputTexture));
                S_FAIL_IF_FAILED(device->CreateShaderResourceView(g_rendererState->Material.BlurDownTexture, nullptr,
                    &g_rendererState->Material.BlurDownSRV));
                S_FAIL_IF_FAILED(device->CreateShaderResourceView(g_rendererState->Material.BlurOutputTexture, nullptr,
                    &g_rendererState->Material.BlurOutputSRV));
                S_FAIL_IF_FAILED(device->CreateUnorderedAccessView(g_rendererState->Material.BlurDownTexture, nullptr,
                    &g_rendererState->Material.BlurDownUAV));
                S_FAIL_IF_FAILED(device->CreateUnorderedAccessView(g_rendererState->Material.BlurOutputTexture, nullptr,
                    &g_rendererState->Material.BlurOutputUAV));

                g_rendererState->Material.BlurDownWidth = allocDownW;
                g_rendererState->Material.BlurDownHeight = allocDownH;
            }
        }

    }

    void MaterialReleaseResources()
    {
        S_RELEASE_AND_NULL(g_rendererState->Material.KawaseBlurCS);
        S_RELEASE_AND_NULL(g_rendererState->Material.ComposeCS);
        S_RELEASE_AND_NULL(g_rendererState->Material.DownscaleCS);
        S_RELEASE_AND_NULL(g_rendererState->Material.BlurTempSRV);
        S_RELEASE_AND_NULL(g_rendererState->Material.BlurOutputSRV);
        S_RELEASE_AND_NULL(g_rendererState->Material.BlurDownSRV);
        S_RELEASE_AND_NULL(g_rendererState->Material.BlurOutputUAV);
        S_RELEASE_AND_NULL(g_rendererState->Material.BlurDownUAV);
        S_RELEASE_AND_NULL(g_rendererState->Material.BlurTempTexture);
        S_RELEASE_AND_NULL(g_rendererState->Material.BlurOutputTexture);
        S_RELEASE_AND_NULL(g_rendererState->Material.BlurDownTexture);
        S_RELEASE_AND_NULL(g_rendererState->Material.BlurConstBuffer);
        S_RELEASE_AND_NULL(g_rendererState->Material.ComposeConstBuffer);
        S_RELEASE_AND_NULL(g_rendererState->Material.DownscaleConstBuffer);
        g_rendererState->Material.BlurTexWidth = 0;
        g_rendererState->Material.BlurTexHeight = 0;
        g_rendererState->Material.BlurDownWidth = 0;
        g_rendererState->Material.BlurDownHeight = 0;
    }

    void SubmitMaterialPass(const MaterialPassData& pass)
    {
        DeviceResources* dr = &g_rendererState->DeviceResources;
        ID3D11DeviceContext* ctx = dr->Context;
        const Target* target = g_rendererState->CurrentTarget;
        if (!target || !target->Current) return;

        ID3D11Texture2D* presentationTex = target->Current->Texture;
        MaterialEnsureResources(dr->Device, pass.SrcW, pass.SrcH);

        D3D11_BOX srcBox = { pass.SrcX, pass.SrcY, 0, pass.SrcX + pass.SrcW, pass.SrcY + pass.SrcH, 1 };
        ctx->CopySubresourceRegion(g_rendererState->Material.BlurTempTexture, 0, 0, 0, 0, presentationTex, 0, &srcBox);

        MaterialResources& material = g_rendererState->Material;
        const BlurPlan plan = ComputeBlurPlan(pass.SrcW, pass.SrcH, pass.BlurSigma);
        auto Dispatch = [&](ID3D11Buffer* buffer, const auto& params, ID3D11ShaderResourceView* input, ID3D11UnorderedAccessView* output)
        {
            D3D11_MAPPED_SUBRESOURCE mapped;
            S_FAIL_IF_FAILED(ctx->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
            memcpy(mapped.pData, &params, sizeof(params));
            ctx->Unmap(buffer, 0);

            ctx->CSSetShaderResources(0, 1, &input);
            ctx->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
            ctx->Dispatch((plan.DownWidth + 15) / 16, (plan.DownHeight + 15) / 16, 1);
            input = nullptr;
            output = nullptr;
            ctx->CSSetShaderResources(0, 1, &input);
            ctx->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
        };

        ctx->CSSetShader(material.DownscaleCS, nullptr, 0);
        ctx->CSSetConstantBuffers(0, 1, &material.DownscaleConstBuffer);
        Dispatch(material.DownscaleConstBuffer, ComputeDownscaleParams(pass, plan), material.BlurTempSRV, material.BlurDownUAV);

        ctx->CSSetShader(material.KawaseBlurCS, nullptr, 0);
        ctx->CSSetConstantBuffers(0, 1, &material.BlurConstBuffer);
        ctx->CSSetSamplers(0, 1, &g_rendererState->Pipeline.LinearClampSampler);

        for (u32 i = 0; i < plan.Iterations; i++)
        {
            const bool even = (i % 2 == 0);
            const auto params = ComputeKawaseParams(plan, material.BlurDownWidth, material.BlurDownHeight, i);
            Dispatch(material.BlurConstBuffer, params, even ? material.BlurDownSRV : material.BlurOutputSRV,
                even ? material.BlurOutputUAV : material.BlurDownUAV);
        }

        ctx->CSSetShader(material.ComposeCS, nullptr, 0);
        ctx->CSSetConstantBuffers(0, 1, &material.ComposeConstBuffer);
        Dispatch(material.ComposeConstBuffer, ComputeComposeConstants(pass, plan), material.BlurDownSRV, material.BlurOutputUAV);
        ctx->CSSetShader(nullptr, nullptr, 0);
    }

}
