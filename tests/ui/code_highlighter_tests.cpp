#include "tests/ui/support.h"
#include "harness/cli/gallery/code_highlighter.h"

namespace UiTests
{
    using UI::Theme::ColorToken;

    namespace
    {
        struct CodeHighlighterApp
        {
            static void Build() {}
        };

        struct Marks
        {
            const SChar* Text = nullptr;
            SChar Letters[512] = {};
        };

        SChar LetterOf(Color color)
        {
            constexpr struct { ColorToken Token; SChar Letter; } c_letters[] = {
                { ColorToken::Info, u'k' }, { ColorToken::Success, u's' }, { ColorToken::Warning, u'n' },
                { ColorToken::TextSecondary, u'c' }, { ColorToken::SuccessSubtle, u'+' }, { ColorToken::DangerSubtle, u'-' } };
            for (const auto& [token, letter] : c_letters)
                if (UI::Theme::GetColor(token) == color) return letter;
            return u'?';
        }

        UI::Markdown::CodeBlock BlockOf(const SChar* language, const SChar* text)
        {
            const u32 length = SStr_Length(text);
            UI::Markdown::CodeBlock code = {
                .Visible = { .Text = text, .TextLength = length, .Length = length, .LastLine = 1 },
                .Language = { language, SStr_Length(language) },
                .End = length,
            };
            for (u32 i = 0; i < length; ++i) code.Visible.LastLine += text[i] == u'\n';
            return code;
        }

        void ExpectMarks(const UI::Markdown::CodeBlock& code, const SChar* expected)
        {
            Marks marks = { .Text = code.Visible.Text };
            for (u32 i = 0; i < code.Visible.TextLength; ++i) marks.Letters[i] = marks.Text[i] == u'\n' ? u'\n' : u'.';
            UI::TextHighlightSink sink = {
                ._Context = &marks,
                ._Add = [](void* context, const UI::TextHighlight& highlight)
                {
                    Marks& all = *(Marks*)context;
                    for (u32 i = highlight.Start; i < highlight.Start + highlight.Length; ++i)
                        if (all.Text[i] != u'\n') all.Letters[i] = LetterOf(*highlight.TextColor);
                },
                ._AddLineBackground = [](void* context, u32 line, Color color)
                {
                    Marks& all = *(Marks*)context;
                    u32 at = 0;
                    for (; line; ++at) line -= all.Text[at] == u'\n';
                    all.Letters[at] = LetterOf(color);
                },
            };
            CodeHighlighter::Highlight(nullptr, code, &sink);
            if (SStr_Compare(marks.Letters, expected) == 0) return;
            char actual[1024];
            SStr_ToUtf8(marks.Letters, SStr_Length(marks.Letters) + 1, actual, sizeof(actual));
            Expect(false, actual, __LINE__);
        }

        void ExpectMarks(const SChar* language, const SChar* text, const SChar* expected) { ExpectMarks(BlockOf(language, text), expected); }
    }

    void CodeHighlighter_CurlyBraceLanguages_MarkWordsAndLiterals()
    {
        Session* app = OpenFor<CodeHighlighterApp>();
        ExpectMarks(S("C++"),
            S("#include <map> // \"x\"\n  static u32 internal = 0xFFu + 1'000 - 1.5e-3f; /* a\n b */ x->new; '\\'' 'a'"),
            S("kkkkkkkk.......cccccc\n..kkkkkk................nnnnn...nnnnn...nnnnnnn..cccc\nccccc.........ssss.sss"));
        ExpectMarks(S("c"), S("\"a\\\"b\" \"open\nint"), S("ssssss.sssss\nkkk"));
        ExpectMarks(S("rust,no_run"), S("fn f<'a>(x: &'a str) { x.0 + 1..2 }"), S("kk..............kkk..........n..n.."));
        ExpectMarks(S("ts{1,3}"),
            S("const a = `x\n${b}`; a / 2 / 3; f(/[/\"]+/g, a.default)"),
            S("kkkkk.....ss\nsssss......n...n....ssssssss............"));
        ExpectMarks(S("go"), S("s := `C:\\`; var x"), S(".....sssss..kkk.."));
        ExpectMarks(S("brainfuck"), S("int \"a\""), S("......."));
        ExpectMarks(S(""), S("int \"a\""), S("......."));
        Close(app);
    }

