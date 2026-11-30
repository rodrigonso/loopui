#include "loopui/pch.h"
#include "harness/cli/cli.h"

namespace Harness::Cli
{
    namespace
    {
        struct Str
        {
            const char* Data = nullptr;
            u32 Len = 0;

            bool Empty() const { return Len == 0; }
            bool Eq(Str other) const { return Len == other.Len && (!Len || memcmp(Data, other.Data, Len) == 0); }
            bool Eq(const char* lit) const
            {
                const u32 n = (u32)strlen(lit);
                return Len == n && (!n || memcmp(Data, lit, n) == 0);
            }
            bool StartsWith(const char* lit) const
            {
                const u32 n = (u32)strlen(lit);
                return Len >= n && (!n || memcmp(Data, lit, n) == 0);
            }
            bool EndsWith(const char* lit) const
            {
                const u32 n = (u32)strlen(lit);
                return Len >= n && (!n || memcmp(Data + Len - n, lit, n) == 0);
            }
            bool Contains(const char* lit) const
            {
                const u32 n = (u32)strlen(lit);
                if (!n || n > Len) return false;
                for (u32 i = 0; i + n <= Len; ++i)
                    if (memcmp(Data + i, lit, n) == 0) return true;
                return false;
            }
        };

        Str Lit(const char* s) { return { s, (u32)strlen(s) }; }

        bool IsAlpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
        bool IsDigit(char c) { return c >= '0' && c <= '9'; }
        bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
        bool IsIdentStart(char c) { return IsAlpha(c) || c == '_'; }
        bool IsIdentChar(char c) { return IsAlpha(c) || IsDigit(c) || c == '_'; }
        char ToUpper(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c; }
        char ToLower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

        Str Trim(Str s)
        {
            while (s.Len && IsSpace(s.Data[0])) { ++s.Data; --s.Len; }
            while (s.Len && IsSpace(s.Data[s.Len - 1])) --s.Len;
            return s;
        }

        Str Indent(u32 level)
        {
            static constexpr char kSpaces[] = "                                ";
            const u32 n = level * 2 < sizeof(kSpaces) - 1 ? level * 2 : (u32)(sizeof(kSpaces) - 1);
            return { kSpaces, n };
        }

        struct Buf
        {
            SArena* Arena = nullptr;
            char* Data = nullptr;
            u32 Len = 0;
            u32 Cap = 0;

            void Reserve(u32 extra)
            {
                if (Len + extra <= Cap) return;
                u32 next = Cap ? Cap * 2 : 256;
                while (next < Len + extra) next *= 2;
                if (!Data || !SArena_Extend(Arena, Data, Cap, next))
                {
                    char* grown = (char*)SArena_AllocNoZero(Arena, next, 1);
                    if (Len) memcpy(grown, Data, Len);
                    Data = grown;
                }
                Cap = next;
            }
            void Push(char c) { Reserve(1); Data[Len++] = c; }
            void Append(const char* s, u32 n) { if (!n) return; Reserve(n); memcpy(Data + Len, s, n); Len += n; }
            void Append(const char* s) { Append(s, (u32)strlen(s)); }
            void Append(Str s) { Append(s.Data, s.Len); }
            Str View() const { return { Data, Len }; }
        };

        template <u32 N> bool InList(Str s, const char* const (&list)[N])
        {
            for (u32 i = 0; i < N; ++i)
                if (s.Eq(list[i])) return true;
            return false;
        }

        bool IsExcludedHeader(Str rel)
        {
            if (!rel.EndsWith(".h") || rel.EndsWith("_internal.h") || rel.EndsWith("_internals.h")) return true;
            constexpr const char* kBackends[] = {
                "/win32/", "/macos/", "/d3d11/", "/metal/", "/winhttp/", "/nsurlsession/", "/wic/", "/imageio/",
            };
            for (const char* seg : kBackends)
                if (rel.Contains(seg)) return true;
            constexpr const char* kExcluded[] = {
                "loopui/pch.h", "loopui/pch_platform.h", "loopui/win32.h", "loopui/macos.h",
                "loopui/layering_assertions.h", "loopui/core/compiler.h", "loopui/core/emoji.h",
                "loopui/platform/memory/memory.h", "loopui/platform/windowing/windowing.h",
                "loopui/platform/renderer/draw_list.h", "loopui/platform/renderer/glyph_atlas.h",
                "loopui/platform/renderer/image_cache.h", "loopui/platform/renderer/material.h",
                "loopui/platform/renderer/shader_abi.h", "loopui/platform/renderer/text_policy.h",
                "loopui/platform/renderer/text_shaper.h", "loopui/runtime/host_loop.h",
                "loopui/ui/debug_overlay.h", "loopui/ui/input/router.h", "loopui/ui/components/component.h",
                "loopui/ui/components/flyouts/flyout_core.h", "loopui/ui/components/flyouts/picker_field.h",
                "loopui/ui/components/scroll_core.h", "loopui/ui/components/reorder_core.h",
                "loopui/ui/components/type_ahead.h", "loopui/ui/components/collections/collection_data.h",
                "loopui/ui/components/collections/grid_core.h", "loopui/ui/components/collections/id_table.h",
                "loopui/ui/components/collections/list_core.h", "loopui/ui/components/collections/selection_core.h",
                "loopui/ui/components/collections/virtualization_core.h", "loopui/ui/components/text/text_core.h",
            };
            return InList(rel, kExcluded);
        }

        int CategoryOrder(Str rel)
        {
            if (rel.StartsWith("loopui/core/")) return 0;
            if (rel.StartsWith("loopui/runtime/") || rel.StartsWith("loopui/platform/")) return 1;
            if (rel.Eq("loopui/ui/components/chrome.h") || (rel.StartsWith("loopui/ui/") && !rel.StartsWith("loopui/ui/components/")))
                return 2;
            return 3;
        }

        const char* CategoryName(int cat)
        {
            switch (cat)
            {
            case 0: return "Core";
            case 1: return "Runtime & Services";
            case 2: return "UI Foundation";
            default: return "UI Components";
            }
        }

