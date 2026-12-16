#include "writer.h"

namespace LoopShader
{
    namespace
    {
        using std::string;

        string ResourceClass(const Resource& r)
        {
            if (r.space == "uniform" || r.space == "storage") return "buffer";
            return r.field.type == "sampler" ? "sampler" : "texture";
        }

        string Attribute(const Field& f, bool vertex, bool output)
        {
            const auto& a = f.attrs;
            if (a.Get("builtin") == "position") return "[[position]]";
            if (a.Get("builtin") == "global_invocation_id") return "[[thread_position_in_grid]]";
            if (a.Get("builtin") == "clip_distances") return "[[clip_distance]] [4]";
            const auto location = a.Get("location");
            if (vertex && !output) return "[[attribute(" + location + ")]]";
            if (!vertex && output)
            {
                const auto index = a.Has("blend_src") ? ", index(" + a.Get("blend_src") + ")" : "";
                return "[[color(" + location + ")" + index + "]]";
            }
            return "[[user(loc" + location + "), " + (a.Has("interpolate") ? "flat" : "center_perspective") + "]]";
        }

        void Append(string& list, const string& item)
        {
            if (!list.empty()) list += ", ";
            list += item;
        }

        class MslWriter : public Writer
        {
            void Parameters(const Function& fn, string& params, bool entry)
            {
                for (const auto& name : fn.resources)
                {
                    const auto& r = module.resources.at(name);
                    auto type = Type(r.field.type);
                    if (r.space == "uniform") type = "constant " + type + "&";
                    auto param = type + " g_" + name;
                    if (entry) param += " [[" + ResourceClass(r) + "(" + std::to_string(r.slot) + ")]]";
                    Append(params, param);
                }
            }

            // Flatten WGSL parameters into one stage_in plus separate builtins.
            // Keep the original value types inside helpers, including float4 clip planes.
            void Entry(const Function& fn)
            {
                const bool vertex = fn.attrs.Has("vertex");
                const bool compute = fn.attrs.Has("compute");
                const auto& name = fn.result.name.text;
                string inputs, params, args;
                auto input = [&](const Field& f) {
                    const auto attr = Attribute(f, vertex, false);
                    if (f.attrs.Has("builtin"))
                    {
                        const auto id = "in_" + f.attrs.Get("builtin");
                        Append(params, Type(f.type) + " " + id + " " + attr);
                        return id;
                    }
                    const auto id = "loc" + f.attrs.Get("location");
                    inputs += "    " + Type(f.type) + " " + id + " " + attr + ";\n";
                    return "stage." + id;
                };
                for (const auto& p : fn.params)
                {
                    if (auto it = module.structs.find(p.type); it != module.structs.end())
                    {
                        string fields;
                        for (const auto& f : it->second.fields)
                            Append(fields, input(f));
                        Append(args, Type(p.type) + "{" + fields + "}");
                    }
                    else
                        Append(args, input(p));
                }
                if (!inputs.empty())
                {
                    out << "struct Input_" << name << " {\n" << inputs << "};\n";
                    Append(params, "Input_" + name + " stage [[stage_in]]");
                }
                Parameters(fn, params, true);
                for (const auto& r : fn.resources)
                    Append(args, "g_" + r);

                const bool returns = fn.result.type != "void";
                string values;
                if (returns)
                {
                    out << "struct Output_" << name << " {\n";
                    auto output = [&](const Field& f, const string& value) {
                        const bool clip = f.attrs.Get("builtin") == "clip_distances";
                        out << "    " << (clip ? "float" : Type(f.type)) << " m_" << f.name.text << " " << Attribute(f, vertex, true)
                            << ";\n";
                        if (clip)
                            Append(values, "{" + value + ".x, " + value + ".y, " + value + ".z, " + value + ".w}");
                        else
                            Append(values, value);
                    };
                    if (auto it = module.structs.find(fn.result.type); it != module.structs.end())
                    {
                        for (const auto& f : it->second.fields)
                            output(f, "result.m_" + f.name.text);
                    }
                    else
                        output(fn.result, "result");
                    out << "};\n";
                }
                if (compute) out << "[[max_total_threads_per_threadgroup(" << WorkgroupSize(fn) << ")]] ";
                const auto stage = compute ? "kernel" : vertex ? "vertex" : "fragment";
                out << stage << " " << (returns ? "Output_" + name : "void") << " " << name << "(" << params << ") {\n    ";
                if (returns) out << "const auto result = ";
                out << "fn_" << name << "(" << args << ");\n";
                if (returns) out << "    return Output_" << name << "{" << values << "};\n";
                out << "}\n\n";
            }

          public:
            explicit MslWriter(const Module& m) : Writer(m, true) {}
            string Run()
            {
                std::set<std::pair<string, unsigned>> used;
                for (const auto& [name, r] : module.resources)
                {
                    CheckLayout(r);
                    const auto kind = ResourceClass(r);
                    if (!used.emplace(kind, r.slot).second)
                        Fail(r.field.name, "overlapping Metal " + kind + " slot " + std::to_string(r.slot));
                    if (r.slot >= (kind == "buffer" ? 31u : kind == "sampler" ? 16u : 128u))
                        Fail(r.field.name, kind + " slot exceeds Metal limits");
                }
                out << "#include <metal_stdlib>\nusing namespace metal;\n\n";
                Arrays();
                for (const auto& [name, st] : module.structs)
                {
                    if (!st.used) continue;
                    out << "struct T_" << name << " {\n";
                    for (const auto& f : st.fields)
                        out << "    " << Type(f.type) << " m_" << f.name.text << ";\n";
                    out << "};\n";
                }
                Constants();
                out << "\n";
                for (const auto& name : module.order)
                {
                    const auto& fn = module.functions.at(name);
                    string params;
                    for (const auto& p : fn.params)
                        Append(params, Type(p.type) + " v_" + p.name.text);
                    Parameters(fn, params, false);
                    // Internal linkage keeps shared modules local to each AIR file.
                    out << "static inline " << Type(fn.result.type) << " fn_" << name << "(" << params << ") ";
                    Block(fn.body, "");
                    out << "\n";
                    if (!fn.attrs.values.empty()) Entry(fn);
                }
                return out.str();
            }
        };
    }

    std::string WriteMsl(const Module& module) { return MslWriter(module).Run(); }

    Result CompileMsl(std::span<const Source> sources, const Bindings& bindings)
    {
        try
        {
            return {WriteMsl(Validate(sources, bindings)), {}};
        }
        catch (const Diagnostic& error)
        {
            return {{}, error.message};
        }
    }
}
