#include "loopui/pch.h"
#include "loopui/ui/components/controls/markdown.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/controls/text_editor_internal.h"
#include "loopui/ui/components/internal/markdown_edits.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/ui/components/primitives/text_internal.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/platform/input/input.h"
#include "loopui/renderer/renderer.h"
#include "loopui/runtime/clipboard.h"

namespace UI::Markdown
{
    using namespace MarkdownCore;

    struct State
    {
        bool Editing = false;
        SString Source = {};
        TextCore::State* Display = nullptr;
        TextEditor::State* Editor = nullptr;
        Element* EditorContent = nullptr;
        TextCore::EditHooks Hooks = {};

        Document Doc = {};
        Edit Pending = {};
        u64 EditorRevision = 0;
        bool Streaming = false;

        TextCore::Selection Selection = {};
        Internal::LinkPress Press = {};
        Opt<u32> HoveredLink = {};
        Opt<u32> FocusedLink = {};
        Opt<u32> ClickedLink = {};

        Opt<u32> Reveal = {};
        Opt<u32> PressedBox = {};
        bool Pressed = false;

        Renderer::FontSpec Font = {};
        Font::Family CodeFont = {};
        CodeHighlighter CodeHighlights = nullptr;
        void* CodeHighlightsUserData = nullptr;

        TextCore::State* Shown() const { return Editing ? TextEditor::EditState(Editor) : Display; }
        const SChar* Text() const { return TextCore::PeekText(Shown()).Data->Base; }
        u32 Length() const { return SString_Length(TextCore::PeekText(Shown())); }
        u16 Em(f32 multiplier) const { return (u16)(Font.Size * multiplier + 0.5f); }
    };

    struct Result::Data
    {
        TextResult::Data Text = {};
        State* View = nullptr;
        u32 LineCount = 0;
    };

    namespace
    {
        namespace Look
        {
            constexpr f32 c_headingSizes[] = { 1.7f, 1.4f, 1.2f, 1.05f, 1.0f, 0.92f };
            constexpr f32 c_headingLineHeight = 1.3f;
            constexpr f32 c_codeSize = 0.92f;
            constexpr f32 c_codePadding = 0.75f;
            constexpr f32 c_markerGap = 0.45f;

            bool IsCode(const Line& line)
            {
                return line.Kind == BlockKind::Code || line.Kind == BlockKind::FenceOpen || line.Kind == BlockKind::FenceClose;
            }

            bool IsTable(const Line& line)
            {
                return line.Kind == BlockKind::TableHeader || line.Kind == BlockKind::TableDelimiter || line.Kind == BlockKind::TableRow;
            }

            bool IsCollapsed(const State& state, const Line& line)
            {
                if (state.Editing) return false;
                return (line.Kind == BlockKind::Blank && !line.EmptyItem) || line.Kind == BlockKind::SetextUnderline
                    || line.Kind == BlockKind::Definition || line.Kind == BlockKind::Pending;
            }

            bool IsRevealed(const State& state, u32 start, u32 end)
            {
                return state.Editing && state.Reveal && state.Reveal.Value >= start && state.Reveal.Value <= end;
            }
            bool IsRevealed(const State& state, const Line& line) { return IsRevealed(state, line.Start, line.End()); }

            bool JoinsPrevious(const Document& document, u32 line)
            {
                const Line* lines = document.Lines.Data;
                return line && lines[line].Continues && !lines[line].Long && !lines[line - 1].HardBreak
                    && (lines[line].Kind == BlockKind::Paragraph || lines[line].Kind == BlockKind::Heading);
            }

            bool EndsBlock(const Document& document, u32 line)
            {
                return line + 1 >= document.Lines.Count || !document.Lines.Data[line + 1].Continues;
            }

            f32 SpaceBefore(const State& state, u32 line)
            {
                const Line* lines = state.Doc.Lines.Data;
                if (lines[line].Continues || IsCollapsed(state, lines[line])) return 0.0f;
                if (state.Editing) return line && lines[line].Kind == BlockKind::Heading ? 0.5f : 0.0f;
                bool apart = false;
                u32 above = line;
                while (above && IsCollapsed(state, lines[above - 1])) apart |= lines[--above].Kind == BlockKind::Blank;
                if (!above) return 0.0f;
                if (lines[line].Kind == BlockKind::Heading) return 1.2f;
                if (lines[above - 1].Kind == BlockKind::Heading) return 0.5f;
                if (apart) return 0.8f;
                return lines[line].Depth ? 0.25f : 0.5f;
            }

            u16 Inset(const State& state, const Line& line, u32 depth)
            {
                u16 inset = 0;
                for (u32 i = 0; i < depth; ++i)
                {
                    f32 width = line.Containers[i].Kind == ContainerKind::Quote ? 1.0f : 1.75f;
                    for (u32 number = line.Containers[i].Number; number >= 100; number /= 10) width += 0.6f;
                    inset += state.Em(width);
                }
                return inset;
            }

            TextCore::ParagraphBox BoxOf(const State& state, u32 index)
            {
                const Line& line = state.Doc.Lines.Data[index];
                if (IsCollapsed(state, line)) return { .FixedHeight = (u16)0 };

                TextCore::ParagraphBox box = { .InsetLeft = Inset(state, line, line.Depth), .SpaceBefore = state.Em(SpaceBefore(state, index)) };
                const u16 padding = state.Em(c_codePadding);
                const bool last = EndsBlock(state.Doc, index);
                if (line.Kind == BlockKind::Heading) box.LineHeight = state.Em(c_headingSizes[line.Level - 1] * c_headingLineHeight);
                if (IsCode(line))
                {
                    box.InsetLeft += padding;
                    box.InsetRight = padding;
                    if (line.Kind == BlockKind::Code && !line.Continues) box.SpaceBefore += padding;
                    if (line.Kind == BlockKind::Code && last) box.SpaceAfter = padding;
                }
                if (state.Editing) return box;
                if (line.Kind == BlockKind::Rule) box.FixedHeight = state.Em(1.0f);
                if (line.Kind == BlockKind::FenceOpen) box.FixedHeight = (u16)(last ? padding * 2 : padding);
                if (line.Kind == BlockKind::FenceClose) box.FixedHeight = padding;
                return box;
            }

            struct Replacements
            {
                SArray<TextCore::TextReplacement> Items = {};
                u32 Start = 0;
                u32 End = 0;

                void Add(u32 start, u32 end, SChar shown = TextCore::HiddenChar)
                {
                    start = max(start, Start);
                    end = min(end, End);
                    if (start < end) SArray_Push(&Items, { start - Start, end - start, shown });
                }
            };

