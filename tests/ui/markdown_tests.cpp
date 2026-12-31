#include "tests/ui/support.h"
#include "loopui/runtime/clipboard.h"
#include "loopui/runtime/context_internal.h"
#include "loopui/ui/components/composites/fields/markdown.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/composites/overlays/modal.h"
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
        static inline UI::TextHighlightCallback TextHighlights = nullptr;
        static inline UI::Markdown::CodeHighlighter Highlighter = nullptr;
        static inline u16 CodeFontSize = 0;
        static inline bool CopyMarkdown = false;
        static inline bool CodeHeaders = false;
        static inline UI::Markdown::Actions Actions = {};
        static inline SChar Clicked[128] = {};
        static inline SChar ClickedImage[128] = {};
        static inline UI::Markdown::Mode ViewMode = UI::Markdown::Mode::ReadOnly;
        static inline u32 Changes = 0;
        static inline UI::Markdown::ImageLoader Loader = nullptr;
        static inline UI::Markdown::ImageSource Picture = {};
        static inline SChar Requested[128] = {};
        static inline u32 Requests = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            View = UI::Markdown::MakeState();
            TextHighlights = nullptr;
            Highlighter = nullptr;
            CodeFontSize = 0;
            CopyMarkdown = false;
            CodeHeaders = false;
            Actions = UI::Markdown::RegisterActions();
            Clicked[0] = 0;
            ClickedImage[0] = 0;
            ViewMode = UI::Markdown::Mode::ReadOnly;
            Changes = 0;
            Loader = nullptr;
            Picture = {};
            Requests = 0;
        }

        static void Shutdown()
        {
            UI::Markdown::ReleaseState(View);
            Image::Release(&Picture.Handle);
        }

        static UI::Markdown::ImageSource FindPicture(void*, const SChar* url)
        {
            SStr_Format(Requested, S("%ls"), url);
            ++Requests;
            return Picture;
        }

        static Image::Handle MakePicture()
        {
            static u32 s_pixels[40 * 20];
            for (u32& pixel : s_pixels) pixel = 0xFF0000FF;
            return Image::LoadFromPixels({ 40, 20, 160, (const u8*)s_pixels, Image::PixelFormat::RGBA8Premultiplied }).Image;
        }

        static void Build()
        {
            const bool reads = ViewMode == UI::Markdown::Mode::ReadOnly;
            UI::BeginContainer(S("scroll"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(8)
                .Overflow(reads ? UI::Overflow::Scroll : UI::Overflow::Visible));
            const UI::Markdown::Result result = UI::Markdown::Build(S("doc"), View,
                UI::Markdown::Options{}.Mode(ViewMode).CopyMarkdown(CopyMarkdown).CodeHeaders(CodeHeaders).CodeFontSize(CodeFontSize)
                    .Highlights(TextHighlights).CodeHighlights(Highlighter).Images(Loader).Shortcuts(Actions).Bare());
            Changes += result.Changed;
            if (result.ClickedUrl) SStr_Format(Clicked, S("%ls"), result.ClickedUrl);
            if (result.ClickedImageUrl) SStr_Format(ClickedImage, S("%ls"), result.ClickedImageUrl);
            UI::EndContainer();
        }

        static void Load(Session* app, const SChar* text)
        {
            UI::Markdown::SetText(View, text, SStr_Length(text));
            DO(app->Engine, "step 2");
        }

        static void EditSourceAt(Session* app, const SChar* text, u32 caret)
        {
            ViewMode = UI::Markdown::Mode::Source;
            UI::Markdown::SetText(View, text, SStr_Length(text));
            DO(app->Engine, "step 1");
            UI::TextEditor::SelectRange(UI::Markdown::Editor(View), caret, caret);
            DO(app->Engine, "step 2");
        }

        static void EditWysiwyg(Session* app, const SChar* text)
        {
            ViewMode = UI::Markdown::Mode::Wysiwyg;
            UI::Markdown::SetText(View, text, SStr_Length(text));
            DO(app->Engine, "step 2");
            DO(app->Engine, "click doc");
            DO(app->Engine, "step 1");
        }

        static bool TextIs(const SChar* expected)
        {
            const auto text = UI::Markdown::Text(View);
            return SStr_EqualsCounted(text.Data, text.Length, expected, SStr_Length(expected));
        }

        static bool Copies(Session* app, const SChar* expected)
        {
            DO(app->Engine, "key --action edit.copy");
            return Copied(expected);
        }

        static bool Copied(const SChar* expected)
        {
            const SArenaTemp scratch = SArena_BeginScratch();
            const SChar* text = Clipboard::GetText(scratch.Arena);
            const bool same = text && SStr_Compare(text, expected) == 0;

            SArena_EndScratch(scratch);
            return same;
        }

        static void EditSource(Session* app, const SChar* marked)
        {
            const SArenaTemp scratch = SArena_BeginScratch();
            SChar* text = SArena_PushArray<SChar>(scratch.Arena, SStr_Length(marked) + 1);
            u32 length = 0;
            u32 caret = 0;
            for (const SChar* at = marked; *at; ++at)
                if (*at == u'|') caret = length;
                else text[length++] = *at;
            EditSourceAt(app, text, caret);
            SArena_EndScratch(scratch);
        }

        static bool ShowsSource(const SChar* marked)
        {
            const auto text = UI::Markdown::Text(View);
            const u32 caret = UI::TextEditor::Selection(UI::Markdown::Editor(View)).End;
            const u32 length = SStr_Length(marked);
            if (length != text.Length + 1 || marked[caret] != u'|') return false;
            return memcmp(marked, text.Data, caret * sizeof(SChar)) == 0
                && memcmp(marked + caret + 1, text.Data + caret, (text.Length - caret) * sizeof(SChar)) == 0;
        }

        static i32 Height(Session* app)
        {
            const Physical::Rect doc = QueryBorderBox(app->Engine, S("doc"));
            return doc.Bottom - doc.Top;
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
            const Physical::Rect window = { 0, 0, 360, 900 };
            if (ViewMode != UI::Markdown::Mode::ReadOnly)
            {
                UI::ClearKeyboardFocus();
                DO(app->Engine, "step 2");
            }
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

        static bool WasImageClicked(const SChar* url)
        {
            const bool same = SStr_Compare(ClickedImage, url) == 0;
            ClickedImage[0] = 0;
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
            S("a | b\n-|-\n1 | 2\n3 | 4\n\nend"),
            S("a | b\n-|-\n1 | 2\n3 | wider than before\n5 | 6\n\nend"),
            S("top\n\na | b\n-|-:\n1 | 2\n3 | wider than before\n5 | 6\n\nend"),
            S("top\n\na | b\n-|-:\n1 | 2\n\nx | y | z\n-|-|-\n5 | 6\n\nend"),
            S("top\na | b\n---\n1 | 2\n\nx | y | z\n-|-|-\n5 | 6\n\nend"),
            S("top\n\nx | y | z\n-|-|-\n5 | 6\n\nend"),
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
        CHECK(MarkdownApp::Copies(app, S("A title\nsoft break < link\n\nquoted\n\n- [x] done\n1. one\n\nint x;")));
        Close(app);
    }

    void Markdown_CodeHeaders_CopyTheirCode()
    {
        struct Case { const SChar* Text; const SChar* Click; const SChar* Code; };
        const Case cases[] = {
            { S("text\n```cpp main.cpp\nint x;\n\n  int *y*;\n```\nafter"), S("click __copy_code:5"), S("int x;\n\n  int *y*;") },
            { S("> - item\n>\n>   ~~~\n>   one\n>     two\n>   ~~~"), S("click __copy_code:11"), S("one\n  two") },
            { S("```\nstill streaming"), S("click __copy_code:0"), S("still streaming") },
        };
        Session* app = OpenFor<MarkdownApp>({ 360, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::CodeHeaders = true;
        for (const Case& it : cases)
        {
            MarkdownApp::Load(app, it.Text);
            Do(engine, it.Click, __LINE__);
            CHECK(MarkdownApp::Copied(it.Code));
            CHECK(UI::Markdown::SelectedMarkdown(MarkdownApp::View).Length == 0);
        }

        MarkdownApp::Load(app, S("```\n```\n\n    indented"));
        DO(engine, "assert --type iconButton exists");
        DO(engine, "click __copy_code:0");
        CHECK(MarkdownApp::Copied(S("still streaming")));
        MarkdownApp::ViewMode = UI::Markdown::Mode::Source;
        DO(engine, "step 2");
        DO(engine, "assert __copy_code:0 missing");
        CHECK(MarkdownApp::LooksFresh(app));
        MarkdownApp::ViewMode = UI::Markdown::Mode::ReadOnly;
        DO(engine, "step 2");
        DO(engine, "assert __copy_code:0");
        Close(app);
    }

    void Markdown_CodeHeadersInLongText_FollowResizeAndScroll()
    {
        Session* app = OpenFor<MarkdownApp>({ 360, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::CodeHeaders = true;
        const SChar* code = S("```c\nlast;\n```");
        MarkdownApp::Load(app, code);
        const Physical::Rect shortDoc = QueryBorderBox(engine, S("doc"));
        const Physical::Rect expected = QueryBorderBox(engine, S("__copy_code:0"));
        CHECK(expected.Right < shortDoc.Right && expected.Right > shortDoc.Right - 20);

        UI::Markdown::SetText(MarkdownApp::View, S(""), 0);
        for (u32 i = 0; i < 2500; ++i) UI::Markdown::Append(MarkdownApp::View, S("paragraph\n\n"), 11);
        UI::Markdown::Append(MarkdownApp::View, code, SStr_Length(code));
        DO(engine, "step 2");
        DO(engine, "assert __copy_code:27500 missing");
        CHECK(MarkdownApp::Height(app) > INT16_MAX);
        for (const SChar* resize : { S("resize 360x300 --wait"), S("resize 500x300 --wait"), S("resize 280x340 --wait") })
        {
            Do(engine, resize, __LINE__);
            for (u32 i = 0; i < 10; ++i) DO(engine, "scroll scroll --by 0,10000 --wait");
            const Physical::Rect doc = QueryBorderBox(engine, S("doc"));
            const Physical::Rect button = QueryBorderBox(engine, S("__copy_code:27500"));
            CHECK(doc.Right - button.Right == shortDoc.Right - expected.Right && doc.Bottom - button.Top == shortDoc.Bottom - expected.Top);
            Clipboard::SetText(S("none"), 4);
            DO(engine, "click __copy_code:27500");
            CHECK(MarkdownApp::Copied(S("last;")));
        }
        Close(app);
    }

    void Markdown_CopiedCode_ShowsForAMoment()
    {
        Session* app = OpenFor<MarkdownApp>({ 360, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::CodeHeaders = true;
        MarkdownApp::Load(app, S("```\none\n```\n\n```\ntwo\n```\n\nend"));
        DO(engine, "wait");
        const Physical::Rect window = { 0, 0, 360, 300 };
        DO(engine, "click doc");
        DO(engine, "key tab");
        DO(engine, "wait");
        const SArenaTemp scratch = SArena_BeginScratch();
        const auto differs = [&](const Image::Pixels& before)
        {
            const Image::Pixels now = Host::ReadFrame(app->Host, window, scratch.Arena);
            return memcmp(before.Data, now.Data, now.Stride * now.Height) != 0;
        };
        const Image::Pixels before = Host::ReadFrame(app->Host, window, scratch.Arena);
        DO(engine, "key enter");
        CHECK(MarkdownApp::Copied(S("one")));
        DO(engine, "step 30");
        CHECK(differs(before));
        DO(engine, "step 90");
        CHECK(!differs(before));
        SArena_EndScratch(scratch);
        Close(app);
    }

    void Markdown_CopyMarkdown_CopiesTheSelectedSource()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 400 });
        MarkdownApp::CopyMarkdown = true;
        const SChar* text = S("**bold words** in a\nparagraph with a [link][to]\n\n```c\nint x;\n```\n\n[to]: https://a.example");
        MarkdownApp::Load(app, text);
        DO(app->Engine, "click doc --offset 10,10 --count 2");
        CHECK(MarkdownApp::Copies(app, S("**bold**")));
        DO(app->Engine, "key --action edit.selectAll");
        CHECK(MarkdownApp::Copies(app, text));
        Close(app);
    }

    void Markdown_CodeHighlighter_GetsLanguageAndVisibleCode()
    {
        static UI::Markdown::CodeBlock s_code;
        Session* app = OpenFor<MarkdownApp>({ 300, 200 });
        MarkdownApp::Highlighter = [](void*, const UI::Markdown::CodeBlock& code, UI::TextHighlightSink* sink)
        {
            s_code = code;
            sink->Add({ .Start = code.Visible.Start, .Length = code.Visible.Length, .TextColor = Color(255, 0, 0) });
        };
        const SChar* text = S("text\n~~~ cpp title\n\u2588\u2588\n~~~\nmore");
        MarkdownApp::Load(app, text);
        CHECK(SStr_EqualsCounted(s_code.Language.Data, s_code.Language.Length, S("cpp"), 3));
        CHECK(text[s_code.Start] == 0x2588 && s_code.End == s_code.Start + 2);
        CHECK(s_code.Visible.Start == s_code.Start && s_code.Visible.Length == 2);
        CHECK(s_code.Visible.FirstLine == 2 && s_code.Visible.LastLine == 3);
        const Physical::Rect doc = QueryBorderBox(app->Engine, S("doc"));
        const Color ink = InkAt(app->Engine, doc.Left + 16, (doc.Top + doc.Bottom) / 2);
        CHECK(ink.R > 200 && ink.G < 60);
        Close(app);
    }

    void Markdown_CodeHighlighter_FillsLinesWithinTheBlock()
    {
        static u32 s_indent;
        Session* app = OpenFor<MarkdownApp>({ 300, 200 });
        MarkdownApp::Highlighter = [](void*, const UI::Markdown::CodeBlock& code, UI::TextHighlightSink* sink)
        {
            s_indent = code.Indent;
            sink->Add({ .Start = 0, .Length = UINT32_MAX, .TextColor = Color(255, 0, 0) });
            for (u32 line = 0; line < 9; ++line) sink->AddLineBackground(line, Color(0, 0, 255));
        };
        for (const UI::Markdown::Mode mode : { UI::Markdown::Mode::ReadOnly, UI::Markdown::Mode::Source })
        {
            MarkdownApp::ViewMode = mode;
            MarkdownApp::Load(app, S("\u2588\u2588\n> ```\n> a\n> b\n> ```\n\n\u2588\u2588"));
            CHECK(s_indent == 2);
            const Physical::Rect doc = QueryBorderBox(app->Engine, S("doc"));
            u32 blue = 0;
            for (i32 y = doc.Top; y < doc.Bottom; ++y)
            {
                const Color fill = InkAt(app->Engine, doc.Right - 24, y);
                blue += fill.B > 200 && fill.R < 60;
                const Color text = InkAt(app->Engine, doc.Left + 6, y);
                CHECK(text.R < 200 || text.G > 60);
                CHECK(text.B < 200 || text.R > 60);
            }
            CHECK(blue > 24 && blue < 60);
        }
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

    void Markdown_WysiwygTyping_FormatsBlocksAndInlineInputRules()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 500 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::EditWysiwyg(app, S(""));
        DO(engine, "type \"# Title\"");
        CHECK(MarkdownApp::TextIs(S("# Title")));
        CHECK(UI::Markdown::Active(MarkdownApp::View).Block == UI::Markdown::BlockKind::Heading);
        CHECK(UI::Markdown::Active(MarkdownApp::View).HeadingLevel == 1);

        DO(engine, "key enter");
        DO(engine, "type \"some \"");
        DO(engine, "key --action markdown.bold");
        DO(engine, "type \"bold\"");
        DO(engine, "key --action markdown.bold");
        DO(engine, "type \" text\"");
        CHECK(MarkdownApp::TextIs(S("# Title\n\nsome **bold** text")));

        DO(engine, "key enter");
        DO(engine, "type \"- first\"");
        DO(engine, "key enter");
        DO(engine, "key tab");
        DO(engine, "type \"nested\"");
        CHECK(MarkdownApp::TextIs(S("# Title\n\nsome **bold** text\n\n- first\n  - nested")));
        CHECK(UI::Markdown::Active(MarkdownApp::View).Block == UI::Markdown::BlockKind::BulletList);
        CHECK(UI::Markdown::Active(MarkdownApp::View).ListDepth == 1);

        DO(engine, "key shift+tab");
        CHECK(UI::Markdown::Active(MarkdownApp::View).ListDepth == 0);

        DO(engine, "key --action edit.undo");
        CHECK(UI::Markdown::Active(MarkdownApp::View).ListDepth == 1);
        DO(engine, "key --action edit.redo");
        CHECK(UI::Markdown::Active(MarkdownApp::View).ListDepth == 0);
        CHECK(MarkdownApp::Changes > 0);
        Close(app);
    }

    void Markdown_WysiwygTyping_LeavesTheRestOfTheSource()
    {
        using App = MarkdownApp;
        Session* app = OpenFor<App>({ 400, 500 });
        constexpr const SChar* c_source = S("---\ntitle: Hello\n---\n\nOne\n===\n\nSoft\nwrap[^1]\n\n\n1. a\n1. b\n\n[unused]: u\n\nlast");
        App::EditWysiwyg(app, c_source);
        DO(app->Engine, "key --action edit.moveDocumentEnd");
        DO(app->Engine, "type x");
        CHECK(App::TextIs(S("---\ntitle: Hello\n---\n\nOne\n===\n\nSoft\nwrap[^1]\n\n\n1. a\n1. b\n\n[unused]: u\n\nlastx")));
        DO(app->Engine, "key --action edit.undo");
        CHECK(App::TextIs(c_source));

        App::ViewMode = UI::Markdown::Mode::Source;
        DO(app->Engine, "step 2");
        CHECK(App::TextIs(c_source));
        Close(app);
    }

    void Markdown_WysiwygPointer_ChecksTasksFollowsLinksAndSelects()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::EditWysiwyg(app, S("- [ ] task\n\n[link](https://a.example)"));

        DO(engine, "click doc --offset 12,14");
        CHECK(MarkdownApp::TextIs(S("- [x] task\n\n[link](https://a.example)")));
        DO(engine, "step 60");
        DO(engine, "click doc --offset 12,14");
        CHECK(MarkdownApp::TextIs(S("- [ ] task\n\n[link](https://a.example)")));

        const Opt<Physical::Rect> linkBox = UI::Markdown::OffsetRect(MarkdownApp::View, 6);
        CHECK(linkBox.Set);
        const Physical::Rect docBox = QueryBorderBox(engine, S("doc"));
        const Logical::Point link = UI::ToLogical(Physical::Point{ linkBox->Left - docBox.Left + 2, (linkBox->Top + linkBox->Bottom) / 2 - docBox.Top });
        SChar cmd[96];
        DO(engine, "step 60");
        SStr_Format(cmd, S("hover doc --offset %g,%g"), link.X, link.Y);
        Do(engine, cmd, __LINE__);
        DO(engine, "assert doc hoveredLink == https://a.example");
        SStr_Format(cmd, S("click doc --offset %g,%g"), link.X, link.Y);
        Do(engine, cmd, __LINE__);
        CHECK(MarkdownApp::WasClicked(S("")));
        DO(engine, "step 60");
        SStr_Format(cmd, S("click doc --offset %g,%g --modifiers primary"), link.X, link.Y);
        Do(engine, cmd, __LINE__);
        CHECK(MarkdownApp::WasClicked(S("https://a.example")));

        MarkdownApp::EditWysiwyg(app, S("some **bold** words"));
        DO(engine, "key --action edit.selectAll");
        CHECK(MarkdownApp::Copies(app, S("some **bold** words")));
        Close(app);
    }

    void Markdown_Wysiwyg_LooksLikeTheReader()
    {
        Session* app = OpenFor<MarkdownApp>({ 420, 860 });
        MarkdownApp::CodeHeaders = true;
        MarkdownApp::Loader = MarkdownApp::FindPicture;
        MarkdownApp::Picture = { MarkdownApp::MakePicture(), 40, 20 };
        const SChar* text = S(
            "# Heading `code`\n\n"
            "Some **bold**, *slanted* and ~~struck~~ words with [a link](u) and `code` that wrap onto a second line.\n\n"
            "### Third\n\n"
            "- one\n  - nested\n- two\n\n  > quoted `code`\n  >\n  > again\n\n"
            "1. first\n2. second\n\n"
            "Tasks\n\n"
            "- [ ] open\n- [x] done\n\n"
            "> quote\n>\n> - item\n>\n> ```\n> quoted\n> ```\n\n"
            "```cpp\nint x;\n\nint y;\n```\n\n"
            "---\n\n"
            "![picture](p)\n\n"
            "End");

        const SArenaTemp scratch = SArena_BeginScratch();
        Image::Pixels shots[2] = {};
        for (const UI::Markdown::Mode mode : { UI::Markdown::Mode::ReadOnly, UI::Markdown::Mode::Wysiwyg })
        {
            MarkdownApp::ViewMode = mode;
            MarkdownApp::Load(app, text);
            shots[mode == UI::Markdown::Mode::Wysiwyg] = Host::ReadFrame(app->Host, { 0, 0, 420, 860 }, scratch.Arena);
        }
        CHECK(shots[0].Height && shots[0].Height == shots[1].Height && shots[0].Stride == shots[1].Stride);
        CHECK(memcmp(shots[0].Data, shots[1].Data, (size_t)shots[0].Height * shots[0].Stride) == 0);
        SArena_EndScratch(scratch);
        Close(app);
    }

    void Markdown_WysiwygCodeBlock_EditsLanguageAndCopiesCode()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::CodeHeaders = true;
        MarkdownApp::EditWysiwyg(app, S("```cpp\nint x = 42;\n```"));
        DO(engine, "assert __w_copy_code:1 exists");
        DO(engine, "assert __w_lang:1 exists");

        DO(engine, "click __w_copy_code:1");
        CHECK(MarkdownApp::Copied(S("int x = 42;")));

        DO(engine, "click __w_lang:1");
        DO(engine, "key --action edit.selectAll");
        DO(engine, "type \"rust\"");
        DO(engine, "step 2");
        CHECK(MarkdownApp::TextIs(S("```rust\nint x = 42;\n```")));

        UI::Markdown::Undo(MarkdownApp::View);
        DO(engine, "step 2");
        CHECK(MarkdownApp::TextIs(S("```cpp\nint x = 42;\n```")));
        DO(engine, "assert __w_lang:1 value == cpp");
        Close(app);
    }

    void Markdown_WysiwygTable_EditsCellsAndAddsRows()
    {
        Session* app = OpenFor<MarkdownApp>({ 420, 360 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::EditWysiwyg(app, S("intro"));
        DO(engine, "key --action edit.moveDocumentEnd");
        UI::Markdown::InsertTable(MarkdownApp::View, 2, 2);
        DO(engine, "step 2");
        CHECK(UI::Markdown::Active(MarkdownApp::View).Block == UI::Markdown::BlockKind::Table);

        DO(engine, "type \"Item\"");
        DO(engine, "key tab");
        DO(engine, "type \"Qty\"");
        DO(engine, "key tab");
        DO(engine, "type \"Pen\"");
        DO(engine, "key tab");
        DO(engine, "type \"3\"");
        DO(engine, "key tab");
        DO(engine, "type \"Cup\"");
        UI::Markdown::SetTableColumnAlign(MarkdownApp::View, UI::Markdown::TableAlign::Right);
        DO(engine, "step 2");

        const auto text = UI::Markdown::Text(MarkdownApp::View);
        const auto has = [&](const SChar* needle) { return SStr_ContainsCountedIgnoreCaseAscii(text.Data, text.Length, needle, SStr_Length(needle)); };
        CHECK(has(S("Item")) && has(S("Qty")) && has(S("Pen")) && has(S("Cup")) && has(S("---:")));
        Close(app);
    }

    void Markdown_WysiwygLinkAndImagePopovers_UpdateUrls()
    {
        Session* app = OpenFor<MarkdownApp>({ 420, 360 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::EditWysiwyg(app, S("click here"));
        DO(engine, "key --action edit.selectAll");
        DO(engine, "key --action markdown.link");
        DO(engine, "step 2");
        DO(engine, "assert __w_link_url exists");
        DO(engine, "type __w_link_url \"https://loopui.dev\"");
        DO(engine, "click __w_link_apply");
        DO(engine, "step 2");
        CHECK(MarkdownApp::TextIs(S("[click here](https://loopui.dev)")));

        UI::Markdown::InsertImage(MarkdownApp::View, S("old.png"), S("pic"));
        DO(engine, "step 2");
        UI::Markdown::EditImage(MarkdownApp::View);
        DO(engine, "step 2");
        DO(engine, "assert __w_image_url exists");
        DO(engine, "click __w_image_url");
        DO(engine, "key --action edit.selectAll");
        DO(engine, "type \"new.png\"");
        DO(engine, "click __w_image_alt");
        DO(engine, "key --action edit.selectAll");
        DO(engine, "type \"updated\"");
        DO(engine, "click __w_image_apply");
        DO(engine, "step 2");
        const auto imgText = UI::Markdown::Text(MarkdownApp::View);
        CHECK(SStr_ContainsCountedIgnoreCaseAscii(imgText.Data, imgText.Length, S("![updated](new.png)"), 19));
        Close(app);
    }

    struct MarkdownDialogApp
    {
        static inline UI::Modal::State* Dialog = nullptr;

        static void Initialize(SArena* app, SArena* frame, const SChar* arguments)
        {
            MarkdownApp::Initialize(app, frame, arguments);
            MarkdownApp::ViewMode = UI::Markdown::Mode::Wysiwyg;
            Dialog = UI::Modal::MakeState();
            UI::Modal::Open(Dialog);
        }

        static void Shutdown()
        {
            UI::Modal::ReleaseState(Dialog);
            MarkdownApp::Shutdown();
        }

        static void Build()
        {
            UI::Modal::Begin(S("dialog"), Dialog);
            if (UI::Modal::AcceptsContent(Dialog)) MarkdownApp::Build();
            UI::Modal::End(Dialog);
        }
    };

    void Markdown_WysiwygLinkForm_EscapeReturnsToTheDocument()
    {
        Session* app = OpenFor<MarkdownDialogApp>({ 480, 400 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 60");
        MarkdownApp::EditWysiwyg(app, S("word"));
        DO(engine, "key --action edit.moveDocumentEnd");
        DO(engine, "key --action markdown.link");
        DO(engine, "step 60");
        DO(engine, "assert __w_link_url state.keyboardFocus != none");
        DO(engine, "type \"https://unused.example\"");
        DO(engine, "key escape");
        DO(engine, "step 60");
        DO(engine, "assert __w_link_url missing");
        CHECK(UI::Modal::IsOpen(MarkdownDialogApp::Dialog));
        DO(engine, "type \"s\"");
        CHECK(MarkdownApp::TextIs(S("words")));
        Close(app);
    }

    void Markdown_Html_ShowsAsTextAndSurvivesEdits()
    {
        using App = MarkdownApp;
        Session* app = OpenFor<App>();
        constexpr const SChar* c_html = S("<pre>\n  a\n\n  b\n</pre>\n\nx<br>y");
        App::Load(app, c_html);
        DO(app->Engine, "click doc");
        DO(app->Engine, "key --action edit.selectAll");
        CHECK(App::Copies(app, c_html));

        App::EditWysiwyg(app, c_html);
        DO(app->Engine, "key --action edit.selectAll");
        CHECK(App::Copies(app, c_html));
        DO(app->Engine, "key --action edit.moveDocumentEnd");
        DO(app->Engine, "type *");
        CHECK(App::TextIs(S("<pre>\n  a\n\n  b\n</pre>\n\nx<br>y\\*")));
        DO(app->Engine, "key --action edit.moveDocumentStart");
        CHECK(UI::Markdown::Active(App::View).Block == UI::Markdown::BlockKind::Html);
        DO(app->Engine, "key down");
        DO(app->Engine, "key tab");
        CHECK(App::TextIs(S("<pre>\n    a\n\n  b\n</pre>\n\nx<br>y\\*")));
        CHECK(App::LooksFresh(app));
        Close(app);
    }

    void Markdown_WysiwygKeys_FollowVisualLinesAndClusters()
    {
        Session* app = OpenFor<MarkdownApp>({ 200, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::EditWysiwyg(app, S("first words here wrap onto several visual lines"));
        DO(engine, "key --action edit.moveDocumentEnd");
        DO(engine, "key --action edit.moveLineStart");
        DO(engine, "type \"|\"");
        DO(engine, "key --action edit.moveLineEnd");
        DO(engine, "type \"|\"");
        const auto text = UI::Markdown::Text(MarkdownApp::View);
        u32 start = 0;
        while (start < text.Length && text.Data[start] != u'|') ++start;
        CHECK(start > 0 && start + 2 < text.Length && text.Data[text.Length - 1] == u'|');

        MarkdownApp::EditWysiwyg(app, S("a\U0001F468\u200D\U0001F469b"));
        DO(engine, "key --action edit.moveDocumentEnd");
        DO(engine, "key left");
        DO(engine, "key left");
        DO(engine, "type \"x\"");
        CHECK(MarkdownApp::TextIs(S("ax\U0001F468\u200D\U0001F469b")));
        DO(engine, "key delete");
        CHECK(MarkdownApp::TextIs(S("axb")));
        Close(app);
    }

    struct MarkdownNoClipboardApp : MarkdownApp
    {
        static void Build()
        {
            Runtime::Current()->Headless = true;
            MarkdownApp::Build();
            Runtime::Current()->Headless = false;
        }
    };

    void Markdown_CutWithoutClipboard_KeepsText()
    {
        Session* app = OpenFor<MarkdownNoClipboardApp>();
        using Mode = UI::Markdown::Mode;
        for (const Mode mode : { Mode::Source, Mode::Wysiwyg })
        {
            MarkdownApp::EditWysiwyg(app, S("keep me"));
            MarkdownApp::ViewMode = mode;
            DO(app->Engine, "step 2");
            DO(app->Engine, "click doc");
            DO(app->Engine, "key --action edit.selectAll");
            DO(app->Engine, "key --action edit.cut");
            CHECK(MarkdownApp::TextIs(S("keep me")));
            DO(app->Engine, "key delete");
            CHECK(MarkdownApp::TextIs(S("")));
        }
        Close(app);
    }

    void Markdown_WysiwygTable_PaintsOnlyVisibleRows()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        const SArenaTemp scratch = SArena_BeginScratch();
        SArray<SChar> table = SArray_Make<SChar>(scratch.Arena);
        const auto write = [&](const SChar* text) { while (*text) SArray_Push(&table, *text++); };
        write(S("| name | value |\n| --- | --- |\n"));
        for (u32 i = 0; i < 400; ++i) write(S("| some name | some value |\n"));
        SArray_Push(&table, u'\0');
        MarkdownApp::EditWysiwyg(app, table.Data);
        SArena_EndScratch(scratch);

        DO(engine, "step 60");
        DO(engine, "perf --reset");
        DO(engine, "type \"x\"");
        DO(engine, "step 1");
        DO(engine, "perf draw.instances > 30");
        DO(engine, "perf draw.instances < 3000");
        Close(app);
    }

    void Markdown_Modes_SwitchSeamlesslyAndKeepSelection()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        UI::Markdown::State* view = MarkdownApp::View;
        for (const UI::Markdown::Mode mode : { UI::Markdown::Mode::ReadOnly, UI::Markdown::Mode::Source, UI::Markdown::Mode::Wysiwyg })
        {
            MarkdownApp::ViewMode = mode;
            MarkdownApp::Load(app, S("Some **bold** text"));
            CHECK((UI::Markdown::Editor(view) != nullptr) == (mode == UI::Markdown::Mode::Source));
            UI::Markdown::SelectAll(view);
            const auto shown = UI::Markdown::SelectedText(view);
            const SChar* expectedShown = mode == UI::Markdown::Mode::Source ? S("Some **bold** text") : S("Some bold text");
            const u32 expectedLen = SStr_Length(expectedShown);
            CHECK(shown.Length == expectedLen && memcmp(shown.Data, expectedShown, expectedLen * sizeof(SChar)) == 0);
            CHECK(SStr_Compare(UI::Markdown::SelectedMarkdown(view).Data, S("Some **bold** text")) == 0);
            DO(app->Engine, "step 1");
            CHECK(MarkdownApp::Copies(app, mode == UI::Markdown::Mode::ReadOnly ? S("Some bold text") : S("Some **bold** text")));

            UI::Markdown::ClearSelection(view);
            CHECK(UI::Markdown::SelectedText(view).Length == 0 && UI::Markdown::SelectedMarkdown(view).Length == 0);
        }

        MarkdownApp::EditWysiwyg(app, S("# one"));
        DO(app->Engine, "key --action edit.moveDocumentEnd");
        DO(app->Engine, "type \"s\"");
        CHECK(MarkdownApp::TextIs(S("# ones")));

        MarkdownApp::ViewMode = UI::Markdown::Mode::ReadOnly;
        DO(app->Engine, "step 2");
        DO(app->Engine, "assert doc text == '# ones'");

        MarkdownApp::ViewMode = UI::Markdown::Mode::Source;
        DO(app->Engine, "step 2");
        CHECK(MarkdownApp::TextIs(S("# ones")));

        MarkdownApp::ViewMode = UI::Markdown::Mode::Wysiwyg;
        DO(app->Engine, "step 2");
        CHECK(MarkdownApp::TextIs(S("# ones")));
        Close(app);
    }

    void Markdown_SourceMode_FormatCommandsAndUndoWork()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        MarkdownApp::EditSource(app, S("some wo|rd"));
        DO(app->Engine, "key --action markdown.bold");
        DO(app->Engine, "step 1");
        CHECK(MarkdownApp::TextIs(S("some **word**")));
        DO(app->Engine, "key --action markdown.heading2");
        DO(app->Engine, "step 1");
        CHECK(MarkdownApp::TextIs(S("## some **word**")));
        UI::Markdown::SetHeading(MarkdownApp::View, 0);
        DO(app->Engine, "step 1");
        CHECK(MarkdownApp::TextIs(S("some **word**")));
        UI::Markdown::Undo(MarkdownApp::View);
        DO(app->Engine, "step 1");
        CHECK(MarkdownApp::TextIs(S("## some **word**")));

        const auto toggles = [&](const SChar* source, UI::Markdown::Format format, const SChar* expected)
        {
            MarkdownApp::EditSource(app, source);
            const SArenaTemp scratch = SArena_BeginScratch();
            const auto text = UI::Markdown::Text(MarkdownApp::View);
            const SChar* before = SArena_PushCopy(scratch.Arena, text.Data, text.Length + 1);
            UI::Markdown::ToggleFormat(MarkdownApp::View, format);
            DO(app->Engine, "step 1");
            const bool toggled = MarkdownApp::TextIs(expected);
            DO(app->Engine, "key --action edit.undo");
            DO(app->Engine, "step 1");
            const bool undone = MarkdownApp::TextIs(before);
            SArena_EndScratch(scratch);
            return toggled && undone;
        };
        CHECK(toggles(S("a **bo|ld** b"), UI::Markdown::Format::Italic, S("a ***bold*** b")));
        CHECK(toggles(S("a ***bo|ld*** b"), UI::Markdown::Format::Italic, S("a **bold** b")));
        CHECK(toggles(S("a ***bo|ld*** b"), UI::Markdown::Format::Bold, S("a *bold* b")));
        CHECK(toggles(S("a *bo|ld* b"), UI::Markdown::Format::Bold, S("a ***bold*** b")));
        CHECK(toggles(S("a *bo|ld* b"), UI::Markdown::Format::Italic, S("a bold b")));
        CHECK(toggles(S("a ~bo|ld~ b"), UI::Markdown::Format::Strikethrough, S("a ~~~bold~~~ b")));
        Close(app);
    }

    void Markdown_TypeInLongDocument_LaysOutOnlyTheLine()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        const SArenaTemp scratch = SArena_BeginScratch();
        const u32 sample = SStr_Length(MarkdownApp::c_sample);
        SChar* text = SArena_PushArray<SChar>(scratch.Arena, sample * 100 + 1);
        for (u32 i = 0; i < 100; ++i) memcpy(text + i * sample, MarkdownApp::c_sample, sample * sizeof(SChar));
        text[sample * 100] = 0;
        MarkdownApp::EditSourceAt(app, text, 8);
        DO(app->Engine, "perf --reset");
        for (u32 i = 0; i < 20; ++i) DO(app->Engine, "type a");
        DO(app->Engine, "perf text.markdownLines <= 120");
        DO(app->Engine, "perf text.paragraphs <= 200");
        DO(app->Engine, "perf text.shaped <= 200");
        SArena_EndScratch(scratch);
        Close(app);
    }

    void Markdown_WysiwygLongDocument_VirtualizesLayoutAndTyping()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        const SArenaTemp scratch = SArena_BeginScratch();
        SArray<SChar> buf = SArray_Make<SChar>(scratch.Arena, 16384);
        const SChar* para = S("Paragraph text with **bold** and *italic* words.\n\n");
        const u32 paraLen = SStr_Length(para);
        for (u32 i = 0; i < 400; ++i)
            for (u32 j = 0; j < paraLen; ++j) SArray_Push(&buf, para[j]);
        SArray_Push(&buf, (SChar)0);
        MarkdownApp::EditWysiwyg(app, buf.Data);
        DO(app->Engine, "perf --reset");
        for (u32 i = 0; i < 10; ++i) DO(app->Engine, "type x");
        DO(app->Engine, "perf text.shaped <= 300");
        SArena_EndScratch(scratch);
        Close(app);
    }

    void Markdown_TableCells_SelectCopyAndLink()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::Load(app, S("| Name | Link |\n|---|:-:|\n| one \\| two | [there and back again](https://t.example) |\n| `a\\|b` | c |"));
        DO(engine, "click doc");
        DO(engine, "key --action edit.selectAll");
        CHECK(MarkdownApp::Copies(app, S("Name\tLink\none | two\tthere and back again\na|b\tc")));

        const u64 row = QueryBorderDim(engine, S("doc"), S("height")) / 3;
        const auto at = [&](const SChar* command, u64 x, u64 line)
        {
            SChar text[96];
            SStr_Format(text, command, x, row * line + row / 2);
            Do(engine, text, __LINE__);
        };
        at(S("click doc --count 2 --offset %llu,%llu"), 8, 1);
        CHECK(MarkdownApp::Copies(app, S("one")));
        at(S("click doc --offset %llu,%llu"), 140, 1);
        CHECK(MarkdownApp::WasClicked(S("https://t.example")));
        at(S("hover doc --offset %llu,%llu"), 8, 1);
        DO(engine, "assert doc hoveredLink == null");
        DO(engine, "step 60");
        at(S("drag doc --offset %llu,%llu --by 0,40"), 1, 1);
        CHECK(MarkdownApp::Copies(app, S("one | two\tthere and back again\n")));
        Close(app);
    }

    void Markdown_WideTable_WrapsCellsToFit()
    {
        Session* app = OpenFor<MarkdownApp>({ 600, 400 });
        MarkdownApp::Load(app, S("a | b\n-|-\n1 | a cell with enough words to need several rows once the window is narrow"));
        const i32 wide = MarkdownApp::Height(app);
        DO(app->Engine, "resize 200x400");
        DO(app->Engine, "step 2");
        const i32 narrow = MarkdownApp::Height(app);
        CHECK(narrow > wide + 30);
        DO(app->Engine, "resize 600x400");
        DO(app->Engine, "step 2");
        CHECK(MarkdownApp::Height(app) == wide);
        Close(app);
    }

    void Markdown_StreamIntoLongTable_LaysOutOnlyTheLastRow()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        UI::Markdown::Append(MarkdownApp::View, S("a | b\n-|-\n"), 10);
        for (u32 i = 0; i < 300; ++i) UI::Markdown::Append(MarkdownApp::View, S("one | *two*\n"), 12);
        DO(app->Engine, "step 2");
        DO(app->Engine, "perf --reset");
        for (u32 i = 0; i < 20; ++i)
        {
            UI::Markdown::Append(MarkdownApp::View, S("x | word\n"), 9);
            DO(app->Engine, "step 1");
        }
        DO(app->Engine, "perf text.markdownLines <= 60");
        DO(app->Engine, "perf text.paragraphs <= 80");
        DO(app->Engine, "perf text.shaped <= 80");
        UI::Markdown::Finish(MarkdownApp::View);
        DO(app->Engine, "step 1");
        CHECK(MarkdownApp::LooksFresh(app));
        Close(app);
    }

    void Markdown_LateImage_KeepsReservedSpace()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        MarkdownApp::Loader = MarkdownApp::FindPicture;
        MarkdownApp::Load(app, S("![a cat](cat.png)\n\nend"));
        const i32 unknown = MarkdownApp::Height(app);

        MarkdownApp::Picture = { .Width = 100, .Height = 80 };
        DO(app->Engine, "step 2");
        const i32 reserved = MarkdownApp::Height(app);
        CHECK(reserved > unknown + 50);

        MarkdownApp::Picture.Handle = MarkdownApp::MakePicture();
        DO(app->Engine, "step 2");
        CHECK(MarkdownApp::Height(app) == reserved);
        const Physical::Rect doc = QueryBorderBox(app->Engine, S("doc"));
        const Color ink = InkAt(app->Engine, doc.Left + 90, doc.Top + 70);
        CHECK(ink.R > 200 && ink.B < 60);
        const u32 requests = MarkdownApp::Requests;
        DO(app->Engine, "step 3");
        CHECK(MarkdownApp::Requests == requests);
        CHECK(MarkdownApp::LooksFresh(app));

        MarkdownApp::Picture.Width = MarkdownApp::Picture.Height = 0;
        MarkdownApp::Load(app, S("[![a cat](small.png)](https://cat.example)\n\nend"));
        CHECK(MarkdownApp::Height(app) < reserved - 50);
        DO(app->Engine, "click doc --offset 20,10");
        CHECK(MarkdownApp::WasClicked(S("https://cat.example")));
        Close(app);
    }

    void Markdown_WysiwygLateImage_MovesTheTextBelow()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 400 });
        MarkdownApp::Loader = MarkdownApp::FindPicture;
        MarkdownApp::EditWysiwyg(app, S("![a cat](cat.png)\n\nend"));
        const auto below = [] { return UI::Markdown::OffsetRect(MarkdownApp::View, UI::Markdown::Text(MarkdownApp::View).Length)->Top; };
        const i32 unknown = below();

        MarkdownApp::Picture = { .Width = 100, .Height = 240 };
        DO(app->Engine, "step 2");
        CHECK(below() == unknown + 80);

        MarkdownApp::Picture.Handle = MarkdownApp::MakePicture();
        DO(app->Engine, "step 2");
        CHECK(MarkdownApp::LooksFresh(app));
        Close(app);
    }

    void Markdown_StreamedImage_IsRequestedOnceComplete()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        MarkdownApp::Loader = MarkdownApp::FindPicture;
        MarkdownApp::Picture.Handle = MarkdownApp::MakePicture();
        const SChar* text = S("![a](https://a.example/cat.png)\n\nend");
        for (const SChar* at = text; *at; ++at)
        {
            UI::Markdown::Append(MarkdownApp::View, at, 1);
            DO(app->Engine, "step 1");
        }
        CHECK(MarkdownApp::Requests == 1);
        CHECK(SStr_Compare(MarkdownApp::Requested, S("https://a.example/cat.png")) == 0);
        Close(app);
    }

    void Markdown_Images_ReportClicksWithoutBreakingLinks()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::Loader = MarkdownApp::FindPicture;
        MarkdownApp::Picture = { .Handle = MarkdownApp::MakePicture(), .Width = 100, .Height = 80 };
        MarkdownApp::Load(app, S("![a cat](https://img.example/cat.png)\n\nend"));

        DO(engine, "hover doc --offset 40,40");
        DO(engine, "assert doc hoveredImage == https://img.example/cat.png");
        DO(engine, "assert doc hoveredLink == null");
        DO(engine, "click doc --offset 40,40");
        CHECK(MarkdownApp::WasImageClicked(S("https://img.example/cat.png")));
        CHECK(MarkdownApp::WasClicked(S("")));

        DO(engine, "drag doc --offset 10,40 --by 70,0");
        CHECK(MarkdownApp::WasImageClicked(S("")));

        MarkdownApp::Load(app, S("[![a cat](https://img.example/cat.png)](https://link.example)\n\nend"));
        DO(engine, "hover doc --offset 40,40");
        DO(engine, "assert doc hoveredLink == https://link.example");
        DO(engine, "assert doc hoveredImage == null");
        DO(engine, "click doc --offset 40,40");
        CHECK(MarkdownApp::WasClicked(S("https://link.example")));
        CHECK(MarkdownApp::WasImageClicked(S("")));

        MarkdownApp::Picture = {};
        MarkdownApp::Load(app, S("![missing cat](https://img.example/missing.png) and [![linked](https://img.example/in.png)](https://out.example)"));
        DO(engine, "click doc --offset 20,10");
        CHECK(MarkdownApp::WasImageClicked(S("https://img.example/missing.png")));
        CHECK(MarkdownApp::WasClicked(S("")));

        MarkdownApp::Picture = { .Handle = MarkdownApp::MakePicture(), .Width = 100, .Height = 80 };
        MarkdownApp::EditWysiwyg(app, S("top\n\n![a cat](https://img.example/edit.png)\n\nend"));
        DO(engine, "click doc --offset 40,60");
        CHECK(MarkdownApp::WasImageClicked(S("")));
        DO(engine, "step 60");
        DO(engine, "click doc --offset 40,60 --modifiers primary");
        CHECK(MarkdownApp::WasImageClicked(S("https://img.example/edit.png")));
        Close(app);
    }

    void Markdown_CodeFontSize_ScalesBlocksAndInlineCode()
    {
        Session* app = OpenFor<MarkdownApp>({ 360, 400 });
        MarkdownApp::Load(app, S(
            "# Heading `code`\n\n"
            "Inline `snippet` here.\n\n"
            "```\n"
            "alpha beta gamma delta epsilon zeta eta theta iota kappa\n"
            "one two three four five six seven eight nine ten eleven\n"
            "```\n\n"
            "| `a` | `b` |\n|---|---|\n| `1` | `2` |"));
        const i32 defaultHeight = MarkdownApp::Height(app);

        MarkdownApp::CodeFontSize = 28;
        DO(app->Engine, "step 2");
        const i32 largeHeight = MarkdownApp::Height(app);
        CHECK(largeHeight > defaultHeight + 30);
        CHECK(MarkdownApp::LooksFresh(app));

        MarkdownApp::CodeFontSize = 8;
        DO(app->Engine, "step 2");
        const i32 smallHeight = MarkdownApp::Height(app);
        CHECK(smallHeight < defaultHeight - 10);
        CHECK(MarkdownApp::LooksFresh(app));
        Close(app);
    }

    void Markdown_Highlights_PaintProseCodeAndTablesInEitherMode()
    {
        static u64 s_revision = 0;
        static u32 s_textLength = 0;
        s_revision = 0;
        s_textLength = 0;
        Session* app = OpenFor<MarkdownApp>({ 360, 300 });
        MarkdownApp::Highlighter = [](void*, const UI::Markdown::CodeBlock& code, UI::TextHighlightSink* sink)
        {
            sink->Add({ .Start = code.Visible.Start, .Length = code.Visible.Length, .TextColor = Color(255, 0, 0) });
        };
        MarkdownApp::TextHighlights = [](void*, const UI::TextVisibleRange& range, UI::TextHighlightSink* sink)
        {
            s_revision = range.Revision;
            s_textLength = range.TextLength;
            for (u32 i = 0; i + 2 <= range.TextLength; ++i)
                if (range.Text[i] == 0x2588 && range.Text[i + 1] == 0x2588)
                    sink->Add({ .Start = i, .Length = 2, .TextColor = Color(0, 220, 0), .BackgroundColor = Color(0, 0, 220) });
        };
        const SChar* text = S("\u2588\u2588 prose\n\n```\n\u2588\u2588\n```\n\n| h |\n|---|\n| \u2588\u2588 |");
        for (const UI::Markdown::Mode mode : { UI::Markdown::Mode::ReadOnly, UI::Markdown::Mode::Source })
        {
            MarkdownApp::ViewMode = mode;
            MarkdownApp::Load(app, text);
            CHECK(s_textLength == SStr_Length(text));
            const Physical::Rect doc = QueryBorderBox(app->Engine, S("doc"));
            const SArenaTemp scratch = SArena_BeginScratch();
            const Image::Pixels pixels = Host::ReadFrame(app->Host, { doc.Left, doc.Top, doc.Left + 80, doc.Bottom }, scratch.Arena);
            u32 greenBands = 0;
            bool inGreen = false;
            for (u32 y = 0; y < pixels.Height; ++y)
            {
                bool rowGreen = false;
                const u8* row = pixels.Data + y * pixels.Stride;
                for (u32 x = 0; x < pixels.Width; ++x)
                {
                    const u8* p = row + x * 4;
                    if (p[1] > 160 && p[0] < 80) rowGreen = true;
                }
                if (rowGreen && !inGreen) ++greenBands;
                inGreen = rowGreen;
            }
            SArena_EndScratch(scratch);
            CHECK(greenBands >= 3);
        }
        const u64 before = s_revision;
        MarkdownApp::ViewMode = UI::Markdown::Mode::ReadOnly;
        MarkdownApp::Load(app, S("\u2588\u2588 changed"));
        CHECK(s_revision != before);
        Close(app);
    }

    void Markdown_ScrollToOffset_RevealsOffsetWithAlignment()
    {
        Session* app = OpenFor<MarkdownApp>({ 360, 200 });
        SChar body[4096] = {};
        u32 target = 0;
        u32 second = 0;
        for (u32 i = 0; i < 40; ++i)
        {
            if (i == 20) target = SStr_Length(body);
            if (i == 32) second = SStr_Length(body);
            SChar line[48];
            SStr_Format(line, S("## Section %u\nParagraph text for section %u.\n\n"), i, i);
            SStr_Append(body, line);
        }
        const u32 bodyLen = SStr_Length(body);
        const auto view = [&] { return QueryBorderBox(app->Engine, S("scroll")); };

        UI::Markdown::SetText(MarkdownApp::View, body, bodyLen);
        UI::Markdown::ScrollToOffset(MarkdownApp::View, target, UI::ScrollAlignment::Start);
        DO(app->Engine, "step 3");
        const Physical::Rect v = view();
        const Opt<Physical::Rect> atStart = UI::Markdown::OffsetRect(MarkdownApp::View, target);
        CHECK(atStart && abs(atStart->Top - (v.Top + 8)) <= 4);

        UI::Markdown::ScrollToOffset(MarkdownApp::View, target, UI::ScrollAlignment::Center);
        DO(app->Engine, "step 2");
        const Opt<Physical::Rect> atCenter = UI::Markdown::OffsetRect(MarkdownApp::View, target);
        const i32 mid = (v.Top + v.Bottom) / 2;
        CHECK(atCenter && abs((atCenter->Top + atCenter->Bottom) / 2 - mid) <= 12);

        UI::Markdown::ScrollToOffset(MarkdownApp::View, target, UI::ScrollAlignment::End);
        DO(app->Engine, "step 2");
        const Opt<Physical::Rect> atEnd = UI::Markdown::OffsetRect(MarkdownApp::View, target);
        CHECK(atEnd && abs(atEnd->Bottom - (v.Bottom - 8)) <= 6);

        UI::Markdown::ScrollToOffset(MarkdownApp::View, second, UI::ScrollAlignment::Nearest);
        DO(app->Engine, "step 2");
        const Opt<Physical::Rect> atNearest = UI::Markdown::OffsetRect(MarkdownApp::View, second);
        CHECK(atNearest && atNearest->Top >= v.Top && atNearest->Bottom <= v.Bottom);

        MarkdownApp::ViewMode = UI::Markdown::Mode::Source;
        UI::Markdown::SetText(MarkdownApp::View, S("Short"), 5);
        DO(app->Engine, "step 2");
        UI::Markdown::SetText(MarkdownApp::View, body, bodyLen);
        UI::Markdown::ScrollToOffset(MarkdownApp::View, target, UI::ScrollAlignment::Start);
        DO(app->Engine, "step 3");
        const Opt<Physical::Rect> editAtStart = UI::Markdown::OffsetRect(MarkdownApp::View, target);
        CHECK(editAtStart && editAtStart->Top >= v.Top && editAtStart->Top <= v.Top + 24);

        UI::Markdown::ScrollToOffset(MarkdownApp::View, second, UI::ScrollAlignment::Center);
        DO(app->Engine, "step 2");
        const Opt<Physical::Rect> editAtCenter = UI::Markdown::OffsetRect(MarkdownApp::View, second);
        CHECK(editAtCenter && abs((editAtCenter->Top + editAtCenter->Bottom) / 2 - mid) <= 16);

        Close(app);
    }

    struct WysiwygScrollApp
    {
        static inline UI::Markdown::State* View = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*) { View = UI::Markdown::MakeState(); }
        static void Shutdown() { UI::Markdown::ReleaseState(View); }

        static void Build()
        {
            UI::BeginContainer(S("page"), UI::ElementOptions{}.Column().Width(UI::SizeFill()).Height(UI::SizeFill())
                .Overflow(UI::Overflow::Scroll).Padding(8).Gap(12));
            UI::Markdown::Build(S("doc"), View, UI::Markdown::Options{}.Mode(UI::Markdown::Mode::Wysiwyg)
                .Width(UI::SizeFill()).Height(UI::SizePixels(180)).FlexShrink(0));
            UI::MakeElement(S("tail"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(400)).FlexShrink(0));
            UI::EndContainer();
        }
    };

    void Markdown_WysiwygWheel_ScrollsContentAndChainsAtEnds()
    {
        Session* app = OpenFor<WysiwygScrollApp>({ 360, 260 });
        Automation::Engine* engine = app->Engine;

        SChar body[4096] = {};
        for (u32 i = 0; i < 30; ++i)
        {
            SChar line[64];
            SStr_Format(line, S("Paragraph %u with enough text to scroll.\n\n"), i);
            SStr_Append(body, line);
        }
        UI::Markdown::SetText(WysiwygScrollApp::View, body, SStr_Length(body));
        DO(engine, "step 3");

        const Opt<Physical::Rect> start0 = UI::Markdown::OffsetRect(WysiwygScrollApp::View, 0);
        CHECK(start0.Set);
        DO(engine, "assert __md_canvas layout.overflow == scroll");
        DO(engine, "assert page scroll.y == 0");

        DO(engine, "scroll doc --by 0,120 --wait");
        const Opt<Physical::Rect> afterDown = UI::Markdown::OffsetRect(WysiwygScrollApp::View, 0);
        CHECK(afterDown && afterDown->Top < start0->Top - 40);
        DO(engine, "assert page scroll.y == 0");

        DO(engine, "scroll doc --by 0,-120 --wait");
        const Opt<Physical::Rect> afterUp = UI::Markdown::OffsetRect(WysiwygScrollApp::View, 0);
        CHECK(afterUp && abs(afterUp->Top - start0->Top) <= 2);
        DO(engine, "assert page scroll.y == 0");

        DO(engine, "scroll doc --by 0,5000 --wait");
        DO(engine, "assert page scroll.y == 0");
        DO(engine, "scroll doc --by 0,120 --wait");
        DO(engine, "assert page scroll.y == 120");

        UI::Markdown::SetText(WysiwygScrollApp::View, S("Short line"), 10);
        DO(engine, "scroll page --by 0,-5000 --wait");
        DO(engine, "assert page scroll.y == 0");
        DO(engine, "assert __md_canvas layout.overflow == hidden");
        DO(engine, "scroll page --by 0,120 --wait");
        DO(engine, "assert page scroll.y == 120");
        Close(app);
    }

    void Markdown_WysiwygScrollUp_MovesTextByTheScrolledDistance()
    {
        using App = WysiwygScrollApp;
        Session* app = OpenFor<App>({ 360, 260 });
        SChar body[4096] = {};
        for (u32 i = 0; i < 40; ++i) SStr_Append(body, S("```\na\nb\nc\nd\ne\nf\n```\n\n# A long heading that wraps\n\n"));
        const u32 length = SStr_Length(body);
        UI::Markdown::SetText(App::View, body, length);
        DO(app->Engine, "step 2");
        UI::Markdown::ScrollToOffset(App::View, length, UI::ScrollAlignment::End);
        DO(app->Engine, "step 3");

        i32 top = UI::Markdown::OffsetRect(App::View, length)->Top;
        for (u32 i = 0; i < 20; ++i)
        {
            DO(app->Engine, "scroll doc --by 0,-100 --wait");
            const i32 moved = UI::Markdown::OffsetRect(App::View, length)->Top;
            CHECK(abs(moved - top - 100) <= 1);
            top = moved;
        }

        DO(app->Engine, "scroll doc --by 0,-10000 --wait");
        CHECK(UI::Markdown::OffsetRect(App::View, 0)->Top >= QueryBorderBox(app->Engine, S("doc")).Top);
        Close(app);
    }

    void Markdown_WysiwygScaleChange_KeepsTextInPlace()
    {
        using App = WysiwygScrollApp;
        Session* app = OpenFor<App>({ 360, 260 });
        SChar body[4096] = {};
        for (u32 i = 0; i < 40; ++i) SStr_Append(body, S("# A long heading that wraps\n\nA line of text\n\n"));
        const u32 middle = SStr_Length(body) / 2;
        UI::Markdown::SetText(App::View, body, SStr_Length(body));
        DO(app->Engine, "step 2");
        UI::Markdown::ScrollToOffset(App::View, middle, UI::ScrollAlignment::Start);
        DO(app->Engine, "wait");
        const f32 top = UI::ToLogical((f32)UI::Markdown::OffsetRect(App::View, middle)->Top);
        for (const SChar* prefer : { S("prefer scale 2 --wait"), S("prefer scale 1 --wait") })
        {
            Do(app->Engine, prefer, __LINE__);
            CHECK(fabsf(UI::ToLogical((f32)UI::Markdown::OffsetRect(App::View, middle)->Top) - top) <= 4.0f);
        }
        Close(app);
    }

    void Markdown_WysiwygTableEdits_KeepLayoutMemoryBounded()
    {
        using App = MarkdownApp;
        Session* app = OpenFor<App>();
        const auto layoutBytes = []()
        {
            size_t bytes = 0;
            SArena_ForEachLive([](const SArenaStats& stats, void* total)
            {
                if (stats.Name && strcmp(stats.Name, "wysiwyg layout") == 0) *(size_t*)total += stats.Used;
            }, &bytes);
            return bytes;
        };
        SChar table[4096] = S("|a|b|c|d|e|f|g|h|\n|-|-|-|-|-|-|-|-|\n");
        for (u32 i = 0; i < 60; ++i) SStr_Append(table, S("|1|2|3|4|5|6|7|8|\n"));
        App::EditWysiwyg(app, table);
        const size_t before = layoutBytes();
        for (u32 i = 0; i < 40; ++i) DO(app->Engine, "type x");
        CHECK(before && layoutBytes() < before * 2 + 80 * 1024);
        CHECK(App::LooksFresh(app));
        Close(app);
    }

    void Markdown_WysiwygUndoAfterCacheEviction_RendersSafely()
    {
        Session* app = OpenFor<MarkdownApp>();
        Automation::Engine* engine = app->Engine;
        MarkdownApp::ViewMode = UI::Markdown::Mode::Wysiwyg;
        const SChar* initial = S("First paragraph with enough text to wrap across multiple lines inside the editor viewport.\n\nSecond paragraph.");
        UI::Markdown::SetText(MarkdownApp::View, initial, SStr_Length(initial));
        DO(engine, "step 2");
        DO(engine, "click doc --offset 40,20");
        for (u32 i = 0; i < 6; ++i)
        {
            DO(engine, "key enter");
            DO(engine, "step 1");
        }
        DO(engine, "step 130");
        for (u32 i = 0; i < 6; ++i)
        {
            DO(engine, "key --action edit.undo");
            DO(engine, "step 1");
        }
        DO(engine, "step 2");
        const UI::TextEditor::TextView md = UI::Markdown::Text(MarkdownApp::View);
        CHECK(SStr_Compare(md.Data, initial) == 0);
        Close(app);
    }

    struct MarkdownPagesApp
    {
        static inline UI::Markdown::State* Pages[80] = {};
        static inline u32 Page = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Page = 0;
            for (u32 i = 0; i < LoopUI::ArrayCount(Pages); ++i)
            {
                SChar text[64];
                Pages[i] = UI::Markdown::MakeState();
                UI::Markdown::SetText(Pages[i], text, SStr_Format(text, S("# Page %u\n\nSome **bold**\ntext"), i));
            }
        }
        static void Shutdown()
        {
            for (UI::Markdown::State* page : Pages) UI::Markdown::ReleaseState(page);
        }
        static void Build() { UI::Markdown::Build(S("doc"), Pages[Page], UI::Markdown::Options{}.Mode(UI::Markdown::Mode::ReadOnly)); }

        static void Read(Session* app, u32 first, u32 end)
        {
            for (Page = first; Page < end; ++Page) DO(app->Engine, "step 1");
            Page = end - 1;
        }
    };

    void Markdown_ManyDocumentsRead_KeepsOnlyTheTextOfOlderOnes()
    {
        using App = MarkdownPagesApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "click doc");
        DO(app->Engine, "key --action edit.selectAll");
        App::Read(app, 0, 40);
        const u32 before = SArena_LiveCount();
        App::Read(app, 40, 80);
        CHECK(SArena_LiveCount() <= before + 4);

        CHECK(SStr_Compare(UI::Markdown::SelectedMarkdown(App::Pages[0]).Data, S("# Page 0\n\nSome **bold**\ntext")) == 0);
        UI::Markdown::Append(App::Pages[0], S(" and *more*"), 11);
        App::Read(app, 0, 1);
        CHECK(MarkdownApp::Copies(app, S("Page 0\n\nSome bold text")));
        DO(app->Engine, "key --action edit.selectAll");
        CHECK(MarkdownApp::Copies(app, S("Page 0\n\nSome bold text and more")));
        Close(app);
    }
}
