#pragma once

#include "loopui/platform/image/image.h"
#include "loopui/platform/renderer/types.h"

namespace GPU
{
    struct Input
    {
        enum class Kind : u8 { Image, Pass, Source };
        Kind Type = Kind::Image;
        union
        {
            Image::Handle Texture;
            Shader Pass;
            ShaderOutput Capture;
        };

        Input() : Texture{} {}
        Input(Image::Handle texture) : Texture(texture) {}
        Input(Shader shader) : Type(Kind::Pass), Pass(shader) {}
        explicit Input(ShaderOutput capture) : Type(Kind::Source), Capture(capture) {}

        [[nodiscard]] Input AtScale(f32 scale) const;
        [[nodiscard]] Input WithFormat(ShaderFormat format) const;
    };

    inline Input Source() { return Input(ShaderOutput{}); }

    namespace Internal
    {
        Shader MakeShader(Program program, const void* params, u32 bytes, const Input* inputs, u32 count);
    }
}
