#include "tests/ui/support.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/components/internal/text_core.h"

namespace UiTests
{
    struct TextCorePreparedRangeApp
    {
        static inline SArena* Arena = nullptr;
        static inline bool Done = false;
        static inline bool Kept = false;

        static void Build()
        {
            if (Done) return;
            Done = true;
            Arena = SArena_Create({ .Name = "prepared ranges" });
            UI::TextCore::State* state = UI::TextCore::MakeState();
            UI::TextCore::SetText(state, S("prepared"), 8);
            const UI::TextCore::Layout* layout = UI::TextCore::ResolveLayout(state, UI::GetArena(), 0.0f, { nullptr, 14 });
            UI::TextCore::PreparedLines prepared = {};
            UI::TextCore::PrepareLines(layout, 0, layout ? layout->LineCount : 0, &prepared, Arena);
            UI::TextCore::ShapedRange before = {};
            const bool hadRange = UI::TextCore::GetShapedRange(layout, 0, &prepared, &before);
            const f32 width = hadRange && before.Text ? UI::TextCore::Measure(*before.Text, 0, 8) : 0.0f;
            UI::TextCore::ReleaseState(state);

            UI::TextCore::ShapedRange after = {};
            Kept = hadRange && UI::TextCore::GetShapedRange(layout, 0, &prepared, &after)
                && after.Text == before.Text && width > 0.0f && UI::TextCore::Measure(*after.Text, 0, 8) == width
                && SStr_Compare(UI::TextCore::RunText(*after.Text), S("prepared")) == 0;
            UI::TextCore::ReleasePreparedLines(&prepared);
            SArena_Release(Arena);
            Arena = nullptr;
        }
    };

    void TextCore_ReleasedState_KeepsPreparedRangesValid()
    {
        TextCorePreparedRangeApp::Done = false;
        TextCorePreparedRangeApp::Kept = false;
        Session* app = OpenFor<TextCorePreparedRangeApp>();
        DO(app->Engine, "wait");
        CHECK(TextCorePreparedRangeApp::Done && TextCorePreparedRangeApp::Kept);
        Close(app);
    }

    struct TextCoreWrappingApp
    {
        static void Build()
        {
            using namespace UI::TextCore;
            State* state = MakeState({ .Editable = true, .Multiline = true });
            const SChar* text = S("W\nW  W\nW\tW\n\nW    ");
            SetText(state, text, SStr_Length(text));
            const Renderer::FontSpec font = { nullptr, 16 };
            const f32 width = ResolveLayout(state, UI::GetArena(), 0, font)->LineAt(0).Width;
            const Layout* layout = ResolveLayout(state, UI::GetArena(), width, font);
            const u32 starts[] = { 0, 2, 5, 7, 9, 11, 12 };
            const u32 ends[] = { 1, 5, 6, 9, 10, 11, 17 };
            CHECK(layout->LineCount == LoopUI::ArrayCount(starts));
            for (u32 i = 0; i < layout->LineCount && i < LoopUI::ArrayCount(starts); i++)
            {
                const Line line = layout->LineAt(i);
                CHECK(line.Start == starts[i]);
                CHECK(line.Length == (i == 5 ? 0u : 1u));
                CHECK(layout->ConsumedEnd(i) == ends[i]);
                CHECK(line.HardBreak == (i != 1 && i != 3));
            }
            CHECK(CaretFromIndex(layout, 4).LineIndex == 1);
            CHECK(CaretFromIndex(layout, 4).X == CaretFromIndex(layout, 3).X);
            CHECK(CaretFromIndex(layout, 5).X == 0.0f);
            CHECK(CaretFromIndex(layout, layout->TextLength).X == width);
            const Block block = PlaceBlock(layout, { 0, 0, 200, 300 }, layout->LineHeight, Renderer::TextAlign::TopLeft);
            CHECK(IndexAt(block, { 100, LineRect(block, 1).Top + 1 }) == 3);

            SetText(state, S("e\u0301WWWW"), 6);
            layout = ResolveLayout(state, UI::GetArena(), 1.0f, font);
            CHECK(layout->LineCount > 2);
            CHECK(layout->LineAt(0).Length == 2);
            CHECK(layout->LineCount > 1 && layout->LineAt(1).Start == 2 && layout->LineAt(1).Length == 1);
            ReleaseState(state);

            state = MakeState();
            SetText(state, S("longword"), 8);
            layout = ResolveLayout(state, UI::GetArena(), 1.0f, font);
            CHECK(layout->LineCount == 1 && layout->LineAt(0).Length == 8);
            ReleaseState(state);
        }
    };

