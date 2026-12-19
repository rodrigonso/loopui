#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/renderer/shader.h"

namespace Renderer::Internal
{
    struct GlyphContrast
    {
        Opt<f32> Advance = {};
        Opt<ShaderInput> Source = {};
        f32 Threshold = 0;

        f32 SampleThreshold() const { return Advance ? -1 : Threshold; }
    };

    SArena* ShaderArena();
    using SizedShaderBuilder = Shader (*)(const void*, f32 width, f32 height, GlyphContrast* contrast);
    Shader MakeSizedShader(SizedShaderBuilder build, const void* frameData);

    // Resolve a static pass graph at draw time, when the logical surface size is known.
    template <typename T>
    Shader MakeSizedShader(const T& build)
    {
        return MakeSizedShader([](const void* data, f32 width, f32 height, GlyphContrast* contrast) {
            return (*static_cast<const T*>(data))(width, height, contrast);
        }, SArena_PushCopy(ShaderArena(), &build, 1));
    }
}
