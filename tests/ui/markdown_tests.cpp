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

        static bool WasClicked(const SChar* url)
        {
            const bool same = SStr_Compare(Clicked, url) == 0;
            Clicked[0] = 0;
            return same;
        }
    };

    void Markdown_EditedText_LooksLikeTextSetAtOnce()
    {
        Session* app = OpenFor<MarkdownApp>({ 360, 700 });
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
        const SArenaTemp scratch = SArena_BeginScratch();
        for (const SChar* text : texts)
        {
            MarkdownApp::Load(app, text);
            const Image::Pixels edited = Host::ReadFrame(app->Host, { 0, 0, 360, 700 }, scratch.Arena);
            MarkdownApp::Reopen();
            DO(app->Engine, "step 2");
            const Image::Pixels fresh = Host::ReadFrame(app->Host, { 0, 0, 360, 700 }, scratch.Arena);
            bool same = true;
            for (u32 y = 0; y < edited.Height; ++y) same &= memcmp(edited.Data + y * edited.Stride, fresh.Data + y * fresh.Stride, edited.Width * 4) == 0;
            CHECK(same);
        }
        SArena_EndScratch(scratch);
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

    void Markdown_EditInLongDocument_LaysOutOnlyWhatChanged()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        const SArenaTemp scratch = SArena_BeginScratch();
        const u32 length = SStr_Length(MarkdownApp::c_sample);
        constexpr u32 c_copies = 100;
        SChar* text = SArena_PushArray<SChar>(scratch.Arena, (size_t)length * c_copies + 2);
        for (u32 i = 0; i < c_copies; ++i) SStr_CopyRaw(text + i * length, MarkdownApp::c_sample, length);
        MarkdownApp::Load(app, text);
        DO(app->Engine, "perf --reset");
        text[length * c_copies] = u'x';
        MarkdownApp::Load(app, text);
        DO(app->Engine, "perf text.paragraphs <= 4");
        DO(app->Engine, "perf text.shaped <= 100");
        SArena_EndScratch(scratch);
        Close(app);
    }
}
