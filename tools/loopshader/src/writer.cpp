#include "writer.h"

namespace LoopShader
{
    using std::string;

    // Both targets can store short scalar arrays in registers, including vertex clip distances.
    static bool Packed(const IndexedType& type)
    {
        return type.count >= 2 && type.count <= 4 && Scalar(type.element);
    }

    static bool WrappedArray(const string& type)
    {
        const auto array = Array(type);
        return array.count && !Packed(array);
    }

    static string Arguments(std::span<const string> args)
    {
        string text;
        for (const auto& arg : args)
        {
            if (!text.empty()) text += ", ";
            text += arg;
        }
        return text;
    }

    static string Parenthesize(const Expr& e, const string& text)
    {
        if (e.kind == Expr::Binary && text.starts_with('(')) return text;
        return "(" + text + ")";
    }

    bool Writer::NeedsStatements(const Expr& e, bool conditional) const
    {
        // Nested writes need ordered temporaries. Guard reads and division only
        // when short-circuit evaluation might skip them.
        if (e.symbol == Expr::Symbol::Function && (conditional || module.functions.at(e.token.text).HasSideEffects())) return true;
        if (conditional && (e.kind == Expr::Index || e.token.text == "/" || e.token.text == "%" ||
                            (e.symbol == Expr::Symbol::Builtin && e.token.text.starts_with("texture"))))
            return true;
        if (e.kind == Expr::Binary && (e.token.text == "&&" || e.token.text == "||"))
            return NeedsStatements(e.args[0], conditional) || NeedsStatements(e.args[1], true);
        for (const auto& arg : e.args)
            if (NeedsStatements(arg, conditional)) return true;
        return false;
    }

    string Writer::Type(const string& type) const
    {
        if (type == "void" || type == "bool") return type;
        if (type == "f32") return "float";
        if (type == "u32") return "uint";
        if (type == "i32") return "int";
        if (Matrix(type)) return "float" + type.substr(3, 3);
        if (type == "sampler") return metal ? "sampler" : "SamplerState";
        if (type == SampledTexture) return metal ? "texture2d<float, access::sample>" : "Texture2D<float4>";
        if (type == StorageTexture) return metal ? "texture2d<float, access::write>" : "RWTexture2D<float4>";
        if (const auto indexed = Indexed(type); !indexed.element.empty())
        {
            const auto element = Type(indexed.element);
            if (Packed(indexed)) return element + std::to_string(indexed.count);
            if (indexed.count) return "A_" + indexed.element + "_" + std::to_string(indexed.count);
            return metal ? "const device " + element + "*" : "StructuredBuffer<" + element + ">";
        }
        return "T_" + type;
    }

    void Writer::Arrays()
    {
        // Wrap fixed arrays so both targets can pass, return and assign them by value.
        for (const auto& array : module.valueArrays)
        {
            const auto info = Array(array);
            if (Packed(info)) continue;
            const auto name = Type(array);
            const auto element = Type(info.element);
            const auto n = info.count;
            out << "struct " << name << " { " << element << " items[" << n << "]; };\n";
            if (metal || !module.referenced.contains(array)) continue;
            out << name << " make_" << name << "(";
            for (unsigned i = 0; i < n; ++i) out << (i ? ", " : "") << element << " a" << i;
            out << ") {\n    " << name << " result = {{";
            for (unsigned i = 0; i < n; ++i) out << (i ? ", " : "") << "a" << i;
            out << "}};\n    return result;\n}\n";
        }
    }

    void Writer::Constants()
    {
        for (const auto& c : module.constants)
            out << (metal ? "constant " : "static const ") << Type(c.type) << " g_" << c.token.text << " = " << Expression(c.expr, "") << ";\n";
    }

    string Writer::Construct(const Expr& e, std::span<const string> args) const
    {
        const auto type = Type(e.type);
        if (args.empty()) return metal ? type + "{}" : "((" + type + ")0)";
        if (e.symbol == Expr::Symbol::Structure)
            return metal ? type + "{" + Arguments(args) + "}" : "make_" + e.type + "(" + Arguments(args) + ")";
        if (WrappedArray(e.type))
            return metal ? type + "{{" + Arguments(args) + "}}" : "make_" + type + "(" + Arguments(args) + ")";
        if (!metal && args.size() == 1) return "((" + type + ")(" + args[0] + "))";
        if (metal && Matrix(e.type) && Scalar(e.args.front().type))
        {
            const auto column = Type(ColumnType(e.type));
            const auto rows = Rows(e.type);
            string columns;
            for (int c = 0; c < Columns(e.type); ++c)
            {
                if (c) columns += ", ";
                columns += column + "(" + Arguments(args.subspan(c * rows, rows)) + ")";
            }
            return type + "(" + columns + ")";
        }
        return type + "(" + Arguments(args) + ")";
    }

