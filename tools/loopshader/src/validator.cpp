#include "ast.h"

namespace LoopShader
{
    namespace
    {
        using Type = std::string;

        bool Integer(const Type& t)
        {
            return t == "u32" || t == "i32";
        }
        Type Base(const Type& t)
        {
            if (!Vector(t)) return t;
            return t.back() == 'b' ? "bool" : t.substr(4) + "32";
        }
        Type Shape(const Type& scalar, int width)
        {
            return width == 1 ? scalar : "vec" + std::to_string(width) + scalar[0];
        }
        bool Numeric(const Type& t)
        {
            const auto scalar = Base(t);
            return scalar == "f32" || Integer(scalar);
        }
        bool AcceptsArithmeticOperand(const Type& target, const Type& operand)
        {
            return Numeric(target) && (operand == target || operand == Base(target));
        }

        void Require(Expr& e, const Type& expected)
        {
            Materialize(e, expected);
            if (e.type != expected) Fail(e.token, "expected " + expected + ", got " + e.type);
        }

        void MaterializeOperands(std::span<Expr> args)
        {
            Type type = "i32";
            for (const auto& arg : args)
                if (arg.type != AbstractInt)
                {
                    type = Base(arg.type);
                    break;
                }
            for (auto& arg : args)
                Materialize(arg, type, true);
        }

        Type Binary(Expr& e)
        {
            const auto& s = e.token.text;
            const auto& a = e.args[0].type;
            const auto& b = e.args[1].type;
            if (s == "&&" || s == "||")
            {
                if (a == "bool" && b == a) return a;
            }
            else if (s == ">>" || s == "<<")
            {
                Materialize(e.args[0], "i32");
                Materialize(e.args[1], "u32", true);
                if (Integer(Base(a)) && b == Shape("u32", Width(a))) return a;
            }
            else if (s == "==" || s == "!=" || s == "<" || s == ">" || s == "<=" || s == ">=")
            {
                MaterializeOperands(e.args);
                if (a == b && (Numeric(a) || ((s == "==" || s == "!=") && Base(a) == "bool"))) return Shape("bool", Width(a));
            }
            else
            {
                if (a == AbstractInt && b == AbstractInt) return AbstractInt;
                MaterializeOperands(e.args);
                if (s == "&" || s == "|" || s == "^")
                {
                    if (a == b && (Integer(Base(a)) || (Base(a) == "bool" && s != "^"))) return a;
                }
                else if (AcceptsArithmeticOperand(a, b)) return a;
                else if (AcceptsArithmeticOperand(b, a)) return b;
            }
            Fail(e.token, "operator '" + s + "' cannot combine " + a + " and " + b);
        }

        struct Variable
        {
            enum Kind { Local, Mutable, Global };
            Type type;
            Kind kind;
            std::optional<std::int64_t> integer = {};
        };
        using Scope = std::map<std::string, Variable>;

        class Validator
        {
            Module& module;
            Scope globals;
            Function* current = nullptr;
            bool reachable = true;
            std::set<std::string> visiting;
            std::set<std::string> checked;