    void TextCore_Wrapping_PreservesBreaksAndCaretPositions()
    {
        Session* app = OpenFor<TextCoreWrappingApp>();
        DO(app->Engine, "wait");
        Close(app);
    }

    struct TextCoreReusedLinesApp
    {
        static inline bool Done = false;
        static inline bool Matched = false;

        static bool SameLines(const UI::TextCore::Layout* a, const UI::TextCore::Layout* b)
        {
            if (!a || !b || a->LineCount != b->LineCount) return false;
            for (u32 i = 0; i < a->LineCount; i++)
            {
                const auto x = a->LineAt(i);
                const auto y = b->LineAt(i);
                if (x.Start != y.Start || x.Length != y.Length || x.ParagraphIndex != y.ParagraphIndex
                    || x.HardBreak != y.HardBreak || fabsf(x.Width - y.Width) >= 0.01f
                    || a->ConsumedEnd(i) != b->ConsumedEnd(i)) return false;
            }
            return true;
        }

        static void Build()
        {
            if (Done) return;
            Done = true;
            const SArenaTemp scratch = SArena_BeginScratch();
            UI::TextCore::State* kept = UI::TextCore::MakeState();
            const SChar* texts[] = {
                S("first paragraph wraps over a few lines here\nsecond one wraps as well, more than once\nthird"),
                S("XX first paragraph wraps over a few lines here\nsecond one wraps as well, more than once\nthird"),
                S("XX first\nsecond one wraps as well, more than once\nthird"),
                S("XX first\nsecond one wraps as well, more than once\nthird and a new tail that wraps too"),
                S("first\nsecond one wraps as well, more than once\nthird and a new tail that wraps too"),
            };
            Matched = true;
            for (const SChar* text : texts)
            {
                UI::TextCore::SetText(kept, text, SStr_Length(text));
                const UI::TextCore::Layout* reused = UI::TextCore::ResolveLayout(kept, scratch.Arena, 90.0f, { nullptr, 14 });
                UI::TextCore::State* fresh = UI::TextCore::MakeState();
                UI::TextCore::SetText(fresh, text, SStr_Length(text));
                const UI::TextCore::Layout* expected = UI::TextCore::ResolveLayout(fresh, scratch.Arena, 90.0f, { nullptr, 14 });
                Matched = Matched && expected->LineCount > 3 && SameLines(reused, expected);
                UI::TextCore::ReleaseState(fresh);
            }

            const Renderer::Text::StyleSpan spans[] = { { 50, 12, { nullptr, 30, Renderer::FontStyle_None } } };
            for (const SChar* text : texts)
            {
                UI::TextCore::SetText(kept, text, SStr_Length(text));
                const UI::TextCore::Layout* reused = UI::TextCore::ResolveLayout(kept, scratch.Arena, 90.0f, { nullptr, 14 }, spans, 1);
                UI::TextCore::State* fresh = UI::TextCore::MakeState();
                UI::TextCore::SetText(fresh, text, SStr_Length(text));
                const UI::TextCore::Layout* expected = UI::TextCore::ResolveLayout(fresh, scratch.Arena, 90.0f, { nullptr, 14 }, spans, 1);
                Matched = Matched && SameLines(reused, expected);
                UI::TextCore::ReleaseState(fresh);
            }
            UI::TextCore::ReleaseState(kept);

            using namespace UI::TextCore;
            State* editor = MakeState({ .Editable = true, .Multiline = true, .DocumentEditor = true });
            State* reference = MakeState({ .Editable = true, .Multiline = true });
            const Renderer::FontSpec font = { nullptr, 14 };
            const auto compare = [&](f32 width)
            {
                const SString text = GetText(editor);
                SetText(reference, text.Data->Base, text.Data->Length);
                const Layout* actual = ResolveLayout(editor, scratch.Arena, width, font, nullptr, 0, 0, width == 0);
                const Layout* expected = ResolveLayout(reference, scratch.Arena, width, font);
                if (width == 0) CHECK(!AdvanceContentWidth(actual, expected->ContentWidth + 1));
                CHECK(SameLines(actual, expected));
                CHECK(actual->ParagraphCount == expected->ParagraphCount);
                CHECK(fabsf(actual->ContentWidth - expected->ContentWidth) < 0.01f);
                for (u32 i = 0; i <= text.Data->Length; ++i)
                {
                    const Caret a = CaretFromIndex(actual, i);
                    const Caret b = CaretFromIndex(expected, i);
                    CHECK(a.LineIndex == b.LineIndex && fabsf(a.X - b.X) < 0.01f);
                }
            };
            SetText(editor, texts[0], SStr_Length(texts[0]));
            compare(90);
            CHECK(ReplaceRange(editor, 5, 6, S("\n\n"), 2));
            compare(90);
            CHECK(ReplaceRange(editor, 5, 7, S(" "), 1));
            compare(90);
            CHECK(ReplaceRange(editor, 1, 7, S("a\nb\n"), 4));
            CHECK(ReplaceRange(editor, 15, 20, S("e\u0301"), 2));
            CHECK(ReplaceRange(editor, 0, 0, S("\n"), 1));
            compare(90);
            compare(42);
            CHECK(ReplaceRange(editor, 0, 1, nullptr, 0));
            compare(42);
            CHECK(ReplaceRange(editor, UINT32_MAX, UINT32_MAX, S("\n\n"), 2));
            compare(42);
            CHECK(ReplaceRange(editor, 0, UINT32_MAX, nullptr, 0));
            compare(42);
            const SChar* rows = S("aa\nbb\ncc\ndd\nee\nff\ngg\nhh\nii\njj\nkk\nll\nmm\nnn\noo\npp\nqq\nrr\nss\ntt");
            SetText(editor, rows, SStr_Length(rows));
            compare(42);
            CHECK(ReplaceRange(editor, 48, 50, S("wrapped words\nhere"), 18));
            CHECK(ReplaceRange(editor, 24, 32, nullptr, 0));
            CHECK(ReplaceRange(editor, 0, 2, S("first\nsecond\nthird"), 18));
            CHECK(ReplaceRange(editor, 3, 10, S("xx"), 2));
            compare(42);
            SetText(editor, rows, SStr_Length(rows));
            compare(42);
            for (u32 i = 0; i < 10; ++i)
                CHECK(ReplaceRange(editor, i * 6, i * 6 + 1, S("W"), 1));
            CHECK(ReplaceRange(editor, 9, 19, S("a\nb"), 3));
            compare(42);
            compare(0);
            CHECK(ReplaceRange(editor, 0, 2, S("a long line\n\nb"), 14));
            CHECK(ReplaceRange(editor, UINT32_MAX, UINT32_MAX, S("\n"), 1));
            compare(0);
            MarkFrameUsed(editor);
            CHECK(ReplaceRange(editor, 0, 13, S("a"), 1));
            compare(0);
            compare(42);
            ReleaseState(reference);
            ReleaseState(editor);
            SArena_EndScratch(scratch);
        }
    };