        Str TitleCaseStem(SArena* arena, Str rel)
        {
            u32 start = 0;
            for (u32 i = 0; i < rel.Len; ++i)
                if (rel.Data[i] == '/') start = i + 1;
            Str file = { rel.Data + start, rel.Len - start };
            if (file.EndsWith(".h")) file.Len -= 2;

            struct Override { const char* Stem; const char* Title; };
            constexpr Override kOverrides[] = {
                { "ui", "UI Core" }, { "schar", "SChar & String Utilities" }, { "sstring", "SString" },
                { "sarray", "SArray" }, { "spool", "SPool" }, { "ssparseset", "SSparseSet" },
                { "basictypes", "Basic Types" }, { "http", "HTTP" }, { "json", "JSON" },
                { "filesystem", "FileSystem" }, { "toolbar", "Toolbar & StatusBar" },
            };
            for (const auto& o : kOverrides)
                if (file.Eq(o.Stem)) return Lit(o.Title);

            Buf b = { arena };
            bool cap = true;
            for (u32 i = 0; i < file.Len; ++i)
            {
                if (file.Data[i] == '_') cap = true;
                else { b.Push(cap ? ToUpper(file.Data[i]) : file.Data[i]); cap = false; }
            }
            return b.View();
        }

        enum class TokKind : u8 { Ident, Number, String, Char, Symbol, Eof };
        struct Token { TokKind Kind = TokKind::Eof; Str Text = {}; };
        struct MacroDef { Str Name = {}; Str Params = {}; Str Body = {}; };
        struct LexedHeader { SArray<Token> Tokens; SArray<MacroDef> Macros; };

        LexedHeader Lex(SArena* arena, const char* raw, u32 rawLen)
        {
            LexedHeader out = { SArray_Make<Token>(arena, 256), SArray_Make<MacroDef>(arena, 16) };
            Buf code = { arena };
            code.Reserve(rawLen + 1);

            u32 i = 0;
            bool atLineStart = true;
            while (i < rawLen)
            {
                if (atLineStart)
                {
                    u32 ws = i;
                    while (ws < rawLen && (raw[ws] == ' ' || raw[ws] == '\t')) ++ws;
                    if (ws < rawLen && raw[ws] == '#')
                    {
                        Buf line = { arena };
                        u32 p = ws + 1;
                        while (p < rawLen)
                        {
                            if (raw[p] == '\\')
                            {
                                if (p + 2 < rawLen && raw[p + 1] == '\r' && raw[p + 2] == '\n') { line.Push(' '); p += 3; continue; }
                                if (p + 1 < rawLen && raw[p + 1] == '\n') { line.Push(' '); p += 2; continue; }
                            }
                            if (raw[p] == '\n') { ++p; break; }
                            if (raw[p] != '\r') line.Push(raw[p]);
                            ++p;
                        }
                        Str trimmed = Trim(line.View());
                        if (trimmed.StartsWith("define") && trimmed.Len > 6 && IsSpace(trimmed.Data[6]))
                        {
                            Str rest = Trim({ trimmed.Data + 7, trimmed.Len - 7 });
                            u32 nameEnd = 0;
                            while (nameEnd < rest.Len && IsIdentChar(rest.Data[nameEnd])) ++nameEnd;
                            if (nameEnd > 0)
                            {
                                MacroDef m;
                                m.Name = { rest.Data, nameEnd };
                                u32 pos = nameEnd;
                                if (pos < rest.Len && rest.Data[pos] == '(')
                                {
                                    u32 close = pos + 1;
                                    while (close < rest.Len && rest.Data[close] != ')') ++close;
                                    if (close < rest.Len)
                                    {
                                        m.Params = { rest.Data + pos, close - pos + 1 };
                                        pos = close + 1;
                                    }
                                }
                                m.Body = Trim({ rest.Data + pos, rest.Len - pos });
                                SArray_Push(&out.Macros, m);
                            }
                        }
                        code.Push('\n');
                        i = p;
                        atLineStart = true;
                        continue;
                    }
                }
                if (raw[i] == '/' && i + 1 < rawLen && raw[i + 1] == '/')
                {
                    while (i < rawLen && raw[i] != '\n') ++i;
                    continue;
                }
                if (raw[i] == '/' && i + 1 < rawLen && raw[i + 1] == '*')
                {
                    i += 2;
                    while (i + 1 < rawLen && !(raw[i] == '*' && raw[i + 1] == '/'))
                    {
                        if (raw[i] == '\n') code.Push('\n');
                        ++i;
                    }
                    if (i + 1 < rawLen) i += 2;
                    code.Push(' ');
                    continue;
                }
                if (raw[i] == '"' || (raw[i] == '\'' && !(i > 0 && IsIdentChar(raw[i - 1]))))
                {
                    char q = raw[i];
                    code.Push(raw[i++]);
                    while (i < rawLen)
                    {
                        char c = raw[i++];
                        code.Push(c);
                        if (c == '\\' && i < rawLen) code.Push(raw[i++]);
                        else if (c == q) break;
                    }
                    atLineStart = false;
                    continue;
                }
                char c = raw[i++];
                if (c != '\r') code.Push(c);
                if (c == '\n') atLineStart = true;
                else if (c != ' ' && c != '\t' && c != '\r') atLineStart = false;
            }

            const char* s = code.Data;
            const u32 m = code.Len;
            u32 pos = 0;
            while (pos < m)
            {
                char c = s[pos];
                if (IsSpace(c)) { ++pos; continue; }
                if ((c == 'u' || c == 'U' || c == 'L') && pos + 1 < m && (s[pos + 1] == '"' || s[pos + 1] == '\''))
                {
                    u32 start = pos;
                    char q = s[pos + 1];
                    pos += 2;
                    while (pos < m)
                    {
                        char ch = s[pos++];
                        if (ch == '\\' && pos < m) ++pos;
                        else if (ch == q) break;
                    }
                    SArray_Push(&out.Tokens, Token{ q == '"' ? TokKind::String : TokKind::Char, { s + start, pos - start } });
                    continue;
                }
                if (c == '"' || c == '\'')
                {
                    u32 start = pos++;
                    while (pos < m)
                    {
                        char ch = s[pos++];
                        if (ch == '\\' && pos < m) ++pos;
                        else if (ch == c) break;
                    }
                    SArray_Push(&out.Tokens, Token{ c == '"' ? TokKind::String : TokKind::Char, { s + start, pos - start } });
                    continue;
                }
                if (IsIdentStart(c))
                {
                    u32 start = pos;
                    while (pos < m && IsIdentChar(s[pos])) ++pos;
                    SArray_Push(&out.Tokens, Token{ TokKind::Ident, { s + start, pos - start } });
                    continue;
                }
                if (IsDigit(c))
                {
                    u32 start = pos;
                    while (pos < m && (IsIdentChar(s[pos]) || s[pos] == '.' || s[pos] == '\'')) ++pos;
                    SArray_Push(&out.Tokens, Token{ TokKind::Number, { s + start, pos - start } });
                    continue;
                }
                if (pos + 2 < m && s[pos] == '.' && s[pos + 1] == '.' && s[pos + 2] == '.')
                {
                    SArray_Push(&out.Tokens, Token{ TokKind::Symbol, { s + pos, 3 } });
                    pos += 3;
                    continue;
                }
                if (pos + 1 < m)
                {
                    Str two = { s + pos, 2 };
                    constexpr const char* kTwo[] = {
                        "::", "->", "==", "!=", "<=", ">=", "&&", "||", "<<", ">>", "+=", "-=", "*=", "/=", "|=", "&=",
                    };
                    if (InList(two, kTwo))
                    {
                        SArray_Push(&out.Tokens, Token{ TokKind::Symbol, two });
                        pos += 2;
                        continue;
                    }
                }
                SArray_Push(&out.Tokens, Token{ TokKind::Symbol, { s + pos, 1 } });
                ++pos;
            }
            SArray_Push(&out.Tokens, Token{ TokKind::Eof, {} });
            return out;
        }

