#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/image/image.h"

struct SArena;

namespace Renderer
{
    inline constexpr u32 c_shaderMaxParams = 16;
    inline constexpr u32 c_shaderMaxTextures = 4;

    struct ShaderHandle
    {
        u32 Index = 0xFFFFFFFFu;
        u32 Generation = 0;

        constexpr bool operator==(const ShaderHandle&) const = default;
    };

    constexpr bool IsValid(ShaderHandle shader) { return shader.Index != 0xFFFFFFFFu && shader.Generation != 0; }

    enum class ShaderError : u8
    {
        None = 0,
        NotInitialized,
        InvalidArgument,
        MissingSource,
        CapacityExceeded,
        CompileFailed,
        PipelineFailed,
    };

    struct ShaderFloat4
    {
        f32 X = 0.0f;
        f32 Y = 0.0f;
        f32 Z = 0.0f;
        f32 W = 0.0f;
    };

    // Fragment shader definition compiled for the active renderer backend (D3D11 HLSL on Windows,
    // Metal Shading Language on macOS). Define the fragment entry point with
    // `LOOPUI_SHADER_MAIN(input)` returning premultiplied RGBA; LoopUI applies rounded-corner
    // antialiasing, the active clip stack, and the opacity stack automatically.
    struct ShaderDesc
    {
        // UTF-8 HLSL fragment source (ps_5_0) used on Windows. Length 0 means null-terminated.
        const char* Hlsl = nullptr;
        u32 HlslLength = 0;

        // UTF-8 Metal Shading Language fragment source used on macOS. Length 0 means null-terminated.
        const char* Metal = nullptr;
        u32 MetalLength = 0;

        // Optional UTF-8 label used in compile diagnostics and GPU debug captures.
        const char* Name = nullptr;

        // When true, DrawShader snapshots the rendered pixels behind the quad before running the
        // shader so `LoopUISampleBackdrop(input, uv)` can read and distort live UI content.
        u8 UsesBackdrop : 1 = false;
    };

    struct ShaderCreateResult
    {
        ShaderHandle Shader = {};
        ShaderError Error = ShaderError::None;
        SString Message = {};

        bool Succeeded() const { return IsValid(Shader); }
    };

    struct ShaderParams
    {
        f32 Time = 0.0f;
        ShaderFloat4 Values[c_shaderMaxParams] = {};
        Image::Handle Textures[c_shaderMaxTextures] = {};

        ShaderParams& SetTime(f32 seconds)
        {
            Time = seconds;
            return *this;
        }

        ShaderParams& Set(u32 index, f32 x, f32 y = 0.0f, f32 z = 0.0f, f32 w = 0.0f)
        {
            if (index < c_shaderMaxParams) Values[index] = { x, y, z, w };
            return *this;
        }

        ShaderParams& SetColor(u32 index, Color color)
        {
            if (index < c_shaderMaxParams)
            {
                Values[index] = {
                    color.R / 255.0f,
                    color.G / 255.0f,
                    color.B / 255.0f,
                    color.A / 255.0f,
                };
            }
            return *this;
        }

        ShaderParams& SetTexture(u32 slot, Image::Handle image)
        {
            if (slot < c_shaderMaxTextures) Textures[slot] = image;
            return *this;
        }
    };

    ShaderCreateResult CreateShader(const ShaderDesc& desc, SArena* errorArena = nullptr);
    void DestroyShader(ShaderHandle* shader);
}
