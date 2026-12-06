#include "loopui/pch_platform.h"
#include "loopui/platform/renderer/path_internal.h"
#include "loopui/platform/renderer/d3d11/d3d11_renderer_internal.h"

#include "path_vs.h"
#include "path_ps.h"

namespace Renderer
{
    namespace
    {
        void ReleasePathPipelineImpl()
        {
            PathPipeline& pipeline = g_rendererState->PathPipeline;
            S_RELEASE_AND_NULL(pipeline.VS);
            S_RELEASE_AND_NULL(pipeline.PS);
            S_RELEASE_AND_NULL(pipeline.InputLayout);
            S_RELEASE_AND_NULL(pipeline.VertexBuffer);
            S_RELEASE_AND_NULL(pipeline.IndexBuffer);
            S_RELEASE_AND_NULL(pipeline.ConstantBuffer);
            S_RELEASE_AND_NULL(pipeline.BlendState);
            pipeline.VertexBufferCapacity = 0;
            pipeline.IndexBufferCapacity = 0;
            pipeline.Initialized = false;
        }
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

        D3D11_BLEND_DESC blendDesc = {};
        blendDesc.RenderTarget[0].BlendEnable = TRUE;
        blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        S_FAIL_IF_FAILED(device->CreateBlendState(&blendDesc, &pipeline.BlendState));

        pipeline.Initialized = true;
    }

    void PathReleaseResources() { ReleasePathPipelineImpl(); }
}
