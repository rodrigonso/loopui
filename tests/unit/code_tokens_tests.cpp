#include "tests/unit/support.h"
#include "loopui/ui/components/internal/code_tokens.h"

namespace UnitTests
{
    using namespace UI::CodeTokens;

    namespace
    {
        const Language* LanguageNamed(const SChar* name) { return Find(name, SStr_Length(name)); }

        void ExpectMarks(const SChar* language, const SChar* text, const SChar* expected, u32 column = 0)
        {
            const u32 length = SStr_Length(text);
            SChar* marks = SArena_PushArray<SChar>(g_arena, length + 1);
            for (u32 i = 0; i < length; ++i) marks[i] = text[i] == u'\n' ? u'\n' : u'.';
            Reader reader = { .Language = LanguageNamed(language), .Text = text, .End = length, .Column = column };
            Expect(reader.Language, "the language is known");
            Token token;
            while (reader.Language && reader.Next(&token))
                for (u32 i = token.Start; i < token.End; ++i)
                    if (text[i] != u'\n') marks[i] = S("ksnc+-")[(u32)token.Kind];
            ExpectText(marks, expected);
        }
    }

    void CodeTokens_LanguageNames_IgnoreCaseAndAttributes()
    {
        Expect(LanguageNamed(S("C++")) && LanguageNamed(S("C++")) == LanguageNamed(S("hpp")), "names are found in any case");
        Expect(LanguageNamed(S("ts{1,3}")) && LanguageNamed(S("rust,no_run")) && LanguageNamed(S("py:main.py")), "attributes after the name are ignored");
        Expect(!LanguageNamed(S("")) && !LanguageNamed(S("p")) && !LanguageNamed(S("cpp2")) && !LanguageNamed(S("brainfuck")), "other names are not known");
    }

    void CodeTokens_CurlyBraceLanguages_MarkWordsAndLiterals()
    {
        ExpectMarks(S("cpp"),
            S("#include <map> // \"x\"\n  static u32 internal = 0xFFu + 1'000 - 1.5e-3f; /* a\n b */ x->new; '\\'' 'a'"),
            S("kkkkkkkk.......cccccc\n..kkkkkk................nnnnn...nnnnn...nnnnnnn..cccc\nccccc.........ssss.sss"));
        ExpectMarks(S("c"), S("\"a\\\"b\" \"open\nint"), S("ssssss.sssss\nkkk"));
        ExpectMarks(S("rust"), S("fn f<'a>(x: &'a str) { x.0 + 1..2 }"), S("kk..............kkk..........n..n.."));
        ExpectMarks(S("ts"),
            S("const a = `x\n${b}`; a / 2 / 3; f(/[/\"]+/g, a.default)"),
            S("kkkkk.....ss\nsssss......n...n....ssssssss............"));
        ExpectMarks(S("go"), S("s := `C:\\`; var x"), S(".....sssss..kkk.."));
        ExpectMarks(S("java"), S("@Override\nString s = \"\"\"\n  \"a\" \"\"\"; int i;"), S("kkkkkkkkk\n...........sss\nsssssssss..kkk..."));
        ExpectMarks(S("php"), S("$class = new Foo; # note"), S(".........kkk......cccccc"));
    }

    void CodeTokens_ScriptLanguages_MarkWordsAndLiterals()
    {
        ExpectMarks(S("python"), S("def f(): # it's\n    '''a\n    b''' if None"), S("kkk......cccccc\n....ssss\nssssssss.kk.kkkk"));
        ExpectMarks(S("sh"),
            S("$ echo it's a#b # note\nfor-each 'a\\' $if \"$x\" 8080"),
            S("..kkkk..........cccccc\n.........ssss.....ssss.nnnn"));
        ExpectMarks(S("powershell"), S("<# a\nb #> IF ($if -eq \"a`\"b\") {}"), S("cccc\ncccc.kk..........ssssss...."));
        ExpectMarks(S("sql"), S("SELECT 'it''s', 1 from t -- all"), S("kkkkkk.sssssss..n.kkkk...cccccc"));
    }

    void CodeTokens_DataLanguages_MarkKeysAndValues()
    {
        ExpectMarks(S("json"), S("{ \"a\" : \"b\", \"c\": [1, true] }"), S("..kkk...sss..kkk...n..kkkk..."));
        ExpectMarks(S("yaml"),
            S("a-b: true # c\n- \"c: d\"\n- 'e f': http://x:80\n  no colon"),
            S("kkk..kkkk.ccc\n..ssssss\n..kkkkk.............\n..kk......"));
        ExpectMarks(S("toml"), S("[a.b] # c\nx = \"a=b\"\n[1, 2],"), S("kkkkk.ccc\nk...sssss\n.n..n.."));
        ExpectMarks(S("css"),
            S("@media (max-width: 9px) { .a:hover { --b-c: #fff; } } // x\na { background: url(http://b) }"),
            S("kkkkkk..kkkkkkkkk..nnn...............kkkkk..nnnn......cccc\n....kkkkkkkkkk................."));
    }

    void CodeTokens_Markup_MarksTagsAndAttributeValues()
    {
        ExpectMarks(S("html"),
            S("<!-- a\n--> it's <a-b href=\"x\n>y\">\"no\"</a-b> 1 < 2"),
            S("cccccc\nccc.......kkk......ss\nsss.......kkk......."));
    }

    void CodeTokens_Diff_MarksWholeLines()
    {
        ExpectMarks(S("diff"), S("diff --git\n@@ -1 @@\n int\n-a\n+b"), S("cccccccccc\nkkkkkkkk\n....\n--\n++"));
    }

    void CodeTokens_InsideQuotesAndLists_SkipWhatComesBefore()
    {
        ExpectMarks(S("diff"), S("> +a\n>\n> b"), S("..++\n.\n..."), 2);
        ExpectMarks(S("yaml"), S("  a: 1\n  # b"), S("..k..n\n..ccc"), 2);
    }

    void CodeTokens_AnyFragment_GivesOrderedTokensInRange()
    {
        const SChar* names[] = { S("cpp"), S("cs"), S("rust"), S("ts"), S("go"), S("python"), S("ruby"), S("sh"), S("ps1"), S("sql"), S("json"),
            S("yaml"), S("toml"), S("css"), S("html"), S("diff") };
        const SChar* text = S("@#$ '\\\"\"\"`/*[ <# <!-- <a b='\n - 'x: \"\n[[a]\n  \"k\" = 0x' 1e+ .5 $\\\n/[/\\ --x #f #> */ '''\\");
        const u32 length = SStr_Length(text);
        for (const SChar* name : names)
            for (u32 start = 0; start < length; ++start)
                for (u32 end = start; end <= length; ++end)
                {
                    Reader reader = { .Language = LanguageNamed(name), .Text = text, .Position = start, .End = end };
                    Token token;
                    for (u32 last = start; reader.Next(&token); last = token.End)
                        if (token.Start < last || token.End <= token.Start || token.End > end) { Expect(false, "tokens are in order and in range"); return; }
                }
    }
}