    void TextCore_ReusedLines_FollowEditedParagraphs()
    {
        TextCoreReusedLinesApp::Done = false;
        TextCoreReusedLinesApp::Matched = false;
        Session* app = OpenFor<TextCoreReusedLinesApp>();
        DO(app->Engine, "wait");
        CHECK(TextCoreReusedLinesApp::Done && TextCoreReusedLinesApp::Matched);
        Close(app);
    }

    struct TextCoreStyledParagraphsApp
    {
        struct Headings
        {
            u16 Size = 24;
            u32 Resolved = 0;

            static void Resolve(void* context, const UI::TextCore::ParagraphText& paragraph, SArena* arena,
                UI::TextCore::ParagraphStyle* style)
            {
                auto* self = (Headings*)context;
                self->Resolved++;
                if (!paragraph.Length || paragraph.Text[0] != u'#') return;
                const Renderer::Text::StyleSpan bold = { 0, paragraph.Length, { nullptr, self->Size, Renderer::FontStyle_Bold } };
                style->Spans = SArena_PushCopy(arena, &bold, 1);
                style->SpanCount = 1;
                style->Box = { .InsetLeft = 10, .SpaceBefore = 6, .SpaceAfter = 3 };
            }
        };

        static UI::TextCore::State* MakeDocument(Headings* headings)
        {
            UI::TextCore::State* state = UI::TextCore::MakeState({ .Editable = true, .Multiline = true, .DocumentEditor = true });
            UI::TextCore::SetStyleProvider(state, { .Context = headings, .Resolve = Headings::Resolve });
            return state;
        }

