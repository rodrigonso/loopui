#include "loopui/pch_platform.h"
#include <d3dcompiler.h>
#include <string.h>

#include "loopui/platform/logging/logger.h"
#include "loopui/platform/renderer/d3d11/d3d11_renderer.h"
#include "loopui/platform/renderer/shader_internal.h"

namespace Renderer
{
    namespace
    {
        constexpr const char c_hlslPreamble[] =
            "struct _LoopUIClipData\n"
            "{\n"
            "    float4 Rect;\n"
            "    float4 Shape;\n"
            "    float4 Radii;\n"
            "    uint4 Link;\n"
            "};\n"
            "StructuredBuffer<_LoopUIClipData> _LoopUIClips : register(t4);\n"
            "\n"
            "cbuffer _LoopUICustomCB : register(b1)\n"
            "{\n"
            "    float2 _LoopUIViewport;\n"
            "    float _LoopUITime;\n"
            "    float _LoopUIScale;\n"
            "    float2 _LoopUIBackdropOrigin;\n"
            "    float2 _LoopUIBackdropExtent;\n"
            "    float _LoopUIOpacity;\n"
            "    float3 _LoopUIPad;\n"
            "    float4 _LoopUIParams[16];\n"
            "};\n"
            "\n"
            "Texture2D LoopUIBackdrop : register(t0);\n"
            "Texture2D LoopUITexture0 : register(t1);\n"
            "Texture2D LoopUITexture1 : register(t2);\n"
            "Texture2D LoopUITexture2 : register(t3);\n"
            "Texture2D LoopUITexture3 : register(t5);\n"
            "\n"
            "SamplerState LoopUILinearClamp : register(s0);\n"
            "SamplerState LoopUIPointClamp : register(s1);\n"
            "SamplerState LoopUILinearRepeat : register(s2);\n"
            "SamplerState LoopUIPointRepeat : register(s3);\n"
            "\n"
            "struct LoopUIShaderInput\n"
            "{\n"
            "    float2 UV;\n"
            "    float2 LocalPosition;\n"
            "    float2 Size;\n"
            "    float2 ScreenPosition;\n"
            "    float2 ViewportSize;\n"
            "    float Time;\n"
            "    float Scale;\n"
            "    float Opacity;\n"
            "    float4 Params[16];\n"
            "};\n"
            "\n"
            "float2 LoopUIBackdropUV(LoopUIShaderInput input, float2 uv)\n"
            "{\n"
            "    float2 backdropSize;\n"
            "    LoopUIBackdrop.GetDimensions(backdropSize.x, backdropSize.y);\n"
            "    backdropSize = max(backdropSize, float2(1.0, 1.0));\n"
            "    float2 contentSize = max(_LoopUIBackdropExtent, float2(1.0, 1.0));\n"
            "    float2 texel = clamp(_LoopUIBackdropOrigin + uv * input.Size, float2(0.5, 0.5), max(contentSize - 0.5, float2(0.5, 0.5)));\n"
            "    return texel / backdropSize;\n"
            "}\n"
            "\n"
            "float4 LoopUISampleBackdrop(LoopUIShaderInput input, float2 uv)\n"
            "{\n"
            "    return LoopUIBackdrop.SampleLevel(LoopUILinearClamp, LoopUIBackdropUV(input, uv), 0.0);\n"
            "}\n"
            "\n"
            "float4 LoopUISampleBackdropPoint(LoopUIShaderInput input, float2 uv)\n"
            "{\n"
            "    return LoopUIBackdrop.SampleLevel(LoopUIPointClamp, LoopUIBackdropUV(input, uv), 0.0);\n"
            "}\n"
            "\n"
            "float4 LoopUISampleTexture0(float2 uv) { return LoopUITexture0.Sample(LoopUILinearClamp, uv); }\n"
            "float4 LoopUISampleTexture1(float2 uv) { return LoopUITexture1.Sample(LoopUILinearClamp, uv); }\n"
            "float4 LoopUISampleTexture2(float2 uv) { return LoopUITexture2.Sample(LoopUILinearClamp, uv); }\n"
            "float4 LoopUISampleTexture3(float2 uv) { return LoopUITexture3.Sample(LoopUILinearClamp, uv); }\n"
            "\n"
            "#define LOOPUI_SHADER_MAIN(input) float4 LoopUIShader(LoopUIShaderInput input)\n"
            "\n"
            "#line 1\n";

