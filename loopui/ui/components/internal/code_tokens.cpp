#include "loopui/pch.h"
#include "loopui/ui/components/internal/code_tokens.h"

namespace UI::CodeTokens
{
    namespace
    {
        void WordsAreNotGroupedByLetter() {}

        struct WordList
        {
            const SChar* Text = nullptr;
            u16 Groups[27] = {};

            consteval WordList(const SChar* words) : Text(words)
            {
                u32 letter = 0;
                u32 at = 0;
                while (words[at])
                {
                    const u32 next = (words[at] | 0x20) - u'a';
                    if (next < letter - (letter > 0) || next >= 26) WordsAreNotGroupedByLetter();
                    while (letter <= next) Groups[letter++] = (u16)at;
                    while (words[at] && words[at] != u' ') ++at;
                    if (words[at]) ++at;
                }
                while (letter < 27) Groups[letter++] = (u16)at;
            }
        };

        enum Rule : u32
        {
            SlashComments = 1 << 0,
            HashComments = 1 << 1,
            DashComments = 1 << 2,
            SemicolonComments = 1 << 3,
            AngleComments = 1 << 4,
            TripleQuotes = 1 << 5,
            LongStrings = 1 << 6,
            BacktickStrings = 1 << 7,
            BacktickEscapes = 1 << 8,
            Characters = 1 << 9,
            RawSingleQuotes = 1 << 10,
            Regexes = 1 << 11,
            Directives = 1 << 12,
            Decorators = 1 << 13,
            IgnoreCase = 1 << 14,
            BareWords = 1 << 15,
            ColonKeys = 1 << 16,
            YamlLines = 1 << 17,
            IniLines = 1 << 18,
            StyleSheet = 1 << 19,
            Markup = 1 << 20,
            Diff = 1 << 21,
        };
    }

    struct Language
    {
        const SChar* Names = nullptr;
        u32 Rules = 0;
        WordList Keywords;
    };

