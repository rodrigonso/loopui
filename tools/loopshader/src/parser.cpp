#include "ast.h"

namespace LoopShader
{
    namespace
    {
        int Precedence(const std::string& op)
        {
            if (op == "||") return 1;
            if (op == "&&") return 2;
            if (op == "|") return 3;
            if (op == "^") return 4;
            if (op == "&") return 5;
            if (op == "==" || op == "!=") return 6;
            if (op == "<" || op == ">" || op == "<=" || op == ">=") return 7;
            if (op == "<<" || op == ">>") return 8;
            if (op == "+" || op == "-") return 9;
            if (op == "*" || op == "/" || op == "%") return 10;
            return 0;
        }

        class Parser
        {
            const std::vector<Token>& tokens;
            size_t pos = 0;
            Module module;
            std::set<std::string> names;

            const Token& Current() const { return tokens[pos]; }
            bool Take(std::string_view text)
            {
                if (Current().text != text) return false;
                ++pos;
                return true;
            }
            void Expect(std::string_view text)
            {
                if (!Take(text)) Fail(Current(), "expected '" + std::string(text) + "', got '" + Current().text + "'");
            }
            Token Identifier()
            {
                if (Current().kind != Token::Identifier) Fail(Current(), "expected an identifier");
                return tokens[pos++];
            }
            void Declare(const Token& token)
            {
                if (!names.insert(token.text).second) Fail(token, "duplicate declaration '" + token.text + "'");
            }

            Attributes ReadAttributes(std::initializer_list<std::string_view> allowed)
            {
                Attributes attrs;
                while (Take("@"))
                {
                    const Token name = Identifier();
                    bool valid = false;
                    for (const auto key : allowed)
                        if (key == name.text) valid = true;
                    if (!valid) Fail(name, "unsupported attribute @" + name.text);
                    if (attrs.Has(name.text)) Fail(name, "duplicate @" + name.text);
                    auto& args = attrs.values[name.text];
                    if (name.text == "vertex" || name.text == "fragment" || name.text == "compute") continue;
                    Expect("(");
                    const bool word = name.text == "builtin" || name.text == "interpolate";
                    do
                    {
                        if (word)
                            args.push_back(Identifier());
                        else
                        {
                            Decimal(Current());
                            args.push_back(tokens[pos++]);
                        }
                    } while (Take(",") && Current().text != ")");
                    Expect(")");
                    if (args.size() > (name.text == "workgroup_size" ? 3u : 1u)) Fail(name, "too many attribute arguments");
                }
                return attrs;
            }

            Attributes IO() { return ReadAttributes({"builtin", "location", "interpolate", "blend_src"}); }

            std::string Type()
            {
                const Token name = Identifier();
                if (!Take("<")) return name.text;
                const auto element = Identifier();
                if (name.text == "array")
                {
                    if (Take(","))
                    {
                        if (element.text != "f32") Fail(element, "only array<f32, 4> is supported as a value array");
                        Expect("4");
                        Expect(">");
                        return ClipDistances;
                    }
                    Expect(">");
                    return "array<" + element.text + ">";
                }
                if (name.text == "texture_storage_2d")
                {
                    if (element.text != "rgba16float") Fail(element, "expected rgba16float");
                    Expect(",");
                    Expect("write");
                    Expect(">");
                    return StorageTexture;
                }
                if (name.text == "texture_2d" && element.text == "f32")
                {
                    Expect(">");
                    return SampledTexture;
                }
                Fail(name, "unsupported template type '" + name.text + "'");
            }

            Expr Expression(int minimum = 1, unsigned depth = 0)
            {
                if (depth > 64) Fail(Current(), "expression nesting limit exceeded");
                Expr e;
                e.token = Current();
                if (Take("("))
                {
                    e = Expression(1, depth + 1);
                    Expect(")");
                }
                else if (Take("-") || Take("!") || Take("~"))
                {
                    e.kind = Expr::Unary;
                    e.args.push_back(Expression(11, depth + 1));
                }
                else if (Current().kind == Token::Number || Current().text == "true" || Current().text == "false")
                {
                    e.kind = Expr::Literal;
                    ++pos;
                }
                else
                {
                    e.token = Identifier();
                    if (Take("("))
                    {
                        e.kind = Expr::Call;
                        while (!Take(")"))
                        {
                            e.args.push_back(Expression(1, depth + 1));
                            if (!Take(","))
                            {
                                Expect(")");
                                break;
                            }
                        }
                    }
                }
                while (true)
                {
                    const int precedence = Precedence(Current().text);
                    Expr next;
                    next.token = Current();
                    if (Take("."))
                    {
                        next.kind = Expr::Member;
                        next.token = Identifier();
                    }
                    else if (Take("["))
                        next.kind = Expr::Index;
                    else if (precedence >= minimum)
                    {
                        next.kind = Expr::Binary;
                        ++pos;
                    }
                    else
                        break;
                    if (++depth > 64) Fail(next.token, "expression nesting limit exceeded");
                    next.args.push_back(std::move(e));
                    if (next.kind == Expr::Index)
                    {
                        next.args.push_back(Expression(1, depth));
                        Expect("]");
                    }
                    if (next.kind == Expr::Binary) next.args.push_back(Expression(precedence + 1, depth));
                    e = std::move(next);
                }
                return e;
            }