        constexpr const char c_hlslEpilogue[] =
            "\n"
            "struct _LoopUIFragIn\n"
            "{\n"
            "    float4 pos : SV_Position;\n"
            "    float4 clipDist : SV_ClipDistance;\n"
            "    float2 rectUV : TEXCOORD0;\n"
            "    float2 localPos : TEXCOORD1;\n"
            "    nointerpolation float4 color : COLOR0;\n"
            "    nointerpolation float4 color2 : COLOR1;\n"
            "    nointerpolation float4 radii : TEXCOORD2;\n"
            "    nointerpolation float2 halfSize : TEXCOORD3;\n"
            "    nointerpolation float border : TEXCOORD4;\n"
            "    nointerpolation uint flags : TEXCOORD5;\n"
            "    nointerpolation float4 extra : TEXCOORD6;\n"
            "    nointerpolation uint clipMask : TEXCOORD7;\n"
            "};\n"
            "\n"
            "float _LoopUIRoundedBoxDistance(float2 p, float2 b, float4 r)\n"
            "{\n"
            "    r.xy = (p.x > 0.0) ? r.yz : r.xw;\n"
            "    float radius = (p.y > 0.0) ? r.y : r.x;\n"
            "    float2 q = abs(p) - b + radius;\n"
            "    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;\n"
            "}\n"
            "\n"
            "float _LoopUIClipCoverage(float2 position, uint mask)\n"
            "{\n"
            "    float coverage = 1.0;\n"
            "    [loop] for (uint depth = 0; mask != 0 && depth < 32; ++depth)\n"
            "    {\n"
            "        _LoopUIClipData clip = _LoopUIClips[mask];\n"
            "        coverage *= saturate(0.5 - _LoopUIRoundedBoxDistance(position - clip.Shape.xy, clip.Shape.zw, clip.Radii));\n"
            "        mask = clip.Link.y;\n"
            "    }\n"
            "    return coverage;\n"
            "}\n"
            "\n"
            "float4 main(_LoopUIFragIn _p) : SV_Target0\n"
            "{\n"
            "    LoopUIShaderInput _in;\n"
            "    _in.UV = _p.rectUV;\n"
            "    _in.LocalPosition = _p.localPos;\n"
            "    _in.Size = _p.halfSize * 2.0;\n"
            "    _in.ScreenPosition = _p.pos.xy;\n"
            "    _in.ViewportSize = _LoopUIViewport;\n"
            "    _in.Time = _LoopUITime;\n"
            "    _in.Scale = _LoopUIScale;\n"
            "    _in.Opacity = _LoopUIOpacity;\n"
            "    [unroll] for (uint _i = 0; _i < 16; ++_i) _in.Params[_i] = _LoopUIParams[_i];\n"
            "\n"
            "    float4 _color = LoopUIShader(_in);\n"
            "\n"
            "    float _rounded = 1.0;\n"
            "    if ((_p.flags & 0x100u) == 0u)\n"
            "    {\n"
            "        float _d = _LoopUIRoundedBoxDistance(_p.localPos - _p.halfSize, _p.halfSize, _p.radii);\n"
            "        _rounded = 1.0 - smoothstep(-0.5, 0.5, _d);\n"
            "    }\n"
            "    float _mask = _rounded * _LoopUIClipCoverage(_p.pos.xy, _p.clipMask) * _LoopUIOpacity;\n"
            "    return _color * _mask;\n"
            "}\n";

        SString Utf8ToSString(SArena* arena, const char* utf8, u32 byteCount)
        {
            if (!arena || !utf8 || byteCount == 0) return {};
            const u32 units = SStr_FromUtf8(utf8, byteCount, nullptr, 0);
            if (units == 0) return {};
            SChar* wide = SArena_PushArrayNoZero<SChar>(arena, (size_t)units + 1);
            SStr_FromUtf8(utf8, byteCount, wide, units);
            wide[units] = 0;
            return SString_FromCStr(arena, wide);
        }

        ID3D11SamplerState* CreateSampler(ID3D11Device* device, D3D11_FILTER filter, D3D11_TEXTURE_ADDRESS_MODE address)
        {
            D3D11_SAMPLER_DESC desc = {};
            desc.Filter = filter;
            desc.AddressU = address;
            desc.AddressV = address;
            desc.AddressW = address;
            desc.MaxLOD = D3D11_FLOAT32_MAX;
            ID3D11SamplerState* sampler = nullptr;
            S_FAIL_IF_FAILED(device->CreateSamplerState(&desc, &sampler));
            return sampler;
        }

