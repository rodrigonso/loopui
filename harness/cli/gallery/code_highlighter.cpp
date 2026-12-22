#include "harness/cli/gallery/code_highlighter.h"

namespace CodeHighlighter
{
    namespace
    {
        using UI::Theme::ColorToken;

        constexpr ColorToken c_keyword = ColorToken::Info;
        constexpr ColorToken c_string = ColorToken::Success;
        constexpr ColorToken c_number = ColorToken::Warning;
        constexpr ColorToken c_comment = ColorToken::TextSecondary;

        enum Rule : u32
        {
            SlashComments = 1 << 0,
            HashComments = 1 << 1,
            TripleQuotes = 1 << 2,
            LongStrings = 1 << 3,
            BacktickStrings = 1 << 4,
            Characters = 1 << 5,
            RawSingleQuotes = 1 << 6,
            Regexes = 1 << 7,
            Directives = 1 << 8,
            Decorators = 1 << 9,
            BareWords = 1 << 10,
            StringKeys = 1 << 11,
            YamlKeys = 1 << 12,
            Markup = 1 << 13,
        };

        struct Language
        {
            const SChar* Names = nullptr;
            u32 Rules = 0;
            const SChar* Keywords = nullptr;
        };

        constexpr Language c_languages[] = {
            { S("c h cc hh cpp hpp cxx c++"), SlashComments | Characters | Directives,
                S("alignas alignof asm auto bool break case catch char class concept const const_cast consteval constexpr constinit "
                  "continue co_await co_return co_yield decltype default delete do double dynamic_cast else enum explicit export extern "
                  "false final float for friend goto if import inline int long mutable namespace new noexcept NULL nullptr operator "
                  "override private protected public register reinterpret_cast requires return short signed sizeof static static_assert "
                  "static_cast struct switch template this thread_local throw true try typedef typeid typename union unsigned using "
                  "virtual void volatile wchar_t while") },
            { S("go golang"), SlashComments | Characters | BacktickStrings,
                S("any bool break byte case chan complex128 complex64 const continue default defer else error fallthrough false float32 "
                  "float64 for func go goto if import int int16 int32 int64 int8 interface iota map nil package range return rune select "
                  "string struct switch true type uint uint16 uint32 uint64 uint8 uintptr var") },
            { S("html htm xhtml xml svg xaml vue svelte"), Markup, S("") },
            { S("js jsx mjs cjs ts tsx mts cts javascript typescript"), SlashComments | BacktickStrings | Regexes | Decorators,
                S("abstract any as async await boolean break case catch class const continue debugger declare default delete do else enum "
                  "export extends false finally for from function get if implements import in infer instanceof interface is keyof let "
                  "namespace never new null number of package private protected public readonly return satisfies set static string super "
                  "switch symbol this throw true try type typeof undefined unique unknown var void while with yield") },
            { S("json jsonc json5"), SlashComments | StringKeys, S("false null true") },
            { S("py python python3 pyi"), HashComments | Decorators | TripleQuotes,
                S("and as assert async await break case class cls continue def del elif else except False finally for from global if import "
                  "in is lambda match None nonlocal not or pass raise return self True try while with yield") },
            { S("rs rust"), SlashComments | Characters,
                S("as async await bool box break char const continue crate do dyn else enum extern f32 f64 false fn for i128 i16 i32 i64 "
                  "i8 if impl in isize let loop match mod move mut pub ref return self Self static str struct super trait true type u128 "
                  "u16 u32 u64 u8 union unsafe use usize where while yield") },
            { S("sh bash zsh shell console"), HashComments | LongStrings | RawSingleQuotes | BareWords,
                S("break case cd continue do done echo elif else esac eval exec exit export false fi for function if in local readonly "
                  "return select set shift source sudo then trap true unset until while") },
            { S("yaml yml"), HashComments | RawSingleQuotes | BareWords | YamlKeys, S("false no null off on true yes") },
        };

