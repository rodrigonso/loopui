#pragma once

#include "loopui/platform/renderer/internal/draw_list.h"

namespace Renderer
{
    void RecordShader(Shader shader, const DrawInstance& quad, const ShaderContext& context, TextureHandle image, bool backdrop,
        Internal::BackdropScope* scope = nullptr);
    void* GetShaderPipeline(const Internal::ShaderProgram& program, ShaderFormat format = ShaderFormat::BGRA8);
    void ClearShaderResources();
    void TrimShaderResources();

    namespace Backend
    {
        void* CreateShaderPipeline(const Internal::ShaderProgram& program, ShaderFormat format);
        void ReleaseShaderPipeline(void* pipeline);
        void CreateShaderSurface(ShaderSurface& surface);
        void ReleaseShaderSurface(ShaderSurface& surface);
        Size32 BackdropSize();
    }
}