    string Writer::Call(const Expr& e, const string& pad)
    {
        const auto& name = e.token.text;
        std::vector<string> args;
        for (const auto& arg : e.args)
            args.push_back(Expression(arg, pad));
        if (e.symbol == Expr::Symbol::Structure || e.symbol == Expr::Symbol::Constructor)
            return Construct(e, args);
        if (e.symbol == Expr::Symbol::Function)
        {
            if (metal)
                for (const auto& r : module.functions.at(name).resources)
                    args.push_back("g_" + r);
            return "fn_" + name + "(" + Arguments(args) + ")";
        }
        if (name == "select" && (!metal || e.args[2].type == "bool"))
            return "(" + args[2] + " ? " + args[1] + " : " + args[0] + ")";
        if (name == "textureDimensions")
        {
            if (metal) return "uint2(" + args[0] + ".get_width(), " + args[0] + ".get_height())";
            dimensions = true;
            return "wg_dimensions(" + args[0] + ")";
        }
        if (name == "textureLoad")
            return metal ? args[0] + ".read(uint2(" + args[1] + "), " + args[2] + ")" : args[0] + ".Load(int3(" + args[1] + ", " + args[2] + "))";
        if (name == "textureStore")
            return metal ? args[0] + ".write(" + args[2] + ", uint2(" + args[1] + "))" : args[0] + "[" + args[1] + "] = " + args[2];
        if (name == "textureSample" || name == "textureSampleLevel")
        {
            const auto method = metal ? ".sample" : name == "textureSample" ? ".Sample" : ".SampleLevel";
            if (metal && name == "textureSampleLevel") args[3] = "level(" + args[3] + ")";
            return args[0] + method + "(" + Arguments(std::span(args).subspan(1)) + ")";
        }

        string callee = name;
        if (name == "inverseSqrt") callee = "rsqrt";
        else if (name == "dpdx") callee = metal ? "dfdx" : "ddx";
        else if (name == "dpdy") callee = metal ? "dfdy" : "ddy";
        else if (name == "mix" && !metal) callee = "lerp";
        else if (name == "fract" && !metal) callee = "frac";
        else if (name == "round" && metal) callee = "rint";
        else if (name == "sign")
        {
            const bool integer = Base(e.type) == "i32";
            if (metal && integer) return "clamp(" + args[0] + ", -1, 1)";
            if (!metal && !integer) return Type(e.type) + "(sign(" + args[0] + "))";
        }
        return callee + "(" + Arguments(args) + ")";
    }

    string Writer::Expression(const Expr& e, const string& pad)
    {
        const auto& s = e.token.text;
        switch (e.kind)
        {
        case Expr::Literal:
            if (metal && e.type == "f32")
            {
                if (s.find_first_of(".eE") == string::npos) return s.substr(0, s.size() - 1) + ".0f";
                if (!s.ends_with('f')) return s + "f";
            }
            return s.ends_with('i') ? s.substr(0, s.size() - 1) : s;
        case Expr::Name:
            return (e.symbol == Expr::Symbol::Global ? "g_" : "v_") + s;
        case Expr::Call: {
            const auto call = Call(e, pad);
            // WGSL evaluates arguments (including both select values) in source order.
            if (e.symbol != Expr::Symbol::Function || !module.functions.at(s).HasSideEffects()) return call;
            const auto id = "wg_value" + std::to_string(temporary++);
            out << pad << "const " << Type(e.type) << " " << id << " = " << call << ";\n";
            return id;
        }
        case Expr::Unary:
            return "(" + s + Expression(e.args[0], pad) + ")";
        case Expr::Member:
            return Expression(e.args[0], pad) + "." + (Vector(e.args[0].type) ? "" : "m_") + s;
        case Expr::Index: {
            auto value = Expression(e.args[0], pad);
            if (WrappedArray(e.args[0].type)) value += ".items";
            return value + "[" + Expression(e.args[1], pad) + "]";
        }
        case Expr::Binary: {
            const auto lhs = Expression(e.args[0], pad);
            if (!pad.empty() && (s == "&&" || s == "||") && NeedsStatements(e.args[1], true))
            {
                const auto id = "wg_cond" + std::to_string(temporary++);
                out << pad << "bool " << id << " = " << lhs << ";\n";
                out << pad << "if (" << (s == "||" ? "!" : "") << id << ") {\n";
                const auto rhs = Expression(e.args[1], pad + "    ");
                out << pad << "    " << id << " = " << rhs << ";\n" << pad << "}\n";
                return id;
            }
            const auto rhs = Expression(e.args[1], pad);
            // Store WGSL columns as HLSL rows, so indexing and constructors agree.
            if (!metal && s == "*" && (Matrix(e.args[0].type) || Matrix(e.args[1].type)) &&
                !Scalar(e.args[0].type) && !Scalar(e.args[1].type))
                return "mul(" + rhs + ", " + lhs + ")";
            string op = s;
            if (metal && s == "%" && Base(e.type) == "f32")
                return "fmod(" + lhs + ", " + rhs + ")";
            // FXC evaluates both operands of && and ||. Avoid bool-to-int conversions.
            if (!metal && e.type == "bool" && (s == "&" || s == "|")) op += s;
            return "(" + lhs + " " + op + " " + rhs + ")";
        }
        }
        Fail(e.token, "unsupported expression");
    }

