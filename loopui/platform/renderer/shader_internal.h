#pragma once

#include "loopui/core/types/arena.h"
#include "loopui/platform/renderer/shader.h"

namespace Renderer
{
    inline constexpr u32 c_maxCustomShaders = 256;

    using ShaderBackendHandle = void*;

    void InitializeShaderResources(SArena* permanentArena);
    void ReleaseShaderResources();
    void OnShaderDeviceLoss();
    void ReleaseDeferredShaders();

    namespace Internal
    {
        void BindShaderContext(void* ownerContext);
        void ReleaseShadersOwnedBy(void* ownerContext);
    }

    namespace Backend
    {
        ShaderBackendHandle CreateCustomShader(const ShaderDesc& desc, SArena* errorArena, ShaderError* outError, SString* outMessage);
        void DestroyCustomShader(ShaderBackendHandle* shader);
        void OnCustomShaderDeviceLoss(ShaderBackendHandle shader);
    }
}