            Replacements ReplacementsIn(State& state, const SChar* text, LineRange lines, u32 start, u32 end, SArena* arena)
            {
                Replacements out = { SArray_Make<TextCore::TextReplacement>(arena), start, end };
                for (u32 i = lines.First; i < lines.End; ++i)
                {
                    const Line& line = state.Doc.Lines.Data[i];
                    const bool marked = line.Kind == BlockKind::Heading || line.Kind == BlockKind::Rule;
                    const bool plain = !state.Editing || (marked && !IsRevealed(state, line));
                    out.Add(line.Start, line.Start + (plain ? line.TextStart : MarkdownEdits::ContentStart(line)));
                    if (plain) out.Add(line.Start + (line.Kind == BlockKind::Rule ? 0 : line.TextEnd), line.End());

                    const InlineBlock& inlines = InlinesOf(&state.Doc, text, i);
                    if (i != max(lines.First, inlines.Lines.First)) continue;
                    for (u32 j = 0; j < inlines.Count; ++j)
                    {
                        const Inline& item = inlines.Items[j];
                        if (IsRevealed(state, item.Start, item.End)) continue;
                        if (item.Kind == InlineKind::Entity)
                        {
                            out.Add(item.Start, item.Start + 1, item.Char);
                            out.Add(item.Start + 1, item.End);
                            continue;
                        }
                        out.Add(item.Start, item.TextStart);
                        out.Add(item.TextEnd, item.End);
                    }
                }
                return out;
            }

            TextSpan SpanOf(const State& state, const Inline& item, u16 fontSize)
            {
                TextSpan span = { .Start = item.TextStart, .Length = item.TextEnd - item.TextStart };
                switch (item.Kind)
                {
                case InlineKind::Emphasis: span.FontStyle = (u8)Renderer::FontStyle_Italic; break;
                case InlineKind::Strong: span.FontWeight = Renderer::FontWeight::Bold; break;
                case InlineKind::Strike: span.Decorations = (u8)Renderer::TextDecoration_Strikethrough; break;
                case InlineKind::Code:
                    span.FontFamily = state.CodeFont;
                    span.FontSize = (u16)(fontSize * c_codeSize + 0.5f);
                    span.BackgroundColor = Theme::GetColor(Theme::ColorToken::SurfaceControl);
                    span.CornerRadius = Sp(4);
                    span.HorizontalPadding = Sp(2);
                    break;
                case InlineKind::Link:
                {
                    const bool focused = state.FocusedLink && state.FocusedLink.Value == item.Start;
                    const bool active = focused || (state.HoveredLink && state.HoveredLink.Value == item.Start);
                    const Color accent = Theme::GetColor(Theme::ColorToken::Accent);
                    span.TextColor = accent;
                    span.Decorations = (u8)Renderer::TextDecoration_Underline;
                    span.DecorationColor = active ? accent : Theme::GetColor(Theme::ColorToken::TextMuted);
                    if (focused) span.BackgroundColor = Theme::GetColor(Theme::ColorToken::AccentSubtle);
                    break;
                }
                case InlineKind::Image: span.TextColor = Theme::GetColor(Theme::ColorToken::TextSecondary); break;
                case InlineKind::Escape:
                case InlineKind::Entity: return {};
                }
                return span;
            }

            bool IsMarkup(const Line& line)
            {
                return line.Kind == BlockKind::FenceOpen || line.Kind == BlockKind::FenceClose || line.Kind == BlockKind::SetextUnderline
                    || line.Kind == BlockKind::Definition || line.Kind == BlockKind::Rule || line.Kind == BlockKind::TableDelimiter;
            }

            void AddMarkers(u32 start, u32 textStart, u32 textEnd, u32 end, SArray<TextSpan>* out)
            {
                const Color muted = Theme::GetColor(Theme::ColorToken::TextMuted);
                SArray_Push(out, { .Start = start, .Length = textStart - start, .TextColor = muted });
                SArray_Push(out, { .Start = textEnd, .Length = end - textEnd, .TextColor = muted });
            }

            void AddSpans(State& state, const SChar* text, LineRange lines, SArray<TextSpan>* out)
            {
                for (u32 i = lines.First; i < lines.End; ++i)
                {
                    const Line& line = state.Doc.Lines.Data[i];
                    u16 fontSize = state.Font.Size;
                    TextSpan span = { .Start = line.Start + line.TextStart, .Length = line.TextEnd - line.TextStart };
                    if (state.Editing) span = { .Start = line.Start, .Length = line.Length };
                    for (u32 j = 0; j < line.Depth; ++j)
                        if (line.Containers[j].Kind == ContainerKind::Quote) span.TextColor = Theme::GetColor(Theme::ColorToken::TextSecondary);
                    if (line.Kind == BlockKind::Heading)
                    {
                        fontSize = state.Em(c_headingSizes[line.Level - 1]);
                        span.FontSize = fontSize;
                        span.FontWeight = Renderer::FontWeight::SemiBold;
                    }
                    if (IsCode(line) || IsTable(line))
                    {
                        span.FontFamily = state.CodeFont;
                        span.FontSize = state.Em(c_codeSize);
                    }
                    if (state.Editing && IsMarkup(line)) span.TextColor = Theme::GetColor(Theme::ColorToken::TextMuted);
                    SArray_Push(out, span);
                    if (line.Kind == BlockKind::Heading && IsRevealed(state, line)) AddMarkers(line.Start, line.Start + line.TextStart, line.Start + line.TextEnd, line.End(), out);

                    const InlineBlock& inlines = InlinesOf(&state.Doc, text, i);
                    if (i != max(lines.First, inlines.Lines.First)) continue;
                    for (u32 j = 0; j < inlines.Count; ++j)
                    {
                        const Inline& item = inlines.Items[j];
                        SArray_Push(out, SpanOf(state, item, fontSize));
                        if (IsRevealed(state, item.Start, item.End) && item.Kind != InlineKind::Entity) AddMarkers(item.Start, item.TextStart, item.TextEnd, item.End, out);
                    }
                }
            }

            LineRange LinesIn(const Document& document, u32 start, u32 end) { return { LineAt(document, start), LineAt(document, end) + 1 }; }

