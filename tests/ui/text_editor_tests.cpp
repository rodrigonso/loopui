#include "tests/ui/support.h"
#include "loopui/core/types/arena_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/radio_group.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/overlays/sheet.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_editor_internal.h"

namespace UiTests
{
    struct TextEditorWhitespaceApp
    {
        using Mode = UI::TextEditor::WhitespaceMode;
        static constexpr SChar Sample[] = S(" A B  C \n\tD  \n  ");
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline Mode Whitespace = Mode::None;
        static inline bool Wrap = true;
        static inline Rect32 Carets[LoopUI::ArrayCount(Sample)] = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Editor = UI::TextEditor::MakeState();
            Whitespace = Mode::None;
            Wrap = true;
            UI::TextEditor::SetText(Editor, Sample, LoopUI::ArrayCount(Sample) - 1);
        }

        static void Shutdown() { UI::TextEditor::ReleaseState(Editor); }

        static void Build()
        {
            const UI::TextEditor::LineGap gap = { 1, 1 };
            UI::TextEditor::Build(S("editor"), Editor, UI::TextEditor::Options{}
                .Width(UI::SizePixels(280)).Height(UI::SizePixels(200)).LineNumbers().LineGaps(&gap, 1)
                .FontSize(20).TabWidth(4).WrapText(Wrap).RenderWhitespace(Whitespace).WhitespaceColor(Color(255, 0, 255, 255)));
            for (u32 i = 0; i < LoopUI::ArrayCount(Carets); i++) Carets[i] = UI::TextEditor::CaretRect(Editor, i).Or(Rect32{});
        }

        static Image::Pixels Capture(Session* app, Mode mode, SArena* arena)
        {
            Whitespace = mode;
            DO(app->Engine, "step 2");
            return Host::ReadFrame(app->Host, { 0, 0, 300, 220 }, arena);
        }

