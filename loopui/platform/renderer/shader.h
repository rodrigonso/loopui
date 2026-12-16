#pragma once

#include "loopui/platform/image/image.h"
#include "loopui/platform/renderer/types.h"

namespace Renderer
{
    struct ShaderInput
    {
        enum class Kind : u8 { Image, Pass, Source };
        Kind Type = Kind::Image;
        union
        {
            Image::Handle Texture;
            Shader Pass;
            ShaderOutput Capture;
        };

        ShaderInput() : Texture{} {}
        ShaderInput(Image::Handle texture) : Texture(texture) {}
        ShaderInput(Shader shader) : Type(Kind::Pass), Pass(shader) {}
        explicit ShaderInput(ShaderOutput capture) : Type(Kind::Source), Capture(capture) {}

        [[nodiscard]] ShaderInput AtScale(f32 scale) const;
        [[nodiscard]] ShaderInput WithFormat(ShaderFormat format) const;
    };

    inline ShaderInput ShaderSource() { return ShaderInput(ShaderOutput{}); }

    namespace Internal
    {
        Shader MakeShader(ShaderProgram program, const void* params, u32 bytes, const ShaderInput* inputs, u32 count);
    }
}
