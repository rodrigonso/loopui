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
        static inline UI::Markdown::Actions Actions = {};
        static inline SChar Clicked[128] = {};
        static inline bool Editing = false;
        static inline u32 Changes = 0;
        static inline UI::Markdown::ImageLoader Loader = nullptr;
        static inline UI::Markdown::ImageSource Picture = {};
        static inline SChar Requested[128] = {};
        static inline u32 Requests = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            View = UI::Markdown::MakeState();
            Highlighter = nullptr;
            Actions = UI::Markdown::RegisterActions();
            Clicked[0] = 0;
            Editing = false;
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
                UI::Markdown::Options{}.ReadOnly(!Editing).CodeHighlights(Highlighter).Images(Loader).Shortcuts(Actions).Bare());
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
            Editing = true;
            UI::Markdown::SetText(View, text, length);
            DO(app->Engine, "step 1");
            UI::TextEditor::SelectRange(UI::Markdown::Editor(View), caret, caret);
            DO(app->Engine, "step 2");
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

    void Markdown_Caret_RevealsMarkersAroundIt()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;
        MarkdownApp::Edit(app, S("|x\na **bold** b"));
        UI::TextEditor::State* editor = UI::Markdown::Editor(MarkdownApp::View);
        const auto end = [&] { return UI::TextEditor::CaretRect(editor, 14).Or(Rect32{}); };
        const Rect32 hidden = end();
        DO(engine, "key arrow-down");
        CHECK(end().Left == hidden.Left);
        DO(engine, "key arrow-right");
        DO(engine, "key arrow-right");
        CHECK(end().Left > hidden.Left + 10);
        DO(engine, "key arrow-up");
        CHECK(end().Left == hidden.Left);

        const Rect32 target = UI::TextEditor::CaretRect(editor, 6).Or(Rect32{});
        const auto pointer = [&](const SChar* kind)
        {
            SChar line[64];
            SStr_Format(line, S("pointer %ls %d,%d"), kind, target.Left, (target.Top + target.Bottom) / 2);
            Do(engine, line, __LINE__);
            DO(engine, "step 1");
        };
        pointer(S("move"));
        pointer(S("down"));
        CHECK(UI::TextEditor::Selection(editor).Start > 2 && end().Left == hidden.Left);
        pointer(S("up"));
        CHECK(end().Left > hidden.Left + 10);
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
        MarkdownApp::Load(app, S("| Name | Link |\n|---|:-:|\n| one \\| two | [there](https://t.example) |\n| `a\\|b` | c |"));
        DO(engine, "click doc");
        DO(engine, "key --action edit.selectAll");
        CHECK(MarkdownApp::Copies(app, S("Name\tLink\none | two\tthere\na|b\tc")));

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
        at(S("click doc --offset %d,%d"), 100, 1);
        CHECK(MarkdownApp::WasClicked(S("https://t.example")));
        at(S("hover doc --offset %d,%d"), 8, 1);
        DO(engine, "assert doc hoveredLink == null");
        DO(engine, "step 60");
        at(S("drag doc --offset %d,%d --by 0,40"), 1, 1);
        CHECK(MarkdownApp::Copies(app, S("one | two\tthere\n")));
        Close(app);
    }

    void Markdown_WideTable_WrapsCellsToFit()
    {
        Session* app = OpenFor<MarkdownApp>({ 600, 400 });
        MarkdownApp::Load(app, S("a | b\n-|-\n1 | a cell with enough words to need several rows once the window is narrow"));
        const auto height = [&] { const Rect32 doc = QueryBorderBox(app->Engine, S("doc")); return doc.Bottom - doc.Top; };
        const i32 wide = height();
        DO(app->Engine, "resize 200x400");
        DO(app->Engine, "step 2");
        const i32 narrow = height();
        CHECK(narrow > wide + 30);
        DO(app->Engine, "resize 600x400");
        DO(app->Engine, "step 2");
        CHECK(height() == wide);
        Close(app);
    }

    void Markdown_CaretInTable_ShowsItsSource()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        const SChar* text = S("top\n\na | b\n-|-\n1 | 2\n3 | 4\n\nend");
        MarkdownApp::EditAt(app, text, 0);
        UI::TextEditor::State* editor = UI::Markdown::Editor(MarkdownApp::View);
        const auto end = [&] { return UI::TextEditor::CaretRect(editor, 30).Or(Rect32{}).Top; };
        const i32 drawn = end();
        DO(app->Engine, "key arrow-down");
        DO(app->Engine, "key arrow-down");
        CHECK(UI::TextEditor::Selection(editor).End == 5);
        const i32 source = end();
        CHECK(source < drawn);
        DO(app->Engine, "key arrow-down");
        DO(app->Engine, "type \"-\"");
        CHECK(end() == source);
        DO(app->Engine, "key --action edit.moveDocumentStart");
        CHECK(end() == drawn);
        CHECK(MarkdownApp::LooksFresh(app));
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
        const auto height = [&] { const Rect32 doc = QueryBorderBox(app->Engine, S("doc")); return doc.Bottom - doc.Top; };
        MarkdownApp::Load(app, S("![a cat](cat.png)\n\nend"));
        const i32 unknown = height();

        MarkdownApp::Picture = { .Width = 100, .Height = 80 };
        DO(app->Engine, "step 2");
        const i32 reserved = height();
        CHECK(reserved > unknown + 50);

        MarkdownApp::Picture.Handle = MarkdownApp::MakePicture();
        DO(app->Engine, "step 2");
        CHECK(height() == reserved);
        const Rect32 doc = QueryBorderBox(app->Engine, S("doc"));
        const Color ink = InkAt(app->Engine, doc.Left + 90, doc.Top + 70);
        CHECK(ink.R > 200 && ink.B < 60);
        const u32 requests = MarkdownApp::Requests;
        DO(app->Engine, "step 3");
        CHECK(MarkdownApp::Requests == requests);
        CHECK(MarkdownApp::LooksFresh(app));

        MarkdownApp::Picture.Width = MarkdownApp::Picture.Height = 0;
        MarkdownApp::Load(app, S("[![a cat](small.png)](https://cat.example)\n\nend"));
        CHECK(height() < reserved - 50);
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

    void Markdown_CaretInImage_ShowsSourceAboveIt()
    {
        Session* app = OpenFor<MarkdownApp>({ 400, 300 });
        MarkdownApp::Loader = MarkdownApp::FindPicture;
        MarkdownApp::Picture = { .Width = 100, .Height = 80 };
        MarkdownApp::EditAt(app, S("top\n\n![a](b)\n\nend"), 0);
        UI::TextEditor::State* editor = UI::Markdown::Editor(MarkdownApp::View);
        const auto end = [&] { return UI::TextEditor::CaretRect(editor, 16).Or(Rect32{}).Top; };
        const i32 drawn = end();
        UI::TextEditor::SelectRange(editor, 8, 8);
        DO(app->Engine, "step 2");
        CHECK(end() > drawn + 15 && end() < drawn + 40);
        CHECK(UI::TextEditor::CaretRect(editor, 8).Or(Rect32{}).Bottom < end() - 80);
        Close(app);
    }
}
