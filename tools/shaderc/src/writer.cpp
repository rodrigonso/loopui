#include "writer.h"

namespace shaderc
{
    using std::string;

    string Writer::Type(const string& type) const
    {
        if (type == "void" || type == "bool") return type;
        if (type == "f32") return "float";
        if (type == "u32") return "uint";
        if (type == "i32") return "int";
        if (type == ClipDistances) return "float4";
        if (type == "sampler") return metal ? "sampler" : "SamplerState";
        if (type == SampledTexture) return metal ? "texture2d<float, access::sample>" : "Texture2D<float4>";
        if (type == StorageTexture) return metal ? "texture2d<float, access::write>" : "RWTexture2D<float4>";
        if (type.starts_with("array<"))
        {
            const auto element = Type(ArrayElement(type));
            return metal ? "const device " + element + "*" : "StructuredBuffer<" + element + ">";
        }
        if (Vector(type))
        {
            string scalar = type.back() == 'f' ? "float" : type.back() == 'u' ? "uint" : type.back() == 'i' ? "int" : "bool";
            return scalar + type[3];
        }
        return "T_" + type;
    }

    void Writer::Constants()
    {
        for (const auto& c : module.constants)
            out << (metal ? "constant " : "static const ") << Type(c.type) << " g_" << c.token.text << " = " << Expression(c.expr) << ";\n";
    }

    string Writer::Call(const Expr& e)
    {
        const auto& name = e.token.text;
        std::vector<string> args;
        for (const auto& arg : e.args)
            args.push_back(Expression(arg));
        string callee = name;
        size_t first = 0;
        if (e.symbol == Expr::Symbol::Structure)
            callee = (metal ? "T_" : "make_") + name;
        else if (e.symbol == Expr::Symbol::Constructor)
        {
            callee = Type(e.type);
            if (!metal && args.size() == 1) return "((" + callee + ")(" + args[0] + "))";
        }
        else if (e.symbol == Expr::Symbol::Function)
        {
            callee = "fn_" + name;
            if (metal)
                for (const auto& r : module.functions.at(name).resources)
                    args.push_back("g_" + r);
        }
        else if (name == "select" && (!metal || e.args[2].type == "bool"))
            return "(" + args[2] + " ? " + args[1] + " : " + args[0] + ")";
        else if (name == "textureDimensions")
        {
            if (metal) return "uint2(" + args[0] + ".get_width(), " + args[0] + ".get_height())";
            dimensions = true;
            return "wg_dimensions(" + args[0] + ")";
        }
        else if (name == "textureLoad")
            return metal ? args[0] + ".read(uint2(" + args[1] + "), " + args[2] + ")" : args[0] + ".Load(int3(" + args[1] + ", " + args[2] + "))";
        else if (name == "textureStore")
            return metal ? args[0] + ".write(" + args[2] + ", uint2(" + args[1] + "))" : args[0] + "[" + args[1] + "] = " + args[2];
        else if (name == "textureSample" || name == "textureSampleLevel")
        {
            callee = args[0] + (metal ? ".sample" : name == "textureSample" ? ".Sample" : ".SampleLevel");
            if (metal && name == "textureSampleLevel") args[3] = "level(" + args[3] + ")";
            first = 1;
        }
        else if (!metal && name == "mix")
            callee = "lerp";
        const bool aggregate = metal && e.symbol == Expr::Symbol::Structure;
        string result = callee + (aggregate ? "{" : "(");
        for (size_t i = first; i < args.size(); ++i)
            result += (i == first ? "" : ", ") + args[i];
        return result + (aggregate ? "}" : ")");
    }
    string Writer::Expression(const Expr& e)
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
        case Expr::Call:
            return Call(e);
        case Expr::Unary:
            return "(" + s + Expression(e.args[0]) + ")";
        case Expr::Member:
            return Expression(e.args[0]) + "." + (Vector(e.args[0].type) ? "" : "m_") + s;
        case Expr::Index:
            return Expression(e.args[0]) + "[" + Expression(e.args[1]) + "]";
        case Expr::Binary: {
            string op = s;
            if (metal && s == "%" && (e.type == "f32" || e.type.ends_with('f')))
                return "fmod(" + Expression(e.args[0]) + ", " + Expression(e.args[1]) + ")";
            // FXC evaluates both operands of && and ||. Avoid bool-to-int conversions.
            if (!metal && e.type == "bool" && (s == "&" || s == "|")) op += s;
            return "(" + Expression(e.args[0]) + " " + op + " " + Expression(e.args[1]) + ")";
        }
        }
        Fail(e.token, "unsupported expression");
    }
    void Writer::Block(const std::vector<Statement>& body, const string& indent)
    {
        out << "{\n";
        for (const auto& s : body)
        {
            const auto pad = indent + "    ";
            out << pad;
            switch (s.kind)
            {
            case Statement::If:
            case Statement::While:
                out << (s.kind == Statement::If ? "if " : metal ? "while " : "[loop] while ");
                if (metal && s.expr.kind == Expr::Binary)
                    out << Expression(s.expr) << " ";
                else
                    out << "(" << Expression(s.expr) << ") ";
                Block(s.body, pad);
                if (!s.otherwise.empty())
                {
                    out << pad << "else ";
                    Block(s.otherwise, pad);
                }
                continue;
            case Statement::Return:
                out << "return";
                if (s.expr.token.kind != Token::End) out << " " << Expression(s.expr);
                break;
            case Statement::Let:
            case Statement::Var:
                out << (s.kind == Statement::Let ? "const " : "") << Type(s.type) << " v_" << s.token.text << " = ";
                if (s.expr.token.kind == Token::End)
                    out << (metal ? "{}" : "(" + Type(s.type) + ")0");
                else
                    out << Expression(s.expr);
                break;
            case Statement::Increment:
                out << Expression(s.expr) << s.token.text;
                break;
            case Statement::Assign:
                out << Expression(s.expr.args[0]) << " " << s.token.text << " " << Expression(s.expr.args[1]);
                break;
            case Statement::Evaluate:
                out << Expression(s.expr);
                break;
            }
            out << ";\n";
        }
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
        const auto& st = module.structs.at(uniform ? type : ArrayElement(type));
        unsigned offset = 0, alignment = 1, native = 0;
        for (const auto& field : st.fields)
        {
            const auto& t = field.type;
            if (t == "bool" || t.ends_with('b') || t.starts_with("array<") || !field.attrs.values.empty())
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
