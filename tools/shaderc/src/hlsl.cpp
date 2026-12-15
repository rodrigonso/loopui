#include "writer.h"

namespace shaderc
{
    namespace
    {
        using std::string;

        string Semantic(const Attributes& attrs, bool target = false)
        {
            if (attrs.Has("blend_src")) return " : SV_Target" + attrs.Get("blend_src");
            if (attrs.Has("location")) return string(target ? " : SV_Target" : " : LOC") + attrs.Get("location");
            if (attrs.Get("builtin") == "position") return " : SV_Position";
            if (attrs.Get("builtin") == "clip_distances") return " : SV_ClipDistance";
            if (attrs.Get("builtin") == "global_invocation_id") return " : SV_DispatchThreadID";
            return "";
        }

        char RegisterClass(const Resource& r)
        {
            if (r.space == "uniform") return 'b';
            if (r.field.type == "sampler") return 's';
            return r.field.type.starts_with("texture_storage") ? 'u' : 't';
        }

        class HlslWriter : public Writer
        {
            void Struct(const Structure& st)
            {
                const auto& name = st.name.text;
                out << "struct T_" << name << " {\n";
                // FXC packs signatures in declaration order. Keep vertex-only planes
                // after the varyings shared with the pixel shader.
                for (bool clip : {false, true})
                    for (const auto& f : st.fields)
                    {
                        if ((f.attrs.Get("builtin") == "clip_distances") != clip) continue;
                        out << "    " << (f.attrs.Has("interpolate") ? "nointerpolation " : "") << Type(f.type) << " m_" << f.name.text
                            << Semantic(f.attrs, st.fragmentOutput) << ";\n";
                    }
                out << "};\n";
                if (!module.referenced.contains(name)) return;
                out << "T_" << name << " make_" << name << "(";
                for (const auto& f : st.fields)
                    out << (&f == &st.fields.front() ? "" : ", ") << Type(f.type) << " a_" << f.name.text;
                out << ") {\n    T_" << name << " result;\n";
                for (const auto& f : st.fields)
                    out << "    result.m_" << f.name.text << " = a_" << f.name.text << ";\n";
                out << "    return result;\n}\n\n";
            }
            void FunctionBody(const Function& fn)
            {
                if (fn.attrs.Has("compute"))
                {
                    WorkgroupSize(fn);
                    const auto& group = fn.attrs.values.at("workgroup_size");
                    out << "[numthreads(" << group[0].text << ", " << (group.size() > 1 ? group[1].text : "1") << ", "
                        << (group.size() > 2 ? group[2].text : "1") << ")]\n";
                }
                out << Type(fn.result.type) << " " << (fn.attrs.values.empty() ? "fn_" : "") << fn.result.name.text << "(";
                for (const auto& p : fn.params)
                    out << (&p == &fn.params.front() ? "" : ", ") << (p.attrs.Has("interpolate") ? "nointerpolation " : "") << Type(p.type)
                        << " v_" << p.name.text << Semantic(p.attrs);
                out << ")" << Semantic(fn.result.attrs, fn.attrs.Has("fragment")) << " ";
                Block(fn.body, "");
                out << "\n";
            }

          public:
            explicit HlslWriter(const Module& m) : Writer(m, false) {}
            string Run()
            {
                for (const auto& [name, st] : module.structs)
                    Struct(st);
                for (const auto& c : module.constants)
                    out << "static const " << Type(c.type) << " g_" << c.token.text << " = " << Expression(c.expr) << ";\n";
                std::set<std::pair<char, unsigned>> used;
                for (const auto& [name, resource] : module.resources)
                {
                    const auto& f = resource.field;
                    const char kind = RegisterClass(resource);
                    CheckLayout(resource);
                    if (!used.emplace(kind, resource.slot).second)
                        Fail(f.name, "overlapping HLSL register " + string(1, kind) + std::to_string(resource.slot));
                    if (resource.slot >= (kind == 's' ? 16u : kind == 'b' ? 14u : kind == 'u' ? 8u : 128u))
                        Fail(f.name, "register exceeds SM5 limits");
                    if (!module.referenced.contains(name)) continue;
                    if (resource.space == "uniform")
                        out << "cbuffer cb_" << f.name.text << " : register(b" << resource.slot << ") { " << Type(f.type) << " g_"
                            << f.name.text << "; };\n";
                    else
                        out << Type(f.type) << " g_" << f.name.text << " : register(" << kind << resource.slot << ");\n";
                }
                out << "\n";
                for (const auto& name : module.order)
                    FunctionBody(module.functions.at(name));
                const string helper =
                    "uint2 wg_dimensions(Texture2D<float4> t) { uint w, h; t.GetDimensions(w, h); return uint2(w, h); }\n";
                return (dimensions ? helper : "") + out.str();
            }
        };
    }

    Result CompileHlsl(std::span<const Source> sources, const Bindings& bindings)
    {
        try
        {
            return {HlslWriter(Validate(sources, bindings)).Run(), {}};
        }
        catch (const Diagnostic& error)
        {
            return {{}, error.message};
        }
    }
}
