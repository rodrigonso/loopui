#pragma once

#include "loopui/ui/ui.h"

namespace UI
{
    struct ShaderResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("shader");
        struct Data { Renderer::Shader Shader; };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    ShaderResult Shader(const SChar* id, Renderer::Shader shader, const ElementOptions& options = {});
}