    // SM5 cannot dynamically address a vector component for writing. Select
    // the changed lane instead of forcing FXC to unroll the enclosing loop.
    string Writer::MaskedWrite(const Statement& s, const string& pad, unsigned width)
    {
        const auto& vector = s.target->args[0];
        const auto& index = s.target->args[1];
        const auto target = Expression(vector, pad);
        const auto lanes = width == 2 ? "(0, 1)" : width == 3 ? "(0, 1, 2)" : "(0, 1, 2, 3)";
        const auto mask = Type(index.type) + std::to_string(width) + lanes + " == " + Expression(index, pad);
        auto value = s.expr.Empty() ? "1" : Expression(s.expr, pad);
        if (s.op != "=") value = "(" + target + " " + s.op.front() + " " + value + ")";
        return target + " = ((" + mask + ") ? " + value + " : " + target + ")";
    }

    string Writer::SimpleStatement(const Statement& s, const string& pad)
    {
        if (s.kind == Statement::Break || s.kind == Statement::Continue) return s.token.text;
        if (s.kind == Statement::Discard) return metal ? "discard_fragment()" : "discard";
        if (!metal && s.target && s.target->kind == Expr::Index && !s.target->args[1].integer)
        {
            const auto indexed = Indexed(s.target->args[0].type);
            if (Packed(indexed)) return MaskedWrite(s, pad, indexed.count);
        }

        const auto target = s.target ? Expression(*s.target, pad) : "";
        string expr;
        if (s.expr.kind == Expr::Call) expr = Call(s.expr, pad);
        else if (!s.expr.Empty()) expr = Expression(s.expr, pad);
        if (s.IsDeclaration())
        {
            if (expr.empty()) expr = metal ? "{}" : "(" + Type(s.type) + ")0";
            return (s.kind == Statement::Let ? "const " : "") + Type(s.type) + " v_" + s.token.text + " = " + expr;
        }
        if (!metal && s.op == "*=" && Matrix(s.expr.type))
            return target + " = mul(" + expr + ", " + target + ")";
        if (s.target) return target + (expr.empty() ? s.op : " " + s.op + " " + expr);
        if (s.kind == Statement::Return) return expr.empty() ? "return" : "return " + expr;
        return expr;
    }

    void Writer::Loop(const Statement& s, const string& indent)
    {
        // FXC puts a for initializer's declaration in the enclosing scope.
        const bool scoped = !metal && s.initializer && s.initializer->IsDeclaration();
        if (scoped) out << indent << "{\n";
        const auto pad = scoped ? indent + "    " : indent;
        const auto init = s.initializer ? SimpleStatement(*s.initializer, pad) : "";
        const bool lowerUpdate = s.update && (NeedsStatements(s.update->expr) ||
                                              (s.update->target && NeedsStatements(*s.update->target)));
        const bool lowerTest = lowerUpdate || NeedsStatements(s.expr);
        const auto condition = lowerTest || s.expr.Empty() ? "" : Expression(s.expr, pad);
        string first, update;
        if (lowerUpdate)
        {
            // An update requiring temporaries runs before the next test, even after continue.
            first = "wg_first" + std::to_string(temporary++);
            out << pad << "bool " << first << " = true;\n";
            update = first + " = false";
        }
        else if (s.update)
            update = SimpleStatement(*s.update, pad);

        out << pad;
        if (!metal) out << ((s.exits & (Next | Continues)) ? "[loop] " : "[unroll] ");
        if (s.initializer || s.update)
            out << "for (" << init << "; " << condition << "; " << update << ") ";
        else
            out << "while " << (condition.empty() ? "(true)" : Parenthesize(s.expr, condition)) << " ";

        const auto inner = pad + "    ";
        out << "{\n";
        if (lowerUpdate)
        {
            out << inner << "if (!" << first << ") {\n";
            const auto step = SimpleStatement(*s.update, inner + "    ");
            out << inner << "    " << step << ";\n" << inner << "}\n";
        }
        if (lowerTest && !s.expr.Empty())
        {
            const auto test = Expression(s.expr, inner);
            out << inner << "if (!(" << test << ")) break;\n";
        }
        Statements(s.body, inner);
        out << pad << "}\n";
        if (scoped) out << indent << "}\n";
    }