            const Variable& Lookup(const Token& name, const Scope& scope) const
            {
                if (auto it = scope.find(name.text); it != scope.end()) return it->second;
                if (auto it = globals.find(name.text); it != globals.end()) return it->second;
                Fail(name, "unknown identifier '" + name.text + "'");
            }
            Type Resolve(const Token& at, Type type) const
            {
                if (module.aliases.contains(type)) type = module.aliases.at(type);
                if (Scalar(type) || Vector(type) || type == ClipDistances || module.structs.contains(type)) return type;
                Fail(at, "unknown or unsupported value type '" + type + "'");
            }
            Type Member(const Expr& e) const
            {
                const auto& type = e.args[0].type;
                const auto& name = e.token.text;
                if (auto it = module.structs.find(type); it != module.structs.end())
                {
                    if (reachable) it->second.referencedMembers.insert(name);
                    for (const auto& field : it->second.fields)
                        if (field.name.text == name) return field.type;
                }
                else if (Vector(type) && name.size() <= 4)
                {
                    for (std::string_view letters : {"xyzw", "rgba"})
                        if (name.find_first_not_of(letters.substr(0, Width(type))) == Type::npos)
                            return Shape(Base(type), static_cast<int>(name.size()));
                }
                Fail(e.token, "invalid member '" + name + "' of " + type);
            }
            Type Call(Expr& e)
            {
                auto name = e.token.text;
                auto& args = e.args;
                auto count = [&](size_t n) {
                    if (args.size() != n) Fail(e.token, name + " expects " + std::to_string(n) + " arguments");
                };
                if (module.aliases.contains(name)) name = module.aliases.at(name);
                if (auto it = module.structs.find(name); it != module.structs.end())
                {
                    e.symbol = Expr::Symbol::Structure;
                    const auto& fields = it->second.fields;
                    count(fields.size());
                    for (size_t i = 0; i < fields.size(); ++i)
                        Require(args[i], fields[i].type);
                    return name;
                }
                if (name == ClipDistances)
                {
                    e.symbol = Expr::Symbol::Constructor;
                    count(4);
                    for (auto& arg : args)
                        Require(arg, "f32");
                    return ClipDistances;
                }
                if (Vector(name) || Scalar(name))
                {
                    e.symbol = Expr::Symbol::Constructor;
                    int width = 0;
                    for (auto& arg : args)
                    {
                        Materialize(arg, name == "bool" ? "i32" : Base(name));
                        if (!Vector(arg.type) && !Scalar(arg.type)) Fail(arg.token, "expected scalar or vector");
                        if (args.size() > 1 && Base(arg.type) != Base(name))
                            Fail(arg.token, "wrong component type in " + name);
                        width += Width(arg.type);
                    }
                    if (width != Width(name) && width != 1) Fail(e.token, "wrong component count for " + name);
                    return name;
                }
                if (!current) Fail(e.token, "expected a constant expression");
                if (auto it = module.functions.find(name); it != module.functions.end())
                {
                    e.symbol = Expr::Symbol::Function;
                    const auto& fn = it->second;
                    if (!fn.attrs.values.empty()) Fail(e.token, "cannot call an entry point");
                    count(fn.params.size());
                    for (size_t i = 0; i < args.size(); ++i)
                        Require(args[i], fn.params[i].type);
                    CheckFunction(it->second);
                    current->resources.insert(fn.resources.begin(), fn.resources.end());
                    if (fn.implicitSample) current->implicitSample = fn.implicitSample;
                    if (fn.textureStore) current->textureStore = fn.textureStore;
                    return fn.result.type;
                }
                e.symbol = Expr::Symbol::Builtin;
                if (args.empty()) Fail(e.token, "unknown call or missing arguments: " + name);
                if (name == "textureDimensions")
                {
                    count(1);
                    Require(args[0], SampledTexture);
                    return "vec2u";
                }
                if (name == "textureSample" || name == "textureSampleLevel")
                {
                    count(name == "textureSample" ? 3 : 4);
                    Require(args[0], SampledTexture);
                    Require(args[1], "sampler");
                    Require(args[2], "vec2f");
                    if (args.size() == 4) Require(args[3], "f32");
                    else current->implicitSample = e.token;
                    return "vec4f";
                }
                if (name == "textureLoad" || name == "textureStore")
                {
                    count(3);
                    const bool load = name == "textureLoad";
                    Require(args[0], load ? SampledTexture : StorageTexture);
                    if (args[1].type != "vec2u") Require(args[1], "vec2i");
                    Require(args[2], load ? "i32" : "vec4f");
                    if (!load) current->textureStore = e.token;
                    return load ? "vec4f" : "void";
                }
                const auto& t = args[0].type;
                if (name == "select")
                {
                    count(3);
                    MaterializeOperands(std::span(args).first(2));
                    Require(args[1], t);
                    if (args[2].type != "bool") Require(args[2], Shape("bool", Width(t)));
                    if (Scalar(t) || Vector(t)) return t;
                }
                else if (name == "any" || name == "all")
                {
                    count(1);
                    if (Base(t) == "bool") return "bool";
                }
                else if (name == "abs" || name == "min" || name == "max" || name == "clamp" || name == "dot")
                {
                    count(name == "abs" ? 1 : name == "clamp" ? 3 : 2);
                    MaterializeOperands(args);
                    if (!Numeric(t)) Fail(e.token, "expected numeric argument to " + name);
                    if (name == "dot" && !Vector(t)) Fail(e.token, "dot expects vectors");
                    for (size_t i = 1; i < args.size(); ++i)
                        Require(args[i], t);
                    return name == "dot" ? Base(t) : t;
                }
                else if (name == "length" || name == "saturate" || name == "ceil" || name == "exp" || name == "cos" || name == "sin")
                {
                    count(1);
                    Materialize(args[0], "f32");
                    if (Base(t) == "f32") return name == "length" ? "f32" : t;
                }
                else if (name == "mix" || name == "smoothstep")
                {
                    count(3);
                    Materialize(args[0], "f32");
                    Require(args[1], t);
                    if (name == "mix") Materialize(args[2], "f32");
                    if (name != "mix" || args[2].type != "f32") Require(args[2], t);
                    if (Base(t) == "f32") return t;
                }
                Fail(e.token, "unsupported function or argument type: " + name + "(" + t + ")");
            }