            void ResolveParagraph(void* context, const TextCore::ParagraphText& paragraph, SArena* arena, TextCore::ParagraphStyle* style)
            {
                State& state = *(State*)context;
                const u32 end = paragraph.Start + paragraph.Length;
                const LineRange lines = LinesIn(state.Doc, paragraph.Start, end);
                style->Box = BoxOf(state, lines.First);
                if (style->Box.FixedHeight || !paragraph.Length) return;

                const SChar* text = paragraph.Text - paragraph.Start;
                const Replacements replacements = ReplacementsIn(state, text, lines, paragraph.Start, end, arena);
                style->Replacements = replacements.Items.Data;
                style->ReplacementCount = replacements.Items.Count;

                const SArenaTemp scratch = SArena_BeginScratch(arena);
                SArray<TextSpan> spans = SArray_Make<TextSpan>(scratch.Arena);
                AddSpans(state, text, lines, &spans);
                TextCore::FlattenedSpans flat = {};
                TextCore::FlattenSpans(arena, paragraph.Start, end, state.Font, {}, spans.Data, spans.Count, true, &flat);
                SArena_EndScratch(scratch);
                for (u32 i = 0; i < flat.StyleCount; ++i) flat.Styles[i].Start -= paragraph.Start;
                style->Spans = flat.Styles;
                style->SpanCount = flat.StyleCount;
            }
        }

        namespace Sync
        {
            u32 Moved(u32 offset, const Edit& edit)
            {
                if (offset <= edit.Start) return offset;
                const u32 end = edit.Start + edit.OldLength;
                return offset >= end ? offset - edit.OldLength + edit.NewLength : edit.Start;
            }

            void Extend(Edit* edit, Edit next)
            {
                if (!edit->OldLength && !edit->NewLength)
                {
                    *edit = next;
                    return;
                }
                const u32 start = min(edit->Start, next.Start);
                const u32 end = max(edit->Start + edit->NewLength, next.Start + next.OldLength);
                edit->OldLength += edit->Start - start + end - (edit->Start + edit->NewLength);
                edit->NewLength = end - start - next.OldLength + next.NewLength;
                edit->Start = start;
            }

            u32 Trim(Edit* edit, const SChar* before, const SChar* after)
            {
                const u32 shorter = min(edit->OldLength, edit->NewLength);
                u32 head = 0;
                while (head < shorter && before[head] == after[head]) ++head;
                u32 tail = 0;
                while (tail < shorter - head && before[edit->OldLength - 1 - tail] == after[edit->NewLength - 1 - tail]) ++tail;
                *edit = { edit->Start + head, edit->OldLength - head - tail, edit->NewLength - head - tail };
                return head;
            }

            void Replace(State* state, Edit edit, const SChar* text)
            {
                if (!edit.OldLength && !edit.NewLength) return;
                if (state->Editing)
                {
                    TextCore::State* editor = state->Shown();
                    const u32 cursor = TextCore::GetCursor(editor);
                    const u32 mark = TextCore::GetMark(editor);
                    TextCore::ReplaceRange(editor, edit.Start, edit.Start + edit.OldLength, text, edit.NewLength);
                    TextCore::SetSelection(editor, Moved(cursor, edit), Moved(mark, edit));
                    return;
                }
                SStringInternal::ReplaceRange(state->Source, edit.Start, edit.Start + edit.OldLength, text, edit.NewLength);
                Extend(&state->Pending, edit);

                if (edit.Start < state->Selection.High()) state->Selection = {};
                Opt<u32>* links[] = { &state->HoveredLink, &state->FocusedLink, &state->Press.Link };
                for (Opt<u32>* link : links)
                    if (*link && link->Value >= edit.Start) *link = {};
            }

            void UpdateDisplay(State* state, Edit edit, LineRange changed)
            {
                const Line* lines = state->Doc.Lines.Data;
                const u32 count = state->Doc.Lines.Count;
                const u32 start = min(edit.Start, max(lines[changed.First].Start, 1u) - 1);
                const u32 end = max(edit.Start + edit.NewLength, lines[changed.End - 1].End());

                const SArenaTemp scratch = SArena_BeginScratch();
                SChar* text = SArena_PushArrayRaw<SChar>(scratch.Arena, (size_t)(end - start) + 1);
                SStr_CopyRaw(text, state->Source.Data->Base + start, end - start);
                for (u32 i = LineAt(state->Doc, start) + 1; i < count && lines[i].Start <= end; ++i)
                    if (Look::JoinsPrevious(state->Doc, i)) text[lines[i].Start - 1 - start] = u' ';

                Edit display = { start, end - start - edit.NewLength + edit.OldLength, end - start };
                const u32 dropped = Trim(&display, TextCore::GetText(state->Display).Data->Base + start, text);
                TextCore::ReplaceRange(state->Display, display.Start, display.Start + display.OldLength, text + dropped, display.NewLength);
                SArena_EndScratch(scratch);
            }

            void Restyle(State* state, LineRange lines)
            {
                TextCore::State* shown = state->Shown();
                TextCore::MarkStylesDirty(shown, TextCore::ParagraphAt(shown, state->Doc.Lines.Data[lines.First].Start),
                    TextCore::ParagraphAt(shown, state->Doc.Lines.Data[lines.End - 1].Start) + 1);
            }

            void TakeEdits(State* state)
            {
                const u64 revision = TextEditor::Revision(state->Editor);
                if (revision == state->EditorRevision) return;
                TextEditDelta deltas[64];
                const Opt<u32> count = TextEditor::EditsSince(state->Editor, state->EditorRevision, deltas, LoopUI::ArrayCount(deltas));
                state->EditorRevision = revision;
                if (!count) return MarkdownCore::Release(&state->Doc);
                for (u32 i = 0; i < count.Value; ++i)
                    Extend(&state->Pending, { deltas[i].StartOffset, deltas[i].OldLength, deltas[i].NewLength });
            }

            void Parse(State* state)
            {
                if (state->Editing) TakeEdits(state);
                const bool streaming = state->Streaming && !state->Editing;
                const bool finished = state->Doc.Streaming && !streaming;
                Edit edit = state->Pending;
                if (state->Doc.Lines.Count && !edit.OldLength && !edit.NewLength && !finished) return;
                state->Pending = {};
                const TextEditor::TextView source = Markdown::Text(state);
                if (finished) Extend(&edit, { .Start = source.Length });
                const LineRange changed = MarkdownCore::Update(&state->Doc, source.Data, source.Length, edit, streaming);
                if (state->Reveal) state->Reveal = min(Moved(state->Reveal.Value, edit), source.Length);
                if (!state->Editing) UpdateDisplay(state, edit, changed);

                const u32 count = state->Doc.Lines.Count;
                u32 last = changed.End;
                while (last < count && Look::IsCollapsed(*state, state->Doc.Lines.Data[last])) ++last;
                Restyle(state, { changed.First ? changed.First - 1 : 0, min(last + 1, count) });
            }

