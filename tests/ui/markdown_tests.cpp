#include "tests/ui/support.h"
#include "loopui/runtime/clipboard.h"
#include "loopui/ui/components/controls/markdown.h"
#include "loopui/ui/components/primitives/container.h"

namespace UiTests
{
    struct MarkdownApp
    {
        static constexpr const SChar* c_sample = S(
            "# LoopUI **Markdown** `code`\n"
            "A paragraph with *emphasis*, **strong**, ~~struck~~ and `inline code`,\n"
            "joined to this line &amp; a [link](https://example.com \"Title\").\\\n"
            "A hard break.\n"
            "\n"
            "## Lists\n"
            "- one\n"
            "- two that is long enough to wrap onto a second row in a narrow window\n"
            "  1. nested\n"
            "  2. numbers\n"
            "- [ ] to do\n"
            "- [x] done\n"
            "\n"
            "100. one hundred\n"
            "101. and one\n"
            "\n"
            "> A quote with **bold** text that wraps onto a second row in here.\n"
            ">\n"
            "> > Nested, with www.example.com\n"
            "\n"
            "Setext\n"
            "======\n"
            "```cpp\n"
            "int main()\n"
            "{\n"
            "    return 0; // a comment that is long enough to wrap\n"
            "}\n"
            "```\n"
            "After the code.\n"
            "\n"
            "    indented code\n"
            "\n"
            "***\n"
            "### Third\n"
            "| a | b |\n"
            "|---|---|\n"
            "| 1 | 2 |\n"
            "\n"
            "[ref]: https://example.com/ref\n"
            "The end, with a [reference][ref].\n");

        static inline UI::Markdown::State* View = nullptr;
        static inline UI::Markdown::CodeHighlighter Highlighter = nullptr;
        static inline SChar Clicked[128] = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            View = UI::Markdown::MakeState();
            Highlighter = nullptr;
            Clicked[0] = 0;
        }

        static void Shutdown() { UI::Markdown::ReleaseState(View); }

        static void Build()
        {
            UI::BeginContainer(S("scroll"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(8).Overflow(UI::Overflow::Scroll));
            const UI::Markdown::Result result = UI::Markdown::Build(S("doc"), View, UI::Markdown::Options{}.CodeHighlights(Highlighter));
            if (result.ClickedUrl) SStr_Format(Clicked, S("%ls"), result.ClickedUrl);
            UI::EndContainer();
        }

        static void Load(Session* app, const SChar* text)
        {
            UI::Markdown::SetText(View, text, SStr_Length(text));
            DO(app->Engine, "step 2");
        }

        static void Reopen()
        {
            UI::Markdown::State* old = View;
            View = UI::Markdown::MakeState();
            const auto text = UI::Markdown::Text(old);
            UI::Markdown::SetText(View, text.Data, text.Length);
            UI::Markdown::ReleaseState(old);
        }

        static bool LooksFresh(Session* app)
        {
            const SArenaTemp scratch = SArena_BeginScratch();
            const Rect32 window = { 0, 0, 360, 900 };
            const Image::Pixels seen = Host::ReadFrame(app->Host, window, scratch.Arena);
            Reopen();
            DO(app->Engine, "step 2");
            const Image::Pixels fresh = Host::ReadFrame(app->Host, window, scratch.Arena);
            bool same = true;
            for (u32 y = 0; y < seen.Height; ++y) same &= memcmp(seen.Data + y * seen.Stride, fresh.Data + y * fresh.Stride, seen.Width * 4) == 0;
            SArena_EndScratch(scratch);
            return same;
        }

        static bool WasClicked(const SChar* url)
        {
            const bool same = SStr_Compare(Clicked, url) == 0;
            Clicked[0] = 0;
            return same;
        }
    };

    void Markdown_EditedText_LooksLikeTextSetAtOnce()
    {
        Session* app = OpenFor<MarkdownApp>({ 360, 900 });
        const SChar* texts[] = {
            S("one\ntwo\n\nthree"),
            S("one\ntwo\n\n\n\nthree"),
            S("one\ntwo\n===\nthree"),
            S("one  \ntwo\n===\nthree"),
            S("> one\ntwo\n\n- three"),
            S("> one\ntwo\n\n- three\n\n- four\n```\ncode"),
            S("> one\n```\ntwo\n\n- three\n\n- four\n```\ncode"),
            S("> one\n```\ntwo\n\n- three\n\n- four\n```\ncode\n\n[code]: x"),
            S("[one]\n\n- three\n\n- four\n\ncode\n\n[code]: x"),
            S("[one]\n\n- three\n\n- four [code]\n\n[code]: x\n[one]: y"),
            S(""),
            S("***\n\n    a\n\n    b\n1. c"),
            S("***\n    a\n\n    b\n10000. c"),
        };
        for (const SChar* text : texts)
        {
            MarkdownApp::Load(app, text);
            CHECK(MarkdownApp::LooksFresh(app));
        }
        Close(app);
    }