        static void Build()
        {
            using namespace UI::TextCore;
            const Renderer::FontSpec font = { nullptr, 14 };
            Headings headings;
            Headings freshHeadings;
            State* document = MakeDocument(&headings);
            State* fresh = MakeDocument(&freshHeadings);
            const auto check = [&](u32 resolved)
            {
                headings.Resolved = 0;
                const Layout* actual = ResolveLayout(document, UI::GetArena(), 90, font);
                CHECK(headings.Resolved == resolved);
                const SString text = GetText(document);
                SetText(fresh, text.Data->Base, text.Data->Length);
                const Layout* expected = ResolveLayout(fresh, UI::GetArena(), 90, font);
                CHECK(TextCoreReusedLinesApp::SameLines(actual, expected));
                CHECK(memcmp(actual->RowTops, expected->RowTops, (actual->LineCount + 1) * sizeof(u32)) == 0);
            };
            const SChar* text = S("# a heading that wraps\nplain words that wrap too\n\n# another heading\nlast");
            SetText(document, text, SStr_Length(text));
            check(5);
            check(0);
            CHECK(ReplaceRange(document, 30, 30, S("x"), 1));
            check(1);
            CHECK(ReplaceRange(document, 0, 1, nullptr, 0));
            check(1);
            CHECK(ReplaceRange(document, 28, 28, S("\n# "), 3));
            check(2);
            headings.Size = freshHeadings.Size = 18;
            MarkStylesDirty(document, 2, 3);
            MarkStylesDirty(document, 4, UINT32_MAX);
            check(3);
            ReleaseState(fresh);
            ReleaseState(document);
        }
    };

    void TextCore_StyledParagraphs_LayOutOnlyWhatChanged()
    {
        Session* app = OpenFor<TextCoreStyledParagraphsApp>();
        DO(app->Engine, "wait");
        Close(app);
    }

    struct TextCoreLayoutGrowthApp
    {
        static inline bool Done = false;
        static inline bool Grew = false;

        static void Build()
        {
            if (Done) return;
            Done = true;
            constexpr u32 c_lines = 800000;
            const SArenaTemp arena = SArena_BeginScratch();
            const SArenaTemp scratch = SArena_BeginScratch(arena.Arena);
            SChar* breaks = SArena_PushArrayRaw<SChar>(arena.Arena, c_lines);
            for (u32 i = 0; i < c_lines; i++) breaks[i] = '\n';
            UI::TextCore::State* state = UI::TextCore::MakeState();
            UI::TextCore::SetText(state, S("a"), 1);
            const u32 small = UI::TextCore::ResolveLayout(state, scratch.Arena, 400.0f, { nullptr, 14 })->LineCount;

            UI::TextCore::SetText(state, breaks, c_lines);
            const u32 large = UI::TextCore::ResolveLayout(state, scratch.Arena, 400.0f, { nullptr, 14 })->LineCount;
            UI::TextCore::SetText(state, S("b"), 1);
            const u32 again = UI::TextCore::ResolveLayout(state, scratch.Arena, 400.0f, { nullptr, 14 })->LineCount;
            Grew = small == 1 && large == c_lines + 1 && again == 1;
            UI::TextCore::ReleaseState(state);
            SArena_EndScratch(scratch);
            SArena_EndScratch(arena);
        }
    };

    void TextCore_LargeLayout_GrowsPastInitialReserve()
    {
        TextCoreLayoutGrowthApp::Done = false;
        TextCoreLayoutGrowthApp::Grew = false;
        Session* app = OpenFor<TextCoreLayoutGrowthApp>();
        DO(app->Engine, "wait");
        CHECK(TextCoreLayoutGrowthApp::Done && TextCoreLayoutGrowthApp::Grew);
        Close(app);
    }

    struct TextHighlightRevisionApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline UI::TextInput::State* Input = nullptr;
        static inline UI::TextInput::State* PasswordInput = nullptr;
        static inline UI::TextVisibleRange LastEditorRange = {};
        static inline u32 PasswordCallbackCalls = 0;
        static inline bool MutateAndRelease = false;

