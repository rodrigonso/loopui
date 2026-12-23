#include "loopui/pch.h"
#include "loopui/ui/components/controls/markdown_internal.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/text_editor_internal.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/markdown_core.h"
#include "loopui/ui/components/internal/scroll_core.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/scrollbar.h"
#include "loopui/ui/components/primitives/text_internal.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/platform/input/input.h"
#include "loopui/renderer/renderer.h"
#include "loopui/runtime/clipboard.h"

namespace UI::Markdown
{
    namespace Core = MarkdownCore;
    namespace W = MarkdownCore::Wysiwyg;
    using CoreKind = Core::BlockKind;
    using Core::Container;
    using Core::ContainerKind;
    using Core::Document;
    using Core::Edit;
    using Core::Inline;
    using Core::InlineBlock;
    using Core::InlineKind;
    using Core::InlinesOf;
    using Core::IsCode;
    using Core::IsTable;
    using Core::Line;
    using Core::LineAt;
    using Core::LineRange;
    using Core::MaxColumns;
    using Core::SplitCells;
    using Core::TextRange;

    struct Embed
    {
        LineRange Lines = {};
        u8 Columns = 1;
        bool IsTable = false;
        bool Measured = false;
        u16 Natural[MaxColumns] = {};
        u16 Widths[MaxColumns] = {};
        Renderer::TextAlign Aligns[MaxColumns] = {};
        ImageSource Image = {};
    };

    struct PendingScroll
    {
        u32 Offset = 0;
        ScrollAlignment Alignment = ScrollAlignment::Nearest;
        u8 Waits = 0;
    };

    struct Interaction
    {
        Opt<u32> Hovered = {};
        Internal::LinkPress Press = {};

        ElementID Reader = {};
        TextCore::Selection Selection = {};
        Opt<u32> FocusedLink = {};
        Opt<u32> CopiedCode = {};
        u64 CopiedUntilUs = 0;

        Opt<u32> Clicked = {};
    };

    struct WysiwygState
    {
        W::Doc Doc = {};
        bool Ready = false;
        ElementID Canvas = {};
        ScrollCore::LinearState ScrollY = {};
        f32 ViewportWidth = 0.0f;
        f32 ViewportHeight = 0.0f;
        bool ViewportMeasured = false;
        bool AutoFocusApplied = false;
        bool WasFocused = false;
        bool CaretMoved = false;
        u64 CaretBlinkBaseUs = 0;
        Opt<u32> PressedTask = {};
        const SChar* HoveredLink = nullptr;
        const SChar* ClickedLink = nullptr;
        const SChar* HoveredImage = nullptr;
        const SChar* ClickedImage = nullptr;
        u32 CopiedBlockId = 0;
        u64 CopiedUntilUs = 0;
        u64 CachedSelRevision = UINT64_MAX;
        W::Pos CachedSelAnchor = {};
        W::Pos CachedSelFocus = {};
        u32 CachedSelAnchorOff = 0;
        u32 CachedSelFocusOff = 0;

        TextInput::State* LangInput = nullptr;
        u32 LangBlockId = 0;
        u64 LangInputRevision = 0;

        bool LinkPopoverOpen = false;
        TextInput::State* LinkUrlInput = nullptr;
        TextInput::State* LinkTextInput = nullptr;
        Rect32 LinkAnchor = {};
        bool LinkHadExisting = false;
        bool LinkFocusPending = false;

        bool ImagePopoverOpen = false;
        TextInput::State* ImageUrlInput = nullptr;
        TextInput::State* ImageAltInput = nullptr;
        Rect32 ImageAnchor = {};
        u32 ImageEditBlock = UINT32_MAX;
        bool ImageFocusPending = false;
    };

    struct State : Interaction
    {
        Mode ActiveMode = Mode::ReadOnly;
        SString Source = {};
        TextCore::State* Display = nullptr;
        TextEditor::State* Editor = nullptr;
        Element* EditorContent = nullptr;
        TextCore::EditHooks Hooks = {};

        State* Newer = nullptr;
        State* Older = nullptr;
        u32 BuiltFrame = 0;

        Document Doc = {};
        u32 LinesWithoutLinks = 0;
        Edit Pending = {};
        u64 TextRevision = 0;
        u64 EditorRevision = 0;
        u64 ContentVersion = 1;
        u64 LayoutVersion = 0;
        u64 EditorBuiltVersion = 0;
        bool ReaderLaidOut = false;
        Opt<PendingScroll> PendingScroll = {};
        f32 ReaderLineHeight = 0.0f;
        Renderer::TextAlign ReaderAlign = {};
        bool Streaming = false;

        SArray<Embed> Embeds = {};
        bool EmbedsChanged = false;
        f32 EmbedWidth = 0.0f;

        bool CopyMarkdown = false;
        bool FocusRequested = false;
        u16 CodeHeader = 0;
        u16 CodeFontSize = 0;
        Renderer::FontSpec Font = {};
        Font::Family CodeFont = {};
        u64 FontGeneration = 0;
        Color TextColor = {};
        TextHighlightCallback Highlights = nullptr;
        void* HighlightsUserData = nullptr;
        CodeHighlighter CodeHighlights = nullptr;
        void* CodeHighlightsUserData = nullptr;
        ImageLoader Images = nullptr;
        void* ImagesUserData = nullptr;

        WysiwygState W = {};

        bool IsSource() const { return ActiveMode == Mode::Source; }
        bool IsWysiwyg() const { return ActiveMode == Mode::Wysiwyg; }
        TextCore::State* Shown() const { return IsSource() ? TextEditor::EditState(Editor) : Display; }
        const SChar* Text() const { return Markdown::Text(this).Data; }
        u32 Length() const { return Markdown::Text(this).Length; }
        u16 Em(f32 multiplier) const { return (u16)(Font.Size * multiplier + 0.5f); }
    };

    struct Result::Data
    {
        TextResult::Data Text = {};
        State* View = nullptr;
        u32 LineCount = 0;
        Rect32 ButtonArea = {};
    };