            void ReferenceType(const Type& type)
            {
                if (auto it = module.structs.find(type); it != module.structs.end()) it->second.used = true;
            }
            void Reference(const Expr& e)
            {
                if (e.symbol != Expr::Symbol::Global && e.symbol != Expr::Symbol::Structure) return;
                module.referenced.insert(e.token.text);
                ReferenceType(e.type.starts_with("array<") ? ArrayElement(e.type) : e.type);
            }
            void Infer(Expr& e, const Scope& scope)
            {
                for (auto& arg : e.args)
                    Infer(arg, scope);
                const auto& name = e.token.text;
                switch (e.kind)
                {
                case Expr::Literal:
                    Literal(e);
                    break;
                case Expr::Name: {
                    const auto& variable = Lookup(e.token, scope);
                    e.type = variable.type;
                    e.integer = variable.integer;
                    // Abstract constants are inlined by Materialize at their use site.
                    if (variable.kind != Variable::Global || e.type == AbstractInt) break;
                    e.symbol = Expr::Symbol::Global;
                    if (current && module.resources.contains(name)) current->resources.insert(name);
                    break;
                }
                case Expr::Member:
                    e.type = Member(e);
                    break;
                case Expr::Index: {
                    auto& index = e.args[1];
                    Materialize(index, "i32");
                    if (!Integer(index.type)) Fail(index.token, "expected integer index");
                    const auto& type = e.args[0].type;
                    const int size = Vector(type) ? Width(type) : type == ClipDistances ? 4 : 0;
                    if (index.integer && (*index.integer < 0 || (size && *index.integer >= size)))
                        Fail(index.token, "constant index " + std::to_string(*index.integer) + " out of bounds for " + type);
                    if (size)
                        e.type = type == ClipDistances ? "f32" : Base(type);
                    else if (type.starts_with("array<"))
                        e.type = ArrayElement(type);
                    else
                        Fail(e.token, "expected array or vector");
                    break;
                }
                case Expr::Call:
                    e.type = Call(e);
                    break;
                case Expr::Unary:
                    e.type = e.args[0].type;
                    if (e.type == AbstractInt && (name == "-" || name == "~")) break;
                    if (name == "!"   ? Base(e.type) != "bool"
                        : name == "~" ? !Integer(Base(e.type))
                                      : (Base(e.type) != "f32" && Base(e.type) != "i32"))
                        Fail(e.token, "invalid operand of " + name);
                    break;
                case Expr::Binary:
                    e.type = Binary(e);
                    break;
                }
                EvaluateInteger(e);
                if (reachable && current) Reference(e);
            }

            void Declare(Statement& s, Scope& scope)
            {
                if (!s.type.empty()) s.type = Resolve(s.token, s.type);
                if (s.expr.token.kind != Token::End)
                {
                    Infer(s.expr, scope);
                    if (!s.type.empty())
                        Require(s.expr, s.type);
                    else if (!current && s.expr.type == AbstractInt)
                        s.type = AbstractInt;
                    else
                    {
                        Materialize(s.expr, "i32");
                        s.type = Resolve(s.token, s.expr.type);
                    }
                }
                const auto kind = !current ? Variable::Global : s.kind == Statement::Var ? Variable::Mutable : Variable::Local;
                if (!scope.emplace(s.token.text, Variable{s.type, kind, current ? std::nullopt : s.expr.integer}).second)
                    Fail(s.token, "duplicate variable '" + s.token.text + "'");
                if (reachable && current) ReferenceType(s.type);
            }

