#include "ast.h"

namespace LoopShader
{
    namespace
    {
        std::string FixedArray(const std::string& element, unsigned count)
        {
            return "array<" + element + "," + std::to_string(count) + ">";
        }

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
            std::vector<Token>& tokens;
            size_t pos = 0;
            Module module;
            std::set<std::string> names;
            std::vector<std::pair<Token, unsigned>> pendingArrays;

            const Token& Current() const { return tokens[pos]; }
            bool Take(std::string_view text)
            {
                if (Current().text != text) return false;
                ++pos;
                return true;
            }
            void Expect(std::string_view text)
            {
                if (text == ">" && (Current().text == ">=" || Current().text == ">>"))
                {
                    tokens[pos].text.erase(0, 1);
                    ++tokens[pos].column;
                    return;
                }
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

            Token TypedIdentifier()
            {
                auto name = Identifier();
                if ((VectorName(name.text) || MatrixName(name.text)) && Current().text == "<" && pos + 2 < tokens.size() &&
                    tokens[pos + 2].text.starts_with('>'))
                {
                    ++pos;
                    const auto scalar = Identifier();
                    if (MatrixName(name.text) && scalar.text != "f32") Fail(scalar, "expected f32 matrix elements");
                    if (!Scalar(scalar.text)) Fail(scalar, "expected a vector scalar type");
                    Expect(">");
                    name.text += scalar.text.front();
                }
                else if (name.text == "array" && Take("<"))
                {
                    if (Current().text == "array") Fail(Current(), "nested arrays are not supported");
                    const auto element = TypedIdentifier();
                    if (Take(","))
                    {
                        auto length = Current();
                        if (length.kind != Token::Number) Fail(length, "expected a fixed array length");
                        if (length.text.ends_with('u') || length.text.ends_with('i')) length.text.pop_back();
                        const auto n = Decimal(length);
                        if (!n) Fail(length, "array length must be positive");
                        name.text = FixedArray(element.text, n);
                        if (!Scalar(element.text) && !Vector(element.text) && !Matrix(element.text))
                            pendingArrays.emplace_back(element, n);
                        ++pos;
                    }
                    else
                        name.text = "array<" + element.text + ">";
                    Expect(">");
                }
                return name;
            }

            std::string Type()
            {
                const Token name = TypedIdentifier();
                if (!Take("<")) return name.text;
                const auto element = Identifier();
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
                    e.token = TypedIdentifier();
                    if (e.token.text == "bitcast" && Take("<"))
                    {
                        e.type = TypedIdentifier().text;
                        Expect(">");
                        if (Current().text != "(") Fail(Current(), "expected bitcast argument");
                    }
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
                return s;
            }
            Statement SimpleStatement(bool allowDeclaration)
            {
                if (allowDeclaration && Take("let")) return Declaration(false);
                if (allowDeclaration && Take("var")) return Declaration(true);
                Statement s;
                s.token = Current();
                s.expr = Expression();
                const auto& op = Current();
                const bool increment = Take("++") || Take("--");
                if (increment || Take("=") || Take("+=") || Take("-=") || Take("*=") || Take("/="))
                {
                    s.kind = Statement::Assign;
                    s.op = op.text;
                    s.target = std::make_unique<Expr>(std::move(s.expr));
                    s.expr = increment ? Expr{} : Expression();
                }
                else if (s.expr.kind != Expr::Call)
                    Fail(s.token, "expected a call or assignment");
                return s;
            }
            Statement ReadStatement(unsigned depth)
            {
                if (depth > 64) Fail(Current(), "statement nesting limit exceeded");
                Statement s;
                s.token = Current();
                if (Take("switch"))
                {
                    s.kind = Statement::Switch;
                    s.expr = Expression();
                    Expect("{");
                    while (!Take("}"))
                    {
                        auto& clause = s.cases.emplace_back();
                        clause.token = Current();
                        if (Take("default")) clause.selectors.emplace_back();
                        else
                        {
                            Expect("case");
                            do
                            {
                                if (Take("default")) clause.selectors.emplace_back();
                                else clause.selectors.push_back(Expression());
                            } while (Take(",") && Current().text != ":" && Current().text != "{");
                        }
                        Take(":");
                        clause.body = Block(depth + 1);
                    }
                    return s;
                }
                if (Take("if") || Take("while") || Take("for"))
                {
                    s.kind = s.token.text == "if" ? Statement::If : Statement::Loop;
                    if (s.token.text == "for")
                    {
                        Expect("(");
                        if (Current().text != ";") s.initializer = std::make_unique<Statement>(SimpleStatement(true));
                        Expect(";");
                        if (Current().text != ";") s.expr = Expression();
                        Expect(";");
                        if (Current().text != ")") s.update = std::make_unique<Statement>(SimpleStatement(false));
                        Expect(")");
                    }
                    else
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
                else if (Take("break")) s.kind = Statement::Break;
                else if (Take("continue")) s.kind = Statement::Continue;
                else if (Take("discard")) s.kind = Statement::Discard;
                else s = SimpleStatement(true);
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
                    if (!Array(type).count && !Matrix(type)) Fail(name, "expected a fixed-size array or matrix alias");
                    module.aliases.emplace(name.text, type);
                    Expect(";");
                    return;
                }
                if (Take("const"))
                {
                    auto s = Declaration(false);
                    Expect(";");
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

            void ResolveArrayAliases()
            {
                std::map<std::string, std::string> arrays;
                for (const auto& [element, count] : pendingArrays)
                {
                    const auto& type = module.ResolveAlias(element.text);
                    if (Array(type).count) Fail(element, "nested arrays are not supported");
                    if (!Matrix(type)) Fail(element, "expected a scalar, vector or matrix array element");
                    arrays.emplace(FixedArray(element.text, count), FixedArray(type, count));
                }
                for (auto& [name, type] : module.aliases)
                    if (auto it = arrays.find(type); it != arrays.end()) type = it->second;
                module.aliases.merge(arrays);
            }

          public:
            explicit Parser(std::vector<Token>& input) : tokens(input) {}
            Module Run()
            {
                module.start = Current();
                while (Current().kind != Token::End)
                    TopLevel();
                if (!pendingArrays.empty()) ResolveArrayAliases();
                return std::move(module);
            }
        };
    }

    Module Parse(std::vector<Token> tokens)
    {
        return Parser(tokens).Run();
    }
}