    namespace
    {
        constexpr Language c_languages[] = {
            { S("c h cc hh cpp hpp cxx c++ ino glsl hlsl"), SlashComments | Characters | Directives,
                S("alignas alignof asm auto bool break case catch char class concept const const_cast consteval constexpr constinit "
                  "continue co_await co_return co_yield decltype default delete do double dynamic_cast else enum explicit export extern "
                  "false final float for friend goto if import inline int long mutable namespace new noexcept NULL nullptr operator "
                  "override private protected public register reinterpret_cast requires return short signed sizeof static static_assert "
                  "static_cast struct switch template this thread_local throw true try typedef typeid typename union unsigned using "
                  "virtual void volatile wchar_t while") },
            { S("cs csharp c#"), SlashComments | Characters | Directives | TripleQuotes,
                S("abstract as async await base bool break byte case catch char checked class const continue decimal default delegate do "
                  "double else enum event explicit extern false finally fixed float for foreach get goto if implicit in init int "
                  "interface internal is lock long namespace new null object operator out override params private protected public "
                  "readonly record ref required return sbyte sealed set short sizeof stackalloc static string struct switch this throw "
                  "true try typeof uint ulong unchecked unsafe ushort using var virtual void volatile when where while with yield") },
            { S("java"), SlashComments | Characters | Decorators | TripleQuotes,
                S("abstract assert boolean break byte case catch char class const continue default do double else enum extends false "
                  "final finally float for goto if implements import instanceof int interface long native new null package permits "
                  "private protected public record return sealed short static strictfp super switch synchronized this throw throws "
                  "transient true try var void volatile while yield") },
            { S("kt kts kotlin"), SlashComments | Characters | Decorators | TripleQuotes,
                S("abstract actual annotation as break by catch class companion const constructor continue crossinline data do else enum "
                  "expect external false final finally for fun get if import in infix init inline inner interface internal is it lateinit "
                  "noinline null object open operator out override package private protected public reified return sealed set super "
                  "suspend tailrec this throw true try typealias val var vararg when where while") },
            { S("js jsx mjs cjs ts tsx mts cts javascript typescript javascriptreact typescriptreact"),
                SlashComments | BacktickStrings | Regexes | Decorators,
                S("abstract any as async await boolean break case catch class const continue debugger declare default delete do else enum "
                  "export extends false finally for from function get if implements import in infer instanceof interface is keyof let "
                  "namespace never new null number of package private protected public readonly return satisfies set static string super "
                  "switch symbol this throw true try type typeof undefined unique unknown var void while with yield") },
            { S("go golang"), SlashComments | Characters | BacktickStrings,
                S("any bool break byte case chan complex128 complex64 const continue default defer else error fallthrough false float32 "
                  "float64 for func go goto if import int int16 int32 int64 int8 interface iota map nil package range return rune select "
                  "string struct switch true type uint uint16 uint32 uint64 uint8 uintptr var") },
            { S("rs rust"), SlashComments | Characters,
                S("as async await bool box break char const continue crate do dyn else enum extern f32 f64 false fn for i128 i16 i32 i64 "
                  "i8 if impl in isize let loop match mod move mut pub ref return self Self static str struct super trait true type u128 "
                  "u16 u32 u64 u8 union unsafe use usize where while yield") },
            { S("swift"), SlashComments | Decorators | Directives | TripleQuotes,
                S("actor any as associatedtype async await break case catch class continue convenience default defer deinit didSet do "
                  "dynamic else enum extension fallthrough false fileprivate final for func get guard if import in indirect infix init "
                  "inout internal is lazy let mutating nil nonmutating open operator optional override package postfix prefix private "
                  "protocol public repeat required rethrows return self Self set some static struct subscript super switch throw throws "
                  "true try typealias unowned var weak where while willSet") },
            { S("py python python3 py3 pyi"), HashComments | Decorators | TripleQuotes,
                S("and as assert async await break case class cls continue def del elif else except False finally for from global if import "
                  "in is lambda match None nonlocal not or pass raise return self True try while with yield") },
            { S("rb ruby"), HashComments | LongStrings,
                S("alias and attr_accessor attr_reader attr_writer begin break case class def defined do else elsif end ensure extend "
                  "false for if in include loop module next nil not or private protected public raise redo require require_relative "
                  "rescue retry return self super then true undef unless until when while yield") },
            { S("php"), SlashComments | HashComments | LongStrings,
                S("abstract and array as bool break callable case catch class clone const continue declare default do echo else elseif "
                  "empty enum extends false final finally float fn for foreach function global goto if implements include include_once "
                  "instanceof insteadof int interface isset iterable list match mixed namespace never new null object or parent print "
                  "private protected public readonly require require_once return self static string switch this throw trait true try "
                  "unset use var void while xor yield") },
            { S("sh bash zsh shell console terminal shellscript shell-session"), HashComments | LongStrings | RawSingleQuotes | BareWords,
                S("break case cd continue do done echo elif else esac eval exec exit export false fi for function if in local readonly "
                  "return select set shift source sudo then trap true unset until while") },
            { S("ps ps1 pwsh powershell"),
                HashComments | AngleComments | LongStrings | RawSingleQuotes | BacktickEscapes | BareWords | IgnoreCase,
                S("begin break catch class continue data do dynamicparam else elseif end enum exit filter finally for foreach from "
                  "function hidden if in param process return static switch throw trap try until using while") },
            { S("sql mysql postgres postgresql pgsql plsql tsql sqlite"),
                SlashComments | DashComments | LongStrings | RawSingleQuotes | IgnoreCase,
                S("add all alter and any as asc auto_increment begin between bigint blob boolean by cascade case check column commit "
                  "constraint create cross current_date current_timestamp database date decimal declare default delete desc distinct "
                  "drop else end except execute exists explain false foreign from full function grant group having if in index inner "
                  "insert int integer intersect interval into is join key left like limit materialized merge natural not null numeric "
                  "offset on or order outer over partition primary procedure real recursive references rename replace returning returns "
                  "revoke right rollback row rows select serial set smallint table temporary text then timestamp to transaction trigger "
                  "true truncate union unique update using uuid values varchar view when where window with") },
            { S("json jsonc json5"), SlashComments | ColonKeys, S("false null true") },
            { S("yaml yml"), HashComments | RawSingleQuotes | BareWords | YamlLines, S("false no null off on true yes") },
            { S("toml ini cfg conf env dotenv properties"),
                HashComments | SemicolonComments | TripleQuotes | RawSingleQuotes | BareWords | IniLines, S("false inf nan true") },
            { S("css scss sass less"), SlashComments | Decorators | ColonKeys | StyleSheet, S("from important to") },
            { S("html htm xhtml xml svg xaml vue svelte"), Markup, S("") },
            { S("diff patch"), Diff, S("") },
        };