            bool Block(std::vector<Statement>& statements, Scope scope, const Type& result)
            {
                bool returns = false;
                for (auto& s : statements)
                {
                    if (returns) Fail(s.token, "unreachable statement");
                    switch (s.kind)
                    {
                    case Statement::Let:
                    case Statement::Var:
                        Declare(s, scope);
                        break;
                    case Statement::If:
                    case Statement::While: {
                        Infer(s.expr, scope);
                        Require(s.expr, "bool");
                        const bool yes = Block(s.body, scope, result);
                        const bool no = Block(s.otherwise, scope, result);
                        returns = yes && no;
                        break;
                    }
                    case Statement::Return:
                        if (s.expr.token.kind != Token::End)
                        {
                            if (result == "void") Fail(s.expr.token, "void function cannot return a value");
                            Infer(s.expr, scope);
                            Require(s.expr, result);
                        }
                        else if (result != "void")
                            Fail(s.token, "missing return value");
                        returns = true;
                        break;
                    case Statement::Evaluate:
                        Infer(s.expr, scope);
                        break;
                    case Statement::Assign: {
                        const auto& target = Lookup(s.token, scope);
                        if (target.kind != Variable::Mutable) Fail(s.token, "expected mutable local variable");
                        const auto& type = target.type;
                        if (s.expr.token.kind == Token::End)
                        {
                            if (!Integer(type)) Fail(s.token, "expected integer variable");
                            break;
                        }
                        Infer(s.expr, scope);
                        if (s.op == "=")
                            Require(s.expr, type);
                        else
                        {
                            Materialize(s.expr, Base(type), true);
                            if (!AcceptsArithmeticOperand(type, s.expr.type))
                                Fail(s.token, "operator '" + s.op + "' cannot combine " + type + " and " + s.expr.type);
                        }
                        break;
                    }
                    }
                }
                return returns;
            }

            void CheckFunction(Function& fn)
            {
                auto& name = fn.result.name;
                if (checked.contains(name.text)) return;
                if (!visiting.insert(name.text).second) Fail(name, "recursive function call");
                if (visiting.size() > 64) Fail(name, "function nesting limit exceeded");
                Scope scope;
                for (const auto& param : fn.params)
                    scope.emplace(param.name.text, Variable{param.type, Variable::Local});
                auto* caller = current;
                current = &fn;
                if (!Block(fn.body, scope, fn.result.type) && fn.result.type != "void") Fail(name, "missing return on some paths");
                current = caller;
                visiting.erase(name.text);
                checked.insert(name.text);
                if (reachable)
                {
                    ReferenceType(fn.result.type);
                    for (const auto& p : fn.params)
                        ReferenceType(p.type);
                    module.order.push_back(name.text);
                }
            }
            void ReferenceInitializer(const Expr& e)
            {
                Reference(e);
                for (const auto& arg : e.args)
                    ReferenceInitializer(arg);
            }
            void CheckIO(const Field& field, const Attributes& stage, bool output, std::set<std::string>& used)
            {
                const auto& a = field.attrs;
                const auto& name = field.name;
                if (a.Has("location") == a.Has("builtin")) Fail(name, "expected one @location or @builtin");
                const bool varying = stage.Has(output ? "vertex" : "fragment");
                if (a.Has("interpolate") && (!varying || a.Get("interpolate") != "flat" || !a.Has("location")))
                    Fail(name, "only flat interpolation on locations is supported");
                if (varying && Integer(Base(field.type)) && !a.Has("interpolate"))
                    Fail(name, "integer varyings require @interpolate(flat)");
                auto key = a.Get("location");
                if (a.Has("blend_src"))
                {
                    const auto index = a.Get("blend_src");
                    if (!module.extensions.contains("dual_source_blending") || !stage.Has("fragment") || !output || key != "0" ||
                        (index != "0" && index != "1"))
                        Fail(name, "invalid dual-source output");
                    key = index;
                }
                if (a.Has("builtin"))
                {
                    key = a.Get("builtin");
                    const bool position = key == "position" && field.type == "vec4f" && stage.Has(output ? "vertex" : "fragment");
                    const bool clip = key == "clip_distances" && field.type == ClipDistances && output && stage.Has("vertex") &&
                                      module.extensions.contains("clip_distances");
                    const bool id = key == "global_invocation_id" && field.type == "vec3u" && !output && stage.Has("compute");
                    if (!position && !clip && !id) Fail(name, "invalid or unsupported builtin '" + key + "'");
                }
                else if (stage.Has("compute") || !Numeric(field.type))
                    Fail(name, "invalid location type or stage");
                if (!used.insert(key).second) Fail(name, "duplicate shader interface slot " + key);
            }
            void Interface(Field& field, const Attributes& stage, bool output, std::set<std::string>& used)
            {
                if (field.type == "void") return;
                if (stage.values.empty())
                {
                    if (!field.attrs.values.empty()) Fail(field.name, "stage attribute on a helper");
                    return;
                }
                if (auto it = module.structs.find(field.type); it != module.structs.end())
                {
                    if (!field.attrs.values.empty()) Fail(field.name, "put interface attributes on structure members");
                    unsigned blendOutputs = 0;
                    for (const auto& member : it->second.fields)
                    {
                        CheckIO(member, stage, output, used);
                        if (member.attrs.Has("blend_src")) ++blendOutputs;
                    }
                    if (blendOutputs && (blendOutputs != 2 || it->second.fields.size() != 2 ||
                                         it->second.fields.front().type != it->second.fields.back().type))
                        Fail(field.name, "dual-source output requires two matching @blend_src fields");
                    if (output && stage.Has("fragment")) it->second.fragmentOutput = true;
                }
                else
                {
                    if (field.attrs.Has("blend_src")) Fail(field.name, "dual-source output requires a structure");
                    CheckIO(field, stage, output, used);
                }
            }

