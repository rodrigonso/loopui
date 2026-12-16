#pragma once

#include "loopui/platform/image/image.h"
#include "loopui/platform/renderer/types.h"

namespace GPU
{
    struct Input
    {
        Shader Pass = {};
        Image::Handle Texture = {};
        bool Attached = false;

        Input() = default;
        Input(Shader shader) : Pass(shader) {}
        Input(Image::Handle texture) : Texture(texture) {}
    };

    inline Input Source()
    {
        Input input;
        input.Attached = true;
        return input;
    }

    namespace Internal
    {
        Shader MakeShader(Program program, const void* params, u32 bytes, const Input* inputs, u32 count);
    }
}
