#include "writer.h"

namespace LoopShader
{
    Result CompileAppShader(std::vector<Source> sources, const std::string& name, bool metal)
    {
        try
        {
            if (sources.empty()) return {{}, "expected an app shader source"};
            const auto module = Parse(Lex({sources.data(), 1}));
            constexpr std::string_view letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
            if (name.empty() || letters.find(name.front()) == letters.npos ||
                name.find_first_not_of(std::string(letters) + "0123456789_") != name.npos)
                Fail(module.start, "expected a shader identifier");
            if (!module.resources.empty()) Fail(module.resources.begin()->second.field.name, "declare textures as shade arguments");
            for (const auto& [id, helper] : module.functions)
                if (!helper.attrs.values.empty()) Fail(helper.result.name, "app shaders cannot declare stage entry points");
            if (!module.functions.contains("shade")) Fail(module.start, "expected fn shade(ctx: ShaderContext, ...) -> vec4f");
            const auto& fn = module.functions.at("shade");
            if (fn.params.empty() || fn.params[0].type != "ShaderContext" || fn.result.type != "vec4f")
                Fail(fn.result.name, "expected fn shade(ctx: ShaderContext, ...) -> vec4f");
            std::string fields, args = "ctx", uniforms, textures, inputs, pack;
            std::set<std::string> names;
            auto addField = [&](const Field& field)
            {
                if (!names.insert(field.name.text).second) Fail(field.name, "duplicate shader parameter name");
            };
            unsigned count = 0, slots = 0;
            for (size_t i = 1; i < fn.params.size(); ++i)
            {
                const Field& p = fn.params[i];
                if (p.type == SampledTexture)
                {
                    if (count == 4) Fail(p.name, "at most four input textures are supported");
                    const auto index = std::to_string(count);
                    const auto texture = "loop_input" + index;
                    textures += "@group(2) @binding(" + std::to_string(5 + count) + ") var " + texture + ": texture_2d<f32>;\n";
                    args += ", " + texture;
                    addField(p);
                    fields += "    GPU::Input " + p.name.text + " = " + (count ? "{}" : "GPU::Source()") + ";\n";
                    if (count) inputs += ", ";
                    inputs += "p." + p.name.text;
                    ++count;
                    continue;
                }
                if (i != 1 || !module.structs.contains(p.type))
                    Fail(p.name, "expected an optional parameter structure followed by texture_2d<f32> inputs");
                args += ", " + p.type + "(";
                for (const Field& f : module.structs.at(p.type).fields)
                {
                    const auto& t = f.type;
                    const int width = Width(t);
                    const auto scalar = Vector(t) ? std::string(1, t.back()) + "32" : t;
                    if (scalar != "f32" && scalar != "i32" && scalar != "u32")
                        Fail(f.name, "shader parameters must be numeric scalars or vectors");
                    if (slots >= 253) Fail(f.name, "shader uniforms exceed the Metal inline buffer limit");
                    const std::string slot = "p" + std::to_string(slots);
                    addField(f);
                    fields += "    " + scalar + " " + f.name.text;
                    if (width > 1) fields += "[" + std::to_string(width) + "]";
                    fields += " = {};\n";
                    pack += "    std::memcpy(uniforms + " + std::to_string(slots * 16) + ", &p." + f.name.text +
                            ", sizeof(p." + f.name.text + "));\n";
                    uniforms += "    " + slot + ": vec4" + scalar.front() + ",\n";
                    if (slots++) args += ", ";
                    args += "loop_uniforms." + slot + "." + std::string("xyzw", width);
                }
                args += ")";
            }

            sources.push_back({"<loopui>", textures +
                "struct LoopUniforms {\n    geometry: vec4f,\n    frame: vec4f,\n" + uniforms +
                "}\n@group(1) @binding(3) var<uniform> loop_uniforms: LoopUniforms;\n"
                "@fragment\nfn loopui_app_fragment(f: QuadFragment) -> @location(0) vec4f {\n"
                "    let g = loop_uniforms.geometry;\n"
                "    let t = loop_uniforms.frame;\n"
                "    let ctx = ShaderContext(f.uv, f.uv * g.xy, g.xy, g.zw, t.x, t.y, t.z, t.w);\n"
                "    let color = saturate(shade(" + args + "));\n"
                "    return vec4f(color.rgb * color.a, color.a) * f.color * clip_coverage(f.position.xy, f.mask);\n"
                "}\n"});
            const auto validated = Validate(sources, {});
            const auto& members = validated.structs.at("ShaderContext").referencedMembers;
            const bool animated = members.contains("time") || members.contains("delta");
            Result result;
            result.code = metal ? WriteMsl(validated) : WriteHlsl(validated);
            const std::string symbol = "g_loopui_shader_" + name;
            result.header =
                "#pragma once\n#include <cstring>\n#include \"loopui/platform/renderer/shader.h\"\n#include \"" + name + ".data.h\"\n\n"
                "namespace Shaders\n{\nstruct " + name + "Params\n{\n" + fields +
                "};\ninline GPU::Shader " + name + "(const " + name + "Params&" + (fields.empty() ? "" : " p") + " = {})\n{\n";
            if (slots) result.header += "    u8 uniforms[" + std::to_string(slots * 16) + "] = {};\n" + pack;
            if (count) result.header += "    const GPU::Input inputs[] = { " + inputs + " };\n";
            result.header += "    return GPU::Internal::MakeShader({ " + symbol + ", sizeof(" + symbol + "), " + symbol + "_key, " +
                (animated ? "true" : "false") + " }, " + (slots ? "uniforms" : "nullptr") + ", " + std::to_string(slots * 16) +
                ", " + (count ? "inputs" : "nullptr") + ", " + std::to_string(count) + ");\n}\n}\n";
            return result;
        }
        catch (const Diagnostic& e)
        {
            return {{}, e.message};
        }
    }
}