            void UpdateReveal(State* state)
            {
                if (state->Pressed) return;
                Opt<u32> reveal = {};
                if (state->Editing && TextEditor::IsFocused(state->Editor)) reveal = TextCore::GetCursor(state->Shown());
                if (reveal == state->Reveal) return;
                const Opt<u32> carets[] = { state->Reveal, reveal };
                state->Reveal = reveal;
                for (const Opt<u32>& caret : carets)
                    if (caret) Restyle(state, ParagraphOf(state->Doc, LineAt(state->Doc, caret.Value)));
            }

            void Update(State* state)
            {
                Parse(state);
                UpdateReveal(state);
            }

            void SetFonts(State* state, const Renderer::FontSpec& font)
            {
                state->Font = font;
                const Font::Family codeFont = Theme::MonoFontFamily();
                if (state->CodeFont == codeFont) return;
                state->CodeFont = codeFont;
                TextCore::MarkStylesDirty(state->Shown(), 0, UINT32_MAX);
            }
        }

        namespace Paint
        {
            Rect32 TaskBox(const State& state, const TextCore::Block& block, const Line& line, const Rect32& row)
            {
                const i32 size = state.Em(1.0f);
                const i32 right = block.Content.Left + Look::Inset(state, line, line.Depth) - state.Em(Look::c_markerGap);
                const i32 top = (row.Top + row.Bottom - size) / 2;
                return { right - size, top, right, top + size };
            }

            void DrawListMarker(const State& state, const TextCore::Block& block, const Line& line, u32 depth, Rect32 row)
            {
                row.Left = block.Content.Left + Look::Inset(state, line, depth);
                row.Right = block.Content.Left + Look::Inset(state, line, depth + 1) - state.Em(Look::c_markerGap);

                if (line.Task && depth + 1 == line.Depth)
                {
                    const Rect32 box = TaskBox(state, block, line, row);
                    const u16 radius = Sp(3);
                    if (line.Checked)
                    {
                        const Color accent = Theme::GetColor(Theme::ColorToken::Accent);
                        Renderer::FillRect(box, accent, radius, radius, radius, radius);
                        Renderer::DrawIcon(Icons::Id::Checkmark, box, Theme::GetColor(Theme::ColorToken::AccentForeground), state.Em(0.8f));
                    }
                    else Renderer::DrawRect(box, Theme::GetColor(Theme::ColorToken::BorderStrong), 1, radius, radius, radius, radius);
                    return;
                }

                const Color color = Theme::GetColor(Theme::ColorToken::TextSecondary);
                const Container& container = line.Containers[depth];
                if (container.Kind == ContainerKind::Bullet)
                {
                    const f32 radius = (f32)state.Font.Size * 0.17f;
                    Renderer::FillEllipse((f32)row.Right - radius * 2.0f, (f32)(row.Top + row.Bottom) * 0.5f, radius, radius, color);
                    return;
                }
                SChar number[16] = {};
                SStr_Format(number, container.Parenthesis ? S("%u)") : S("%u."), (u32)container.Number);
                Renderer::DrawString(SString_FromCStr(GetArena(), number), row, color, block.Layout->Font, Renderer::TextAlign::MiddleRight);
            }

            struct CodePanel
            {
                Rect32 Rect = {};
                bool Open = false;

                void Add(const Rect32& row, bool starts, bool ends)
                {
                    const i32 radius = ControlCornerRadius();
                    if (!Open) Rect = { row.Left, starts ? row.Top : row.Top - radius, row.Right, row.Bottom };
                    Open = !ends;
                    Rect.Bottom = ends ? row.Bottom : row.Bottom + radius;
                    if (ends) Draw();
                }

                void Draw() const
                {
                    const u16 radius = ControlCornerRadius();
                    Renderer::FillRect(Rect, Theme::GetColor(Theme::ColorToken::SurfaceSunken), radius, radius, radius, radius);
                    Renderer::DrawRect(Rect, Theme::GetColor(Theme::ColorToken::Border), 1, radius, radius, radius, radius);
                }
            };

            void DrawBlocks(const State& state, const TextCore::Block& block, u32 firstRow, u32 endRow)
            {
                const TextCore::Layout& layout = *block.Layout;
                const i32 left = block.Content.Left;
                const i32 right = block.Content.Right;
                CodePanel panel = {};
                for (u32 i = firstRow; i < endRow; ++i)
                {
                    const TextCore::Line row = layout.LineAt(i);
                    const u32 firstOfParagraph = TextCore::FirstLineOfParagraph(&layout, row.ParagraphIndex);
                    const u32 index = LineAt(state.Doc, layout.LineAt(firstOfParagraph).Start);
                    const Line& line = state.Doc.Lines.Data[index];
                    if (Look::IsCollapsed(state, line)) continue;

                    const bool firstOfLine = i == firstOfParagraph;
                    const bool lastOfLine = i + 1 == layout.LineCount || layout.LineAt(i + 1).ParagraphIndex != row.ParagraphIndex;
                    const i32 rowTop = TextCore::RowTop(block, i);
                    const i32 top = rowTop + (firstOfLine ? state.Em(Look::SpaceBefore(state, index)) : 0);
                    const i32 bottom = TextCore::RowTop(block, (i64)i + 1);
                    const i32 inset = left + Look::Inset(state, line, line.Depth);
                    const Rect32 text = TextCore::LineRect(block, i);

                    if (Look::IsCode(line))
                        panel.Add({ inset, top, right, bottom }, firstOfLine && !line.Continues, lastOfLine && Look::EndsBlock(state.Doc, index));
                    if (line.Kind == BlockKind::Rule && !Look::IsRevealed(state, line))
                    {
                        const i32 middle = (text.Top + text.Bottom) / 2;
                        Renderer::FillRect({ inset, middle, right, middle + 1 }, Theme::GetColor(Theme::ColorToken::BorderStrong));
                    }
                    for (u32 depth = 0; depth < line.Depth; ++depth)
                    {
                        const bool opens = firstOfLine && depth >= line.FirstOpened;
                        if (line.Containers[depth].Kind == ContainerKind::Quote)
                        {
                            const i32 bar = left + Look::Inset(state, line, depth);
                            Renderer::FillRect({ bar, opens ? top : rowTop, bar + Sp(3), bottom }, Theme::GetColor(Theme::ColorToken::BorderStrong));
                        }
                        else if (opens) DrawListMarker(state, block, line, depth, text);
                    }
                }
                if (panel.Open) panel.Draw();
            }