        static void EditorHighlights(void*, const UI::TextVisibleRange& range, UI::TextHighlightSink* sink)
        {
            LastEditorRange = range;
            sink->Add({ .Start = 0, .Length = 5, .TextColor = Color(0, 230, 0, 255) });
            sink->Add({ .Start = 4, .Length = 6, .BackgroundColor = Color(220, 210, 0, 255) });
            sink->Add({
                .Start = 6,
                .Length = 4,
                .TextColor = Color(0, 110, 255, 255),
                .Decorations = Renderer::TextDecoration_Underline,
                .DecorationColor = Color(255, 30, 30, 255),
            });
            sink->AddLineBackground(1, Color(140, 20, 160, 255));
        }

        static void InputHighlights(void*, const UI::TextVisibleRange&, UI::TextHighlightSink* sink)
        {
            sink->Add({
                .Start = 0,
                .Length = 5,
                .TextColor = Color(0, 230, 0, 255),
                .BackgroundColor = Color(0, 180, 200, 255),
            });
        }

        static void PasswordHighlights(void*, const UI::TextVisibleRange&, UI::TextHighlightSink*)
        {
            PasswordCallbackCalls++;
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            LastEditorRange = {};
            PasswordCallbackCalls = 0;
            MutateAndRelease = false;
            Editor = UI::TextEditor::MakeState();
            const SChar* initial = S("alpha beta\nsecond line");
            UI::TextEditor::SetText(Editor, initial, SStr_Length(initial));
            Input = UI::TextInput::MakeState();
            UI::TextInput::SetText(Input, S("hello world"), 11);
            PasswordInput = UI::TextInput::MakeState();
            UI::TextInput::SetText(PasswordInput, S("secret"), 6);
        }

