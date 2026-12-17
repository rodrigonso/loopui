#include "writer.h"
#include <algorithm>

namespace LoopShader
{
    namespace
    {
        void CheckBindingName(const Token& at, const std::string& name)
        {
            static constexpr std::string_view keywords[] = {
                "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break", "case", "catch",
                "char", "char8_t", "char16_t", "char32_t", "class", "compl", "concept", "const", "consteval", "constexpr",
                "constinit", "const_cast", "continue", "co_await", "co_return", "co_yield", "decltype", "default", "delete",
                "do", "double", "dynamic_cast", "else", "enum", "explicit", "export", "extern", "false", "float", "for",
                "friend", "goto", "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "not", "not_eq",
                "nullptr", "operator", "or", "or_eq", "private", "protected", "public", "register", "reinterpret_cast",
                "requires", "return", "short", "signed", "sizeof", "static", "static_assert", "static_cast", "struct", "switch",
                "template", "this", "thread_local", "throw", "true", "try", "typedef", "typeid", "typename", "union",
                "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq"
            };
            if (std::ranges::find(keywords, name) != std::end(keywords) || name.find("__") != name.npos ||
                (name.size() > 1 && name[0] == '_' && name[1] >= 'A' && name[1] <= 'Z'))
                Fail(at, "'" + name + "' is reserved in C++ shader bindings");
        }

        struct AppUniforms
        {
            static constexpr unsigned slotBytes = 16;
            static constexpr unsigned contextSlots = 2;
            static constexpr unsigned maxParamSlots = 253;
            unsigned bytes = 0;
            std::string copies;

            static std::string Slot(unsigned index, const std::string& scalar = "f32")
            {
                const auto bits = "loop_slots[f.shader_offset + " + std::to_string(index) + "u].bits";
                if (scalar == "u32") return bits;
                return std::string("bitcast<vec4") + scalar.front() + ">(" + bits + ")";
            }

            static std::string FieldDeclaration(const Token& name, std::string type)
            {
                std::string dimensions;
                while (!Scalar(type))
                {
                    const auto [element, count] = Indexed(type);
                    if (!count) Fail(name, "shader parameters must be numeric scalars, vectors, matrices or fixed arrays");
                    dimensions += "[" + std::to_string(count) + "]";
                    type = element;
                }
                if (type == "bool") Fail(name, "shader parameters must be numeric");
                return "    " + type + " " + name.text + dimensions + " = {};\n";
            }

            std::string Value(const Token& at, const std::string& type, const std::string& field)
            {
                if (!Numeric(type))
                {
                    const auto [element, count] = Indexed(type);
                    std::string value = type + "(";
                    for (unsigned i = 0; i < count; ++i)
                    {
                        if (i) value += ", ";
                        value += Value(at, element, field + "[" + std::to_string(i) + "]");
                    }
                    return value + ")";
                }
                if (bytes >= maxParamSlots * slotBytes) Fail(at, "shader uniforms exceed the per-instance limit");
                const auto slot = Slot(contextSlots + bytes / slotBytes, Base(type));
                copies += "    std::memcpy(uniforms + " + std::to_string(bytes) + ", &" + field + ", sizeof(" + field + "));\n";
                bytes += slotBytes;
                return slot + "." + std::string("xyzw", Width(type));
            }
        };
    }