        void EnsureCustomShaderResources()
        {
            CustomShaderResources& cs = g_rendererState->CustomShader;
            if (cs.Initialized) return;

            ID3D11Device* device = g_rendererState->DeviceResources.Device;

            D3D11_BUFFER_DESC cbDesc = {};
            cbDesc.ByteWidth = sizeof(LoopUICustomShaderUniforms);
            cbDesc.Usage = D3D11_USAGE_DYNAMIC;
            cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            S_FAIL_IF_FAILED(device->CreateBuffer(&cbDesc, nullptr, &cs.ConstantBuffer));

            D3D11_BLEND_DESC blendDesc = {};
            blendDesc.RenderTarget[0].BlendEnable = TRUE;
            blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
            blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
            blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
            blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
            blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
            blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            S_FAIL_IF_FAILED(device->CreateBlendState(&blendDesc, &cs.BlendState));

            cs.LinearClamp = CreateSampler(device, D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_CLAMP);
            cs.PointClamp = CreateSampler(device, D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP);
            cs.LinearRepeat = CreateSampler(device, D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP);
            cs.PointRepeat = CreateSampler(device, D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_WRAP);

            const u32 transparentPixel = 0x00000000u;
            D3D11_TEXTURE2D_DESC texDesc = {};
            texDesc.Width = 1;
            texDesc.Height = 1;
            texDesc.MipLevels = 1;
            texDesc.ArraySize = 1;
            texDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            texDesc.SampleDesc.Count = 1;
            texDesc.Usage = D3D11_USAGE_IMMUTABLE;
            texDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA initData = { &transparentPixel, sizeof(transparentPixel), 0 };
            S_FAIL_IF_FAILED(device->CreateTexture2D(&texDesc, &initData, &cs.TransparentTexture));
            S_FAIL_IF_FAILED(device->CreateShaderResourceView(cs.TransparentTexture, nullptr, &cs.TransparentSRV));

            cs.Initialized = true;
        }

        void EnsureBackdropTexture(u32 reqW, u32 reqH)
        {
            CustomShaderResources& cs = g_rendererState->CustomShader;
            const ResizeAction action =
                ShouldResize2D(cs.BackdropWidth, cs.BackdropHeight, reqW, reqH, cs.BackdropTexture != nullptr, g_frameState->ShrinkTriggered);
            if (action == ResizeAction::None) return;

            const u32 allocW = (action == ResizeAction::Shrink) ? reqW : max(reqW, cs.BackdropWidth);
            const u32 allocH = (action == ResizeAction::Shrink) ? reqH : max(reqH, cs.BackdropHeight);

            S_RELEASE_AND_NULL(cs.BackdropSRV);
            S_RELEASE_AND_NULL(cs.BackdropTexture);

            ID3D11Device* device = g_rendererState->DeviceResources.Device;
            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = allocW;
            desc.Height = allocH;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            S_FAIL_IF_FAILED(device->CreateTexture2D(&desc, nullptr, &cs.BackdropTexture));
            S_FAIL_IF_FAILED(device->CreateShaderResourceView(cs.BackdropTexture, nullptr, &cs.BackdropSRV));

            cs.BackdropWidth = allocW;
            cs.BackdropHeight = allocH;
        }
    }