        bool NeedsSpace(const Token& prev2, const Token& prev, const Token& cur)
        {
            if (prev.Text.Empty()) return false;
            const Str a = prev.Text;
            const Str b = cur.Text;
            if (a.Eq(",")) return true;
            if (a.Eq("::")) return false;
            if (b.Eq("::"))
            {
                if (a.Eq(">")) return false;
                if (prev.Kind != TokKind::Ident) return !(a.Eq("(") || a.Eq("["));
                constexpr const char* kKw[] = {
                    "const", "volatile", "static", "return", "typename", "class", "struct",
                    "enum", "using", "virtual", "explicit", "constexpr", "consteval", "mutable",
                };
                return InList(a, kKw);
            }
            if (a.Eq("operator") && cur.Kind == TokKind::Symbol) return false;
            if (prev2.Text.Eq("operator") && prev.Kind == TokKind::Symbol && b.Eq("(")) return false;
            if (b.Eq(",") || b.Eq(";") || b.Eq(")") || b.Eq("]") || b.Eq("...")) return false;
            if (a.Eq("(") || a.Eq("[") || a.Eq("!") || a.Eq("~")) return false;
            if (a.Eq("-") && cur.Kind == TokKind::Number)
            {
                if (prev2.Text.Empty() || prev2.Text.Eq("=") || prev2.Text.Eq("(") || prev2.Text.Eq(",")
                    || prev2.Text.Eq("{") || prev2.Text.Eq(":") || prev2.Text.Eq("return"))
                    return false;
            }
            if (b.Eq("(") && (prev.Kind == TokKind::Ident || a.Eq(">") || a.Eq(")")))
            {
                constexpr const char* kKw[] = { "return", "if", "for", "while", "switch" };
                return InList(a, kKw);
            }
            if (b.Eq("[")) return false;
            if (a.Eq("<") && !b.Eq("=")) return false;
            if (b.Eq("<") && prev.Kind == TokKind::Ident && !a.Eq("operator") && !a.Eq("template")) return false;
            if (b.Eq(">") && !a.Eq("-")) return false;
            if (a.Eq("*") || a.Eq("&"))
            {
                if (prev2.Text.Eq("(") && cur.Kind == TokKind::Ident) return false;
                if (b.Eq("*") || b.Eq("&") || b.Eq(")") || b.Eq(",") || b.Eq(";")) return false;
                return cur.Kind == TokKind::Ident || cur.Kind == TokKind::Number || b.Eq("const");
            }
            if ((b.Eq("*") || b.Eq("&")) && (prev.Kind == TokKind::Ident || a.Eq(">"))) return false;
            if (a.Eq("{") && b.Eq("}")) return false;
            return true;
        }

        Str JoinTokens(SArena* arena, const Token* tokens, u32 from, u32 to)
        {
            Buf out = { arena };
            Token prev2 = {};
            Token prev = {};
            for (u32 i = from; i < to; ++i)
            {
                const Token& cur = tokens[i];
                if (cur.Kind == TokKind::Ident && (cur.Text.Eq("inline") || cur.Text.Eq("S_NOINLINE") || cur.Text.Eq("S_FORCEINLINE")))
                    continue;
                if (cur.Kind == TokKind::Ident && cur.Text.Eq("LOOPUI_S") && i + 3 < to && tokens[i + 1].Text.Eq("(")
                    && tokens[i + 3].Text.Eq(")"))
                {
                    if (out.Len && NeedsSpace(prev2, prev, cur)) out.Push(' ');
                    out.Append("S(");
                    out.Append(tokens[i + 2].Text);
                    out.Push(')');
                    prev2 = tokens[i + 2];
                    prev = tokens[i + 3];
                    i += 3;
                    continue;
                }
                if (out.Len && NeedsSpace(prev2, prev, cur)) out.Push(' ');
                out.Append(cur.Text);
                prev2 = prev;
                prev = cur;
            }
            return out.View();
        }

        Str BuilderGroupTitle(SArena* arena, Str macro)
        {
            if (!macro.StartsWith("S_UI_") || !macro.EndsWith("_BUILDERS")) return {};
            Str inner = { macro.Data + 5, macro.Len - 14 };
            if (inner.StartsWith("NO_")) return {};
            Buf out = { arena };
            bool cap = true;
            for (u32 i = 0; i < inner.Len; ++i)
            {
                if (inner.Data[i] == '_') { out.Push(' '); cap = true; }
                else { out.Push(cap ? ToUpper(inner.Data[i]) : ToLower(inner.Data[i])); cap = false; }
            }
            return out.View();
        }

