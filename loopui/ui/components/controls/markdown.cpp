#include "loopui/pch.h"
#include "loopui/ui/components/controls/markdown.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/internal/markdown_core.h"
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
        SString Source = {};
        Edit Pending = {};
        bool Streaming = false;

        Document Doc = {};
        TextCore::State* Display = nullptr;

        TextCore::Selection Selection = {};
        Internal::LinkPress Press = {};
        Opt<u32> HoveredLink = {};
        Opt<u32> FocusedLink = {};

        Renderer::FontSpec Font = {};
        Font::Family CodeFont = {};

        const SChar* Text() const { return TextCore::PeekText(Display).Data->Base; }
        u32 Length() const { return SString_Length(TextCore::PeekText(Display)); }
        u16 Em(f32 multiplier) const { return (u16)(Font.Size * multiplier + 0.5f); }
    };

    struct Result::Data
    {
        TextResult::Data Text = {};
        State* View = nullptr;
        CodeHighlighter CodeHighlights = nullptr;
        void* CodeHighlightsUserData = nullptr;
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

            bool IsCollapsed(const Line& line)
            {
                return (line.Kind == BlockKind::Blank && !line.EmptyItem) || line.Kind == BlockKind::SetextUnderline
                    || line.Kind == BlockKind::Definition || line.Kind == BlockKind::Pending;
            }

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

            f32 SpaceBefore(const Document& document, u32 line)
            {
                const Line* lines = document.Lines.Data;
                if (lines[line].Continues || IsCollapsed(lines[line])) return 0.0f;
                bool apart = false;
                u32 above = line;
                while (above && IsCollapsed(lines[above - 1])) apart |= lines[--above].Kind == BlockKind::Blank;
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
                if (IsCollapsed(line)) return { .FixedHeight = (u16)0 };

                TextCore::ParagraphBox box = { .InsetLeft = Inset(state, line, line.Depth), .SpaceBefore = state.Em(SpaceBefore(state.Doc, index)) };
                const u16 padding = state.Em(c_codePadding);
                const bool last = EndsBlock(state.Doc, index);
                switch (line.Kind)
                {
                case BlockKind::Heading: box.LineHeight = state.Em(c_headingSizes[line.Level - 1] * c_headingLineHeight); break;
                case BlockKind::Rule: box.FixedHeight = state.Em(1.0f); break;
                case BlockKind::FenceOpen: box.FixedHeight = (u16)(last ? padding * 2 : padding); break;
                case BlockKind::FenceClose: box.FixedHeight = padding; break;
                case BlockKind::Code:
                    box.InsetLeft += padding;
                    box.InsetRight = padding;
                    if (!line.Continues) box.SpaceBefore += padding;
                    if (last) box.SpaceAfter = padding;
                    break;
                default: break;
                }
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
                    out.Add(line.Start, line.Start + line.TextStart);
                    out.Add(line.Start + line.TextEnd, line.End());

                    const InlineBlock& inlines = InlinesOf(&state.Doc, text, i);
                    if (i != max(lines.First, inlines.Lines.First)) continue;
                    for (u32 j = 0; j < inlines.Count; ++j)
                    {
                        const Inline& item = inlines.Items[j];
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

            void AddSpans(State& state, const SChar* text, LineRange lines, SArray<TextSpan>* out)
            {
                for (u32 i = lines.First; i < lines.End; ++i)
                {
                    const Line& line = state.Doc.Lines.Data[i];
                    u16 fontSize = state.Font.Size;
                    TextSpan span = { .Start = line.Start + line.TextStart, .Length = line.TextEnd - line.TextStart };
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
                    SArray_Push(out, span);

                    const InlineBlock& inlines = InlinesOf(&state.Doc, text, i);
                    if (i != max(lines.First, inlines.Lines.First)) continue;
                    for (u32 j = 0; j < inlines.Count; ++j) SArray_Push(out, SpanOf(state, inlines.Items[j], fontSize));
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

            void ReplaceSource(State* state, Edit edit, const SChar* text)
            {
                if (!edit.OldLength && !edit.NewLength) return;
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

                const u32 first = changed.First ? changed.First - 1 : 0;
                u32 last = changed.End;
                while (last < count && Look::IsCollapsed(lines[last])) ++last;
                last = min(last, count - 1);
                TextCore::MarkStylesDirty(state->Display, TextCore::ParagraphAt(state->Display, lines[first].Start),
                    TextCore::ParagraphAt(state->Display, lines[last].Start) + 1);
            }

            void Update(State* state)
            {
                const bool finished = state->Doc.Streaming && !state->Streaming;
                Edit edit = state->Pending;
                if (state->Doc.Lines.Count && !edit.OldLength && !edit.NewLength && !finished) return;
                state->Pending = {};
                const u32 length = SString_Length(state->Source);
                if (finished) Extend(&edit, { .Start = length });
                const LineRange changed = MarkdownCore::Update(&state->Doc, state->Source.Data->Base, length, edit, state->Streaming);
                UpdateDisplay(state, edit, changed);
            }

            void SetFonts(State* state, const Renderer::FontSpec& font)
            {
                state->Font = font;
                const Font::Family codeFont = Theme::MonoFontFamily();
                if (state->CodeFont == codeFont) return;
                state->CodeFont = codeFont;
                TextCore::MarkStylesDirty(state->Display, 0, UINT32_MAX);
            }
        }

        namespace Paint
        {
            void DrawListMarker(const State& state, const TextCore::Block& block, const Line& line, u32 depth, Rect32 row)
            {
                row.Left = block.Content.Left + Look::Inset(state, line, depth);
                row.Right = block.Content.Left + Look::Inset(state, line, depth + 1) - state.Em(Look::c_markerGap);

                if (line.Task && depth + 1 == line.Depth)
                {
                    const i32 size = state.Em(1.0f);
                    const i32 top = (row.Top + row.Bottom - size) / 2;
                    const Rect32 box = { row.Right - size, top, row.Right, top + size };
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
                    if (Look::IsCollapsed(line)) continue;

                    const bool firstOfLine = i == firstOfParagraph;
                    const bool lastOfLine = i + 1 == layout.LineCount || layout.LineAt(i + 1).ParagraphIndex != row.ParagraphIndex;
                    const i32 rowTop = TextCore::RowTop(block, i);
                    const i32 top = rowTop + (firstOfLine ? state.Em(Look::SpaceBefore(state.Doc, index)) : 0);
                    const i32 bottom = TextCore::RowTop(block, (i64)i + 1);
                    const i32 inset = left + Look::Inset(state, line, line.Depth);
                    const Rect32 text = TextCore::LineRect(block, i);

                    if (Look::IsCode(line))
                        panel.Add({ inset, top, right, bottom }, firstOfLine && !line.Continues, lastOfLine && Look::EndsBlock(state.Doc, index));
                    if (line.Kind == BlockKind::Rule)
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

            void AddCodeHighlights(const State& state, const Result::Data& data, const TextCore::Layout& layout, LineRange visible, SArray<TextSpan>* spans)
            {
                if (!data.CodeHighlights) return;
                TextHighlightSink sink = { ._Context = spans };
                sink._Add = [](void* context, const TextHighlight& highlight) { SArray_Push((SArray<TextSpan>*)context, TextCore::SpanFrom(highlight)); };
                const Line* lines = state.Doc.Lines.Data;
                for (u32 i = visible.First; i < visible.End;)
                {
                    const u32 first = i++;
                    if (!Look::IsCode(lines[first])) continue;
                    while (i < visible.End && lines[i].Continues) ++i;
                    const CodeBlock code = CodeBlockAt(state, layout, { first, i });
                    if (code.VisibleStart < code.VisibleEnd) data.CodeHighlights(data.CodeHighlightsUserData, code, &sink);
                }
            }

            TextCore::PaintLayers TextLayers(State& state, const Result::Data& data, const TextCore::Layout& layout, u32 firstRow, u32 endRow)
            {
                const u32 start = layout.LineAt(firstRow).Start;
                const u32 end = layout.LineAt(endRow - 1).VisibleEnd();
                const LineRange lines = Look::LinesIn(state.Doc, start, end);
                const SArenaTemp scratch = SArena_BeginScratch(GetArena());
                SArray<TextSpan> spans = SArray_Make<TextSpan>(scratch.Arena, 64);
                Look::AddSpans(state, layout.Text, lines, &spans);
                AddCodeHighlights(state, data, layout, lines, &spans);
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
                if ((Look::IsCollapsed(line) && line.Kind != BlockKind::Blank) || line.Kind == BlockKind::FenceOpen || line.Kind == BlockKind::FenceClose) continue;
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
            Internal::DrawTextBlock(&data.Text, {}, content, clip, Paint::TextLayers(*data.View, data, *block.Layout, first, end));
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

        void DestroyState(State* state)
        {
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
        Edit edit = { 0, SString_Length(state->Source), length };
        const u32 dropped = Sync::Trim(&edit, state->Source.Data->Base, text);
        Sync::ReplaceSource(state, edit, text + dropped);
        state->Streaming = false;
    }

    void Append(State* state, const SChar* text, u32 length)
    {
        S_FAIL_IF(!state || (!text && length));
        Sync::ReplaceSource(state, { .Start = SString_Length(state->Source), .NewLength = length }, text);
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
        return { state->Source.Data->Base, SString_Length(state->Source) };
    }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!state);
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
        data.CodeHighlights = options._CodeHighlights;
        data.CodeHighlightsUserData = options._CodeHighlightsUserData;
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