    ShaderBackendHandle Backend::CreateCustomShader(const ShaderDesc& desc, SArena* errorArena, ShaderError* outError, SString* outMessage)
    {
        if (outError) *outError = ShaderError::None;
        if (outMessage) *outMessage = {};

        if (!g_rendererState || !g_rendererState->DeviceResources.Device)
        {
            if (outError) *outError = ShaderError::NotInitialized;
            return nullptr;
        }

        const u32 sourceLen = desc.Hlsl ? (desc.HlslLength > 0 ? desc.HlslLength : (u32)strlen(desc.Hlsl)) : 0;
        if (!desc.Hlsl || sourceLen == 0)
        {
            if (outError) *outError = ShaderError::MissingSource;
            return nullptr;
        }

        CustomShaderResources& cs = g_rendererState->CustomShader;
        D3D11CustomShader* slot = nullptr;
        for (u32 i = 0; i < c_maxCustomShaders; i++)
        {
            if (!cs.Objects[i].InUse)
            {
                slot = &cs.Objects[i];
                break;
            }
        }
        if (!slot)
        {
            if (outError) *outError = ShaderError::CapacityExceeded;
            return nullptr;
        }

        const u32 preambleLen = (u32)(sizeof(c_hlslPreamble) - 1);
        const u32 epilogueLen = (u32)(sizeof(c_hlslEpilogue) - 1);
        const size_t totalLen = (size_t)preambleLen + sourceLen + epilogueLen;

        SArenaScope scratch = SArena_Scratch(errorArena);
        char* wrapped = SArena_PushArrayNoZero<char>(scratch, totalLen + 1);
        memcpy(wrapped, c_hlslPreamble, preambleLen);
        memcpy(wrapped + preambleLen, desc.Hlsl, sourceLen);
        memcpy(wrapped + preambleLen + sourceLen, c_hlslEpilogue, epilogueLen);
        wrapped[totalLen] = '\0';

        ID3DBlob* bytecode = nullptr;
        ID3DBlob* errorBlob = nullptr;
        const char* sourceName = (desc.Name && desc.Name[0] != '\0') ? desc.Name : "custom_shader.hlsl";
        const UINT compileFlags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        const HRESULT compileHr =
            D3DCompile(wrapped, totalLen, sourceName, nullptr, nullptr, "main", "ps_5_0", compileFlags, 0, &bytecode, &errorBlob);
        if (FAILED(compileHr) || !bytecode)
        {
            if (errorBlob && errorBlob->GetBufferPointer() && errorBlob->GetBufferSize() > 0)
            {
                const char* errText = (const char*)errorBlob->GetBufferPointer();
                const u32 errLen = (u32)strnlen(errText, errorBlob->GetBufferSize());
                Log::Error("Renderer: custom HLSL shader '%s' failed to compile: %.*s", sourceName, (int)errLen, errText);
                if (outMessage && errorArena) *outMessage = Utf8ToSString(errorArena, errText, errLen);
            }
            else
            {
                Log::Error("Renderer: custom HLSL shader '%s' failed to compile (0x%08X)", sourceName, (u32)compileHr);
            }
            S_RELEASE_AND_NULL(errorBlob);
            S_RELEASE_AND_NULL(bytecode);
            if (outError) *outError = ShaderError::CompileFailed;
            return nullptr;
        }
        S_RELEASE_AND_NULL(errorBlob);

        ID3D11PixelShader* ps = nullptr;
        const HRESULT createHr = g_rendererState->DeviceResources.Device->CreatePixelShader(bytecode->GetBufferPointer(),
            bytecode->GetBufferSize(), nullptr, &ps);
        if (FAILED(createHr) || !ps)
        {
            Log::Error("Renderer: custom pixel shader creation failed for '%s' (0x%08X)", sourceName, (u32)createHr);
            S_RELEASE_AND_NULL(bytecode);
            if (outError) *outError = ShaderError::PipelineFailed;
            return nullptr;
        }

        slot->Bytecode = bytecode;
        slot->PS = ps;
        slot->InUse = true;
        return slot;
    }

    void Backend::DestroyCustomShader(ShaderBackendHandle* shader)
    {
        if (!shader || !*shader) return;
        auto* obj = (D3D11CustomShader*)*shader;
        S_RELEASE_AND_NULL(obj->PS);
        S_RELEASE_AND_NULL(obj->Bytecode);
        obj->InUse = false;
        *shader = nullptr;
    }

    void Backend::OnCustomShaderDeviceLoss(ShaderBackendHandle shader)
    {
        if (!shader) return;
        auto* obj = (D3D11CustomShader*)shader;
        S_RELEASE_AND_NULL(obj->PS);
    }

    void CustomShaderReleaseResources()
    {
        CustomShaderResources& cs = g_rendererState->CustomShader;
        S_RELEASE_AND_NULL(cs.ConstantBuffer);
        S_RELEASE_AND_NULL(cs.BlendState);
        S_RELEASE_AND_NULL(cs.LinearClamp);
        S_RELEASE_AND_NULL(cs.PointClamp);
        S_RELEASE_AND_NULL(cs.LinearRepeat);
        S_RELEASE_AND_NULL(cs.PointRepeat);
        S_RELEASE_AND_NULL(cs.TransparentSRV);
        S_RELEASE_AND_NULL(cs.TransparentTexture);
        S_RELEASE_AND_NULL(cs.BackdropSRV);
        S_RELEASE_AND_NULL(cs.BackdropTexture);
        cs.BackdropWidth = 0;
        cs.BackdropHeight = 0;
        cs.Initialized = false;
    }