        bool IsBlank(SChar c) { return c == u' ' || c == u'\t'; }
        bool IsDigit(SChar c) { return c >= u'0' && c <= u'9'; }
        bool IsLetter(SChar c) { return c >= 0x80 || c == u'_' || (SChar_ToLowerAscii(c) >= u'a' && SChar_ToLowerAscii(c) <= u'z'); }
        bool IsWordChar(SChar c) { return IsLetter(c) || IsDigit(c); }

        bool IsAny(SChar c, const SChar* of)
        {
            while (*of && *of != c) ++of;
            return *of != 0;
        }

        bool HasWord(const SChar* words, u32 length, const SChar* word, u32 wordLength, bool ignoreCase)
        {
            for (u32 at = 0; at < length; ++at)
            {
                const u32 start = at;
                bool same = true;
                for (; at < length && words[at] != u' '; ++at)
                {
                    const u32 i = at - start;
                    same = same && i < wordLength && words[at] == (ignoreCase ? SChar_ToLowerAscii(word[i]) : word[i]);
                }
                if (same && at - start == wordLength) return true;
            }
            return false;
        }

        struct Scanner
        {
            Reader& In;
            const SChar* Text = In.Text;
            const u32 At = In.Position;
            const u32 End = In.End;

            bool Has(u32 rules) const { return (In.Language->Rules & rules) != 0; }
            SChar CharAt(u32 i) const { return i < End ? Text[i] : (SChar)0; }
            bool AfterBlank() const { return !At || IsBlank(Text[At - 1]) || Text[At - 1] == u'\n'; }

            bool Starts(u32 at, const SChar* text) const
            {
                for (u32 i = 0; text[i]; ++i)
                    if (CharAt(at + i) != text[i]) return false;
                return true;
            }

            u32 LineEnd(u32 from) const
            {
                while (from < End && Text[from] != u'\n') ++from;
                return from;
            }

            u32 After(u32 from, const SChar* text) const
            {
                while (from < End && !Starts(from, text)) ++from;
                return min(from + SStr_Length(text), End);
            }

            u32 NameEnd(u32 from, bool dashes = false) const
            {
                while (from < End && (IsWordChar(Text[from]) || (dashes && Text[from] == u'-'))) ++from;
                return from;
            }

            bool IsKeyword(u32 start, u32 end) const
            {
                const WordList& words = In.Language->Keywords;
                const u32 letter = SChar_ToLowerAscii(Text[start]) - u'a';
                if (letter >= 26) return false;
                const u32 first = words.Groups[letter];
                return HasWord(words.Text + first, words.Groups[letter + 1] - first, Text + start, end - start, Has(IgnoreCase));
            }