            CodeBlock CodeBlockAt(const State& state, const TextCore::Layout& layout, LineRange visible)
            {
                const Line* lines = state.Doc.Lines.Data;
                u32 open = visible.First;
                while (lines[open].Continues) --open;
                const Line& line = lines[open];

                CodeBlock code = { .Text = layout.Text, .TextLength = layout.TextLength, .Start = line.Start };
                if (line.Kind == BlockKind::FenceOpen)
                {
                    const u32 end = line.Start + line.TextEnd;
                    code.LanguageStart = line.Start + line.TextStart;
                    while (code.LanguageStart + code.LanguageLength < end && code.Text[code.LanguageStart + code.LanguageLength] != u' ') ++code.LanguageLength;
                    code.Start = min(line.End() + 1, code.TextLength);
                }
                code.VisibleStart = max(lines[visible.First].Start, code.Start);
                code.VisibleEnd = max(lines[visible.End - 1].End(), code.VisibleStart);
                return code;
            }

            void AddCodeHighlights(const State& state, const TextCore::Layout& layout, LineRange visible, SArray<TextSpan>* spans)
            {
                if (!state.CodeHighlights) return;
                TextHighlightSink sink = { ._Context = spans };
                sink._Add = [](void* context, const TextHighlight& highlight) { SArray_Push((SArray<TextSpan>*)context, TextCore::SpanFrom(highlight)); };
                const Line* lines = state.Doc.Lines.Data;
                for (u32 i = visible.First; i < visible.End;)
                {
                    const u32 first = i++;
                    if (!Look::IsCode(lines[first])) continue;
                    while (i < visible.End && lines[i].Continues) ++i;
                    const CodeBlock code = CodeBlockAt(state, layout, { first, i });
                    if (code.VisibleStart < code.VisibleEnd) state.CodeHighlights(state.CodeHighlightsUserData, code, &sink);
                }
            }

            TextCore::PaintLayers TextLayers(State& state, const TextCore::Layout& layout, u32 firstRow, u32 endRow)
            {
                const u32 start = layout.LineAt(firstRow).Start;
                const u32 end = layout.LineAt(endRow - 1).VisibleEnd();
                const LineRange lines = Look::LinesIn(state.Doc, start, end);
                const SArenaTemp scratch = SArena_BeginScratch(GetArena());
                SArray<TextSpan> spans = SArray_Make<TextSpan>(scratch.Arena, 64);
                Look::AddSpans(state, layout.Text, lines, &spans);
                AddCodeHighlights(state, layout, lines, &spans);
                TextCore::FlattenedSpans flat = {};
                TextCore::FlattenSpans(GetArena(), start, end, layout.Font, {}, spans.Data, spans.Count, false, &flat);
                SArena_EndScratch(scratch);

                TextCore::PaintLayers layers = {};
                layers.Paints = flat.Paints;
                layers.PaintCount = flat.PaintCount;
                layers.Backgrounds = flat.Backgrounds;
                layers.BackgroundCount = flat.BackgroundCount;
                layers.SelectionStart = state.Selection.Low();
                layers.SelectionEnd = state.Selection.High();
                layers.SelectionColor = Theme::GetColor(Theme::ColorToken::Selection);
                return layers;
            }
        }

        namespace Links
        {
            Opt<u32> Next(State* state, Opt<u32> from, i32 direction)
            {
                const u32 count = state->Doc.Lines.Count;
                u32 line = from ? LineAt(state->Doc, from.Value) : direction > 0 ? 0 : count - 1;
                for (;;)
                {
                    const InlineBlock& inlines = InlinesOf(&state->Doc, state->Text(), line);
                    Opt<u32> found = {};
                    for (u32 i = 0; i < inlines.Count; ++i)
                    {
                        const Inline& item = inlines.Items[i];
                        const bool passed = from && (direction > 0 ? item.Start <= from.Value : item.Start >= from.Value);
                        if (item.Kind != InlineKind::Link || passed) continue;
                        found = item.Start;
                        if (direction > 0) break;
                    }
                    if (found) return found;
                    if (direction > 0 ? inlines.Lines.End >= count : !inlines.Lines.First) return {};
                    line = direction > 0 ? inlines.Lines.End : inlines.Lines.First - 1;
                }
            }

            Opt<u32> At(State* state, const TextCore::Block& block, Point32 point)
            {
                const Opt<u32> offset = TextCore::OffsetAtPoint(block, point, true);
                if (!offset) return {};
                const InlineBlock& inlines = InlinesOf(&state->Doc, state->Text(), LineAt(state->Doc, offset.Value));
                const SArenaTemp scratch = SArena_BeginScratch();
                SArray<TextCore::LinkMark> marks = SArray_Make<TextCore::LinkMark>(scratch.Arena);
                for (u32 i = 0; i < inlines.Count; ++i)
                {
                    const Inline& item = inlines.Items[i];
                    if (item.Kind == InlineKind::Link) SArray_Push(&marks, { .Start = item.TextStart, .Length = item.TextEnd - item.TextStart, .LinkId = item.Start });
                }
                const Opt<u32> link = TextCore::LinkAtPoint(block, marks.Data, marks.Count, point);
                SArena_EndScratch(scratch);
                return link;
            }

            const SChar* UrlOf(State* state, Opt<u32> link, SArena* arena)
            {
                if (!link) return nullptr;
                const InlineBlock& inlines = InlinesOf(&state->Doc, state->Text(), LineAt(state->Doc, link.Value));
                for (u32 i = 0; i < inlines.Count; ++i)
                {
                    const Inline& item = inlines.Items[i];
                    if (item.Kind == InlineKind::Link && item.Start == link.Value) return MarkdownCore::UrlOf(state->Text(), item, arena);
                }
                return nullptr;
            }
        }

        void CopySelection(State* state)
        {
            const u32 low = state->Selection.Low();
            const u32 high = state->Selection.High();
            if (low == high) return;
            const SChar* text = state->Text();
            const LineRange lines = Look::LinesIn(state->Doc, low, high);
            const SArenaTemp scratch = SArena_BeginScratch();
            SChar* copy = SArena_PushArrayRaw<SChar>(scratch.Arena, (size_t)(high - low) + 1);
            u32 length = 0;
            bool started = false;
            for (u32 i = lines.First; i < lines.End; ++i)
            {
                const Line& line = state->Doc.Lines.Data[i];
                if ((Look::IsCollapsed(*state, line) && line.Kind != BlockKind::Blank) || line.Kind == BlockKind::FenceOpen || line.Kind == BlockKind::FenceClose) continue;
                if (started) copy[length++] = Look::JoinsPrevious(state->Doc, i) ? u' ' : u'\n';
                started = true;

                const u32 textStart = line.Start + line.TextStart;
                if (line.FirstOpened < line.Depth && line.Containers[line.Depth - 1].Kind != ContainerKind::Quote)
                    for (u32 at = max(low, line.Start); at < min(high, textStart); ++at) copy[length++] = text[at];

                const u32 start = max(low, textStart);
                const u32 end = min(high, line.Start + line.TextEnd);
                if (start >= end) continue;
                SChar* shown = copy + length;
                SStr_CopyRaw(shown, text + start, end - start);
                const Look::Replacements replacements = Look::ReplacementsIn(*state, text, { i, i + 1 }, start, end, scratch.Arena);
                for (u32 j = 0; j < replacements.Items.Count; ++j)
                {
                    const TextCore::TextReplacement& item = replacements.Items.Data[j];
                    for (u32 k = 0; k < item.Length; ++k) shown[item.Start + k] = item.Char;
                }
                for (u32 at = 0; at < end - start; ++at)
                    if (shown[at] != TextCore::HiddenChar) copy[length++] = shown[at];
            }
            if (length) Clipboard::SetText(copy, length);
            SArena_EndScratch(scratch);
        }

