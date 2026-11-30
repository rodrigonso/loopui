#define _CRT_SECURE_NO_WARNINGS

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    bool IsIdentStart(unsigned char c) { return std::isalpha(c) != 0 || c == '_'; }
    bool IsIdentChar(unsigned char c) { return std::isalnum(c) != 0 || c == '_'; }
    bool Contains(std::string_view s, std::string_view needle) { return s.find(needle) != std::string_view::npos; }

    bool InList(std::string_view v, std::initializer_list<std::string_view> list)
    {
        for (std::string_view item : list)
            if (v == item) return true;
        return false;
    }

    std::string Trim(std::string_view s)
    {
        size_t a = 0;
        size_t b = s.size();
        while (a < b && std::isspace((unsigned char)s[a])) ++a;
        while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
        return std::string(s.substr(a, b - a));
    }

    std::string ReadFile(const fs::path& path, bool* ok)
    {
        *ok = false;
        FILE* f = fopen(path.string().c_str(), "rb");
        if (!f) return {};
        fseek(f, 0, SEEK_END);
        long size = ftell(f);
        if (size < 0)
        {
            fclose(f);
            return {};
        }
        fseek(f, 0, SEEK_SET);
        std::string text((size_t)size, '\0');
        if (size > 0 && fread(text.data(), 1, (size_t)size, f) != (size_t)size)
        {
            fclose(f);
            return {};
        }
        fclose(f);
        *ok = true;
        return text;
    }

    std::string NormalizeLf(std::string_view text)
    {
        std::string out;
        out.reserve(text.size());
        for (size_t i = 0; i < text.size(); ++i)
        {
            if (text[i] == '\r')
            {
                if (i + 1 < text.size() && text[i + 1] == '\n') continue;
                out.push_back('\n');
            }
            else
            {
                out.push_back(text[i]);
            }
        }
        return out;
    }

    bool WriteFile(const fs::path& path, const std::string& content)
    {
        FILE* f = fopen(path.string().c_str(), "wb");
        if (!f) return false;
        const bool ok = content.empty() || fwrite(content.data(), 1, content.size(), f) == content.size();
        fclose(f);
        return ok;
    }

    bool IsExcludedHeader(std::string_view rel)
    {
        if (!rel.ends_with(".h")) return true;
        if (rel.ends_with("_internal.h") || rel.ends_with("_internals.h")) return true;
        for (std::string_view seg : { "/win32/", "/macos/", "/d3d11/", "/metal/", "/winhttp/", "/nsurlsession/", "/wic/", "/imageio/" })
            if (Contains(rel, seg)) return true;
        return InList(rel, {
            "loopui/pch.h",
            "loopui/pch_platform.h",
            "loopui/win32.h",
            "loopui/macos.h",
            "loopui/layering_assertions.h",
            "loopui/core/compiler.h",
            "loopui/core/emoji.h",
            "loopui/platform/memory/memory.h",
            "loopui/platform/windowing/windowing.h",
            "loopui/platform/renderer/draw_list.h",
            "loopui/platform/renderer/glyph_atlas.h",
            "loopui/platform/renderer/image_cache.h",
            "loopui/platform/renderer/material.h",
            "loopui/platform/renderer/shader_abi.h",
            "loopui/platform/renderer/text_policy.h",
            "loopui/platform/renderer/text_shaper.h",
            "loopui/runtime/host_loop.h",
            "loopui/ui/debug_overlay.h",
            "loopui/ui/input/router.h",
            "loopui/ui/components/component.h",
            "loopui/ui/components/flyouts/flyout_core.h",
            "loopui/ui/components/flyouts/picker_field.h",
            "loopui/ui/components/scroll_core.h",
            "loopui/ui/components/reorder_core.h",
            "loopui/ui/components/type_ahead.h",
            "loopui/ui/components/collections/collection_data.h",
            "loopui/ui/components/collections/grid_core.h",
            "loopui/ui/components/collections/id_table.h",
            "loopui/ui/components/collections/list_core.h",
            "loopui/ui/components/collections/selection_core.h",
            "loopui/ui/components/collections/virtualization_core.h",
            "loopui/ui/components/text/text_core.h",
        });
    }

    int CategoryOrder(std::string_view rel)
    {
        if (rel.starts_with("loopui/core/")) return 0;
        if (rel.starts_with("loopui/runtime/") || rel.starts_with("loopui/platform/")) return 1;
        if (rel == "loopui/ui/components/chrome.h" || (rel.starts_with("loopui/ui/") && !rel.starts_with("loopui/ui/components/")))
            return 2;
        return 3;
    }

    const char* CategoryName(int category)
    {
        switch (category)
        {
        case 0: return "Core";
        case 1: return "Runtime & Services";
        case 2: return "UI Foundation";
        default: return "UI Components";
        }
    }

    std::string TitleCaseStem(std::string_view rel)
    {
        size_t slash = rel.rfind('/');
        std::string_view file = slash == std::string_view::npos ? rel : rel.substr(slash + 1);
        if (file.ends_with(".h")) file.remove_suffix(2);

        if (file == "ui") return "UI Core";
        if (file == "schar") return "SChar & String Utilities";
        if (file == "sstring") return "SString";
        if (file == "sarray") return "SArray";
        if (file == "spool") return "SPool";
        if (file == "ssparseset") return "SSparseSet";
        if (file == "basictypes") return "Basic Types";
        if (file == "http") return "HTTP";
        if (file == "json") return "JSON";
        if (file == "filesystem") return "FileSystem";
        if (file == "toolbar") return "Toolbar & StatusBar";

        std::string out;
        bool cap = true;
        for (char c : file)
        {
            if (c == '_')
            {
                cap = true;
            }
            else
            {
                out.push_back(cap ? (char)std::toupper((unsigned char)c) : c);
                cap = false;
            }
        }
        return out;
    }

    enum class TokKind
    {
        Ident,
        Number,
        String,
        Char,
        Symbol,
        Eof,
    };

    struct Token
    {
        TokKind Kind = TokKind::Eof;
        std::string Text;
    };

    struct MacroDef
    {
        std::string Name;
        std::string Params;
        std::string Body;
    };

    struct LexedHeader
    {
        std::vector<Token> Tokens;
        std::vector<MacroDef> Macros;
    };

    LexedHeader Lex(std::string_view raw)
    {
        std::string src = NormalizeLf(raw);
        LexedHeader out;

        std::string code;
        code.reserve(src.size());
        size_t i = 0;
        const size_t n = src.size();
        bool atLineStart = true;

        while (i < n)
        {
            if (atLineStart)
            {
                size_t ws = i;
                while (ws < n && (src[ws] == ' ' || src[ws] == '\t')) ++ws;
                if (ws < n && src[ws] == '#')
                {
                    std::string line;
                    size_t p = ws + 1;
                    while (p < n)
                    {
                        if (src[p] == '\\' && p + 1 < n && src[p + 1] == '\n')
                        {
                            line.push_back(' ');
                            p += 2;
                            continue;
                        }
                        if (src[p] == '\n')
                        {
                            ++p;
                            break;
                        }
                        line.push_back(src[p++]);
                    }
                    std::string trimmed = Trim(line);
                    if (trimmed.starts_with("define "))
                    {
                        std::string rest = Trim(std::string_view(trimmed).substr(7));
                        size_t nameEnd = 0;
                        while (nameEnd < rest.size() && IsIdentChar((unsigned char)rest[nameEnd])) ++nameEnd;
                        if (nameEnd > 0)
                        {
                            MacroDef m;
                            m.Name = rest.substr(0, nameEnd);
                            size_t pos = nameEnd;
                            if (pos < rest.size() && rest[pos] == '(')
                            {
                                size_t close = rest.find(')', pos);
                                if (close != std::string::npos)
                                {
                                    m.Params = rest.substr(pos, close - pos + 1);
                                    pos = close + 1;
                                }
                            }
                            m.Body = Trim(std::string_view(rest).substr(pos));
                            out.Macros.push_back(std::move(m));
                        }
                    }
                    code.push_back('\n');
                    i = p;
                    atLineStart = true;
                    continue;
                }
            }

            if (src[i] == '/' && i + 1 < n && src[i + 1] == '/')
            {
                while (i < n && src[i] != '\n') ++i;
                continue;
            }
            if (src[i] == '/' && i + 1 < n && src[i + 1] == '*')
            {
                i += 2;
                while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/'))
                {
                    if (src[i] == '\n') code.push_back('\n');
                    ++i;
                }
                if (i + 1 < n) i += 2;
                code.push_back(' ');
                continue;
            }
            if (src[i] == '"' || src[i] == '\'')
            {
                char quote = src[i];
                code.push_back(src[i++]);
                while (i < n)
                {
                    char c = src[i++];
                    code.push_back(c);
                    if (c == '\\' && i < n) code.push_back(src[i++]);
                    else if (c == quote) break;
                }
                atLineStart = false;
                continue;
            }

            char c = src[i++];
            code.push_back(c);
            if (c == '\n') atLineStart = true;
            else if (c != ' ' && c != '\t') atLineStart = false;
        }

        size_t pos = 0;
        const size_t m = code.size();
        while (pos < m)
        {
            unsigned char c = (unsigned char)code[pos];
            if (std::isspace(c))
            {
                ++pos;
                continue;
            }
            if ((c == 'u' || c == 'U' || c == 'L') && pos + 1 < m && (code[pos + 1] == '"' || code[pos + 1] == '\''))
            {
                char prefix = code[pos++];
                char quote = code[pos++];
                std::string lit;
                lit.push_back(prefix);
                lit.push_back(quote);
                while (pos < m)
                {
                    char ch = code[pos++];
                    lit.push_back(ch);
                    if (ch == '\\' && pos < m) lit.push_back(code[pos++]);
                    else if (ch == quote) break;
                }
                out.Tokens.push_back({ quote == '"' ? TokKind::String : TokKind::Char, std::move(lit) });
                continue;
            }
            if (c == '"' || c == '\'')
            {
                char quote = code[pos++];
                std::string lit;
                lit.push_back(quote);
                while (pos < m)
                {
                    char ch = code[pos++];
                    lit.push_back(ch);
                    if (ch == '\\' && pos < m) lit.push_back(code[pos++]);
                    else if (ch == quote) break;
                }
                out.Tokens.push_back({ quote == '"' ? TokKind::String : TokKind::Char, std::move(lit) });
                continue;
            }
            if (IsIdentStart(c))
            {
                size_t start = pos;
                while (pos < m && IsIdentChar((unsigned char)code[pos])) ++pos;
                out.Tokens.push_back({ TokKind::Ident, code.substr(start, pos - start) });
                continue;
            }
            if (std::isdigit(c))
            {
                size_t start = pos;
                while (pos < m && (std::isalnum((unsigned char)code[pos]) || code[pos] == '.' || code[pos] == '\'')) ++pos;
                out.Tokens.push_back({ TokKind::Number, code.substr(start, pos - start) });
                continue;
            }
            if (pos + 2 < m && code[pos] == '.' && code[pos + 1] == '.' && code[pos + 2] == '.')
            {
                out.Tokens.push_back({ TokKind::Symbol, "..." });
                pos += 3;
                continue;
            }
            if (pos + 1 < m)
            {
                std::string_view two(code.data() + pos, 2);
                if (InList(two, { "::", "->", "==", "!=", "<=", ">=", "&&", "||", "<<", ">>", "+=", "-=", "*=", "/=", "|=", "&=" }))
                {
                    out.Tokens.push_back({ TokKind::Symbol, std::string(two) });
                    pos += 2;
                    continue;
                }
            }
            out.Tokens.push_back({ TokKind::Symbol, std::string(1, code[pos++]) });
        }
        out.Tokens.push_back({ TokKind::Eof, {} });
        return out;
    }

    bool NeedsSpace(const Token& prev, const Token& cur)
    {
        if (prev.Text.empty()) return false;
        const std::string& a = prev.Text;
        const std::string& b = cur.Text;
        if (a == "::" || b == "::") return false;
        if (b == "," || b == ";" || b == ")" || b == "]" || b == "...") return false;
        if (a == "(" || a == "[" || a == "!" || a == "~") return false;
        if (b == "(" && (prev.Kind == TokKind::Ident || a == ">" || a == ")"))
        {
            return InList(a, { "operator", "return", "if", "for", "while", "switch" });
        }
        if (b == "[") return false;
        if (a == "<" && b != "=") return false;
        if (b == "<" && prev.Kind == TokKind::Ident && a != "operator" && a != "template") return false;
        if (b == ">" && a != "-") return false;
        if (a == "*" || a == "&")
        {
            if (b == "*" || b == "&" || b == ")" || b == "," || b == ";") return false;
            return cur.Kind == TokKind::Ident || b == "const";
        }
        if ((b == "*" || b == "&") && (prev.Kind == TokKind::Ident || a == ">")) return false;
        if (a == "{" && b == "}") return false;
        return true;
    }

    std::string JoinTokens(const std::vector<Token>& tokens, size_t from, size_t to)
    {
        std::string out;
        Token prev = {};
        for (size_t i = from; i < to; ++i)
        {
            const Token& cur = tokens[i];
            if (cur.Kind == TokKind::Ident && (cur.Text == "inline" || cur.Text == "S_NOINLINE")) continue;
            if (cur.Kind == TokKind::Ident && cur.Text == "LOOPUI_S" && i + 3 < to && tokens[i + 1].Text == "(" && tokens[i + 3].Text == ")")
            {
                if (!out.empty() && NeedsSpace(prev, cur)) out.push_back(' ');
                out += "S(";
                out += tokens[i + 2].Text;
                out += ")";
                prev = tokens[i + 3];
                i += 3;
                continue;
            }
            if (!out.empty() && NeedsSpace(prev, cur)) out.push_back(' ');
            out += cur.Text;
            prev = cur;
        }
        return out;
    }

    std::string BuilderGroupTitle(std::string_view macro)
    {
        if (!macro.starts_with("S_UI_") || !macro.ends_with("_BUILDERS")) return {};
        std::string_view inner = macro.substr(5, macro.size() - 5 - 9);
        if (inner.starts_with("NO_")) return {};
        std::string out;
        bool cap = true;
        for (char c : inner)
        {
            if (c == '_')
            {
                out.push_back(' ');
                cap = true;
            }
            else
            {
                out.push_back(cap ? (char)std::toupper((unsigned char)c) : (char)std::tolower((unsigned char)c));
                cap = false;
            }
        }
        return out;
    }

    struct Parser
    {
        const std::vector<Token>& T;
        size_t Pos = 0;

        const Token& Peek(size_t offset = 0) const
        {
            size_t idx = Pos + offset;
            return idx < T.size() ? T[idx] : T.back();
        }
        bool AtEnd() const { return Peek().Kind == TokKind::Eof; }

        void SkipBalanced(const char* open, const char* close)
        {
            if (Peek().Text != open) return;
            int depth = 0;
            while (!AtEnd())
            {
                if (Peek().Text == open) ++depth;
                else if (Peek().Text == close && --depth == 0)
                {
                    ++Pos;
                    return;
                }
                ++Pos;
            }
        }

        void SkipAngle()
        {
            if (Peek().Text != "<") return;
            int depth = 0;
            while (!AtEnd())
            {
                if (Peek().Text == "<") ++depth;
                else if (Peek().Text == ">")
                {
                    if (--depth == 0) { ++Pos; return; }
                }
                else if (Peek().Text == ">>")
                {
                    depth -= 2;
                    ++Pos;
                    if (depth <= 0) return;
                    continue;
                }
                ++Pos;
            }
        }

        void SkipToSemi()
        {
            while (!AtEnd())
            {
                if (Peek().Text == "{") SkipBalanced("{", "}");
                else if (Peek().Text == ";") { ++Pos; return; }
                else ++Pos;
            }
        }

        std::string ParseTemplatePrefix()
        {
            if (Peek().Text != "template") return {};
            size_t start = Pos++;
            SkipAngle();
            return JoinTokens(T, start, Pos);
        }

        bool IsInternalNamespace(std::string_view name)
        {
            if (name.empty()) return true;
            size_t pos = 0;
            while (pos < name.size())
            {
                size_t next = name.find("::", pos);
                std::string_view part = next == std::string_view::npos ? name.substr(pos) : name.substr(pos, next - pos);
                if (part == "Internal" || part.ends_with("Internal")) return true;
                if (next == std::string_view::npos) break;
                pos = next + 2;
            }
            return false;
        }

        void ParseStructBody(const std::string& structName, const std::string& indent, std::vector<std::string>& lines,
            std::string& typeNameOut)
        {
            std::vector<std::string> builders;
            bool isPublic = true;
            while (!AtEnd() && Peek().Text != "}")
            {
                if (Peek().Text == ";") { ++Pos; continue; }
                if (Peek().Text == "public" && Peek(1).Text == ":") { isPublic = true; Pos += 2; continue; }
                if ((Peek().Text == "private" || Peek().Text == "protected") && Peek(1).Text == ":")
                {
                    isPublic = false;
                    Pos += 2;
                    continue;
                }
                if (Peek().Text == "static_assert")
                {
                    ++Pos;
                    SkipBalanced("(", ")");
                    if (Peek().Text == ";") ++Pos;
                    continue;
                }
                if (Peek().Kind == TokKind::Ident && Peek().Text.starts_with("S_UI_"))
                {
                    std::string macro = Peek().Text;
                    ++Pos;
                    if (Peek().Text == "(") SkipBalanced("(", ")");
                    std::string group = BuilderGroupTitle(macro);
                    if (!group.empty()) builders.push_back(std::move(group));
                    continue;
                }
                if (Peek().Kind == TokKind::Ident && Peek().Text.starts_with("S_FLEXIBLE_ARRAY_"))
                {
                    ++Pos;
                    continue;
                }
                if (Peek().Text == "[")
                {
                    SkipBalanced("[", "]");
                    continue;
                }
                if (!isPublic)
                {
                    SkipMemberOrDecl();
                    continue;
                }

                std::string tmpl = ParseTemplatePrefix();
                if (Peek().Text == "struct" || Peek().Text == "class")
                {
                    size_t start = Pos;
                    ++Pos;
                    std::string nestedName = Peek().Kind == TokKind::Ident ? Peek().Text : "";
                    if (nestedName == "Data" || nestedName.starts_with("_"))
                    {
                        while (!AtEnd() && Peek().Text != "{" && Peek().Text != ";") ++Pos;
                        if (Peek().Text == "{") SkipBalanced("{", "}");
                        if (Peek().Text == ";") ++Pos;
                        continue;
                    }
                    Pos = start;
                    std::vector<std::string> nested;
                    ParseTypeDecl(tmpl, indent, nested);
                    lines.insert(lines.end(), nested.begin(), nested.end());
                    continue;
                }
                if (Peek().Text == "enum")
                {
                    std::vector<std::string> nested;
                    ParseEnumDecl(indent, nested);
                    lines.insert(lines.end(), nested.begin(), nested.end());
                    continue;
                }
                if (Peek().Text == "using" || Peek().Text == "typedef")
                {
                    size_t start = Pos;
                    while (!AtEnd() && Peek().Text != ";") ++Pos;
                    std::string decl = JoinTokens(T, start, Pos);
                    if (Peek().Text == ";") ++Pos;
                    lines.push_back(indent + decl + ";");
                    continue;
                }

                size_t start = Pos;
                size_t parenPos = std::string::npos;
                size_t eqPos = std::string::npos;
                size_t endSig = Pos;
                while (!AtEnd())
                {
                    if (Peek().Text == ";")
                    {
                        endSig = Pos++;
                        break;
                    }
                    if (Peek().Text == "(" && parenPos == std::string::npos && eqPos == std::string::npos)
                    {
                        parenPos = Pos;
                        SkipBalanced("(", ")");
                        continue;
                    }
                    if (Peek().Text == "=" && eqPos == std::string::npos)
                    {
                        eqPos = Pos;
                    }
                    if (Peek().Text == "{")
                    {
                        if (parenPos != std::string::npos && eqPos == std::string::npos)
                        {
                            endSig = Pos;
                            SkipBalanced("{", "}");
                            if (Peek().Text == ";") ++Pos;
                            break;
                        }
                        SkipBalanced("{", "}");
                        continue;
                    }
                    if (Peek().Text == ":" && parenPos != std::string::npos && eqPos == std::string::npos)
                    {
                        endSig = Pos;
                        while (!AtEnd() && Peek().Text != "{" && Peek().Text != ";") ++Pos;
                        if (Peek().Text == "{") SkipBalanced("{", "}");
                        if (Peek().Text == ";") ++Pos;
                        break;
                    }
                    ++Pos;
                }

                if (endSig <= start) continue;
                std::string memberName;
                if (parenPos != std::string::npos && parenPos > start)
                {
                    memberName = T[parenPos - 1].Text;
                    if (parenPos >= start + 2 && T[parenPos - 2].Text == "operator") memberName = "operator" + memberName;
                }
                else
                {
                    size_t scanEnd = eqPos != std::string::npos ? eqPos : endSig;
                    for (size_t k = start; k < scanEnd; ++k)
                    {
                        if (T[k].Text == ":")
                        {
                            scanEnd = k;
                            break;
                        }
                    }
                    for (size_t k = scanEnd; k > start; --k)
                    {
                        if (T[k - 1].Kind == TokKind::Ident)
                        {
                            memberName = T[k - 1].Text;
                            break;
                        }
                    }
                }

                if (memberName == "CaptureData" || memberName.starts_with("_") || memberName == structName || memberName == "~" + structName)
                    continue;
                if (memberName == "TypeName" && eqPos != std::string::npos)
                {
                    for (size_t k = eqPos + 1; k < endSig; ++k)
                    {
                        if (T[k].Kind == TokKind::String)
                        {
                            typeNameOut = T[k].Text;
                            break;
                        }
                    }
                    continue;
                }

                std::string sig = JoinTokens(T, start, endSig);
                if (sig.empty()) continue;
                if (!tmpl.empty()) sig = tmpl + " " + sig;
                lines.push_back(indent + sig + ";");
            }
            if (Peek().Text == "}") ++Pos;
            if (!builders.empty())
            {
                std::string joined = indent + "// Builders: ";
                for (size_t i = 0; i < builders.size(); ++i)
                {
                    if (i) joined += ", ";
                    joined += builders[i];
                }
                lines.insert(lines.begin(), std::move(joined));
            }
        }

        void SkipMemberOrDecl()
        {
            while (!AtEnd() && Peek().Text != "}")
            {
                if (Peek().Text == ";") { ++Pos; return; }
                if (Peek().Text == "{")
                {
                    SkipBalanced("{", "}");
                    if (Peek().Text == ";") ++Pos;
                    return;
                }
                ++Pos;
            }
        }

        void ParseEnumDecl(const std::string& indent, std::vector<std::string>& out)
        {
            size_t start = Pos++;
            bool isClass = false;
            if (Peek().Text == "class" || Peek().Text == "struct")
            {
                isClass = true;
                ++Pos;
            }
            std::string name;
            if (Peek().Kind == TokKind::Ident) name = Peek().Text, ++Pos;
            std::string base;
            if (Peek().Text == ":")
            {
                size_t baseStart = Pos++;
                while (!AtEnd() && Peek().Text != "{" && Peek().Text != ";") ++Pos;
                base = " " + JoinTokens(T, baseStart, Pos);
            }
            if (Peek().Text == ";")
            {
                ++Pos;
                out.push_back(indent + JoinTokens(T, start, Pos - 1) + ";");
                return;
            }
            if (Peek().Text != "{")
            {
                SkipToSemi();
                return;
            }
            ++Pos;
            std::vector<std::string> items;
            while (!AtEnd() && Peek().Text != "}")
            {
                size_t itemStart = Pos;
                while (!AtEnd() && Peek().Text != "," && Peek().Text != "}") ++Pos;
                std::string item = JoinTokens(T, itemStart, Pos);
                if (!item.empty()) items.push_back(std::move(item));
                if (Peek().Text == ",") ++Pos;
            }
            if (Peek().Text == "}") ++Pos;
            if (Peek().Text == ";") ++Pos;

            std::string header = indent + (isClass ? "enum class " : "enum ") + name + base;
            if (name == "Id" && items.size() <= 3)
            {
                out.push_back(header + " { None = 0, /* see tools/icon_catalog.txt */, Count };");
                return;
            }
            std::string single = header + " { ";
            for (size_t i = 0; i < items.size(); ++i)
            {
                if (i) single += ", ";
                single += items[i];
            }
            single += " };";
            if (single.size() <= 110)
            {
                out.push_back(std::move(single));
            }
            else
            {
                out.push_back(header + " {");
                std::string row = indent + "  ";
                for (size_t i = 0; i < items.size(); ++i)
                {
                    std::string piece = items[i] + (i + 1 < items.size() ? ", " : "");
                    if (row.size() + piece.size() > 106 && row.size() > indent.size() + 2)
                    {
                        while (!row.empty() && row.back() == ' ') row.pop_back();
                        out.push_back(row);
                        row = indent + "  " + piece;
                    }
                    else
                    {
                        row += piece;
                    }
                }
                if (row.size() > indent.size() + 2)
                {
                    while (!row.empty() && row.back() == ' ') row.pop_back();
                    out.push_back(row);
                }
                out.push_back(indent + "};");
            }
        }

        void ParseTypeDecl(const std::string& tmpl, const std::string& indent, std::vector<std::string>& out)
        {
            std::string kind = Peek().Text;
            ++Pos;
            if (Peek().Kind != TokKind::Ident)
            {
                SkipToSemi();
                return;
            }
            std::string name = Peek().Text;
            ++Pos;
            size_t headerStart = Pos;
            while (!AtEnd() && Peek().Text != "{" && Peek().Text != ";") ++Pos;
            std::string inheritance = JoinTokens(T, headerStart, Pos);
            std::string prefix = indent + (tmpl.empty() ? "" : tmpl + " ") + kind + " " + name
                + (inheritance.empty() ? "" : " " + inheritance);
            if (Peek().Text == ";")
            {
                ++Pos;
                if (name == "State" || name == "Context" || name == "Host" || name == "Queue" || name == "Target" || name == "Element")
                    out.push_back(prefix + ";");
                return;
            }
            if (Peek().Text != "{")
            {
                SkipToSemi();
                return;
            }
            ++Pos;
            std::vector<std::string> body;
            std::string typeName;
            ParseStructBody(name, indent + "  ", body, typeName);
            if (Peek().Text == ";") ++Pos;
            if (body.empty())
            {
                std::string suffix = typeName.empty() ? " {};" : (" { /* type: " + typeName + " */ };");
                out.push_back(prefix + suffix);
            }
            else
            {
                out.push_back(prefix + (typeName.empty() ? " {" : (" { // type: " + typeName)));
                for (const std::string& line : body) out.push_back(line);
                out.push_back(indent + "};");
            }
        }

        void ParseScope(const std::string& nsPrefix, const std::string& indent, std::vector<std::string>& out)
        {
            while (!AtEnd() && Peek().Text != "}")
            {
                if (Peek().Text == ";") { ++Pos; continue; }
                if (Peek().Text == "static_assert")
                {
                    ++Pos;
                    SkipBalanced("(", ")");
                    if (Peek().Text == ";") ++Pos;
                    continue;
                }
                if (Peek().Text == "[")
                {
                    SkipBalanced("[", "]");
                    continue;
                }
                if (Peek().Text == "extern" && Peek(1).Kind == TokKind::String)
                {
                    Pos += 2;
                    if (Peek().Text == "{")
                    {
                        ++Pos;
                        ParseScope(nsPrefix, indent, out);
                        if (Peek().Text == "}") ++Pos;
                    }
                    continue;
                }
                if (Peek().Text == "namespace")
                {
                    ++Pos;
                    std::string nsName;
                    while (!AtEnd() && Peek().Text != "{" && Peek().Text != ";" && Peek().Text != "=")
                    {
                        nsName += Peek().Text;
                        ++Pos;
                    }
                    if (Peek().Text == "=")
                    {
                        SkipToSemi();
                        continue;
                    }
                    if (Peek().Text != "{")
                    {
                        if (Peek().Text == ";") ++Pos;
                        continue;
                    }
                    if (IsInternalNamespace(nsName))
                    {
                        SkipBalanced("{", "}");
                        continue;
                    }
                    ++Pos;
                    std::vector<std::string> inner;
                    ParseScope(nsPrefix.empty() ? nsName : (nsPrefix + "::" + nsName), indent + "  ", inner);
                    if (Peek().Text == "}") ++Pos;
                    if (!inner.empty())
                    {
                        out.push_back(indent + "namespace " + nsName + " {");
                        for (const std::string& line : inner) out.push_back(line);
                        out.push_back(indent + "}");
                    }
                    continue;
                }

                std::string tmpl = ParseTemplatePrefix();
                if (Peek().Text == "enum")
                {
                    ParseEnumDecl(indent, out);
                    continue;
                }
                if (Peek().Text == "struct" || Peek().Text == "class")
                {
                    ParseTypeDecl(tmpl, indent, out);
                    continue;
                }
                if (Peek().Text == "using" || Peek().Text == "typedef")
                {
                    size_t start = Pos;
                    while (!AtEnd() && Peek().Text != ";") ++Pos;
                    std::string decl = JoinTokens(T, start, Pos);
                    if (Peek().Text == ";") ++Pos;
                    if (!decl.starts_with("using namespace"))
                        out.push_back(indent + (tmpl.empty() ? "" : tmpl + " ") + decl + ";");
                    continue;
                }

                size_t start = Pos;
                size_t parenPos = std::string::npos;
                size_t eqPos = std::string::npos;
                size_t endSig = Pos;
                while (!AtEnd())
                {
                    if (Peek().Text == ";")
                    {
                        endSig = Pos++;
                        break;
                    }
                    if (Peek().Text == "(" && parenPos == std::string::npos && eqPos == std::string::npos)
                    {
                        parenPos = Pos;
                        SkipBalanced("(", ")");
                        continue;
                    }
                    if (Peek().Text == "=" && eqPos == std::string::npos) eqPos = Pos;
                    if (Peek().Text == "{")
                    {
                        if (parenPos != std::string::npos && eqPos == std::string::npos)
                        {
                            endSig = Pos;
                            SkipBalanced("{", "}");
                            if (Peek().Text == ";") ++Pos;
                            break;
                        }
                        SkipBalanced("{", "}");
                        continue;
                    }
                    ++Pos;
                }
                if (endSig <= start) continue;
                if (parenPos != std::string::npos && parenPos > start && T[parenPos - 1].Text.starts_with("_")) continue;
                std::string sig = JoinTokens(T, start, endSig);
                if (eqPos != std::string::npos && sig.size() > 140)
                {
                    sig = JoinTokens(T, start, eqPos) + " = { ... }";
                }
                if (sig.empty()) continue;
                if (!tmpl.empty()) sig = tmpl + " " + sig;
                out.push_back(indent + sig + ";");
            }
        }
    };

    void AppendBuilderGroupSection(const std::vector<MacroDef>& uiMacros, std::string& doc)
    {
        doc += "## UI Option Builder Groups (`loopui/ui/ui.h`)\n\n";
        doc += "`#include \"loopui/ui/ui.h\"`\n\n";
        doc += "Components inherit builder groups from `UI::ElementOptions` and note them as `// Builders: ...` below.\n\n";
        doc += "```cpp\n";
        for (const MacroDef& m : uiMacros)
        {
            std::string title = BuilderGroupTitle(m.Name);
            if (title.empty()) continue;
            doc += "// " + title + " (" + m.Name + ")\n";
            LexedHeader bodyLex = Lex(m.Body);
            Parser p{ bodyLex.Tokens };
            std::vector<std::string> sigs;
            while (!p.AtEnd())
            {
                if (p.Peek().Kind == TokKind::Ident && p.Peek().Text.starts_with("S_UI_"))
                {
                    std::string sub = BuilderGroupTitle(p.Peek().Text);
                    ++p.Pos;
                    if (p.Peek().Text == "(") p.SkipBalanced("(", ")");
                    if (!sub.empty()) sigs.push_back("  // includes " + sub);
                    continue;
                }
                size_t start = p.Pos;
                size_t parenPos = std::string::npos;
                size_t endSig = p.Pos;
                while (!p.AtEnd())
                {
                    if (p.Peek().Text == "(" && parenPos == std::string::npos)
                    {
                        parenPos = p.Pos;
                        p.SkipBalanced("(", ")");
                        continue;
                    }
                    if (p.Peek().Text == "{")
                    {
                        endSig = p.Pos;
                        p.SkipBalanced("{", "}");
                        break;
                    }
                    if (p.Peek().Text == ";")
                    {
                        endSig = p.Pos++;
                        break;
                    }
                    ++p.Pos;
                }
                if (endSig > start)
                {
                    std::string sig = JoinTokens(bodyLex.Tokens, start, endSig);
                    if (!sig.empty()) sigs.push_back("  " + sig + ";");
                }
            }
            for (const std::string& s : sigs) doc += s + "\n";
            doc += "\n";
        }
        doc += "```\n\n";
    }

    bool IsPublicApiMacro(const MacroDef& m)
    {
        return InList(m.Name, {
            "S",
            "S_FAIL",
            "S_FAIL_IF",
            "SString_Literal",
            "SArena_PushStruct",
            "SArena_PushAndZeroStruct",
        });
    }

    std::string GenerateApiDoc(const fs::path& root)
    {
        struct HeaderEntry
        {
            int Category = 0;
            std::string Rel;
            fs::path Abs;
            std::string Title;
        };

        std::vector<HeaderEntry> headers;
        const fs::path loopuiDir = root / "loopui";
        for (const auto& entry : fs::recursive_directory_iterator(loopuiDir))
        {
            if (!entry.is_regular_file()) continue;
            std::string rel = fs::relative(entry.path(), root).generic_string();
            if (IsExcludedHeader(rel)) continue;
            headers.push_back({ CategoryOrder(rel), rel, entry.path(), TitleCaseStem(rel) });
        }

        std::sort(headers.begin(), headers.end(), [](const HeaderEntry& a, const HeaderEntry& b)
        {
            if (a.Category != b.Category) return a.Category < b.Category;
            return a.Rel < b.Rel;
        });

        std::string doc;
        doc.reserve(128 * 1024);
        doc += "<!-- Generated by tools/loopui_apidocs.cpp from loopui/ public headers. Do not edit by hand. -->\n";
        doc += "# LoopUI API Reference\n\n";
        doc += "Auto-generated from LoopUI's public headers. Query a single section with\n";
        doc += "`loopui docs api <query> --raw` (for example `loopui docs api TextInput --raw`,\n";
        doc += "`loopui docs api StatusBar --raw`, or `loopui docs api RegisterCatalog --raw`).\n\n";
        doc += "## Index\n\n";

        for (int cat = 0; cat < 4; ++cat)
        {
            doc += "- **" + std::string(CategoryName(cat)) + "**: ";
            bool first = true;
            for (const HeaderEntry& h : headers)
            {
                if (h.Category != cat) continue;
                if (!first) doc += ", ";
                first = false;
                doc += h.Title + " (`" + h.Rel + "`)";
            }
            doc += "\n";
        }
        doc += "\n";

        std::vector<MacroDef> uiMacros;
        for (const HeaderEntry& h : headers)
        {
            if (h.Rel == "loopui/ui/ui.h")
            {
                bool ok = false;
                std::string text = ReadFile(h.Abs, &ok);
                if (ok) uiMacros = Lex(text).Macros;
                break;
            }
        }
        if (!uiMacros.empty()) AppendBuilderGroupSection(uiMacros, doc);

        for (const HeaderEntry& h : headers)
        {
            bool ok = false;
            std::string text = ReadFile(h.Abs, &ok);
            if (!ok) continue;

            LexedHeader lexed = Lex(text);
            Parser parser{ lexed.Tokens };
            std::vector<std::string> lines;
            for (const MacroDef& m : lexed.Macros)
            {
                if (IsPublicApiMacro(m)) lines.push_back("#define " + m.Name + m.Params);
            }
            parser.ParseScope("", "", lines);
            if (lines.empty()) continue;

            doc += "## " + h.Title + " (`" + h.Rel + "`)\n\n";
            doc += "`#include \"" + h.Rel + "\"`\n\n";
            doc += "```cpp\n";
            for (const std::string& line : lines) doc += line + "\n";
            doc += "```\n\n";
        }
        return doc;
    }
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        fprintf(stderr, "usage: loopui_apidocs <repo-root> [--check]\n");
        return 2;
    }

    const fs::path root = fs::path(argv[1]);
    bool checkOnly = false;
    for (int i = 2; i < argc; ++i)
    {
        if (std::string_view(argv[i]) == "--check") checkOnly = true;
        else
        {
            fprintf(stderr, "loopui_apidocs: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }

    const fs::path outPath = root / "docs" / "api.md";
    const std::string generated = GenerateApiDoc(root);

    bool existingOk = false;
    const std::string existing = NormalizeLf(ReadFile(outPath, &existingOk));

    if (checkOnly)
    {
        if (!existingOk || existing != generated)
        {
            fprintf(stderr, "loopui_apidocs: docs/api.md is out of date. Run target 'loopui_update_apidocs' or loopui_apidocs <repo-root> to regenerate.\n");
            return 1;
        }
        printf("loopui_apidocs: OK - docs/api.md is up to date (%zu bytes).\n", generated.size());
        return 0;
    }

    if (existingOk && existing == generated)
    {
        printf("loopui_apidocs: docs/api.md unchanged (%zu bytes).\n", generated.size());
        return 0;
    }
    if (!WriteFile(outPath, generated))
    {
        fprintf(stderr, "loopui_apidocs: failed to write %s\n", outPath.string().c_str());
        return 1;
    }
    printf("loopui_apidocs: wrote docs/api.md (%zu bytes).\n", generated.size());
    return 0;
}
