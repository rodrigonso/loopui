#pragma once

#include "loopui/platform/image/image.h"

namespace GPU
{
    namespace Internal
    {
        struct Node;
        struct Program
        {
            const u8* Data;
            u32 Size;
            u64 Key;
            bool Animated;
        };
    }

    struct Shader
    {
        const Internal::Node* Node = nullptr;
        u32 Frame = 0;
        bool Animated = false;
        f32 ResolutionScale = 1;
        explicit operator bool() const { return Node != nullptr; }

        [[nodiscard]] Shader AtScale(f32 scale) const { return { Node, Frame, Animated, scale }; }
    };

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
