#pragma once

#include "loopui/platform/renderer/internal/draw_list.h"

namespace Renderer
{
    void RecordShader(GPU::Shader shader, const DrawInstance& quad, const ShaderContext& context, TextureHandle image, bool backdrop);
    void* GetShaderPipeline(const GPU::Internal::Program& program, GPU::ShaderFormat format = GPU::ShaderFormat::BGRA8);
    void ClearShaderResources();
    void TrimShaderResources();

    namespace Backend
    {
        void* CreateShaderPipeline(const GPU::Internal::Program& program, GPU::ShaderFormat format);
        void ReleaseShaderPipeline(void* pipeline);
        void CreateShaderSurface(ShaderSurface& surface);
        void ReleaseShaderSurface(ShaderSurface& surface);
        Size32 BackdropSize();
    }
}