        bool IsBlank(SChar c) { return c == u' ' || c == u'\t'; }
        bool IsLetter(SChar c) { return c >= 0x80 || c == u'_' || SChar_IsLetterAscii(c); }
        bool IsWordChar(SChar c) { return IsLetter(c) || SChar_IsDigitAscii(c); }

        bool IsAny(SChar c, const SChar* of)
        {
            while (*of && *of != c) ++of;
            return *of != 0;
        }

        bool IsIn(const SChar* words, const SChar* word, u32 length)
        {
            while (*words)
            {
                u32 same = 0;
                while (same < length && words[same] == word[same]) ++same;
                if (same && same == length && (!words[same] || words[same] == u' ')) return true;
                while (*words && *words != u' ') ++words;
                while (*words == u' ') ++words;
            }
            return false;
        }

        const Language* FindLanguage(UI::TextEditor::TextView name)
        {
            SChar lower[16];
            u32 length = 0;
            for (; length < name.Length && !IsAny(name.Data[length], S("{,:")); ++length)
            {
                if (length == LoopUI::ArrayCount(lower)) return nullptr;
                lower[length] = SChar_ToLowerAscii(name.Data[length]);
            }
            for (const Language& language : c_languages)
                if (IsIn(language.Names, lower, length)) return &language;
            return nullptr;
        }

        u32 SkipIndent(const UI::Markdown::CodeBlock& code, u32 at)
        {
            const SChar* text = code.Visible.Text;
            for (u32 i = 0; i < code.Indent && at < code.End && (IsBlank(text[at]) || text[at] == u'>'); ++i) ++at;
            return at;
        }

        struct Token
        {
            u32 Start = 0;
            u32 End = 0;
            Opt<ColorToken> Color = {};
        };

        struct Lexer
        {
            const UI::Markdown::CodeBlock& Code;
            const Language& Rules;
            const SChar* Text = Code.Visible.Text;
            u32 At = Code.Start;
            const u32 End = Code.End;
            bool AtLineStart = true;
            bool InTag = false;
            SChar Before = 0;
            u32 Unclosed[4] = {};

            bool Has(u32 rules) const { return (Rules.Rules & rules) != 0; }
            SChar CharAt(u32 i) const { return i < End ? Text[i] : (SChar)0; }
            bool IsKeyword(u32 end) const { return IsIn(Rules.Keywords, Text + At, end - At); }
            Token Plain(u32 end) const { return { At, end }; }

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

            u32 NameEnd(u32 from) const
            {
                while (from < End && IsWordChar(Text[from])) ++from;
                return from;
            }