        static u32 MarkerColumns(const Image::Pixels& frame, Rect32 rect)
        {
            rect = RectIntersection(rect, { 0, 0, (i32)frame.Width, (i32)frame.Height });
            u32 columns = 0;
            for (i32 x = rect.Left; x < rect.Right; x++)
            {
                for (i32 y = rect.Top; y < rect.Bottom; y++)
                {
                    const u8* pixel = frame.Data + y * frame.Stride + x * 4;
                    if (pixel[0] <= 160 || pixel[1] >= 100 || pixel[2] <= 160) continue;
                    columns++;
                    break;
                }
            }
            return columns;
        }
    };

    void TextEditor_WhitespaceModes_MarkOnlyMatchingCells()
    {
        using App = TextEditorWhitespaceApp;
        using Mode = App::Mode;
        Session* app = OpenFor<App>({ 300, 220 });
        auto check = [&](Mode mode, const SChar (&expected)[LoopUI::ArrayCount(App::Sample)])
        {
            const SArenaTemp scratch = SArena_BeginScratch();
            const Image::Pixels frame = App::Capture(app, mode, scratch.Arena);
            for (u32 i = 0; i + 1 < LoopUI::ArrayCount(App::Carets); i++)
            {
                if (App::Sample[i] == u'\n') continue;
                Rect32 cell = App::Carets[i];
                cell.Right = App::Carets[i + 1].Left;
                const u32 columns = App::MarkerColumns(frame, cell);
                const SChar actual = columns == 0 ? u' ' : columns > 8 ? u'>' : u'.';
                if (actual != expected[i]) printf("  mode %u offset %u: %u marker columns\n", (u32)mode, i, columns);
                CHECK(actual == expected[i]);
            }
            SArena_EndScratch(scratch);
        };
        check(Mode::None,      S("                "));
        check(Mode::All,       S(". . .. . > .. .."));
        check(Mode::Boundary,  S(".   .. . > .. .."));
        check(Mode::Trailing,  S("       .   .. .."));
        check(Mode::Selection, S("                "));
        UI::TextEditor::SelectRange(App::Editor, 5, 10);
        check(Mode::Selection, S("     . . >      "));
        Close(app);
    }

    void TextEditor_WhitespaceMarkers_FollowWrappingAndScrolling()
    {
        using App = TextEditorWhitespaceApp;
        Session* app = OpenFor<App>({ 300, 220 });
        const SChar* text = S("  WWWWWWWW  WWWWWWWWWWWWWWWWWWWW");
        UI::TextEditor::SetText(App::Editor, text, SStr_Length(text));
        DO(app->Engine, "step 3");

        const SArenaTemp scratch = SArena_BeginScratch();
        Rect32 spaces = App::Carets[10];
        spaces.Right = 280;
        const Rect32 next = App::Carets[12];
        CHECK(App::Carets[11].Left == spaces.Left && next.Top > spaces.Top);
        for (auto mode : { App::Mode::Boundary, App::Mode::Trailing })
        {
            const Image::Pixels frame = App::Capture(app, mode, scratch.Arena);
            CHECK(App::Carets[12].Left == next.Left && App::Carets[12].Top == next.Top);
            const u32 columns = App::MarkerColumns(frame, spaces);
            CHECK(mode == App::Mode::Boundary ? columns >= 4 : columns == 0);
        }

        App::Wrap = false;
        DO(app->Engine, "step 2");
        const i32 origin = App::Carets[0].Left;
        UI::TextEditor::SetScrollX(App::Editor, 100.0f);
        const Image::Pixels frame = App::Capture(app, App::Mode::All, scratch.Arena);
        CHECK(App::Carets[0].Left == origin - 100);
        spaces = App::Carets[10];
        spaces.Right = App::Carets[12].Left;
        CHECK(App::MarkerColumns(frame, spaces) >= 4);
        CHECK(App::MarkerColumns(frame, { 0, 0, origin, 200 }) == 0);
        SArena_EndScratch(scratch);
        Close(app);
    }

    struct TextEditorStyledDocumentApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline u32 Active = 0;

        static u32 CaretParagraph(UI::TextCore::State* state)
        {
            const SString text = UI::TextCore::PeekText(state);
            u32 paragraph = 0;
            for (u32 i = 0; i < UI::TextCore::GetCursor(state); ++i) paragraph += text.Data->Base[i] == u'\n';
            return paragraph;
        }

        static void Update(void*, f32)
        {
            UI::TextCore::State* state = UI::TextEditor::EditState(Editor);
            const u32 paragraph = CaretParagraph(state);
            if (paragraph == Active) return;
            UI::TextCore::MarkStylesDirty(state, Active, Active + 1);
            UI::TextCore::MarkStylesDirty(state, paragraph, paragraph + 1);
            Active = paragraph;
        }

        static void Resolve(void*, const UI::TextCore::ParagraphText& paragraph, SArena* arena, UI::TextCore::ParagraphStyle* style)
        {
            if (!paragraph.Length) return;
            const SChar first = paragraph.Text[0];
            if (first == u'%')
            {
                style->Box.FixedHeight = (u16)(paragraph.Length == 1 ? 0 : 40);
                return;
            }
            if (first == u'#')
            {
                const Renderer::Text::StyleSpan heading = { 0, paragraph.Length, { nullptr, 28, Renderer::FontStyle_Bold } };
                style->Spans = SArena_PushCopy(arena, &heading, 1);
                style->SpanCount = 1;
                style->Box = { .SpaceBefore = 12, .SpaceAfter = 4 };
            }
            if (first == u'-') style->Box = { .InsetLeft = 24 };

            auto* hidden = SArena_PushArray<UI::TextCore::TextReplacement>(arena, paragraph.Length);
            style->Replacements = hidden;
            if (first == u'-') hidden[style->ReplacementCount++] = { 0, 2 };
            if (paragraph.Index == Active) return;
            if (first == u'#') hidden[style->ReplacementCount++] = { 0, 2 };
            for (u32 i = 0; i + 1 < paragraph.Length; ++i)
                if (paragraph.Text[i] == u'*' && paragraph.Text[i + 1] == u'*') hidden[style->ReplacementCount++] = { i++, 2 };
        }

        static u32 SettleCaret(void*, u32 offset)
        {
            UI::TextCore::State* state = UI::TextEditor::EditState(Editor);
            const SChar* text = UI::TextCore::PeekText(state).Data->Base;
            u32 start = offset;
            while (start && text[start - 1] != u'\n') --start;
            return text[start] == u'-' ? max(offset, start + 2) : offset;
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Editor = UI::TextEditor::MakeState();
            Active = 0;
            UI::TextCore::SetStyleProvider(UI::TextEditor::EditState(Editor), { .Update = Update, .Resolve = Resolve, .SettleCaret = SettleCaret });
        }

        static void Shutdown() { UI::TextEditor::ReleaseState(Editor); }

        static void Build()
        {
            UI::TextEditor::Build(S("editor"), Editor, UI::TextEditor::Options{}
                .Bare().Width(UI::SizePixels(200)).Height(UI::SizePixels(300)).Padding(0).FontSize(14));
        }

        static void Load(Session* app, const SChar* text)
        {
            UI::TextEditor::SetText(Editor, text, SStr_Length(text));
            UI::TextEditor::SelectRange(Editor, 0, 0);
            DO(app->Engine, "step 3");
        }

        static u32 Cursor() { return UI::TextCore::GetCursor(UI::TextEditor::EditState(Editor)); }
        static Rect32 Caret(u32 offset) { return UI::TextEditor::CaretRect(Editor, offset).Or(Rect32{}); }
    };

    void TextEditor_HiddenMarkers_TakeNoSpaceAndOneCaretStep()
    {
        using App = TextEditorStyledDocumentApp;
        Session* app = OpenFor<App>({ 220, 320 });
        App::Load(app, S("top\n- a **b** c\n- a b c"));
        const u32 marked = 4;
        const u32 plain = 16;
        CHECK(App::Caret(marked + 10).Left == App::Caret(plain + 6).Left);
        CHECK(App::Caret(marked + 4).Left == App::Caret(marked + 6).Left);
        CHECK(App::Caret(marked).Left == App::Caret(marked + 2).Left && App::Caret(marked).Left == App::Caret(0).Left + 24);
        const SArenaTemp scratch = SArena_BeginScratch();
        const Image::Pixels frame = Host::ReadFrame(app->Host, { 0, 0, 220, 320 }, scratch.Arena);
        const Rect32 row = App::Caret(marked);
        const i32 below = App::Caret(plain).Top - row.Top;
        for (i32 y = row.Top; y < row.Bottom; ++y)
            CHECK(memcmp(frame.Data + y * frame.Stride, frame.Data + (y + below) * frame.Stride, frame.Width * 4) == 0);
        SArena_EndScratch(scratch);

        UI::TextEditor::SelectRange(App::Editor, plain, plain);
        DO(app->Engine, "step 2");
        DO(app->Engine, "key left");
        CHECK(App::Cursor() == plain - 1);
        CHECK(App::Caret(marked + 4).Left < App::Caret(marked + 6).Left);
        for (u32 i = 0; i < 9; ++i) DO(app->Engine, "key left");
        CHECK(App::Cursor() == marked + 2);
        DO(app->Engine, "key left");
        CHECK(App::Cursor() == 3);
        DO(app->Engine, "key right");
        CHECK(App::Cursor() == marked + 2);
        Close(app);
    }

    void TextEditor_StyledDocument_PlacesAndHitsRowsOfAnyHeight()
    {
        using App = TextEditorStyledDocumentApp;
        Session* app = OpenFor<App>({ 220, 320 });
        const SChar* text = S("plain\n# A heading that wraps over rows\n% gap\n- item words that wrap over rows\n%\nlast");
        App::Load(app, text);
        const u32 length = SStr_Length(text);
        for (u32 i = 0; i <= length; ++i)
        {
            const Rect32 caret = App::Caret(i);
            const Opt<u32> hit = UI::TextEditor::OffsetAtPoint(App::Editor, { caret.Left, (caret.Top + caret.Bottom) / 2 });

            if (caret.Bottom > caret.Top) CHECK(hit && App::Caret(hit.Value).Left == caret.Left && App::Caret(hit.Value).Top == caret.Top);
        }
        const Rect32 plain = App::Caret(0);
        const Rect32 heading = App::Caret(8);
        CHECK(heading.Bottom - heading.Top > plain.Bottom - plain.Top);
        CHECK(heading.Top == plain.Bottom + 12);

        UI::TextEditor::SelectRange(App::Editor, length, length);
        DO(app->Engine, "step 2");
        DO(app->Engine, "key arrow-up");
        CHECK(App::Caret(App::Cursor()).Bottom == App::Caret(length).Top);
        DO(app->Engine, "key arrow-down");
        CHECK(App::Caret(App::Cursor()).Top == App::Caret(length).Top);

        Close(app);
    }

    void TextEditor_StyledDocument_ScrollsByPixelsAndPages()
    {
        using App = TextEditorStyledDocumentApp;
        Session* app = OpenFor<App>({ 220, 320 });
        const SArenaTemp scratch = SArena_BeginScratch();
        const SChar* block = S("# A heading that wraps over rows\nsome plain words\n%\n- an item that wraps over rows\n");
        const u32 blockLength = SStr_Length(block);
        constexpr u32 c_blocks = 60;
        SChar* text = SArena_PushArray<SChar>(scratch.Arena, blockLength * c_blocks + 1);
        for (u32 i = 0; i < c_blocks; ++i) memcpy(text + i * blockLength, block, blockLength * sizeof(SChar));
        App::Load(app, text);

        const u32 probe = blockLength * 20;
        Opt<i32> origin = {};
        for (f32 scroll : { 1800.0f, 1807.0f, 1950.0f, 2011.0f })
        {
            UI::TextEditor::SetScrollY(App::Editor, scroll);
            DO(app->Engine, "step 2");
            CHECK(UI::TextEditor::Viewport(App::Editor).ScrollY == scroll);
            const i32 documentY = App::Caret(probe).Top + (i32)scroll;
            CHECK(!origin || origin.Value == documentY);
            origin = documentY;
        }

        DO(app->Engine, "click editor");
        const u32 before = App::Cursor();
        const f32 scrolled = UI::TextEditor::Viewport(App::Editor).ScrollY;
        DO(app->Engine, "key page-down");
        const u32 after = App::Cursor();
        CHECK(after > before);
        const i32 moved = App::Caret(after).Top - App::Caret(before).Top;
        CHECK(moved > 250 && moved <= 340);
        CHECK(UI::TextEditor::Viewport(App::Editor).ScrollY > scrolled);
        SArena_EndScratch(scratch);
        Close(app);
    }

    struct TextEditorLargeEditApp
    {
        static inline UI::TextEditor::State* Document = nullptr;
        static inline size_t BuildBytes = 0;
        static inline bool Wrap = true;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Document = UI::TextEditor::MakeState();
            Wrap = true;
        }

        static void Shutdown() { UI::TextEditor::ReleaseState(Document); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            const size_t before = frame->Used;
            UI::TextEditor::Build(S("document"), Document, UI::TextEditor::Options{}.WrapText(Wrap));
            BuildBytes = frame->Used - before;
            UI::EndContainer();
        }
    };

    struct EditorMemory
    {
        size_t Used = 0;
        size_t Committed = 0;
        size_t Reserved = 0;
        size_t RunBytes = 0;
        size_t ReservedRows = 0;
        size_t SharedShapeBytes = 0;
        u32 Runs = 0;

        static EditorMemory Sample()
        {
            EditorMemory total;
            SArena_ForEachLive(
                [](const SArenaStats& stats, void* user)
                {
                    if (!stats.Name) return;
                    auto& memory = *static_cast<EditorMemory*>(user);
                    if (!strcmp(stats.Name, "shape cache"))
                    {
                        memory.SharedShapeBytes += stats.Used;
                        return;
                    }
                    if (!strcmp(stats.Name, "text run"))
                    {
                        if (stats.Used) ++memory.Runs;
                        memory.RunBytes += stats.Used;
                    }
                    else if (!strcmp(stats.Name, "text rows")) memory.ReservedRows += stats.Reserved;
                    else if (strcmp(stats.Name, "text paragraphs") && strcmp(stats.Name, "text shapes")
                        && strcmp(stats.Name, "text layout") && strcmp(stats.Name, "text content")) return;
                    memory.Used += stats.Used;
                    memory.Committed += stats.Committed;
                    memory.Reserved += stats.Reserved;
                },
                &total);
            return total;
        }
    };

    void TextEditor_UnwrappedDocument_ShapesOnlyRequestedLines()
    {
        using namespace UI::TextEditor;
        Session* app = OpenFor<TextEditorLargeEditApp>({ 360, 180 });
        State* editor = TextEditorLargeEditApp::Document;
        TextEditorLargeEditApp::Wrap = false;
        const SArenaTemp arena = SArena_BeginScratch();
        constexpr u32 count = 4096;
        SChar* text = SArena_PushArrayRaw<SChar>(arena.Arena, count * 16);
        u32 length = 0;
        for (u32 i = 0; i < count; ++i) length += SStr_Format(text + length, 16, S("row %u\n"), i);
        const u32 wide = length;
        for (u32 i = 0; i < 100; ++i) text[length++] = u'W';
        text[length++] = u'\n';
        length += SStr_Format(text + length, 16, S("e\u0301\U0001F600"));
        DO(app->Engine, "perf --reset");
        SetText(editor, text, length);
        SArena_EndScratch(arena);
        DO(app->Engine, "step 2");
        DO(app->Engine, "perf text.requests < 64");
        CHECK(Viewport(editor).TotalVisualRows == count + 2);
        CHECK(Text(editor).Length == length);

        const size_t shared = EditorMemory::Sample().SharedShapeBytes;
        DO(app->Engine, "perf --reset");
        SetScrollX(editor, 100.0f);
        DO(app->Engine, "step 1");
        DO(app->Engine, "perf text.widthProbes > 0");
        DO(app->Engine, "perf text.widthProbes <= 256");
        DO(app->Engine, "perf text.widthUnits <= 16384");
        CHECK(EditorMemory::Sample().SharedShapeBytes == shared);
        CHECK(Viewport(editor).ScrollX == 0.0f);
        SetScrollX(editor, 0);
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "step 2");
        DO(app->Engine, "perf text.widthProbes == 0");
        DO(app->Engine, "scroll document --by 100,0 --wait");
        DO(app->Engine, "perf text.widthProbes > 256");
        DO(app->Engine, "perf text.cacheResets == 0");
        DO(app->Engine, "perf text.runMisses == 0");
        CHECK(EditorMemory::Sample().SharedShapeBytes == shared);
        CHECK(Viewport(editor).ScrollX == 100.0f);
        SetScrollX(editor, 0);
        SelectRange(editor, length, length);
        DO(app->Engine, "step 2");
        const auto caret = CaretRect(editor, length);
        CHECK(caret && OffsetAtPoint(editor, { caret->Left, caret->Top + 1 }).Or(0) == length);
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "key x");
        DO(app->Engine, "key backspace");
        DO(app->Engine, "perf text.indexed == 1");
        DO(app->Engine, "perf text.paragraphs == 2");
        CHECK(Text(editor).Length == length);
        CHECK(ReplaceRange(editor, wide, wide + 100, S("short"), 5));
        SetScrollX(editor, 100.0f);
        DO(app->Engine, "step 2");
        CHECK(Viewport(editor).ScrollX == 0.0f);
        Close(app);
    }

    void TextEditor_HorizontalSeek_BoundsLongLineWorkAndClampsAtEnd()
    {
        using namespace UI::TextEditor;
        struct TextEditorInitialSeekApp : TextEditorLargeEditApp
        {
            static void Initialize(SArena*, SArena*, const SChar*)
            {
                Document = MakeState();
                Wrap = false;
                const SChar* sample = S("WWWWWWWWWW\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\nWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW");
                SetText(Document, sample, SStr_Length(sample));
                SetScrollX(Document, 50);
            }
        };
        Session* app = OpenFor<TextEditorInitialSeekApp>({ 360, 180 });
        State* editor = TextEditorLargeEditApp::Document;
        DO(app->Engine, "wait");
        CHECK(Viewport(editor).ScrollX == 50);
        const SArenaTemp arena = SArena_BeginScratch();
        constexpr u32 length = 128 * 1024;
        SChar* text = SArena_PushArrayRaw<SChar>(arena.Arena, length);
        for (u32 i = 0; i < length; ++i) text[i] = i % 256 == 255 ? u'\n' : (i % 512 < 256 ? u'a' : u'b');
        SetText(editor, text, length);
        SArena_EndScratch(arena);
        DO(app->Engine, "step 2");
        DO(app->Engine, "perf --reset");
        SetScrollX(editor, 1000000);
        DO(app->Engine, "step 1");
        DO(app->Engine, "perf text.widthUnits > 0");
        DO(app->Engine, "perf text.widthUnits <= 16384");
        DO(app->Engine, "perf text.widthProbes < 256");
        DO(app->Engine, "wait");
        DO(app->Engine, "perf text.widthUnits > 100000");
        DO(app->Engine, "perf text.requests > 0");
        DO(app->Engine, "perf text.requests < 32");
        DO(app->Engine, "perf text.shaped == 0");
        const f32 limit = Viewport(editor).ScrollX;
        CHECK(limit > 0 && limit < 1000000);
        DO(app->Engine, "perf --reset");
        SetScrollX(editor, 2000000);
        DO(app->Engine, "step 2");
        DO(app->Engine, "perf text.widthProbes == 0");
        CHECK(Viewport(editor).ScrollX == limit);
        constexpr u32 oversized = UI::TextCore::WidthUnitLimit + 1;
        const SArenaTemp scratch = SArena_BeginScratch();
        SChar* longLine = SArena_PushArrayRaw<SChar>(scratch.Arena, oversized + 100);
        for (u32 i = 0; i < oversized + 100; ++i) longLine[i] = i < 100 ? u'\n' : u'x';
        SetText(editor, longLine, oversized + 100);
        SArena_EndScratch(scratch);
        DO(app->Engine, "step 2");
        DO(app->Engine, "perf --reset");
        SetScrollX(editor, 100);
        DO(app->Engine, "step 1");
        DO(app->Engine, "perf text.widthUnits == 16385");
        CHECK(Viewport(editor).ScrollX == 100);
        Close(app);
    }

    void TextEditor_DistantEdits_KeepInterveningRows()
    {
        using namespace UI::TextEditor;
        Session* app = OpenFor<TextEditorLargeEditApp>({ 360, 180 });
        State* editor = TextEditorLargeEditApp::Document;
        constexpr u32 length = 16384;
        SChar text[length];
        for (u32 i = 0; i < length; ++i) text[i] = i % 16 == 15 ? u'\n' : u'm';
        for (bool wrap : { false, true })
        {
            TextEditorLargeEditApp::Wrap = wrap;
            SetText(editor, text, length);
            DO(app->Engine, "step 3");
            const u32 rows = Viewport(editor).TotalVisualRows;
            DO(app->Engine, "perf --reset");
            CHECK(ReplaceRange(editor, length - 2, length - 1, S("z"), 1));
            CHECK(ReplaceRange(editor, 1, 2, S("a\nb"), 3));
            CHECK(ReplaceRange(editor, 4, 5, S("c"), 1));
            DO(app->Engine, "step 2");
            DO(app->Engine, "perf text.indexed == 5");
            DO(app->Engine, "perf text.paragraphs == 3");
            CHECK(Viewport(editor).TotalVisualRows == rows + 1);
            CHECK(Text(editor).Data[length] == u'z');
        }
        Close(app);
    }

    void TextEditor_LargeDocumentEdit_BoundsFrameAllocation()
    {
        Session* app = OpenFor<TextEditorLargeEditApp>();
        UI::TextEditor::State* document = TextEditorLargeEditApp::Document;

        constexpr u32 c_length = 256 * 1024;
        {
            const SArenaTemp arena = SArena_BeginScratch();
            auto* text = SArena_PushArrayRaw<SChar>(arena.Arena, c_length);
            for (u32 i = 0; i < c_length; ++i) text[i] = i % 64 == 63 ? u'\n' : (SChar)(u'a' + i % 26);
            UI::TextEditor::SetText(document, text, c_length);
            SArena_EndScratch(arena);
        }
        CHECK(UI::TextEditor::Selection(document).Start == 0 && UI::TextEditor::Selection(document).End == 0);
        UI::TextEditor::SelectRange(document, c_length, c_length);
        DO(app->Engine, "step 1");
        DO(app->Engine, "type ! --wait");
        CHECK(TextEditorLargeEditApp::BuildBytes < 64 * 1024);
        DO(app->Engine, "assert document caret == 262145");
        DO(app->Engine, "key --action edit.moveDocumentStart --wait");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "key x");
        DO(app->Engine, "key backspace");
        DO(app->Engine, "perf text.indexed == 1");
        DO(app->Engine, "perf text.paragraphs == 2");
        const Json::Value* result = Automation::Result(DO(app->Engine, "query document --fields data.value"));
        const Json::Value* data = result && Json::IsArray(result) && result->ArrayValue.Count == 1
            ? Json::Get(&result->ArrayValue.Items[0], S("data")) : nullptr;
        const Json::Value* value = data ? Json::Get(data, S("value")) : nullptr;
        CHECK(value && Json::IsString(value) && value->StringValue.Length == c_length + 1
            && Json::AsString(value)[c_length - 1] == u'\n' && Json::AsString(value)[c_length] == u'!');
        UI::TextEditor::SetText(document, S("first\nsecond"), 12);
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert document caret == 0");
        DO(app->Engine, "assert document firstVisibleLine == 0");
        Close(app);
    }

    struct TextEditorScrollLimitApp
    {
        static constexpr u16 c_viewport = 100;
        static inline UI::TextEditor::State* Output = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Output = UI::TextEditor::MakeState();
        }

        static void Shutdown() { UI::TextEditor::ReleaseState(Output); }

        static void Build()
        {
            UI::BeginContainer(S("page"), UI::ElementOptions{}
                .Width(UI::SizeFill())
                .Height(UI::SizeFill())
                .Column()
                .Overflow(UI::Overflow::Auto));
            UI::TextEditor::Build(S("output"), Output, UI::TextEditor::Options{}
                .ReadOnly()
                .ScrollPastEnd(false)
                .Height(UI::SizePixels(c_viewport))
                .FlexShrink(0));
            UI::MakeElement(S("tail"), UI::ElementOptions{}
                .Width(UI::SizeFill())
                .Height(UI::SizePixels(2000))
                .FlexShrink(0));
            UI::EndContainer();
        }
    };

    void TextEditor_ScrollAtEnd_ClampsViewportAndRoutesOverflow()
    {
        Session* app = OpenFor<TextEditorScrollLimitApp>();
        UI::TextEditor::State* output = TextEditorScrollLimitApp::Output;

        UI::TextEditor::SetText(output, S("one\ntwo"), 7);
        DO(app->Engine, "step 2");
        const Json::Value* scrolled = ErrorDetail(FAILS(app->Engine, "scroll output --by 0,300", "blocked_target"), S("blockedBy"));
        const Json::Value* scrolledId = scrolled ? Json::Get(scrolled, S("id")) : nullptr;
        CHECK(scrolledId && Json::IsString(scrolledId) && !SStr_Compare(Json::AsString(scrolledId), S("page")));

        constexpr u32 c_lines = 40;
        constexpr u32 c_capacity = c_lines * 8;
        SChar text[c_capacity] = {};
        u32 length = 0;
        for (u32 i = 0; i < c_lines; ++i)
            length += SStr_Format(text + length, c_capacity - length, i + 1 < c_lines ? S("line %u\n") : S("line %u"), i);
        UI::TextEditor::SetText(output, text, length);
        DO(app->Engine, "step 2");
        DO(app->Engine, "scroll output --by 0,10000 --wait");
        DO(app->Engine, "assert page scroll.y == 0");
        const UI::TextEditor::ViewportInfo view = UI::TextEditor::Viewport(output);
        const f32 below = (f32)c_lines * view.LineHeight
            - ((f32)view.FirstVisibleLine * view.LineHeight + view.ScrollOffsetY);
        CHECK(view.LineHeight > 0.0f && below > 2.0f * view.LineHeight && below <= (f32)TextEditorScrollLimitApp::c_viewport);
        Close(app);
    }

    void TextEditor_LargeDocument_BoundsArenaReservations()
    {
        using namespace UI::TextEditor;
        Session* app = OpenFor<TextEditorLargeEditApp>({ 640, 480 });
        State* editor = TextEditorLargeEditApp::Document;
        TextEditorLargeEditApp::Wrap = false;
        DO(app->Engine, "step 2");
        const EditorMemory baseline = EditorMemory::Sample();
        constexpr u32 mb = 1024 * 1024;
        const SArenaTemp arena = SArena_BeginScratch();
        SChar* text = SArena_PushArrayRaw<SChar>(arena.Arena, 8 * mb);
        for (u32 i = 0; i < 8 * mb; ++i) text[i] = i % 64 == 63 ? u'\n' : (SChar)(u'a' + i % 26);
        for (u32 length : { mb / 16, mb, 4 * mb, 8 * mb })
        {
            const auto checkMemory = [&]
            {
                const EditorMemory current = EditorMemory::Sample();
                const size_t index = (length / 64 + 1) * 32;
                const size_t document = length * sizeof(SChar) * 9 / 8 + index;
                CHECK(current.ReservedRows == 0);
                CHECK(current.Runs <= baseline.Runs + UI::TextCore::EditorRunLimit);
                CHECK(current.RunBytes <= baseline.RunBytes + UI::TextCore::EditorShapeMemoryBudget);
                CHECK(current.Used <= baseline.Used + document + UI::TextCore::EditorShapeMemoryBudget + 65536);
                CHECK(current.Committed <= baseline.Committed + document + 6 * mb);
                CHECK(current.Reserved <= baseline.Reserved + 2 * index + (UI::TextCore::EditorRunLimit + 34) * mb);
            };
            DO(app->Engine, "perf --reset");
            SetText(editor, text, length);
            DO(app->Engine, "step 2");
            DO(app->Engine, "perf text.requests < 64");
            checkMemory();
            const f32 line = Viewport(editor).LineHeight;
            for (u32 i = 1; i <= 12; ++i)
            {
                SetScrollY(editor, i * 32 * line);
                DO(app->Engine, "step 1");
            }
            DO(app->Engine, "perf text.runEvictions > 0");
            DO(app->Engine, "perf text.widthProbes == 0");
            CHECK(Viewport(editor).FirstVisibleLine >= 383);
            checkMemory();
            DO(app->Engine, "perf --reset");
            SetScrollY(editor, 385 * line);
            DO(app->Engine, "step 1");
            DO(app->Engine, "perf text.runMisses <= 2");
            DO(app->Engine, "perf text.runHits > 0");
            DO(app->Engine, "perf --reset");
            DO(app->Engine, "step 4");
            DO(app->Engine, "perf text.requests == 0");
            DO(app->Engine, "perf text.runEvictions == 0");
        }
        for (u32 i = 0; i < mb; ++i) text[i] = i % 512 == 511 ? u'\n' : u'w';
        SetText(editor, text, mb);
        SArena_EndScratch(arena);
        DO(app->Engine, "step 2");
        DO(app->Engine, "perf --reset");
        for (u32 i = 1; i <= 4; ++i)
        {
            SetScrollY(editor, i * 32 * Viewport(editor).LineHeight);
            DO(app->Engine, "step 1");
        }
        DO(app->Engine, "perf text.runEvictions > 0");
        CHECK(EditorMemory::Sample().RunBytes <= baseline.RunBytes + UI::TextCore::EditorShapeMemoryBudget);
        Clear(editor);
        DO(app->Engine, "step 2");
        CHECK(EditorMemory::Sample().Used <= baseline.Used + mb);
        Close(app);
    }

    void TextEditor_WrappedScroll_KeepsReflowMetricsAfterEviction()
    {
        using namespace UI::TextEditor;
        Session* app = OpenFor<TextEditorLargeEditApp>({ 400, 300 });
        State* editor = TextEditorLargeEditApp::Document;
        const SArenaTemp arena = SArena_BeginScratch();
        constexpr u32 count = 5000;
        SChar* text = SArena_PushArrayRaw<SChar>(arena.Arena, count * 16);
        u32 length = 0;
        for (u32 i = 0; i < count; ++i) length += SStr_Format(text + length, 16, S("line %u\n"), i);
        const EditorMemory baseline = EditorMemory::Sample();
        SArena_TakePeakLiveCount();
        SetText(editor, text, length);
        SArena_EndScratch(arena);
        DO(app->Engine, "step 3");
        CHECK(EditorMemory::Sample().SharedShapeBytes == baseline.SharedShapeBytes);
        CHECK(SArena_TakePeakLiveCount() < SArena_LiveCount() + 100);
        DO(app->Engine, "perf --reset");
        SetScrollY(editor, 4000 * Viewport(editor).LineHeight);
        DO(app->Engine, "step 2");
        DO(app->Engine, "perf text.runEvictions > 0");
        CHECK(EditorMemory::Sample().Reserved <= baseline.Reserved + (200u << 20));
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "resize 390x300");
        DO(app->Engine, "step 3");
        DO(app->Engine, "perf text.paragraphs >= 5000");
        DO(app->Engine, "perf text.requests == 0");
        TextEditorLargeEditApp::Wrap = false;
        DO(app->Engine, "step 2");
        CHECK(Viewport(editor).TotalVisualRows == count + 1);
        CHECK(EditorMemory::Sample().ReservedRows == 0);
        Close(app);
    }

    void TextEditor_WrappedDuplicates_ReuseMetricsAfterOriginalChanges()
    {
        using namespace UI::TextEditor;
        Session* app = OpenFor<TextEditorLargeEditApp>({ 320, 200 });
        State* editor = TextEditorLargeEditApp::Document;
        constexpr u32 length = 1024 * 64;
        const SArenaTemp arena = SArena_BeginScratch();
        SChar* text = SArena_PushArrayRaw<SChar>(arena.Arena, length);
        for (u32 i = 0; i < length; ++i) text[i] = i % 64 == 63 ? u'\n' : (i % 128 < 64 ? u'W' : u'i');
        DO(app->Engine, "perf --reset");
        SetText(editor, text, length);
        SArena_EndScratch(arena);
        DO(app->Engine, "step 3");
        DO(app->Engine, "perf text.shaped < 10");
        const u32 rows = Viewport(editor).TotalVisualRows;
        CHECK(rows > 1025);
        CHECK(ReplaceRange(editor, 0, 128, nullptr, 0));
        DO(app->Engine, "step 2");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "resize 380x200");
        DO(app->Engine, "resize 320x200");
        DO(app->Engine, "step 3");
        DO(app->Engine, "perf text.paragraphs >= 1023");
        DO(app->Engine, "perf text.shaped == 0");
        CHECK(Viewport(editor).TotalVisualRows == rows - (rows - 1) / 512);
        Close(app);
    }

    struct TextEditorFontReuseApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline bool Narrow = false;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Editor = UI::TextEditor::MakeState();
            Narrow = false;
            const SChar* text = S("A paragraph long enough to wrap differently at two widths, in a font the editor names.\nAnd a second one.");
            UI::TextEditor::SetText(Editor, text, SStr_Length(text));
        }

        static void Shutdown() { UI::TextEditor::ReleaseState(Editor); }

        static void Build()
        {
            static const Font::Family editorFamily = Font::FamilyOf(S("Consolas"));
            if (UI::Button::Build(S("narrow"), SString_Literal(UI::GetArena(), S("Narrow"))).Activated()) Narrow = !Narrow;
            UI::TextEditor::Build(S("editor"), Editor,
                UI::TextEditor::Options{}.Width(UI::SizePixels(Narrow ? 160 : 400)).Height(UI::SizePixels(300)).FontFamily(editorFamily));
        }
    };

    void TextEditor_WidthChanges_ReuseNamedFont()
    {
        Session* app = OpenFor<TextEditorFontReuseApp>();
        DO(app->Engine, "wait");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "step 3");
        DO(app->Engine, "perf text.requests == 0");
        DO(app->Engine, "click narrow --wait");
        DO(app->Engine, "click narrow --wait");
        DO(app->Engine, "perf text.requests == 0");
        Close(app);
    }

    struct TextEditorReplaceRangeApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline f32 LineHeightMult = 0.0f;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            LineHeightMult = 0.0f;
            Editor = UI::TextEditor::MakeState(1024);
            UI::TextEditor::SetText(Editor, S("alpha\nbeta\ngamma"), 16);
        }

        static void Shutdown() { UI::TextEditor::ReleaseState(Editor); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column());
            {
                if (UI::Button::Build(S("replace_btn"), SString_Literal(frame, S("Replace"))).Activated())
                {
                    UI::TextEditor::ReplaceRange(Editor, 6, 10, S("// beta"), 7);
                    UI::TextEditor::SelectRange(Editor, 6, 13, true);
                }
                UI::TextEditor::Build(S("ed"), Editor,
                    UI::TextEditor::Options{}.FontSize(14).LineHeight(LineHeightMult).Width(UI::SizeFill()).Height(UI::SizePixels(200)));
                if (UI::Button::Build(S("shrink_after_btn"), SString_Literal(frame, S("Shrink"))).Activated())
                {
                    UI::TextEditor::ReplaceRange(Editor, 0, 19, S("ok"), 2);
                    CHECK(!UI::TextEditor::CaretRect(Editor, 0));
                }
            }
            UI::EndContainer();
        }
    };

    void TextEditor_EditDeltas_TrackHistoryAndInvalidateOnReset()
    {
        using namespace UI::TextEditor;
        Session* app = OpenFor<TextEditorReplaceRangeApp>();
        State* editor = TextEditorReplaceRangeApp::Editor;
        const u64 base = Revision(editor);
        EditDelta edits[64] = {};
        CHECK(EditsSince(editor, base, nullptr, 0).Or(UINT32_MAX) == 0);
        CHECK(!EditsSince(editor, base + 1, edits, 64));
        CHECK(!ReplaceRange(editor, 6, 6, nullptr, 0));
        CHECK(ReplaceRange(editor, 6, 11, S("a\nb\nc"), 5));
        CHECK(ReplaceRange(editor, 10, 10, S("!"), 1));
        CHECK(ReplaceRange(editor, 0, 1, S("A"), 1));
        CHECK(!EditsSince(editor, base, nullptr, 3));
        CHECK(!EditsSince(editor, base, edits, 2));
        CHECK(EditsSince(editor, base, edits, 64).Or(UINT32_MAX) == 3);
        CHECK(edits[0].Revision == base + 1 && edits[0].StartOffset == 6 && edits[0].StartLine == 1);
        CHECK(edits[0].OldLength == 5 && edits[0].NewLength == 5);
        CHECK(edits[0].OldLineCount == 1 && edits[0].NewLineCount == 2);
        CHECK(edits[1].StartLine == 3 && edits[2].StartLine == 0);
        CHECK(EditsSince(editor, base + 1, edits, 2).Or(UINT32_MAX) == 2 && edits[0].StartOffset == 10);

        const u64 beforeBulk = Revision(editor);
        CHECK(ReplaceAll(editor, S("!"), 1, S("?"), 1) == 1);
        CHECK(!EditsSince(editor, beforeBulk, edits, 64));
        const u64 beforeReset = Revision(editor);
        SetText(editor, S("new"), 3);
        CHECK(!EditsSince(editor, beforeReset, edits, 64));
        const u64 beforeClear = Revision(editor);
        Clear(editor);
        CHECK(!EditsSince(editor, beforeClear, edits, 64));
        const u64 empty = Revision(editor);
        for (u32 i = 0; i < 65; i++) CHECK(ReplaceRange(editor, i, i, S("\n"), 1));
        CHECK(!EditsSince(editor, empty, edits, 64));
        CHECK(EditsSince(editor, empty + 1, edits, 64).Or(UINT32_MAX) == 64);
        CHECK(edits[0].Revision == empty + 2 && edits[0].StartLine == 1);
        CHECK(edits[63].Revision == Revision(editor) && edits[63].StartLine == 64);

        SetText(editor, S("a\n\U0001F600\nb"), 6);
        const u64 beforeTyping = Revision(editor);
        SelectRange(editor, 2, 5);
        DO(app->Engine, "step 2");
        DO(app->Engine, "type X");
        DO(app->Engine, "type Y");
        DO(app->Engine, "type Z");
        DO(app->Engine, "key --action edit.undo");
        DO(app->Engine, "key --action edit.redo");
        CHECK(EditsSince(editor, beforeTyping, edits, 5).Or(UINT32_MAX) == 5);
        CHECK(edits[0].StartOffset == 2 && edits[0].OldLength == 3 && edits[0].OldLineCount == 1);
        CHECK(edits[1].StartOffset == 3 && edits[1].StartLine == 1 && edits[1].NewLength == 1);
        CHECK(edits[2].StartOffset == 4 && edits[2].NewLength == 1);
        CHECK(edits[3].StartOffset == 3 && edits[3].OldLength == 2 && edits[3].NewLength == 0);
        CHECK(edits[4].StartOffset == 3 && edits[4].OldLength == 0 && edits[4].NewLength == 2);
        CHECK(edits[4].Revision == Revision(editor));
        Close(app);
    }

    void TextEditor_ReplaceRange_SupportsUndoAfterBuild()
    {
        Session* app = OpenFor<TextEditorReplaceRangeApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        const f32 naturalLineHeight = UI::TextEditor::Viewport(TextEditorReplaceRangeApp::Editor).LineHeight;
        TextEditorReplaceRangeApp::LineHeightMult = 1.6f;
        DO(engine, "step 2");
        const f32 expandedLineHeight = UI::TextEditor::Viewport(TextEditorReplaceRangeApp::Editor).LineHeight;
        CHECK(expandedLineHeight > naturalLineHeight);
        CHECK(expandedLineHeight >= 22.0f);
        DO(engine, "click replace_btn --wait");
        CHECK(SStr_Compare(UI::TextEditor::Text(TextEditorReplaceRangeApp::Editor).Data, S("alpha\n// beta\ngamma")) == 0);
        DO(engine, "key --action edit.undo --wait");
        CHECK(SStr_Compare(UI::TextEditor::Text(TextEditorReplaceRangeApp::Editor).Data, S("alpha\nbeta\ngamma")) == 0);
        DO(engine, "key --action edit.redo --wait");
        CHECK(SStr_Compare(UI::TextEditor::Text(TextEditorReplaceRangeApp::Editor).Data, S("alpha\n// beta\ngamma")) == 0);

        DO(engine, "perf --reset");
        DO(engine, "click shrink_after_btn --wait");
        DO(engine, "perf text.indexed == 2");
        DO(engine, "perf text.paragraphs == 1");
        CHECK(SStr_Compare(UI::TextEditor::Text(TextEditorReplaceRangeApp::Editor).Data, S("ok")) == 0);
        DO(engine, "click ed --wait");
        DO(engine, "key --action edit.undo --wait");
        CHECK(SStr_Compare(UI::TextEditor::Text(TextEditorReplaceRangeApp::Editor).Data, S("alpha\n// beta\ngamma")) == 0);
        Close(app);
    }

    struct TextEditorFindBarApp
    {
        static inline i32 RadioSel = 0;
        static inline UI::Sheet::State* TopSheet = nullptr;
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline UI::TextEditor::FindBarState* FindBar = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            TopSheet = UI::Sheet::MakeState();
            Editor = UI::TextEditor::MakeState();
            FindBar = UI::TextEditor::MakeFindBarState();
            const SChar* doc = S("foo Foo foobar foo");
            UI::TextEditor::SetText(Editor, doc, (u32)SStr_Length(doc));
        }

        static void Shutdown()
        {
            UI::Sheet::ReleaseState(TopSheet);
            UI::TextEditor::ReleaseFindBarState(FindBar);
            UI::TextEditor::ReleaseState(Editor);
            TopSheet = nullptr;
            FindBar = nullptr;
            Editor = nullptr;
        }

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(16)).Gap(10));

            const RadioGroup::Item items[] = {
                { .Label = SString_Literal(arena, S("Fast")), .Description = SString_Literal(arena, S("Runs locally in milliseconds")) },
                { .Label = SString_Literal(arena, S("Thorough")), .Description = SString_Literal(arena, S("Full verification suite")) },
            };
            const RadioGroup::Result rr = RadioGroup::Build(S("modes"), items, 2, RadioSel);
            if (rr.Changed) RadioSel = rr.Selected;

            BeginContainer(S("bar_btns"), ElementOptions{}.Row().Gap(8).Height(SizeFit()));
            if (Button::Build(S("open_sheet"), SString_Literal(arena, S("Top Sheet"))).Activated()) Sheet::Open(TopSheet);
            if (Button::Build(S("open_find"), SString_Literal(arena, S("Find"))).Activated()) TextEditor::OpenFindBar(FindBar, false);
            EndContainer();

            TextEditor::BuildFindBar(S("find_bar"), Editor, FindBar);
            TextEditor::Build(S("editor"), Editor, TextEditor::Options{}.Width(SizeFill()).Height(SizePixels(160)));

            Sheet::Begin(S("top_sheet"), TopSheet, Sheet::Options{}.Side(Sheet::Side::Top).Title(S("Announcements")).Height(SizePixels(140)));
            if (Sheet::AcceptsContent(TopSheet))
            {
                Text(S("sheet_msg"), SString_Literal(arena, S("Anchored to top")));
            }
            Sheet::End(TopSheet);

            EndContainer();
        }
    };

    static void CheckRadioDescriptions(Automation::Engine* engine)
    {
        DO(engine, "assert __item:0 description == \"Runs locally in milliseconds\"");
        DO(engine, "assert __item:1 description == \"Full verification suite\"");
        DO(engine, "click __item:1");
        CHECK(TextEditorFindBarApp::RadioSel == 1);
    }

    static void CheckTopSheet(Automation::Engine* engine)
    {
        DO(engine, "click open_sheet --wait");
        DO(engine, "assert top_sheet open == true");
        DO(engine, "assert top_sheet side == top");
        DO(engine, "assert top_sheet geometry.border.y == 0");
        DO(engine, "assert top_sheet geometry.border.width == 760");
        DO(engine, "click __close --in top_sheet --wait");
        DO(engine, "assert top_sheet missing");
    }

    static void CheckFindBar(Automation::Engine* engine)
    {
        CHECK(!UI::TextEditor::IsFindBarOpen(TextEditorFindBarApp::FindBar));
        DO(engine, "click open_find");
        CHECK(UI::TextEditor::IsFindBarOpen(TextEditorFindBarApp::FindBar));
        DO(engine, "type __find_query foo");
        DO(engine, "assert find_bar matchCount == 4");
        DO(engine, "assert find_bar currentMatch == 1");

        DO(engine, "key Enter --wait");
        DO(engine, "assert find_bar currentMatch == 2");
        DO(engine, "assert __find_count text == \"2 of 4\"");
        DO(engine, "key Shift+Enter --wait");
        DO(engine, "assert find_bar currentMatch == 1");
        DO(engine, "assert __find_count text == \"1 of 4\"");

        DO(engine, "click __find_case");
        DO(engine, "assert find_bar caseSensitive == true");
        DO(engine, "assert find_bar matchCount == 3");
        DO(engine, "click __find_word");
        DO(engine, "assert find_bar wholeWord == true");
        DO(engine, "assert find_bar matchCount == 2");

        DO(engine, "click __toggle_replace");
        DO(engine, "assert find_bar showReplace == true");
        DO(engine, "type __replace_input baz");
        DO(engine, "click __replace_one");
        DO(engine, "assert find_bar matchCount == 1");
        CHECK(SStr_Compare(UI::TextEditor::Text(TextEditorFindBarApp::Editor).Data, S("baz Foo foobar foo")) == 0);
        DO(engine, "click __replace_all");
        DO(engine, "assert find_bar matchCount == 0");
        CHECK(SStr_Compare(UI::TextEditor::Text(TextEditorFindBarApp::Editor).Data, S("baz Foo foobar baz")) == 0);

        DO(engine, "click __find_query");
        DO(engine, "key Escape --wait");
        CHECK(!UI::TextEditor::IsFindBarOpen(TextEditorFindBarApp::FindBar));
        DO(engine, "assert find_bar missing");
        DO(engine, "click open_find");
        DO(engine, "assert find_bar showReplace == false");
    }

    void TextEditor_FindBarNavigation_FiltersAndReplacesMatches()
    {
        TextEditorFindBarApp::RadioSel = 0;

        Session* app = OpenFor<TextEditorFindBarApp>({ 760, 520 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");

        CheckRadioDescriptions(engine);
        CheckTopSheet(engine);
        CheckFindBar(engine);
        Close(app);
    }

    struct TextEditorGutterScrollApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline Rect32 LeftEdgeLane = {};
        static inline Rect32 LeftEdgeBand = {};
        static inline Rect32 BeforeNumLane = {};
        static inline Rect32 AfterNumLane = {};
        static inline Rect32 Line0Rect = {};
        static inline Rect32 Line1Rect = {};
        static inline Rect32 Line2Rect = {};
        static inline Rect32 Line9Rect = {};
        static inline i32 Bnd0 = 0;
        static inline i32 BndEnd = 0;
        static inline u32 DrawCalls = 0;
        static inline u32 DrawOrderMask = 0;
        static inline bool ShowLineNumbers = true;
        static inline bool OnlyLeftEdge = false;
        static inline bool OnlyBeforeNum = false;
        static inline bool PinOutOfRangeScroll = false;
        static inline bool Wrap = false;
        static inline Opt<Rect32> Anchor = {};
        static inline Opt<u32> Hit = {};

        static void DrawLeftEdge(void*, const UI::TextEditor::GutterDrawContext& ctx)
        {
            LeftEdgeLane = ctx.LaneRect;
            LeftEdgeBand = ctx.BandRect;
            Renderer::FillRect(ctx.LaneRect, Color(16, 192, 64, 255));
            DrawOrderMask = (DrawOrderMask << 4) | 1u;
            DrawCalls++;
        }

        static void DrawBeforeNum(void*, const UI::TextEditor::GutterDrawContext& ctx)
        {
            BeforeNumLane = ctx.LaneRect;
            DrawOrderMask = (DrawOrderMask << 4) | 2u;
            DrawCalls++;
        }

        static void DrawAfterNum(void*, const UI::TextEditor::GutterDrawContext& ctx)
        {
            AfterNumLane = ctx.LaneRect;
            Line0Rect = ctx.LineRect(0);
            Line1Rect = ctx.LineRect(1);
            Line2Rect = ctx.LineRect(2);
            Line9Rect = ctx.LineRect(9);
            Bnd0 = ctx.BoundaryY(0);
            BndEnd = ctx.BoundaryY(ctx.LineCount);
            DrawOrderMask = (DrawOrderMask << 4) | 3u;
            DrawCalls++;
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Editor = UI::TextEditor::MakeState(1024);
            const SChar* text = S(
                "line0_with_a_very_long_horizontal_tail_that_exceeds_the_editor_viewport_width_by_far\n"
                "line1\nline2\nline3\nline4\nline5\nline6\nline7\nline8\nline9");
            UI::TextEditor::SetText(Editor, text, SStr_Length(text));
            LeftEdgeLane = {};
            LeftEdgeBand = {};
            BeforeNumLane = {};
            AfterNumLane = {};
            Line0Rect = {};
            Line1Rect = {};
            Line2Rect = {};
            Line9Rect = {};
            Bnd0 = 0;
            BndEnd = 0;
            DrawCalls = 0;
            DrawOrderMask = 0;
            ShowLineNumbers = true;
            OnlyLeftEdge = false;
            OnlyBeforeNum = false;
            PinOutOfRangeScroll = false;
            Wrap = false;
        }

        static void Shutdown()
        {
            UI::TextEditor::ReleaseState(Editor);
            Editor = nullptr;
        }

        static void Build()
        {
            const UI::TextEditor::LineGap gaps[] = {
                { 0, 1, Color(40, 40, 40, 255) },
                { 2, 2, Color(50, 50, 50, 255) },
                { 10, 1, Color(60, 60, 60, 255) },
            };
            const UI::TextEditor::GutterColumn allCols[] = {
                { UI::TextEditor::GutterSide::BeforeNumbers, 10, 4, DrawBeforeNum, nullptr },
                { UI::TextEditor::GutterSide::AfterNumbers, 8, 6, DrawAfterNum, nullptr },
                { UI::TextEditor::GutterSide::LeftEdge, 0, 0, DrawLeftEdge, nullptr },
            };
            const UI::TextEditor::GutterColumn leftOnly[] = {
                { UI::TextEditor::GutterSide::LeftEdge, 0, 0, DrawLeftEdge, nullptr },
            };
            const UI::TextEditor::GutterColumn beforeOnly[] = {
                { UI::TextEditor::GutterSide::BeforeNumbers, 10, 12, DrawBeforeNum, nullptr },
                { UI::TextEditor::GutterSide::LeftEdge, 0, 0, DrawLeftEdge, nullptr },
            };
            const UI::TextEditor::GutterColumn* cols = OnlyLeftEdge ? leftOnly : (OnlyBeforeNum ? beforeOnly : allCols);
            const u32 colCount = OnlyLeftEdge ? 1u : (OnlyBeforeNum ? 2u : 3u);

            DrawOrderMask = 0;
            if (PinOutOfRangeScroll) UI::TextEditor::SetScroll(Editor, 99999.0f, 99999.0f);

            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Overflow(UI::Overflow::Scroll));
            UI::TextEditor::Build(S("ed"), Editor,
                UI::TextEditor::Options{}
                    .FlexShrink(0)
                    .Width(UI::SizePixels(360))
                    .Height(UI::SizePixels(120))
                    .WrapText(Wrap)
                    .LineNumbers(ShowLineNumbers)
                    .GutterPadding(4, 4)
                    .HideScrollbar(true)
                    .ScrollPastEnd(false)
                    .LineGaps(gaps, 3)
                    .GutterColumns(cols, colCount));
            Anchor = UI::TextEditor::CaretRect(Editor, Wrap ? 62 : 18);
            if (Anchor)
            {
                const i32 y = Anchor->Bottom - 3;
                Hit = UI::TextEditor::OffsetAtPoint(Editor, { Anchor->Left, y });
                if (!Wrap && !OnlyLeftEdge)
                {
                    CHECK(!UI::TextEditor::OffsetAtPoint(Editor, { BeforeNumLane.Left, y }));
                    CHECK(!UI::TextEditor::OffsetAtPoint(Editor, { Anchor->Left, Anchor->Top - 2 }));
                }
                CHECK(!UI::TextEditor::CaretRect(Editor, UINT32_MAX));
            }
            UI::BeginContainer(S("tail"), UI::ElementOptions{}.Height(UI::SizePixels(200)).FlexShrink(0));
            UI::EndContainer();
            UI::EndContainer();

            if (PinOutOfRangeScroll) UI::TextEditor::SetScroll(Editor, 99999.0f, 99999.0f);
        }
    };

    void TextEditor_LineGaps_AlignGutterAndScrollWithVisualRows()
    {
        {
            const SArenaTemp scratch = SArena_BeginScratch();
            UI::TextCore::Layout fakeLayout = {};
            UI::TextCore::Line lines[4] = {};
            for (u32 i = 0; i < 4; i++) { lines[i].ParagraphIndex = i; lines[i].HardBreak = 1; }
            fakeLayout.StoredLines = lines;
            fakeLayout.LineCount = 4;
            fakeLayout.ParagraphCount = 4;
            fakeLayout.LineHeight = 20.0f;

            const UI::TextCore::LineMap idMap = UI::TextCore::BuildLineMap(scratch.Arena, &fakeLayout);
            CHECK(idMap.IsIdentity() && idMap.TotalRows() == 4);
            CHECK(UI::TextCore::VisualRowOfLine(idMap, 2) == 2);

            const UI::TextLineGap gaps[] = { { 2, 3, {} }, { 0, 1, {} }, { 4, 2, {} } };
            const UI::TextCore::LineMap gapMap = UI::TextCore::BuildLineMap(scratch.Arena, &fakeLayout, gaps, 3);
            CHECK(!gapMap.IsIdentity() && gapMap.GapCount == 3 && gapMap.TotalGapRows == 6 && gapMap.TotalRows() == 10);
            CHECK(UI::TextCore::VisualRowOfLine(gapMap, 0) == 1);
            CHECK(UI::TextCore::VisualRowOfLine(gapMap, 1) == 2);
            CHECK(UI::TextCore::VisualRowOfLine(gapMap, 2) == 6);
            CHECK(UI::TextCore::VisualRowOfLine(gapMap, 3) == 7);

            const UI::TextCore::LineHit hitAbove = UI::TextCore::LineAtVisualRow(gapMap, -1, 4);
            CHECK(!hitAbove.InGap && hitAbove.BeforeFirst && hitAbove.WrappedLine == 0);
            const UI::TextCore::LineHit hitGap0 = UI::TextCore::LineAtVisualRow(gapMap, 0, 4);
            CHECK(hitGap0.InGap && hitGap0.BeforeFirst && hitGap0.WrappedLine == 0);
            const UI::TextCore::LineHit hitLine2 = UI::TextCore::LineAtVisualRow(gapMap, 6, 4);
            CHECK(!hitLine2.InGap && !hitLine2.BeforeFirst && hitLine2.WrappedLine == 2);
            const UI::TextCore::LineHit hitMidGap = UI::TextCore::LineAtVisualRow(gapMap, 4, 4);
            CHECK(hitMidGap.InGap && !hitMidGap.BeforeFirst && hitMidGap.WrappedLine == 1);
            const UI::TextCore::LineHit hitTrailGap = UI::TextCore::LineAtVisualRow(gapMap, 8, 4);
            CHECK(hitTrailGap.InGap && !hitTrailGap.BeforeFirst && hitTrailGap.WrappedLine == 3);
            const UI::TextCore::LineHit hitPastEnd = UI::TextCore::LineAtVisualRow(gapMap, 10, 4);
            CHECK(!hitPastEnd.InGap && !hitPastEnd.BeforeFirst && hitPastEnd.WrappedLine == 3);

            u32 visFirst = 0, visLast = 0;
            UI::TextCore::VisibleLineRange(gapMap, 2, 7, 4, &visFirst, &visLast);
            CHECK(visFirst == 1 && visLast == 3);
            SArena_EndScratch(scratch);
        }

        Session* app = OpenFor<TextEditorGutterScrollApp>({ 480, 240 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");
        DO(engine, "assert ed lineGaps == 3");
        DO(engine, "assert ed gutterColumns == 3");
        DO(engine, "assert ed lineNumbers == true");

        const UI::TextEditor::ViewportInfo vp0 = UI::TextEditor::Viewport(TextEditorGutterScrollApp::Editor);
        CHECK(vp0.TotalVisualRows == 14);
        CHECK(vp0.LineHeight > 0.0f);
        CHECK(vp0.ContentHeight >= vp0.LineHeight * 13.5f);
        CHECK(TextEditorGutterScrollApp::DrawCalls >= 3);
        CHECK(TextEditorGutterScrollApp::DrawOrderMask == 0x123u);
        CHECK(TextEditorGutterScrollApp::LeftEdgeLane.Left <= TextEditorGutterScrollApp::BeforeNumLane.Left);
        CHECK(TextEditorGutterScrollApp::LeftEdgeBand.Right == TextEditorGutterScrollApp::LeftEdgeLane.Right);
        CHECK(TextEditorGutterScrollApp::BeforeNumLane.Right < TextEditorGutterScrollApp::AfterNumLane.Left);
        CHECK(TextEditorGutterScrollApp::AfterNumLane.Right - TextEditorGutterScrollApp::AfterNumLane.Left == 8);
        CHECK(TextEditorGutterScrollApp::Bnd0 == TextEditorGutterScrollApp::Line0Rect.Top);
        const auto anchor = TextEditorGutterScrollApp::Anchor;
        CHECK(anchor && anchor->Top == TextEditorGutterScrollApp::Line0Rect.Top);
        CHECK(anchor->Left > TextEditorGutterScrollApp::AfterNumLane.Right);
        CHECK(TextEditorGutterScrollApp::Hit.Or(UINT32_MAX) == 18);
        CHECK(TextEditorGutterScrollApp::Line2Rect.Top > TextEditorGutterScrollApp::Line1Rect.Bottom);
        const i32 trailGapPx = TextEditorGutterScrollApp::BndEnd - TextEditorGutterScrollApp::Line9Rect.Bottom;
        CHECK(trailGapPx >= (i32)floorf(vp0.LineHeight) && trailGapPx <= (i32)ceilf(vp0.LineHeight));

        UI::TextEditor::SetScrollY(TextEditorGutterScrollApp::Editor, vp0.LineHeight * 1.5f);
        DO(engine, "step 2");
        const UI::TextEditor::ViewportInfo vpFrac = UI::TextEditor::Viewport(TextEditorGutterScrollApp::Editor);
        CHECK(vpFrac.ScrollOffsetY > 1.0f);
        {
            const i32 probeX = TextEditorGutterScrollApp::LeftEdgeLane.Left + 3;
            const i32 probeY = TextEditorGutterScrollApp::LeftEdgeLane.Bottom - (i32)ceilf(vpFrac.ScrollOffsetY) - 2;
            SChar cmd[64] = {};
            SStr_Format(cmd, S("ink --at %d,%d"), probeX, probeY);
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(engine, cmd)), S("color"));
            CHECK(color && Json::IsString(color) && SStr_Compare(Json::AsString(color), S("#10c040ff")) == 0);
        }

        const f32 smallTarget = vpFrac.ScrollY + 0.15f;
        UI::TextEditor::SetScroll(TextEditorGutterScrollApp::Editor, smallTarget, 60.0f);
        DO(engine, "step 2");
        const UI::TextEditor::ViewportInfo vpSmall = UI::TextEditor::Viewport(TextEditorGutterScrollApp::Editor);
        CHECK(fabsf(vpSmall.ScrollY - smallTarget) < 0.05f);
        CHECK(fabsf(vpSmall.ScrollX - 60.0f) < 0.5f);
        const auto scrolled = TextEditorGutterScrollApp::Anchor;
        CHECK(scrolled && scrolled->Left == anchor->Left - 60);
        CHECK(abs(scrolled->Top - anchor->Top + (i32)roundf(vpSmall.ScrollY)) <= 1);
        CHECK(TextEditorGutterScrollApp::Hit.Or(UINT32_MAX) == 18);

        TextEditorGutterScrollApp::PinOutOfRangeScroll = true;
        DO(engine, "wait");
        const UI::TextEditor::ViewportInfo vpMax = UI::TextEditor::Viewport(TextEditorGutterScrollApp::Editor);
        CHECK(vpMax.ScrollY > vpFrac.ScrollY && vpMax.ScrollY <= vpMax.ContentHeight);
        CHECK(vpMax.ScrollX > 0.0f);
        TextEditorGutterScrollApp::PinOutOfRangeScroll = false;

        TextEditorGutterScrollApp::ShowLineNumbers = false;
        TextEditorGutterScrollApp::OnlyBeforeNum = true;
        DO(engine, "step 2");
        CHECK(TextEditorGutterScrollApp::LeftEdgeBand.Right - TextEditorGutterScrollApp::BeforeNumLane.Right == 4);

        TextEditorGutterScrollApp::OnlyBeforeNum = false;
        TextEditorGutterScrollApp::OnlyLeftEdge = true;
        DO(engine, "step 2");
        CHECK(TextEditorGutterScrollApp::LeftEdgeLane.Right < 40);
        {
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(engine, S("ink --at 120,40"))), S("color"));
            CHECK(!color || !Json::IsString(color) || SStr_Compare(Json::AsString(color), S("#10c040ff")) != 0);
        }

        UI::TextEditor::SetScroll(TextEditorGutterScrollApp::Editor, 0.0f, 0.0f);
        DO(engine, "step 2");
        CHECK(UI::TextEditor::Viewport(TextEditorGutterScrollApp::Editor).ScrollY < 0.5f);
        CHECK(UI::TextEditor::Viewport(TextEditorGutterScrollApp::Editor).ScrollX < 0.5f);

        TextEditorGutterScrollApp::Wrap = true;
        DO(engine, "step 3");
        CHECK(TextEditorGutterScrollApp::Anchor && TextEditorGutterScrollApp::Anchor->Top > anchor->Top);
        CHECK(TextEditorGutterScrollApp::Hit.Or(UINT32_MAX) == 62);
        const i32 wrappedTop = TextEditorGutterScrollApp::Anchor->Top;
        DO(engine, "scroll root --by 0,12 --unit pixel --wait");
        DO(engine, "assert root scroll.y == 12");
        DO(engine, "step 1");
        CHECK(TextEditorGutterScrollApp::Anchor && TextEditorGutterScrollApp::Anchor->Top == wrappedTop - 12);
        CHECK(TextEditorGutterScrollApp::Hit.Or(UINT32_MAX) == 62);

        Close(app);
    }
}
