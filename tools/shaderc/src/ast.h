#pragma once

#include "shaderc.h"
#include <set>
#include <string_view>
#include <vector>

namespace shaderc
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
        Kind kind = Name;
        Token token;
        std::vector<Expr> args;
        std::string type;
        bool global = false;
    };

    struct Statement
    {
        enum Kind
        {
            Let,
            Var,
            Assign,
            Increment,
            Evaluate,
            Return,
            If,
            While
        };
        Kind kind = Evaluate;
        Token token;
        std::string type;
        Expr expr;
        std::vector<Statement> body;
        std::vector<Statement> otherwise;
    };

    struct Function
    {
        Field result;
        Attributes attrs;
        std::vector<Field> params;
        std::vector<Statement> body;
        std::set<std::string> resources;
    };

    struct Structure
    {
        Token name;
        std::vector<Field> fields;
        bool fragmentOutput = false;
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
    };

    Module Parse(const std::vector<Token>& tokens);
    Module Validate(std::span<const Source> sources, const Bindings& bindings);
    unsigned Decimal(const Token& token);

    inline bool Vector(std::string_view type)
    {
        return type.size() == 5 && type.starts_with("vec") && type[3] >= '2' && type[3] <= '4' &&
               std::string_view("fuib").find(type[4]) != std::string_view::npos;
    }
}