        Size32 MeasureMarkdown(LayoutNode* node, Constraints constraints)
        {
            return Internal::MeasureTextBlock(node, &AsElement(node)->DataAs<Result>().Text, {}, constraints);
        }

        void RenderMarkdown(Element* element)
        {
            DefaultRenderBackground(element);
            Result::Data& data = element->DataAs<Result>();
            const Rect32 content = element->Geometry.ContentRect;
            const Rect32 clip = Internal::VisibleClipRect(element);
            const TextCore::Block block = Internal::PlaceTextBlock(&data.Text, {}, content, &clip);
            if (!block.Layout) return;
            data.LineCount = block.LineCount;
            u32 first = 0;
            u32 end = 0;
            TextCore::VisibleLines(block, &first, &end);
            if (first >= end) return;
            Paint::DrawBlocks(*data.View, block, first, end);
            Internal::DrawTextBlock(&data.Text, {}, content, clip, Paint::TextLayers(*data.View, *block.Layout, first, end));
        }

        Opt<u32> ProcessPointer(Element& element, Result::Data* data, const Result& result)
        {
            State* state = data->View;
            state->HoveredLink = {};
            const Rect32 content = element.Geometry.ContentRect;
            const bool pointer = (result.Flags & (LeftPressed | LeftDragging | LeftClicked | LeftDoubleClicked | LeftTripleClicked)) != 0;
            if (content.Right <= content.Left || content.Bottom <= content.Top || (!element.State.IsHot && !pointer)) return {};
            const TextCore::Block block = Internal::PlaceTextBlock(&data->Text, {}, content);
            if (!block.Layout) return {};
            const Point32 mouse = GetMousePositionInScrollSpace(&element);
            state->HoveredLink = Links::At(state, block, mouse);
            return Internal::ApplyLinkedTextPointer(element, &state->Press, &state->Selection, result, &data->Text, block, mouse, state->HoveredLink);
        }

        Opt<u32> ProcessKeys(State* state, const Result& result)
        {
            Opt<u32> clicked = {};
            for (const KeyboardOp& op : result.Keyboard)
            {
                switch (op.Kind)
                {
                case KeyboardOpKind::Cancel:
                    state->Selection.Mark = state->Selection.Cursor;
                    state->FocusedLink = {};
                    break;
                case KeyboardOpKind::Edit:
                    if (op.Edit.Op == Input::EditOp::SelectAll) TextCore::Select(&state->Selection, state->Length(), 0, state->Length());
                    else if (op.Edit.Op == Input::EditOp::Copy) CopySelection(state);
                    break;
                case KeyboardOpKind::Navigate:
                {
                    const i32 direction = op.Navigate.DeltaX ? op.Navigate.DeltaX : op.Navigate.DeltaY;
                    if (!direction) break;
                    const Opt<u32> next = Links::Next(state, state->FocusedLink, direction);
                    state->FocusedLink = next || !state->FocusedLink ? next : Links::Next(state, {}, direction);
                    break;
                }
                case KeyboardOpKind::Submit:
                case KeyboardOpKind::Space: clicked = state->FocusedLink; break;
                default: break;
                }
            }
            return clicked;
        }

        namespace Typing
        {
            MarkdownEdits::Source SourceOf(State* state) { return { &state->Doc, state->Text(), state->Length() }; }

            MarkdownEdits::Selection SelectionOf(const State* state)
            {
                return { TextCore::GetCursor(state->Shown()), TextCore::GetMark(state->Shown()) };
            }

            const Line& LineAtCaret(const State* state)
            {
                return state->Doc.Lines.Data[LineAt(state->Doc, TextCore::GetCursor(state->Shown()))];
            }

            bool Apply(State* state, const Opt<MarkdownEdits::Change>& change)
            {
                if (!change) return false;
                TextCore::ReplaceRange(state->Shown(), change->Start, change->End, change->Text, change->Length);
                TextCore::SetSelection(state->Shown(), change->After.Cursor, change->After.Mark);
                return true;
            }

            bool OnKey(void* context, const KeyboardOp& op)
            {
                State* state = (State*)context;
                Sync::Update(state);

                MarkdownEdits::Selection selection = SelectionOf(state);
                const Line& line = LineAtCaret(state);
                const u32 start = line.Start + MarkdownEdits::ContentStart(line);
                if (selection.IsEmpty() && selection.Cursor < start)
                {
                    selection = { start, start };
                    TextCore::SetSelection(state->Shown(), start, start);
                }

                const MarkdownEdits::Source source = SourceOf(state);
                switch (op.Kind)
                {
                case KeyboardOpKind::Submit:
                    return !TextCore::SubmitSurfaces(TextCore::GetConfig(state->Shown()), op.Modifiers)
                        && Apply(state, MarkdownEdits::BreakLine(source, selection, GetArena()));
                case KeyboardOpKind::Edit:
                    return op.DeletePressed() && Apply(state, MarkdownEdits::Delete(source, selection, op.Edit.DeltaX > 0, GetArena()));
                case KeyboardOpKind::Tab:
                    return Apply(state, MarkdownEdits::Nest(source, selection, op.TabDirection > 0, GetArena()));
                default: return false;
                }
            }

            Opt<u32> BoxAt(const State& state, const TextCore::Block& block, Point32 point)
            {
                const u32 index = LineAt(state.Doc, TextCore::IndexAt(block, point));
                const Line& line = state.Doc.Lines.Data[index];
                if (!line.Task) return {};
                const Rect32 row = TextCore::LineRect(block, TextCore::FirstLineOfParagraph(block.Layout, index));
                const Rect32 box = TransformRect(Paint::TaskBox(state, block, line, row),
                    ScrollOffset{ -(i32)roundf(block.ScrollX), -(i32)roundf(block.ScrollY) });
                return PointInRect(point, box) ? Opt<u32>(line.Start + line.PrefixEnd + 1) : Opt<u32>{};
            }