            u32 Comment() const
            {
                switch (Text[At])
                {
                case u'/':
                    if (Has(SlashComments) && CharAt(At + 1) == u'*') return After(At + 2, S("*/"));
                    return Has(SlashComments) && CharAt(At + 1) == u'/' && (!Has(StyleSheet) || AfterBlank()) ? LineEnd(At) : 0;
                case u'#': return Has(HashComments) && (!Has(BareWords) || AfterBlank()) ? LineEnd(At) : 0;
                case u';': return Has(SemicolonComments) && AfterBlank() ? LineEnd(At) : 0;
                case u'-': return Has(DashComments) && CharAt(At + 1) == u'-' ? LineEnd(At) : 0;
                case u'<': return Has(AngleComments) && CharAt(At + 1) == u'#' ? After(At + 2, S("#>")) : 0;
                default: return 0;
                }
            }

            u32 Character() const
            {
                if (CharAt(At + 1) != u'\\')
                {
                    const u32 close = At + (CharAt(At + 1) >= 0xD800 && CharAt(At + 1) < 0xDC00 ? 3 : 2);
                    return CharAt(close) == u'\'' && Text[At + 1] != u'\'' ? close + 1 : 0;
                }
                for (u32 i = At + 3; i < At + 12; ++i)
                    if (CharAt(i) == u'\'') return i + 1;
                return 0;
            }

            u32 String() const
            {
                const SChar quote = Text[At];
                if (quote != u'"' && quote != u'\'' && (quote != u'`' || !Has(BacktickStrings))) return 0;
                if (quote == u'\'' && Has(Characters)) return Character();
                if (quote == u'\'' && Has(BareWords) && At && IsWordChar(Text[At - 1])) return 0;

                const u32 size = Has(TripleQuotes) && CharAt(At + 1) == quote && CharAt(At + 2) == quote ? 3 : 1;
                const bool raw = quote == u'\'' ? Has(RawSingleQuotes) : quote == u'`' && Has(Characters);
                const SChar escape = raw ? (SChar)0 : Has(BacktickEscapes) ? u'`' : u'\\';
                const bool open = size == 3 || quote == u'`';
                u32& unclosed = In.Unclosed[quote == u'"' ? 0 : quote == u'\'' ? 1 : 2];
                u32 i = At + size;
                for (; At >= unclosed && i < End; ++i)
                {
                    const SChar c = Text[i];
                    if (c == escape) ++i;
                    else if (c == quote && (size == 1 || (CharAt(i + 1) == quote && CharAt(i + 2) == quote))) return i + size;
                    else if (c == u'\n' && !open && !Has(LongStrings | Markup)) break;
                }
                if (open) return End;
                unclosed = max(unclosed, i);
                return quote == u'"' ? LineEnd(At) : 0;
            }

            u32 Regex() const
            {
                if (Text[At] != u'/' || !Has(Regexes) || At < In.Unclosed[3]) return 0;
                if (In.Before && !IsAny(In.Before, S("(,=:[!&|?{;"))) return 0;
                bool inClass = false;
                u32 i = At + 1;
                for (; i < End && Text[i] != u'\n'; ++i)
                {
                    if (Text[i] == u'\\') ++i;
                    else if (Text[i] == u'[') inClass = true;
                    else if (Text[i] == u']') inClass = false;
                    else if (Text[i] == u'/' && !inClass) return NameEnd(i + 1);
                }
                In.Unclosed[3] = i;
                return 0;
            }

            u32 Number() const
            {
                if (Text[At] == u'#' && Has(StyleSheet))
                {
                    const u32 end = NameEnd(At + 1);
                    const u32 length = end - At - 1;
                    for (u32 i = At + 1; i < end; ++i)
                        if (!IsDigit(Text[i]) && (Text[i] | 0x20) > u'f') return 0;
                    return length == 3 || length == 4 || length == 6 || length == 8 ? end : 0;
                }
                if (!IsDigit(Text[At])) return 0;
                const bool hex = (CharAt(At + 1) | 0x20) == u'x';
                u32 i = At + 1;
                for (; i < End; ++i)
                {
                    const SChar c = Text[i];
                    const SChar next = CharAt(i + 1);
                    const bool sign = (c == u'+' || c == u'-') && (Text[i - 1] | 0x20) == u'e' && !hex;
                    const bool joined = (c == u'.' || sign) ? IsDigit(next) : c == u'\'' && Has(Characters) && IsWordChar(next);
                    if (!IsWordChar(c) && !joined) break;
                }
                return CharAt(i) == u'%' && Has(StyleSheet) ? i + 1 : i;
            }