    void CodeHighlighter_OtherLanguages_MarkWordsAndLiterals()
    {
        Session* app = OpenFor<CodeHighlighterApp>();
        ExpectMarks(S("python"), S("def f(): # it's\n    '''a\n    b''' if None"), S("kkk......cccccc\n....ssss\nssssssss.kk.kkkk"));
        ExpectMarks(S("sh"),
            S("$ echo it's a#b # note\nfor-each 'a\\' $if \"$x\" 8080"),
            S("..kkkk..........cccccc\n.........ssss.....ssss.nnnn"));
        ExpectMarks(S("json"), S("{ \"a\" : \"b\", \"c\": [1, true] }"), S("..kkk...sss..kkk...n..kkkk..."));
        ExpectMarks(S("yaml"),
            S("a-b: true # c\n- \"c: d\"\n- 'e f': http://x:80\n  no colon"),
            S("kkk..kkkk.ccc\n..ssssss\n..kkkkk.............\n..kk......"));
        ExpectMarks(S("html"),
            S("<!-- a\n--> it's <a-b href=\"x\n>y\">\"no\"</a-b> 1 < 2"),
            S("cccccc\nccc.......kkk......ss\nsss.......kkk......."));
        Close(app);
    }

    void CodeHighlighter_Diff_FillsChangedLines()
    {
        Session* app = OpenFor<CodeHighlighterApp>();
        ExpectMarks(S("diff"), S("@@ -1 @@\n int\n-a\n+b"), S("kkkkkkkk\n....\n-.\n+."));
        UI::Markdown::CodeBlock quoted = BlockOf(S("diff"), S("> +a\n>\n> b"));
        quoted.Indent = 2;
        ExpectMarks(quoted, S("+...\n.\n..."));
        Close(app);
    }

    void CodeHighlighter_PartInView_KeepsWhatStartedAbove()
    {
        Session* app = OpenFor<CodeHighlighterApp>();
        UI::Markdown::CodeBlock code = BlockOf(S("cpp"), S("> /* a\n> b */ 1\n> 2"));
        code.Indent = 2;
        code.Visible.Start = 7;
        code.Visible.Length = 8;
        ExpectMarks(code, S("..cccc\ncccccc.n\n..."));
        Close(app);
    }

    void CodeHighlighter_AnyFragment_StaysInTheBlock()
    {
        Session* app = OpenFor<CodeHighlighterApp>();
        const SChar* names[] = { S("cpp"), S("rust"), S("ts"), S("go"), S("python"), S("sh"), S("json"), S("yaml"), S("html"), S("diff") };
        const SChar* text = S("@#$ '\\\"\"\"`/*[ <# <!-- <a b='\n - 'x: \"\n[[a]\n  \"k\" = 0x' 1e+ .5 $\\\n/[/\\ --x #f #> */ '''\\");
        struct Bounds { u32 Last; u32 End; bool Ok; };
        bool ok = true;
        for (const SChar* name : names)
        {
            UI::Markdown::CodeBlock code = BlockOf(name, text);
            for (code.Start = 0; code.Start < code.Visible.TextLength; ++code.Start)
                for (code.End = code.Start; code.End <= code.Visible.TextLength; ++code.End)
                {
                    code.Visible.Start = code.Start;
                    code.Visible.Length = code.End - code.Start;
                    Bounds bounds = { code.Start, code.End, true };
                    UI::TextHighlightSink sink = { ._Context = &bounds, ._Add = [](void* context, const UI::TextHighlight& highlight)
                    {
                        Bounds& in = *(Bounds*)context;
                        const u32 end = highlight.Start + highlight.Length;
                        in.Ok = in.Ok && highlight.Start >= in.Last && end > highlight.Start && end <= in.End;
                        in.Last = end;
                    } };
                    CodeHighlighter::Highlight(nullptr, code, &sink);
                    ok = ok && bounds.Ok;
                }
        }
        CHECK(ok);
        Close(app);
    }
}