    void SubmitCustomShaderPass(const CustomShaderPassData& pass)
    {
        auto* obj = (D3D11CustomShader*)pass.Shader;
        if (!obj || !obj->InUse || !obj->Bytecode) return;

        ID3D11Device* device = g_rendererState->DeviceResources.Device;
        ID3D11DeviceContext* ctx = g_rendererState->DeviceResources.Context;
        const Target* target = g_rendererState->CurrentTarget;
        if (!target || !target->Current) return;

        EnsureCustomShaderResources();

        if (!obj->PS)
        {
            if (FAILED(device->CreatePixelShader(obj->Bytecode->GetBufferPointer(), obj->Bytecode->GetBufferSize(), nullptr, &obj->PS))
                || !obj->PS)
            {
                return;
            }
        }

        CustomShaderResources& cs = g_rendererState->CustomShader;
        QuadPipeline& pl = g_rendererState->Pipeline;

        ID3D11ShaderResourceView* backdropSRV = cs.TransparentSRV;
        if (pass.UsesBackdrop && pass.SrcW > 0 && pass.SrcH > 0)
        {
            EnsureBackdropTexture(pass.SrcW, pass.SrcH);
            const D3D11_BOX srcBox = { pass.SrcX, pass.SrcY, 0, pass.SrcX + pass.SrcW, pass.SrcY + pass.SrcH, 1 };
            ctx->CopySubresourceRegion(cs.BackdropTexture, 0, 0, 0, 0, target->Current->Texture, 0, &srcBox);
            backdropSRV = cs.BackdropSRV;
        }

        {
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            S_FAIL_IF_FAILED(ctx->Map(cs.ConstantBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
            memcpy(mapped.pData, &pass.Uniforms, sizeof(pass.Uniforms));
            ctx->Unmap(cs.ConstantBuffer, 0);
        }

        ctx->OMSetBlendState(cs.BlendState, nullptr, 0xFFFFFFFF);
        ctx->IASetInputLayout(pl.InputLayout);
        ctx->IASetIndexBuffer(pl.IndexBuffer, DXGI_FORMAT_R16_UINT, 0);
        const UINT strides[2] = { sizeof(f32) * 2, sizeof(DrawInstance) };
        const UINT offsets[2] = { 0, 0 };
        ID3D11Buffer* vbs[2] = { pl.VertexBuffer, pl.InstanceBuffer };
        ctx->IASetVertexBuffers(0, 2, vbs, strides, offsets);
        ctx->VSSetShader(pl.VS, nullptr, 0);
        ctx->VSSetConstantBuffers(0, 1, &pl.ConstantBuffer);

        ctx->PSSetShader(obj->PS, nullptr, 0);
        ctx->PSSetConstantBuffers(1, 1, &cs.ConstantBuffer);

        ID3D11SamplerState* samplers[4] = { cs.LinearClamp, cs.PointClamp, cs.LinearRepeat, cs.PointRepeat };
        ctx->PSSetSamplers(0, 4, samplers);

        ID3D11ShaderResourceView* lowTextures[4] = {
            backdropSRV,
            pass.Textures[0] ? (ID3D11ShaderResourceView*)pass.Textures[0] : cs.TransparentSRV,
            pass.Textures[1] ? (ID3D11ShaderResourceView*)pass.Textures[1] : cs.TransparentSRV,
            pass.Textures[2] ? (ID3D11ShaderResourceView*)pass.Textures[2] : cs.TransparentSRV,
        };
        ctx->PSSetShaderResources(0, 4, lowTextures);
        ID3D11ShaderResourceView* tex3 = pass.Textures[3] ? (ID3D11ShaderResourceView*)pass.Textures[3] : cs.TransparentSRV;
        ctx->PSSetShaderResources(5, 1, &tex3);

        ctx->DrawIndexedInstanced(6, 1, 0, 0, pass.InstanceIndex);

        ID3D11ShaderResourceView* restoreLow[4] = { pl.WhiteTextureSRV, nullptr, nullptr, pl.WhiteTextureSRV };
        ctx->PSSetShaderResources(0, 4, restoreLow);
        ID3D11ShaderResourceView* nullSRV = nullptr;
        ctx->PSSetShaderResources(5, 1, &nullSRV);
        ID3D11Buffer* nullCB = nullptr;
        ctx->PSSetConstantBuffers(1, 1, &nullCB);
    }
}