        struct Parser
        {
            SArena* Arena = nullptr;
            const Token* T = nullptr;
            u32 Count = 0;
            u32 Pos = 0;
            const SArray<Str>* IconIds = nullptr;

            const Token& Peek(u32 offset = 0) const
            {
                u32 idx = Pos + offset;
                return idx < Count ? T[idx] : T[Count - 1];
            }
            bool AtEnd() const { return Peek().Kind == TokKind::Eof; }

            void SkipBalanced(const char* open, const char* close)
            {
                if (!Peek().Text.Eq(open)) return;
                int depth = 0;
                while (!AtEnd())
                {
                    if (Peek().Text.Eq(open)) ++depth;
                    else if (Peek().Text.Eq(close) && --depth == 0) { ++Pos; return; }
                    ++Pos;
                }
            }

            void SkipAngle()
            {
                if (!Peek().Text.Eq("<")) return;
                int depth = 0;
                while (!AtEnd())
                {
                    if (Peek().Text.Eq("<")) ++depth;
                    else if (Peek().Text.Eq(">")) { if (--depth == 0) { ++Pos; return; } }
                    else if (Peek().Text.Eq(">>")) { depth -= 2; ++Pos; if (depth <= 0) return; continue; }
                    ++Pos;
                }
            }

            void SkipToSemi()
            {
                while (!AtEnd())
                {
                    if (Peek().Text.Eq("{")) SkipBalanced("{", "}");
                    else if (Peek().Text.Eq(";")) { ++Pos; return; }
                    else ++Pos;
                }
            }

            void SkipMember()
            {
                while (!AtEnd() && !Peek().Text.Eq("}"))
                {
                    if (Peek().Text.Eq(";")) { ++Pos; return; }
                    if (Peek().Text.Eq("{")) { SkipBalanced("{", "}"); if (Peek().Text.Eq(";")) ++Pos; return; }
                    ++Pos;
                }
            }

            bool ScanDecl(bool stopAtColon, u32* outStart, u32* outParen, u32* outEq, u32* outEnd)
            {
                const u32 start = Pos;
                u32 parenPos = UINT32_MAX;
                u32 eqPos = UINT32_MAX;
                u32 endSig = Pos;
                while (!AtEnd())
                {
                    if (Peek().Text.Eq(";")) { endSig = Pos++; break; }
                    if (Peek().Text.Eq("(") && parenPos == UINT32_MAX && eqPos == UINT32_MAX)
                    {
                        parenPos = Pos;
                        SkipBalanced("(", ")");
                        continue;
                    }
                    if (Peek().Text.Eq("=") && eqPos == UINT32_MAX) eqPos = Pos;
                    if (Peek().Text.Eq("{"))
                    {
                        if (parenPos != UINT32_MAX && eqPos == UINT32_MAX)
                        {
                            endSig = Pos;
                            SkipBalanced("{", "}");
                            if (Peek().Text.Eq(";")) ++Pos;
                            break;
                        }
                        SkipBalanced("{", "}");
                        continue;
                    }
                    if (stopAtColon && Peek().Text.Eq(":") && parenPos != UINT32_MAX && eqPos == UINT32_MAX)
                    {
                        endSig = Pos;
                        while (!AtEnd() && !Peek().Text.Eq("{") && !Peek().Text.Eq(";")) ++Pos;
                        if (Peek().Text.Eq("{")) SkipBalanced("{", "}");
                        if (Peek().Text.Eq(";")) ++Pos;
                        break;
                    }
                    ++Pos;
                }
                *outStart = start;
                *outParen = parenPos;
                *outEq = eqPos;
                *outEnd = endSig;
                return endSig > start;
            }

            Str ParseTemplatePrefix()
            {
                if (!Peek().Text.Eq("template")) return {};
                u32 start = Pos++;
                SkipAngle();
                return JoinTokens(Arena, T, start, Pos);
            }

            bool IsInternalNamespace(Str name)
            {
                if (name.Empty()) return true;
                u32 pos = 0;
                while (pos < name.Len)
                {
                    u32 end = pos;
                    while (end + 1 < name.Len && !(name.Data[end] == ':' && name.Data[end + 1] == ':')) ++end;
                    if (end + 1 == name.Len) end = name.Len;
                    Str part = { name.Data + pos, end - pos };
                    if (part.Eq("Internal") || part.EndsWith("Internal")) return true;
                    if (end >= name.Len) break;
                    pos = end + 2;
                }
                return false;
            }

