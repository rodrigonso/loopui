#pragma once

#include "loopshader.h"
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

namespace LoopShader
{
    struct Token
    {
        enum Kind
        {
            Identifier,
            Number,
            Symbol,
            End
        };
        std::string text;
        std::string_view file;
        unsigned line = 1;
        unsigned column = 1;
        Kind kind = End;
    };

    struct Diagnostic
    {
        std::string message;
    };
    [[noreturn]] void Fail(const Token& token, const std::string& message);
    std::vector<Token> Lex(std::span<const Source> sources);

    struct Attributes
    {
        std::map<std::string, std::vector<Token>> values;
        bool Has(const std::string& key) const { return values.contains(key); }
        std::string Get(const std::string& key) const { return Has(key) && !values.at(key).empty() ? values.at(key).front().text : ""; }
    };

    struct Field
    {
        Token name;
        std::string type;
        Attributes attrs;
    };

    struct Expr
    {
        enum Kind
        {
            Name,
            Literal,
            Call,
            Member,
            Index,
            Unary,
            Binary
        };
        enum class Symbol
        {
            Local,
            Global,
            Structure,
            Constructor,
            Function,
            Builtin
        };
        Kind kind = Name;
        Symbol symbol = Symbol::Local;
        Token token;
        std::vector<Expr> args;
        std::string type;
        std::optional<std::int64_t> integer;

        bool Empty() const { return token.kind == Token::End; }
    };

    enum Flow : unsigned { Next = 1, Returns = 2, Breaks = 4, Continues = 8 };

    struct Statement;

    struct SwitchClause
    {
        Token token;
        std::vector<Expr> selectors;
        std::vector<Statement> body;
        unsigned exits = Next;
    };

    struct Statement
    {
        enum Kind
        {
            Let,
            Var,
            Assign,
            Evaluate,
            Return,
            If,
            Loop,
            Break,
            Continue,
            Switch,
            Discard
        };
        Kind kind = Evaluate;
        unsigned exits = Next;
        Token token;
        std::string op;
        std::string type;
        Expr expr;
        std::unique_ptr<Expr> target;
        std::unique_ptr<Statement> initializer;
        std::unique_ptr<Statement> update;
        std::vector<Statement> body;
        std::vector<Statement> otherwise;
        std::vector<SwitchClause> cases;

        bool IsDeclaration() const { return kind == Let || kind == Var; }
    };

    struct Function
    {
        Field result;
        Attributes attrs;
        std::vector<Field> params;
        std::vector<Statement> body;
        std::set<std::string> resources;
        std::optional<Token> fragmentOnly;
        std::optional<Token> textureStore;
        bool discards = false;

        bool HasSideEffects() const { return discards || textureStore.has_value(); }
    };

    struct Structure
    {
        Token name;
        std::vector<Field> fields;
        bool fragmentOutput = false;
        bool used = false;
        std::set<std::string> referencedMembers = {};
    };

    struct Resource
    {
        Field field;
        std::string space;
        unsigned slot = 0;
    };

    struct Module
    {
        Token start;
        std::set<std::string> extensions;
        std::map<std::string, std::string> aliases;
        std::map<std::string, Structure> structs;
        std::vector<Statement> constants;
        std::map<std::string, Resource> resources;
        std::map<std::string, Function> functions;
        std::vector<std::string> order;
        std::set<std::string> referenced;
        std::set<std::string> valueArrays;

        const std::string& ResolveAlias(const std::string& name) const
        {
            const auto it = aliases.find(name);
            return it == aliases.end() ? name : it->second;
        }
    };

    Module Parse(std::vector<Token> tokens);
    Module Validate(std::span<const Source> sources, const Bindings& bindings);
    unsigned Decimal(const Token& token);

    inline constexpr char AbstractInt[] = "abstract-int";
    void Literal(Expr& e);
    void Materialize(Expr& e, const std::string& type, bool explicitUnsigned = false);
    void EvaluateInteger(Expr& e);

    inline constexpr char SampledTexture[] = "texture_2d<f32>";
    inline constexpr char StorageTexture[] = "texture_storage_2d<rgba16float,write>";

    inline bool Scalar(std::string_view type)
    {
        return type == "bool" || type == "u32" || type == "i32" || type == "f32";
    }

    inline bool VectorName(std::string_view type)
    {
        return type.size() == 4 && type.starts_with("vec") && type[3] >= '2' && type[3] <= '4';
    }

    inline bool Vector(std::string_view type)
    {
        return type.size() == 5 && VectorName(type.substr(0, 4)) && std::string_view("fuib").find(type[4]) != std::string_view::npos;
    }

    inline bool MatrixName(std::string_view type)
    {
        return type.size() == 6 && type.starts_with("mat") && type[4] == 'x' &&
               type[3] >= '2' && type[3] <= '4' && type[5] >= '2' && type[5] <= '4';
    }

    inline bool Matrix(std::string_view type)
    {
        return type.size() == 7 && type.back() == 'f' && MatrixName(type.substr(0, 6));
    }

    inline int Columns(std::string_view type) { return type[3] - '0'; }
    inline int Rows(std::string_view type) { return type[5] - '0'; }
    inline std::string ColumnType(const std::string& type) { return "vec" + type.substr(5); }

    inline int Width(std::string_view type)
    {
        return Vector(type) ? type[3] - '0' : 1;
    }

    inline std::string Base(const std::string& type)
    {
        if (!Vector(type)) return type;
        return type.back() == 'b' ? "bool" : type.substr(4) + "32";
    }

    inline bool Numeric(const std::string& type)
    {
        const auto scalar = Base(type);
        return scalar == "f32" || scalar == "i32" || scalar == "u32";
    }

    struct IndexedType
    {
        std::string element;
        unsigned count = 0;
    };

    inline IndexedType Array(const std::string& type)
    {
        if (!type.starts_with("array<")) return {};
        const auto comma = type.find(',');
        if (comma == type.npos) return {type.substr(6, type.size() - 7), 0};
        unsigned n = 0;
        for (auto i = comma + 1; i < type.size() - 1; ++i) n = n * 10 + (type[i] - '0');
        return {type.substr(6, comma - 6), n};
    }

    inline IndexedType Indexed(const std::string& type)
    {
        if (Vector(type)) return {Base(type), static_cast<unsigned>(Width(type))};
        if (Matrix(type)) return {ColumnType(type), static_cast<unsigned>(Columns(type))};
        return Array(type);
    }
}