            bool OnPointer(void* context, const ElementResult& result, const TextCore::EditView& view)
            {
                State* state = (State*)context;
                state->EditorContent = view.TextElement;
                state->Pressed = result.Box->State.IsActive;
                state->HoveredLink = {};
                const bool clicked = result.Flags & LeftClicked;
                Opt<u32> box = {};
                if (view.Frame.Layout && (result.Box->State.IsHot || state->Pressed || clicked))
                {
                    const TextCore::Block block = TextCore::FrameBlock(view.Frame, view.TextRect);
                    const Point32 mouse = GetMousePositionInScrollSpace(view.TextElement);
                    box = BoxAt(*state, block, mouse);
                    if (!box && ::Input::HasPrimaryModifier(result.Modifiers)) state->HoveredLink = Links::At(state, block, mouse);
                }
                if (box || state->HoveredLink) Internal::SetElementCursor(*view.TextElement, Cursor::Hand);

                if (result.Flags & LeftPressed)
                {
                    state->PressedBox = box;
                    state->Press = { state->HoveredLink };
                }
                const bool taken = state->PressedBox || state->Press.Link;
                if (!clicked) return taken;
                if (state->PressedBox && box == state->PressedBox)
                {
                    const bool checked = state->Text()[box.Value] != u' ';
                    Sync::Replace(state, { box.Value, 1, 1 }, checked ? S(" ") : S("x"));
                }
                if (state->Press.Link && state->HoveredLink == state->Press.Link) state->ClickedLink = state->HoveredLink;
                state->PressedBox = {};
                state->Press = {};
                return taken;
            }

            void OnPaint(void* context, const TextCore::Block& block, u32 firstRow, u32 endRow, TextCore::PaintLayers* layers)
            {
                State& state = *(State*)context;
                if (firstRow >= endRow) return;
                Paint::DrawBlocks(state, block, firstRow, endRow);
                const TextCore::PaintLayers text = Paint::TextLayers(state, *block.Layout, firstRow, endRow);
                layers->Paints = text.Paints;
                layers->PaintCount = text.PaintCount;
                layers->Backgrounds = text.Backgrounds;
                layers->BackgroundCount = text.BackgroundCount;
            }

            void SetEditing(State* state, bool editing)
            {
                if (state->Editing == editing) return;
                const TextEditor::TextView text = Markdown::Text(state);
                if (editing)
                {
                    if (!state->Editor)
                    {
                        state->Editor = TextEditor::MakeState();
                        state->Hooks = { .Context = state, .Pointer = OnPointer, .Key = OnKey, .Paint = OnPaint };
                        TextEditor::SetHooks(state->Editor, &state->Hooks);
                        TextCore::SetStyleProvider(TextEditor::EditState(state->Editor), {
                            .Context = state,
                            .Update = [](void* context, TextCore::State*) { Sync::Update((State*)context); },
                            .Resolve = Look::ResolveParagraph,
                        });
                    }
                    const TextEditor::TextView edited = TextEditor::Text(state->Editor);
                    if (!SStr_EqualsCounted(edited.Data, edited.Length, text.Data, text.Length)) TextEditor::SetText(state->Editor, text.Data, text.Length);
                    state->EditorRevision = TextEditor::Revision(state->Editor);
                    state->Pending = {};
                }
                else
                {
                    SStringInternal::ReplaceRange(state->Source, 0, SString_Length(state->Source), text.Data, text.Length);
                    state->Pending = { 0, SString_Length(TextCore::GetText(state->Display)), text.Length };
                }
                state->Editing = editing;
                state->Selection = {};
                state->HoveredLink = state->FocusedLink = state->Reveal = state->PressedBox = {};
                state->Press = {};
                state->Pressed = false;
                MarkdownCore::Release(&state->Doc);
            }

            void Command(State* state, const Opt<MarkdownEdits::Change>& change)
            {
                if (!Apply(state, change)) return;
                TextEditor::SelectRange(state->Editor, change->After.Cursor, change->After.Mark);
            }

            void UseActions(State* state, const Actions& actions, bool enabled)
            {
                const Input::ActionHandle formats[] = { actions.Bold, actions.Italic, actions.Strikethrough, actions.Code, actions.Link };
                for (u32 i = 0; i < LoopUI::ArrayCount(formats); ++i)
                    if (Input::Use(formats[i], enabled)) ToggleFormat(state, (Format)i);
                for (u32 i = 0; i < LoopUI::ArrayCount(actions.Headings); ++i)
                    if (Input::Use(actions.Headings[i], enabled)) SetHeading(state, i);
            }
        }

        Result BuildEditor(const SChar* id, State* state, const Options& options)
        {
            const u64 before = TextEditor::Revision(state->Editor);
            const bool enabled = !options.Behavior.Disabled.Or(false) && TextEditor::IsFocused(state->Editor);
            Typing::UseActions(state, options._Actions, enabled);

            TextEditor::Options editor = {};
            static_cast<ElementOptionsData&>(editor) = options.WithDefaults(ElementOptions{}.LineHeight(1.5f));
            editor.Placeholder(options._Placeholder).AutoFocus(options._AutoFocus).Bare(options._Bare).ScrollPastEnd(false);
            const ElementText text = IsComponentPart(id) ? editor.Text : editor.Text.WithDefaults(GetInheritedStyle().Text);
            Sync::SetFonts(state, text.ToFontSpec((u16)Theme::FontSize()));
            Sync::Update(state);

            Result result = {};
            static_cast<ElementResult&>(result) = TextEditor::Build(id, state->Editor, editor);
            if (!options.Behavior.CaptureTab) state->EditorContent->Behavior.CaptureTab = MarkdownEdits::IsInList(Typing::LineAtCaret(state));
            const TextEditor::SelectionRange selection = TextEditor::Selection(state->Editor);
            result.HoveredUrl = Links::UrlOf(state, state->HoveredLink, GetArena());
            result.ClickedUrl = Links::UrlOf(state, state->ClickedLink, GetArena());
            state->ClickedLink = {};
            result.SelectionStart = selection.Start;
            result.SelectionEnd = selection.End;
            result.Changed = TextEditor::Revision(state->Editor) != before;
            return result;
        }

        void DestroyState(State* state)
        {
            if (state->Editor) TextEditor::ReleaseState(state->Editor);
            TextCore::ReleaseState(state->Display);
            MarkdownCore::Release(&state->Doc);
            SString_Release(state->Source);
        }