            void ParseStructBody(Str structName, u32 indentLevel, SArray<Str>& lines, SArray<Str>& builders, Str& typeNameOut)
            {
                Str indent = Indent(indentLevel);
                bool isPublic = true;
                while (!AtEnd() && !Peek().Text.Eq("}"))
                {
                    if (Peek().Text.Eq(";")) { ++Pos; continue; }
                    if (Peek().Text.Eq("public") && Peek(1).Text.Eq(":")) { isPublic = true; Pos += 2; continue; }
                    if ((Peek().Text.Eq("private") || Peek().Text.Eq("protected")) && Peek(1).Text.Eq(":"))
                    {
                        isPublic = false;
                        Pos += 2;
                        continue;
                    }
                    if (Peek().Text.Eq("static_assert")) { ++Pos; SkipBalanced("(", ")"); if (Peek().Text.Eq(";")) ++Pos; continue; }
                    if (Peek().Kind == TokKind::Ident && Peek().Text.StartsWith("S_UI_"))
                    {
                        Str macro = Peek().Text;
                        ++Pos;
                        if (Peek().Text.Eq("(")) SkipBalanced("(", ")");
                        Str group = BuilderGroupTitle(Arena, macro);
                        if (!group.Empty()) SArray_Push(&builders, group);
                        continue;
                    }
                    if (Peek().Kind == TokKind::Ident && Peek().Text.StartsWith("S_FLEXIBLE_ARRAY_")) { ++Pos; continue; }
                    if (Peek().Text.Eq("[")) { SkipBalanced("[", "]"); continue; }
                    if (!isPublic) { SkipMember(); continue; }

                    Str tmpl = ParseTemplatePrefix();
                    if (Peek().Text.Eq("struct") || Peek().Text.Eq("class"))
                    {
                        u32 start = Pos++;
                        Str nestedName = Peek().Kind == TokKind::Ident ? Peek().Text : Str{};
                        if (nestedName.Eq("Data") || nestedName.StartsWith("_"))
                        {
                            while (!AtEnd() && !Peek().Text.Eq("{") && !Peek().Text.Eq(";")) ++Pos;
                            if (Peek().Text.Eq("{")) SkipBalanced("{", "}");
                            if (Peek().Text.Eq(";")) ++Pos;
                            continue;
                        }
                        Pos = start;
                        ParseTypeDecl(tmpl, indentLevel, lines);
                        continue;
                    }
                    if (Peek().Text.Eq("enum")) { ParseEnumDecl(indentLevel, lines); continue; }
                    if (Peek().Text.Eq("using") || Peek().Text.Eq("typedef"))
                    {
                        const bool isDataAlias = Peek().Text.Eq("using") && Peek(1).Text.Eq("Data");
                        u32 start = Pos;
                        while (!AtEnd() && !Peek().Text.Eq(";")) ++Pos;
                        Str decl = JoinTokens(Arena, T, start, Pos);
                        if (Peek().Text.Eq(";")) ++Pos;
                        if (!isDataAlias)
                        {
                            Buf line = { Arena };
                            line.Append(indent); line.Append(decl); line.Push(';');
                            SArray_Push(&lines, line.View());
                        }
                        continue;
                    }

                    u32 start, parenPos, eqPos, endSig;
                    if (!ScanDecl(true, &start, &parenPos, &eqPos, &endSig)) continue;

                    Str memberName = {};
                    bool isDtor = false;
                    if (parenPos != UINT32_MAX && parenPos > start)
                    {
                        memberName = T[parenPos - 1].Text;
                        if (parenPos >= start + 2 && T[parenPos - 2].Text.Eq("~")) isDtor = true;
                    }
                    else
                    {
                        u32 scanEnd = eqPos != UINT32_MAX ? eqPos : endSig;
                        for (u32 k = start; k < scanEnd; ++k)
                            if (T[k].Text.Eq(":")) { scanEnd = k; break; }
                        for (u32 k = scanEnd; k > start; --k)
                            if (T[k - 1].Kind == TokKind::Ident) { memberName = T[k - 1].Text; break; }
                    }

                    const bool isCtor = parenPos != UINT32_MAX && !structName.Empty() && memberName.Eq(structName);
                    const bool skipCtor = isCtor && ((parenPos + 1 < endSig && T[parenPos + 1].Text.Eq(")")) || eqPos != UINT32_MAX);
                    if (isDtor || skipCtor || memberName.Eq("CaptureData") || memberName.StartsWith("_"))
                        continue;

                    if (memberName.Eq("TypeName") && eqPos != UINT32_MAX)
                    {
                        for (u32 k = eqPos + 1; k < endSig; ++k)
                            if (T[k].Kind == TokKind::String) { typeNameOut = T[k].Text; break; }
                        continue;
                    }

                    Str sig = JoinTokens(Arena, T, start, endSig);
                    if (sig.Empty()) continue;
                    Buf line = { Arena };
                    line.Append(indent);
                    if (!tmpl.Empty()) { line.Append(tmpl); line.Push(' '); }
                    line.Append(sig);
                    line.Push(';');
                    SArray_Push(&lines, line.View());
                }
                if (Peek().Text.Eq("}")) ++Pos;
            }

            void ParseEnumDecl(u32 indentLevel, SArray<Str>& out)
            {
                Str indent = Indent(indentLevel);
                u32 start = Pos++;
                bool isClass = false;
                if (Peek().Text.Eq("class") || Peek().Text.Eq("struct")) { isClass = true; ++Pos; }
                Str name = Peek().Kind == TokKind::Ident ? Peek().Text : Str{};
                if (!name.Empty()) ++Pos;
                Str base = {};
                if (Peek().Text.Eq(":"))
                {
                    u32 baseStart = Pos++;
                    while (!AtEnd() && !Peek().Text.Eq("{") && !Peek().Text.Eq(";")) ++Pos;
                    base = JoinTokens(Arena, T, baseStart, Pos);
                }
                if (Peek().Text.Eq(";"))
                {
                    Buf line = { Arena };
                    line.Append(indent); line.Append(JoinTokens(Arena, T, start, Pos)); line.Push(';');
                    ++Pos;
                    SArray_Push(&out, line.View());
                    return;
                }
                if (!Peek().Text.Eq("{")) { SkipToSemi(); return; }
                ++Pos;
                SArray<Str> items = SArray_Make<Str>(Arena, 16);
                while (!AtEnd() && !Peek().Text.Eq("}"))
                {
                    u32 itemStart = Pos;
                    while (!AtEnd() && !Peek().Text.Eq(",") && !Peek().Text.Eq("}")) ++Pos;
                    Str item = JoinTokens(Arena, T, itemStart, Pos);
                    if (!item.Empty()) SArray_Push(&items, item);
                    if (Peek().Text.Eq(",")) ++Pos;
                }
                if (Peek().Text.Eq("}")) ++Pos;
                if (Peek().Text.Eq(";")) ++Pos;

                Buf header = { Arena };
                header.Append(indent);
                header.Append(isClass ? "enum class" : "enum");
                if (!name.Empty()) { header.Push(' '); header.Append(name); }
                if (!base.Empty()) { header.Push(' '); header.Append(base); }
                if (name.Eq("Id") && items.Count <= 3)
                {
                    if (IconIds && IconIds->Count)
                    {
                        items = SArray_Make<Str>(Arena, IconIds->Count + 2);
                        SArray_Push(&items, Lit("None = 0"));
                        for (u32 i = 0; i < IconIds->Count; ++i) SArray_Push(&items, IconIds->Data[i]);
                        SArray_Push(&items, Lit("Count"));
                    }
                    else
                    {
                        header.Append(" { None = 0, /* see tools/icon_catalog.txt */, Count };");
                        SArray_Push(&out, header.View());
                        return;
                    }
                }

                Buf single = { Arena };
                single.Append(header.View());
                single.Append(" { ");
                for (u32 i = 0; i < items.Count; ++i)
                {
                    if (i) single.Append(", ");
                    single.Append(items.Data[i]);
                }
                single.Append(" };");
                if (single.Len <= 110)
                {
                    SArray_Push(&out, single.View());
                    return;
                }

                header.Append(" {");
                SArray_Push(&out, header.View());
                Str innerIndent = Indent(indentLevel + 1);
                Buf row = { Arena };
                row.Append(innerIndent);
                for (u32 i = 0; i < items.Count; ++i)
                {
                    const u32 addLen = items.Data[i].Len + (i + 1 < items.Count ? 2u : 0u);
                    if (row.Len + addLen > 106 && row.Len > innerIndent.Len)
                    {
                        while (row.Len && row.Data[row.Len - 1] == ' ') --row.Len;
                        SArray_Push(&out, row.View());
                        row = { Arena };
                        row.Append(innerIndent);
                    }
                    row.Append(items.Data[i]);
                    if (i + 1 < items.Count) row.Append(", ");
                }
                if (row.Len > innerIndent.Len)
                {
                    while (row.Len && row.Data[row.Len - 1] == ' ') --row.Len;
                    SArray_Push(&out, row.View());
                }
                Buf close = { Arena };
                close.Append(indent); close.Append("};");
                SArray_Push(&out, close.View());
            }

