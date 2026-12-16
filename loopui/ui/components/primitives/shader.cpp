#include "loopui/pch.h"
#include "loopui/ui/components/primitives/shader.h"
#include "loopui/ui/ui_internal.h"

namespace UI
{
    Json::Value ShaderResult::CaptureData(const Data& data, SArena* arena)
    {
        auto value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("animated"), Json::MakeBool(data.Shader.Animated));
        return value;
    }

    ShaderResult Shader(const SChar* id, Renderer::Shader shader, const ElementOptions& options)
    {
        S_FAIL_IF(!shader, S("UI::Shader requires a shader"));
        ElementOptions box = options;
        box.Style.RenderBackground = [](Element* element)
        {
            DefaultRenderBackground(element);
            Internal::DrawElementShader(element, element->DataAs<ShaderResult>().Shader, false);
        };
        auto& element = MakeElement<ShaderResult>(id, box);
        element.DataAs<ShaderResult>().Shader = shader;
        return MakeResult<ShaderResult>(ResultFromElement(&element));
    }
}