    Result CompileAppShader(std::vector<Source> sources, const std::string& name, bool metal, size_t appSourceCount)
    {
        try
        {
            if (!appSourceCount || appSourceCount > sources.size()) return {{}, "expected an app shader source"};
            const auto module = Parse(Lex({sources.data(), appSourceCount}));
            constexpr std::string_view letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
            if (name.empty() || letters.find(name.front()) == letters.npos ||
                name.find_first_not_of(std::string(letters) + "0123456789_") != name.npos)
                Fail(module.start, "expected a shader identifier");
            CheckBindingName(module.start, name);
            if (!module.resources.empty()) Fail(module.resources.begin()->second.field.name, "declare textures as shade arguments");
            for (const auto& [id, helper] : module.functions)
                if (!helper.attrs.values.empty()) Fail(helper.result.name, "app shaders cannot declare stage entry points");
            constexpr auto expectedShade = "expected fn shade(ctx: ShaderContext, ...) -> vec4f";
            const auto shade = module.functions.find("shade");
            if (shade == module.functions.end()) Fail(module.start, expectedShade);
            const auto& fn = shade->second;
            if (fn.result.name.file != sources.front().filename) Fail(fn.result.name, "declare shade in the main shader, not a module");
            if (fn.params.empty() || fn.params[0].type != "ShaderContext" || fn.result.type != "vec4f")
                Fail(fn.result.name, expectedShade);
            std::string fields, args = "ctx", textures, inputs;
            AppUniforms uniforms;
            std::set<std::string> names;
            auto addField = [&](const Field& field)
            {
                CheckBindingName(field.name, field.name.text);
                if (!names.insert(field.name.text).second) Fail(field.name, "duplicate shader parameter name");
            };
            unsigned count = 0;
            for (size_t i = 1; i < fn.params.size(); ++i)
            {
                const Field& p = fn.params[i];
                if (p.type == SampledTexture)
                {
                    if (count == 4) Fail(p.name, "at most four input textures are supported");
                    const auto texture = "loop_input" + std::to_string(count);
                    textures += "@group(2) @binding(" + std::to_string(5 + count) + ") var " + texture + ": texture_2d<f32>;\n";
                    args += ", " + texture;
                    addField(p);
                    fields += "    Renderer::ShaderInput " + p.name.text + " = " + (count ? "{}" : "Renderer::ShaderSource()") + ";\n";
                    if (count) inputs += ", ";
                    inputs += "p." + p.name.text;
                    ++count;
                    continue;
                }
                if (i != 1 || !module.structs.contains(p.type))
                    Fail(p.name, "expected an optional parameter structure followed by texture_2d<f32> inputs");
                args += ", " + p.type + "(";
                const auto& settings = module.structs.at(p.type).fields;
                for (const Field& f : settings)
                {
                    addField(f);
                    const auto& type = module.ResolveAlias(f.type);
                    fields += AppUniforms::FieldDeclaration(f.name, type);
                    if (&f != &settings.front()) args += ", ";
                    args += uniforms.Value(f.name, type, "p." + f.name.text);
                }
                args += ")";
            }

            sources.push_back({"<loopui>", textures +
                "struct LoopSlot { bits: vec4u }\n"
                "@group(1) @binding(3) var<storage, read> loop_slots: array<LoopSlot>;\n"
                "@fragment\nfn loopui_app_fragment(f: QuadFragment) -> @location(0) vec4f {\n"
                "    let ctx = loopui_shader_context(f, " + AppUniforms::Slot(0) + ", " + AppUniforms::Slot(1) + ");\n"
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
                "};\ninline Renderer::Shader " + name + "(const " + name + "Params&" + (fields.empty() ? "" : " p") + " = {})\n{\n";
            const auto bytes = uniforms.bytes;
            if (bytes) result.header += "    u8 uniforms[" + std::to_string(bytes) + "] = {};\n" + uniforms.copies;
            if (count) result.header += "    const Renderer::ShaderInput inputs[] = { " + inputs + " };\n";
            result.header += "    return Renderer::Internal::MakeShader({ " + symbol + ", sizeof(" + symbol + "), " + symbol + "_key, " +
                (animated ? "true" : "false") + " }, " + (bytes ? "uniforms" : "nullptr") + ", " + std::to_string(bytes) +
                ", " + (count ? "inputs" : "nullptr") + ", " + std::to_string(count) + ");\n}\n}\n";
            return result;
        }
        catch (const Diagnostic& e)
        {
            return {{}, e.message};
        }
    }
}
