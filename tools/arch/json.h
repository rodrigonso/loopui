#pragma once

#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace LoopUIArch
{
    struct JsonValue
    {
        enum class Kind
        {
            Null,
            Bool,
            Int,
            Double,
            String,
            Array,
            Object,
        };

        using Array = std::vector<JsonValue>;
        using Object = std::vector<std::pair<std::string, JsonValue>>;

        Kind Type = Kind::Null;
        bool BoolVal = false;
        std::int64_t IntVal = 0;
        double DoubleVal = 0.0;
        std::string StrVal;
        Array ArrVal;
        Object ObjVal;

        JsonValue() = default;
        static JsonValue Null() { return JsonValue{}; }
        static JsonValue Bool(bool v)
        {
            JsonValue j;
            j.Type = Kind::Bool;
            j.BoolVal = v;
            return j;
        }
        static JsonValue Int(std::int64_t v)
        {
            JsonValue j;
            j.Type = Kind::Int;
            j.IntVal = v;
            return j;
        }
        static JsonValue Double(double v)
        {
            JsonValue j;
            j.Type = Kind::Double;
            j.DoubleVal = v;
            return j;
        }
        static JsonValue String(std::string v)
        {
            JsonValue j;
            j.Type = Kind::String;
            j.StrVal = std::move(v);
            return j;
        }
        static JsonValue MakeArray(Array v = {})
        {
            JsonValue j;
            j.Type = Kind::Array;
            j.ArrVal = std::move(v);
            return j;
        }
        static JsonValue MakeObject(Object v = {})
        {
            JsonValue j;
            j.Type = Kind::Object;
            j.ObjVal = std::move(v);
            return j;
        }

        bool IsNull() const { return Type == Kind::Null; }
        bool IsBool() const { return Type == Kind::Bool; }
        bool IsInt() const { return Type == Kind::Int; }
        bool IsNumber() const { return Type == Kind::Int || Type == Kind::Double; }
        bool IsString() const { return Type == Kind::String; }
        bool IsArray() const { return Type == Kind::Array; }
        bool IsObject() const { return Type == Kind::Object; }

        std::int64_t AsInt(std::int64_t fallback = 0) const
        {
            if (Type == Kind::Int) return IntVal;
            if (Type == Kind::Double) return static_cast<std::int64_t>(DoubleVal);
            return fallback;
        }

        const JsonValue* Find(std::string_view key) const
        {
            if (Type != Kind::Object) return nullptr;
            for (const auto& kv : ObjVal)
            {
                if (kv.first == key) return &kv.second;
            }
            return nullptr;
        }

        JsonValue& Push(JsonValue v)
        {
            if (Type != Kind::Array)
            {
                Type = Kind::Array;
                ArrVal.clear();
            }
            ArrVal.push_back(std::move(v));
            return ArrVal.back();
        }

        JsonValue& Set(std::string key, JsonValue v)
        {
            if (Type != Kind::Object)
            {
                Type = Kind::Object;
                ObjVal.clear();
            }
            for (auto& kv : ObjVal)
            {
                if (kv.first == key)
                {
                    kv.second = std::move(v);
                    return kv.second;
                }
            }
            ObjVal.emplace_back(std::move(key), std::move(v));
            return ObjVal.back().second;
        }
    };

    namespace JsonDetail
    {
        inline void AppendEscapedString(std::string& out, std::string_view s, bool escapeScriptClose)
        {
            out.push_back('"');
            for (std::size_t i = 0; i < s.size(); ++i)
            {
                const unsigned char c = static_cast<unsigned char>(s[i]);
                switch (c)
                {
                    case '"': out += "\\\""; break;
                    case '\\': out += "\\\\"; break;
                    case '\b': out += "\\b"; break;
                    case '\f': out += "\\f"; break;
                    case '\n': out += "\\n"; break;
                    case '\r': out += "\\r"; break;
                    case '\t': out += "\\t"; break;
                    case '/':
                        if (escapeScriptClose && i > 0 && s[i - 1] == '<')
                            out += "\\/";
                        else
                            out.push_back('/');
                        break;
                    default:
                        if (c < 0x20)
                        {
                            char buf[8];
                            std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                            out += buf;
                        }
                        else
                        {
                            out.push_back(static_cast<char>(c));
                        }
                        break;
                }
            }
            out.push_back('"');
        }

        inline void DumpImpl(const JsonValue& v, std::string& out, bool pretty, bool escapeScriptClose, int indent)
        {
            auto nl = [&](int lvl) {
                out.push_back('\n');
                out.append(static_cast<std::size_t>(lvl * 2), ' ');
            };

            switch (v.Type)
            {
                case JsonValue::Kind::Null:
                    out += "null";
                    break;
                case JsonValue::Kind::Bool:
                    out += v.BoolVal ? "true" : "false";
                    break;
                case JsonValue::Kind::Int:
                    out += std::to_string(v.IntVal);
                    break;
                case JsonValue::Kind::Double:
                {
                    if (!std::isfinite(v.DoubleVal))
                    {
                        out += "null";
                    }
                    else
                    {
                        char buf[64];
                        std::snprintf(buf, sizeof(buf), "%.17g", v.DoubleVal);
                        out += buf;
                    }
                    break;
                }
                case JsonValue::Kind::String:
                    AppendEscapedString(out, v.StrVal, escapeScriptClose);
                    break;
                case JsonValue::Kind::Array:
                    out.push_back('[');
                    if (!v.ArrVal.empty())
                    {
                        for (std::size_t i = 0; i < v.ArrVal.size(); ++i)
                        {
                            if (i > 0) out.push_back(',');
                            if (pretty) nl(indent + 1);
                            DumpImpl(v.ArrVal[i], out, pretty, escapeScriptClose, indent + 1);
                        }
                        if (pretty) nl(indent);
                    }
                    out.push_back(']');
                    break;
                case JsonValue::Kind::Object:
                    out.push_back('{');
                    if (!v.ObjVal.empty())
                    {
                        for (std::size_t i = 0; i < v.ObjVal.size(); ++i)
                        {
                            if (i > 0) out.push_back(',');
                            if (pretty) nl(indent + 1);
                            AppendEscapedString(out, v.ObjVal[i].first, escapeScriptClose);
                            out += pretty ? ": " : ":";
                            DumpImpl(v.ObjVal[i].second, out, pretty, escapeScriptClose, indent + 1);
                        }
                        if (pretty) nl(indent);
                    }
                    out.push_back('}');
                    break;
            }
        }

        class Parser
        {
        public:
            explicit Parser(std::string_view src) : m_src(src) {}

            bool Parse(JsonValue& out, std::string& err)
            {
                SkipWs();
                if (!ParseValue(out, err, 0)) return false;
                SkipWs();
                if (m_pos != m_src.size())
                {
                    err = "unexpected trailing characters at byte " + std::to_string(m_pos);
                    return false;
                }
                return true;
            }

        private:
            std::string_view m_src;
            std::size_t m_pos = 0;

            void SkipWs()
            {
                while (m_pos < m_src.size())
                {
                    const char c = m_src[m_pos];
                    if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                        ++m_pos;
                    else
                        break;
                }
            }

            bool MatchLiteral(std::string_view lit)
            {
                if (m_src.substr(m_pos, lit.size()) == lit)
                {
                    m_pos += lit.size();
                    return true;
                }
                return false;
            }

            static void AppendUtf8(std::string& out, std::uint32_t cp)
            {
                if (cp <= 0x7F)
                {
                    out.push_back(static_cast<char>(cp));
                }
                else if (cp <= 0x7FF)
                {
                    out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
                    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                }
                else if (cp <= 0xFFFF)
                {
                    out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
                    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                }
                else
                {
                    out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
                    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                }
            }

            bool ParseHex4(std::uint32_t& out)
            {
                if (m_pos + 4 > m_src.size()) return false;
                std::uint32_t v = 0;
                for (int i = 0; i < 4; ++i)
                {
                    const char c = m_src[m_pos + i];
                    v <<= 4;
                    if (c >= '0' && c <= '9') v |= static_cast<std::uint32_t>(c - '0');
                    else if (c >= 'a' && c <= 'f') v |= static_cast<std::uint32_t>(10 + c - 'a');
                    else if (c >= 'A' && c <= 'F') v |= static_cast<std::uint32_t>(10 + c - 'A');
                    else return false;
                }
                m_pos += 4;
                out = v;
                return true;
            }

            bool ParseString(std::string& out, std::string& err)
            {
                if (m_pos >= m_src.size() || m_src[m_pos] != '"')
                {
                    err = "expected '\"' at byte " + std::to_string(m_pos);
                    return false;
                }
                ++m_pos;
                out.clear();
                while (m_pos < m_src.size())
                {
                    const char c = m_src[m_pos++];
                    if (c == '"') return true;
                    if (c == '\\')
                    {
                        if (m_pos >= m_src.size())
                        {
                            err = "unterminated escape in string";
                            return false;
                        }
                        const char esc = m_src[m_pos++];
                        switch (esc)
                        {
                            case '"': out.push_back('"'); break;
                            case '\\': out.push_back('\\'); break;
                            case '/': out.push_back('/'); break;
                            case 'b': out.push_back('\b'); break;
                            case 'f': out.push_back('\f'); break;
                            case 'n': out.push_back('\n'); break;
                            case 'r': out.push_back('\r'); break;
                            case 't': out.push_back('\t'); break;
                            case 'u':
                            {
                                std::uint32_t cp = 0;
                                if (!ParseHex4(cp))
                                {
                                    err = "invalid \\u escape";
                                    return false;
                                }
                                if (cp >= 0xD800 && cp <= 0xDBFF &&
                                    m_pos + 6 <= m_src.size() &&
                                    m_src[m_pos] == '\\' && m_src[m_pos + 1] == 'u')
                                {
                                    m_pos += 2;
                                    std::uint32_t low = 0;
                                    if (!ParseHex4(low))
                                    {
                                        err = "invalid surrogate escape";
                                        return false;
                                    }
                                    cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                                }
                                AppendUtf8(out, cp);
                                break;
                            }
                            default:
                                err = "unknown escape sequence";
                                return false;
                        }
                    }
                    else
                    {
                        out.push_back(c);
                    }
                }
                err = "unterminated string";
                return false;
            }

            bool ParseNumber(JsonValue& out, std::string& err)
            {
                const std::size_t start = m_pos;
                if (m_pos < m_src.size() && m_src[m_pos] == '-') ++m_pos;
                bool isFloat = false;
                while (m_pos < m_src.size() && m_src[m_pos] >= '0' && m_src[m_pos] <= '9') ++m_pos;
                if (m_pos < m_src.size() && m_src[m_pos] == '.')
                {
                    isFloat = true;
                    ++m_pos;
                    while (m_pos < m_src.size() && m_src[m_pos] >= '0' && m_src[m_pos] <= '9') ++m_pos;
                }
                if (m_pos < m_src.size() && (m_src[m_pos] == 'e' || m_src[m_pos] == 'E'))
                {
                    isFloat = true;
                    ++m_pos;
                    if (m_pos < m_src.size() && (m_src[m_pos] == '+' || m_src[m_pos] == '-')) ++m_pos;
                    while (m_pos < m_src.size() && m_src[m_pos] >= '0' && m_src[m_pos] <= '9') ++m_pos;
                }
                const char* begin = m_src.data() + start;
                const char* end = m_src.data() + m_pos;
                if (!isFloat)
                {
                    std::int64_t val = 0;
                    auto [ptr, ec] = std::from_chars(begin, end, val);
                    if (ec == std::errc{} && ptr == end)
                    {
                        out = JsonValue::Int(val);
                        return true;
                    }
                }
                const std::string numStr(begin, end);
                char* endPtr = nullptr;
                const double dval = std::strtod(numStr.c_str(), &endPtr);
                if (endPtr != numStr.c_str() + numStr.size() || !std::isfinite(dval))
                {
                    err = "invalid number at byte " + std::to_string(start);
                    return false;
                }
                out = JsonValue::Double(dval);
                return true;
            }

            bool ParseValue(JsonValue& out, std::string& err, int depth)
            {
                if (depth > 128)
                {
                    err = "JSON nesting too deep";
                    return false;
                }
                SkipWs();
                if (m_pos >= m_src.size())
                {
                    err = "unexpected end of input";
                    return false;
                }
                const char c = m_src[m_pos];
                if (c == '{')
                {
                    ++m_pos;
                    out = JsonValue::MakeObject();
                    SkipWs();
                    if (m_pos < m_src.size() && m_src[m_pos] == '}')
                    {
                        ++m_pos;
                        return true;
                    }
                    while (true)
                    {
                        SkipWs();
                        std::string key;
                        if (!ParseString(key, err)) return false;
                        SkipWs();
                        if (m_pos >= m_src.size() || m_src[m_pos] != ':')
                        {
                            err = "expected ':' at byte " + std::to_string(m_pos);
                            return false;
                        }
                        ++m_pos;
                        JsonValue val;
                        if (!ParseValue(val, err, depth + 1)) return false;
                        out.ObjVal.emplace_back(std::move(key), std::move(val));
                        SkipWs();
                        if (m_pos < m_src.size() && m_src[m_pos] == ',')
                        {
                            ++m_pos;
                            continue;
                        }
                        if (m_pos < m_src.size() && m_src[m_pos] == '}')
                        {
                            ++m_pos;
                            return true;
                        }
                        err = "expected ',' or '}' at byte " + std::to_string(m_pos);
                        return false;
                    }
                }
                if (c == '[')
                {
                    ++m_pos;
                    out = JsonValue::MakeArray();
                    SkipWs();
                    if (m_pos < m_src.size() && m_src[m_pos] == ']')
                    {
                        ++m_pos;
                        return true;
                    }
                    while (true)
                    {
                        JsonValue item;
                        if (!ParseValue(item, err, depth + 1)) return false;
                        out.ArrVal.push_back(std::move(item));
                        SkipWs();
                        if (m_pos < m_src.size() && m_src[m_pos] == ',')
                        {
                            ++m_pos;
                            continue;
                        }
                        if (m_pos < m_src.size() && m_src[m_pos] == ']')
                        {
                            ++m_pos;
                            return true;
                        }
                        err = "expected ',' or ']' at byte " + std::to_string(m_pos);
                        return false;
                    }
                }
                if (c == '"')
                {
                    std::string s;
                    if (!ParseString(s, err)) return false;
                    out = JsonValue::String(std::move(s));
                    return true;
                }
                if (c == 't' && MatchLiteral("true"))
                {
                    out = JsonValue::Bool(true);
                    return true;
                }
                if (c == 'f' && MatchLiteral("false"))
                {
                    out = JsonValue::Bool(false);
                    return true;
                }
                if (c == 'n' && MatchLiteral("null"))
                {
                    out = JsonValue::Null();
                    return true;
                }
                if (c == '-' || (c >= '0' && c <= '9'))
                {
                    return ParseNumber(out, err);
                }
                err = "unexpected character at byte " + std::to_string(m_pos);
                return false;
            }
        };
    }

    inline bool ParseJson(std::string_view text, JsonValue& out, std::string& err)
    {
        JsonDetail::Parser p(text);
        return p.Parse(out, err);
    }

    inline std::string DumpJson(const JsonValue& v, bool pretty = false, bool escapeScriptClose = false)
    {
        std::string out;
        out.reserve(pretty ? 1024 : 256);
        JsonDetail::DumpImpl(v, out, pretty, escapeScriptClose, 0);
        return out;
    }
}