            Statement Declaration(bool mutableVar)
            {
                Statement s;
                s.kind = mutableVar ? Statement::Var : Statement::Let;
                s.token = Identifier();
                if (Take(":")) s.type = Type();
                if (Take("="))
                    s.expr = Expression();
                else if (!mutableVar || s.type.empty())
                    Fail(Current(), "expected initializer");
                Expect(";");
                return s;
            }
            Statement ReadStatement(unsigned depth)
            {
                if (depth > 64) Fail(Current(), "statement nesting limit exceeded");
                if (Take("let")) return Declaration(false);
                if (Take("var")) return Declaration(true);
                Statement s;
                s.token = Current();
                if (Take("if") || Take("while"))
                {
                    s.kind = s.token.text == "if" ? Statement::If : Statement::While;
                    s.expr = Expression();
                    s.body = Block(depth + 1);
                    if (s.kind == Statement::If && Take("else"))
                    {
                        if (Current().text == "if")
                            s.otherwise.push_back(ReadStatement(depth + 1));
                        else
                            s.otherwise = Block(depth + 1);
                    }
                    return s;
                }
                if (Take("return"))
                {
                    s.kind = Statement::Return;
                    if (Current().text != ";") s.expr = Expression();
                }
                else
                {
                    s.expr = Expression();
                    const auto& op = Current();
                    const bool increment = Take("++") || Take("--");
                    if (increment || Take("=") || Take("+=") || Take("-=") || Take("*=") || Take("/="))
                    {
                        if (s.expr.kind != Expr::Name) Fail(s.expr.token, "expected mutable local variable");
                        s.kind = Statement::Assign;
                        s.token = std::move(s.expr.token);
                        s.op = op.text;
                        s.expr = increment ? Expr{} : Expression();
                    }
                    else if (s.expr.kind != Expr::Call)
                        Fail(s.token, "expected a call or assignment");
                }
                Expect(";");
                return s;
            }
            std::vector<Statement> Block(unsigned depth)
            {
                std::vector<Statement> statements;
                Expect("{");
                while (!Take("}"))
                    statements.push_back(ReadStatement(depth));
                return statements;
            }
            std::vector<Field> Fields(std::string_view end)
            {
                std::vector<Field> fields;
                std::set<std::string> seen;
                while (!Take(end))
                {
                    auto attrs = IO();
                    auto name = Identifier();
                    if (!seen.insert(name.text).second) Fail(name, "duplicate field or parameter");
                    Expect(":");
                    fields.push_back({name, Type(), std::move(attrs)});
                    if (!Take(","))
                    {
                        Expect(end);
                        break;
                    }
                }
                return fields;
            }
            void TopLevel()
            {
                if (Take("enable"))
                {
                    const auto ext = Identifier();
                    if (ext.text != "clip_distances" && ext.text != "dual_source_blending") Fail(ext, "unsupported extension");
                    module.extensions.insert(ext.text);
                    Expect(";");
                    return;
                }
                if (Take("struct"))
                {
                    auto name = Identifier();
                    Declare(name);
                    Expect("{");
                    auto fields = Fields("}");
                    if (fields.empty()) Fail(name, "empty structure");
                    module.structs.emplace(name.text, Structure{name, std::move(fields)});
                    return;
                }
                if (Take("alias"))
                {
                    auto name = Identifier();
                    Declare(name);
                    Expect("=");
                    const auto type = Type();
                    if (type != ClipDistances) Fail(name, "only four-plane array aliases are supported");
                    module.aliases.emplace(name.text, type);
                    Expect(";");
                    return;
                }
                if (Take("const"))
                {
                    auto s = Declaration(false);
                    Declare(s.token);
                    module.constants.push_back(std::move(s));
                    return;
                }
                auto attrs = ReadAttributes({"group", "binding", "vertex", "fragment", "compute", "workgroup_size"});
                if (Take("var"))
                {
                    if (attrs.values.size() != 2 || !attrs.Has("binding") || !attrs.Has("group"))
                        Fail(Current(), "expected @group and @binding on a resource");
                    std::string space;
                    if (Take("<"))
                    {
                        space = Identifier().text;
                        if (space == "storage")
                        {
                            Expect(",");
                            Expect("read");
                        }
                        else if (space != "uniform")
                            Fail(Current(), "unsupported address space");
                        Expect(">");
                    }
                    auto name = Identifier();
                    Declare(name);
                    Expect(":");
                    module.resources.emplace(name.text, Resource{{name, Type(), std::move(attrs)}, space});
                    Expect(";");
                    return;
                }
                Expect("fn");
                const Token name = Identifier();
                Declare(name);
                auto& function = module.functions[name.text];
                function.result = {name, "void", {}};
                function.attrs = std::move(attrs);
                Expect("(");
                function.params = Fields(")");
                if (Take("->"))
                {
                    function.result.attrs = IO();
                    function.result.type = Type();
                }
                function.body = Block(0);
            }

          public:
            explicit Parser(const std::vector<Token>& input) : tokens(input) {}
            Module Run()
            {
                module.start = Current();
                while (Current().kind != Token::End)
                    TopLevel();
                return std::move(module);
            }
        };
    }

    Module Parse(const std::vector<Token>& tokens)
    {
        return Parser(tokens).Run();
    }
}