            void ParseTypeDecl(Str tmpl, u32 indentLevel, SArray<Str>& out)
            {
                Str indent = Indent(indentLevel);
                Str kind = Peek().Text;
                ++Pos;
                if (Peek().Kind != TokKind::Ident) { SkipToSemi(); return; }
                Str name = Peek().Text;
                ++Pos;
                u32 headerStart = Pos;
                while (!AtEnd() && !Peek().Text.Eq("{") && !Peek().Text.Eq(";")) ++Pos;
                Str inheritance = JoinTokens(Arena, T, headerStart, Pos);

                Buf prefix = { Arena };
                prefix.Append(indent);
                if (!tmpl.Empty()) { prefix.Append(tmpl); prefix.Push(' '); }
                prefix.Append(kind); prefix.Push(' '); prefix.Append(name);
                if (!inheritance.Empty()) { prefix.Push(' '); prefix.Append(inheritance); }

                if (Peek().Text.Eq(";"))
                {
                    ++Pos;
                    constexpr const char* kKeepFwd[] = { "State", "Context", "Host", "Queue", "Target", "Element" };
                    if (InList(name, kKeepFwd))
                    {
                        prefix.Push(';');
                        SArray_Push(&out, prefix.View());
                    }
                    return;
                }
                if (!Peek().Text.Eq("{")) { SkipToSemi(); return; }
                ++Pos;
                SArray<Str> body = SArray_Make<Str>(Arena, 16);
                SArray<Str> builders = SArray_Make<Str>(Arena, 8);
                Str typeName = {};
                ParseStructBody(name, indentLevel + 1, body, builders, typeName);
                if (Peek().Text.Eq(";")) ++Pos;
                if (!body.Count && !builders.Count)
                {
                    if (typeName.Empty()) prefix.Append(" {};");
                    else { prefix.Append(" { /* type: "); prefix.Append(typeName); prefix.Append(" */ };"); }
                    SArray_Push(&out, prefix.View());
                    return;
                }
                if (typeName.Empty()) prefix.Append(" {");
                else { prefix.Append(" { // type: "); prefix.Append(typeName); }
                SArray_Push(&out, prefix.View());
                if (builders.Count)
                {
                    Buf b = { Arena };
                    b.Append(Indent(indentLevel + 1));
                    b.Append("// Builders: ");
                    for (u32 i = 0; i < builders.Count; ++i)
                    {
                        if (i) b.Append(", ");
                        b.Append(builders.Data[i]);
                    }
                    SArray_Push(&out, b.View());
                }
                for (u32 i = 0; i < body.Count; ++i) SArray_Push(&out, body.Data[i]);
                Buf close = { Arena };
                close.Append(indent); close.Append("};");
                SArray_Push(&out, close.View());
            }