        static void Shutdown()
        {
            if (Editor) { UI::TextEditor::ReleaseState(Editor); Editor = nullptr; }
            if (Input) { UI::TextInput::ReleaseState(Input); Input = nullptr; }
            if (PasswordInput) { UI::TextInput::ReleaseState(PasswordInput); PasswordInput = nullptr; }
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(8)).Gap(8));
            if (Editor)
            {
                UI::TextEditor::Build(S("hl_editor"), Editor,
                    UI::TextEditor::Options{}
                        .LineNumbers()
                        .Width(UI::SizePixels(360))
                        .Height(UI::SizePixels(90))
                        .Highlights(EditorHighlights));
            }
            if (Input)
            {
                UI::TextInput::Build(S("hl_input"), Input,
                    UI::TextInput::Options{}.Width(UI::SizePixels(360)).Highlights(InputHighlights));
            }
            if (PasswordInput)
            {
                UI::TextInput::Build(S("hl_password"), PasswordInput,
                    UI::TextInput::Options{}.Width(UI::SizePixels(360)).Password().Highlights(PasswordHighlights));
            }
            const UI::RichText::Span richSpans[] = {
                { .Start = 0, .Length = 10, .TextColor = Color(0, 220, 220, 255) },
                {
                    .Start = 2,
                    .Length = 6,
                    .DecorationColor = Color(255, 130, 0, 255),
                    .Decorations = Renderer::TextDecoration_Underline,
                },
            };
            UI::RichText::Build(S("hl_rich"), SString_Literal(frame, S("underlined")), richSpans, 2,
                UI::RichText::Options{}.Width(UI::SizePixels(360)));
            UI::EndContainer();

            if (MutateAndRelease && Editor)
            {
                MutateAndRelease = false;
                UI::TextEditor::SetText(Editor, S("replaced"), 8);
                UI::TextEditor::ReleaseState(Editor);
                Editor = nullptr;
            }
        }
    };

    void TextHighlights_EditsAndUndo_RefreshRangesAndPaint()
    {
        Session* app = OpenFor<TextHighlightRevisionApp>({ 400, 300 });
        Automation::Engine* engine = app->Engine;

        DO(engine, "step 2");
        CHECK(TextHighlightRevisionApp::LastEditorRange.TextLength == 22);
        CHECK(TextHighlightRevisionApp::LastEditorRange.Start == 0);
        CHECK(TextHighlightRevisionApp::LastEditorRange.Length == 22);
        CHECK(TextHighlightRevisionApp::LastEditorRange.FirstLine == 0);
        CHECK(TextHighlightRevisionApp::LastEditorRange.LastLine == 2);
        CHECK(TextHighlightRevisionApp::LastEditorRange.Revision == UI::TextEditor::Revision(TextHighlightRevisionApp::Editor));
        CHECK(TextHighlightRevisionApp::PasswordCallbackCalls == 0);

        {
            const SArenaTemp readArena = SArena_BeginScratch();
            const Image::Pixels frame = Host::ReadFrame(app->Host, { 0, 0, 400, 300 }, readArena.Arena);
            u32 editorGreen = 0;
            u32 editorBlue = 0;
            u32 editorYellowBg = 0;
            u32 editorRedUnderline = 0;
            u32 editorMagentaLine = 0;
            u32 editorMagentaLeftEdge = 0;
            u32 editorMagentaRightEdge = 0;
            u32 inputCyanBg = 0;
            u32 richOrangeUnderline = 0;
            u32 richCyanText = 0;

            for (u32 y = 0; y < frame.Height; y++)
            {
                const u8* row = frame.Data + y * frame.Stride;
                for (u32 x = 0; x < frame.Width; x++)
                {
                    const u8 b = row[x * 4 + 0];
                    const u8 g = row[x * 4 + 1];
                    const u8 r = row[x * 4 + 2];
                    if (y < 105)
                    {
                        if (g > 160 && r < 80 && b < 80) editorGreen++;
                        if (b > 170 && r < 90 && g < 160) editorBlue++;
                        if (r > 180 && g > 170 && b < 60) editorYellowBg++;
                        if (r > 180 && g < 80 && b < 80) editorRedUnderline++;
                        if (r > 110 && g < 50 && b > 130)
                        {
                            if (x > 250) editorMagentaLine++;
                            if (x >= 10 && x <= 15) editorMagentaLeftEdge++;
                            if (x >= 361 && x <= 366) editorMagentaRightEdge++;
                        }
                    }
                    else if (y < 165)
                    {
                        if (r < 60 && g > 140 && b > 160) inputCyanBg++;
                    }
                    else
                    {
                        if (r > 200 && g > 90 && g < 170 && b < 60) richOrangeUnderline++;
                        if (r < 60 && g > 160 && b > 160) richCyanText++;
                    }
                }
            }
            CHECK(editorGreen > 10);
            CHECK(editorBlue > 10);
            CHECK(editorYellowBg > 50);
            CHECK(editorRedUnderline > 8);
            CHECK(editorMagentaLine > 100);
            CHECK(editorMagentaLeftEdge > 10);
            CHECK(editorMagentaRightEdge > 10);
            CHECK(inputCyanBg > 40);
            CHECK(richOrangeUnderline > 8);
            CHECK(richCyanText > 10);
            SArena_EndScratch(readArena);
        }

        const u64 revBefore = UI::TextEditor::Revision(TextHighlightRevisionApp::Editor);
        DO(engine, "click hl_editor --wait");
        DO(engine, "type hl_editor X --wait");
        const u64 revAfterType = UI::TextEditor::Revision(TextHighlightRevisionApp::Editor);
        CHECK(revAfterType > revBefore);
        CHECK(TextHighlightRevisionApp::LastEditorRange.Revision == revAfterType);

        DO(engine, "key --action edit.undo --wait");
        const u64 revAfterUndo = UI::TextEditor::Revision(TextHighlightRevisionApp::Editor);
        CHECK(revAfterUndo > revAfterType);

        const u64 inputRevBefore = UI::TextInput::Revision(TextHighlightRevisionApp::Input);
        DO(engine, "type hl_input ! --wait");
        CHECK(UI::TextInput::Revision(TextHighlightRevisionApp::Input) > inputRevBefore);
        CHECK(TextHighlightRevisionApp::PasswordCallbackCalls == 0);

        TextHighlightRevisionApp::MutateAndRelease = true;
        DO(engine, "step 2");
        DO(engine, "assert hl_editor missing");

        Close(app);
    }

    void TextCore_FractionalLineHeights_TileWithoutOverlap()
    {
        const f32 heights[] = { 16.0f, 16.3f, 17.5f, 18.75f };
        for (f32 lh : heights)
        {
            for (u32 firstLine : { 0u, 5u })
            {
                UI::TextCore::Block block = {};
                block.Content = { 0, 10, 400, 600 };
                block.Top = 10;
                block.LineHeight = lh;
                block.FirstLine = firstLine;
                Physical::Rect prev = UI::TextCore::LineRect(block, 0);
                CHECK(prev.Bottom > prev.Top);
                for (u32 i = 1; i < 30; i++)
                {
                    Physical::Rect cur = UI::TextCore::LineRect(block, i);
                    CHECK(cur.Top == prev.Bottom);
                    CHECK(cur.Bottom > cur.Top);
                    prev = cur;
                }
            }
        }
    }
}