    void Markdown_FinishedStream_LooksLikeTextSetAtOnce()
    {
        Session* app = OpenFor<MarkdownApp>({ 360, 900 });
        const u32 length = SStr_Length(MarkdownApp::c_sample);
        for (u32 at = 0; at < length;)
        {
            const u32 chunk = min(1 + at % 7, length - at);
            UI::Markdown::Append(MarkdownApp::View, MarkdownApp::c_sample + at, chunk);
            at += chunk;
            DO(app->Engine, "step 1");
        }
        UI::Markdown::Finish(MarkdownApp::View);
        DO(app->Engine, "step 1");
        CHECK(MarkdownApp::LooksFresh(app));

        UI::Markdown::SetText(MarkdownApp::View, S("a\n\n"), 3);
        UI::Markdown::Append(MarkdownApp::View, S("**"), 2);
        DO(app->Engine, "step 2");
        const i32 unfinished = QueryBorderBox(app->Engine, S("doc")).Bottom;
        UI::Markdown::Finish(MarkdownApp::View);
        DO(app->Engine, "step 2");
        CHECK(QueryBorderBox(app->Engine, S("doc")).Bottom > unfinished);
        CHECK(MarkdownApp::LooksFresh(app));
        Close(app);
    }

    void Markdown_Links_ReportUrlsFromPointerAndKeyboard()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::Load(app, S("[first](https://a.example/\\_x) and more\n\nwww.b.example\n\n`none`\n\n<me@c.example>"));

        DO(engine, "hover doc --offset 8,10");
        DO(engine, "assert doc hoveredLink == 'https://a.example/_x'");
        CHECK(Host::GetLastOutput(app->Host).Cursor == UI::Cursor::Hand);
        DO(engine, "click doc --offset 8,10");
        CHECK(MarkdownApp::WasClicked(S("https://a.example/_x")));
        DO(engine, "step 60");
        DO(engine, "drag doc --offset 8,10 --by 40,0");
        CHECK(MarkdownApp::WasClicked(S("")));
        DO(engine, "hover doc --offset 90,10");
        DO(engine, "assert doc hoveredLink == null");
        CHECK(Host::GetLastOutput(app->Host).Cursor == UI::Cursor::IBeam);

        DO(engine, "key Escape");
        DO(engine, "key arrow-down");
        DO(engine, "key arrow-down");
        DO(engine, "assert doc focusedLink == 'http://www.b.example'");
        DO(engine, "key arrow-down");
        DO(engine, "key enter");
        CHECK(MarkdownApp::WasClicked(S("mailto:me@c.example")));
        DO(engine, "key arrow-down");
        DO(engine, "assert doc focusedLink == 'https://a.example/_x'");
        DO(engine, "key arrow-up");
        DO(engine, "assert doc focusedLink == 'mailto:me@c.example'");
        Close(app);
    }

    void Markdown_Copy_LeavesOutMarkup()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 400 });
        MarkdownApp::Load(app, S("# A *title*\nsoft\nbreak &lt; [link](url)\n\n> quoted\n\n- [x] done\n1. `one`\n\n```c\nint x;\n```\n[a]: b"));
        DO(app->Engine, "click doc");
        DO(app->Engine, "key --action edit.selectAll");
        DO(app->Engine, "key --action edit.copy");
        const SArenaTemp scratch = SArena_BeginScratch();
        const SChar* text = Clipboard::GetText(scratch.Arena);
        CHECK(text && SStr_Compare(text, S("A title\nsoft break < link\n\nquoted\n\n- [x] done\n1. one\n\nint x;")) == 0);
        SArena_EndScratch(scratch);
        Close(app);
    }

    void Markdown_CodeHighlighter_GetsLanguageAndVisibleCode()
    {
        static UI::Markdown::CodeBlock s_code;
        Session* app = OpenFor<MarkdownApp>({ 300, 200 });
        MarkdownApp::Highlighter = [](void*, const UI::Markdown::CodeBlock& code, UI::TextHighlightSink* sink)
        {
            s_code = code;
            sink->Add({ .Start = code.VisibleStart, .Length = code.VisibleEnd - code.VisibleStart, .TextColor = Color(255, 0, 0) });
        };
        const SChar* text = S("text\n~~~ cpp title\n\u2588\u2588\n~~~\nmore");
        MarkdownApp::Load(app, text);
        CHECK(s_code.LanguageLength == 3 && text[s_code.LanguageStart] == u'c');
        CHECK(text[s_code.Start] == 0x2588 && s_code.VisibleStart == s_code.Start && s_code.VisibleEnd >= s_code.Start + 2);
        const Rect32 doc = QueryBorderBox(app->Engine, S("doc"));
        const Color ink = InkAt(app->Engine, doc.Left + 16, (doc.Top + doc.Bottom) / 2);
        CHECK(ink.R > 200 && ink.G < 60);
        Close(app);
    }

    void Markdown_StreamIntoLongDocument_LaysOutOnlyTheLastBlock()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        for (u32 i = 0; i < 100; ++i) UI::Markdown::Append(MarkdownApp::View, MarkdownApp::c_sample, SStr_Length(MarkdownApp::c_sample));
        DO(app->Engine, "step 2");
        DO(app->Engine, "click doc --count 2 --offset 20,10");
        DO(app->Engine, "assert doc selectionEnd == 8");
        DO(app->Engine, "perf --reset");
        for (u32 i = 0; i < 20; ++i)
        {
            UI::Markdown::Append(MarkdownApp::View, S("a *word* "), 9);
            DO(app->Engine, "step 1");
        }
        DO(app->Engine, "perf text.markdownLines <= 40");
        DO(app->Engine, "perf text.paragraphs <= 80");
        DO(app->Engine, "perf text.shaped <= 80");
        DO(app->Engine, "assert doc selectionEnd == 8");
        Close(app);
    }
}