            u32 Comment() const
            {
                if (Has(SlashComments) && Starts(At, S("/*"))) return After(At + 2, S("*/"));
                if (Has(SlashComments) && Starts(At, S("//"))) return LineEnd(At);
                const bool word = Has(BareWords) && At && !IsBlank(Text[At - 1]) && Text[At - 1] != u'\n';
                return Has(HashComments) && Text[At] == u'#' && !word ? LineEnd(At) : 0;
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

            u32 String()
            {
                const SChar quote = Text[At];
                if (quote != u'"' && quote != u'\'' && (quote != u'`' || !Has(BacktickStrings))) return 0;
                if (quote == u'\'' && Has(Characters)) return Character();
                if (quote == u'\'' && Has(BareWords) && At && IsWordChar(Text[At - 1])) return 0;

                const u32 size = Has(TripleQuotes) && CharAt(At + 1) == quote && CharAt(At + 2) == quote ? 3 : 1;
                const bool raw = quote == u'\'' ? Has(RawSingleQuotes) : quote == u'`' && Has(Characters);
                const bool open = size == 3 || quote == u'`';
                u32& unclosed = Unclosed[quote == u'"' ? 0 : quote == u'\'' ? 1 : 2];
                u32 i = At + size;
                for (; At >= unclosed && i < End; ++i)
                {
                    const SChar c = Text[i];
                    if (c == u'\\' && !raw) ++i;
                    else if (c == quote && (size == 1 || (CharAt(i + 1) == quote && CharAt(i + 2) == quote))) return i + size;
                    else if (c == u'\n' && !open && !Has(LongStrings | Markup)) break;
                }
                if (open) return End;
                unclosed = max(unclosed, i);
                return quote == u'"' ? LineEnd(At) : 0;
            }

            u32 Regex()
            {
                if (Text[At] != u'/' || !Has(Regexes) || At < Unclosed[3]) return 0;
                if (Before && !IsAny(Before, S("(,=:[!&|?{;"))) return 0;
                bool inClass = false;
                u32 i = At + 1;
                for (; i < End && Text[i] != u'\n'; ++i)
                {
                    if (Text[i] == u'\\') ++i;
                    else if (Text[i] == u'[') inClass = true;
                    else if (Text[i] == u']') inClass = false;
                    else if (Text[i] == u'/' && !inClass) return NameEnd(i + 1);
                }
                Unclosed[3] = i;
                return 0;
            }

            u32 Number() const
            {
                if (!SChar_IsDigitAscii(Text[At])) return 0;
                const bool hex = (CharAt(At + 1) | 0x20) == u'x';
                u32 i = At + 1;
                for (; i < End; ++i)
                {
                    const SChar c = Text[i];
                    const SChar next = CharAt(i + 1);
                    const bool sign = (c == u'+' || c == u'-') && (Text[i - 1] | 0x20) == u'e' && !hex;
                    const bool joined = (c == u'.' || sign) ? SChar_IsDigitAscii(next) : c == u'\'' && Has(Characters) && IsWordChar(next);
                    if (!IsWordChar(c) && !joined) break;
                }
                return i;
            }

            Token BareWord() const
            {
                u32 end = At;
                bool number = SChar_IsDigitAscii(Text[At]);
                for (; end < End && !IsAny(Text[end], S(" \t\n\"'$=,;|&()<>{}[]")); ++end)
                    number = number && (SChar_IsDigitAscii(Text[end]) || Text[end] == u'.');
                if (number) return { At, end, c_number };
                return IsKeyword(end) ? Token{ At, end, c_keyword } : Plain(max(end, At + 1));
            }

            u32 YamlKey() const
            {
                const auto ends = [this](u32 at) { return CharAt(at) == u':' && (at + 1 == End || Text[at + 1] == u'\n' || IsBlank(Text[at + 1])); };
                u32 end = At;
                if (Text[At] == u'"' || Text[At] == u'\'')
                {
                    for (++end; end < End && Text[end] != Text[At] && Text[end] != u'\n';) ++end;
                    if (CharAt(end) == Text[At]) ++end;
                }
                else
                    while (end < End && !ends(end) && !IsAny(Text[end], S("\n\"'#{"))) ++end;
                return ends(end) ? end : 0;
            }

            u32 Directive() const
            {
                if (Text[At] != u'#') return 0;
                u32 name = At + 1;
                while (IsBlank(CharAt(name))) ++name;
                const u32 end = NameEnd(name);
                return end > name ? end : 0;
            }

            Token Tag()
            {
                if (InTag)
                {
                    if (Text[At] == u'>') InTag = false;
                    const u32 end = String();
                    return end ? Token{ At, end, c_string } : Plain(At + 1);
                }
                if (Text[At] != u'<') return Plain(At + 1);
                if (Starts(At, S("<!--"))) return { At, After(At + 4, S("-->")), c_comment };
                u32 name = At + 1;
                if (IsAny(CharAt(name), S("/!?"))) ++name;
                if (!IsLetter(CharAt(name))) return Plain(At + 1);
                u32 end = name;
                while (IsWordChar(CharAt(end)) || CharAt(end) == u'-' || CharAt(end) == u':' || CharAt(end) == u'.') ++end;
                InTag = true;
                return { name, end, c_keyword };
            }

            Token Any()
            {
                if (const u32 end = Comment()) return { At, end, c_comment };
                if (const u32 end = String())
                {
                    u32 next = end;
                    while (IsBlank(CharAt(next))) ++next;
                    return { At, end, Has(StringKeys) && CharAt(next) == u':' ? c_keyword : c_string };
                }
                if (const u32 end = Regex()) return { At, end, c_string };

                const SChar c = Text[At];
                if (c == u'$') return Plain(NameEnd(At + 1));
                if (c == u'@' && Has(Decorators) && IsLetter(CharAt(At + 1))) return { At, NameEnd(At + 1), c_keyword };
                if (Has(BareWords)) return BareWord();

                const SChar before = At > 1 ? Text[At - 1] : (SChar)0;
                const bool member = (before == u'.' && Text[At - 2] != u'.') || (before == u'>' && Text[At - 2] == u'-');
                if (const u32 end = Number())
                {
                    const bool index = member && IsWordChar(Text[At - 2]);
                    return index ? Plain(end) : Token{ At, end, c_number };
                }
                if (!IsLetter(c)) return Plain(At + 1);
                const u32 end = NameEnd(At);
                return !member && IsKeyword(end) ? Token{ At, end, c_keyword } : Plain(end);
            }

            Token Next()
            {
                if (AtLineStart)
                {
                    AtLineStart = false;
                    At = SkipIndent(Code, At);
                    while (IsBlank(CharAt(At)) || (Has(YamlKeys) && CharAt(At) == u'-' && IsBlank(CharAt(At + 1)))) ++At;
                    if (At == End) return Plain(End);
                    const u32 end = Has(YamlKeys) ? YamlKey() : Has(Directives) ? Directive() : 0;
                    if (end) return { At, end, c_keyword };
                }
                if (Text[At] == u'\n')
                {
                    AtLineStart = true;
                    return Plain(At + 1);
                }
                if (IsBlank(Text[At])) return Plain(At + 1);

                const Token token = Has(Markup) ? Tag() : Any();
                if (token.Color != c_comment) Before = token.Color == c_keyword ? (SChar)0 : Text[token.End - 1];
                return token;
            }
        };

