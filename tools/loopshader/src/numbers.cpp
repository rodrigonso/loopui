#include "ast.h"
#include <algorithm>
#include <charconv>
#include <locale>
#include <sstream>
#include <utility>

namespace LoopShader
{
    namespace
    {
        using Int = std::int64_t;

        void CheckRange(const Token& token, const std::string& type, Int value)
        {
            if ((type == "i32" && !std::in_range<std::int32_t>(value)) || (type == "u32" && !std::in_range<std::uint32_t>(value)))
                Fail(token, "integer out of range for " + type);
        }

        Int BinaryInteger(const Token& token, Int a, Int b)
        {
            const auto& op = token.text;
            if (op == "&") return a & b;
            if (op == "|") return a | b;
            if (op == "^") return a ^ b;
            if (op == "<<" || op == ">>")
            {
                if (b < 0 || b >= 32) Fail(token, "shift count out of range");
                return op == "<<" ? a << b : a >> b;
            }
            if (op == "/" || op == "%")
            {
                if (!b) Fail(token, "integer division by zero");
                if (a == INT64_MIN && b == -1) Fail(token, "integer overflow");
                return op == "/" ? a / b : a % b;
            }
            if (op == "+")
            {
                if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b)) Fail(token, "integer overflow");
                return a + b;
            }
            if (op == "-")
            {
                if ((b < 0 && a > INT64_MAX + b) || (b > 0 && a < INT64_MIN + b)) Fail(token, "integer overflow");
                return a - b;
            }
            if (op == "*")
            {
                if ((a > 0 && (b > INT64_MAX / a || b < INT64_MIN / a)) ||
                    (a < 0 && b > 0 && a < INT64_MIN / b) || (a < 0 && b < 0 && b < INT64_MAX / a))
                    Fail(token, "integer overflow");
                return a * b;
            }
            Fail(token, "unsupported integer operator '" + op + "'");
        }
    }

    void Literal(Expr& e)
    {
        std::string_view text = e.token.text;
        if (text == "true" || text == "false")
        {
            e.type = "bool";
            return;
        }
        const bool hex = text.starts_with("0x") || text.starts_with("0X");
        if (!hex && text.find_first_of(".eEf") != text.npos)
        {
            if (text.ends_with('f')) text.remove_suffix(1);
            std::istringstream input{std::string(text)};
            input.imbue(std::locale::classic());
            float value;
            if (!(input >> value) || !input.eof())
                Fail(e.token, "float out of range for f32");
            e.type = "f32";
            return;
        }
        e.type = text.ends_with('u') ? "u32" : text.ends_with('i') ? "i32" : AbstractInt;
        if (e.type != AbstractInt) text.remove_suffix(1);
        if (hex) text.remove_prefix(2);
        else if (text.size() > 1 && text.front() == '0') Fail(e.token, "leading zero in decimal integer");
        Int value;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value, hex ? 16 : 10);
        if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
            Fail(e.token, "integer out of range for " + e.type);
        CheckRange(e.token, e.type, value);
        e.integer = value;
    }

    // Unsuffixed integers keep their value until the surrounding expression fixes their type.
    void Materialize(Expr& e, const std::string& type, bool explicitUnsigned)
    {
        if (e.type != AbstractInt || (type != "u32" && type != "i32" && type != "f32")) return;
        const auto value = *e.integer;
        CheckRange(e.token, type, value);
        if (e.kind != Expr::Literal || type == "f32" || (type == "u32" && (explicitUnsigned || value > INT32_MAX)))
        {
            e.kind = Expr::Literal;
            e.symbol = Expr::Symbol::Local;
            e.args.clear();
            e.token.text = std::to_string(value);
            if (type == "f32") e.token.text += ".0";
            if (type == "u32") e.token.text += "u";
        }
        if (type == "f32") e.integer.reset();
        e.type = type;
    }

    void EvaluateInteger(Expr& e)
    {
        if (e.type != "i32" && e.type != "u32" && e.type != AbstractInt) return;
        if (e.args.empty())
        {
            if (e.symbol == Expr::Symbol::Constructor) e.integer = 0;
            return;
        }
        for (const auto& arg : e.args)
            if (!arg.integer) return;
        const auto& op = e.token.text;
        const Int a = *e.args[0].integer;
        if (e.kind == Expr::Unary)
        {
            if (op == "-" && a == INT64_MIN) Fail(e.token, "integer overflow");
            if (op == "-") e.integer = -a;
            else if (op == "~") e.integer = e.type == "u32" ? static_cast<std::uint32_t>(~a) : ~a;
        }
        else if (e.kind == Expr::Binary)
            e.integer = BinaryInteger(e.token, a, *e.args[1].integer);
        else if (e.symbol == Expr::Symbol::Constructor)
            e.integer = e.type == "u32" ? static_cast<Int>(static_cast<std::uint32_t>(a)) : static_cast<std::int32_t>(a);
        else if (e.symbol == Expr::Symbol::Builtin)
        {
            if (op == "abs") e.integer = a < 0 && a != INT32_MIN ? -a : a;
            else if (op == "sign") e.integer = (a > 0) - (a < 0);
            else if (op == "min") e.integer = std::min(a, *e.args[1].integer);
            else if (op == "max") e.integer = std::max(a, *e.args[1].integer);
            else if (op == "clamp")
            {
                const auto low = *e.args[1].integer, high = *e.args[2].integer;
                if (low > high) Fail(e.token, "clamp lower bound exceeds upper bound");
                e.integer = std::clamp(a, low, high);
            }
        }
        if (e.integer) CheckRange(e.token, e.type, *e.integer);
    }
}