    void Writer::Switch(const Statement& s, const string& pad, const string& outerContinue)
    {
        // FXC forbids continue inside switch. Carry it through nested switches to the enclosing loop.
        const bool defer = !metal && (s.exits & Continues);
        string flag = outerContinue;
        if (defer && flag.empty())
        {
            flag = "wg_continue" + std::to_string(temporary++);
            out << pad << "bool " << flag << " = false;\n";
        }
        const auto expr = Expression(s.expr, pad);
        out << pad;
        // FXC otherwise reports an uninitialized return value on paths that exit the switch.
        if (!metal && (s.exits & Returns) && (s.exits & (Next | Breaks | Continues))) out << "[flatten] ";
        out << "switch (" << expr << ") {\n";
        for (const auto& clause : s.cases)
        {
            for (const auto& selector : clause.selectors)
            {
                if (selector.Empty()) out << pad << "default:\n";
                else out << pad << "case " << *selector.integer << (selector.type == "u32" ? "u" : "") << ":\n";
            }
            out << pad << "{\n";
            Statements(clause.body, pad + "    ", flag);
            if (clause.exits & Next) out << pad << "    break;\n";
            out << pad << "}\n";
        }
        out << pad << "}\n";
        if (defer) out << pad << "if (" << flag << ") " << (outerContinue.empty() ? "continue" : "break") << ";\n";
    }

    void Writer::Statements(const std::vector<Statement>& body, const string& pad, const string& continueFlag)
    {
        for (const auto& s : body)
        {
            if (s.kind == Statement::Loop)
                Loop(s, pad);
            else if (s.kind == Statement::Switch)
                Switch(s, pad, continueFlag);
            else if (s.kind == Statement::Continue && !continueFlag.empty())
                out << pad << continueFlag << " = true;\n" << pad << "break;\n";
            else if (s.kind == Statement::If)
            {
                const auto expr = Expression(s.expr, pad);
                out << pad << "if " << Parenthesize(s.expr, expr) << " ";
                Block(s.body, pad, continueFlag);
                if (!s.otherwise.empty())
                {
                    out << pad << "else ";
                    Block(s.otherwise, pad, continueFlag);
                }
            }
            else
            {
                const auto text = SimpleStatement(s, pad);
                out << pad << text << ";\n";
            }
        }
    }

    void Writer::Block(const std::vector<Statement>& body, const string& indent, const string& continueFlag)
    {
        out << "{\n";
        Statements(body, indent + "    ", continueFlag);
        out << indent << "}\n";
    }
    unsigned Writer::WorkgroupSize(const Function& fn) const
    {
        const auto& group = fn.attrs.values.at("workgroup_size");
        unsigned total = 1;
        for (size_t i = 0; i < group.size(); ++i)
        {
            const auto n = Decimal(group[i]);
            if (!n) Fail(group[i], "workgroup dimensions must be positive");
            if (n > 1024 / total || (!metal && i == 2 && n > 64))
                Fail(group[i], metal ? "workgroup size exceeds Metal limits" : "workgroup size exceeds SM5 limits");
            total *= n;
        }
        return total;
    }

    void Writer::CheckLayout(const Resource& r) const
    {
        const bool uniform = r.space == "uniform";
        if (!uniform && r.space != "storage") return;
        const auto& type = r.field.type;
        const auto& st = module.structs.at(uniform ? type : Array(type).element);
        unsigned offset = 0, alignment = 1, native = 0;
        for (const auto& field : st.fields)
        {
            const auto& t = field.type;
            if (!Numeric(t) || !field.attrs.values.empty())
                Fail(field.name, "buffer members must be unannotated numeric scalars or vectors");
            const unsigned width = Width(t);
            const unsigned align = width == 3 ? 4 : width;
            if (align > alignment) alignment = align;
            offset = (offset + align - 1) / align * align;
            // Metal pads three-component vectors to four words. FXC only
            // skips words when a cbuffer member would straddle registers.
            if (metal)
                native = (native + align - 1) / align * align;
            else if (uniform && native % 4 + width > 4)
                native += 4 - native % 4;
            if (native != offset)
                Fail(field.name, string("buffer layout differs from ") + (metal ? "Metal" : "HLSL") + "; add explicit padding");
            native += metal ? align : width;
            offset += width;
        }
        if (!metal && !uniform && offset % alignment) Fail(st.name, "structured buffer stride differs from WGSL; add trailing padding");
    }
}