            u32 BareWordEnd() const
            {
                u32 i = At;
                while (i < End && !IsAny(Text[i], S(" \t\n\"'$=,;|&()<>{}[]"))) ++i;
                return i;
            }

            bool IsNumber(u32 end) const
            {
                u32 i = At + (Text[At] == u'-' || Text[At] == u'+');
                if (!IsDigit(CharAt(i))) return false;
                if (Text[i] == u'0' && (CharAt(i + 1) | 0x20) == u'x') return NameEnd(i) == end;
                while (i < end && (IsDigit(Text[i]) || Text[i] == u'.' || Text[i] == u'_')) ++i;
                return i == end;
            }

            bool IsKeyBefore(u32 end, bool spaced) const
            {
                while (!spaced && IsBlank(CharAt(end))) ++end;
                return CharAt(end) == u':' && (!spaced || IsBlank(CharAt(end + 1)) || CharAt(end + 1) == u'\n');
            }

            bool DiffLine(Token* token) const
            {
                token->Start = At;
                token->End = LineEnd(At);
                switch (Text[At])
                {
                case u'+': token->Kind = Kind::Added; return true;
                case u'-': token->Kind = Kind::Removed; return true;
                case u'@': token->Kind = Kind::Keyword; return true;
                default: token->Kind = Kind::Comment; return Starts(At, S("diff ")) || Starts(At, S("index "));
                }
            }

            bool Key(Token* token) const
            {
                const bool yaml = Has(YamlLines);
                u32 start = At;
                while (IsBlank(CharAt(start)) || (yaml && CharAt(start) == u'-' && IsBlank(CharAt(start + 1)))) ++start;
                const u32 lineEnd = LineEnd(start);
                const SChar first = CharAt(start);
                const bool section = !yaml && first == u'[';
                u32 end = start;
                if (section || first == u'"' || first == u'\'')
                {
                    const SChar close = section ? u']' : first;
                    for (++end; end < lineEnd && Text[end] != close;) ++end;
                    while (end < lineEnd && Text[end] == close) ++end;
                }
                else
                {
                    const auto ends = [&](SChar c) { return yaml ? c == u':' && IsKeyBefore(end, true) : c == u'='; };
                    while (end < lineEnd && !ends(Text[end]) && !IsAny(Text[end], S("\"'#{"))) ++end;
                }
                u32 next = end;
                while (next < lineEnd && IsBlank(Text[next])) ++next;
                if (end == start || !(section ? next == lineEnd || IsAny(Text[next], S("#;")) : CharAt(next) == (yaml ? u':' : u'=')))
                    return false;
                while (IsBlank(Text[end - 1])) --end;
                *token = { Kind::Keyword, start, end };
                return true;
            }

            bool Directive(Token* token) const
            {
                u32 start = At;
                while (IsBlank(CharAt(start))) ++start;
                if (CharAt(start) != u'#') return false;
                u32 name = start + 1;
                while (IsBlank(CharAt(name))) ++name;
                *token = { Kind::Keyword, start, NameEnd(name) };
                return token->End > name;
            }

            bool Tag(Token* token) const
            {
                if (In.InTag)
                {
                    if (Text[At] == u'>') In.InTag = false;
                    *token = { Kind::String, At, String() };
                    return token->End;
                }
                if (Text[At] != u'<') return false;
                if (Starts(At, S("<!--")))
                {
                    *token = { Kind::Comment, At, After(At + 4, S("-->")) };
                    return true;
                }
                u32 name = At + 1;
                if (CharAt(name) == u'/' || CharAt(name) == u'!' || CharAt(name) == u'?') ++name;
                if (!IsLetter(CharAt(name))) return false;
                u32 end = name;
                while (IsWordChar(CharAt(end)) || CharAt(end) == u'-' || CharAt(end) == u':' || CharAt(end) == u'.') ++end;
                In.InTag = true;
                *token = { Kind::Keyword, name, end };
                return true;
            }

