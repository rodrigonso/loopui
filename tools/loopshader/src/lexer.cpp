#include "ast.h"
#include <charconv>
#include <cctype>

namespace LoopShader
{
    [[noreturn]] void Fail(const Token& token, const std::string& message)
    {
        throw Diagnostic{std::string(token.file) + ":" + std::to_string(token.line) + ":" + std::to_string(token.column) +
                         ": error: " + message};
    }

    unsigned Decimal(const Token& token)
    {
        const auto& s = token.text;
        unsigned value;
        const auto parsed = std::from_chars(s.data(), s.data() + s.size(), value);
        if (parsed.ec != std::errc{} || parsed.ptr != s.data() + s.size() || (s.size() > 1 && s.front() == '0'))
            Fail(token, "expected an unsigned decimal integer");
        return value;
    }

    std::vector<Token> Lex(std::span<const Source> sources)
    {
        std::vector<Token> tokens;
        for (const Source& source : sources)
        {
            const std::string_view text = source.text;
            size_t pos = text.starts_with("\xef\xbb\xbf") ? 3 : 0;
            unsigned line = 1, column = 1;
            auto peek = [&](size_t offset = 0) -> unsigned char {
                return pos + offset < text.size() ? static_cast<unsigned char>(text[pos + offset]) : 0;
            };
            auto step = [&] {
                if (text[pos++] == '\n')
                {
                    ++line;
                    column = 1;
                }
                else
                    ++column;
            };
            while (pos < text.size())
            {
                if (std::isspace(peek()))
                {
                    step();
                    continue;
                }
                Token token{"", source.filename, line, column, Token::Symbol};
                const size_t start = pos;
                const auto pair = text.substr(pos, 2);
                if (pair == "//")
                {
                    while (pos < text.size() && peek() != '\n')
                        step();
                    continue;
                }
                if (pair == "/*")
                {
                    unsigned level = 1;
                    step();
                    step();
                    while (level && pos < text.size())
                    {
                        if (text.substr(pos, 2) == "/*")
                        {
                            ++level;
                            step();
                        }
                        else if (text.substr(pos, 2) == "*/")
                        {
                            --level;
                            step();
                        }
                        step();
                    }
                    if (level) Fail(token, "unterminated block comment");
                    continue;
                }
                if (std::isalpha(peek()) || peek() == '_')
                {
                    token.kind = Token::Identifier;
                    while (std::isalnum(peek()) || peek() == '_')
                        step();
                }
                else if (std::isdigit(peek()) || (peek() == '.' && std::isdigit(peek(1))))
                {
                    token.kind = Token::Number;
                    if (pair == "0x" || pair == "0X")
                    {
                        step();
                        step();
                        if (!std::isxdigit(peek())) Fail(token, "expected hexadecimal integer");
                        while (std::isxdigit(peek()))
                            step();
                        if (peek() == 'u' || peek() == 'i') step();
                    }
                    else
                    {
                        while (std::isdigit(peek()))
                            step();
                        bool floating = peek() == '.';
                        if (floating)
                        {
                            step();
                            while (std::isdigit(peek()))
                                step();
                        }
                        if (peek() == 'e' || peek() == 'E')
                        {
                            floating = true;
                            step();
                            if (peek() == '+' || peek() == '-') step();
                            if (!std::isdigit(peek())) Fail(token, "expected exponent digits");
                            while (std::isdigit(peek()))
                                step();
                        }
                        if (peek() == 'f' || (!floating && (peek() == 'u' || peek() == 'i'))) step();
                    }
                    if (std::isalnum(peek()) || peek() == '_') Fail(token, "invalid number");
                }
                else
                {
                    if (std::string_view("@(){}[]:;,.+-*/%<>=!&|^~").find(peek()) == std::string_view::npos)
                        Fail(token, "unexpected character");
                    for (auto op : {"->", "==", "!=", "<=", ">=", "&&", "||", ">>", "<<", "++", "--", "+=", "-=", "*=", "/="})
                        if (pair == op)
                        {
                            step();
                            break;
                        }
                    step();
                }
                token.text = text.substr(start, pos - start);
                tokens.push_back(std::move(token));
            }
            if (&source == &sources.back()) tokens.push_back({"<end>", source.filename, line, column, Token::End});
        }
        if (sources.empty()) throw Diagnostic{"no WGSL input"};
        return tokens;
    }
}