          public:
            explicit Validator(Module& m) : module(m) {}
            void Run(const Bindings& bindings)
            {
                for (auto& [name, structure] : module.structs)
                    for (auto& field : structure.fields)
                    {
                        field.type = Resolve(field.name, field.type);
                        if (module.structs.contains(field.type)) Fail(field.name, "nested structs are not supported");
                    }
                for (auto& s : module.constants)
                    Declare(s, globals);
                std::set<std::pair<unsigned, unsigned>> keys;
                for (auto& [name, r] : module.resources)
                {
                    const auto& f = r.field;
                    const auto& t = f.type;
                    const auto group = Decimal(f.attrs.values.at("group").front());
                    const auto binding = Decimal(f.attrs.values.at("binding").front());
                    if (!keys.emplace(group, binding).second) Fail(f.name, "duplicate binding");
                    auto it = bindings.find({group, binding});
                    r.slot = it == bindings.end() ? binding : it->second;
                    const bool valid = r.space == "uniform"   ? module.structs.contains(t)
                                       : r.space == "storage" ? t.starts_with("array<") && module.structs.contains(ArrayElement(t))
                                                              : t == SampledTexture || t == StorageTexture || t == "sampler";
                    if (!valid) Fail(f.name, "unsupported resource type or address space");
                    globals.emplace(name, Variable{t, Variable::Global});
                }
                for (auto& [name, fn] : module.functions)
                {
                    const auto& a = fn.attrs;
                    const int stages = a.Has("compute") + a.Has("vertex") + a.Has("fragment");
                    if (stages > 1 || a.Has("binding") || a.Has("group") || a.Has("compute") != a.Has("workgroup_size"))
                        Fail(fn.result.name, "invalid stage or workgroup attributes");
                    std::set<std::string> inputs, outputs;
                    for (auto& p : fn.params)
                    {
                        if (p.type != SampledTexture && p.type != "sampler") p.type = Resolve(p.name, p.type);
                        Interface(p, a, false, inputs);
                    }
                    if (fn.result.type != "void") fn.result.type = Resolve(fn.result.name, fn.result.type);
                    Interface(fn.result, a, true, outputs);
                    if (a.Has("vertex") && !outputs.contains("position")) Fail(fn.result.name, "vertex output requires position");
                    if (a.Has("compute") && fn.result.type != "void") Fail(fn.result.name, "compute entry must return void");
                }
                // Walk entry points first so unused helpers are validated but never emitted.
                for (auto& [name, fn] : module.functions)
                {
                    if (fn.attrs.values.empty()) continue;
                    CheckFunction(fn);
                    if (fn.implicitSample && !fn.attrs.Has("fragment"))
                        Fail(*fn.implicitSample, "textureSample requires a fragment stage; use textureSampleLevel in '" + name + "'");
                    if (fn.textureStore && fn.attrs.Has("vertex"))
                        Fail(*fn.textureStore, "textureStore is not allowed in vertex entry point '" + name + "'");
                }
                if (module.order.empty()) Fail(module.start, "expected at least one shader entry point");
                reachable = false;
                for (auto& [name, fn] : module.functions)
                    CheckFunction(fn);

                // Constants can refer only to earlier declarations.
                for (auto it = module.constants.rbegin(); it != module.constants.rend(); ++it)
                    if (module.referenced.contains(it->token.text)) ReferenceInitializer(it->expr);
                std::erase_if(module.constants, [&](const Statement& c) { return !module.referenced.contains(c.token.text); });
            }
        };
    }

    Module Validate(std::span<const Source> sources, const Bindings& bindings)
    {
        auto module = Parse(Lex(sources));
        Validator(module).Run(bindings);
        return module;
    }
}
