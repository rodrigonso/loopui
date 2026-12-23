#include "tests/ui/support.h"
#include "loopui/runtime/clipboard.h"
#include "loopui/ui/components/controls/markdown.h"
#include "loopui/ui/components/controls/text_editor.h"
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
        static inline bool CopyMarkdown = false;
        static inline bool CodeHeaders = false;
        static inline UI::Markdown::Actions Actions = {};
        static inline SChar Clicked[128] = {};
        static inline bool Editing = false;
        static inline bool ShowMarkers = false;
        static inline u32 Changes = 0;
        static inline UI::Markdown::ImageLoader Loader = nullptr;
        static inline UI::Markdown::ImageSource Picture = {};
        static inline SChar Requested[128] = {};
        static inline u32 Requests = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            View = UI::Markdown::MakeState();
            Highlighter = nullptr;
            CopyMarkdown = false;
            CodeHeaders = false;
            Actions = UI::Markdown::RegisterActions();
            Clicked[0] = 0;
            Editing = false;
            ShowMarkers = false;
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
            UI::BeginContainer(S("scroll"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(8)
                .Overflow(Editing ? UI::Overflow::Visible : UI::Overflow::Scroll));
            const UI::Markdown::Result result = UI::Markdown::Build(S("doc"), View,
                UI::Markdown::Options{}.ReadOnly(!Editing).CopyMarkdown(CopyMarkdown).CodeHeaders(CodeHeaders).ShowMarkers(ShowMarkers).CodeHighlights(Highlighter).Images(Loader).Shortcuts(Actions).Bare());
            Changes += result.Changed;
            if (result.ClickedUrl) SStr_Format(Clicked, S("%ls"), result.ClickedUrl);
            UI::EndContainer();
        }

        static void Load(Session* app, const SChar* text)
        {
            UI::Markdown::SetText(View, text, SStr_Length(text));
            DO(app->Engine, "step 2");
        }

        static void EditAt(Session* app, const SChar* text, u32 caret)
        {
            Editing = true;
            UI::Markdown::SetText(View, text, SStr_Length(text));
            DO(app->Engine, "step 1");
            UI::TextEditor::SelectRange(UI::Markdown::Editor(View), caret, caret);
            DO(app->Engine, "step 2");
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

        static void Edit(Session* app, const SChar* marked)
        {
            const SArenaTemp scratch = SArena_BeginScratch();
            SChar* text = SArena_PushArray<SChar>(scratch.Arena, SStr_Length(marked) + 1);
            u32 length = 0;
            u32 caret = 0;
            for (const SChar* at = marked; *at; ++at)
                if (*at == u'|') caret = length;
                else text[length++] = *at;
            EditAt(app, text, caret);
            SArena_EndScratch(scratch);
        }

        static bool Shows(const SChar* marked)
        {
            const auto text = UI::Markdown::Text(View);
            const u32 caret = UI::TextEditor::Selection(UI::Markdown::Editor(View)).End;
            const u32 length = SStr_Length(marked);
            if (length != text.Length + 1 || marked[caret] != u'|') return false;
            return memcmp(marked, text.Data, caret * sizeof(SChar)) == 0
                && memcmp(marked + caret + 1, text.Data + caret, (text.Length - caret) * sizeof(SChar)) == 0;
        }

        static bool Selects(u32 start, u32 end)
        {
            const auto selection = UI::TextEditor::Selection(UI::Markdown::Editor(View));
            return selection.Start == start && selection.End == end;
        }

        static i32 Height(Session* app)
        {
            const Rect32 doc = QueryBorderBox(app->Engine, S("doc"));
            return doc.Bottom - doc.Top;
        }

        static Rect32 Caret(u32 offset) { return UI::TextEditor::CaretRect(UI::Markdown::Editor(View), offset).Or(Rect32{}); }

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
            if (Editing)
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
        MarkdownApp::Editing = true;
        DO(engine, "step 2");
        DO(engine, "assert __copy_code:0 missing");
        CHECK(MarkdownApp::LooksFresh(app));
        MarkdownApp::Editing = false;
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
        const Rect32 shortDoc = QueryBorderBox(engine, S("doc"));
        const Rect32 expected = QueryBorderBox(engine, S("__copy_code:0"));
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
            const Rect32 doc = QueryBorderBox(engine, S("doc"));
            const Rect32 button = QueryBorderBox(engine, S("__copy_code:27500"));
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
        const Rect32 window = { 0, 0, 360, 300 };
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
        MarkdownApp::ShowMarkers = true;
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
        const Rect32 doc = QueryBorderBox(app->Engine, S("doc"));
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
        for (const bool editing : { false, true })
        {
            MarkdownApp::Editing = editing;
            MarkdownApp::Load(app, S("\u2588\u2588\n> ```\n> a\n> b\n> ```\n\n\u2588\u2588"));
            CHECK(s_indent == 2);
            const Rect32 doc = QueryBorderBox(app->Engine, S("doc"));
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

    void Markdown_TypedText_LooksLikeTextSetAtOnce()
    {
        Session* app = OpenFor<MarkdownApp>({ 360, 900 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::Edit(app, S("|"));
        DO(engine, "type \"# A *title*\\nSome **text**\\n\\n1. one\\n\"");
        DO(engine, "key tab");
        DO(engine, "type \"a\\n\\n\\n```\\ncode\\n```\\nend\"");
        CHECK(MarkdownApp::Shows(S("# A *title*\nSome **text**\n\n1. one\n   1. a\n\n```\ncode\n```\nend|")));
        DO(engine, "key arrow-up");
        DO(engine, "key --action edit.deleteWordPrevious");
        CHECK(MarkdownApp::LooksFresh(app));
        DO(engine, "key --action edit.undo");
        DO(engine, "key --action edit.selectAll");
        DO(engine, "key delete");
        DO(engine, "key --action edit.undo");
        CHECK(MarkdownApp::LooksFresh(app));
        Close(app);
    }

    void Markdown_EditingKeys_ContinueAndLeaveBlocks()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::Edit(app, S("- [x] one|"));
        DO(engine, "key enter");
        CHECK(MarkdownApp::Shows(S("- [x] one\n- [ ] |")));
        DO(engine, "key tab");
        CHECK(MarkdownApp::Shows(S("- [x] one\n  - [ ] |")));
        DO(engine, "key shift+tab");
        CHECK(MarkdownApp::Shows(S("- [x] one\n- [ ] |")));
        CHECK(MarkdownApp::Changes == 3);
        DO(engine, "type two");
        DO(engine, "key --action edit.moveLineStart");
        DO(engine, "type a");
        CHECK(MarkdownApp::Shows(S("- [x] one\n- [ ] a|two")));

        MarkdownApp::Edit(app, S("plain|"));
        DO(engine, "key tab");
        CHECK(MarkdownApp::Shows(S("plain|")));
        Close(app);
    }

    void Markdown_CaretAtHiddenMarkers_MovesNoText()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::Edit(app, S("|x\na **bold** b"));
        const i32 end = MarkdownApp::Caret(14).Left;
        DO(engine, "key arrow-down");
        const u32 stops[] = { 3, 4, 7, 8, 9, 10, 13, 14 };
        for (const u32 stop : stops)
        {
            DO(engine, "key arrow-right");
            CHECK(MarkdownApp::Selects(stop, stop) && MarkdownApp::Caret(14).Left == end);
        }
        for (u32 i = 0; i < 3; ++i) DO(engine, "key arrow-left");
        CHECK(MarkdownApp::Selects(9, 9));

        MarkdownApp::Edit(app, S("a **bold**| b"));
        DO(engine, "key arrow-left");
        DO(engine, "key arrow-right");
        DO(engine, "type s");
        CHECK(MarkdownApp::Shows(S("a **bolds|** b")));
        DO(engine, "key --action edit.deleteWordPrevious");
        CHECK(MarkdownApp::Shows(S("a | b")));
        DO(engine, "key --action edit.undo");
        CHECK(MarkdownApp::Shows(S("a **bolds|** b")));
        Close(app);
    }

    void Markdown_FormatWithNothingSelected_AppliesToTypedText()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::Edit(app, S("a |"));
        DO(engine, "key --action markdown.bold");
        CHECK(MarkdownApp::Shows(S("a |")));
        DO(engine, "type \"bc\"");
        CHECK(MarkdownApp::Shows(S("a **bc|**")));
        DO(engine, "type \" \"");
        CHECK(MarkdownApp::Shows(S("a **bc** |")));
        DO(engine, "type \"d\"");
        CHECK(MarkdownApp::Shows(S("a **bc d|**")));
        DO(engine, "key --action markdown.bold");
        DO(engine, "type \" e\"");
        CHECK(MarkdownApp::Shows(S("a **bc d** e|")));

        DO(engine, "key --action markdown.italic");
        DO(engine, "key arrow-left");
        DO(engine, "type \"f\"");
        CHECK(MarkdownApp::Shows(S("a **bc d** f|e")));
        Close(app);
    }

    void Markdown_LinkCommand_OpensTheUrl()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::Edit(app, S("go he|re now"));
        const i32 plain = MarkdownApp::Caret(8).Left;
        DO(engine, "key --action markdown.link");
        CHECK(MarkdownApp::Shows(S("go [here](|) now")));
        DO(engine, "type \"b.c\"");
        CHECK(MarkdownApp::Caret(15).Left > plain + 20);
        DO(engine, "key escape");
        DO(engine, "step 1");
        CHECK(MarkdownApp::Shows(S("go [here](b.c)| now")));
        CHECK(MarkdownApp::Caret(15).Left == plain);

        DO(engine, "key --action markdown.link");
        CHECK(MarkdownApp::Selects(10, 13));
        DO(engine, "type \"d\"");
        DO(engine, "key --action markdown.link");
        CHECK(UI::Markdown::Text(MarkdownApp::View).Length == 11);
        Close(app);
    }

    void Markdown_SelectAll_SelectsAndTakesFocusInEitherMode()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        UI::Markdown::State* view = MarkdownApp::View;
        for (const bool editing : { false, true })
        {
            MarkdownApp::Editing = editing;
            MarkdownApp::Load(app, S("Some **bold** text"));
            UI::Markdown::SelectAll(view);
            const auto shown = UI::Markdown::SelectedText(view);
            CHECK(shown.Length == 14 && memcmp(shown.Data, S("Some bold text"), 14 * sizeof(SChar)) == 0);
            CHECK(SStr_Compare(UI::Markdown::SelectedMarkdown(view).Data, S("Some **bold** text")) == 0);
            DO(app->Engine, "step 1");
            CHECK(MarkdownApp::Copies(app, editing ? S("Some **bold** text") : S("Some bold text")));

            UI::Markdown::ClearSelection(view);
            CHECK(UI::Markdown::SelectedText(view).Length == 0 && UI::Markdown::SelectedMarkdown(view).Length == 0);
        }
        Close(app);
    }

    void Markdown_CopyWhileEditing_KeepsFormats()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        MarkdownApp::Edit(app, S("a **bold** |b"));
        UI::TextEditor::SelectRange(UI::Markdown::Editor(MarkdownApp::View), 6, 8);
        DO(app->Engine, "step 1");
        CHECK(MarkdownApp::Copies(app, S("**ld**")));
        DO(app->Engine, "key --action edit.cut");
        DO(app->Engine, "key --action edit.moveDocumentStart");
        DO(app->Engine, "key --action edit.paste");
        CHECK(MarkdownApp::Shows(S("**ld**|a **bo** b")));
        Close(app);
    }

    void Markdown_ShownMarkers_StayInPlace()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::EditAt(app, S("x\na **bold** b\n\na | b\n-|-\n1 | 2"), 0);
        const i32 hidden = MarkdownApp::Caret(14).Left;
        const i32 drawn = MarkdownApp::Caret(31).Top;
        MarkdownApp::ShowMarkers = true;
        DO(engine, "step 2");
        const i32 shown = MarkdownApp::Caret(14).Left;
        CHECK(shown > hidden + 10);
        CHECK(MarkdownApp::Caret(31).Top > MarkdownApp::Caret(17).Top);
        CHECK(drawn != MarkdownApp::Caret(31).Top);
        DO(engine, "key arrow-down");
        for (const u32 stop : { 3u, 4u, 5u, 6u })
        {
            DO(engine, "key arrow-right");
            CHECK(MarkdownApp::Selects(stop, stop) && MarkdownApp::Caret(14).Left == shown);
        }
        DO(engine, "key --action markdown.bold");
        CHECK(UI::Markdown::Text(MarkdownApp::View).Length == 27);
        MarkdownApp::ShowMarkers = false;
        DO(engine, "step 2");
        CHECK(MarkdownApp::LooksFresh(app));
        Close(app);
    }

    void Markdown_EditorPointer_ChecksTasksAndFollowsLinks()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::Edit(app, S("- [ ] task\n\n[link](https://a.example)|"));

        DO(engine, "click doc --offset 21,14");
        CHECK(MarkdownApp::Shows(S("- [x] task\n\n[link](https://a.example)|")));
        DO(engine, "step 60");
        DO(engine, "click doc --offset 21,14");
        CHECK(MarkdownApp::Shows(S("- [ ] task\n\n[link](https://a.example)|")));
        CHECK(MarkdownApp::Changes == 2);
        DO(engine, "step 60");
        DO(engine, "click doc --offset 24,55");
        CHECK(MarkdownApp::WasClicked(S("")));
        DO(engine, "step 60");
        DO(engine, "click doc --offset 24,55 --modifiers primary");
        CHECK(MarkdownApp::WasClicked(S("https://a.example")));
        Close(app);
    }

    void Markdown_FormatCommands_WorkFromShortcutsAndCode()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        MarkdownApp::Edit(app, S("some wo|rd"));
        DO(app->Engine, "key --action markdown.bold");
        DO(app->Engine, "step 1");
        const auto text = UI::Markdown::Text(MarkdownApp::View);
        CHECK(text.Length == 13 && memcmp(text.Data, S("some **word**"), 26) == 0);
        DO(app->Engine, "key --action markdown.bold");
        DO(app->Engine, "key --action markdown.heading2");
        DO(app->Engine, "step 1");
        CHECK(UI::Markdown::Text(MarkdownApp::View).Length == 12);
        UI::Markdown::SetHeading(MarkdownApp::View, 0);
        CHECK(UI::Markdown::Text(MarkdownApp::View).Length == 9);
        CHECK(MarkdownApp::Changes == 3);
        Close(app);
    }

    void Markdown_ReadingAndBack_KeepsUndoAndSelection()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        MarkdownApp::Edit(app, S("# one|"));
        DO(app->Engine, "type s");
        MarkdownApp::Editing = false;
        DO(app->Engine, "step 2");
        CHECK(!UI::Markdown::Editor(MarkdownApp::View));
        DO(app->Engine, "assert doc text == '# ones'");
        MarkdownApp::Editing = true;
        DO(app->Engine, "step 2");
        CHECK(MarkdownApp::Shows(S("# ones|")));
        UI::TextEditor::RequestFocus(UI::Markdown::Editor(MarkdownApp::View));
        DO(app->Engine, "step 1");
        DO(app->Engine, "key --action edit.undo");
        CHECK(MarkdownApp::Shows(S("# one|")));

        UI::Markdown::Append(MarkdownApp::View, S("\nmore"), 5);
        CHECK(MarkdownApp::Shows(S("# one|\nmore")));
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
        MarkdownApp::Edit(app, text);
        UI::TextEditor::SelectRange(UI::Markdown::Editor(MarkdownApp::View), 8, 8);
        DO(app->Engine, "step 2");
        DO(app->Engine, "perf --reset");
        for (u32 i = 0; i < 20; ++i) DO(app->Engine, "type a");
        DO(app->Engine, "perf text.markdownLines <= 120");
        DO(app->Engine, "perf text.paragraphs <= 200");
        DO(app->Engine, "perf text.shaped <= 200");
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

        const Rect32 doc = QueryBorderBox(engine, S("doc"));
        const i32 row = (doc.Bottom - doc.Top) / 3;
        const auto at = [&](const SChar* command, i32 x, i32 line)
        {
            SChar text[96];
            SStr_Format(text, command, x, row * line + row / 2);
            Do(engine, text, __LINE__);
        };
        at(S("click doc --count 2 --offset %d,%d"), 8, 1);
        CHECK(MarkdownApp::Copies(app, S("one")));
        at(S("click doc --offset %d,%d"), 140, 1);
        CHECK(MarkdownApp::WasClicked(S("https://t.example")));
        at(S("hover doc --offset %d,%d"), 8, 1);
        DO(engine, "assert doc hoveredLink == null");
        DO(engine, "step 60");
        at(S("drag doc --offset %d,%d --by 0,40"), 1, 1);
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

    void Markdown_TableWhileEditing_OpensItsSourceOnRequest()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::EditAt(app, S("top\n\na | b\n-|-\n1 | 2\n3 | 4\n\nend"), 0);
        const auto end = [&] { return MarkdownApp::Caret(30).Top; };
        const i32 drawn = end();
        DO(engine, "key arrow-down");
        DO(engine, "key arrow-down");
        CHECK(MarkdownApp::Selects(5, 26) && end() == drawn);
        DO(engine, "key arrow-down");
        CHECK(MarkdownApp::Selects(27, 27));
        DO(engine, "key arrow-up");
        CHECK(MarkdownApp::Selects(5, 26));

        DO(engine, "key enter");
        DO(engine, "step 1");
        const i32 source = end();
        CHECK(MarkdownApp::Selects(26, 26) && source < drawn);
        DO(engine, "type \"5\"");
        CHECK(end() == source);
        DO(engine, "key escape");
        DO(engine, "step 1");
        CHECK(MarkdownApp::Selects(5, 27) && end() == drawn);
        DO(engine, "click doc --count 2 --offset 12,55");
        DO(engine, "step 1");
        CHECK(end() == source);
        DO(engine, "key --action edit.moveDocumentStart");
        CHECK(end() == drawn);

        DO(engine, "key arrow-down");
        DO(engine, "key delete");
        CHECK(!MarkdownApp::Selects(4, 4));
        CHECK(MarkdownApp::LooksFresh(app));
        Close(app);
    }

    void Markdown_TypedTable_IsDrawnOnceTheCaretLeaves()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::EditAt(app, S("top\n\n"), 5);
        DO(engine, "type \"a | b\\n-|-\\n1 | 2\"");
        CHECK(MarkdownApp::Selects(20, 20));
        const Rect32 row = MarkdownApp::Caret(20);
        CHECK(row.Left > MarkdownApp::Caret(15).Left && row.Top > MarkdownApp::Caret(11).Top);
        DO(engine, "key enter");
        CHECK(MarkdownApp::Caret(20).Left == row.Left);
        DO(engine, "key enter");
        DO(engine, "step 1");
        CHECK(MarkdownApp::Selects(22, 22) && MarkdownApp::LooksFresh(app));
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
        const Rect32 doc = QueryBorderBox(app->Engine, S("doc"));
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

    void Markdown_ImageWhileEditing_OpensItsSourceAboveIt()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::Loader = MarkdownApp::FindPicture;
        MarkdownApp::Picture = { .Width = 100, .Height = 80 };
        MarkdownApp::EditAt(app, S("top\n\n![a](b)\n\nend"), 0);
        const auto end = [&] { return MarkdownApp::Caret(16).Top; };
        const i32 drawn = end();
        DO(engine, "click doc --offset 30,80");
        CHECK(MarkdownApp::Selects(5, 12) && end() == drawn);
        DO(engine, "key enter");
        DO(engine, "step 1");
        CHECK(end() > drawn + 15 && end() < drawn + 40);
        CHECK(MarkdownApp::Caret(8).Bottom < end() - 80);
        DO(engine, "key escape");
        DO(engine, "step 1");
        CHECK(MarkdownApp::Selects(5, 12) && end() == drawn);
        DO(engine, "key backspace");
        CHECK(MarkdownApp::Shows(S("top\n\n|\n\nend")));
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
        static void Build() { UI::Markdown::Build(S("doc"), Pages[Page], UI::Markdown::Options{}.ReadOnly()); }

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
