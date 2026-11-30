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
            bool Eq(const char* lit) const
            {
                u32 i = 0;
                for (; lit[i]; ++i)
                    if (i >= Len || Data[i] != lit[i]) return false;
                return i == Len;
            }
            bool StartsWith(const char* lit) const
            {
                for (u32 i = 0; lit[i]; ++i)
                    if (i >= Len || Data[i] != lit[i]) return false;
                return true;
            }
            bool EndsWith(const char* lit) const
            {
                u32 n = 0;
                while (lit[n]) ++n;
                if (n > Len) return false;
                return memcmp(Data + Len - n, lit, n) == 0;
            }
            bool Contains(const char* lit) const
            {
                u32 n = 0;
                while (lit[n]) ++n;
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
                char* grown = (char*)SArena_Alloc(Arena, next, 1);
                if (Len) memcpy(grown, Data, Len);
                Data = grown;
                Cap = next;
            }
            void Push(char c) { Reserve(1); Data[Len++] = c; }
            void Append(const char* s, u32 n) { if (!n) return; Reserve(n); memcpy(Data + Len, s, n); Len += n; }
            void Append(const char* s) { Append(s, (u32)strlen(s)); }
            void Append(Str s) { Append(s.Data, s.Len); }
            Str View() const { return { Data, Len }; }
        };

        template <typename T>
        struct List
        {
            SArena* Arena = nullptr;
            T* Items = nullptr;
            u32 Count = 0;
            u32 Cap = 0;

            void Push(const T& item)
            {
                if (Count == Cap)
                {
                    u32 next = Cap ? Cap * 2 : 16;
                    T* grown = (T*)SArena_Alloc(Arena, (size_t)next * sizeof(T), alignof(T));
                    if (Count) memcpy(grown, Items, (size_t)Count * sizeof(T));
                    Items = grown;
                    Cap = next;
                }
                Items[Count++] = item;
            }
            void InsertFront(const T& item)
            {
                Push(item);
                if (Count > 1)
                {
                    memmove(Items + 1, Items, (size_t)(Count - 1) * sizeof(T));
                    Items[0] = item;
                }
            }
        };

        bool InList(Str s, const char* const* list, u32 count)
        {
            for (u32 i = 0; i < count; ++i)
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
            return InList(rel, kExcluded, (u32)(sizeof(kExcluded) / sizeof(kExcluded[0])));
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
        struct LexedHeader { List<Token> Tokens; List<MacroDef> Macros; };

        LexedHeader Lex(SArena* arena, const char* raw, u32 rawLen)
        {
            LexedHeader out = { { arena }, { arena } };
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
                        if (trimmed.StartsWith("define "))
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
                                out.Macros.Push(m);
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
                if (raw[i] == '"' || raw[i] == '\'')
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
                    out.Tokens.Push({ q == '"' ? TokKind::String : TokKind::Char, { s + start, pos - start } });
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
                    out.Tokens.Push({ c == '"' ? TokKind::String : TokKind::Char, { s + start, pos - start } });
                    continue;
                }
                if (IsIdentStart(c))
                {
                    u32 start = pos;
                    while (pos < m && IsIdentChar(s[pos])) ++pos;
                    out.Tokens.Push({ TokKind::Ident, { s + start, pos - start } });
                    continue;
                }
                if (IsDigit(c))
                {
                    u32 start = pos;
                    while (pos < m && (IsIdentChar(s[pos]) || s[pos] == '.' || s[pos] == '\'')) ++pos;
                    out.Tokens.Push({ TokKind::Number, { s + start, pos - start } });
                    continue;
                }
                if (pos + 2 < m && s[pos] == '.' && s[pos + 1] == '.' && s[pos + 2] == '.')
                {
                    out.Tokens.Push({ TokKind::Symbol, { s + pos, 3 } });
                    pos += 3;
                    continue;
                }
                if (pos + 1 < m)
                {
                    Str two = { s + pos, 2 };
                    constexpr const char* kTwo[] = {
                        "::", "->", "==", "!=", "<=", ">=", "&&", "||", "<<", ">>", "+=", "-=", "*=", "/=", "|=", "&=",
                    };
                    if (InList(two, kTwo, (u32)(sizeof(kTwo) / sizeof(kTwo[0]))))
                    {
                        out.Tokens.Push({ TokKind::Symbol, two });
                        pos += 2;
                        continue;
                    }
                }
                out.Tokens.Push({ TokKind::Symbol, { s + pos, 1 } });
                ++pos;
            }
            out.Tokens.Push({ TokKind::Eof, {} });
            return out;
        }

        bool NeedsSpace(const Token& prev, const Token& cur)
        {
            if (prev.Text.Empty()) return false;
            const Str a = prev.Text;
            const Str b = cur.Text;
            if (a.Eq("::") || b.Eq("::")) return false;
            if (b.Eq(",") || b.Eq(";") || b.Eq(")") || b.Eq("]") || b.Eq("...")) return false;
            if (a.Eq("(") || a.Eq("[") || a.Eq("!") || a.Eq("~")) return false;
            if (b.Eq("(") && (prev.Kind == TokKind::Ident || a.Eq(">") || a.Eq(")")))
            {
                constexpr const char* kKw[] = { "operator", "return", "if", "for", "while", "switch" };
                return InList(a, kKw, (u32)(sizeof(kKw) / sizeof(kKw[0])));
            }
            if (b.Eq("[")) return false;
            if (a.Eq("<") && !b.Eq("=")) return false;
            if (b.Eq("<") && prev.Kind == TokKind::Ident && !a.Eq("operator") && !a.Eq("template")) return false;
            if (b.Eq(">") && !a.Eq("-")) return false;
            if (a.Eq("*") || a.Eq("&"))
            {
                if (b.Eq("*") || b.Eq("&") || b.Eq(")") || b.Eq(",") || b.Eq(";")) return false;
                return cur.Kind == TokKind::Ident || b.Eq("const");
            }
            if ((b.Eq("*") || b.Eq("&")) && (prev.Kind == TokKind::Ident || a.Eq(">"))) return false;
            if (a.Eq("{") && b.Eq("}")) return false;
            return true;
        }

        Str JoinTokens(SArena* arena, const Token* tokens, u32 from, u32 to)
        {
            Buf out = { arena };
            Token prev = {};
            for (u32 i = from; i < to; ++i)
            {
                const Token& cur = tokens[i];
                if (cur.Kind == TokKind::Ident && (cur.Text.Eq("inline") || cur.Text.Eq("S_NOINLINE"))) continue;
                if (cur.Kind == TokKind::Ident && cur.Text.Eq("LOOPUI_S") && i + 3 < to && tokens[i + 1].Text.Eq("(")
                    && tokens[i + 3].Text.Eq(")"))
                {
                    if (out.Len && NeedsSpace(prev, cur)) out.Push(' ');
                    out.Append("S(");
                    out.Append(tokens[i + 2].Text);
                    out.Push(')');
                    prev = tokens[i + 3];
                    i += 3;
                    continue;
                }
                if (out.Len && NeedsSpace(prev, cur)) out.Push(' ');
                out.Append(cur.Text);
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

            Str MakeIndent(u32 level)
            {
                Buf b = { Arena };
                for (u32 i = 0; i < level * 2; ++i) b.Push(' ');
                return b.View();
            }

            void ParseStructBody(Str structName, u32 indentLevel, List<Str>& lines, Str& typeNameOut)
            {
                Str indent = MakeIndent(indentLevel);
                List<Str> builders = { Arena };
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
                        if (!group.Empty()) builders.Push(group);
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
                        u32 start = Pos;
                        while (!AtEnd() && !Peek().Text.Eq(";")) ++Pos;
                        Str decl = JoinTokens(Arena, T, start, Pos);
                        if (Peek().Text.Eq(";")) ++Pos;
                        Buf line = { Arena };
                        line.Append(indent); line.Append(decl); line.Push(';');
                        lines.Push(line.View());
                        continue;
                    }

                    u32 start = Pos;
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
                        if (Peek().Text.Eq(":") && parenPos != UINT32_MAX && eqPos == UINT32_MAX)
                        {
                            endSig = Pos;
                            while (!AtEnd() && !Peek().Text.Eq("{") && !Peek().Text.Eq(";")) ++Pos;
                            if (Peek().Text.Eq("{")) SkipBalanced("{", "}");
                            if (Peek().Text.Eq(";")) ++Pos;
                            break;
                        }
                        ++Pos;
                    }
                    if (endSig <= start) continue;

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

                    if (isDtor || memberName.Eq("CaptureData") || memberName.StartsWith("_")
                        || (memberName.Len == structName.Len && !memcmp(memberName.Data, structName.Data, structName.Len)))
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
                    lines.Push(line.View());
                }
                if (Peek().Text.Eq("}")) ++Pos;
                if (builders.Count)
                {
                    Buf b = { Arena };
                    b.Append(indent);
                    b.Append("// Builders: ");
                    for (u32 i = 0; i < builders.Count; ++i)
                    {
                        if (i) b.Append(", ");
                        b.Append(builders.Items[i]);
                    }
                    lines.InsertFront(b.View());
                }
            }

            void ParseEnumDecl(u32 indentLevel, List<Str>& out)
            {
                Str indent = MakeIndent(indentLevel);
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
                    out.Push(line.View());
                    return;
                }
                if (!Peek().Text.Eq("{")) { SkipToSemi(); return; }
                ++Pos;
                List<Str> items = { Arena };
                while (!AtEnd() && !Peek().Text.Eq("}"))
                {
                    u32 itemStart = Pos;
                    while (!AtEnd() && !Peek().Text.Eq(",") && !Peek().Text.Eq("}")) ++Pos;
                    Str item = JoinTokens(Arena, T, itemStart, Pos);
                    if (!item.Empty()) items.Push(item);
                    if (Peek().Text.Eq(",")) ++Pos;
                }
                if (Peek().Text.Eq("}")) ++Pos;
                if (Peek().Text.Eq(";")) ++Pos;

                Buf header = { Arena };
                header.Append(indent);
                header.Append(isClass ? "enum class " : "enum ");
                header.Append(name);
                if (!base.Empty()) { header.Push(' '); header.Append(base); }
                if (name.Eq("Id") && items.Count <= 3)
                {
                    header.Append(" { None = 0, /* see tools/icon_catalog.txt */, Count };");
                    out.Push(header.View());
                    return;
                }

                Buf single = { Arena };
                single.Append(header.View());
                single.Append(" { ");
                for (u32 i = 0; i < items.Count; ++i)
                {
                    if (i) single.Append(", ");
                    single.Append(items.Items[i]);
                }
                single.Append(" };");
                if (single.Len <= 110)
                {
                    out.Push(single.View());
                    return;
                }

                header.Append(" {");
                out.Push(header.View());
                Str innerIndent = MakeIndent(indentLevel + 1);
                Buf row = { Arena };
                row.Append(innerIndent);
                for (u32 i = 0; i < items.Count; ++i)
                {
                    const u32 addLen = items.Items[i].Len + (i + 1 < items.Count ? 2u : 0u);
                    if (row.Len + addLen > 106 && row.Len > innerIndent.Len)
                    {
                        while (row.Len && row.Data[row.Len - 1] == ' ') --row.Len;
                        out.Push(row.View());
                        row = { Arena };
                        row.Append(innerIndent);
                    }
                    row.Append(items.Items[i]);
                    if (i + 1 < items.Count) row.Append(", ");
                }
                if (row.Len > innerIndent.Len)
                {
                    while (row.Len && row.Data[row.Len - 1] == ' ') --row.Len;
                    out.Push(row.View());
                }
                Buf close = { Arena };
                close.Append(indent); close.Append("};");
                out.Push(close.View());
            }

            void ParseTypeDecl(Str tmpl, u32 indentLevel, List<Str>& out)
            {
                Str indent = MakeIndent(indentLevel);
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
                    if (InList(name, kKeepFwd, (u32)(sizeof(kKeepFwd) / sizeof(kKeepFwd[0]))))
                    {
                        prefix.Push(';');
                        out.Push(prefix.View());
                    }
                    return;
                }
                if (!Peek().Text.Eq("{")) { SkipToSemi(); return; }
                ++Pos;
                List<Str> body = { Arena };
                Str typeName = {};
                ParseStructBody(name, indentLevel + 1, body, typeName);
                if (Peek().Text.Eq(";")) ++Pos;
                if (!body.Count)
                {
                    if (typeName.Empty()) prefix.Append(" {};");
                    else { prefix.Append(" { /* type: "); prefix.Append(typeName); prefix.Append(" */ };"); }
                    out.Push(prefix.View());
                    return;
                }
                if (typeName.Empty()) prefix.Append(" {");
                else { prefix.Append(" { // type: "); prefix.Append(typeName); }
                out.Push(prefix.View());
                for (u32 i = 0; i < body.Count; ++i) out.Push(body.Items[i]);
                Buf close = { Arena };
                close.Append(indent); close.Append("};");
                out.Push(close.View());
            }

            void ParseScope(u32 indentLevel, List<Str>& out)
            {
                Str indent = MakeIndent(indentLevel);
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
                        List<Str> inner = { Arena };
                        ParseScope(indentLevel + 1, inner);
                        if (Peek().Text.Eq("}")) ++Pos;
                        if (inner.Count)
                        {
                            Buf open = { Arena };
                            open.Append(indent); open.Append("namespace "); open.Append(ns.View()); open.Append(" {");
                            out.Push(open.View());
                            for (u32 i = 0; i < inner.Count; ++i) out.Push(inner.Items[i]);
                            Buf close = { Arena };
                            close.Append(indent); close.Push('}');
                            out.Push(close.View());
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
                            out.Push(line.View());
                        }
                        continue;
                    }

                    u32 start = Pos;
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
                        ++Pos;
                    }
                    if (endSig <= start) continue;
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
                    out.Push(line.View());
                }
            }
        };

        void AppendBuilderGroups(SArena* arena, const List<MacroDef>& uiMacros, Buf& doc)
        {
            doc.Append("## UI Option Builder Groups (`loopui/ui/ui.h`)\n\n");
            doc.Append("`#include \"loopui/ui/ui.h\"`\n\n");
            doc.Append("Components inherit builder groups from `UI::ElementOptions` and note them as `// Builders: ...` below.\n\n");
            doc.Append("```cpp\n");
            for (u32 mIdx = 0; mIdx < uiMacros.Count; ++mIdx)
            {
                const MacroDef& m = uiMacros.Items[mIdx];
                Str title = BuilderGroupTitle(arena, m.Name);
                if (title.Empty()) continue;
                doc.Append("// "); doc.Append(title); doc.Append(" ("); doc.Append(m.Name); doc.Append(")\n");
                LexedHeader bodyLex = Lex(arena, m.Body.Data, m.Body.Len);
                Parser p = { arena, bodyLex.Tokens.Items, bodyLex.Tokens.Count, 0 };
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
                    u32 start = p.Pos;
                    u32 parenPos = UINT32_MAX;
                    u32 endSig = p.Pos;
                    while (!p.AtEnd())
                    {
                        if (p.Peek().Text.Eq("(") && parenPos == UINT32_MAX) { parenPos = p.Pos; p.SkipBalanced("(", ")"); continue; }
                        if (p.Peek().Text.Eq("{")) { endSig = p.Pos; p.SkipBalanced("{", "}"); break; }
                        if (p.Peek().Text.Eq(";")) { endSig = p.Pos++; break; }
                        ++p.Pos;
                    }
                    if (endSig > start)
                    {
                        Str sig = JoinTokens(arena, bodyLex.Tokens.Items, start, endSig);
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
            return InList(name, kMacros, (u32)(sizeof(kMacros) / sizeof(kMacros[0])));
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

        u32 baseLen = SStr_Length(sdkDir);
        while (baseLen > 0 && (sdkDir[baseLen - 1] == u'/' || sdkDir[baseLen - 1] == u'\\')) --baseLen;

        struct HeaderEntry
        {
            int Category = 0;
            Str Rel = {};
            const SChar* Abs = nullptr;
            Str Title = {};
        };

        List<HeaderEntry> headers = { arena };
        for (u32 i = 0; i < fileCount; ++i)
        {
            const SChar* absPath = files[i];
            const u32 absLen = SStr_Length(absPath);
            if (absLen <= baseLen + 1) continue;
            u32 offset = baseLen;
            if (absPath[offset] == u'/' || absPath[offset] == u'\\') ++offset;
            const u32 relUnits = absLen - offset;
            char* relChars = (char*)SArena_Alloc(arena, (size_t)relUnits + 1, 1);
            for (u32 j = 0; j < relUnits; ++j)
            {
                const SChar ch = absPath[offset + j];
                relChars[j] = ch == u'\\' ? '/' : (ch < 128 ? (char)ch : '?');
            }
            relChars[relUnits] = 0;
            Str rel = { relChars, relUnits };
            if (IsExcludedHeader(rel)) continue;
            headers.Push({ CategoryOrder(rel), rel, absPath, TitleCaseStem(arena, rel) });
        }

        for (u32 i = 1; i < headers.Count; ++i)
        {
            for (u32 j = i; j > 0; --j)
            {
                const HeaderEntry& a = headers.Items[j - 1];
                const HeaderEntry& b = headers.Items[j];
                const bool swap = a.Category != b.Category ? a.Category > b.Category : CompareStr(a.Rel, b.Rel) > 0;
                if (!swap) break;
                HeaderEntry tmp = headers.Items[j];
                headers.Items[j] = headers.Items[j - 1];
                headers.Items[j - 1] = tmp;
            }
        }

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
                const HeaderEntry& h = headers.Items[i];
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
            if (!headers.Items[i].Rel.Eq("loopui/ui/ui.h")) continue;
            byte* data = nullptr;
            u64 size = 0;
            if (FileSystem::ReadEntireFile(headers.Items[i].Abs, &scratch, &data, &size, 1 << 20))
            {
                LexedHeader lexed = Lex(&scratch, (const char*)data, (u32)size);
                AppendBuilderGroups(&scratch, lexed.Macros, doc);
            }
            SArena_Reset(&scratch);
            break;
        }

        for (u32 i = 0; i < headers.Count; ++i)
        {
            const HeaderEntry& h = headers.Items[i];
            SArena_Reset(&scratch);
            byte* data = nullptr;
            u64 size = 0;
            if (!FileSystem::ReadEntireFile(h.Abs, &scratch, &data, &size, 1 << 20)) continue;

            LexedHeader lexed = Lex(&scratch, (const char*)data, (u32)size);
            Parser parser = { &scratch, lexed.Tokens.Items, lexed.Tokens.Count, 0 };
            List<Str> lines = { &scratch };
            for (u32 m = 0; m < lexed.Macros.Count; ++m)
            {
                if (IsPublicApiMacro(lexed.Macros.Items[m].Name))
                {
                    Buf b = { &scratch };
                    b.Append("#define "); b.Append(lexed.Macros.Items[m].Name); b.Append(lexed.Macros.Items[m].Params);
                    lines.Push(b.View());
                }
            }
            parser.ParseScope(0, lines);
            if (!lines.Count) continue;

            doc.Append("## "); doc.Append(h.Title); doc.Append(" (`"); doc.Append(h.Rel); doc.Append("`)\n\n");
            doc.Append("`#include \""); doc.Append(h.Rel); doc.Append("\"`\n\n```cpp\n");
            for (u32 k = 0; k < lines.Count; ++k) { doc.Append(lines.Items[k]); doc.Push('\n'); }
            doc.Append("```\n\n");
        }

        SArena_Release(&scratch);
        doc.Push(0);
        *outContent = doc.Data;
        *outLength = doc.Len - 1;
        return true;
    }
}