        Internal::StatePool<State, DestroyState> g_statePool("UI::Markdown::State");
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->Source = SString_MakeGrowable();
        state->Display = TextCore::MakeState({
            .Editable = true,
            .Multiline = true,
            .DocumentEditor = true,
            .BufferReserve = SString_DefaultGrowableReserve,
            .UndoBudgetBytes = 1,
        });
        TextCore::SetStyleProvider(state->Display, { .Context = state, .Resolve = Look::ResolveParagraph });
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    void SetText(State* state, const SChar* text, u32 length)
    {
        S_FAIL_IF(!state || (!text && length));
        state->Streaming = false;
        const TextEditor::TextView before = Text(state);
        Edit edit = { 0, before.Length, length };
        const u32 dropped = Sync::Trim(&edit, before.Data, text);
        if (!state->Editing) Sync::Replace(state, edit, text + dropped);
        else if (edit.OldLength || edit.NewLength) TextEditor::SetText(state->Editor, text, length);
    }

    void Append(State* state, const SChar* text, u32 length)
    {
        S_FAIL_IF(!state || (!text && length));
        Sync::Replace(state, { .Start = Text(state).Length, .NewLength = length }, text);
        state->Streaming = true;
    }

    void Finish(State* state)
    {
        S_FAIL_IF(!state);
        state->Streaming = false;
    }

    TextEditor::TextView Text(const State* state)
    {
        S_FAIL_IF(!state);
        return state->Editing ? TextEditor::Text(state->Editor) : TextEditor::TextView{ state->Source.Data->Base, SString_Length(state->Source) };
    }

    TextEditor::State* Editor(State* state)
    {
        S_FAIL_IF(!state);
        return state->Editing ? state->Editor : nullptr;
    }

    void ToggleFormat(State* state, Format format)
    {
        S_FAIL_IF(!state);
        if (!state->Editing) return;
        constexpr InlineKind c_kinds[] = { InlineKind::Strong, InlineKind::Emphasis, InlineKind::Strike, InlineKind::Code, InlineKind::Link };
        Sync::Update(state);
        Typing::Command(state, MarkdownEdits::ToggleInline(Typing::SourceOf(state), Typing::SelectionOf(state), c_kinds[(u32)format], GetArena()));
    }

    void SetHeading(State* state, u32 level)
    {
        S_FAIL_IF(!state || level > 6);
        if (!state->Editing) return;
        Sync::Update(state);
        Typing::Command(state, MarkdownEdits::SetHeading(Typing::SourceOf(state), Typing::SelectionOf(state), level, GetArena()));
    }

    Actions RegisterActions()
    {
        const auto add = [](const SChar* id, const SChar* label, SChar key, u16 modifiers = 0)
        {
            return Input::RegisterAction(id, Input::ActionOptions{}.Label(label).Default(::Input::PrimaryChord(::Input::Keys::Character(key), modifiers)));
        };
        Actions actions = {
            .Bold = add(S("markdown.bold"), S("Bold"), u'b'),
            .Italic = add(S("markdown.italic"), S("Italic"), u'i'),
            .Strikethrough = add(S("markdown.strikethrough"), S("Strikethrough"), u'x', ::Input::Modifier::Shift),
            .Code = add(S("markdown.code"), S("Inline code"), u'e'),
            .Link = add(S("markdown.link"), S("Link"), u'k', ::Input::Modifier::Shift),
        };
        const u16 headingModifier = ::Input::GetPrimaryModifier() == ::Input::Modifier::Control ? ::Input::Modifier::Shift : ::Input::Modifier::Alt;
        for (u32 level = 0; level < LoopUI::ArrayCount(actions.Headings); ++level)
        {
            SChar id[24];
            SChar label[16];
            SStr_Format(id, S("markdown.heading%u"), level);
            SStr_Format(label, S("Heading %u"), level);
            actions.Headings[level] = add(id, level ? label : S("Plain text"), (SChar)(u'0' + level), headingModifier);
        }
        return actions;
    }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!state);
        state->CodeHighlights = options._CodeHighlights;
        state->CodeHighlightsUserData = options._CodeHighlightsUserData;
        Typing::SetEditing(state, !options._ReadOnly);
        if (state->Editing) return BuildEditor(id, state, options);
        Sync::Update(state);

        const bool disabled = options.Behavior.Disabled.Or(false);
        ElementOptions resolved = options.WithDefaults(ElementOptions{}.Width(SizeFill()).LineHeight(1.5f));
        Internal::ApplyTextInteractionBehavior(&resolved.Behavior, !disabled, true);
        Element& element = MakeElement<Result>(id, resolved);
        element.Style.RenderBackground = RenderMarkdown;
        element.Measure = MeasureMarkdown;
        element.ContentMinHeightIsNatural = 1;

        Result::Data& data = element.DataAs<Result>();
        data.View = state;

        Internal::InitRetainedText(&data.Text, state->Display, resolved, IsComponentPart(id) ? nullptr : &GetInheritedStyle());
        Sync::SetFonts(state, data.Text.Font);

        Result result = MakeResult<Result>(ResultFromElement(&element));
        if (disabled)
        {
            state->Selection = {};
            state->HoveredLink = {};
        }
        if (disabled || result.KeyboardFocus == KeyboardFocusState::None) state->FocusedLink = {};
        if (disabled) return result;

        const Opt<u32> pressed = ProcessPointer(element, &data, result);
        const Opt<u32> submitted = ProcessKeys(state, result);
        if (!options.Style.Cursor) Internal::SetElementCursor(element, state->HoveredLink ? Cursor::Hand : Cursor::IBeam);
        result.HoveredUrl = Links::UrlOf(state, state->HoveredLink, GetArena());
        result.ClickedUrl = Links::UrlOf(state, pressed ? pressed : submitted, GetArena());
        result.SelectionStart = state->Selection.Low();
        result.SelectionEnd = state->Selection.High();
        return result;
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        State* state = data.View;
        const bool selection = state && !state->Selection.IsEmpty();
        const SChar* hovered = state ? Links::UrlOf(state, state->HoveredLink, arena) : nullptr;
        const SChar* focused = state ? Links::UrlOf(state, state->FocusedLink, arena) : nullptr;
        Json::Value value = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &value, S("text"), Json::MakeString(arena, state ? state->Source.Data->Base : S("")));
        Json::ObjectSet(arena, &value, S("lineCount"), Json::MakeNumber(data.LineCount));
        Json::ObjectSet(arena, &value, S("selectionStart"), selection ? Json::MakeNumber(state->Selection.Low()) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("selectionEnd"), selection ? Json::MakeNumber(state->Selection.High()) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("hoveredLink"), hovered ? Json::MakeString(arena, hovered) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("focusedLink"), focused ? Json::MakeString(arena, focused) : Json::MakeNull());
        return value;
    }
}