        void HighlightDiff(const UI::Markdown::CodeBlock& code, UI::TextHighlightSink* sink)
        {
            const UI::TextVisibleRange& visible = code.Visible;
            u32 start = visible.Start;
            for (u32 line = visible.FirstLine; line < visible.LastLine; ++line)
            {
                u32 end = start;
                while (end < code.End && visible.Text[end] != u'\n') ++end;
                const u32 at = SkipIndent(code, start);
                switch (at < end ? visible.Text[at] : (SChar)0)
                {
                case u'+': sink->AddLineBackground(line, UI::Theme::GetColor(ColorToken::SuccessSubtle)); break;
                case u'-': sink->AddLineBackground(line, UI::Theme::GetColor(ColorToken::DangerSubtle)); break;
                case u'@': sink->Add({ .Start = at, .Length = end - at, .TextColor = UI::Theme::GetColor(c_keyword) }); break;
                }
                start = end + 1;
            }
        }
    }

    void Highlight(void*, const UI::Markdown::CodeBlock& code, UI::TextHighlightSink* sink)
    {
        if (SStr_EqualsCounted(code.Language.Data, code.Language.Length, S("diff"), 4)) return HighlightDiff(code, sink);
        const Language* language = FindLanguage(code.Language);
        if (!language) return;

        Lexer lexer = { .Code = code, .Rules = *language };
        const u32 visibleEnd = code.Visible.Start + code.Visible.Length;
        while (lexer.At < visibleEnd)
        {
            const Token token = lexer.Next();
            lexer.At = token.End;
            if (token.Color && token.End > code.Visible.Start)
                sink->Add({ .Start = token.Start, .Length = token.End - token.Start, .TextColor = UI::Theme::GetColor(*token.Color) });
        }
    }
}
