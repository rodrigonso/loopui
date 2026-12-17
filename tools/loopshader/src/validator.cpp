#include "ast.h"
#include <algorithm>

namespace LoopShader
{
    namespace
    {
        using Type = std::string;

        bool Integer(const Type& t)
        {
            return t == "u32" || t == "i32";
        }
        Type Shape(const Type& scalar, int width)
        {
            return width == 1 ? scalar : "vec" + std::to_string(width) + scalar[0];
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

        void RequireArity(const Expr& e, size_t n)
        {
            if (e.args.size() != n) Fail(e.token, e.token.text + " expects " + std::to_string(n) + " arguments");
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

        Type MatrixOperation(const Token& at, std::string_view op, Expr& lhs, Expr& rhs)
        {
            Materialize(lhs, "f32");
            Materialize(rhs, "f32");
            const auto& a = lhs.type;
            const auto& b = rhs.type;
            if ((op == "+" || op == "-") && a == b) return a;
            if (op == "*")
            {
                if (a == "f32") return b;
                if (b == "f32") return a;
                if (Matrix(a) && Matrix(b) && Columns(a) == Rows(b))
                    return "mat" + b.substr(3, 1) + "x" + a.substr(5);
                if (Matrix(a) && b == Shape("f32", Columns(a))) return ColumnType(a);
                if (Matrix(b) && a == ColumnType(b)) return Shape("f32", Columns(b));
            }
            Fail(at, "incompatible matrix operands: " + a + " " + std::string(op) + " " + b);
        }

        Type Binary(Expr& e)
        {
            const auto& s = e.token.text;
            const auto& a = e.args[0].type;
            const auto& b = e.args[1].type;
            if (Matrix(a) || Matrix(b)) return MatrixOperation(e.token, s, e.args[0], e.args[1]);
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
            Type Resolve(const Token& at, const Type& name) const
            {
                const auto& type = module.ResolveAlias(name);
                if (Scalar(type) || Vector(type) || Matrix(type) || Array(type).count || module.structs.contains(type)) return type;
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
            Type Math(Expr& e)
            {
                const auto& name = e.token.text;
                auto& args = e.args;
                const auto& t = args[0].type;
                auto named = [&](std::initializer_list<std::string_view> names) {
                    return std::ranges::find(names, name) != names.end();
                };
                if (named({"transpose", "determinant"}))
                {
                    RequireArity(e, 1);
                    if (!Matrix(t)) Fail(e.token, name + " expects a matrix");
                    if (name == "transpose") return "mat" + t.substr(5, 1) + "x" + t.substr(3, 1) + "f";
                    if (Columns(t) != Rows(t)) Fail(e.token, "determinant expects a square matrix");
                    return "f32";
                }
                if (named({"abs", "sign", "min", "max", "clamp", "dot"}))
                {
                    RequireArity(e, named({"abs", "sign"}) ? 1 : name == "clamp" ? 3 : 2);
                    MaterializeOperands(args);
                    if (!Numeric(t)) Fail(e.token, "expected numeric argument to " + name);
                    if (name == "sign" && Base(t) == "u32") Fail(e.token, "sign expects signed arguments");
                    if (name == "dot" && !Vector(t)) Fail(e.token, "dot expects vectors");
                    for (size_t i = 1; i < args.size(); ++i)
                        Require(args[i], t);
                    return name == "dot" ? Base(t) : t;
                }

                const bool derivative = named({"dpdx", "dpdy", "fwidth"});
                if (derivative || named({"length", "normalize", "saturate", "ceil", "floor", "fract", "round", "trunc", "sqrt",
                                         "inverseSqrt", "log", "exp", "exp2", "cos", "sin", "tan", "asin", "acos"}))
                    RequireArity(e, 1);
                else if (named({"pow", "atan2", "distance", "step", "cross", "reflect"}))
                    RequireArity(e, 2);
                else if (named({"mix", "smoothstep", "refract"}))
                    RequireArity(e, 3);
                else
                    Fail(e.token, "unsupported function: " + name);

                Materialize(args[0], "f32");
                if (Base(t) != "f32") Fail(e.token, name + " expects floating-point arguments");
                if (name == "cross" && t != "vec3f") Fail(e.token, "cross expects vec3f arguments");
                if (named({"normalize", "reflect", "refract"}) && !Vector(t)) Fail(e.token, name + " expects vectors");
                if (args.size() >= 2) Require(args[1], t);
                if (args.size() == 3)
                {
                    if (name == "mix") Materialize(args[2], "f32");
                    const bool scalar = name == "refract" || (name == "mix" && args[2].type == "f32");
                    Require(args[2], scalar ? "f32" : t);
                }
                if (derivative) current->fragmentOnly = e.token;
                return named({"length", "distance"}) ? "f32" : t;
            }

            Type Call(Expr& e)
            {
                const auto& name = module.ResolveAlias(e.token.text);
                auto& args = e.args;
                if (name == "bitcast" && !e.type.empty())
                {
                    RequireArity(e, 1);
                    const auto& target = module.ResolveAlias(e.type);
                    Materialize(args[0], "i32");
                    if (!Numeric(target) || !Numeric(args[0].type) || Width(target) != Width(args[0].type))
                        Fail(e.token, "bitcast requires numeric types of equal width");
                    e.symbol = Expr::Symbol::Builtin;
                    return target;
                }
                if (auto it = module.structs.find(name); it != module.structs.end())
                {
                    e.symbol = Expr::Symbol::Structure;
                    const auto& fields = it->second.fields;
                    RequireArity(e, fields.size());
                    for (size_t i = 0; i < fields.size(); ++i)
                        Require(args[i], fields[i].type);
                    return name;
                }
                if (const auto array = Array(name); array.count)
                {
                    e.symbol = Expr::Symbol::Constructor;
                    if (!args.empty()) RequireArity(e, array.count);
                    for (auto& arg : args) Require(arg, array.element);
                    return name;
                }
                if (Matrix(name))
                {
                    e.symbol = Expr::Symbol::Constructor;
                    if (args.empty()) return name;
                    const bool columns = Vector(args.front().type);
                    RequireArity(e, Columns(name) * (columns ? 1 : Rows(name)));
                    const auto expected = columns ? ColumnType(name) : "f32";
                    for (auto& arg : args) Require(arg, expected);
                    return name;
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
                    if (!args.empty() && width != Width(name) && width != 1) Fail(e.token, "wrong component count for " + name);
                    return name;
                }
                if (!current) Fail(e.token, "expected a constant expression");
                if (auto it = module.functions.find(name); it != module.functions.end())
                {
                    e.symbol = Expr::Symbol::Function;
                    const auto& fn = it->second;
                    if (!fn.attrs.values.empty()) Fail(e.token, "cannot call an entry point");
                    RequireArity(e, fn.params.size());
                    for (size_t i = 0; i < args.size(); ++i)
                        Require(args[i], fn.params[i].type);
                    CheckFunction(it->second);
                    current->resources.insert(fn.resources.begin(), fn.resources.end());
                    if (fn.fragmentOnly) current->fragmentOnly = fn.fragmentOnly;
                    if (fn.textureStore) current->textureStore = fn.textureStore;
                    current->discards |= fn.discards;
                    return fn.result.type;
                }
                e.symbol = Expr::Symbol::Builtin;
                if (args.empty()) Fail(e.token, "unknown call or missing arguments: " + name);
                if (name == "textureDimensions")
                {
                    RequireArity(e, 1);
                    Require(args[0], SampledTexture);
                    return "vec2u";
                }
                if (name == "textureSample" || name == "textureSampleLevel")
                {
                    RequireArity(e, name == "textureSample" ? 3 : 4);
                    Require(args[0], SampledTexture);
                    Require(args[1], "sampler");
                    Require(args[2], "vec2f");
                    if (args.size() == 4) Require(args[3], "f32");
                    else current->fragmentOnly = e.token;
                    return "vec4f";
                }
                if (name == "textureLoad" || name == "textureStore")
                {
                    RequireArity(e, 3);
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
                    RequireArity(e, 3);
                    MaterializeOperands(std::span(args).first(2));
                    Require(args[1], t);
                    if (args[2].type != "bool") Require(args[2], Shape("bool", Width(t)));
                    if (Scalar(t) || Vector(t)) return t;
                }
                else if (name == "any" || name == "all")
                {
                    RequireArity(e, 1);
                    if (Base(t) == "bool") return "bool";
                }
                else
                    return Math(e);
                Fail(e.token, "unsupported function or argument type: " + name + "(" + t + ")");
            }

            void ReferenceType(const Type& type)
            {
                if (const auto array = Array(type); !array.element.empty())
                {
                    if (array.count) module.valueArrays.insert(type);
                    else ReferenceType(array.element);
                    return;
                }
                if (auto it = module.structs.find(type); it != module.structs.end() && !it->second.used)
                {
                    it->second.used = true;
                    for (const auto& field : it->second.fields) ReferenceType(field.type);
                }
            }
            void Reference(const Expr& e)
            {
                if (e.symbol == Expr::Symbol::Constructor && Array(e.type).count)
                {
                    ReferenceType(e.type);
                    if (!e.args.empty()) module.referenced.insert(e.type);
                    return;
                }
                if (e.symbol != Expr::Symbol::Global && e.symbol != Expr::Symbol::Structure) return;
                module.referenced.insert(e.token.text);
                ReferenceType(e.type);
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
                    const auto [element, size] = Indexed(type);
                    if (element.empty()) Fail(e.token, "expected array, vector or matrix");
                    if (index.integer && (*index.integer < 0 || (size && *index.integer >= size)))
                        Fail(index.token, "constant index " + std::to_string(*index.integer) + " out of bounds for " + type);
                    e.type = element;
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
                if (!s.expr.Empty())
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

            void SimpleStatement(Statement& s, Scope& scope)
            {
                if (s.IsDeclaration()) return Declare(s, scope);
                if (s.kind == Statement::Evaluate) return Infer(s.expr, scope);

                Infer(*s.target, scope);
                const Expr* root = s.target.get();
                while (root->kind == Expr::Member || root->kind == Expr::Index)
                {
                    if (root->kind == Expr::Member && Vector(root->args[0].type) && root->token.text.size() != 1)
                        Fail(root->token, "cannot assign to a multi-component swizzle");
                    root = &root->args[0];
                }
                if (root->kind != Expr::Name || Lookup(root->token, scope).kind != Variable::Mutable)
                    Fail(root->token, "expected mutable local variable");
                const auto& type = s.target->type;
                if (s.expr.Empty())
                {
                    if (!Integer(type)) Fail(s.token, "expected integer variable");
                    return;
                }
                Infer(s.expr, scope);
                if (s.op == "=") return Require(s.expr, type);
                if (Matrix(type) || Matrix(s.expr.type))
                {
                    if (MatrixOperation(s.token, s.op.substr(0, 1), *s.target, s.expr) != type)
                        Fail(s.token, "matrix operation changes assignment type");
                    return;
                }
                Materialize(s.expr, Base(type), true);
                if (!AcceptsArithmeticOperand(type, s.expr.type))
                    Fail(s.token, "operator '" + s.op + "' cannot combine " + type + " and " + s.expr.type);
            }

            void Condition(Expr& expr, const Scope& scope)
            {
                Infer(expr, scope);
                Require(expr, "bool");
            }

            unsigned Switch(Statement& s, const Scope& scope, unsigned allowed)
            {
                Infer(s.expr, scope);
                Materialize(s.expr, "i32");
                if (!Integer(s.expr.type)) Fail(s.expr.token, "switch expects an integer");
                std::set<std::int64_t> values;
                bool hasDefault = false;
                unsigned exits = 0;
                for (auto& clause : s.cases)
                {
                    for (auto& selector : clause.selectors)
                    {
                        if (selector.Empty())
                        {
                            if (hasDefault) Fail(clause.token, "duplicate switch default");
                            hasDefault = true;
                            continue;
                        }
                        Infer(selector, scope);
                        Require(selector, s.expr.type);
                        if (!selector.integer) Fail(selector.token, "case requires a constant integer");
                        if (!values.insert(*selector.integer).second) Fail(selector.token, "duplicate switch case");
                    }
                    clause.exits = Block(clause.body, scope, allowed | Breaks);
                    exits |= clause.exits;
                }
                if (!hasDefault) Fail(s.token, "switch requires a default");
                s.exits = exits;
                return (exits & ~Breaks) | ((exits & Breaks) ? Next : 0u);
            }

            unsigned Block(std::vector<Statement>& statements, Scope scope, unsigned allowed = 0)
            {
                unsigned flow = Next;
                for (auto& s : statements)
                {
                    if (!(flow & Next)) Fail(s.token, "unreachable statement");
                    switch (s.kind)
                    {
                    case Statement::Let:
                    case Statement::Var:
                    case Statement::Evaluate:
                    case Statement::Assign:
                        SimpleStatement(s, scope);
                        break;
                    case Statement::If: {
                        Condition(s.expr, scope);
                        const auto yes = Block(s.body, scope, allowed);
                        const auto no = Block(s.otherwise, scope, allowed);
                        flow = (flow & ~Next) | yes | no;
                        break;
                    }
                    case Statement::Loop: {
                        auto loop = scope;
                        if (s.initializer) SimpleStatement(*s.initializer, loop);
                        if (!s.expr.Empty()) Condition(s.expr, loop);
                        if (s.update) SimpleStatement(*s.update, loop);
                        s.exits = Block(s.body, std::move(loop), Breaks | Continues);
                        flow |= s.exits & Returns;
                        if (s.expr.Empty() && !(s.exits & (Breaks | Returns))) Fail(s.token, "loop has no exit");
                        if (s.expr.Empty() && !(s.exits & Breaks)) flow &= ~Next;
                        break;
                    }
                    case Statement::Switch:
                        flow = (flow & ~Next) | Switch(s, scope, allowed);
                        break;
                    case Statement::Discard:
                        current->fragmentOnly = s.token;
                        current->discards = true;
                        break;
                    case Statement::Break:
                        if (!(allowed & Breaks)) Fail(s.token, "break outside a loop or switch");
                        flow = (flow & ~Next) | Breaks;
                        break;
                    case Statement::Continue:
                        if (!(allowed & Continues)) Fail(s.token, "continue outside a loop");
                        flow = (flow & ~Next) | Continues;
                        break;
                    case Statement::Return: {
                        const auto& result = current->result.type;
                        if (!s.expr.Empty())
                        {
                            if (result == "void") Fail(s.expr.token, "void function cannot return a value");
                            Infer(s.expr, scope);
                            Require(s.expr, result);
                        }
                        else if (result != "void")
                            Fail(s.token, "missing return value");
                        flow = (flow & ~Next) | Returns;
                        break;
                    }
                    }
                }
                return flow;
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
                if ((Block(fn.body, std::move(scope)) & Next) && fn.result.type != "void") Fail(name, "missing return on some paths");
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
                    const bool clip = key == "clip_distances" && field.type == "array<f32,4>" && output && stage.Has("vertex") &&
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
                    const auto array = Array(t);
                    const bool valid = r.space == "uniform"   ? module.structs.contains(t)
                                       : r.space == "storage" ? !array.count && module.structs.contains(array.element)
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
                    if (fn.fragmentOnly && !fn.attrs.Has("fragment"))
                    {
                        const auto& op = *fn.fragmentOnly;
                        Fail(op, op.text + " requires a fragment stage" +
                            (op.text == "textureSample" ? "; use textureSampleLevel in '" + name + "'" : ""));
                    }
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