            bool Any(Token* token) const
            {
                const auto found = [&](Kind kind, u32 end)
                {
                    *token = { kind, At, end };
                    return end != 0;
                };
                const auto plain = [&](u32 end)
                {
                    token->End = end;
                    return false;
                };
                if (found(Kind::Comment, Comment())) return true;
                if (found(Kind::String, String()))
                {
                    if (Has(ColonKeys) && IsKeyBefore(token->End, false)) token->Kind = Kind::Keyword;
                    return true;
                }
                if (found(Kind::String, Regex())) return true;

                const SChar c = Text[At];
                const SChar next = CharAt(At + 1);
                if (c == u'$') return plain(NameEnd(At + 1, Has(StyleSheet)));
                if (c == u'@' && Has(Decorators) && IsLetter(next) && (!At || !IsWordChar(Text[At - 1])))
                    return found(Kind::Keyword, NameEnd(At + 1, Has(StyleSheet)));
                if (Has(BareWords))
                {
                    const u32 end = max(BareWordEnd(), At + 1);
                    if (IsNumber(end)) return found(Kind::Number, end);
                    return IsKeyword(At, end) ? found(Kind::Keyword, end) : plain(end);
                }

                const SChar before = At > 1 ? Text[At - 1] : (SChar)0;
                const bool member = (before == u'.' && Text[At - 2] != u'.') || (before == u'>' && Text[At - 2] == u'-');
                if (const u32 end = Number())
                {
                    const bool index = member && IsWordChar(Text[At - 2]);
                    return index ? plain(end) : found(Kind::Number, end);
                }
                const bool dashed = c == u'-' && Has(StyleSheet) && (next == u'-' || IsLetter(next));
                if (!IsLetter(c) && !dashed) return plain(At + 1);
                const u32 end = NameEnd(At, Has(StyleSheet));
                const bool key = Has(ColonKeys) && IsKeyBefore(end, true);
                return key || (!member && IsKeyword(At, end)) ? found(Kind::Keyword, end) : plain(end);
            }
        };
    }

    const Language* Find(const SChar* name, u32 length)
    {
        u32 end = 0;
        while (end < length && !IsAny(name[end], S("{,:"))) ++end;
        for (const Language& language : c_languages)
            if (HasWord(language.Names, SStr_Length(language.Names), name, end, true)) return &language;
        return nullptr;
    }

    bool Reader::Next(Token* token)
    {
        while (Position < End)
        {
            if (Text[Position] == u'\n')
            {
                AtLineStart = true;
                ++Position;
                continue;
            }
            if (AtLineStart)
            {
                AtLineStart = false;
                for (u32 i = 0; i < Column && Position < End && (IsBlank(Text[Position]) || Text[Position] == u'>'); ++i) ++Position;
                if (Position == End || Text[Position] == u'\n') continue;
                const Scanner scan{ *this };
                if (scan.Has(Diff))
                {
                    const bool found = scan.DiffLine(token);
                    Position = token->End;
                    if (found) return true;
                    continue;
                }
                if ((scan.Has(YamlLines | IniLines) && scan.Key(token)) || (scan.Has(Directives) && scan.Directive(token)))
                {
                    Position = token->End;
                    return true;
                }
            }
            if (IsBlank(Text[Position]))
            {
                ++Position;
                continue;
            }
            const Scanner scan{ *this };
            const bool markup = scan.Has(Markup);
            const bool found = markup ? scan.Tag(token) : scan.Any(token);
            Position = markup && !found ? Position + 1 : token->End;
            if (!found) Before = Text[Position - 1];
            else if (token->Kind != Kind::Comment) Before = token->Kind == Kind::Keyword ? (SChar)0 : Text[Position - 1];
            if (found) return true;
        }
        return false;
    }
}