            void ParseScope(u32 indentLevel, SArray<Str>& out)
            {
                Str indent = Indent(indentLevel);
                while (!AtEnd() && !Peek().Text.Eq("}"))
                {
                    if (Peek().Text.Eq(";")) { ++Pos; continue; }
                    if (Peek().Text.Eq("static_assert")) { ++Pos; SkipBalanced("(", ")"); if (Peek().Text.Eq(";")) ++Pos; continue; }
                    if (Peek().Text.Eq("[")) { SkipBalanced("[", "]"); continue; }
                    if (Peek().Text.Eq("extern") && Peek(1).Kind == TokKind::String)
                    {
                        Pos += 2;
                        if (Peek().Text.Eq("{")) { ++Pos; ParseScope(indentLevel, out); if (Peek().Text.Eq("}")) ++Pos; }
                        continue;
                    }
                    if (Peek().Text.Eq("namespace"))
                    {
                        ++Pos;
                        Buf ns = { Arena };
                        while (!AtEnd() && !Peek().Text.Eq("{") && !Peek().Text.Eq(";") && !Peek().Text.Eq("="))
                        {
                            ns.Append(Peek().Text);
                            ++Pos;
                        }
                        if (Peek().Text.Eq("=")) { SkipToSemi(); continue; }
                        if (!Peek().Text.Eq("{")) { if (Peek().Text.Eq(";")) ++Pos; continue; }
                        if (IsInternalNamespace(ns.View())) { SkipBalanced("{", "}"); continue; }
                        ++Pos;
                        SArray<Str> inner = SArray_Make<Str>(Arena, 32);
                        ParseScope(indentLevel + 1, inner);
                        if (Peek().Text.Eq("}")) ++Pos;
                        if (inner.Count)
                        {
                            Buf open = { Arena };
                            open.Append(indent); open.Append("namespace "); open.Append(ns.View()); open.Append(" {");
                            SArray_Push(&out, open.View());
                            for (u32 i = 0; i < inner.Count; ++i) SArray_Push(&out, inner.Data[i]);
                            Buf close = { Arena };
                            close.Append(indent); close.Push('}');
                            SArray_Push(&out, close.View());
                        }
                        continue;
                    }

                    Str tmpl = ParseTemplatePrefix();
                    if (Peek().Text.Eq("enum")) { ParseEnumDecl(indentLevel, out); continue; }
                    if (Peek().Text.Eq("struct") || Peek().Text.Eq("class")) { ParseTypeDecl(tmpl, indentLevel, out); continue; }
                    if (Peek().Text.Eq("using") || Peek().Text.Eq("typedef"))
                    {
                        u32 start = Pos;
                        while (!AtEnd() && !Peek().Text.Eq(";")) ++Pos;
                        Str decl = JoinTokens(Arena, T, start, Pos);
                        if (Peek().Text.Eq(";")) ++Pos;
                        if (!decl.StartsWith("using namespace"))
                        {
                            Buf line = { Arena };
                            line.Append(indent);
                            if (!tmpl.Empty()) { line.Append(tmpl); line.Push(' '); }
                            line.Append(decl); line.Push(';');
                            SArray_Push(&out, line.View());
                        }
                        continue;
                    }

                    u32 start, parenPos, eqPos, endSig;
                    if (!ScanDecl(false, &start, &parenPos, &eqPos, &endSig)) continue;
                    if (parenPos != UINT32_MAX && parenPos > start && T[parenPos - 1].Text.StartsWith("_")) continue;
                    Str sig = JoinTokens(Arena, T, start, endSig);
                    if (eqPos != UINT32_MAX && sig.Len > 140)
                    {
                        Buf cut = { Arena };
                        cut.Append(JoinTokens(Arena, T, start, eqPos));
                        cut.Append(" = { ... }");
                        sig = cut.View();
                    }
                    if (sig.Empty()) continue;
                    Buf line = { Arena };
                    line.Append(indent);
                    if (!tmpl.Empty()) { line.Append(tmpl); line.Push(' '); }
                    line.Append(sig); line.Push(';');
                    SArray_Push(&out, line.View());
                }
            }
        };

        void AppendBuilderGroups(SArena* arena, const SArray<MacroDef>& uiMacros, Buf& doc)
        {
            doc.Append("## UI Option Builder Groups (`loopui/ui/ui.h`)\n\n");
            doc.Append("`#include \"loopui/ui/ui.h\"`\n\n");
            doc.Append("Components inherit builder groups from `UI::ElementOptions` and note them as `// Builders: ...` below.\n\n");
            doc.Append("```cpp\n");
            for (u32 mIdx = 0; mIdx < uiMacros.Count; ++mIdx)
            {
                const MacroDef& m = uiMacros.Data[mIdx];
                Str title = BuilderGroupTitle(arena, m.Name);
                if (title.Empty()) continue;
                doc.Append("// "); doc.Append(title); doc.Append(" ("); doc.Append(m.Name); doc.Append(")\n");
                LexedHeader bodyLex = Lex(arena, m.Body.Data, m.Body.Len);
                Parser p = { arena, bodyLex.Tokens.Data, bodyLex.Tokens.Count, 0 };
                while (!p.AtEnd())
                {
                    if (p.Peek().Kind == TokKind::Ident && p.Peek().Text.StartsWith("S_UI_"))
                    {
                        Str sub = BuilderGroupTitle(arena, p.Peek().Text);
                        ++p.Pos;
                        if (p.Peek().Text.Eq("(")) p.SkipBalanced("(", ")");
                        if (!sub.Empty()) { doc.Append("  // includes "); doc.Append(sub); doc.Push('\n'); }
                        continue;
                    }
                    u32 start, parenPos, eqPos, endSig;
                    if (p.ScanDecl(false, &start, &parenPos, &eqPos, &endSig))
                    {
                        Str sig = JoinTokens(arena, bodyLex.Tokens.Data, start, endSig);
                        if (!sig.Empty()) { doc.Append("  "); doc.Append(sig); doc.Append(";\n"); }
                    }
                }
                doc.Push('\n');
            }
            doc.Append("```\n\n");
        }

        bool IsPublicApiMacro(Str name)
        {
            constexpr const char* kMacros[] = { "S", "S_FAIL", "S_FAIL_IF", "SString_Literal", "SArena_PushStruct", "SArena_PushAndZeroStruct" };
            return InList(name, kMacros);
        }

        SArray<Str> LoadIconIds(const SChar* sdkDir, SArena* arena)
        {
            SArray<Str> ids = SArray_Make<Str>(arena, 128);
            SChar incPath[c_maxPath];
            if (!FileSystem::JoinPath(sdkDir, S("loopui/platform/icons/generated/icon_ids.inc"), incPath, c_maxPath)) return ids;
            byte* data = nullptr;
            u64 size = 0;
            if (!FileSystem::ReadEntireFile(incPath, arena, &data, &size, 1 << 20)) return ids;
            const char* text = (const char*)data;
            const u32 len = (u32)size;
            constexpr const char kPrefix[] = "LOOPUI_ICON(";
            constexpr u32 kPrefixLen = (u32)(sizeof(kPrefix) - 1);
            for (u32 pos = 0; pos + kPrefixLen < len; )
            {
                u32 lineEnd = pos;
                while (lineEnd < len && text[lineEnd] != '\n') ++lineEnd;
                u32 p = pos;
                while (p < lineEnd && (text[p] == ' ' || text[p] == '\t')) ++p;
                if (p + kPrefixLen < lineEnd && !memcmp(text + p, kPrefix, kPrefixLen))
                {
                    u32 nameStart = p + kPrefixLen;
                    u32 nameEnd = nameStart;
                    while (nameEnd < lineEnd && text[nameEnd] != ')') ++nameEnd;
                    if (nameEnd < lineEnd)
                    {
                        Str name = Trim({ text + nameStart, nameEnd - nameStart });
                        if (!name.Empty()) SArray_Push(&ids, name);
                    }
                }
                pos = lineEnd < len ? lineEnd + 1 : len;
            }
            return ids;
        }

