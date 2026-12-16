#pragma once

#include "loopui/platform/renderer/internal/draw_list.h"
#include "loopui/platform/renderer/renderer.h"

namespace Renderer
{
    inline constexpr u32 c_shaderInputs = 4;
    inline constexpr u32 c_shaderBytes = 4096;

    struct ShaderSurface
    {
        TextureHandle Texture = nullptr;
        void* Attachment = nullptr;
        Size32 Size = {};
        u32 Frame = 0;
        bool Busy = false;
    };

    struct ShaderPass
    {
        const GPU::Internal::Program* Program = nullptr;
        ShaderSurface* Output = nullptr;
        TextureHandle Inputs[c_shaderInputs] = {};
        u32 Count = 0;
        const void* Uniforms = nullptr;
        u32 Bytes = 0;
        bool Backdrop = false;
    };

    void RecordShader(GPU::Shader shader, const DrawInstance& quad, const ShaderContext& context, TextureHandle image, bool backdrop);
    void* GetShaderPipeline(const GPU::Internal::Program& program);
    void ClearShaderResources();
    void TrimShaderResources();

    namespace Backend
    {
        void* CreateShaderPipeline(const GPU::Internal::Program& program);
        void ReleaseShaderPipeline(void* pipeline);
        void CreateShaderSurface(ShaderSurface& surface);
        void ReleaseShaderSurface(ShaderSurface& surface);
        Size32 BackdropSize();
    }
}