    struct WysiwygCanvasResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("markdownCanvas");
        struct Data
        {
            State* View = nullptr;
            W::Theme Theme = {};
            const SChar* Placeholder = nullptr;
            bool Focused = false;
            bool ShowCaret = false;
        };
        static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
    };

    namespace
    {
        constexpr u16 c_codeHeaderPadding = Theme::Spacing::XS;
        constexpr u64 c_copiedUs = 1'600'000;
        constexpr u64 c_caretBlinkUs = 530'000;
        constexpr u16 c_minThumbDesign = 28;

        namespace Look
        {
            constexpr f32 c_headingSizes[] = { 1.7f, 1.4f, 1.2f, 1.05f, 1.0f, 0.92f };
            constexpr f32 c_headingLineHeight = 1.3f;
            constexpr f32 c_codeSize = 0.92f;
            constexpr f32 c_codePadding = 0.75f;
            constexpr f32 c_markerGap = 0.45f;

            bool IsCollapsed(const State& state, const Line& line)
            {
                if (state.IsSource()) return false;
                return (line.Kind == CoreKind::Blank && !line.EmptyItem) || line.Kind == CoreKind::SetextUnderline
                    || line.Kind == CoreKind::Definition || line.Kind == CoreKind::Pending;
            }

            const Embed* EmbedAt(const State& state, u32 line)
            {
                u32 low = 0;
                u32 high = state.Embeds.Count;
                while (low < high)
                {
                    const u32 middle = (low + high) / 2;
                    if (state.Embeds.Data[middle].Lines.End <= line) low = middle + 1;
                    else high = middle;
                }
                const Embed* embed = state.Embeds.Data + low;
                return low < state.Embeds.Count && line >= embed->Lines.First ? embed : nullptr;
            }

            const Embed* DrawnAt(const State& state, u32 line)
            {
                if (state.IsSource()) return nullptr;
                const Embed* embed = EmbedAt(state, line);
                if (!embed || (!embed->IsTable && !embed->Image.Width)) return nullptr;
                return embed;
            }

            bool JoinsPrevious(const Document& document, u32 line)
            {
                const Line* lines = document.Lines.Data;
                return line && lines[line].Continues && !lines[line].Long && !lines[line - 1].HardBreak
                    && (lines[line].Kind == CoreKind::Paragraph || lines[line].Kind == CoreKind::Heading);
            }

            TextEditor::TextView LanguageOf(const SChar* text, const Line& fence)
            {
                TextEditor::TextView language = { text + fence.Start + fence.TextStart, 0 };
                while (language.Length < fence.TextEnd - fence.TextStart && language.Data[language.Length] != u' ') ++language.Length;
                return language;
            }

            bool EndsBlock(const Document& document, u32 line)
            {
                return line + 1 >= document.Lines.Count || !document.Lines.Data[line + 1].Continues;
            }

            f32 SpaceBefore(const State& state, u32 line)
            {
                const Line* lines = state.Doc.Lines.Data;
                if (lines[line].Continues || IsCollapsed(state, lines[line])) return 0.0f;
                if (state.IsSource()) return line && lines[line].Kind == CoreKind::Heading ? 0.5f : 0.0f;
                bool apart = false;
                u32 above = line;
                while (above && IsCollapsed(state, lines[above - 1])) apart |= lines[--above].Kind == CoreKind::Blank;
                if (!above) return 0.0f;
                if (lines[line].Kind == CoreKind::Heading) return 1.2f;
                if (lines[above - 1].Kind == CoreKind::Heading) return 0.5f;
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
                if (state.IsSource()) return out;
                for (u32 i = lines.First; i < lines.End; ++i)
                {
                    const Line& line = state.Doc.Lines.Data[i];
                    out.Add(line.Start, line.Start + line.TextStart);
                    if (line.Kind == CoreKind::Rule) out.Add(line.Start, line.End());
                    else out.Add(line.Start + line.TextEnd, line.End());
                    if (IsTable(line) && !DrawnAt(state, i)) continue;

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
                        if (item.Kind == InlineKind::Code && IsTable(line))
                            for (u32 at = item.TextStart; at + 1 < item.TextEnd; ++at)
                                if (text[at] == u'\\' && text[at + 1] == u'|') out.Add(at, at + 1);
                        out.Add(item.TextEnd, item.End);
                    }
                }
                return out;
            }

            u16 CodeSize(const State& state, u16 fontSize)
            {
                if (!state.CodeFontSize) return max((u16)1, (u16)(fontSize * c_codeSize + 0.5f));
                if (fontSize == state.Font.Size) return state.CodeFontSize;
                return max((u16)1, (u16)((f32)fontSize * (f32)state.CodeFontSize / (f32)max(state.Font.Size, (u16)1) + 0.5f));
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
                    span.FontSize = CodeSize(state, fontSize);
                    span.BackgroundColor = Theme::GetColor(Theme::ColorToken::SurfaceSubtle);
                    span.CornerRadius = Sp(Theme::Spacing::XS);
                    span.HorizontalPadding = Sp(Theme::Spacing::XXS);
                    break;
                case InlineKind::Link:
                {
                    const bool focused = state.FocusedLink && state.FocusedLink.Value == item.Start;
                    const bool active = focused || (state.Hovered && state.Hovered.Value == item.Start);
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
                return line.Kind == CoreKind::FenceOpen || line.Kind == CoreKind::FenceClose || line.Kind == CoreKind::SetextUnderline
                    || line.Kind == CoreKind::Definition || line.Kind == CoreKind::Rule || line.Kind == CoreKind::TableDelimiter;
            }

            void AddMarkers(u32 start, u32 textStart, u32 textEnd, u32 end, SArray<TextSpan>* out)
            {
                const Color muted = Theme::GetColor(Theme::ColorToken::TextMuted);
                SArray_Push(out, { .Start = start, .Length = textStart - start, .TextColor = muted });
                SArray_Push(out, { .Start = textEnd, .Length = end - textEnd, .TextColor = muted });
            }

            void AddSpans(State& state, const SChar* text, LineRange lines, SArray<TextSpan>* out)
            {
                const bool source = state.IsSource();
                for (u32 i = lines.First; i < lines.End; ++i)
                {
                    const Line& line = state.Doc.Lines.Data[i];
                    u16 fontSize = state.Font.Size;
                    TextSpan span = { .Start = line.Start + line.TextStart, .Length = line.TextEnd - line.TextStart };
                    if (source) span = { .Start = line.Start, .Length = line.Length };
                    for (u32 j = 0; j < line.Depth; ++j)
                        if (line.Containers[j].Kind == ContainerKind::Quote) span.TextColor = Theme::GetColor(Theme::ColorToken::TextSecondary);
                    if (!source && line.Task && line.Checked)
                    {
                        span.TextColor = Theme::GetColor(Theme::ColorToken::TextSecondary);
                        span.Decorations = (u8)Renderer::TextDecoration_Strikethrough;
                    }
                    if (line.Kind == CoreKind::Heading)
                    {
                        fontSize = state.Em(c_headingSizes[line.Level - 1]);
                        span.FontSize = fontSize;
                        span.FontWeight = Renderer::FontWeight::SemiBold;
                    }
                    const bool tableSource = IsTable(line) && !DrawnAt(state, i);
                    if (line.Kind == CoreKind::TableHeader && !tableSource) span.FontWeight = Renderer::FontWeight::SemiBold;
                    if (IsCode(line) || tableSource)
                    {
                        span.FontFamily = state.CodeFont;
                        span.FontSize = CodeSize(state, state.Font.Size);
                    }
                    if (source && IsMarkup(line)) span.TextColor = Theme::GetColor(Theme::ColorToken::TextMuted);
                    SArray_Push(out, span);
                    if (line.Kind == CoreKind::Heading && source) AddMarkers(line.Start, line.Start + line.TextStart, line.Start + line.TextEnd, line.End(), out);
                    if (tableSource) continue;

                    const InlineBlock& inlines = InlinesOf(&state.Doc, text, i);
                    if (i != max(lines.First, inlines.Lines.First)) continue;
                    for (u32 j = 0; j < inlines.Count; ++j)
                    {
                        const Inline& item = inlines.Items[j];
                        SArray_Push(out, SpanOf(state, item, fontSize));
                        if (source && item.Kind != InlineKind::Entity) AddMarkers(item.Start, item.TextStart, item.TextEnd, item.End, out);
                    }
                }
            }

            void AddHighlights(const State& state, const TextCore::Layout& layout, LineRange lines, u32 start, u32 end,
                TextCore::HighlightCollector* highlights)
            {
                if (!state.Highlights || lines.First >= lines.End) return;
                const u32 rangeStart = min(start, layout.TextLength);
                const u32 rangeEnd = clamp(end, rangeStart, layout.TextLength);
                highlights->Range = {
                    .Text = layout.Text,
                    .TextLength = layout.TextLength,
                    .Start = rangeStart,
                    .Length = rangeEnd - rangeStart,
                    .FirstLine = lines.First,
                    .LastLine = lines.End,
                    .Revision = state.TextRevision,
                };
                TextHighlightSink sink = highlights->Sink();
                state.Highlights(state.HighlightsUserData, highlights->Range, &sink);
            }

            LineRange LinesIn(const Document& document, u32 start, u32 end) { return { LineAt(document, start), LineAt(document, end) + 1 }; }

            TextCore::ParagraphStyle StyleOf(State& state, const SChar* text, LineRange lines, u32 start, u32 end, SArena* arena)
            {
                const SArray<TextCore::TextReplacement> replacements = ReplacementsIn(state, text, lines, start, end, arena).Items;
                const SArenaTemp scratch = SArena_BeginScratch(arena);
                SArray<TextSpan> spans = SArray_Make<TextSpan>(scratch.Arena);
                AddSpans(state, text, lines, &spans);
                TextCore::FlattenedSpans flat = {};
                TextCore::FlattenSpans(arena, start, end, state.Font, {}, spans.Data, spans.Count, true, &flat);
                SArena_EndScratch(scratch);
                for (u32 i = 0; i < flat.StyleCount; ++i) flat.Styles[i].Start -= start;
                return { flat.Styles, flat.StyleCount, replacements.Data, replacements.Count };
            }
        }

        namespace Embeds
        {
            constexpr u32 c_measuredRows = 64;

            u16 ColumnGap(const State& state) { return state.Em(1.5f); }
            u16 RowPadding(const State& state) { return state.Em(0.4f); }
            u16 ImageGap(const State& state) { return state.Em(0.5f); }
            u16 Clamp(f32 pixels) { return (u16)min(pixels, (f32)UINT16_MAX); }

            u32 WidthOf(const State& state, const Embed& embed, const u16* widths)
            {
                u32 width = (embed.Columns - 1) * ColumnGap(state);
                for (u32 i = 0; i < embed.Columns; ++i) width += widths[i];
                return width;
            }

            u16 ImageHeight(const Embed& image)
            {
                return Clamp(max(1.0f, roundf((f32)image.Widths[0] * (f32)image.Image.Height / (f32)image.Image.Width)));
            }

            const TextCore::Layout* LayoutCell(State& state, const SChar* text, u32 line, TextRange cell, f32 width)
            {
                const SArenaTemp scratch = SArena_BeginScratch();
                const u32 length = cell.End - cell.Start;
                const TextCore::ParagraphStyle style = Look::StyleOf(state, text, { line, line + 1 }, cell.Start, cell.End, scratch.Arena);
                SChar* shown = SArena_PushCopy(scratch.Arena, text + cell.Start, length);
                TextCore::ApplyReplacements(shown, length, style.Replacements, style.ReplacementCount);
                const TextCore::Layout* layout = TextCore::LayoutOf(TextCore::AcquireLayout(
                    { shown, length, state.Font, width, style.Spans, style.SpanCount }, scratch.Arena));
                SArena_EndScratch(scratch);
                return layout;
            }

            u32 CellsOf(const State& state, const SChar* text, const Embed& table, u32 line, TextRange (&cells)[MaxColumns])
            {
                return min(SplitCells(text, state.Doc.Lines.Data[line], cells), (u32)table.Columns);
            }

            void MeasureColumns(State& state, Embed* table)
            {
                const SChar* text = state.Text();
                TextRange cells[MaxColumns];
                CellsOf(state, text, *table, table->Lines.First + 1, cells);
                for (u32 i = 0; i < table->Columns; ++i)
                {
                    const bool left = text[cells[i].Start] == u':';
                    const bool right = text[cells[i].End - 1] == u':';
                    table->Aligns[i] = !right ? Renderer::TextAlign::TopLeft : left ? Renderer::TextAlign::TopCenter : Renderer::TextAlign::TopRight;
                    table->Natural[i] = state.Em(1.0f);
                }
                const u32 end = min(table->Lines.End, table->Lines.First + 2 + c_measuredRows);
                for (u32 line = table->Lines.First; line < end; ++line)
                {
                    if (state.Doc.Lines.Data[line].Kind == CoreKind::TableDelimiter) continue;
                    const u32 columns = CellsOf(state, text, *table, line, cells);
                    for (u32 i = 0; i < columns; ++i)
                    {
                        if (cells[i].Start == cells[i].End) continue;
                        const f32 width = TextCore::UnwrappedContentWidth(LayoutCell(state, text, line, cells[i], 0.0f));
                        table->Natural[i] = max(table->Natural[i], Clamp(ceilf(width)));
                    }
                }
                table->Measured = true;
            }

            bool Fit(const State& state, Embed* embed, f32 available)
            {
                u16 widths[MaxColumns];
                memcpy(widths, embed->Natural, sizeof(widths));
                if (available > 0.0f && (f32)WidthOf(state, *embed, widths) > available)
                {
                    u32 left = (u32)max(available - (f32)((embed->Columns - 1) * ColumnGap(state)), 0.0f);
                    u32 sharing = embed->Columns;
                    bool given[MaxColumns] = {};
                    for (bool again = true; again && sharing;)
                    {
                        again = false;
                        const u32 share = left / sharing;
                        for (u32 i = 0; i < embed->Columns; ++i)
                        {
                            if (given[i] || widths[i] > share) continue;
                            given[i] = again = true;
                            left -= widths[i];
                            --sharing;
                        }
                    }
                    for (u32 i = 0; i < embed->Columns; ++i)
                        if (!given[i]) widths[i] = (u16)max(left / sharing, (u32)state.Em(2.0f));
                }
                if (memcmp(widths, embed->Widths, sizeof(widths)) == 0) return false;
                memcpy(embed->Widths, widths, sizeof(widths));
                return true;
            }

            u16 RowHeight(State& state, const SChar* text, const Embed& table, u32 line, f32 lineHeight)
            {
                if (state.Doc.Lines.Data[line].Kind == CoreKind::TableDelimiter) return 0;
                TextRange cells[MaxColumns];
                const u32 columns = CellsOf(state, text, table, line, cells);
                u32 rows = 1;
                for (u32 i = 0; i < columns; ++i)
                    if (cells[i].Start < cells[i].End) rows = max(rows, LayoutCell(state, text, line, cells[i], table.Widths[i])->LineCount);
                return Clamp((f32)rows * lineHeight + (f32)RowPadding(state) * 2.0f);
            }

            struct PlacedCell
            {
                TextRange Source = {};
                TextCore::Block Block = {};
            };

            PlacedCell PlaceCell(State& state, const TextCore::Block& block, const Embed& table, u32 line, TextRange cell, u32 column, const Rect32& row, i32 left)
            {
                const Rect32 rect = { left, row.Top + RowPadding(state), left + table.Widths[column], row.Bottom - RowPadding(state) };
                const TextCore::Layout* layout = cell.Start < cell.End ? LayoutCell(state, block.Layout->Text, line, cell, table.Widths[column]) : nullptr;
                return { cell, TextCore::PlaceBlock(layout, rect, block.LineHeight, table.Aligns[column]) };
            }

            Opt<PlacedCell> CellAt(State& state, const TextCore::Block& block, const Embed& table, u32 line, u32 row, Point32 point)
            {
                TextRange cells[MaxColumns];
                const u32 columns = CellsOf(state, block.Layout->Text, table, line, cells);
                const Rect32 rect = TextCore::LineRect(block, row);
                i32 left = rect.Left;
                for (u32 i = 0; i < columns; ++i)
                {
                    const i32 next = left + table.Widths[i] + ColumnGap(state);
                    if (point.X < next - ColumnGap(state) / 2) return PlaceCell(state, block, table, line, cells[i], i, rect, left);
                    left = next;
                }
                return {};
            }

            struct Picture
            {
                const Inline* Image = nullptr;
                const Inline* Link = nullptr;
            };

            Picture PictureOn(State& state, const SChar* text, u32 index)
            {
                const Line& line = state.Doc.Lines.Data[index];
                u32 start = line.Start + line.TextStart;
                u32 end = line.Start + line.TextEnd;
                if (end - start < 4) return {};
                const SChar* at = text + start;
                if (!(at[0] == u'!' && at[1] == u'[') && !(at[0] == u'[' && at[1] == u'!' && at[2] == u'[')) return {};
                const InlineBlock& inlines = InlinesOf(&state.Doc, text, index);
                Picture found = {};
                for (u32 i = 0; i < inlines.Count; ++i)
                {
                    const Inline& item = inlines.Items[i];
                    if (item.Start != start || item.End != end) return {};
                    if (item.Kind == InlineKind::Image)
                    {
                        found.Image = &item;
                        return found;
                    }
                    if (item.Kind != InlineKind::Link) return {};
                    found.Link = &item;
                    start = item.TextStart;
                    end = item.TextEnd;
                }
                return {};
            }

            TextCore::Selection ShownSelection(const State& state)
            {
                if (!state.IsSource()) return state.Selection;
                if (!TextEditor::IsFocused(state.Editor)) return {};
                return { .Cursor = TextCore::GetCursor(state.Shown()), .Mark = TextCore::GetMark(state.Shown()) };
            }

            void DrawCell(State& state, const SChar* text, u32 line, const PlacedCell& cell, const TextSpan* rowHighlights, u32 rowHighlightCount)
            {
                const u32 start = cell.Source.Start;
                const u32 end = cell.Source.End;
                const SArenaTemp scratch = SArena_BeginScratch();
                SArray<TextSpan> spans = SArray_Make<TextSpan>(scratch.Arena, 16 + rowHighlightCount);
                Look::AddSpans(state, text, { line, line + 1 }, &spans);
                for (u32 i = 0; i < rowHighlightCount; ++i) SArray_Push(&spans, rowHighlights[i]);
                TextCore::FlattenedSpans flat = {};
                TextCore::FlattenSpans(scratch.Arena, start, end, state.Font, {}, spans.Data, spans.Count, false, &flat);
                for (u32 i = 0; i < flat.PaintCount; ++i) flat.Paints[i].Start -= start;
                for (u32 i = 0; i < flat.BackgroundCount; ++i) flat.Backgrounds[i].Start -= start;

                const TextCore::Selection selection = ShownSelection(state);
                TextCore::PaintLayers layers = {
                    .SelectionStart = max(selection.Low(), start) - start,
                    .SelectionEnd = max(min(selection.High(), end), start) - start,
                    .SelectionColor = Theme::GetColor(Theme::ColorToken::Selection),
                };
                flat.PaintInto(&layers);

                TextCore::PreparedLines prepared = {};
                TextCore::PrepareLines(cell.Block.Layout, 0, cell.Block.LineCount, &prepared, scratch.Arena);
                TextCore::DrawLines(cell.Block, prepared, state.TextColor, Renderer::TextOverflow::Visible, layers);
                TextCore::ReleasePreparedLines(&prepared);
                SArena_EndScratch(scratch);
            }

            void DrawRow(State& state, const TextCore::Block& block, const Embed& table, u32 line, u32 row)
            {
                const Line& docLine = state.Doc.Lines.Data[line];
                if (docLine.Kind == CoreKind::TableDelimiter) return;
                const SChar* text = block.Layout->Text;
                TextRange cells[MaxColumns];
                const u32 columns = CellsOf(state, text, table, line, cells);
                const Rect32 rect = TextCore::LineRect(block, row);
                const i32 width = (i32)WidthOf(state, table, table.Widths);
                SArenaTemp scratch = {};
                const TextSpan* rowHighlights = nullptr;
                u32 rowHighlightCount = 0;
                if (state.Highlights)
                {
                    scratch = SArena_BeginScratch();
                    TextCore::HighlightCollector highlights = {
                        .Spans = SArray_Make<TextSpan>(scratch.Arena),
                        .Lines = SArray_Make<TextCore::LineBand>(scratch.Arena),
                    };
                    Look::AddHighlights(state, *block.Layout, { line, line + 1 }, docLine.Start, docLine.End(), &highlights);
                    for (u32 i = 0; i < highlights.Lines.Count; ++i)
                        if (highlights.Lines.Data[i].LineIndex == line)
                            Renderer::FillRect({ rect.Left, rect.Top, rect.Left + width, rect.Bottom }, highlights.Lines.Data[i].Fill);
                    rowHighlights = highlights.Spans.Data;
                    rowHighlightCount = highlights.Spans.Count;
                }
                i32 left = rect.Left;
                for (u32 i = 0; i < columns; ++i)
                {
                    const PlacedCell cell = PlaceCell(state, block, table, line, cells[i], i, rect, left);
                    if (cell.Block.Layout) DrawCell(state, text, line, cell, rowHighlights, rowHighlightCount);
                    left += table.Widths[i] + ColumnGap(state);
                }
                if (scratch.Arena) SArena_EndScratch(scratch);
                const bool header = docLine.Kind == CoreKind::TableHeader;
                if (!header && line + 1 == table.Lines.End) return;
                Renderer::FillRect({ rect.Left, rect.Bottom - 1, rect.Left + width, rect.Bottom },
                    Theme::GetColor(header ? Theme::ColorToken::BorderStrong : Theme::ColorToken::Border));
            }

            void DrawImage(State& state, const SChar* text, const Embed& embed, i32 left, i32 top)
            {
                const Picture picture = PictureOn(state, text, embed.Lines.First);
                if (!picture.Image) return;
                const Rect32 rect = { left, top, left + embed.Widths[0], top + ImageHeight(embed) };
                const u16 radius = ControlCornerRadius();
                if (::Image::GetInfo(embed.Image.Handle).Status == ::Image::Status::Ready)
                {
                    Renderer::PushClipRect(rect, radius, radius, radius, radius);
                    Renderer::DrawImage(embed.Image.Handle, { (f32)rect.Left, (f32)rect.Top, (f32)rect.Right, (f32)rect.Bottom });
                    Renderer::PopClipRect();
                }
                else
                {
                    const u32 length = picture.Image->TextEnd - picture.Image->TextStart;
                    Renderer::FillRect(rect, Theme::GetColor(Theme::ColorToken::SurfaceSunken), radius, radius, radius, radius);
                    Renderer::DrawString(SString_Make(GetArena(), length + 1, text + picture.Image->TextStart, length), rect,
                        Theme::GetColor(Theme::ColorToken::TextSecondary), state.Font, Renderer::TextAlign::Center, Renderer::TextOverflow::Ellipsis);
                }
                const TextCore::Selection selection = ShownSelection(state);
                if (selection.Low() < picture.Image->End && selection.High() > picture.Image->Start)
                    Renderer::FillRect(rect, Theme::GetColor(Theme::ColorToken::Selection), radius, radius, radius, radius);
                if (picture.Link && state.FocusedLink && state.FocusedLink.Value == picture.Link->Start) DrawFocusRing(rect, { radius, radius, radius, radius }, 1.0f);
            }

            u32 OffsetInRow(void* context, const TextCore::Block& block, u32 row, Point32 point)
            {
                State& state = *(State*)context;
                const TextCore::Line source = block.Layout->LineAt(row);
                const u32 line = LineAt(state.Doc, source.Start);
                const Embed* embed = Look::DrawnAt(state, line);
                if (!embed) return source.Start;
                if (!embed->IsTable) return point.X < TextCore::LineRect(block, row).Left + embed->Widths[0] / 2 ? source.Start : source.VisibleEnd();
                const Opt<PlacedCell> cell = CellAt(state, block, *embed, line, row, point);
                return cell ? cell->Source.Start + TextCore::IndexAt(cell->Block, point) : source.VisibleEnd();
            }
        }

        namespace Flow
        {
            TextCore::ParagraphBox BoxOf(State& state, const TextCore::ParagraphText& paragraph, u32 index)
            {
                const Line& line = state.Doc.Lines.Data[index];
                if (Look::IsCollapsed(state, line)) return { .FixedHeight = (u16)0 };

                TextCore::ParagraphBox box = { .InsetLeft = Look::Inset(state, line, line.Depth), .SpaceBefore = state.Em(Look::SpaceBefore(state, index)) };
                if (const Embed* embed = Look::DrawnAt(state, index))
                {
                    box.FixedWidth = Embeds::Clamp((f32)Embeds::WidthOf(state, *embed, embed->Natural));
                    box.FixedHeight = embed->IsTable ? Embeds::RowHeight(state, paragraph.Text - paragraph.Start, *embed, index, paragraph.LineHeight)
                                                     : Embeds::ImageHeight(*embed);
                    return box;
                }
                if (const Embed* embed = Look::EmbedAt(state, index); embed && embed->Image.Width)
                    box.SpaceAfter = Embeds::Clamp((f32)(Embeds::ImageGap(state) + Embeds::ImageHeight(*embed)));

                const u16 padding = state.Em(Look::c_codePadding);
                const bool last = Look::EndsBlock(state.Doc, index);
                if (line.Kind == CoreKind::Heading) box.LineHeight = state.Em(Look::c_headingSizes[line.Level - 1] * Look::c_headingLineHeight);
                if (IsCode(line))
                {
                    box.InsetLeft += padding;
                    box.InsetRight = padding;
                    if (line.Kind == CoreKind::Code && !line.Continues) box.SpaceBefore += padding;
                    if (line.Kind == CoreKind::Code && last) box.SpaceAfter = padding;
                }
                if (state.IsSource()) return box;
                if (line.Kind == CoreKind::Rule) box.FixedHeight = state.Em(1.0f);
                if (line.Kind == CoreKind::FenceOpen) box.FixedHeight = (u16)((state.CodeHeader ? state.CodeHeader : padding) + (last ? padding : 0));
                if (line.Kind == CoreKind::FenceClose) box.FixedHeight = padding;
                return box;
            }

            void ResolveParagraph(void* context, const TextCore::ParagraphText& paragraph, SArena* arena, TextCore::ParagraphStyle* style)
            {
                State& state = *(State*)context;
                const u32 end = paragraph.Start + paragraph.Length;
                const LineRange lines = Look::LinesIn(state.Doc, paragraph.Start, end);
                const TextCore::ParagraphBox box = BoxOf(state, paragraph, lines.First);
                if (!box.FixedHeight && paragraph.Length)
                    *style = Look::StyleOf(state, paragraph.Text - paragraph.Start, lines, paragraph.Start, end, arena);
                style->Box = box;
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
                ++state->TextRevision;
                ++state->ContentVersion;
                if (state->IsSource())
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
                Opt<u32>* offsets[] = { &state->Hovered, &state->FocusedLink, &state->Press.Link, &state->CopiedCode };
                for (Opt<u32>* offset : offsets)
                    if (*offset && offset->Value >= edit.Start) *offset = {};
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

            void RestyleAll(State* state) { TextCore::MarkStylesDirty(state->Shown(), 0, UINT32_MAX); }

            void FindEmbeds(State* state, LineRange changed, u32 oldCount)
            {
                const Document& document = state->Doc;
                const Line* lines = document.Lines.Data;
                const u32 count = document.Lines.Count;
                const i64 shift = (i64)count - oldCount;
                const u32 firstChange = changed.First;
                SArray<Embed>& embeds = state->Embeds;

                if (changed.First) --changed.First;
                while (changed.First && lines[changed.First].Continues) --changed.First;
                u32 first = 0;
                while (first < embeds.Count && embeds.Data[first].Lines.End <= changed.First) ++first;
                if (first < embeds.Count) changed.First = min(changed.First, embeds.Data[first].Lines.First);
                while (changed.End < count && lines[changed.End].Continues) ++changed.End;
                u32 end = first;
                while (end < embeds.Count && embeds.Data[end].Lines.First + shift < changed.End) ++end;

                const SArenaTemp scratch = SArena_BeginScratch();
                SArray<Embed> found = SArray_Make<Embed>(scratch.Arena);
                u32 old = first;
                const auto oldLine = [&] { return embeds.Data[old].Lines.First + (embeds.Data[old].Lines.First < firstChange ? 0 : shift); };
                for (u32 i = changed.First, next = i; i < changed.End; i = next)
                {
                    ++next;
                    while (next < changed.End && lines[next].Continues) ++next;
                    Embed embed = { .Lines = { i, next }, .IsTable = lines[i].Kind == CoreKind::TableHeader };
                    if (embed.IsTable) embed.Columns = lines[i].Level;
                    else
                    {
                        const bool open = document.Streaming && (next == count || (next + 1 == count && !lines[next].Length));
                        if (open || next - i > 1 || lines[i].Kind != CoreKind::Paragraph || !Embeds::PictureOn(*state, state->Text(), i).Image) continue;
                    }

                    while (old < end && oldLine() < i) ++old;
                    if (old < end && oldLine() == i && embeds.Data[old].IsTable == embed.IsTable && embeds.Data[old].Columns == embed.Columns)
                    {
                        const bool same = firstChange >= i + (embed.IsTable ? 2 + Embeds::c_measuredRows : 1);
                        if (same || embed.IsTable)
                        {
                            embed = embeds.Data[old];
                            embed.Lines = { i, next };
                            embed.Measured &= same;
                        }
                    }
                    SArray_Push(&found, embed);
                }

                const u32 tail = embeds.Count - end;
                SArray_Reserve(&embeds, first + found.Count + tail);
                memmove(embeds.Data + first + found.Count, embeds.Data + end, tail * sizeof(Embed));
                memcpy(embeds.Data + first, found.Data, found.Count * sizeof(Embed));
                embeds.Count = first + found.Count + tail;
                for (u32 i = first + found.Count; i < embeds.Count; ++i)
                {
                    embeds.Data[i].Lines.First += (u32)shift;
                    embeds.Data[i].Lines.End += (u32)shift;
                }
                state->EmbedsChanged = true;
                SArena_EndScratch(scratch);
            }

            void FindImages(State* state)
            {
                if (!state->Images) return;
                for (u32 i = 0; i < state->Embeds.Count; ++i)
                {
                    Embed& embed = state->Embeds.Data[i];
                    if (embed.IsTable || ::Image::GetInfo(embed.Image.Handle).Status == ::Image::Status::Ready) continue;
                    const Embeds::Picture picture = Embeds::PictureOn(*state, state->Text(), embed.Lines.First);
                    if (!picture.Image) continue;
                    const SArenaTemp scratch = SArena_BeginScratch();
                    ImageSource source = state->Images(state->ImagesUserData, MarkdownCore::UrlOf(state->Text(), *picture.Image, scratch.Arena));
                    SArena_EndScratch(scratch);
                    if (!source.Width || !source.Height)
                    {
                        const ::Image::Info info = ::Image::GetInfo(source.Handle);
                        source.Width = info.Width;
                        source.Height = info.Height;
                    }
                    const bool resized = source.Width != embed.Image.Width || source.Height != embed.Image.Height;
                    embed.Image = source;
                    if (!resized) continue;
                    embed.Natural[0] = Embeds::Clamp((f32)source.Width);
                    state->EmbedsChanged = true;
                    ++state->ContentVersion;
                    Restyle(state, embed.Lines);
                }
            }

            void SetImages(State* state, ImageLoader loader, void* userData)
            {
                state->ImagesUserData = userData;
                if (state->Images == loader) return;
                state->Images = loader;
                ++state->ContentVersion;
                for (u32 i = 0; i < state->Embeds.Count; ++i) state->Embeds.Data[i].Image = {};
                RestyleAll(state);
            }

            void FitEmbeds(State* state, f32 wrapWidth)
            {
                if (!state->EmbedsChanged && state->EmbedWidth == wrapWidth) return;
                state->EmbedsChanged = false;
                state->EmbedWidth = wrapWidth;
                for (u32 i = 0; i < state->Embeds.Count; ++i)
                {
                    Embed& embed = state->Embeds.Data[i];
                    if (embed.IsTable ? !Look::DrawnAt(*state, embed.Lines.First) : !embed.Image.Width) continue;
                    if (embed.IsTable && !embed.Measured) Embeds::MeasureColumns(*state, &embed);
                    const Line& line = state->Doc.Lines.Data[embed.Lines.First];
                    const f32 available = wrapWidth > 0.0f ? max(wrapWidth - (f32)Look::Inset(*state, line, line.Depth), 1.0f) : 0.0f;
                    if (Embeds::Fit(*state, &embed, available)) Restyle(state, embed.Lines);
                }
            }

            void TakeEdits(State* state)
            {
                const u64 revision = TextEditor::Revision(state->Editor);
                if (revision == state->EditorRevision) return;
                TextEditDelta deltas[64];
                const Opt<u32> count = TextEditor::EditsSince(state->Editor, state->EditorRevision, deltas, LoopUI::ArrayCount(deltas));
                state->EditorRevision = revision;
                ++state->TextRevision;
                ++state->ContentVersion;
                if (!count) return MarkdownCore::Release(&state->Doc);
                for (u32 i = 0; i < count.Value; ++i)
                    Extend(&state->Pending, { deltas[i].StartOffset, deltas[i].OldLength, deltas[i].NewLength });
            }

            constexpr u32 c_maxAwake = 32;
            State* g_newest = nullptr;
            State* g_oldest = nullptr;
            u32 g_awake = 0;

            void Unlink(State* state)
            {
                (state->Older ? state->Older->Newer : g_oldest) = state->Newer;
                (state->Newer ? state->Newer->Older : g_newest) = state->Older;
                state->Newer = state->Older = nullptr;
                --g_awake;
            }

            void Rest(State* state)
            {
                if (state->Display) Unlink(state);
                TextCore::ReleaseState(state->Display);
                state->Display = nullptr;
                MarkdownCore::Release(&state->Doc);
                SArray_ReleaseOwned(&state->Embeds);
            }

            void Wake(State* state)
            {
                const bool rested = !state->Display;
                if (!rested) Unlink(state);
                state->Older = g_newest;
                (g_newest ? g_newest->Newer : g_oldest) = state;
                g_newest = state;
                ++g_awake;
                state->BuiltFrame = GetCurrentFrame();
                if (!rested) return;

                state->Display = TextCore::MakeState({
                    .Editable = true,
                    .Multiline = true,
                    .DocumentEditor = true,
                    .BufferReserve = SString_DefaultGrowableReserve,
                    .UndoBudgetBytes = 1,
                });
                TextCore::SetStyleProvider(state->Display, {
                    .Context = state,
                    .Update = [](void* context, f32 wrapWidth) { FitEmbeds((State*)context, wrapWidth); },
                    .Resolve = Flow::ResolveParagraph,
                    .OffsetInRow = Embeds::OffsetInRow,
                });
                state->Pending = { .NewLength = SString_Length(state->Source) };
                ++state->ContentVersion;

                for (State* other = g_oldest; other != state && g_awake > c_maxAwake;)
                {
                    State* next = other->Newer;
                    if (other->BuiltFrame + 1 < GetCurrentFrame()) Rest(other);
                    other = next;
                }
            }

            void Parse(State* state)
            {
                if (state->IsSource()) TakeEdits(state);
                const bool streaming = state->Streaming && !state->IsSource();
                const bool finished = state->Doc.Streaming && !streaming;
                Edit edit = state->Pending;
                if (state->Doc.Lines.Count && !edit.OldLength && !edit.NewLength && !finished) return;
                state->Pending = {};
                const TextEditor::TextView source = Markdown::Text(state);
                if (finished) Extend(&edit, { .Start = source.Length });
                const u32 oldCount = state->Doc.Lines.Count;
                if (!state->Embeds.Data) state->Embeds = SArray_MakeOwned<Embed>(16, "markdown embeds");
                if (!oldCount) SArray_Clear(&state->Embeds);
                const LineRange changed = MarkdownCore::Update(&state->Doc, source.Data, source.Length, edit, streaming);
                state->LinesWithoutLinks = min(state->LinesWithoutLinks, changed.First);
                if (!state->IsSource()) UpdateDisplay(state, edit, changed);
                FindEmbeds(state, changed, oldCount);

                const u32 count = state->Doc.Lines.Count;
                u32 last = changed.End;
                while (last < count && Look::IsCollapsed(*state, state->Doc.Lines.Data[last])) ++last;
                Restyle(state, { changed.First ? changed.First - 1 : 0, min(last + 1, count) });
            }

            void SetCodeHeader(State* state, u16 height)
            {
                if (state->CodeHeader == height) return;
                state->CodeHeader = height;
                ++state->ContentVersion;
                if (state->Shown()) RestyleAll(state);
            }

            void Update(State* state)
            {
                Parse(state);
                FindImages(state);
            }

            void SetFonts(State* state, const Renderer::FontSpec& font, u16 codeFontSize)
            {
                const Font::Family codeFont = Theme::MonoFontFamily();
                const u64 generation = (u64)Renderer::GetFontMetricsGeneration() << 32 | Renderer::GetDefaultFontGeneration();
                const bool newCodeFont = state->CodeFont != codeFont || state->CodeFontSize != codeFontSize;
                if (state->Font == font && !newCodeFont && state->FontGeneration == generation) return;
                state->Font = font;
                state->CodeFont = codeFont;
                state->CodeFontSize = codeFontSize;
                state->FontGeneration = generation;
                ++state->ContentVersion;
                for (u32 i = 0; i < state->Embeds.Count; ++i) state->Embeds.Data[i].Measured = false;
                state->EmbedsChanged = true;
                if (!newCodeFont || !state->Shown()) return;
                RestyleAll(state);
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
                SString Language = {};
                Rect32 LanguageRect = {};
                Renderer::FontSpec Font = {};

                void Add(const Rect32& row, bool starts, bool ends)
                {
                    const i32 radius = ControlCornerRadius();
                    if (!Open) Rect = { row.Left, starts ? row.Top : row.Top - radius, row.Right, row.Bottom };
                    Open = !ends;
                    Rect.Bottom = ends ? row.Bottom : row.Bottom + radius;
                    if (ends) Draw();
                }

                void Draw()
                {
                    const u16 radius = ControlCornerRadius();
                    Renderer::FillRect(Rect, Theme::GetColor(Theme::ColorToken::SurfaceSunken), radius, radius, radius, radius);
                    Renderer::DrawRect(Rect, Theme::GetColor(Theme::ColorToken::Border), 1, radius, radius, radius, radius);
                    if (!SString_IsEmpty(Language))
                        Renderer::DrawString(Language, LanguageRect, Theme::GetColor(Theme::ColorToken::TextSecondary), Font,
                            Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
                    Language = {};
                }
            };

            void DrawBlocks(State& state, const TextCore::Block& block, u32 firstRow, u32 endRow)
            {
                const TextCore::Layout& layout = *block.Layout;
                const i32 left = block.Content.Left;
                const i32 right = block.Content.Right;
                CodePanel panel = { .Font = layout.Font };
                panel.Font.Size = Em(Theme::Type::Caption);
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

                    if (line.Kind == CoreKind::FenceOpen && state.CodeHeader)
                    {
                        const TextEditor::TextView language = Look::LanguageOf(layout.Text, line);
                        panel.Language = SString_Make(GetArena(), language.Length + 1, language.Data, language.Length);
                        panel.LanguageRect = { text.Left, top, text.Right - state.CodeHeader, top + state.CodeHeader };
                    }
                    if (IsCode(line))
                        panel.Add({ inset, top, right, bottom }, firstOfLine && !line.Continues, lastOfLine && Look::EndsBlock(state.Doc, index));
                    if (line.Kind == CoreKind::Rule && !state.IsSource())
                    {
                        const i32 middle = (text.Top + text.Bottom) / 2;
                        Renderer::FillRect({ inset, middle, right, middle + 1 }, Theme::GetColor(Theme::ColorToken::BorderStrong));
                    }
                    if (const Embed* embed = Look::EmbedAt(state, index))
                    {
                        const bool drawn = Look::DrawnAt(state, index) != nullptr;
                        if (embed->IsTable && drawn) Embeds::DrawRow(state, block, *embed, index, i);
                        if (embed->Image.Width && lastOfLine)
                            Embeds::DrawImage(state, layout.Text, *embed, text.Left, drawn ? text.Top : text.Bottom + Embeds::ImageGap(state));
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
                u32 first = visible.First;
                while (lines[first].Continues) --first;
                u32 end = visible.End;
                while (end < state.Doc.Lines.Count && lines[end].Continues) ++end;

                const Line& open = lines[first];
                CodeBlock code = { .Visible = { .Text = layout.Text, .TextLength = layout.TextLength }, .Indent = open.PrefixEnd };
                if (open.Kind == CoreKind::FenceOpen)
                {
                    code.Language = Look::LanguageOf(layout.Text, open);
                    ++first;
                }
                if (lines[end - 1].Kind == CoreKind::FenceClose) --end;
                visible = { max(visible.First, first), min(visible.End, end) };
                if (visible.First >= visible.End) return {};

                code.Start = lines[first].Start;
                code.End = lines[end - 1].End();
                code.Visible.Start = lines[visible.First].Start;
                code.Visible.Length = lines[visible.End - 1].End() - code.Visible.Start;
                code.Visible.FirstLine = visible.First;
                code.Visible.LastLine = visible.End;
                code.Visible.Revision = TextCore::GetRevision(state.Shown());
                return code;
            }

            void AddCodeHighlights(const State& state, const TextCore::Layout& layout, LineRange visible, TextCore::HighlightCollector* highlights)
            {
                if (!state.CodeHighlights) return;
                TextHighlightSink sink = highlights->Sink();
                const Line* lines = state.Doc.Lines.Data;
                for (u32 i = visible.First; i < visible.End;)
                {
                    const u32 first = i++;
                    if (!IsCode(lines[first])) continue;
                    while (i < visible.End && lines[i].Continues) ++i;
                    const CodeBlock code = CodeBlockAt(state, layout, { first, i });
                    highlights->Range = code.Visible;
                    if (code.Visible.Length) state.CodeHighlights(state.CodeHighlightsUserData, code, &sink);
                }
            }

            void DrawLineBands(const State& state, const TextCore::Block& block, u32 firstRow, u32 endRow, const SArray<TextCore::LineBand>& bands)
            {
                for (u32 i = firstRow; bands.Count && i < endRow; ++i)
                {
                    const u32 index = LineAt(state.Doc, block.Layout->LineAt(i).Start);
                    if (Look::DrawnAt(state, index)) continue;
                    const Line& line = state.Doc.Lines.Data[index];
                    const Rect32 row = TextCore::LineRect(block, i);
                    const Rect32 rect = { block.Content.Left + Look::Inset(state, line, line.Depth) + 1, row.Top, block.Content.Right - 1, row.Bottom };
                    for (u32 band = 0; band < bands.Count; ++band)
                        if (bands.Data[band].LineIndex == index) Renderer::FillRect(rect, bands.Data[band].Fill);
                }
            }

            void AddText(State& state, const TextCore::Block& block, u32 firstRow, u32 endRow, TextCore::PaintLayers* layers)
            {
                const TextCore::Layout& layout = *block.Layout;
                const u32 start = layout.LineAt(firstRow).Start;
                const u32 end = layout.LineAt(endRow - 1).VisibleEnd();
                const LineRange lines = Look::LinesIn(state.Doc, start, end);
                const SArenaTemp scratch = SArena_BeginScratch(GetArena());
                TextCore::HighlightCollector highlights = {
                    .Spans = SArray_Make<TextSpan>(scratch.Arena, 64),
                    .Lines = SArray_Make<TextCore::LineBand>(scratch.Arena),
                };
                Look::AddSpans(state, layout.Text, lines, &highlights.Spans);
                AddCodeHighlights(state, layout, lines, &highlights);
                Look::AddHighlights(state, layout, lines, start, end, &highlights);
                DrawLineBands(state, block, firstRow, endRow, highlights.Lines);
                TextCore::FlattenedSpans flat = {};
                TextCore::FlattenSpans(GetArena(), start, end, layout.Font, {}, highlights.Spans.Data, highlights.Spans.Count, false, &flat);
                flat.PaintInto(layers);
                SArena_EndScratch(scratch);
            }
        }

        namespace Links
        {
            Opt<u32> Find(State* state, u32 line, Opt<u32> from, i32 direction)
            {
                const u32 count = state->Doc.Lines.Count;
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

            Opt<u32> Next(State* state, Opt<u32> from, i32 direction)
            {
                const u32 line = from ? LineAt(state->Doc, from.Value) : direction > 0 ? 0 : state->Doc.Lines.Count - 1;
                return Find(state, line, from, direction);
            }

            bool Any(State* state)
            {
                const u32 count = state->Doc.Lines.Count;
                if (state->LinesWithoutLinks >= count) return false;
                const Opt<u32> first = Find(state, state->LinesWithoutLinks, {}, 1);
                state->LinesWithoutLinks = first ? LineAt(state->Doc, first.Value) : count;
                return (bool)first;
            }

            Opt<u32> At(State* state, const TextCore::Block& block, Point32 point)
            {
                const Opt<u32> offset = TextCore::OffsetAtPoint(block, point, true);
                if (!offset) return {};
                const u32 line = LineAt(state->Doc, offset.Value);
                TextCore::Block text = block;
                u32 origin = 0;
                if (const Embed* embed = Look::DrawnAt(*state, line))
                {
                    const u32 row = TextCore::FirstLineOfParagraph(block.Layout, TextCore::ParagraphAt(state->Shown(), offset.Value));
                    point = { point.X + (i32)roundf(block.ScrollX), point.Y + (i32)roundf(block.ScrollY) };
                    if (!embed->IsTable)
                    {
                        Rect32 rect = TextCore::LineRect(block, row);
                        rect.Right = rect.Left + embed->Widths[0];
                        if (!PointInRect(point, rect)) return {};
                        const Embeds::Picture picture = Embeds::PictureOn(*state, state->Text(), line);
                        if (picture.Link) return picture.Link->Start;
                        return picture.Image ? Opt<u32>(picture.Image->Start) : Opt<u32>{};
                    }
                    const Opt<Embeds::PlacedCell> cell = Embeds::CellAt(*state, block, *embed, line, row, point);
                    if (!cell || !cell->Block.Layout) return {};
                    text = cell->Block;
                    origin = cell->Source.Start;
                }
                const InlineBlock& inlines = InlinesOf(&state->Doc, state->Text(), line);
                const u32 limit = origin + text.Layout->TextLength;
                const SArenaTemp scratch = SArena_BeginScratch();
                SArray<TextCore::LinkMark> marks = SArray_Make<TextCore::LinkMark>(scratch.Arena);
                const auto pushKind = [&](InlineKind kind)
                {
                    for (u32 i = 0; i < inlines.Count; ++i)
                    {
                        const Inline& item = inlines.Items[i];
                        if (item.Kind == kind && item.TextStart >= origin && item.TextEnd <= limit)
                            SArray_Push(&marks, { .Start = item.TextStart - origin, .Length = item.TextEnd - item.TextStart, .LinkId = item.Start });
                    }
                };
                pushKind(InlineKind::Link);
                pushKind(InlineKind::Image);
                const Opt<u32> hit = TextCore::LinkAtPoint(text, marks.Data, marks.Count, point);
                SArena_EndScratch(scratch);
                return hit;
            }

            struct HitUrl
            {
                const SChar* Link = nullptr;
                const SChar* Image = nullptr;
            };

            HitUrl UrlsOf(State* state, Opt<u32> hit, SArena* arena)
            {
                if (!hit) return {};
                const InlineBlock& inlines = InlinesOf(&state->Doc, state->Text(), LineAt(state->Doc, hit.Value));
                for (u32 i = 0; i < inlines.Count; ++i)
                {
                    const Inline& item = inlines.Items[i];
                    if (item.Start != hit.Value) continue;
                    if (item.Kind == InlineKind::Link) return { .Link = MarkdownCore::UrlOf(state->Text(), item, arena) };
                    if (item.Kind == InlineKind::Image) return { .Image = MarkdownCore::UrlOf(state->Text(), item, arena) };
                }
                return {};
            }
        }

        TextCore::Selection SelectionOf(const State* state)
        {
            if (state->IsSource()) return { TextCore::GetCursor(state->Shown()), TextCore::GetMark(state->Shown()) };
            return state->Selection;
        }

        void Select(State* state, u32 cursor, u32 mark)
        {
            if (state->IsSource()) TextCore::SetSelection(state->Shown(), cursor, mark);
            else TextCore::Select(&state->Selection, cursor, mark, state->Length());
        }

        TextEditor::TextView ShownText(State* state, u32 low, u32 high, SArena* arena)
        {
            if (low == high) return {};
            const SChar* text = state->Text();
            const LineRange lines = Look::LinesIn(state->Doc, low, high);
            SChar* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)(high - low) + 1);
            u32 length = 0;
            bool started = false;
            for (u32 i = lines.First; i < lines.End; ++i)
            {
                const Line& line = state->Doc.Lines.Data[i];
                const bool marker = line.Kind == CoreKind::FenceOpen || line.Kind == CoreKind::FenceClose || line.Kind == CoreKind::TableDelimiter;
                if (marker || (Look::IsCollapsed(*state, line) && line.Kind != CoreKind::Blank)) continue;
                if (started) copy[length++] = Look::JoinsPrevious(state->Doc, i) ? u' ' : u'\n';
                started = true;

                const u32 textStart = line.Start + line.TextStart;
                if (line.FirstOpened < line.Depth && line.Containers[line.Depth - 1].Kind != ContainerKind::Quote)
                    for (u32 at = max(low, line.Start); at < min(high, textStart); ++at) copy[length++] = text[at];

                TextRange parts[MaxColumns] = { { textStart, line.Start + line.TextEnd } };
                const u32 count = IsTable(line) ? SplitCells(text, line, parts) : 1;
                bool separate = false;
                for (u32 j = 0; j < count; ++j)
                {
                    if (parts[j].End < low || parts[j].Start > high) continue;
                    if (separate) copy[length++] = u'\t';
                    separate = true;
                    const u32 start = max(low, parts[j].Start);
                    const u32 end = min(high, parts[j].End);
                    if (start >= end) continue;
                    SChar* shown = copy + length;
                    SStr_CopyRaw(shown, text + start, end - start);
                    const SArray<TextCore::TextReplacement> hidden = Look::ReplacementsIn(*state, text, { i, i + 1 }, start, end, arena).Items;
                    TextCore::ApplyReplacements(shown, end - start, hidden.Data, hidden.Count);
                    for (u32 at = 0; at < end - start; ++at)
                        if (shown[at] != TextCore::HiddenChar) copy[length++] = shown[at];
                }
            }
            return { copy, length };
        }

        void SetClipboard(TextEditor::TextView text)
        {
            if (text.Length) Clipboard::SetText(text.Data, text.Length);
        }

        Button::Options CopyButton() { return Button::Options{}.Ghost().Small(); }

        u16 CodeHeaderHeight() { return Button::IconExtent(Icons::Id::Copy, CopyButton()) + Sp(c_codeHeaderPadding) * 2; }

        void BuildCopyButtons(const Element& element, Result::Data* data, bool disabled)
        {
            State* state = data->View;
            const Rect32 content = element.Geometry.ContentRect;
            Rect32 view = Internal::VisibleClipRect(&element);
            const i32 reach = view.Bottom - view.Top;
            view.Top -= reach;
            view.Bottom += reach;
            data->ButtonArea = { 0, view.Top - content.Top, content.Right - content.Left, view.Bottom - content.Top };
            if (content.Right <= content.Left || view.Bottom <= view.Top) return;

            const TextCore::Block block = Internal::PlaceTextBlock(&data->Text, {}, content, &view);
            u32 first = 0;
            u32 end = 0;
            if (block.Layout) TextCore::VisibleLines(block, &first, &end);
            const Rect32 padding = element.Geometry.PaddingRect;
            const u16 inset = Sp(c_codeHeaderPadding);
            i32 bottom = 0;
            u32 gaps = 0;
            BeginContainer(S("__copy_buttons"), ElementOptions{}.Column().Position(Position::Absolute)
                .Inset(Inset(0, padding.Right - content.Right + inset, InsetAuto, InsetAuto)));
            for (u32 row = first; row < end; ++row)
            {
                const u32 index = LineAt(state->Doc, block.Layout->LineAt(row).Start);
                if (state->Doc.Lines.Data[index].Kind != CoreKind::FenceOpen) continue;

                const u32 fence = state->Doc.Lines.Data[index].Start;
                const u64 now = GetFrameTimeUs();
                const bool copied = state->CopiedCode && state->CopiedCode.Value == fence && now < state->CopiedUntilUs;
                if (copied) RequestFrameAfter(state->CopiedUntilUs - now);
                const i32 top = TextCore::RowTop(block, row) + state->Em(Look::SpaceBefore(*state, index)) + inset - padding.Top;
                while (bottom < top)
                {
                    const u16 gap = (u16)min(top - bottom, INT16_MAX);
                    MakeElement(KeyedID(S("__gap"), gaps++), ElementOptions{}.Height(SizePixels(gap)).FlexShrink(0));
                    bottom += gap;
                }
                bottom += state->CodeHeader - inset * 2;
                const Button::IconResult button = Button::BuildIcon(KeyedID(S("__copy_code"), fence), copied ? Icons::Id::Checkmark : Icons::Id::Copy,
                    CopyButton().Disabled(disabled).FlexShrink(0));
                if (!button.Activated()) continue;

                u32 last = index;
                while (!Look::EndsBlock(state->Doc, last)) ++last;
                const CodeBlock code = Paint::CodeBlockAt(*state, *block.Layout, { index, last + 1 });
                SetClipboard(ShownText(state, code.Start, code.End, GetArena()));
                state->CopiedCode = fence;
                state->CopiedUntilUs = now + c_copiedUs;
                RequestNextFrame(FrameReason::Input);
            }
            EndContainer();
        }

        Size32 MeasureMarkdown(LayoutNode* node, Constraints constraints)
        {
            Result::Data& data = AsElement(node)->DataAs<Result>();
            const Size32 size = Internal::MeasureTextBlock(node, &data.Text, {}, constraints);
            data.View->ReaderLineHeight = (f32)data.Text.Metrics.LineBox.Height;
            data.View->ReaderAlign = data.Text.Align;
            data.View->LayoutVersion = data.View->ContentVersion;
            return size;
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
            const bool placed = content.Right - content.Left == data.ButtonArea.Right && clip.Top - content.Top >= data.ButtonArea.Top
                && clip.Bottom - content.Top <= data.ButtonArea.Bottom;
            if (data.View->CodeHeader && !placed) RequestNextFrame(FrameReason::Layout);
            u32 first = 0;
            u32 end = 0;
            TextCore::VisibleLines(block, &first, &end);
            if (first >= end) return;
            Paint::DrawBlocks(*data.View, block, first, end);
            TextCore::PaintLayers layers = {
                .SelectionStart = data.View->Selection.Low(),
                .SelectionEnd = data.View->Selection.High(),
                .SelectionColor = Theme::GetColor(Theme::ColorToken::Selection),
            };
            Paint::AddText(*data.View, block, first, end, &layers);
            Internal::DrawTextBlock(&data.Text, {}, content, clip, layers);
        }

        Opt<u32> ProcessPointer(Element& element, Result::Data* data, const Result& result)
        {
            State* state = data->View;
            state->Hovered = {};
            const Rect32 content = element.Geometry.ContentRect;
            const bool pointer = (result.Flags & (LeftPressed | LeftDragging | LeftClicked | LeftDoubleClicked | LeftTripleClicked)) != 0;
            if (content.Right <= content.Left || content.Bottom <= content.Top || (!element.State.IsHot && !pointer)) return {};
            const TextCore::Block block = Internal::PlaceTextBlock(&data->Text, {}, content);
            if (!block.Layout) return {};
            const Point32 mouse = GetMousePositionInScrollSpace(&element);
            state->Hovered = Links::At(state, block, mouse);
            return Internal::ApplyLinkedTextPointer(element, &state->Press, &state->Selection, result, &data->Text, block, mouse, state->Hovered);
        }

        Opt<u32> ProcessKeys(State* state, const Result& result)
        {
            Opt<u32> clicked = {};
            ConsumeKeys(result, [&](const KeyboardOp& op) {
                switch (op.Kind)
                {
                case KeyboardOpKind::Cancel:
                    if (state->Selection.IsEmpty() && !state->FocusedLink) return false;
                    state->Selection.Mark = state->Selection.Cursor;
                    state->FocusedLink = {};
                    return true;
                case KeyboardOpKind::Edit:
                    if (op.Edit.Op == Input::EditOp::SelectAll) Select(state, state->Length(), 0);
                    else if (op.Edit.Op != Input::EditOp::Copy || state->Selection.IsEmpty()) return false;
                    else SetClipboard(CopyOfSelection(state, state->CopyMarkdown, GetArena()));
                    return true;
                case KeyboardOpKind::Navigate:
                {
                    const i32 direction = Internal::LinkStep(op);
                    if (!direction || !Links::Any(state)) return false;
                    const Opt<u32> previous = state->FocusedLink;
                    const Opt<u32> next = Links::Next(state, previous, direction);
                    state->FocusedLink = next || !previous ? next : Links::Next(state, {}, direction);
                    return !previous || state->FocusedLink.Value != previous.Value;
                }
                case KeyboardOpKind::Submit:
                case KeyboardOpKind::Space:
                    if (!state->FocusedLink) return false;
                    clicked = state->FocusedLink;
                    return true;
                default: return false;
                }
            });
            return clicked;
        }

        void UseActions(State* state, const Actions& actions, bool enabled)
        {
            const Input::ActionHandle formats[] = { actions.Bold, actions.Italic, actions.Strikethrough, actions.Code, actions.Link };
            for (u32 i = 0; i < LoopUI::ArrayCount(formats); ++i)
                if (Input::Use(formats[i], enabled)) ToggleFormat(state, (Format)i);
            for (u32 i = 0; i < LoopUI::ArrayCount(actions.Headings); ++i)
                if (Input::Use(actions.Headings[i], enabled)) SetHeading(state, i);
        }

        namespace SourceMode
        {
            bool OnPointer(void* context, const ElementResult& result, const TextCore::EditView& view)
            {
                State* state = (State*)context;
                state->EditorContent = view.TextElement;
                state->Hovered = {};
                const bool pressed = result.Box->State.IsActive;
                const bool clicked = (result.Flags & LeftClicked) != 0;
                if (view.Frame.Layout && (result.Box->State.IsHot || pressed || clicked) && ::Input::HasPrimaryModifier(result.Modifiers))
                {
                    const TextCore::Block block = TextCore::FrameBlock(view.Frame, view.TextRect);
                    state->Hovered = Links::At(state, block, GetMousePositionInScrollSpace(view.TextElement));
                }
                if (state->Hovered) Internal::SetElementCursor(*view.TextElement, Cursor::Hand);
                if (result.Flags & LeftPressed) state->Press = { state->Hovered };
                const bool taken = (bool)state->Press.Link;
                if (!clicked) return taken;
                if (state->Press.Link && state->Hovered == state->Press.Link) state->Clicked = state->Hovered;
                state->Press = {};
                return taken;
            }

            void OnPaint(void* context, const TextCore::Block& block, u32 firstRow, u32 endRow, TextCore::PaintLayers* layers)
            {
                State& state = *(State*)context;
                if (firstRow >= endRow) return;
                Paint::DrawBlocks(state, block, firstRow, endRow);
                Paint::AddText(state, block, firstRow, endRow, layers);
            }

            void EnsureEditor(State* state)
            {
                if (state->Editor) return;
                state->Editor = TextEditor::MakeState();
                state->Hooks = { .Context = state, .Pointer = OnPointer, .Paint = OnPaint };
                TextEditor::SetHooks(state->Editor, &state->Hooks);
                TextCore::SetStyleProvider(TextEditor::EditState(state->Editor), {
                    .Context = state,
                    .Update = [](void* context, f32 wrapWidth)
                    {
                        Sync::Update((State*)context);
                        Sync::FitEmbeds((State*)context, wrapWidth);
                    },
                    .Resolve = Flow::ResolveParagraph,
                });
            }

            void ToggleFormat(State* state, Format format)
            {
                if (!state->Editor) return;
                TextCore::State* edit = state->Shown();
                u32 low = min(TextCore::GetCursor(edit), TextCore::GetMark(edit));
                u32 high = max(TextCore::GetCursor(edit), TextCore::GetMark(edit));
                const TextEditor::TextView text = TextEditor::Text(state->Editor);
                const auto isWord = [](SChar c) { return c >= 0x80 || SChar_IsDigitAscii(c) || SChar_IsLetterAscii(c) || c == u'_'; };
                if (low == high)
                {
                    while (low > 0 && isWord(text.Data[low - 1])) --low;
                    while (high < text.Length && isWord(text.Data[high])) ++high;
                }
                const SChar* open = S("");
                const SChar* close = S("");
                switch (format)
                {
                case Format::Bold: open = S("**"); close = S("**"); break;
                case Format::Italic: open = S("*"); close = S("*"); break;
                case Format::Strikethrough: open = S("~~"); close = S("~~"); break;
                case Format::Code: open = S("`"); close = S("`"); break;
                case Format::Link: open = S("["); close = S("](https://)"); break;
                }
                const u32 oLen = SStr_Length(open);
                const u32 cLen = SStr_Length(close);
                if (format != Format::Link && low >= oLen && high + cLen <= text.Length
                    && SStr_EqualsCounted(text.Data + low - oLen, oLen, open, oLen)
                    && SStr_EqualsCounted(text.Data + high, cLen, close, cLen))
                {
                    TextCore::ReplaceRange(edit, high, high + cLen, nullptr, 0);
                    TextCore::ReplaceRange(edit, low - oLen, low, nullptr, 0);
                    TextEditor::SelectRange(state->Editor, high - oLen, low - oLen);
                    return;
                }
                const SArenaTemp scratch = SArena_BeginScratch();
                const u32 selLen = high - low;
                SChar* buf = SArena_PushArrayRaw<SChar>(scratch.Arena, (size_t)oLen + selLen + cLen + 1);
                SStr_CopyRaw(buf, open, oLen);
                if (selLen) SStr_CopyRaw(buf + oLen, text.Data + low, selLen);
                SStr_CopyRaw(buf + oLen + selLen, close, cLen);
                TextCore::ReplaceRange(edit, low, high, buf, oLen + selLen + cLen);
                if (format == Format::Link)
                    TextEditor::SelectRange(state->Editor, low + oLen + selLen + 2 + 8, low + oLen + selLen + 2);
                else
                    TextEditor::SelectRange(state->Editor, low + oLen + selLen, low + oLen);
                SArena_EndScratch(scratch);
            }

            void SetHeading(State* state, u32 level)
            {
                if (!state->Editor) return;
                TextCore::State* edit = state->Shown();
                const TextEditor::TextView text = TextEditor::Text(state->Editor);
                const u32 caret = TextCore::GetCursor(edit);
                u32 lineStart = caret;
                while (lineStart > 0 && text.Data[lineStart - 1] != u'\n') --lineStart;
                u32 existing = 0;
                while (lineStart + existing < text.Length && text.Data[lineStart + existing] == u'#') ++existing;
                if (existing > 0 && lineStart + existing < text.Length && text.Data[lineStart + existing] == u' ') ++existing;
                else existing = 0;
                SChar prefix[8] = {};
                u32 pLen = 0;
                for (u32 i = 0; i < level && i < 6; ++i) prefix[pLen++] = u'#';
                if (pLen) prefix[pLen++] = u' ';
                TextCore::ReplaceRange(edit, lineStart, lineStart + existing, prefix, pLen);
                const u32 nextCaret = caret >= lineStart + existing ? caret - existing + pLen : lineStart + pLen;
                TextEditor::SelectRange(state->Editor, nextCaret, nextCaret);
            }
        }

        namespace WysiwygView
        {
            u32 ThemeHash(const W::Theme& t)
            {
                u32 h = 2166136261u;
                const auto mix = [&](u32 v) { h ^= v; h *= 16777619u; };
                const auto mixColor = [&](Color c) { mix(((u32)c.R << 24) | ((u32)c.G << 16) | ((u32)c.B << 8) | c.A); };
                mix(t.BodyFont.Size);
                mix(Font::Hash(t.BodyFont.Family));
                mix((u32)t.BodyFont.Weight);
                mix(t.CodeFont.Size);
                mix(Font::Hash(t.CodeFont.Family));
                mix(t.CodeHeaderFont.Size);
                mix(Font::Hash(t.CodeHeaderFont.Family));
                mix((u32)roundf(t.LineHeight * 10.0f));
                mix((u32)roundf(t.CodeLineHeight * 10.0f));
                mix((u32)roundf(t.CodeHeaderHeight * 10.0f));
                mix((u32)roundf(t.Radius * 10.0f));
                mix(t.InlineCodePadX);
                mix(t.InlineCodeRadius);
                mix((u32)t.ShowCodeHeaders);
                mixColor(t.TextColor);
                mixColor(t.MutedColor);
                mixColor(t.AccentColor);
                mixColor(t.LinkUnderlineColor);
                mixColor(t.CodeBg);
                mixColor(t.CodeBorder);
                mixColor(t.CodeText);
                mixColor(t.InlineCodeBg);
                mixColor(t.QuoteBarColor);
                mixColor(t.RuleColor);
                mixColor(t.TableBorder);
                mixColor(t.TableHeaderBorder);
                mixColor(t.TableHeaderBg);
                mixColor(t.TableActiveCellBg);
                mixColor(t.SelectionColor);
                mixColor(t.CaretColor);
                mixColor(t.PlaceholderColor);
                mixColor(t.CheckboxBorder);
                mixColor(t.CheckboxFill);
                mixColor(t.CheckboxMark);
                mix(Renderer::GetFontMetricsGeneration());
                mix(Renderer::GetDefaultFontGeneration());
                return h;
            }

            W::Theme BuildTheme(const State& state, bool codeHeaders)
            {
                W::Theme t = {};
                t.BodyFont = state.Font;
                t.CodeFont = { .Family = state.CodeFont, .Size = Look::CodeSize(state, state.Font.Size), .Weight = Renderer::FontWeight::Regular };
                t.CodeHeaderFont = { .Family = state.Font.Family, .Size = Em(Theme::Type::Caption), .Weight = Renderer::FontWeight::Regular };
                t.LineHeight = ceilf((f32)state.Font.Size * 1.5f);
                t.CodeLineHeight = ceilf((f32)t.CodeFont.Size * 1.45f);
                t.BlockGap = (f32)state.Em(0.6f);
                t.ListGap = (f32)state.Em(0.25f);
                t.IndentStep = (f32)state.Em(1.75f);
                t.QuoteGap = (f32)state.Em(1.0f);
                t.QuoteBarWidth = (f32)Sp(3);
                t.QuoteBarInset = (f32)Sp(Theme::Spacing::XXS);
                t.CodePadX = (f32)state.Em(0.75f);
                t.CodePadY = (f32)state.Em(0.65f);
                t.CodeHeaderHeight = codeHeaders ? (f32)CodeHeaderHeight() : 0.0f;
                t.CodeHeaderReserve = (f32)(Button::IconExtent(Icons::Id::Copy, CopyButton()) + Sp(Theme::Spacing::M));
                t.TableCellPadX = (f32)state.Em(0.55f);
                t.TableCellPadY = (f32)state.Em(0.35f);
                t.ImageMaxHeight = (f32)Sp(360);
                t.Radius = (f32)ControlCornerRadius();
                t.InlineCodePadX = Sp(Theme::Spacing::XXS);
                t.InlineCodeRadius = Sp(Theme::Spacing::XS);
                t.TextColor = state.TextColor;
                t.MutedColor = Theme::GetColor(Theme::ColorToken::TextSecondary);
                t.AccentColor = Theme::GetColor(Theme::ColorToken::Accent);
                t.LinkUnderlineColor = Theme::GetColor(Theme::ColorToken::TextMuted);
                t.CodeBg = Theme::GetColor(Theme::ColorToken::SurfaceSunken);
                t.CodeBorder = Theme::GetColor(Theme::ColorToken::Border);
                t.CodeText = state.TextColor;
                t.InlineCodeBg = Theme::GetColor(Theme::ColorToken::SurfaceSubtle);
                t.QuoteBarColor = Theme::GetColor(Theme::ColorToken::BorderStrong);
                t.RuleColor = Theme::GetColor(Theme::ColorToken::BorderStrong);
                t.TableBorder = Theme::GetColor(Theme::ColorToken::Border);
                t.TableHeaderBorder = Theme::GetColor(Theme::ColorToken::BorderStrong);
                t.TableHeaderBg = Theme::GetColor(Theme::ColorToken::SurfaceSubtle);
                t.TableActiveCellBg = Theme::GetColor(Theme::ColorToken::AccentSubtle);
                t.SelectionColor = Theme::GetColor(Theme::ColorToken::Selection);
                t.CaretColor = Theme::GetColor(Theme::ColorToken::Text);
                t.PlaceholderColor = Theme::GetColor(Theme::ColorToken::TextMuted);
                t.CheckboxBorder = Theme::GetColor(Theme::ColorToken::BorderStrong);
                t.CheckboxFill = Theme::GetColor(Theme::ColorToken::Accent);
                t.CheckboxMark = Theme::GetColor(Theme::ColorToken::AccentForeground);
                t.ShowCodeHeaders = codeHeaders;
                t.Key = ThemeHash(t);
                return t;
            }

            W::ImageInfo ResolveImageBridge(void* userData, const SChar* url)
            {
                const State* state = (const State*)userData;
                if (!state || !state->Images || !url || !url[0]) return {};
                ImageSource src = state->Images(state->ImagesUserData, url);
                if (!src.Width || !src.Height)
                {
                    const ::Image::Info info = ::Image::GetInfo(src.Handle);
                    src.Width = info.Width;
                    src.Height = info.Height;
                }
                return { src.Handle, src.Width, src.Height };
            }

            void HighlightCodeBridge(void* userData, const SChar* lang, u32 langLen,
                const SChar* text, u32 textLen, u32 blockStart, TextHighlightSink* sink)
            {
                const State* state = (const State*)userData;
                if (!state || !state->CodeHighlights || !textLen) return;
                CodeBlock cb = {
                    .Visible = { .Text = text, .TextLength = textLen, .Start = 0, .Length = textLen, .FirstLine = 0, .LastLine = 1, .Revision = state->W.Doc.Revision },
                    .Language = { lang, langLen },
                    .Start = blockStart,
                    .End = blockStart + textLen,
                    .Indent = 0,
                };
                state->CodeHighlights(state->CodeHighlightsUserData, cb, sink);
            }

            W::RenderCallbacks CallbacksOf(State* state)
            {
                return {
                    .ResolveImage = state->Images ? ResolveImageBridge : nullptr,
                    .ImageUserData = state,
                    .HighlightCode = state->CodeHighlights ? HighlightCodeBridge : nullptr,
                    .CodeUserData = state,
                    .HighlightText = state->Highlights,
                    .TextUserData = state->HighlightsUserData,
                };
            }

            void EnsureDoc(State* state)
            {
                if (state->W.Ready) return;
                W::Init(&state->W.Doc);
                W::Parse(&state->W.Doc, state->Source.Data->Base, SString_Length(state->Source));
                state->W.Ready = true;
            }

            void Mutate(State* state, bool changed, bool revealCaret = true)
            {
                if (!changed) return;
                ++state->TextRevision;
                ++state->ContentVersion;
                if (revealCaret) state->W.CaretMoved = true;
                RequestNextFrame(FrameReason::Input);
            }

            f32 MaxScroll(const State& state) { return max(0.0f, state.W.Doc.TotalHeight - state.W.ViewportHeight); }

            f32 ScrollPixels(const State& state) { return ScrollCore::Displayed(state.W.ScrollY); }

            void ClampScroll(State* state) { ScrollCore::ClampState(&state->W.ScrollY, 0.0f, MaxScroll(*state)); }

            void SnapScroll(State* state, f32 y) { ScrollCore::SnapTo(&state->W.ScrollY, clamp(y, 0.0f, MaxScroll(*state))); }

            void SyncScrollCanvas(const State& state, Element* canvas)
            {
                const f32 maxScroll = MaxScroll(state);
                canvas->Layout.Overflow = maxScroll > 0.0f ? Overflow::Scroll : Overflow::Hidden;
                ReportScrollEnds(canvas, state.W.ScrollY.Target <= 0.0f, state.W.ScrollY.Target >= maxScroll, true, true);
            }

            void RevealPos(State* state, W::Pos pos, const W::Theme& theme, ScrollAlignment alignment = ScrollAlignment::Nearest)
            {
                if (state->W.ViewportHeight <= 0.0f || !state->W.Doc.Layouts.Count) return;
                const Rect32 origin = { 0, 0, (i32)max(1.0f, state->W.ViewportWidth), (i32)max(1.0f, state->W.ViewportHeight) };
                const Rect32 rect = W::CaretRect(&state->W.Doc, pos, theme, origin, 0.0f);
                const f32 next = Internal::RevealScrollOffset(ScrollPixels(*state), (f32)rect.Top, (f32)rect.Bottom,
                    max(state->W.ViewportHeight, theme.LineHeight), alignment);
                SnapScroll(state, next);
            }

            void RevealCaret(State* state, const W::Theme& theme, ScrollAlignment alignment = ScrollAlignment::Nearest)
            {
                RevealPos(state, state->W.Doc.Sel.Focus, theme, alignment);
            }

            Rect32 WindowCaretRect(State* state, const W::Theme& theme)
            {
                const Element* canvas = GetElement(state->W.Canvas);
                if (!canvas) return {};
                const Rect32 content = canvas->Geometry.ContentRect;
                const Rect32 local = W::CaretRect(&state->W.Doc, state->W.Doc.Sel.Focus, theme, content, ScrollPixels(*state));
                return Internal::WindowRect(canvas, local);
            }

            void OpenLinkPopover(State* state)
            {
                EnsureDoc(state);
                if (!state->W.LinkUrlInput) state->W.LinkUrlInput = TextInput::MakeState(256);
                if (!state->W.LinkTextInput) state->W.LinkTextInput = TextInput::MakeState(256);

                const W::ActiveInfo info = W::QueryActive(state->W.Doc);
                const SChar* url = info.LinkUrlId != UINT32_MAX ? W::UrlOf(state->W.Doc, info.LinkUrlId) : S("");
                state->W.LinkHadExisting = info.LinkUrlId != UINT32_MAX;
                TextInput::SetText(state->W.LinkUrlInput, url, SStr_Length(url));

                const SArenaTemp scratch = SArena_BeginScratch();
                const SString sel = W::SelectedPlainText(state->W.Doc, scratch.Arena);
                TextInput::SetText(state->W.LinkTextInput, sel.Data ? sel.Data->Base : S(""), SString_Length(sel));
                SArena_EndScratch(scratch);

                const W::Theme theme = BuildTheme(*state, state->CodeHeader != 0);
                state->W.LinkAnchor = WindowCaretRect(state, theme);
                state->W.LinkFocusPending = true;
                state->W.ImagePopoverOpen = false;
                state->W.LinkPopoverOpen = true;
                RequestNextFrame(FrameReason::Input);
            }

            void OpenImagePopover(State* state, u32 blockIndex)
            {
                EnsureDoc(state);
                if (!state->W.ImageUrlInput) state->W.ImageUrlInput = TextInput::MakeState(256);
                if (!state->W.ImageAltInput) state->W.ImageAltInput = TextInput::MakeState(256);

                state->W.ImageEditBlock = blockIndex;
                if (blockIndex < state->W.Doc.Blocks.Count && state->W.Doc.Blocks.Data[blockIndex].Kind == W::NodeKind::Image)
                {
                    const W::Block& b = state->W.Doc.Blocks.Data[blockIndex];
                    TextInput::SetText(state->W.ImageUrlInput, b.ImageUrl.Data ? b.ImageUrl.Data : S(""), b.ImageUrl.Length);
                    TextInput::SetText(state->W.ImageAltInput, b.ImageAlt.Data ? b.ImageAlt.Data : S(""), b.ImageAlt.Length);
                }
                else
                {
                    TextInput::SetText(state->W.ImageUrlInput, S(""), 0);
                    TextInput::SetText(state->W.ImageAltInput, S(""), 0);
                }

                const W::Theme theme = BuildTheme(*state, state->CodeHeader != 0);
                state->W.ImageAnchor = WindowCaretRect(state, theme);
                state->W.ImageFocusPending = true;
                state->W.LinkPopoverOpen = false;
                state->W.ImagePopoverOpen = true;
                RequestNextFrame(FrameReason::Input);
            }

            Size32 MeasureCanvas(LayoutNode* node, Constraints constraints)
            {
                WysiwygCanvasResult::Data& data = AsElement(node)->DataAs<WysiwygCanvasResult>();
                State* state = data.View;
                const f32 width = constraints.MaxWidth < SizeUnbounded
                    ? (f32)max(1u, constraints.MaxWidth)
                    : (state->W.ViewportWidth > 0.0f ? state->W.ViewportWidth : 400.0f);
                const f32 vpH = state->W.ViewportHeight > 0.0f ? state->W.ViewportHeight : 400.0f;
                W::LayoutDocument(&state->W.Doc, width, data.Theme, CallbacksOf(state), ScrollPixels(*state), vpH);
                const u32 minH = (u32)max(1, (i32)ceilf(max(state->W.Doc.TotalHeight, data.Theme.LineHeight)));
                const u32 h = constraints.MinHeight > 0 ? max(minH, constraints.MinHeight) : minH;
                state->LayoutVersion = state->ContentVersion;
                return { (u32)max(1, (i32)ceilf(width)), h };
            }

            void RenderCanvas(Element* element)
            {
                DefaultRenderBackground(element);
                WysiwygCanvasResult::Data& data = element->DataAs<WysiwygCanvasResult>();
                State* state = data.View;
                const Rect32 content = element->Geometry.ContentRect;
                if (content.Right <= content.Left || content.Bottom <= content.Top) return;
                const Rect32 clip = Internal::VisibleClipRect(element);
                const f32 w = (f32)(content.Right - content.Left);
                const f32 h = (f32)(content.Bottom - content.Top);
                const f32 scrollY = ScrollPixels(*state);
                const W::RenderCallbacks cbs = CallbacksOf(state);
                W::LayoutDocument(&state->W.Doc, w, data.Theme, cbs, scrollY, h);
                W::Paint(&state->W.Doc, data.Theme, cbs, content, clip, scrollY, data.Focused, data.ShowCaret, data.Placeholder);
            }

            void SelectionOffsets(State* state, u32* outAnchor, u32* outFocus)
            {
                if (!state || !state->W.Ready)
                {
                    if (outAnchor) *outAnchor = 0;
                    if (outFocus) *outFocus = 0;
                    return;
                }
                const W::Doc& doc = state->W.Doc;
                if (state->W.CachedSelRevision != doc.Revision
                    || state->W.CachedSelAnchor != doc.Sel.Anchor
                    || state->W.CachedSelFocus != doc.Sel.Focus)
                {
                    state->W.CachedSelRevision = doc.Revision;
                    state->W.CachedSelAnchor = doc.Sel.Anchor;
                    state->W.CachedSelFocus = doc.Sel.Focus;
                    const u32 f = W::PosToOffset(doc, doc.Sel.Focus);
                    const u32 a = doc.Sel.Anchor == doc.Sel.Focus ? f : W::PosToOffset(doc, doc.Sel.Anchor);
                    state->W.CachedSelAnchorOff = a;
                    state->W.CachedSelFocusOff = f;
                }
                if (outAnchor) *outAnchor = state->W.CachedSelAnchorOff;
                if (outFocus) *outFocus = state->W.CachedSelFocusOff;
            }

            void BuildCodeOverlays(State* state, const Element& canvas, const W::Theme& theme, bool disabled)
            {
                if (!theme.ShowCodeHeaders || theme.CodeHeaderHeight <= 0.0f) return;
                const Rect32 content = canvas.Geometry.ContentRect;
                const Rect32 padding = canvas.Geometry.PaddingRect;
                if (content.Right <= content.Left || content.Bottom <= content.Top) return;

                const W::Doc& doc = state->W.Doc;
                const u32 count = min(doc.Blocks.Count, doc.Layouts.Count);
                if (!count) return;
                const u16 pad = Sp(c_codeHeaderPadding);
                const i32 headerH = (i32)roundf(theme.CodeHeaderHeight);
                const f32 scrollY = ScrollPixels(*state);
                const f32 viewH = (f32)(padding.Bottom - padding.Top);
                const u64 now = GetFrameTimeUs();

                u32 first = 0;
                u32 last = 0;
                W::VisibleBlockRange(doc, scrollY - (f32)headerH, viewH + (f32)headerH, &first, &last);

                for (u32 i = first; i <= last; ++i)
                {
                    const W::Block& b = doc.Blocks.Data[i];
                    if (b.Kind != W::NodeKind::CodeBlock) continue;
                    const W::BlockLayout& bl = doc.Layouts.Data[i];
                    const i32 top = content.Top + (i32)roundf(bl.Top - scrollY) - padding.Top;
                    const i32 bottom = top + headerH;
                    if (bottom < 0 || top > (padding.Bottom - padding.Top)) continue;

                    const i32 left = content.Left + (i32)roundf(bl.ContentLeft) - padding.Left;
                    const i32 right = content.Right - padding.Left;
                    if (right <= left + headerH) continue;

                    const bool activeBlock = !disabled && doc.Sel.Focus.Block == i;
                    BeginContainer(KeyedID(S("__w_code_hdr"), b.Id), ElementOptions{}.Row().AlignItems(AlignItems::Center).JustifyContent(JustifyContent::SpaceBetween)
                        .Position(Position::Absolute)
                        .Inset(Inset(top, (padding.Right - padding.Left) - right + pad, InsetAuto, left + pad))
                        .Height(SizePixels((u16)max(1, headerH))));

                    if (activeBlock)
                    {
                        if (!state->W.LangInput) state->W.LangInput = TextInput::MakeState(64);
                        if (state->W.LangBlockId != b.Id)
                        {
                            state->W.LangBlockId = b.Id;
                            TextInput::SetText(state->W.LangInput, b.Language.Data ? b.Language.Data : S(""), b.Language.Length);
                            state->W.LangInputRevision = TextInput::Revision(state->W.LangInput);
                        }
                        const TextInput::Result langRes = TextInput::Build(KeyedID(S("__w_lang"), b.Id), state->W.LangInput,
                            TextInput::Options{}.Bare().Placeholder(S("plain text")).Width(SizePixels(Sp(120))).FontSize(Em(Theme::Type::Caption)));
                        if (langRes.Changed && TextInput::Revision(state->W.LangInput) != state->W.LangInputRevision)
                        {
                            state->W.LangInputRevision = TextInput::Revision(state->W.LangInput);
                            const SString lang = TextInput::Text(state->W.LangInput);
                            W::SetCodeLanguage(&state->W.Doc, i, lang.Data ? lang.Data->Base : S(""), SString_Length(lang));
                            ++state->TextRevision;
                            ++state->ContentVersion;
                        }
                        if (langRes.Submitted || langRes.Cancelled)
                        {
                            SetKeyboardFocus(state->W.Canvas);
                            RequestNextFrame(FrameReason::Input);
                        }
                    }
                    else
                    {
                        MakeElement(KeyedID(S("__w_lang_sp"), b.Id), ElementOptions{}.FlexGrow(1));
                    }

                    const bool copied = state->W.CopiedBlockId == b.Id && now < state->W.CopiedUntilUs;
                    if (copied) RequestFrameAfter(state->W.CopiedUntilUs - now);
                    const Button::IconResult btn = Button::BuildIcon(KeyedID(S("__w_copy_code"), b.Id),
                        copied ? Icons::Id::Checkmark : Icons::Id::Copy, CopyButton().Disabled(disabled).FlexShrink(0));
                    if (btn.Activated() && b.Content.Length)
                    {
                        Clipboard::SetText(b.Content.Text, b.Content.Length);
                        state->W.CopiedBlockId = b.Id;
                        state->W.CopiedUntilUs = now + c_copiedUs;
                        RequestNextFrame(FrameReason::Input);
                    }
                    EndContainer();
                }
            }

            bool BeginFloatingCard(const SChar* id, Rect32 anchor)
            {
                const Size32 window = GetWindowSize();
                const i32 width = Sp(280);
                const i32 margin = Sp(Theme::Spacing::M);
                const i32 gap = Sp(Theme::Spacing::XS);
                i32 x = anchor.Left;
                if (window.Width > 0 && x + width > (i32)window.Width - margin) x = max(margin, (i32)window.Width - margin - width);
                if (x < margin) x = margin;
                i32 y = anchor.Bottom + gap;
                if (window.Height > 0 && y + Sp(130) > (i32)window.Height - margin) y = max(margin, anchor.Top - Sp(130) - gap);

                Layer layer = GetCurrentFloatingLayer();
                if (layer == Layer::Normal) layer = Layer::Popup;
                BeginFloatingLayer(layer);

                BeginContainer(S("__w_popover_backdrop"), ElementOptions{}
                    .Width(SizeFill()).Height(SizeFill()).Position(Position::Absolute).Clickable()
                    .SuppressHoverOverlay().SuppressPressedOverlay());
                const bool dismissed = EndContainer().Activated();

                ElementOptions card = Chrome::Panel(EffectiveComponentSize({}))
                    .Material()
                    .BoxShadow(Theme::Shadow(Theme::Elevation::Floating))
                    .Column()
                    .Gap(Sp(Theme::Spacing::M))
                    .Padding(Sp(Theme::Spacing::ML))
                    .Width(SizePixels((u16)width))
                    .Position(Position::Absolute)
                    .Inset(Inset(y, InsetAuto, InsetAuto, x));
                card.Behavior.FocusScope = true;
                BeginContainer(id, card);
                return dismissed;
            }

            void EndFloatingCard()
            {
                EndContainer();
                EndFloatingLayer();
            }

            void BuildPopovers(State* state)
            {
                if (state->W.LinkPopoverOpen)
                {
                    const bool backdropClicked = BeginFloatingCard(S("__w_link_popover"), state->W.LinkAnchor);
                    if (state->W.LinkFocusPending)
                    {
                        TextInput::RequestFocus(state->W.LinkUrlInput, true);
                        state->W.LinkFocusPending = false;
                    }
                    const TextInput::Result urlRes = TextInput::Build(S("__w_link_url"), state->W.LinkUrlInput,
                        TextInput::Options{}.Placeholder(S("https://example.com")).Width(SizeFill()));
                    const TextInput::Result txtRes = TextInput::Build(S("__w_link_text"), state->W.LinkTextInput,
                        TextInput::Options{}.Placeholder(S("Link text")).Width(SizeFill()));
                    BeginContainer(S("__w_link_btns"), ElementOptions{}.Row().Gap(Sp(Theme::Spacing::S)).JustifyContent(JustifyContent::End).Width(SizeFill()));
                    bool apply = urlRes.Submitted || txtRes.Submitted;
                    bool cancel = urlRes.Cancelled || txtRes.Cancelled || backdropClicked;
                    bool remove = false;
                    if (state->W.LinkHadExisting && Button::Build(S("__w_link_remove"), SString_Literal(GetArena(), S("Remove")), Button::Options{}.Ghost().Small()).Activated())
                        remove = true;
                    if (Button::Build(S("__w_link_apply"), SString_Literal(GetArena(), S("Apply")), Button::Options{}.Primary().Small()).Activated())
                        apply = true;
                    EndContainer();

                    if (remove)
                    {
                        W::RemoveLink(&state->W.Doc);
                        ++state->TextRevision;
                        ++state->ContentVersion;
                        state->W.LinkPopoverOpen = false;
                        SetKeyboardFocus(state->W.Canvas);
                    }
                    else if (apply)
                    {
                        const SString url = TextInput::Text(state->W.LinkUrlInput);
                        const SString txt = TextInput::Text(state->W.LinkTextInput);
                        if (SString_Length(url))
                        {
                            W::SetLink(&state->W.Doc, url.Data->Base, SString_Length(url),
                                SString_Length(txt) ? txt.Data->Base : nullptr, SString_Length(txt));
                            ++state->TextRevision;
                            ++state->ContentVersion;
                        }
                        state->W.LinkPopoverOpen = false;
                        SetKeyboardFocus(state->W.Canvas);
                    }
                    else if (cancel)
                    {
                        state->W.LinkPopoverOpen = false;
                        SetKeyboardFocus(state->W.Canvas);
                    }
                    EndFloatingCard();
                }

                if (state->W.ImagePopoverOpen)
                {
                    const bool backdropClicked = BeginFloatingCard(S("__w_image_popover"), state->W.ImageAnchor);
                    if (state->W.ImageFocusPending)
                    {
                        TextInput::RequestFocus(state->W.ImageUrlInput, true);
                        state->W.ImageFocusPending = false;
                    }
                    const TextInput::Result urlRes = TextInput::Build(S("__w_image_url"), state->W.ImageUrlInput,
                        TextInput::Options{}.Placeholder(S("Image URL or path")).Width(SizeFill()));
                    const TextInput::Result altRes = TextInput::Build(S("__w_image_alt"), state->W.ImageAltInput,
                        TextInput::Options{}.Placeholder(S("Alt text")).Width(SizeFill()));
                    BeginContainer(S("__w_image_btns"), ElementOptions{}.Row().Gap(Sp(Theme::Spacing::S)).JustifyContent(JustifyContent::End).Width(SizeFill()));
                    bool apply = urlRes.Submitted || altRes.Submitted;
                    bool cancel = urlRes.Cancelled || altRes.Cancelled || backdropClicked;
                    if (Button::Build(S("__w_image_apply"), SString_Literal(GetArena(), S("Apply")), Button::Options{}.Primary().Small()).Activated())
                        apply = true;
                    EndContainer();

                    if (apply)
                    {
                        const SString url = TextInput::Text(state->W.ImageUrlInput);
                        const SString alt = TextInput::Text(state->W.ImageAltInput);
                        if (SString_Length(url))
                        {
                            if (state->W.ImageEditBlock < state->W.Doc.Blocks.Count
                                && state->W.Doc.Blocks.Data[state->W.ImageEditBlock].Kind == W::NodeKind::Image)
                                W::UpdateImage(&state->W.Doc, state->W.ImageEditBlock, url.Data->Base, SString_Length(url),
                                    SString_Length(alt) ? alt.Data->Base : nullptr, SString_Length(alt));
                            else
                                W::InsertImage(&state->W.Doc, url.Data->Base, SString_Length(url),
                                    SString_Length(alt) ? alt.Data->Base : nullptr, SString_Length(alt));
                            ++state->TextRevision;
                            ++state->ContentVersion;
                        }
                        state->W.ImagePopoverOpen = false;
                        SetKeyboardFocus(state->W.Canvas);
                    }
                    else if (cancel)
                    {
                        state->W.ImagePopoverOpen = false;
                        SetKeyboardFocus(state->W.Canvas);
                    }
                    EndFloatingCard();
                }
            }

            void ProcessPointer(State* state, Element& canvas, const ElementResult& res, const W::Theme& theme)
            {
                state->W.HoveredLink = nullptr;
                state->W.HoveredImage = nullptr;
                state->W.ClickedLink = nullptr;
                state->W.ClickedImage = nullptr;

                const Rect32 content = canvas.Geometry.ContentRect;
                if (content.Right <= content.Left || content.Bottom <= content.Top) return;

                const bool pointer = (res.Flags & (LeftPressed | LeftDragging | LeftClicked | LeftDoubleClicked | LeftTripleClicked)) != 0;
                if (!canvas.State.IsHot && !pointer) return;

                const Point32 mouse = GetMousePositionInScrollSpace(&canvas);
                const W::RenderCallbacks cbs = CallbacksOf(state);
                const W::HitResult hit = W::HitTest(&state->W.Doc, mouse, theme, cbs, content, ScrollPixels(*state));

                state->W.HoveredLink = hit.LinkUrl;
                state->W.HoveredImage = hit.ImageUrl;
                const bool hand = hit.HitTaskCheckbox || hit.LinkUrl != nullptr;
                Internal::SetElementCursor(canvas, hand ? Cursor::Hand : Cursor::IBeam);

                if (res.Flags & LeftPressed)
                {
                    SetKeyboardFocus(canvas.ID);
                    state->W.CaretBlinkBaseUs = GetFrameTimeUs();
                    if (hit.HitTaskCheckbox)
                    {
                        state->W.PressedTask = hit.TaskBlock;
                        return;
                    }
                    state->W.PressedTask = {};
                    const bool shift = (res.Modifiers & ::Input::Modifier::Shift) != 0;
                    state->W.Doc.HasTypingMarks = false;
                    state->W.Doc.Sel.DesiredXValid = false;
                    if (shift) state->W.Doc.Sel.Focus = hit.Position;
                    else state->W.Doc.Sel = { hit.Position, hit.Position };
                    state->W.CaretMoved = true;
                }

                if (res.Flags & LeftDoubleClicked)
                {
                    if (hit.ImageBlock != UINT32_MAX)
                    {
                        OpenImagePopover(state, hit.ImageBlock);
                        return;
                    }
                    W::SelectWordAt(&state->W.Doc, hit.Position);
                    state->W.CaretMoved = true;
                }
                else if (res.Flags & LeftTripleClicked)
                {
                    W::SelectBlockAt(&state->W.Doc, hit.Position.Block);
                    state->W.CaretMoved = true;
                }
                else if (res.Flags & LeftDragging)
                {
                    if (!state->W.PressedTask)
                    {
                        state->W.Doc.Sel.Focus = hit.Position;
                        state->W.Doc.Sel.DesiredXValid = false;
                        state->W.CaretMoved = true;
                    }
                }

                if (res.Flags & LeftClicked)
                {
                    if (state->W.PressedTask && hit.HitTaskCheckbox && hit.TaskBlock == state->W.PressedTask.Value)
                    {
                        W::ToggleTask(&state->W.Doc, hit.TaskBlock);
                        ++state->TextRevision;
                        ++state->ContentVersion;
                    }
                    else if (hit.LinkUrl && ::Input::HasPrimaryModifier(res.Modifiers))
                    {
                        state->W.ClickedLink = hit.LinkUrl;
                    }
                    else if (hit.ImageUrl && ::Input::HasPrimaryModifier(res.Modifiers))
                    {
                        state->W.ClickedImage = hit.ImageUrl;
                    }
                    state->W.PressedTask = {};
                }
            }

            void ProcessKeyboard(State* state, const ElementResult& res, const W::Theme& theme)
            {
                if (!res.IsKeyboardActive()) return;
                const u64 revBefore = state->W.Doc.Revision;
                const W::Selection selBefore = state->W.Doc.Sel;
                const SArenaTemp scratch = SArena_BeginScratch();

                ConsumeKeys(res, [&](const KeyboardOp& op) -> bool
                {
                    switch (op.Kind)
                    {
                    case KeyboardOpKind::Text:
                        if (SString_IsEmpty(op.Text)) return true;
                        W::InsertText(&state->W.Doc, op.Text.Data->Base, op.Text.Data->Length, true);
                        return true;
                    case KeyboardOpKind::Submit:
                        W::InsertNewline(&state->W.Doc, (op.Modifiers & ::Input::Modifier::Shift) != 0);
                        return true;
                    case KeyboardOpKind::Tab:
                        return W::HandleTab(&state->W.Doc, op.TabDirection < 0);
                    case KeyboardOpKind::Navigate:
                        W::Navigate(&state->W.Doc, op.Navigate, theme, max(state->W.ViewportHeight, theme.LineHeight));
                        return true;
                    case KeyboardOpKind::Cancel:
                        if (state->W.Doc.Sel.IsEmpty()) return false;
                        W::ClearSelection(&state->W.Doc);
                        return true;
                    case KeyboardOpKind::Edit:
                        switch (op.Edit.Op)
                        {
                        case Input::EditOp::Delete:
                            W::Delete(&state->W.Doc, op.Edit.DeltaX > 0, op.Edit.DeltaUnit);
                            return true;
                        case Input::EditOp::Copy:
                        case Input::EditOp::Cut:
                        {
                            if (state->W.Doc.Sel.IsEmpty()) return true;
                            const SString clip = W::SelectedMarkdown(state->W.Doc, scratch.Arena);
                            if (SString_Length(clip)) Clipboard::SetText(clip.Data->Base, SString_Length(clip));
                            if (op.Edit.Op == Input::EditOp::Cut) W::Delete(&state->W.Doc, true, Input::Unit::Char);
                            return true;
                        }
                        case Input::EditOp::Paste:
                        {
                            u32 len = 0;
                            SChar* clip = Clipboard::GetText(scratch.Arena, &len);
                            if (clip && len) W::PasteText(&state->W.Doc, clip, len);
                            return true;
                        }
                        case Input::EditOp::SelectAll:
                            W::SelectAll(&state->W.Doc);
                            return true;
                        case Input::EditOp::Undo:
                            W::Undo(&state->W.Doc);
                            return true;
                        case Input::EditOp::Redo:
                            W::Redo(&state->W.Doc);
                            return true;
                        case Input::EditOp::None:
                            return false;
                        }
                        return false;
                    default:
                        return false;
                    }
                });

                SArena_EndScratch(scratch);
                if (state->W.Doc.Revision != revBefore)
                {
                    ++state->TextRevision;
                    ++state->ContentVersion;
                    state->W.CaretMoved = true;
                    state->W.CaretBlinkBaseUs = GetFrameTimeUs();
                }
                else if (!(state->W.Doc.Sel.Focus == selBefore.Focus) || !(state->W.Doc.Sel.Anchor == selBefore.Anchor))
                {
                    state->W.CaretMoved = true;
                    state->W.CaretBlinkBaseUs = GetFrameTimeUs();
                }
            }

            bool CapturesTab(const W::Doc& doc)
            {
                if (!doc.Blocks.Count || doc.Sel.Focus.Block >= doc.Blocks.Count) return false;
                const W::Block& b = doc.Blocks.Data[doc.Sel.Focus.Block];
                return b.Kind == W::NodeKind::BulletItem || b.Kind == W::NodeKind::OrderedItem || b.Kind == W::NodeKind::TaskItem
                    || b.Kind == W::NodeKind::Table || b.Kind == W::NodeKind::CodeBlock;
            }

            Result BuildWysiwyg(const SChar* id, State* state, const Options& options)
            {
                EnsureDoc(state);
                const u64 revBefore = state->W.Doc.Revision;
                const bool disabled = options.Behavior.Disabled.Or(false);
                state->CopyMarkdown = options._CopyMarkdown;

                const ElementOptions defaults = (options._Bare ? ElementOptions{} : Chrome::FieldFrame())
                    .Row().Width(SizeFill()).Height(SizeFill()).LineHeight(1.5f)
                    .Overflow(Overflow::Hidden)
                    .KeyboardActivatable(!disabled).AcceptsText(!disabled);
                ElementOptions outerOpts = options.WithDefaults(defaults);
                ElementOptions canvasFocus = {};
                canvasFocus.Behavior = Internal::TakeFocusOptions(outerOpts.Behavior);
                outerOpts.Behavior.Hoverable = false;
                outerOpts.Behavior.MouseClickable = false;

                const ElementText resolvedText = IsComponentPart(id) ? outerOpts.Text : outerOpts.Text.WithDefaults(GetInheritedStyle().Text);
                Sync::SetFonts(state, resolvedText.ToFontSpec((u16)Theme::FontSize()), options._CodeFontSize);
                state->TextColor = resolvedText.FontColor.Or(Theme::GetColor(Theme::ColorToken::Text));

                const W::Theme theme = BuildTheme(*state, options._CodeHeaders);
                const W::RenderCallbacks cbs = CallbacksOf(state);

                Element& outer = MakeElement<Result>(id, outerOpts);
                Result::Data& outerData = outer.DataAs<Result>();
                outerData.View = state;
                BeginParent(&outer);

                ElementOptions canvasOpts = ElementOptions{}.Width(SizeFill()).Height(SizeFill()).FlexGrow(1).FlexShrink(1)
                    .Overflow(Overflow::Hidden)
                    .Clickable(!disabled).Hoverable(!disabled)
                    .SuppressHoverOverlay().SuppressPressedOverlay().SuppressKeyboardFocusRing();
                canvasOpts.Behavior.ScrollChaining = options.Behavior.ScrollChaining;
                canvasOpts.Behavior.KeyboardFocusable = canvasFocus.Behavior.KeyboardFocusable.Or(!disabled);
                canvasOpts.Behavior.KeyboardActivatable = canvasFocus.Behavior.KeyboardActivatable.Or(!disabled);
                canvasOpts.Behavior.AcceptsText = canvasFocus.Behavior.AcceptsText.Or(!disabled);
                canvasOpts.Behavior.CaptureTab = options.Behavior.CaptureTab.Or(CapturesTab(state->W.Doc));
                canvasOpts.Style.Cursor = Cursor::IBeam;
                canvasOpts.Style.RenderBackground = RenderCanvas;

                Element& canvas = MakeElement<WysiwygCanvasResult>(S("__md_canvas"), canvasOpts);
                canvas.Measure = MeasureCanvas;
                state->W.Canvas = canvas.ID;

                const Rect32 content = canvas.Geometry.ContentRect;
                const f32 vpW = (f32)max(0, content.Right - content.Left);
                const f32 vpH = (f32)max(0, content.Bottom - content.Top);
                if (vpW > 0.0f) state->W.ViewportWidth = vpW;
                if (vpH > 0.0f) state->W.ViewportHeight = vpH;
                else if (!state->W.ViewportMeasured)
                {
                    state->W.ViewportMeasured = true;
                    RequestNextFrame(FrameReason::Layout);
                }

                if (options._AutoFocus && !state->W.AutoFocusApplied && !disabled)
                {
                    state->W.AutoFocusApplied = true;
                    state->FocusRequested = true;
                }
                if (state->FocusRequested && !disabled)
                {
                    if (SetKeyboardFocus(canvas.ID)) state->FocusRequested = false;
                }

                ConsumeScrollEvents(canvas.ID, ScrollAxes::Vertical, [&](const Event& evt, WheelDelta delta)
                {
                    if (delta.Y != 0.0f)
                        ScrollCore::ApplyDelta(&state->W.ScrollY, delta.Y, 0.0f, MaxScroll(*state), !evt.IsPreciseScroll());
                });
                ScrollCore::Advance(&state->W.ScrollY);

                const ElementResult canvasRes = ResultFromElement(&canvas);
                const bool focused = !disabled && canvasRes.IsKeyboardActive();
                if (focused && !state->W.WasFocused) state->W.CaretBlinkBaseUs = GetFrameTimeUs();
                state->W.WasFocused = focused;

                if (!disabled)
                {
                    UseActions(state, options._Actions, focused);
                    ProcessPointer(state, canvas, canvasRes, theme);
                    ProcessKeyboard(state, canvasRes, theme);
                }

                if (state->W.ViewportWidth > 0.0f)
                    W::LayoutDocument(&state->W.Doc, state->W.ViewportWidth, theme, cbs, ScrollPixels(*state), max(state->W.ViewportHeight, theme.LineHeight));

                if (state->W.CaretMoved)
                {
                    RevealCaret(state, theme);
                    state->W.CaretMoved = false;
                }
                if (state->PendingScroll)
                {
                    RevealPos(state, W::OffsetToPos(state->W.Doc, state->PendingScroll->Offset), theme, state->PendingScroll->Alignment);
                    state->PendingScroll = {};
                }
                ClampScroll(state);
                SyncScrollCanvas(*state, &canvas);

                if (!options._Bare) Internal::ApplyFocusedBorder(outer, focused);

                bool showCaret = false;
                if (focused && state->W.Doc.Sel.IsEmpty())
                {
                    if (UI::Settings::IsMotionReduced()) showCaret = true;
                    else
                    {
                        const u64 elapsed = GetFrameTimeUs() >= state->W.CaretBlinkBaseUs ? GetFrameTimeUs() - state->W.CaretBlinkBaseUs : 0;
                        showCaret = ((elapsed / c_caretBlinkUs) & 1u) == 0;
                        const u64 remain = c_caretBlinkUs - (elapsed % c_caretBlinkUs);
                        RequestFrameAfter(remain);
                    }
                }

                WysiwygCanvasResult::Data& canvasData = canvas.DataAs<WysiwygCanvasResult>();
                canvasData.View = state;
                canvasData.Theme = theme;
                canvasData.Placeholder = options._Placeholder;
                canvasData.Focused = focused;
                canvasData.ShowCaret = showCaret;

                BuildCodeOverlays(state, canvas, theme, disabled);

                if (MaxScroll(*state) > 1.0f && state->W.ViewportHeight > 0.0f)
                {
                    const ScrollbarResult sb = Scrollbar(S("__md_scrollbar"), ScrollbarParams{
                        .ViewportExtent = state->W.ViewportHeight,
                        .ContentExtent = state->W.Doc.TotalHeight,
                        .ScrollPixels = ScrollPixels(*state),
                        .MinThumbDesign = c_minThumbDesign,
                    });
                    if (sb.Changed)
                    {
                        SnapScroll(state, sb.ScrollPixels);
                        SyncScrollCanvas(*state, &canvas);
                    }
                }

                BuildPopovers(state);
                EndParent();

                outerData.LineCount = state->W.Doc.Blocks.Count;
                Result result = MakeResult<Result>(canvasRes, &outer);
                result.Box = ResultFromElement(&outer).Box;
                result.HoveredUrl = state->W.HoveredLink;
                result.ClickedUrl = state->W.ClickedLink;
                result.HoveredImageUrl = state->W.HoveredImage;
                result.ClickedImageUrl = state->W.ClickedImage;
                u32 a = 0;
                u32 f = 0;
                SelectionOffsets(state, &a, &f);
                result.SelectionStart = min(a, f);
                result.SelectionEnd = max(a, f);
                result.Changed = state->W.Doc.Revision != revBefore;
                return result;
            }
        }

        void SwitchMode(State* state, Mode mode)
        {
            if (state->ActiveMode == mode) return;
            const Mode previous = state->ActiveMode;
            const TextEditor::TextView current = Markdown::Text(state);

            if (mode == Mode::ReadOnly)
            {
                SStringInternal::ReplaceRange(state->Source, 0, SString_Length(state->Source), current.Data, current.Length);
            }
            else if (mode == Mode::Source)
            {
                SourceMode::EnsureEditor(state);
                const TextEditor::TextView edited = TextEditor::Text(state->Editor);
                if (!SStr_EqualsCounted(edited.Data, edited.Length, current.Data, current.Length))
                    TextEditor::SetText(state->Editor, current.Data, current.Length);
                state->EditorRevision = TextEditor::Revision(state->Editor);
                state->Pending = {};
            }
            else if (mode == Mode::Wysiwyg)
            {
                W::Init(&state->W.Doc);
                W::Parse(&state->W.Doc, current.Data, current.Length);
                state->W.Ready = true;
            }

            if (previous == Mode::ReadOnly)
            {
                Sync::Rest(state);
                SString_Clear(state->Source);
                if (state->Source.Data && state->Source.Data->Capacity > 256)
                    SStringInternal::ResizeCapacity(state->Source.Data, 64);
            }
            else if (previous == Mode::Wysiwyg)
            {
                state->W.LinkPopoverOpen = false;
                state->W.ImagePopoverOpen = false;
                W::Release(&state->W.Doc);
                state->W.Ready = false;
                state->W.ScrollY = {};
                state->W.ViewportWidth = 0.0f;
                state->W.ViewportHeight = 0.0f;
                state->W.ViewportMeasured = false;
                state->W.LangBlockId = 0;
                state->W.CachedSelRevision = UINT64_MAX;
            }

            state->ActiveMode = mode;
            static_cast<Interaction&>(*state) = {};
            if (state->PendingScroll) state->PendingScroll->Waits = 0;
            state->ReaderLineHeight = 0.0f;
            ++state->ContentVersion;
        }

        TextCore::Block ReaderBlock(const State* state, const Element* element)
        {
            if (!state || !element || !state->Display || state->ReaderLineHeight <= 0.0f) return {};
            const u32 frame = GetCurrentFrame();
            if (Internal::g_Context->FrameComplete)
            {
                if (!element->State.LastFrameUsed || element->State.LastFrameUsed != frame) return {};
            }
            else if (!state->ReaderLaidOut) return {};
            const TextCore::Layout* layout = TextCore::GetLayout(state->Display);
            const Rect32 content = element->Geometry.ContentRect;
            if (!layout || !layout->LineCount || content.Right <= content.Left || content.Bottom <= content.Top) return {};
            return TextCore::PlaceBlock(layout, content, state->ReaderLineHeight, state->ReaderAlign);
        }

        bool ApplyReaderScroll(State* state, u32 offset, ScrollAlignment alignment)
        {
            if (state->LayoutVersion != state->ContentVersion) return false;
            const Element* element = GetElement(state->Reader);
            const TextCore::Block block = ReaderBlock(state, element);
            if (!block.Layout) return false;
            const Rect32 rect = TextCore::CaretRect(block, min(offset, block.Layout->TextLength));
            if (!Internal::ScrollRectIntoView(element->ID, rect, alignment)) return false;
            RequestNextFrame(FrameReason::Input);
            return true;
        }

        bool ApplyEditorScroll(State* state, u32 offset, ScrollAlignment alignment)
        {
            if (!state->Editor || !state->EditorContent || state->LayoutVersion != state->ContentVersion) return false;
            const TextEditor::ViewportInfo vp = TextEditor::Viewport(state->Editor);
            if (vp.ViewportHeight <= 0.0f) return false;
            const Opt<Rect32> caret = TextEditor::CaretRect(state->Editor, min(offset, state->Length()));
            if (!caret) return false;
            if (vp.ContentHeight > vp.ViewportHeight)
            {
                const Rect32 view = Internal::WindowRect(state->EditorContent, state->EditorContent->Geometry.ContentRect);
                const f32 top = vp.ScrollY + (f32)(caret->Top - view.Top);
                const f32 bottom = vp.ScrollY + (f32)(caret->Bottom - view.Top);
                TextEditor::SetScrollY(state->Editor,
                    Internal::RevealScrollOffset(vp.ScrollY, top, bottom, vp.ViewportHeight, alignment));
                return true;
            }
            const Rect32 rect = TransformRect(*caret, state->EditorContent->Geometry.CumulativeScrollTransform);
            if (!Internal::ScrollRectIntoView(state->EditorContent->ID, rect, alignment)) return false;
            RequestNextFrame(FrameReason::Input);
            return true;
        }

        bool ApplyScroll(State* state, u32 offset, ScrollAlignment alignment)
        {
            if (state->IsWysiwyg())
            {
                if (!state->W.Ready || state->W.ViewportHeight <= 0.0f) return false;
                const W::Theme theme = WysiwygView::BuildTheme(*state, state->CodeHeader != 0);
                WysiwygView::RevealPos(state, W::OffsetToPos(state->W.Doc, offset), theme, alignment);
                RequestNextFrame(FrameReason::Input);
                return true;
            }
            return state->IsSource() ? ApplyEditorScroll(state, offset, alignment) : ApplyReaderScroll(state, offset, alignment);
        }

        void FlushPendingScroll(State* state)
        {
            if (!state->PendingScroll) return;
            const bool applied = ApplyScroll(state, state->PendingScroll->Offset, state->PendingScroll->Alignment);
            if (applied || ++state->PendingScroll->Waits > 2) state->PendingScroll = {};
            else RequestNextFrame(FrameReason::Layout);
        }

        void FillUrls(State* state, Opt<u32> clicked, Result* result)
        {
            SArena* arena = GetArena();
            const Links::HitUrl hovered = Links::UrlsOf(state, state->Hovered, arena);
            const Links::HitUrl activated = Links::UrlsOf(state, clicked, arena);
            result->HoveredUrl = hovered.Link;
            result->HoveredImageUrl = hovered.Image;
            result->ClickedUrl = activated.Link;
            result->ClickedImageUrl = activated.Image;
        }

        Result BuildSource(const SChar* id, State* state, const Options& options)
        {
            const u64 before = TextEditor::Revision(state->Editor);
            const bool enabled = !options.Behavior.Disabled.Or(false) && TextEditor::IsFocused(state->Editor);
            UseActions(state, options._Actions, enabled);

            TextEditor::Options editor = {};
            static_cast<ElementOptionsData&>(editor) = options.WithDefaults(ElementOptions{}.LineHeight(1.5f));
            editor.Placeholder(options._Placeholder).AutoFocus(options._AutoFocus).Bare(options._Bare).ScrollPastEnd(false);
            const ElementText text = IsComponentPart(id) ? editor.Text : editor.Text.WithDefaults(GetInheritedStyle().Text);
            Sync::SetFonts(state, text.ToFontSpec((u16)Theme::FontSize()), options._CodeFontSize);
            state->TextColor = text.FontColor.Or(Theme::GetColor(Theme::ColorToken::Text));
            Sync::Update(state);

            Result result = {};
            static_cast<ElementResult&>(result) = TextEditor::Build(id, state->Editor, editor);
            if (state->EditorBuiltVersion == state->ContentVersion && TextEditor::Viewport(state->Editor).ViewportHeight > 0.0f)
                state->LayoutVersion = state->ContentVersion;
            else if (state->EditorBuiltVersion != state->ContentVersion) RequestNextFrame(FrameReason::Layout);
            state->EditorBuiltVersion = state->ContentVersion;
            FlushPendingScroll(state);
            const TextEditor::SelectionRange selection = TextEditor::Selection(state->Editor);
            FillUrls(state, state->Clicked, &result);
            state->Clicked = {};
            result.SelectionStart = selection.Start;
            result.SelectionEnd = selection.End;
            result.Changed = TextEditor::Revision(state->Editor) != before;
            return result;
        }

        void DestroyState(State* state)
        {
            if (state->Editor) TextEditor::ReleaseState(state->Editor);
            if (state->W.LangInput) TextInput::ReleaseState(state->W.LangInput);
            if (state->W.LinkUrlInput) TextInput::ReleaseState(state->W.LinkUrlInput);
            if (state->W.LinkTextInput) TextInput::ReleaseState(state->W.LinkTextInput);
            if (state->W.ImageUrlInput) TextInput::ReleaseState(state->W.ImageUrlInput);
            if (state->W.ImageAltInput) TextInput::ReleaseState(state->W.ImageAltInput);
            W::Release(&state->W.Doc);
            Sync::Rest(state);
            SString_Release(state->Source);
        }

        Internal::StatePool<State, DestroyState> g_statePool("UI::Markdown::State");

        BlockKind MapBlockKind(W::NodeKind kind)
        {
            switch (kind)
            {
            case W::NodeKind::Paragraph: return BlockKind::Paragraph;
            case W::NodeKind::Heading: return BlockKind::Heading;
            case W::NodeKind::BulletItem: return BlockKind::BulletList;
            case W::NodeKind::OrderedItem: return BlockKind::OrderedList;
            case W::NodeKind::TaskItem: return BlockKind::TaskList;
            case W::NodeKind::CodeBlock: return BlockKind::CodeBlock;
            case W::NodeKind::Rule: return BlockKind::Rule;
            case W::NodeKind::Image: return BlockKind::Image;
            case W::NodeKind::Table: return BlockKind::Table;
            }
            return BlockKind::Paragraph;
        }
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->Source = SString_MakeGrowable();
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    void SetText(State* state, const SChar* text, u32 length)
    {
        S_FAIL_IF(!state || (!text && length));
        state->Streaming = false;
        if (state->IsWysiwyg())
        {
            WysiwygView::EnsureDoc(state);
            W::Parse(&state->W.Doc, text, length);
            state->W.LangBlockId = 0;
            state->W.ScrollY = {};
            ++state->TextRevision;
            ++state->ContentVersion;
            return;
        }
        const TextEditor::TextView before = Text(state);
        Edit edit = { 0, before.Length, length };
        const u32 dropped = Sync::Trim(&edit, before.Data, text);
        if (!state->IsSource()) Sync::Replace(state, edit, text + dropped);
        else if (edit.OldLength || edit.NewLength)
        {
            ++state->TextRevision;
            ++state->ContentVersion;
            TextEditor::SetText(state->Editor, text, length);
        }
    }

    void Append(State* state, const SChar* text, u32 length)
    {
        S_FAIL_IF(!state || (!text && length));
        if (state->IsWysiwyg())
        {
            const TextEditor::TextView cur = Text(state);
            const SArenaTemp scratch = SArena_BeginScratch();
            SChar* buf = SArena_PushArrayRaw<SChar>(scratch.Arena, (size_t)cur.Length + length + 1);
            if (cur.Length) SStr_CopyRaw(buf, cur.Data, cur.Length);
            if (length) SStr_CopyRaw(buf + cur.Length, text, length);
            W::Parse(&state->W.Doc, buf, cur.Length + length);
            SArena_EndScratch(scratch);
            ++state->TextRevision;
            ++state->ContentVersion;
            return;
        }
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
        if (state->IsWysiwyg())
        {
            if (!state->W.Ready) return { state->Source.Data->Base, SString_Length(state->Source) };
            u32 len = 0;
            const SChar* md = W::CachedMarkdown(const_cast<W::Doc*>(&state->W.Doc), &len);
            return { md ? md : S(""), len };
        }
        return state->IsSource() ? TextEditor::Text(state->Editor) : TextEditor::TextView{ state->Source.Data->Base, SString_Length(state->Source) };
    }

    void ScrollToOffset(State* state, u32 offset, ScrollAlignment alignment)
    {
        S_FAIL_IF(!state);
        const u32 maxOff = state->IsWysiwyg() && state->W.Ready ? W::VisibleLength(state->W.Doc) : state->Length();
        const u32 clamped = min(offset, maxOff);
        state->PendingScroll = {};
        if (ApplyScroll(state, clamped, alignment)) return;
        state->PendingScroll = PendingScroll{ clamped, alignment, 0 };
        RequestNextFrame(FrameReason::Layout);
    }

    Opt<Rect32> OffsetRect(const State* state, u32 offset)
    {
        S_FAIL_IF(!state);
        if (state->IsWysiwyg())
        {
            if (!state->W.Ready) return {};
            const Element* canvas = GetElement(state->W.Canvas);
            if (!canvas) return {};
            const W::Theme theme = WysiwygView::BuildTheme(*state, state->CodeHeader != 0);
            const W::Pos pos = W::OffsetToPos(state->W.Doc, offset);
            const Rect32 local = W::CaretRect(const_cast<W::Doc*>(&state->W.Doc), pos, theme, canvas->Geometry.ContentRect, WysiwygView::ScrollPixels(*state));
            return Internal::WindowRect(canvas, local);
        }
        if (offset > state->Length() || state->LayoutVersion != state->ContentVersion) return {};
        if (state->IsSource()) return TextEditor::CaretRect(state->Editor, offset);
        const Element* element = GetElement(state->Reader);
        const TextCore::Block block = ReaderBlock(state, element);
        if (!block.Layout) return {};
        return Internal::WindowRect(element, TextCore::CaretRect(block, min(offset, block.Layout->TextLength)));
    }

    void SelectAll(State* state)
    {
        S_FAIL_IF(!state);
        if (state->IsWysiwyg())
        {
            WysiwygView::EnsureDoc(state);
            W::SelectAll(&state->W.Doc);
            state->FocusRequested = true;
            RequestNextFrame(FrameReason::Input);
            return;
        }
        Select(state, Text(state).Length, 0);
        if (state->IsSource()) TextEditor::RequestFocus(state->Editor, true);
        else state->FocusRequested = true;
        RequestNextFrame(FrameReason::Input);
    }

    void ClearSelection(State* state)
    {
        S_FAIL_IF(!state);
        if (state->IsWysiwyg())
        {
            if (state->W.Ready) W::ClearSelection(&state->W.Doc);
            state->FocusRequested = false;
            RequestNextFrame(FrameReason::Input);
            return;
        }
        const u32 cursor = SelectionOf(state).Cursor;
        Select(state, cursor, cursor);
        state->FocusRequested = false;
        RequestNextFrame(FrameReason::Input);
    }

    TextEditor::TextView SelectedText(State* state)
    {
        S_FAIL_IF(!state);
        if (state->IsWysiwyg())
        {
            if (!state->W.Ready) return {};
            const SString s = W::SelectedPlainText(state->W.Doc, GetArena());
            return { s.Data ? s.Data->Base : S(""), SString_Length(s) };
        }
        return CopyOfSelection(state, false, GetArena());
    }

    TextEditor::TextView SelectedMarkdown(State* state)
    {
        S_FAIL_IF(!state);
        if (state->IsWysiwyg())
        {
            if (!state->W.Ready) return {};
            const SString s = W::SelectedMarkdown(state->W.Doc, GetArena());
            return { s.Data ? s.Data->Base : S(""), SString_Length(s) };
        }
        return CopyOfSelection(state, true, GetArena());
    }

    Element* ReaderElement(const State* state)
    {
        Element* element = GetElement(state->Reader);
        return element && element->State.LastFrameUsed == GetCurrentFrame() ? element : nullptr;
    }

    TextCore::Selection* ReaderSelection(State* state) { return &state->Selection; }

    u32 ReaderLength(const State* state) { return state->Length(); }

    u32 ReaderOffsetAt(State* state, Point32 point)
    {
        Element* element = ReaderElement(state);
        const Rect32 content = element->Geometry.ContentRect;
        point = TransformPoint(point, element->Geometry.CumulativeScrollTransform);
        if (point.Y < content.Top) return 0;
        if (point.Y >= content.Bottom) return state->Length();
        return TextCore::IndexAt(Internal::PlaceTextBlock(&element->DataAs<Result>().Text, {}, content), point);
    }

    bool CopiesMarkdown(const State* state) { return state->CopyMarkdown; }

    TextEditor::TextView CopyOfSelection(State* state, bool markdown, SArena* arena)
    {
        if (state->IsWysiwyg())
        {
            if (!state->W.Ready) return {};
            const SString s = markdown ? W::SelectedMarkdown(state->W.Doc, arena) : W::SelectedPlainText(state->W.Doc, arena);
            return { s.Data ? s.Data->Base : S(""), SString_Length(s) };
        }
        const TextEditor::TextView source = Text(state);
        const bool resting = !state->IsSource() && !state->Display;
        if (resting) MarkdownCore::Update(&state->Doc, source.Data, source.Length, { .NewLength = source.Length }, state->Streaming);
        else Sync::Parse(state);
        const TextCore::Selection selection = SelectionOf(state);
        TextEditor::TextView copy = {};
        if (!markdown) copy = ShownText(state, selection.Low(), selection.High(), arena);
        else
        {
            copy.Data = MarkdownCore::Excerpt(&state->Doc, source.Data, selection.Low(), selection.High(), arena);
            copy.Length = SStr_Length(copy.Data);
        }
        if (resting) MarkdownCore::Release(&state->Doc);
        return copy;
    }

    TextEditor::State* Editor(State* state)
    {
        S_FAIL_IF(!state);
        return state->IsSource() ? state->Editor : nullptr;
    }

    ActiveState Active(const State* state)
    {
        S_FAIL_IF(!state);
        ActiveState out = {};
        if (state->IsWysiwyg())
        {
            if (!state->W.Ready) return out;
            const W::ActiveInfo info = W::QueryActive(state->W.Doc);
            out.Block = MapBlockKind(info.Block);
            out.HeadingLevel = info.HeadingLevel;
            out.QuoteDepth = info.QuoteDepth;
            out.ListDepth = info.ListDepth;
            out.Bold = (info.Marks & W::Mark::Bold) != 0;
            out.Italic = (info.Marks & W::Mark::Italic) != 0;
            out.Strikethrough = (info.Marks & W::Mark::Strike) != 0;
            out.Code = (info.Marks & W::Mark::Code) != 0;
            out.Link = info.LinkUrlId != UINT32_MAX;
            out.TaskChecked = info.TaskChecked;
            out.InTable = info.InTable;
            out.CanUndo = W::CanUndo(state->W.Doc);
            out.CanRedo = W::CanRedo(state->W.Doc);
            return out;
        }
        if (state->IsSource() && state->Editor)
        {
            if (state->Doc.Lines.Count)
            {
                const u32 cursor = TextCore::GetCursor(state->Shown());
                const Line& line = state->Doc.Lines.Data[LineAt(state->Doc, cursor)];
                if (line.Kind == CoreKind::Heading)
                {
                    out.Block = BlockKind::Heading;
                    out.HeadingLevel = line.Level;
                }
                else if (IsCode(line)) out.Block = BlockKind::CodeBlock;
                else if (IsTable(line))
                {
                    out.Block = BlockKind::Table;
                    out.InTable = true;
                }
                else if (line.Kind == CoreKind::Rule) out.Block = BlockKind::Rule;
                else if (line.Task)
                {
                    out.Block = BlockKind::TaskList;
                    out.TaskChecked = line.Checked;
                }
                else if (line.Depth && line.Containers[line.Depth - 1].Kind == ContainerKind::Bullet) out.Block = BlockKind::BulletList;
                else if (line.Depth && line.Containers[line.Depth - 1].Kind == ContainerKind::Ordered) out.Block = BlockKind::OrderedList;
                for (u32 d = 0; d < line.Depth; ++d)
                {
                    if (line.Containers[d].Kind == ContainerKind::Quote) ++out.QuoteDepth;
                    else ++out.ListDepth;
                }
            }
            out.CanUndo = TextCore::CanUndo(state->Shown());
            out.CanRedo = TextCore::CanRedo(state->Shown());
        }
        return out;
    }

    void ToggleFormat(State* state, Format format)
    {
        S_FAIL_IF(!state);
        if (state->IsWysiwyg())
        {
            WysiwygView::EnsureDoc(state);
            if (format == Format::Link)
            {
                WysiwygView::OpenLinkPopover(state);
                return;
            }
            u8 mark = 0;
            switch (format)
            {
            case Format::Bold: mark = W::Mark::Bold; break;
            case Format::Italic: mark = W::Mark::Italic; break;
            case Format::Strikethrough: mark = W::Mark::Strike; break;
            case Format::Code: mark = W::Mark::Code; break;
            case Format::Link: break;
            }
            WysiwygView::Mutate(state, W::ToggleMark(&state->W.Doc, mark), false);
            return;
        }
        if (state->IsSource())
        {
            Sync::Update(state);
            SourceMode::ToggleFormat(state, format);
        }
    }

    void SetHeading(State* state, u32 level)
    {
        S_FAIL_IF(!state || level > 6);
        if (state->IsWysiwyg())
        {
            WysiwygView::EnsureDoc(state);
            WysiwygView::Mutate(state, W::SetHeading(&state->W.Doc, level), false);
            return;
        }
        if (state->IsSource())
        {
            Sync::Update(state);
            SourceMode::SetHeading(state, level);
        }
    }

    void ToggleBlock(State* state, BlockKind kind)
    {
        S_FAIL_IF(!state);
        if (!state->IsWysiwyg()) return;
        WysiwygView::EnsureDoc(state);
        bool changed = false;
        switch (kind)
        {
        case BlockKind::Paragraph: changed = W::ToggleBlock(&state->W.Doc, W::NodeKind::Paragraph, false); break;
        case BlockKind::Heading: changed = W::SetHeading(&state->W.Doc, 1); break;
        case BlockKind::Quote: changed = W::ToggleBlock(&state->W.Doc, W::NodeKind::Paragraph, true); break;
        case BlockKind::BulletList: changed = W::ToggleBlock(&state->W.Doc, W::NodeKind::BulletItem, false); break;
        case BlockKind::OrderedList: changed = W::ToggleBlock(&state->W.Doc, W::NodeKind::OrderedItem, false); break;
        case BlockKind::TaskList: changed = W::ToggleBlock(&state->W.Doc, W::NodeKind::TaskItem, false); break;
        case BlockKind::CodeBlock: changed = W::ToggleBlock(&state->W.Doc, W::NodeKind::CodeBlock, false); break;
        case BlockKind::Rule: changed = W::InsertRule(&state->W.Doc); break;
        case BlockKind::Image: WysiwygView::OpenImagePopover(state, UINT32_MAX); return;
        case BlockKind::Table: changed = W::InsertTable(&state->W.Doc, 3, 2); break;
        }
        WysiwygView::Mutate(state, changed);
    }

    void Indent(State* state, bool inward)
    {
        S_FAIL_IF(!state);
        if (!state->IsWysiwyg()) return;
        WysiwygView::EnsureDoc(state);
        WysiwygView::Mutate(state, W::Indent(&state->W.Doc, inward), false);
    }

    void InsertRule(State* state)
    {
        S_FAIL_IF(!state);
        if (!state->IsWysiwyg()) return;
        WysiwygView::EnsureDoc(state);
        WysiwygView::Mutate(state, W::InsertRule(&state->W.Doc));
    }

    void InsertTable(State* state, u32 columns, u32 rows)
    {
        S_FAIL_IF(!state);
        if (!state->IsWysiwyg()) return;
        WysiwygView::EnsureDoc(state);
        WysiwygView::Mutate(state, W::InsertTable(&state->W.Doc, columns, rows));
    }

    void InsertImage(State* state, const SChar* url, const SChar* alt)
    {
        S_FAIL_IF(!state);
        if (!state->IsWysiwyg()) return;
        WysiwygView::EnsureDoc(state);
        if (!url || !url[0])
        {
            WysiwygView::OpenImagePopover(state, UINT32_MAX);
            return;
        }
        WysiwygView::Mutate(state, W::InsertImage(&state->W.Doc, url, SStr_Length(url), alt, alt ? SStr_Length(alt) : 0));
    }

    void InsertTableRow(State* state, bool after)
    {
        S_FAIL_IF(!state);
        if (!state->IsWysiwyg()) return;
        WysiwygView::EnsureDoc(state);
        WysiwygView::Mutate(state, W::InsertTableRow(&state->W.Doc, after));
    }

    void DeleteTableRow(State* state)
    {
        S_FAIL_IF(!state);
        if (!state->IsWysiwyg()) return;
        WysiwygView::EnsureDoc(state);
        WysiwygView::Mutate(state, W::DeleteTableRow(&state->W.Doc));
    }

    void InsertTableColumn(State* state, bool after)
    {
        S_FAIL_IF(!state);
        if (!state->IsWysiwyg()) return;
        WysiwygView::EnsureDoc(state);
        WysiwygView::Mutate(state, W::InsertTableColumn(&state->W.Doc, after));
    }

    void DeleteTableColumn(State* state)
    {
        S_FAIL_IF(!state);
        if (!state->IsWysiwyg()) return;
        WysiwygView::EnsureDoc(state);
        WysiwygView::Mutate(state, W::DeleteTableColumn(&state->W.Doc));
    }

    void SetTableColumnAlign(State* state, TableAlign align)
    {
        S_FAIL_IF(!state);
        if (!state->IsWysiwyg()) return;
        WysiwygView::EnsureDoc(state);
        W::Align a = W::Align::None;
        switch (align)
        {
        case TableAlign::None: a = W::Align::None; break;
        case TableAlign::Left: a = W::Align::Left; break;
        case TableAlign::Center: a = W::Align::Center; break;
        case TableAlign::Right: a = W::Align::Right; break;
        }
        WysiwygView::Mutate(state, W::SetTableColumnAlign(&state->W.Doc, a), false);
    }

    void EditLink(State* state)
    {
        S_FAIL_IF(!state);
        if (!state->IsWysiwyg()) return;
        WysiwygView::OpenLinkPopover(state);
    }

    void EditImage(State* state)
    {
        S_FAIL_IF(!state);
        if (!state->IsWysiwyg()) return;
        WysiwygView::EnsureDoc(state);
        u32 blockIdx = UINT32_MAX;
        if (state->W.Doc.Sel.Focus.Block < state->W.Doc.Blocks.Count
            && state->W.Doc.Blocks.Data[state->W.Doc.Sel.Focus.Block].Kind == W::NodeKind::Image)
            blockIdx = state->W.Doc.Sel.Focus.Block;
        WysiwygView::OpenImagePopover(state, blockIdx);
    }

    void Undo(State* state)
    {
        S_FAIL_IF(!state);
        if (state->IsWysiwyg())
        {
            if (state->W.Ready) WysiwygView::Mutate(state, W::Undo(&state->W.Doc));
            return;
        }
        if (state->IsSource() && state->Editor) TextCore::Undo(state->Shown());
    }

    void Redo(State* state)
    {
        S_FAIL_IF(!state);
        if (state->IsWysiwyg())
        {
            if (state->W.Ready) WysiwygView::Mutate(state, W::Redo(&state->W.Doc));
            return;
        }
        if (state->IsSource() && state->Editor) TextCore::Redo(state->Shown());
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
        state->Highlights = options._Highlights;
        state->HighlightsUserData = options._HighlightsUserData;
        state->CodeHighlights = options._CodeHighlights;
        state->CodeHighlightsUserData = options._CodeHighlightsUserData;
        SwitchMode(state, options._Mode);

        if (state->IsWysiwyg())
        {
            state->Images = options._Images;
            state->ImagesUserData = options._ImagesUserData;
            state->CodeHeader = options._CodeHeaders ? CodeHeaderHeight() : 0;
            return WysiwygView::BuildWysiwyg(id, state, options);
        }

        if (state->ActiveMode == Mode::ReadOnly) Sync::Wake(state);
        Sync::SetImages(state, options._Images, options._ImagesUserData);
        Sync::SetCodeHeader(state, options._CodeHeaders && state->ActiveMode == Mode::ReadOnly ? CodeHeaderHeight() : 0);
        if (state->IsSource()) return BuildSource(id, state, options);
        Sync::Update(state);

        const bool disabled = options.Behavior.Disabled.Or(false);
        ElementOptions resolved = options.WithDefaults(ElementOptions{}.Width(SizeFill()).LineHeight(1.5f));
        Internal::ApplyTextInteractionBehavior(&resolved.Behavior, !disabled);
        const ElementID previousID = state->Reader;
        const Element* previous = GetElement(previousID);
        const bool wasLaidOut = previous && previous->State.LastFrameUsed + 1 == GetCurrentFrame();
        Element& element = MakeElement<Result>(id, resolved);
        state->Reader = element.ID;
        state->ReaderLaidOut = wasLaidOut && previousID == element.ID;
        state->CopyMarkdown = options._CopyMarkdown;
        element.Style.RenderBackground = RenderMarkdown;
        element.Measure = MeasureMarkdown;
        element.ContentMinHeightIsNatural = 1;

        Result::Data& data = element.DataAs<Result>();
        data.View = state;

        Internal::InitRetainedText(&data.Text, state->Display, resolved, IsComponentPart(id) ? nullptr : &GetInheritedStyle());
        Sync::SetFonts(state, data.Text.Font, options._CodeFontSize);
        state->TextColor = data.Text.TextColor;

        FlushPendingScroll(state);

        if (state->CodeHeader)
        {
            BeginParent(&element);
            BuildCopyButtons(element, &data, disabled);
            EndParent();
        }

        state->FocusRequested = state->FocusRequested && !disabled && !SetKeyboardFocus(element.ID);
        Result result = MakeResult<Result>(ResultFromElement(&element));
        if (disabled)
        {
            state->Selection = {};
            state->Hovered = {};
        }
        if (disabled || result.KeyboardFocus == KeyboardFocusState::None) state->FocusedLink = {};
        if (disabled) return result;

        const Opt<u32> pressed = ProcessPointer(element, &data, result);
        const Opt<u32> submitted = ProcessKeys(state, result);
        if (!options.Style.Cursor) Internal::SetElementCursor(element, state->Hovered ? Cursor::Hand : Cursor::IBeam);
        FillUrls(state, pressed ? pressed : submitted, &result);
        result.SelectionStart = state->Selection.Low();
        result.SelectionEnd = state->Selection.High();
        return result;
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        State* state = data.View;
        const bool wysiwyg = state && state->IsWysiwyg();
        const bool source = state && state->IsSource();
        const SChar* modeName = wysiwyg ? S("wysiwyg") : (source ? S("source") : S("readOnly"));
        const TextEditor::TextView md = state ? Text(state) : TextEditor::TextView{ S(""), 0 };
        const SChar* mdStr = md.Data ? md.Data : S("");

        u32 blockCount = 0;
        u32 caret = 0;
        bool hasSel = false;
        u32 selStart = 0;
        u32 selEnd = 0;
        const SChar* hoveredLink = nullptr;
        const SChar* hoveredImage = nullptr;
        const SChar* focusedLink = nullptr;

        if (wysiwyg)
        {
            blockCount = state->W.Ready ? state->W.Doc.Blocks.Count : 0;
            u32 a = 0;
            u32 f = 0;
            WysiwygView::SelectionOffsets(state, &a, &f);
            caret = f;
            hasSel = a != f;
            selStart = min(a, f);
            selEnd = max(a, f);
            hoveredLink = state->W.HoveredLink;
            hoveredImage = state->W.HoveredImage;
        }
        else if (state)
        {
            hasSel = !state->Selection.IsEmpty();
            selStart = state->Selection.Low();
            selEnd = state->Selection.High();
            const Links::HitUrl hovered = Links::UrlsOf(state, state->Hovered, arena);
            hoveredLink = hovered.Link;
            hoveredImage = hovered.Image;
            focusedLink = Links::UrlsOf(state, state->FocusedLink, arena).Link;
        }

        Json::Value value = Json::MakeObject(arena, 12);
        Json::ObjectSet(arena, &value, S("mode"), Json::MakeString(arena, modeName));
        Json::ObjectSet(arena, &value, S("readOnly"), Json::MakeBool(!wysiwyg && !source));
        Json::ObjectSet(arena, &value, S("value"), Json::MakeString(arena, mdStr));
        Json::ObjectSet(arena, &value, S("text"), Json::MakeString(arena, mdStr));
        Json::ObjectSet(arena, &value, S("lineCount"), Json::MakeNumber(data.LineCount));
        Json::ObjectSet(arena, &value, S("blockCount"), Json::MakeNumber(blockCount));
        Json::ObjectSet(arena, &value, S("caret"), Json::MakeNumber(caret));
        Json::ObjectSet(arena, &value, S("selectionStart"), hasSel ? Json::MakeNumber(selStart) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("selectionEnd"), hasSel ? Json::MakeNumber(selEnd) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("hoveredLink"), hoveredLink ? Json::MakeString(arena, hoveredLink) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("hoveredImage"), hoveredImage ? Json::MakeString(arena, hoveredImage) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("focusedLink"), focusedLink ? Json::MakeString(arena, focusedLink) : Json::MakeNull());
        return value;
    }
}