        int CompareStr(Str a, Str b)
        {
            const u32 n = a.Len < b.Len ? a.Len : b.Len;
            int cmp = n ? memcmp(a.Data, b.Data, n) : 0;
            if (cmp != 0) return cmp;
            return a.Len < b.Len ? -1 : (a.Len > b.Len ? 1 : 0);
        }
    }

    bool GenerateApiDocs(const SChar* sdkDir, SArena* arena, const char** outContent, u32* outLength)
    {
        SChar loopuiDir[c_maxPath];
        if (!FileSystem::JoinPath(sdkDir, S("loopui"), loopuiDir, c_maxPath) || !FileSystem::Exists(loopuiDir)) return false;

        const SChar** files = nullptr;
        u32 fileCount = 0;
        if (!Platform::ListFiles(loopuiDir, S(".h"), true, arena, &files, &fileCount)) return false;

        struct HeaderEntry
        {
            int Category = 0;
            Str Rel = {};
            const SChar* Abs = nullptr;
            Str Title = {};
        };

        SArray<HeaderEntry> headers = SArray_Make<HeaderEntry>(arena, fileCount ? fileCount : 16);
        for (u32 i = 0; i < fileCount; ++i)
        {
            const SChar* relWide = nullptr;
            if (!Under(files[i], sdkDir, &relWide) || !relWide[0]) continue;
            const u32 relUnits = SStr_Length(relWide);
            char* relChars = (char*)SArena_AllocNoZero(arena, (size_t)relUnits + 1, 1);
            for (u32 j = 0; j < relUnits; ++j)
            {
                const SChar ch = relWide[j];
                relChars[j] = ch == u'\\' ? '/' : (ch < 128 ? (char)ch : '?');
            }
            relChars[relUnits] = 0;
            Str rel = { relChars, relUnits };
            if (IsExcludedHeader(rel)) continue;
            SArray_Push(&headers, HeaderEntry{ CategoryOrder(rel), rel, files[i], TitleCaseStem(arena, rel) });
        }

        SArray_Sort(headers.Data, headers.Count, [](const HeaderEntry& a, const HeaderEntry& b) {
            return a.Category != b.Category ? a.Category < b.Category : CompareStr(a.Rel, b.Rel) < 0;
        });

        Buf doc = { arena };
        doc.Reserve(160 * 1024);
        doc.Append("# LoopUI API Reference\n\n");
        doc.Append("Generated on demand from the active SDK's `loopui/` public headers.\n");
        doc.Append("Query a single section with `loopui docs api <query> --raw` (for example\n");
        doc.Append("`loopui docs api TextInput --raw`, `loopui docs api StatusBar --raw`, or\n");
        doc.Append("`loopui docs api RegisterCatalog --raw`).\n\n");
        doc.Append("## Index\n\n");

        for (int cat = 0; cat < 4; ++cat)
        {
            doc.Append("- **"); doc.Append(CategoryName(cat)); doc.Append("**: ");
            bool first = true;
            for (u32 i = 0; i < headers.Count; ++i)
            {
                const HeaderEntry& h = headers.Data[i];
                if (h.Category != cat) continue;
                if (!first) doc.Append(", ");
                first = false;
                doc.Append(h.Title); doc.Append(" (`"); doc.Append(h.Rel); doc.Append("`)");
            }
            doc.Push('\n');
        }
        doc.Push('\n');

        SArena scratch = SArena_MakeSmall("apidocs");
        for (u32 i = 0; i < headers.Count; ++i)
        {
            if (!headers.Data[i].Rel.Eq("loopui/ui/ui.h")) continue;
            byte* data = nullptr;
            u64 size = 0;
            if (FileSystem::ReadEntireFile(headers.Data[i].Abs, &scratch, &data, &size, 1 << 20))
            {
                LexedHeader lexed = Lex(&scratch, (const char*)data, (u32)size);
                AppendBuilderGroups(&scratch, lexed.Macros, doc);
            }
            SArena_Reset(&scratch);
            break;
        }

        for (u32 i = 0; i < headers.Count; ++i)
        {
            const HeaderEntry& h = headers.Data[i];
            SArena_Reset(&scratch);
            byte* data = nullptr;
            u64 size = 0;
            if (!FileSystem::ReadEntireFile(h.Abs, &scratch, &data, &size, 1 << 20)) continue;

            LexedHeader lexed = Lex(&scratch, (const char*)data, (u32)size);
            SArray<Str> iconIds = h.Rel.Eq("loopui/platform/icons/icons.h") ? LoadIconIds(sdkDir, &scratch) : SArray<Str>{};
            Parser parser = { &scratch, lexed.Tokens.Data, lexed.Tokens.Count, 0, iconIds.Count ? &iconIds : nullptr };
            SArray<Str> lines = SArray_Make<Str>(&scratch, 64);
            for (u32 m = 0; m < lexed.Macros.Count; ++m)
            {
                if (IsPublicApiMacro(lexed.Macros.Data[m].Name))
                {
                    Buf b = { &scratch };
                    b.Append("#define "); b.Append(lexed.Macros.Data[m].Name); b.Append(lexed.Macros.Data[m].Params);
                    SArray_Push(&lines, b.View());
                }
            }
            parser.ParseScope(0, lines);
            if (!lines.Count) continue;

            doc.Append("## "); doc.Append(h.Title); doc.Append(" (`"); doc.Append(h.Rel); doc.Append("`)\n\n");
            doc.Append("`#include \""); doc.Append(h.Rel); doc.Append("\"`\n\n```cpp\n");
            for (u32 k = 0; k < lines.Count; ++k) { doc.Append(lines.Data[k]); doc.Push('\n'); }
            doc.Append("```\n\n");
        }

        SArena_Release(&scratch);
        doc.Push(0);
        *outContent = doc.Data;
        *outLength = doc.Len - 1;
        return true;
    }
}
