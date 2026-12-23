#include "loopui/pch.h"
#include "loopui/ui/components/internal/markdown_core.h"
#include "loopui/core/perf_internal.h"

namespace UI::MarkdownCore
{
    namespace
    {
        bool IsBlank(SChar c) { return c == u' ' || c == u'\t' || c == u'\r'; }

        bool IsSpace(SChar c)
        {
            return SChar_IsSpaceAscii(c) || c == 0xA0 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x205F || c == 0x3000;
        }

        bool IsAsciiPunctuation(SChar c)
        {
            return (c >= u'!' && c <= u'/') || (c >= u':' && c <= u'@') || (c >= u'[' && c <= u'`') || (c >= u'{' && c <= u'~');
        }

        bool IsPunctuation(SChar c)
        {
            return IsAsciiPunctuation(c) || (c >= 0xA1 && c <= 0xBF && c != 0xAA && c != 0xB5 && c != 0xBA) || (c >= 0x2010 && c <= 0x205E)
                || (c >= 0x20A0 && c <= 0x2BFF) || (c >= 0x3001 && c <= 0x3011) || (c >= 0xFF01 && c <= 0xFF0F);
        }

        u32 RunLength(const SChar* text, u32 at, u32 end)
        {
            u32 next = at;
            while (next < end && text[next] == text[at]) ++next;
            return next - at;
        }

        bool IsEscaped(const SChar* text, u32 begin, u32 at)
        {
            u32 slashes = 0;
            while (at > begin && text[at - 1] == u'\\')
            {
                --at;
                ++slashes;
            }
            return slashes % 2;
        }

        Opt<u64> LabelHash(const SChar* text, u32 start, u32 end)
        {
            constexpr u32 c_longest = 999;
            if (end - start > c_longest) return {};
            u64 hash = c_hash64Offset;
            bool any = false;
            bool space = false;
            for (u32 i = start; i < end; ++i)
            {
                if (IsSpace(text[i]))
                {
                    space = any;
                    continue;
                }
                const SChar pair[] = { u' ', SChar_ToLowerAscii(text[i]) };
                hash = space ? Hash64Chars(pair, 2, hash) : Hash64Chars(pair + 1, 1, hash);
                space = false;
                any = true;
            }
            if (!any) return {};
            return hash;
        }

        struct LinkTarget
        {
            u32 UrlStart = 0;
            u32 UrlEnd = 0;
            u32 End = 0;
        };

        bool ParseTarget(const SChar* text, u32 at, u32 end, LinkTarget* target)
        {
            constexpr u32 c_deepestParenthesis = 32;
            const auto skipSpace = [&](u32 from)
            {
                while (from < end && SChar_IsSpaceAscii(text[from])) ++from;
                return from;
            };
            at = skipSpace(at);
            if (at < end && text[at] == u'<')
            {
                target->UrlStart = ++at;
                while (at < end && text[at] != u'>' && text[at] != u'<' && text[at] != u'\n') at += text[at] == u'\\' && at + 1 < end ? 2 : 1;
                if (at >= end || text[at] != u'>') return false;
                target->UrlEnd = at++;
            }
            else
            {
                target->UrlStart = at;
                u32 depth = 0;
                for (; at < end && text[at] > u' '; ++at)
                {
                    if (text[at] == u'\\' && at + 1 < end && IsAsciiPunctuation(text[at + 1])) ++at;
                    else if (text[at] == u'(' && ++depth > c_deepestParenthesis) return false;
                    else if (text[at] == u')' && !depth--) break;
                }
                target->UrlEnd = at;
            }
            target->End = at;

            const u32 title = skipSpace(at);
            if (title == at || title >= end) return true;
            const SChar open = text[title];
            if (open != u'"' && open != u'\'' && open != u'(') return true;
            const SChar close = open == u'(' ? u')' : open;
            u32 last = title + 1;
            while (last < end && text[last] != close && !(open == u'(' && text[last] == u'(')) last += text[last] == u'\\' && last + 1 < end ? 2 : 1;
            if (last < end && text[last] == close) target->End = last + 1;
            return true;
        }

        namespace Blocks
        {
            struct Cursor
            {
                const SChar* Text = nullptr;
                u32 Length = 0;
                u32 Position = 0;
                u32 Column = 0;

                bool AtEnd() const { return Position >= Length; }
                SChar Peek(u32 ahead = 0) const { return Position + ahead < Length ? Text[Position + ahead] : (SChar)0; }

                u32 Indent() const
                {
                    u32 column = Column;
                    for (u32 at = Position; at < Length && IsBlank(Text[at]); ++at) column += Text[at] == u'\t' ? 4 - column % 4 : 1;
                    return column - Column;
                }

                bool IsBlankAhead() const
                {
                    u32 at = Position;
                    while (at < Length && IsBlank(Text[at])) ++at;
                    return at == Length;
                }

                void Advance(u32 count)
                {
                    Position += count;
                    Column += count;
                }

                void SkipIndent(u32 columns)
                {
                    while (columns && Position < Length && IsBlank(Text[Position]))
                    {
                        const u32 width = Text[Position] == u'\t' ? 4 - Column % 4 : 1;
                        const u32 used = min(width, columns);
                        Column += used;
                        columns -= used;
                        if (used == width) ++Position;
                    }
                }
            };

            bool IsParagraphText(const Line& line)
            {
                return line.Kind == BlockKind::Paragraph || line.Kind == BlockKind::TableHeader || (line.Kind == BlockKind::Heading && line.Setext);
            }

            bool IsOpenFence(const Line& line)
            {
                return line.Kind == BlockKind::FenceOpen || (line.Kind == BlockKind::Code && line.Fenced);
            }

            bool IsOpenTable(const Line& line) { return line.Kind == BlockKind::TableDelimiter || line.Kind == BlockKind::TableRow; }

            bool SameState(const Line& a, const Line& b)
            {
                if (a.Depth != b.Depth || a.EmptyItem != b.EmptyItem || IsOpenFence(a) != IsOpenFence(b) || IsOpenTable(a) != IsOpenTable(b)) return false;
                if (IsParagraphText(a) || IsParagraphText(b) || (a.Kind == BlockKind::Code) != (b.Kind == BlockKind::Code)) return false;
                if (IsOpenFence(a) && (a.FenceChar != b.FenceChar || a.Level != b.Level || a.FenceIndent != b.FenceIndent)) return false;
                for (u32 i = 0; i < a.Depth; ++i)
                    if (a.Containers[i] != b.Containers[i]) return false;
                return true;
            }

            u32 MatchContainers(const Line& before, Cursor* cursor)
            {
                for (u32 i = 0; i < before.Depth; ++i)
                {
                    const Container& container = before.Containers[i];
                    const bool blank = cursor->IsBlankAhead();
                    if (container.Kind == ContainerKind::Quote)
                    {
                        const u32 indent = cursor->Indent();
                        Cursor quote = *cursor;
                        quote.SkipIndent(indent);
                        if (indent > 3 || quote.Peek() != u'>') return i;
                        quote.Advance(1);
                        quote.SkipIndent(1);
                        *cursor = quote;
                    }
                    else if (blank)
                    {
                        if (before.EmptyItem && i + 1 == before.Depth) return i;
                    }
                    else if (cursor->Indent() >= container.Indent) cursor->SkipIndent(container.Indent);
                    else return i;
                }
                return before.Depth;
            }

            bool OpenListItem(Cursor* cursor, bool interruptsParagraph, Container* container)
            {
                constexpr u32 c_longestNumber = 7;
                Cursor marker = *cursor;
                const u32 indent = marker.Indent();
                marker.SkipIndent(indent);
                Container item = { .Kind = ContainerKind::Bullet };
                u32 width = 1;
                if (SChar_IsDigitAscii(marker.Peek()))
                {
                    u32 number = 0;
                    u32 digits = 0;
                    while (SChar_IsDigitAscii(marker.Peek(digits)) && digits <= c_longestNumber) number = number * 10 + (marker.Peek(digits++) - u'0');
                    const SChar end = marker.Peek(digits);
                    if (digits > c_longestNumber || (end != u'.' && end != u')') || (interruptsParagraph && number != 1)) return false;
                    item = { .Kind = ContainerKind::Ordered, .Parenthesis = end == u')', .Number = number };
                    width = digits + 1;
                }
                else if (marker.Peek() != u'-' && marker.Peek() != u'+' && marker.Peek() != u'*') return false;

                marker.Advance(width);
                const bool blank = marker.IsBlankAhead();
                if (blank ? interruptsParagraph && marker.Peek() != u' ' : !IsBlank(marker.Peek())) return false;
                const u32 spaces = marker.Indent();
                const u32 padding = blank || spaces > 4 ? 1 : spaces;
                marker.SkipIndent(padding);
                item.Indent = indent + width + padding;
                *container = item;
                *cursor = marker;
                return true;
            }

            bool IsRule(const Cursor& cursor)
            {
                const SChar mark = cursor.Peek();
                if (mark != u'-' && mark != u'_' && mark != u'*') return false;
                u32 count = 0;
                for (u32 i = cursor.Position; i < cursor.Length; ++i)
                {
                    if (cursor.Text[i] == mark) ++count;
                    else if (!IsBlank(cursor.Text[i])) return false;
                }
                return count >= 3;
            }

            bool IsUnderline(const Cursor& cursor)
            {
                const SChar mark = cursor.Peek();
                if (mark != u'-' && mark != u'=') return false;
                const u32 length = RunLength(cursor.Text, cursor.Position, cursor.Length);
                Cursor rest = cursor;
                rest.Advance(length);
                const bool emptyItem = mark == u'-' && length == 1 && rest.Peek() == u' ';
                return rest.IsBlankAhead() && !emptyItem;
            }

            template <typename Visit> u32 ForEachCell(const SChar* text, u32 start, u32 end, Visit&& visit)
            {
                while (start < end && IsBlank(text[start])) ++start;
                while (end > start && IsBlank(text[end - 1])) --end;
                if (start < end && text[start] == u'|') ++start;
                if (end > start && text[end - 1] == u'|' && !IsEscaped(text, start, end - 1)) --end;
                u32 count = 0;
                for (u32 at = start, first = start; at <= end; ++at)
                {
                    if (at < end && (text[at] != u'|' || IsEscaped(text, start, at))) continue;
                    u32 last = at;
                    while (first < last && IsBlank(text[first])) ++first;
                    while (last > first && IsBlank(text[last - 1])) --last;
                    visit(count++, first, last);
                    first = at + 1;
                }
                return count;
            }

            u32 DelimiterColumns(const Cursor& cursor)
            {
                bool bar = false;
                for (u32 i = cursor.Position; i < cursor.Length; ++i)
                {
                    const SChar c = cursor.Text[i];
                    if (c != u'|' && c != u'-' && c != u':' && !IsBlank(c)) return 0;
                    bar = bar || c == u'|';
                }
                if (!bar) return 0;
                bool valid = true;
                const u32 columns = ForEachCell(cursor.Text, cursor.Position, cursor.Length, [&](u32, u32 start, u32 end)
                {
                    if (start < end && cursor.Text[start] == u':') ++start;
                    if (start < end && cursor.Text[end - 1] == u':') --end;
                    valid = valid && start < end && RunLength(cursor.Text, start, end) == end - start && cursor.Text[start] == u'-';
                });
                return valid && columns <= MaxColumns ? columns : 0;
            }

            Opt<u32> DefinitionLabelEnd(const SChar* text, u32 start, u32 end)
            {
                if (start >= end || text[start] != u'[') return {};
                u32 close = start + 1;
                while (close < end && text[close] != u']' && text[close] != u'[') close += text[close] == u'\\' ? 2 : 1;
                if (close + 1 >= end || text[close] != u']' || text[close + 1] != u':' || !LabelHash(text, start + 1, close)) return {};
                LinkTarget target = {};
                if (!ParseTarget(text, close + 2, end, &target) || target.UrlStart == target.UrlEnd) return {};
                for (u32 i = target.End; i < end; ++i)
                    if (!IsBlank(text[i])) return {};
                return close;
            }

            void SetEmpty(Line* line, BlockKind kind)
            {
                line->Kind = kind;
                line->PrefixEnd = line->TextStart = line->TextEnd = line->Length;
            }

            void SetText(Line* line, const Cursor& cursor)
            {
                line->TextStart = min(cursor.Position, cursor.Length);
                line->TextEnd = line->Length;
                while (line->TextEnd > line->TextStart && IsBlank(cursor.Text[line->TextEnd - 1])) --line->TextEnd;
            }

            bool OpenHeading(Line* line, Cursor cursor)
            {
                if (cursor.Peek() != u'#') return false;
                const u32 level = RunLength(cursor.Text, cursor.Position, cursor.Length);
                cursor.Advance(level);
                if (level > 6 || (!cursor.AtEnd() && !IsBlank(cursor.Peek()))) return false;
                cursor.SkipIndent(cursor.Indent());
                line->Kind = BlockKind::Heading;
                line->Level = (u8)level;
                SetText(line, cursor);
                u32 end = line->TextEnd;
                while (end > line->TextStart && cursor.Text[end - 1] == u'#') --end;
                if (end == line->TextStart || IsBlank(cursor.Text[end - 1]))
                {
                    while (end > line->TextStart && IsBlank(cursor.Text[end - 1])) --end;
                    line->TextEnd = end;
                }
                return true;
            }

            bool OpenFence(Line* line, Cursor cursor, u32 indent)
            {
                const SChar mark = cursor.Peek();
                if (mark != u'`' && mark != u'~') return false;
                const u32 length = RunLength(cursor.Text, cursor.Position, cursor.Length);
                if (length < 3) return false;
                cursor.Advance(length);
                for (u32 i = cursor.Position; mark == u'`' && i < cursor.Length; ++i)
                    if (cursor.Text[i] == u'`') return false;
                cursor.SkipIndent(cursor.Indent());
                line->Kind = BlockKind::FenceOpen;
                line->Level = (u8)min(length, 255u);
                line->FenceChar = mark;
                line->FenceIndent = (u8)indent;
                SetText(line, cursor);
                return true;
            }

            void ReadFenced(const Line& before, Line* line, Cursor cursor, bool unfinished)
            {
                const u32 indent = cursor.Indent();
                Cursor mark = cursor;
                mark.SkipIndent(indent);
                const u32 run = mark.Peek() == before.FenceChar ? RunLength(mark.Text, mark.Position, mark.Length) : 0;
                line->Continues = true;
                line->FenceChar = before.FenceChar;
                line->FenceIndent = before.FenceIndent;
                line->Level = before.Level;
                mark.Advance(run);
                const bool onlyMarks = run && indent < 4 && mark.IsBlankAhead();
                if (onlyMarks && run >= before.Level) return SetEmpty(line, BlockKind::FenceClose);
                if (onlyMarks && unfinished) return SetEmpty(line, BlockKind::Pending);
                cursor.SkipIndent(before.FenceIndent);
                line->Kind = BlockKind::Code;
                line->Fenced = true;
                line->PrefixEnd = line->TextStart = cursor.Position;
                line->TextEnd = line->Length;
            }

            void ReadTask(Line* line, Cursor* cursor)
            {
                const SChar mark = cursor->Peek(1);
                if (cursor->Peek() != u'[' || cursor->Peek(2) != u']' || !IsBlank(cursor->Peek(3))) return;
                if (mark != u' ' && SChar_ToLowerAscii(mark) != u'x') return;
                line->Task = true;
                line->Checked = mark != u' ';
                cursor->Advance(4);
            }

            bool IsUndecided(const Cursor& cursor)
            {
                if (cursor.IsBlankAhead()) return false;
                u32 at = cursor.Position;
                while (at < cursor.Length && SChar_IsDigitAscii(cursor.Text[at])) ++at;
                if (at > cursor.Position) return at == cursor.Length || (at + 1 == cursor.Length && (cursor.Text[at] == u'.' || cursor.Text[at] == u')'));
                for (; at < cursor.Length; ++at)
                {
                    switch (cursor.Text[at])
                    {
                    case u'-': case u'=': case u'|': case u':': case u'*': case u'_': case u'#': case u'`': case u'~': case u'+': continue;
                    default: if (!IsBlank(cursor.Text[at])) return false;
                    }
                }
                return true;
            }

            void ReadLine(SArray<Line>* lines, const Line& before, const SChar* text, u32 start, u32 end, bool unfinished)
            {
                const u32 index = lines->Count;
                Line& line = *SArray_Push(lines, { .Start = start, .Length = end - start });
                Cursor cursor = { .Text = text + start, .Length = end - start };
                const u32 matched = MatchContainers(before, &cursor);
                const bool all = matched == before.Depth;
                const auto keepContainers = [&](u32 count)
                {
                    memcpy(line.Containers, before.Containers, sizeof(Container) * count);
                    line.Depth = line.FirstOpened = (u8)count;
                };
                keepContainers(matched);
                if (all && IsOpenFence(before)) return ReadFenced(before, &line, cursor, unfinished);

                const bool paragraphOpen = before.Kind == BlockKind::Paragraph;
                const auto finish = [&](BlockKind kind)
                {
                    line.Kind = kind;
                    SetText(&line, cursor);
                };
                bool opened = false;
                while (!cursor.IsBlankAhead())
                {
                    const u32 indent = cursor.Indent();
                    const bool interrupts = paragraphOpen && !opened;
                    if (indent >= 4)
                    {
                        if (interrupts) break;
                        cursor.SkipIndent(4);
                        line.PrefixEnd = cursor.Position;
                        line.Kind = BlockKind::Code;
                        line.Continues = all && !opened && before.Kind == BlockKind::Code;
                        line.TextStart = cursor.Position;
                        line.TextEnd = line.Length;
                        return;
                    }
                    Cursor mark = cursor;
                    mark.SkipIndent(indent);
                    line.PrefixEnd = mark.Position;
                    if (unfinished && IsUndecided(mark)) return SetEmpty(&line, BlockKind::Pending);
                    if (mark.Peek() == u'>' && line.Depth < MaxDepth)
                    {
                        mark.Advance(1);
                        mark.SkipIndent(1);
                        line.Containers[line.Depth++] = { .Kind = ContainerKind::Quote };
                        cursor = mark;
                        opened = true;
                        continue;
                    }
                    if (OpenHeading(&line, mark) || OpenFence(&line, mark, indent)) return;
                    if (interrupts && all)
                    {
                        Line* previous = lines->Data + index - 1;
                        const u32 columns = DelimiterColumns(mark);
                        if (columns && ForEachCell(text, previous->Start + previous->TextStart, previous->Start + previous->TextEnd, [](u32, u32, u32) {}) == columns)
                        {
                            previous->Kind = BlockKind::TableHeader;
                            previous->Level = line.Level = (u8)columns;
                            previous->Continues = false;
                            line.Continues = true;
                            cursor = mark;
                            return finish(BlockKind::TableDelimiter);
                        }
                        if (IsUnderline(mark))
                        {
                            line.Level = mark.Peek() == u'=' ? 1 : 2;
                            line.Continues = true;
                            for (;; --previous)
                            {
                                previous->Kind = BlockKind::Heading;
                                previous->Level = line.Level;
                                previous->Setext = true;
                                if (!previous->Continues) break;
                            }
                            cursor = mark;
                            return finish(BlockKind::SetextUnderline);
                        }
                    }
                    if (IsRule(mark))
                    {
                        cursor = mark;
                        return finish(BlockKind::Rule);
                    }
                    Container item = {};
                    if (line.Depth == MaxDepth || !OpenListItem(&cursor, interrupts && all, &item)) break;
                    if (!opened && matched < before.Depth)
                    {
                        const Container& sibling = before.Containers[matched];
                        if (sibling.Kind == item.Kind && sibling.Kind == ContainerKind::Ordered && sibling.Parenthesis == item.Parenthesis)
                            item.Number = sibling.Number + 1;
                    }
                    line.Containers[line.Depth++] = item;
                    line.EmptyItem = cursor.IsBlankAhead();
                    opened = true;
                }

                if (cursor.IsBlankAhead()) return SetEmpty(&line, BlockKind::Blank);
                cursor.SkipIndent(cursor.Indent());
                line.PrefixEnd = cursor.Position;
                if (paragraphOpen && !opened)
                {
                    keepContainers(before.Depth);
                    line.Continues = true;
                    return finish(BlockKind::Paragraph);
                }
                if (all && !opened && IsOpenTable(before))
                {
                    line.Continues = true;
                    return finish(BlockKind::TableRow);
                }
                if (opened && line.Containers[line.Depth - 1].Kind != ContainerKind::Quote) ReadTask(&line, &cursor);
                finish(!line.Task && DefinitionLabelEnd(cursor.Text, cursor.Position, cursor.Length) ? BlockKind::Definition : BlockKind::Paragraph);
            }

            void MarkLong(SArray<Line>* lines, u32 end)
            {
                u32 first = end;
                while (first && lines->Data[first - 1].Continues && IsParagraphText(lines->Data[first - 1])) --first;
                if (first) --first;
                if (end - first <= MaxInlineLines || !IsParagraphText(lines->Data[first])) return;
                for (u32 i = first; i < end; ++i) lines->Data[i].Long = true;
            }

            bool EndsInHardBreak(const SChar* text, const Line& line)
            {
                if (line.Kind != BlockKind::Paragraph) return false;
                const u32 end = line.Start + line.TextEnd;
                const bool spaces = line.TextEnd + 2 <= line.Length && text[end] == u' ' && text[end + 1] == u' ';
                return spaces || (line.TextEnd == line.Length && IsEscaped(text, line.Start + line.TextStart, end));
            }

            bool HasBracket(const SChar* text, const Line& line)
            {
                if (line.Kind == BlockKind::Code) return false;
                for (u32 i = line.TextStart; i < line.TextEnd; ++i)
                    if (text[line.Start + i] == u'[') return true;
                return false;
            }
        }
    }

    void Release(Document* document)
    {
        SArray_ReleaseOwned(&document->Lines);
        SArray_ReleaseOwned(&document->Definitions);
        if (document->InlineArena) SArena_Release(document->InlineArena);
        *document = {};
    }

    u32 LineAt(const Document& document, u32 offset)
    {
        u32 low = 0;
        u32 high = document.Lines.Count;
        while (low + 1 < high)
        {
            const u32 mid = low + (high - low) / 2;
            if (document.Lines.Data[mid].Start > offset) high = mid;
            else low = mid;
        }
        return low;
    }

    LineRange ParagraphOf(const Document& document, u32 line)
    {
        const Line* lines = document.Lines.Data;
        LineRange paragraph = { line, line + 1 };
        if (lines[line].Long || !Blocks::IsParagraphText(lines[line])) return paragraph;
        while (lines[paragraph.First].Continues) --paragraph.First;
        while (paragraph.End < document.Lines.Count && lines[paragraph.End].Continues && Blocks::IsParagraphText(lines[paragraph.End])) ++paragraph.End;
        return paragraph;
    }

    u32 SplitCells(const SChar* text, const Line& line, TextRange (&cells)[MaxColumns])
    {
        const u32 count = Blocks::ForEachCell(text, line.Start + line.TextStart, line.Start + line.TextEnd, [&](u32 index, u32 start, u32 end)
        {
            if (index < MaxColumns) cells[index] = { start, end };
        });
        return min(count, MaxColumns);
    }

    namespace
    {
        namespace Definitions
        {
            u32 LabelEnd(const SChar* text, const Line& line)
            {
                return Blocks::DefinitionLabelEnd(text, line.Start + line.TextStart, line.Start + line.TextEnd).Or(line.Start);
            }

            bool Collect(Document* document, const SChar* text)
            {
                auto& definitions = document->Definitions;
                if (!definitions.Data) definitions = SArray_MakeOwned<Definition>(16, "markdown definitions");
                SArray_Clear(&definitions);
                u64 hash = 0;
                for (u32 i = 0; i < document->Lines.Count; ++i)
                {
                    const Line& line = document->Lines.Data[i];
                    if (line.Kind != BlockKind::Definition) continue;
                    hash = Hash64Chars(text + line.Start, line.Length, hash ? hash : c_hash64Offset);
                    const Opt<u64> label = LabelHash(text, line.Start + line.TextStart + 1, LabelEnd(text, line));
                    if (label) SArray_Push(&definitions, { label.Value, i });
                }
                SArray_Sort(definitions.Data, definitions.Count, [](const Definition& a, const Definition& b)
                {
                    return a.Label != b.Label ? a.Label < b.Label : a.Line < b.Line;
                });
                const bool changed = hash != document->DefinitionsHash;
                document->DefinitionsHash = hash;
                return changed;
            }

            bool Find(const Document& document, const SChar* text, u64 label, LinkTarget* target)
            {
                const auto& definitions = document.Definitions;
                u32 low = 0;
                u32 high = definitions.Count;
                while (low < high)
                {
                    const u32 mid = low + (high - low) / 2;
                    if (definitions.Data[mid].Label < label) low = mid + 1;
                    else high = mid;
                }
                if (low == definitions.Count || definitions.Data[low].Label != label) return false;
                const Line& line = document.Lines.Data[definitions.Data[low].Line];
                return ParseTarget(text, LabelEnd(text, line) + 2, line.Start + line.TextEnd, target);
            }
        }
    }

    LineRange Update(Document* document, const SChar* text, u32 length, Edit edit, bool streaming)
    {
        auto& lines = document->Lines;
        if (!lines.Data) lines = SArray_MakeOwned<Line>(64, "markdown lines");
        document->Inlines = {};

        const u32 oldCount = lines.Count;
        const u32 editLine = oldCount ? LineAt(*document, edit.Start) : 0;
        const u32 editEnd = oldCount ? LineAt(*document, edit.Start + edit.OldLength) + 1 : 0;
        const u32 shift = edit.NewLength - edit.OldLength;
        u32 first = editLine;
        while (first && Blocks::IsParagraphText(lines.Data[first - 1])) --first;

        const bool largeEdit = edit.NewLength > 8192;
        const SArenaTemp scratch = largeEdit ? SArenaTemp{} : SArena_BeginScratch();
        SArray<Line> fresh = largeEdit
            ? SArray_MakeOwned<Line>(max(64u, edit.NewLength / 32), "markdown parse")
            : SArray_Make<Line>(scratch.Arena, 64);
        u32 resume = editEnd;
        u32 start = oldCount ? lines.Data[first].Start : 0;
        for (;;)
        {
            u32 end = start;
            while (end < length && text[end] != u'\n') ++end;
            const Line before = fresh.Count ? *SArray_Last(&fresh) : first ? lines.Data[first - 1] : Line{};
            Blocks::ReadLine(&fresh, before, text, start, end, streaming && end == length);
            Line& line = *SArray_Last(&fresh);
            line.HasBracket = Blocks::HasBracket(text, line);
            line.HardBreak = Blocks::EndsInHardBreak(text, line);
            if (!line.Continues) Blocks::MarkLong(&fresh, fresh.Count - 1);
            if (end == length)
            {
                resume = oldCount;
                break;
            }
            start = end + 1;
            while (resume < oldCount && lines.Data[resume].Start + shift < start) ++resume;
            if (resume == oldCount || lines.Data[resume].Start + shift != start) continue;
            if (Blocks::SameState(*SArray_Last(&fresh), lines.Data[resume - 1])) break;
        }
        Blocks::MarkLong(&fresh, fresh.Count);
        Perf::Count(Perf::Counter::MarkdownLines, fresh.Count);

        const auto same = [](Line line, const Line& old, u32 offset)
        {
            line.Start -= offset;
            return line == old;
        };
        const u32 oldEnd = resume;
        const u32 newEnd = first + fresh.Count;
        LineRange changed = { first, newEnd };
        const bool finished = !streaming && !document->Streaming;
        document->Streaming = streaming;
        while (finished && changed.First < min(editLine, newEnd) && same(fresh.Data[changed.First - first], lines.Data[changed.First], 0)) ++changed.First;
        const u32 minimumEnd = max(changed.First + 1, newEnd - min(newEnd, oldEnd - min(oldEnd, editEnd)));
        while (changed.End > minimumEnd && same(fresh.Data[changed.End - 1 - first], lines.Data[changed.End - 1 + oldEnd - newEnd], shift)) --changed.End;

        if (oldCount)
        {
            changed.First = min(changed.First, ParagraphOf(*document, min(changed.First, oldCount - 1)).First);
            const u32 end = min(changed.End + oldEnd - newEnd, oldCount);
            changed.End = max(changed.End, ParagraphOf(*document, end - 1).End + newEnd - oldEnd);
        }

        bool definitions = document->Definitions.Count != 0;
        for (u32 i = first; i < newEnd && !definitions; ++i) definitions = fresh.Data[i - first].Kind == BlockKind::Definition;

        const u32 trailing = oldCount - oldEnd;
        SArray_Reserve(&lines, newEnd + trailing);
        if (oldEnd != newEnd && trailing) memmove(lines.Data + newEnd, lines.Data + oldEnd, sizeof(Line) * (size_t)trailing);
        memcpy(lines.Data + first, fresh.Data, sizeof(Line) * (size_t)fresh.Count);
        lines.Count = newEnd + trailing;
        if (shift)
            for (u32 i = newEnd; i < lines.Count; ++i) lines.Data[i].Start += shift;
        if (lines.Capacity > 1024 && lines.Count < lines.Capacity / 4) SArray_ShrinkOwned(&lines, lines.Count * 2);
        if (largeEdit) SArray_ReleaseOwned(&fresh);
        else SArena_EndScratch(scratch);

        changed.First = ParagraphOf(*document, changed.First).First;
        changed.End = ParagraphOf(*document, changed.End - 1).End;
        if (definitions && Definitions::Collect(document, text))
        {
            for (u32 i = 0; i < lines.Count; ++i)
            {
                if (!lines.Data[i].HasBracket) continue;
                const LineRange paragraph = ParagraphOf(*document, i);
                changed = { min(changed.First, paragraph.First), max(changed.End, paragraph.End) };
            }
        }
        return changed;
    }

    namespace
    {
        namespace Inlines
        {
            constexpr u32 c_none = UINT32_MAX;

            struct Delimiter
            {
                u32 Position = 0;
                u32 Length = 0;
                u32 OriginalLength = 0;
                u32 Previous = c_none;
                u32 Next = c_none;
                SChar Char = 0;
                bool CanOpen = false;
                bool CanClose = false;
            };

            struct Bracket
            {
                u32 Position = 0;
                u32 LastDelimiter = c_none;
                bool Image = false;
                bool HasInner = false;
            };

            struct NamedEntity
            {
                const SChar* Name;
                SChar Char;
            };
            constexpr NamedEntity c_entities[] = {
                { S("amp"), u'&' }, { S("lt"), u'<' }, { S("gt"), u'>' }, { S("quot"), u'"' }, { S("apos"), u'\'' }, { S("nbsp"), 0xA0 },
                { S("copy"), 0xA9 }, { S("reg"), 0xAE }, { S("trade"), 0x2122 }, { S("hellip"), 0x2026 }, { S("mdash"), 0x2014 },
                { S("ndash"), 0x2013 }, { S("lsquo"), 0x2018 }, { S("rsquo"), 0x2019 }, { S("ldquo"), 0x201C }, { S("rdquo"), 0x201D },
                { S("laquo"), 0xAB }, { S("raquo"), 0xBB }, { S("bull"), 0x2022 }, { S("middot"), 0xB7 }, { S("times"), 0xD7 },
                { S("divide"), 0xF7 }, { S("plusmn"), 0xB1 }, { S("deg"), 0xB0 }, { S("micro"), 0xB5 }, { S("para"), 0xB6 },
                { S("sect"), 0xA7 }, { S("cent"), 0xA2 }, { S("pound"), 0xA3 }, { S("yen"), 0xA5 }, { S("euro"), 0x20AC },
                { S("larr"), 0x2190 }, { S("uarr"), 0x2191 }, { S("rarr"), 0x2192 }, { S("darr"), 0x2193 }, { S("harr"), 0x2194 },
                { S("le"), 0x2264 }, { S("ge"), 0x2265 }, { S("ne"), 0x2260 }, { S("infin"), 0x221E }, { S("check"), 0x2713 },
            };

            struct Parser
            {
                const Document* Doc = nullptr;
                const SChar* Source = nullptr;
                const SChar* Text = nullptr;
                const u32* Map = nullptr;
                u32 Length = 0;
                bool Unfinished = false;
                SArray<Inline> Items = {};
                SArray<Delimiter> Delimiters = {};
                SArray<Bracket> Brackets = {};
                u32 LastDelimiter = c_none;
                u32 InsideLink = 0;
                u64 MissingCodeEnds = 0;

                SChar At(u32 at) const { return at < Length ? Text[at] : (SChar)u'\n'; }

                u32 PushDelimiter(u32 at)
                {
                    const SChar mark = Text[at];
                    const u32 length = MarkdownCore::RunLength(Text, at, Length);
                    const SChar before = at ? Text[at - 1] : (SChar)u'\n';
                    const SChar after = At(at + length);
                    const bool left = !IsSpace(after) && (!IsPunctuation(after) || IsSpace(before) || IsPunctuation(before));
                    const bool right = !IsSpace(before) && (!IsPunctuation(before) || IsSpace(after) || IsPunctuation(after));
                    Delimiter run = { .Position = at, .Length = length, .OriginalLength = length, .Previous = LastDelimiter, .Char = mark };
                    run.CanOpen = left && (mark != u'_' || !right || IsPunctuation(before));
                    run.CanClose = right && (mark != u'_' || !left || IsPunctuation(after));
                    if (mark == u'~' && length > 2) return at + length;
                    if (LastDelimiter != c_none) Delimiters.Data[LastDelimiter].Next = Delimiters.Count;
                    LastDelimiter = Delimiters.Count;
                    SArray_Push(&Delimiters, run);
                    return at + length;
                }

                void Remove(u32 index)
                {
                    const Delimiter& run = Delimiters.Data[index];
                    if (run.Previous != c_none) Delimiters.Data[run.Previous].Next = run.Next;
                    if (run.Next != c_none) Delimiters.Data[run.Next].Previous = run.Previous;
                    else LastDelimiter = run.Previous;
                }

                static InlineKind KindOf(SChar mark, u32 length)
                {
                    return mark == u'~' ? InlineKind::Strike : length == 2 ? InlineKind::Strong : InlineKind::Emphasis;
                }

                static bool Pairs(const Delimiter& open, const Delimiter& close)
                {
                    if (open.Char != close.Char || !open.CanOpen) return false;
                    if (open.Char == u'~') return open.OriginalLength == close.OriginalLength;
                    const bool ambiguous = open.CanClose || close.CanOpen;
                    return !ambiguous || (open.OriginalLength + close.OriginalLength) % 3 || !(open.OriginalLength % 3);
                }

                void CloseEmphasis(u32 bottom, bool keepOpen = false)
                {
                    u32 floors[3][2][3];
                    for (auto& mark : floors)
                        for (auto& canOpen : mark)
                            for (u32& floor : canOpen) floor = bottom == c_none ? 0 : bottom + 1;

                    u32 at = bottom == c_none ? FirstDelimiter() : Delimiters.Data[bottom].Next;
                    while (at != c_none)
                    {
                        Delimiter& close = Delimiters.Data[at];
                        if (!close.CanClose)
                        {
                            at = close.Next;
                            continue;
                        }
                        u32& floor = floors[close.Char == u'*' ? 0 : close.Char == u'_' ? 1 : 2][close.CanOpen][close.OriginalLength % 3];
                        u32 opener = close.Previous;
                        while (opener != c_none && opener >= floor && !Pairs(Delimiters.Data[opener], close)) opener = Delimiters.Data[opener].Previous;
                        if (opener == c_none || opener < floor)
                        {
                            floor = at;
                            const u32 next = close.Next;
                            if (!close.CanOpen) Remove(at);
                            at = next;
                            continue;
                        }

                        Delimiter& open = Delimiters.Data[opener];
                        while (open.Next != at) Remove(open.Next);
                        const u32 used = open.Length >= 2 && close.Length >= 2 ? 2 : 1;
                        open.Length -= used;
                        const u32 textStart = open.Position + open.Length + used;
                        SArray_Push(&Items, { KindOf(open.Char, used), 0, open.Position + open.Length, textStart, close.Position, close.Position + used });
                        close.Position += used;
                        close.Length -= used;
                        if (!open.Length) Remove(opener);
                        if (!close.Length)
                        {
                            const u32 next = close.Next;
                            Remove(at);
                            at = next;
                        }
                    }
                    while (LastDelimiter != bottom && !keepOpen) Remove(LastDelimiter);
                }

                u32 FirstDelimiter() const
                {
                    u32 first = LastDelimiter;
                    while (first != c_none && Delimiters.Data[first].Previous != c_none) first = Delimiters.Data[first].Previous;
                    return first;
                }

                void CloseUnfinished()
                {
                    for (u32 i = LastDelimiter; i != c_none; i = Delimiters.Data[i].Previous)
                    {
                        const Delimiter& run = Delimiters.Data[i];
                        if (!run.CanOpen) continue;
                        for (u32 length = run.Length; length;)
                        {
                            const u32 used = length >= 2 ? 2 : 1;
                            const u32 textStart = run.Position + length;
                            length -= used;
                            SArray_Push(&Items, { KindOf(run.Char, used), 0, run.Position + length, textStart, Length, Length });
                        }
                    }
                }

                u32 ReadCode(u32 at)
                {
                    const u32 length = MarkdownCore::RunLength(Text, at, Length);
                    const u32 textStart = at + length;
                    if (length >= 64) return textStart;
                    u32 close = MissingCodeEnds >> length & 1 ? Length : textStart;
                    while (close < Length)
                    {
                        if (Text[close] != u'`')
                        {
                            ++close;
                            continue;
                        }
                        const u32 run = MarkdownCore::RunLength(Text, close, Length);
                        if (run == length) break;
                        close += run;
                    }
                    if (close == Length)
                    {
                        MissingCodeEnds |= 1ull << length;
                        if (!Unfinished) return textStart;
                    }
                    Inline code = { InlineKind::Code, 0, at, textStart, close, min(close + length, Length) };
                    bool blank = true;
                    for (u32 i = textStart; i < close && blank; ++i) blank = SChar_IsSpaceAscii(Text[i]);
                    if (!blank && close < Length && SChar_IsSpaceAscii(Text[textStart]) && SChar_IsSpaceAscii(Text[close - 1]))
                    {
                        ++code.TextStart;
                        --code.TextEnd;
                    }
                    SArray_Push(&Items, code);
                    return code.End;
                }

                void PushLink(const Bracket& bracket, u32 textEnd, u32 end, u32 urlStart, u32 urlEnd)
                {
                    const u32 textStart = bracket.Position + (bracket.Image ? 2 : 1);
                    if (!bracket.Image)
                    {
                        u32 kept = Items.Count;
                        while (kept && Items.Data[kept - 1].Start >= textStart) --kept;
                        for (u32 i = kept; i < Items.Count; ++i)
                            if (Items.Data[i].Kind != InlineKind::Link) Items.Data[kept++] = Items.Data[i];
                        Items.Count = kept;
                    }
                    SArray_Push(&Items, { bracket.Image ? InlineKind::Image : InlineKind::Link, 0, bracket.Position, textStart, textEnd, end, urlStart, urlEnd });
                    CloseEmphasis(bracket.LastDelimiter);
                    if (!bracket.Image) InsideLink = Brackets.Count;
                }

                u32 CloseBracket(u32 at)
                {
                    if (!Brackets.Count) return at + 1;
                    const Bracket bracket = SArray_Pop(&Brackets);
                    if (Brackets.Count) SArray_Last(&Brackets)->HasInner = true;
                    const bool insideLink = Brackets.Count < InsideLink;
                    InsideLink = min(InsideLink, Brackets.Count);
                    if (insideLink && !bracket.Image) return at + 1;

                    LinkTarget target = {};
                    if (At(at + 1) == u'(')
                    {
                        const bool parsed = ParseTarget(Text, at + 2, Length, &target);
                        u32 end = target.End;
                        while (parsed && end < Length && SChar_IsSpaceAscii(Text[end])) ++end;
                        if (parsed && end < Length && Text[end] == u')')
                        {
                            PushLink(bracket, at, end + 1, Map[target.UrlStart], Map[target.UrlEnd]);
                            return end + 1;
                        }
                        if (Unfinished && (!parsed || end == Length))
                        {
                            PushLink(bracket, at, Length, 0, 0);
                            return Length;
                        }
                    }

                    const u32 textStart = bracket.Position + (bracket.Image ? 2 : 1);
                    u32 labelStart = textStart;
                    u32 labelEnd = at;
                    u32 end = at + 1;
                    if (At(at + 1) == u'[')
                    {
                        u32 close = at + 2;
                        while (close < Length && close - at < 1000 && Text[close] != u']' && Text[close] != u'[') close += Text[close] == u'\\' ? 2 : 1;
                        if (close < Length && Text[close] == u']')
                        {
                            end = close + 1;
                            if (close > at + 2)
                            {
                                labelStart = at + 2;
                                labelEnd = close;
                            }
                        }
                    }
                    if (!Doc->Definitions.Count || (labelStart == textStart && bracket.HasInner)) return at + 1;
                    const Opt<u64> label = LabelHash(Text, labelStart, labelEnd);
                    if (!label || !Definitions::Find(*Doc, Source, label.Value, &target)) return at + 1;
                    PushLink(bracket, at, end, target.UrlStart, target.UrlEnd);
                    return end;
                }

                void PushAutolink(u32 start, u32 textStart, u32 textEnd, u32 end)
                {
                    SArray_Push(&Items, { InlineKind::Link, 0, start, textStart, textEnd, end, Map[textStart], Map[textEnd - 1] + 1 });
                }

                u32 ReadAngle(u32 at)
                {
                    u32 end = at + 1;
                    bool scheme = false;
                    bool address = false;
                    for (; end < Length && Text[end] > u' ' && Text[end] != u'<' && Text[end] != u'>'; ++end)
                    {
                        if (Text[end] == u':' && end > at + 2) scheme = scheme || SChar_IsLetterAscii(Text[at + 1]);
                        if (Text[end] == u'@' && end > at + 1) address = true;
                    }
                    if (At(end) != u'>' || (!scheme && !address)) return at + 1;
                    PushAutolink(at, at + 1, end, end + 1);
                    return end + 1;
                }

                u32 ReadBareUrl(u32 at)
                {
                    if (at && !IsSpace(Text[at - 1]) && Text[at - 1] != u'*' && Text[at - 1] != u'_' && Text[at - 1] != u'~' && Text[at - 1] != u'(') return at;
                    constexpr const SChar* c_starts[] = { S("https://"), S("http://"), S("www.") };
                    u32 host = 0;
                    for (const SChar* start : c_starts)
                    {
                        const u32 length = SStr_Length(start);
                        if (!host && at + length <= Length && SStr_EqualsCountedIgnoreCaseAscii(Text + at, length, start, length)) host = at + length;
                    }
                    if (!host) return at;
                    u32 end = host;
                    i32 parentheses = 0;
                    for (; end < Length && !IsSpace(Text[end]) && Text[end] != u'<'; ++end) parentheses += Text[end] == u'(' ? 1 : Text[end] == u')' ? -1 : 0;
                    for (; end > host; --end)
                    {
                        const SChar last = Text[end - 1];
                        if (last == u')' && parentheses < 0) ++parentheses;
                        else if (last != u'?' && last != u'!' && last != u'.' && last != u',' && last != u':' && last != u';' && last != u'*'
                            && last != u'_' && last != u'~' && last != u'\'' && last != u'"' && last != u']') break;
                    }
                    if (end == host) return at;
                    PushAutolink(at, at, end, end);
                    return end;
                }

                u32 ReadEntity(u32 at)
                {
                    constexpr u32 c_longest = 10;
                    u32 end = at + 1;
                    while (end < Length && end - at < c_longest && (SChar_IsLetterAscii(Text[end]) || SChar_IsDigitAscii(Text[end]) || Text[end] == u'#')) ++end;
                    if (At(end) != u';') return at + 1;
                    u32 value = 0;
                    if (Text[at + 1] == u'#')
                    {
                        const bool hex = SChar_ToLowerAscii(At(at + 2)) == u'x';
                        for (u32 i = at + (hex ? 3 : 2); i < end; ++i)
                        {
                            const SChar digit = SChar_ToLowerAscii(Text[i]);
                            if (!SChar_IsDigitAscii(digit) && !(hex && digit >= u'a' && digit <= u'f')) return at + 1;
                            value = value * (hex ? 16 : 10) + (SChar_IsDigitAscii(digit) ? digit - u'0' : digit - u'a' + 10);
                        }
                        if (value < u' ' || value > UINT16_MAX || SChar_IsHighSurrogate((SChar)value) || SChar_IsLowSurrogate((SChar)value)) return at + 1;
                    }
                    else
                    {
                        for (const NamedEntity& entity : c_entities)
                            if (SStr_EqualsCounted(Text + at + 1, end - at - 1, entity.Name, SStr_Length(entity.Name))) value = entity.Char;
                        if (!value) return at + 1;
                    }
                    SArray_Push(&Items, { InlineKind::Entity, (SChar)value, at, at, end + 1, end + 1 });
                    return end + 1;
                }

                u32 ReadEscape(u32 at)
                {
                    const SChar next = At(at + 1);
                    if (at + 1 < Length && next == u'\n') SArray_Push(&Items, { InlineKind::Escape, 0, at, at + 1, at + 1, at + 1 });
                    else if (IsAsciiPunctuation(next)) SArray_Push(&Items, { InlineKind::Escape, 0, at, at + 1, at + 2, at + 2 });
                    else return at + 1;
                    return at + 2;
                }

                void Run()
                {
                    const u32 end = Length;
                    if (Unfinished)
                        while (Length && (Text[Length - 1] == u'*' || Text[Length - 1] == u'_' || Text[Length - 1] == u'~')) --Length;
                    if (Length < end) SArray_Push(&Items, { InlineKind::Escape, 0, Length, end, end, end });

                    for (u32 at = 0; at < Length;)
                    {
                        switch (Text[at])
                        {
                        case u'\\': at = ReadEscape(at); break;
                        case u'`': at = ReadCode(at); break;
                        case u'*':
                        case u'_':
                        case u'~': at = PushDelimiter(at); break;
                        case u'<': at = ReadAngle(at); break;
                        case u'&': at = ReadEntity(at); break;
                        case u']': at = CloseBracket(at); break;

                        case u'!':
                        case u'[':
                        {
                            const bool image = Text[at] == u'!';
                            if (image && At(at + 1) != u'[')
                            {
                                ++at;
                                break;
                            }
                            SArray_Push(&Brackets, { at, LastDelimiter, image });
                            at += image ? 2 : 1;
                            break;
                        }
                        case u'h':
                        case u'H':
                        case u'w':
                        case u'W': at = max(ReadBareUrl(at), at + 1); break;
                        default: ++at; break;
                        }
                    }
                    CloseEmphasis(c_none, Unfinished);
                    if (Unfinished) CloseUnfinished();
                }
            };

            bool HasInlines(BlockKind kind)
            {
                return kind == BlockKind::Paragraph || kind == BlockKind::Heading || kind == BlockKind::TableHeader || kind == BlockKind::TableRow;
            }
        }
    }

    const InlineBlock& InlinesOf(Document* document, const SChar* text, u32 line)
    {
        InlineBlock& block = document->Inlines;
        if (line >= block.Lines.First && line < block.Lines.End) return block;
        if (!document->InlineArena) document->InlineArena = SArena_Create({ .Name = "markdown inlines" });
        SArena_Reset(document->InlineArena);
        const Line* lines = document->Lines.Data;
        block = { .Lines = ParagraphOf(*document, line) };
        if (!Inlines::HasInlines(lines[line].Kind)) return block;

        const SArenaTemp scratch = SArena_BeginScratch(document->InlineArena);
        u32 capacity = 1;
        for (u32 i = block.Lines.First; i < block.Lines.End; ++i) capacity += lines[i].Length + 1;
        SChar* chars = SArena_PushArrayRaw<SChar>(scratch.Arena, capacity);
        u32* map = SArena_PushArrayRaw<u32>(scratch.Arena, capacity);
        u32 length = 0;
        for (u32 i = block.Lines.First; i < block.Lines.End; ++i)
        {
            if (length)
            {
                map[length] = lines[i - 1].End();
                chars[length++] = u'\n';
            }
            for (u32 at = lines[i].TextStart; at < lines[i].TextEnd; ++at)
            {
                map[length] = lines[i].Start + at;
                chars[length++] = text[lines[i].Start + at];
            }
        }
        map[length] = length ? map[length - 1] + 1 : lines[line].Start + lines[line].TextEnd;

        Inlines::Parser parser = { .Doc = document, .Source = text, .Text = chars, .Map = map, .Length = length };
        const bool lineBreakLast = lines[line].Kind == BlockKind::Paragraph && block.Lines.End + 1 == document->Lines.Count && !lines[block.Lines.End].Length;
        parser.Unfinished = document->Streaming && (block.Lines.End == document->Lines.Count || lineBreakLast);
        parser.Items = SArray_Make<Inline>(document->InlineArena, 16);
        parser.Delimiters = SArray_Make<Inlines::Delimiter>(scratch.Arena, 16);
        parser.Brackets = SArray_Make<Inlines::Bracket>(scratch.Arena, 16);
        parser.Run();

        const auto mapEnd = [&](u32 at) { return at ? map[at - 1] + 1 : map[0]; };
        for (u32 i = 0; i < parser.Items.Count; ++i)
        {
            Inline& item = parser.Items.Data[i];
            const u32 start = map[item.Start];
            item.End = max(start, mapEnd(item.End));
            item.TextEnd = max(start, mapEnd(item.TextEnd));
            item.TextStart = item.TextStart == item.Start ? start : mapEnd(item.TextStart);
            item.Start = start;
        }
        SArray_Sort(parser.Items.Data, parser.Items.Count, [](const Inline& a, const Inline& b)
        {
            return a.Start != b.Start ? a.Start < b.Start : a.End > b.End;
        });
        block.Items = parser.Items.Data;
        block.Count = parser.Items.Count;
        SArena_EndScratch(scratch);
        return block;
    }

    const SChar* UrlOf(const SChar* text, const Inline& link, SArena* arena)
    {
        const SChar* url = text + link.UrlStart;
        const u32 length = link.UrlEnd - link.UrlStart;
        const bool bare = link.UrlStart == link.TextStart;
        const SChar* scheme = S("");
        if (bare)
        {
            constexpr u32 c_wwwLength = 4;
            bool address = false;
            bool colon = false;
            for (u32 i = 0; i < length; ++i)
            {
                address |= url[i] == u'@';
                colon |= url[i] == u':';
            }
            if (length > c_wwwLength && SStr_EqualsCountedIgnoreCaseAscii(url, c_wwwLength, S("www."), c_wwwLength)) scheme = S("http://");
            else if (address && !colon) scheme = S("mailto:");
        }

        const u32 schemeLength = SStr_Length(scheme);
        SChar* out = SArena_PushArrayRaw<SChar>(arena, (size_t)schemeLength + length + 1);
        SStr_CopyRaw(out, scheme, schemeLength);
        u32 count = schemeLength;
        for (u32 i = 0; i < length; ++i)
        {
            if (!bare && url[i] == u'\\' && i + 1 < length && IsAsciiPunctuation(url[i + 1])) ++i;
            out[count++] = url[i];
        }
        out[count] = u'\0';
        return out;
    }

    namespace
    {
        namespace ExcerptImpl
        {
            bool IsBlank(SChar c) { return c == u' ' || c == u'\t'; }

            void Push(SArray<SChar>* out, const SChar* text, u32 length)
            {
                for (u32 i = 0; i < length; ++i) SArray_Push(out, text[i]);
            }

            u32 ContentStart(const Line& line)
            {
                const bool hidden = line.Kind == BlockKind::Heading && !line.Setext && line.TextStart > line.PrefixEnd + line.Level;
                if (hidden || line.Task) return line.TextStart;
                return line.Depth || line.Kind == BlockKind::Code ? line.PrefixEnd : 0;
            }

            bool IsSpan(const Inline& item) { return item.Kind != InlineKind::Escape && item.Kind != InlineKind::Entity; }
            bool IsEmphasis(InlineKind kind) { return kind == InlineKind::Strong || kind == InlineKind::Emphasis || kind == InlineKind::Strike; }

            bool IsUnfinished(const SChar* text, const InlineBlock& inlines, const Inline& item)
            {
                if (!IsEmphasis(item.Kind) || !item.Start) return false;
                const u32 before = item.Start - 1;
                if (text[before] != text[item.Start]) return false;
                for (u32 i = 0; i < inlines.Count; ++i)
                {
                    const Inline& other = inlines.Items[i];
                    if ((before >= other.Start && before < other.TextStart) || (before >= other.TextEnd && before < other.End)) return false;
                }
                return true;
            }

            bool IsHidden(const SChar* text, const InlineBlock& inlines, const Inline& item)
            {
                return item.TextStart != item.TextEnd && !IsUnfinished(text, inlines, item);
            }

            TextRange HiddenRun(const SChar* text, const InlineBlock& inlines, u32 offset)
            {
                TextRange run = { offset, offset };
                for (bool again = true; again;)
                {
                    again = false;
                    for (u32 i = 0; i < inlines.Count; ++i)
                    {
                        const Inline& item = inlines.Items[i];
                        if (!IsSpan(item) || !IsHidden(text, inlines, item)) continue;
                        const TextRange markers[] = { { item.Start, item.TextStart }, { item.TextEnd, item.End } };
                        for (const TextRange& marker : markers)
                        {
                            if (marker.End < run.Start || marker.Start > run.End || (marker.Start >= run.Start && marker.End <= run.End)) continue;
                            run = { min(run.Start, marker.Start), max(run.End, marker.End) };
                            again = true;
                        }
                    }
                }
                return run;
            }

            struct RangeEnds
            {
                InlineBlock First = {};
                InlineBlock Last = {};
                TextRange Low = {};
                TextRange High = {};
                TextRange Shown = {};

                RangeEnds(Document* document, const SChar* text, u32 low, u32 high, SArena* arena) : Low{ low, low }, High{ high, high }, Shown{ low, high }
                {
                    const u32 lines[] = { LineAt(*document, low), LineAt(*document, high) };
                    const bool joined = lines[1] < ParagraphOf(*document, lines[0]).End;
                    const auto hasInlines = [&](u32 line, u32 offset)
                    {
                        const Line& at = document->Lines.Data[line];
                        return offset >= at.Start + ContentStart(at);
                    };
                    if (hasInlines(lines[0], low))
                    {
                        First = InlinesOf(document, text, lines[0]);
                        First.Items = SArena_PushCopy<Inline>(arena, First.Items, First.Count);
                        Low = HiddenRun(text, First, low);
                    }
                    if (hasInlines(lines[1], high))
                    {
                        Last = joined ? First : InlinesOf(document, text, lines[1]);
                        High = HiddenRun(text, Last, high);
                    }
                    if (Low.End < High.Start) Shown = { Low.End, High.Start };
                }
            };

            struct Markers
            {
                SArray<Inline> Items = {};
                bool Close = false;

                u32 Start(u32 i) const { return Close ? Items.Data[i].TextEnd : Items.Data[i].Start; }
                u32 Length(u32 i) const { return (Close ? Items.Data[i].End : Items.Data[i].TextStart) - Start(i); }
                void CopyTo(SArray<SChar>* out, const SChar* text) const
                {
                    for (u32 i = 0; i < Items.Count; ++i) Push(out, text + Start(i), Length(i));
                }
                void Add(const Inline& item)
                {
                    SArray_Push(&Items, item);
                    if (!Close) return;
                    for (u32 i = Items.Count - 1; i && Items.Data[i - 1].TextEnd > item.TextEnd; --i)
                    {
                        Items.Data[i] = Items.Data[i - 1];
                        Items.Data[i - 1] = item;
                    }
                }
            };

            bool IsText(const Line& line)
            {
                return line.Kind == BlockKind::Paragraph || line.Kind == BlockKind::Heading || line.Kind == BlockKind::Code;
            }

            bool IsPast(const Line& line, u32 offset)
            {
                if (line.Kind == BlockKind::FenceClose || line.Kind == BlockKind::SetextUnderline) return true;
                return line.Kind != BlockKind::Code && line.Kind != BlockKind::FenceOpen && offset >= line.Start + line.TextEnd;
            }

            u32 BlockStart(const Line* lines, u32 line)
            {
                while (lines[line].Continues) --line;
                return line;
            }

            u32 LeadingBlanks(const SChar* text, const Line& line)
            {
                u32 count = 0;
                while (count < line.PrefixEnd && IsBlank(text[line.Start + count])) ++count;
                return count;
            }

            bool IsInOneCell(const SChar* text, const Line& line, TextRange range)
            {
                if (!IsTable(line)) return false;
                TextRange cells[MaxColumns] = {};
                const u32 count = SplitCells(text, line, cells);
                for (u32 i = 0; i < count; ++i)
                    if (range.Start >= cells[i].Start && range.End <= cells[i].End) return true;
                return false;
            }

            bool IsDefined(const Inline& item) { return item.UrlStart < item.Start || item.UrlStart >= item.End; }

            bool IsIndivisible(const Inline& item)
            {
                if (!IsSpan(item)) return true;
                if (item.Kind != InlineKind::Link && item.Kind != InlineKind::Image) return false;
                return item.Start < item.TextStart && (IsDefined(item) || item.UrlStart < item.TextEnd);
            }

            SArray<u32> DefinitionsFor(Document* document, const SChar* text, LineRange lines, TextRange range, SArena* arena)
            {
                SArray<u32> found = SArray_Make<u32>(arena);
                for (u32 i = lines.First; i < lines.End;)
                {
                    const InlineBlock& inlines = InlinesOf(document, text, i);
                    for (u32 j = 0; j < inlines.Count; ++j)
                    {
                        const Inline& item = inlines.Items[j];
                        if ((item.Kind != InlineKind::Link && item.Kind != InlineKind::Image) || !IsDefined(item)) continue;
                        if (item.End <= range.Start || item.Start >= range.End) continue;
                        const u32 line = LineAt(*document, item.UrlStart);
                        if (line < lines.First || line >= lines.End) SArray_Push(&found, line);
                    }
                    i = max(i + 1, inlines.Lines.End);
                }
                SArray_Sort(found.Data, found.Count, [](u32 a, u32 b) { return a < b; });
                u32 count = 0;
                for (u32 i = 0; i < found.Count; ++i)
                    if (!count || found.Data[i] != found.Data[count - 1]) found.Data[count++] = found.Data[i];
                found.Count = count;
                return found;
            }
        }
    }

    const SChar* Excerpt(Document* document, const SChar* text, u32 start, u32 end, SArena* arena)
    {
        using namespace ExcerptImpl;
        const SArray<Line>& lines = document->Lines;
        if (!lines.Count) return S("");
        TextRange range = { min(start, end), max(start, end) };
        u32 first = LineAt(*document, range.Start);
        u32 last = LineAt(*document, range.End);
        const auto hiddenRun = [&](u32 line, u32 offset) { return HiddenRun(text, InlinesOf(document, text, line), offset); };
        while (first < last && IsPast(lines.Data[first], hiddenRun(first, range.Start).End)) range.Start = lines.Data[++first].Start;
        while (first < last && (lines.Data[last].Kind == BlockKind::FenceOpen
            || hiddenRun(last, range.End).Start <= lines.Data[last].Start + lines.Data[last].TextStart)) range.End = lines.Data[--last].End();
        if (range.Start >= range.End) return S("");

        const Line& top = lines.Data[first];
        const Line& bottom = lines.Data[last];
        const u32 textStart = top.Start + top.TextStart;
        const RangeEnds ends(document, text, max(range.Start, textStart), max(range.End, textStart), arena);
        range = ends.Shown;
        const auto widen = [&](const InlineBlock& inlines)
        {
            for (u32 i = 0; i < inlines.Count; ++i)
            {
                const Inline& item = inlines.Items[i];
                if (!IsHidden(text, inlines, item) || !IsIndivisible(item)) continue;
                if (range.Start > item.Start && range.Start < item.End) range.Start = item.Start;
                if (range.End > item.Start && range.End < item.End) range.End = item.End;
            }
        };
        widen(ends.First);
        widen(ends.Last);

        const u32 block = BlockStart(lines.Data, first);
        const bool onlyCode = top.Kind == BlockKind::Code && bottom.Kind == BlockKind::Code && block == BlockStart(lines.Data, last);
        const bool wholeLines = ends.Low.Start <= textStart && ends.High.End >= bottom.Start + bottom.TextEnd;
        const bool onlyText = first == last && (IsText(top) ? !wholeLines : top.Kind == BlockKind::FenceOpen || IsInOneCell(text, top, range));
        const bool blocks = !onlyCode && !onlyText;
        if (blocks && !IsText(top)) range.Start = textStart;
        if (blocks && !IsText(bottom)) range.End = bottom.End();

        const BlockKind opener = lines.Data[block].Kind;
        const u32 from = opener == BlockKind::FenceOpen || opener == BlockKind::TableHeader ? block : first;
        const u32 indent = LeadingBlanks(text, lines.Data[from]);
        const u32 outdent = opener == BlockKind::Code ? indent - min(indent, 4u) : indent;
        SArray<SChar> out = SArray_Make<SChar>(arena, range.End - range.Start + 64);
        const auto add = [&](u32 s, u32 e)
        {
            for (u32 i = LineAt(*document, s); s < e; ++i)
            {
                const Line& line = lines.Data[i];
                if (s == line.Start) s += onlyCode ? line.TextStart : min(outdent, LeadingBlanks(text, line));
                const u32 next = min(e, line.End() + 1);
                if (s < next) Push(&out, text + s, next - s);
                s = next;
            }
        };

        for (u32 i = from; blocks && i < first; ++i)
        {
            const BlockKind kind = lines.Data[i].Kind;
            if (kind == BlockKind::FenceOpen || kind == BlockKind::TableHeader || kind == BlockKind::TableDelimiter) add(lines.Data[i].Start, lines.Data[i + 1].Start);
        }
        if (blocks) add(top.Start, textStart);
        Markers open = { SArray_Make<Inline>(arena), false };
        Markers close = { SArray_Make<Inline>(arena), true };
        for (u32 i = 0; i < ends.First.Count; ++i)
        {
            const Inline& item = ends.First.Items[i];
            if (IsHidden(text, ends.First, item) && IsSpan(item) && item.Start < range.Start && item.TextEnd > range.Start) open.Add(item);
        }
        for (u32 i = 0; i < ends.Last.Count; ++i)
        {
            const Inline& item = ends.Last.Items[i];
            if (IsHidden(text, ends.Last, item) && IsSpan(item) && item.End > range.End && item.TextStart < range.End) close.Add(item);
        }
        open.CopyTo(&out, text);
        add(range.Start, range.End);
        close.CopyTo(&out, text);
        for (u32 i = last + 1; blocks && i < lines.Count && lines.Data[i].Continues; ++i)
        {
            const BlockKind kind = lines.Data[i].Kind;
            if (kind != BlockKind::FenceClose && kind != BlockKind::TableDelimiter && kind != BlockKind::SetextUnderline) continue;
            SArray_Push(&out, u'\n');
            add(lines.Data[i].Start, lines.Data[i].End());
            break;
        }

        const SArray<u32> definitions = DefinitionsFor(document, text, { first, last + 1 }, range, arena);
        for (u32 i = 0; i < definitions.Count; ++i)
        {
            const Line& line = lines.Data[definitions.Data[i]];
            Push(&out, S("\n\n"), i ? 1 : 2);
            Push(&out, text + line.Start + line.TextStart, line.TextEnd - line.TextStart);
        }
        SArray_Push(&out, (SChar)0);
        return out.Data;
    }

    namespace Wysiwyg
    {
        static void Clear(Doc* doc);
        static u32 InternUrl(Doc* doc, const SChar* url, u32 length);
        static i32 ComparePos(Pos a, Pos b);
        static Pos ClampPos(const Doc& doc, Pos pos);
        static void NormalizeSelection(Doc* doc);

        namespace
        {
            namespace DocOps
            {
                constexpr u32 c_maxHistory = 128;
                constexpr u64 c_coalesceWindowUs = 2000000;
                constexpr size_t c_compactSlack = 512u * 1024u;

                bool IsListKind(NodeKind kind)
                {
                    return kind == NodeKind::BulletItem || kind == NodeKind::OrderedItem || kind == NodeKind::TaskItem;
                }

                bool IsAtomicKind(NodeKind kind)
                {
                    return kind == NodeKind::Rule || kind == NodeKind::Image;
                }

                bool HasRichContent(NodeKind kind)
                {
                    return kind != NodeKind::Rule && kind != NodeKind::Image && kind != NodeKind::Table;
                }

                void EnsureArenas(Doc* doc)
                {
                    if (!doc->DataArena) doc->DataArena = SArena_Create({ .Name = "wysiwyg data", .Trim = SArenaTrim::Decommit });
                    if (!doc->LayoutArena) doc->LayoutArena = SArena_Create({ .Name = "wysiwyg layout", .Trim = SArenaTrim::Decommit });
                    if (!doc->Blocks.OwnedArena) doc->Blocks = SArray_MakeOwned<Block>(16, "wysiwyg blocks");
                    if (!doc->Urls.OwnedArena) doc->Urls = SArray_MakeOwned<TextView>(16, "wysiwyg urls");
                    if (!doc->UndoStack.OwnedArena) doc->UndoStack = SArray_MakeOwned<HistoryEntry>(16, "wysiwyg history");
                    if (!doc->Layouts.OwnedArena) doc->Layouts = SArray_MakeOwned<BlockLayout>(16, "wysiwyg layouts");
                }

                TextView CopyView(SArena* arena, const SChar* chars, u32 length)
                {
                    if (!chars || !length) return { S(""), 0 };
                    SChar* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
                    SStr_CopyRaw(copy, chars, length);
                    copy[length] = u'\0';
                    return { copy, length };
                }

                RichText CopyRich(SArena* arena, const SChar* text, u32 length, const Span* spans, u32 spanCount)
                {
                    RichText out = {};
                    const TextView tv = CopyView(arena, text, length);
                    out.Text = tv.Data;
                    out.Length = tv.Length;
                    if (spans && spanCount)
                    {
                        Span* dst = SArena_PushArrayRaw<Span>(arena, spanCount);
                        memcpy(dst, spans, sizeof(Span) * spanCount);
                        out.Spans = dst;
                        out.SpanCount = spanCount;
                    }
                    return out;
                }

                RichText CloneRich(SArena* arena, const RichText& src)
                {
                    return CopyRich(arena, src.Text, src.Length, src.Spans, src.SpanCount);
                }

                Block CloneBlock(SArena* arena, const Block& src)
                {
                    Block out = src;
                    out.Content = CloneRich(arena, src.Content);
                    out.Language = CopyView(arena, src.Language.Data, src.Language.Length);
                    out.ImageUrl = CopyView(arena, src.ImageUrl.Data, src.ImageUrl.Length);
                    out.ImageAlt = CopyView(arena, src.ImageAlt.Data, src.ImageAlt.Length);
                    if (src.Kind == NodeKind::Table && src.Table.RowCount && src.Table.ColumnCount)
                    {
                        const u32 total = src.Table.RowCount * src.Table.ColumnCount;
                        RichText* cells = SArena_PushArrayRaw<RichText>(arena, total);
                        for (u32 i = 0; i < total; ++i) cells[i] = CloneRich(arena, src.Table.Cells[i]);
                        out.Table.Cells = cells;
                    }
                    else out.Table.Cells = nullptr;
                    return out;
                }

                void MaybeCompact(Doc* doc)
                {
                    if (!doc->DataArena || doc->DataArena->Used <= doc->LiveDataBytes * 2 + c_compactSlack) return;
                    SArena* next = SArena_Create({ .Name = "wysiwyg data", .Trim = SArenaTrim::Decommit });
                    for (u32 i = 0; i < doc->Urls.Count; ++i)
                        doc->Urls.Data[i] = CopyView(next, doc->Urls.Data[i].Data, doc->Urls.Data[i].Length);
                    for (u32 i = 0; i < doc->Blocks.Count; ++i)
                        doc->Blocks.Data[i] = CloneBlock(next, doc->Blocks.Data[i]);
                    for (u32 i = 0; i < doc->UndoStack.Count; ++i)
                    {
                        HistoryEntry& e = doc->UndoStack.Data[i];
                        if (e.BeforeCount)
                        {
                            Block* dst = SArena_PushArrayRaw<Block>(next, e.BeforeCount);
                            for (u32 j = 0; j < e.BeforeCount; ++j) dst[j] = CloneBlock(next, e.Before[j]);
                            e.Before = dst;
                        }
                        if (e.AfterCount)
                        {
                            Block* dst = SArena_PushArrayRaw<Block>(next, e.AfterCount);
                            for (u32 j = 0; j < e.AfterCount; ++j) dst[j] = CloneBlock(next, e.After[j]);
                            e.After = dst;
                        }
                    }
                    doc->LiveDataBytes = next->Used;
                    SArena_Release(doc->DataArena);
                    doc->DataArena = next;
                }

                Block MakeEmptyBlock(Doc* doc, NodeKind kind = NodeKind::Paragraph)
                {
                    Block block = {};
                    block.Id = doc->NextBlockId++;
                    block.ContentRevision = 1;
                    block.Kind = kind;
                    block.Content = { S(""), 0, nullptr, 0 };
                    block.Language = { S(""), 0 };
                    block.ImageUrl = { S(""), 0 };
                    block.ImageAlt = { S(""), 0 };
                    return block;
                }

                Block MakeTableBlock(Doc* doc, u32 cols, u32 rows)
                {
                    cols = max(1u, min(cols, MaxColumns));
                    rows = max(2u, rows);
                    Block block = MakeEmptyBlock(doc, NodeKind::Table);
                    block.Table.ColumnCount = cols;
                    block.Table.RowCount = rows;
                    const u32 total = cols * rows;
                    RichText* cells = SArena_PushArray<RichText>(doc->DataArena, total);
                    for (u32 i = 0; i < total; ++i) cells[i] = { S(""), 0, nullptr, 0 };
                    block.Table.Cells = cells;
                    return block;
                }

                const RichText& CellAt(const Block& block, u32 row, u32 col)
                {
                    static const RichText s_empty = { S(""), 0, nullptr, 0 };
                    if (block.Kind == NodeKind::Table)
                    {
                        if (row < block.Table.RowCount && col < block.Table.ColumnCount)
                            return block.Table.Cell(row, col);
                        return s_empty;
                    }
                    return block.Content;
                }

                Block WithCell(Doc* doc, const Block& block, u32 row, u32 col, const RichText& cell)
                {
                    Block out = block;
                    out.ContentRevision++;
                    if (block.Kind == NodeKind::Table)
                    {
                        const u32 total = block.Table.RowCount * block.Table.ColumnCount;
                        RichText* cells = SArena_PushArrayRaw<RichText>(doc->DataArena, total);
                        memcpy(cells, block.Table.Cells, sizeof(RichText) * total);
                        cells[row * block.Table.ColumnCount + col] = cell;
                        out.Table.Cells = cells;
                    }
                    else
                    {
                        out.Content = cell;
                    }
                    return out;
                }

                RichText NormalizeSpans(SArena* arena, const SChar* text, u32 length, const Span* raw, u32 rawCount)
                {
                    if (!rawCount || !length) return CopyRich(arena, text, length, nullptr, 0);
                    const SArenaTemp scratch = SArena_BeginScratch(arena);
                    SArray<Span> out = SArray_Make<Span>(scratch.Arena, rawCount + 4);
                    for (u32 i = 0; i < rawCount; ++i)
                    {
                        Span s = raw[i];
                        if (s.Start >= length) continue;
                        if (s.End > length) s.End = length;
                        if (s.Start >= s.End) continue;
                        if (!(s.Marks & Mark::Link)) s.UrlId = UINT32_MAX;
                        if (!s.Marks) continue;
                        if (out.Count && out.Data[out.Count - 1].End == s.Start
                            && out.Data[out.Count - 1].Marks == s.Marks
                            && out.Data[out.Count - 1].UrlId == s.UrlId)
                        {
                            out.Data[out.Count - 1].End = s.End;
                        }
                        else SArray_Push(&out, s);
                    }
                    const RichText result = CopyRich(arena, text, length, out.Data, out.Count);
                    SArena_EndScratch(scratch);
                    return result;
                }

                void MarksAt(const RichText& rich, u32 offset, bool preferLeft, u8* outMarks, u32* outUrlId)
                {
                    *outMarks = 0;
                    *outUrlId = UINT32_MAX;
                    for (u32 i = 0; i < rich.SpanCount; ++i)
                    {
                        const Span& s = rich.Spans[i];
                        const bool hit = preferLeft
                            ? (offset > s.Start && offset <= s.End)
                            : (offset >= s.Start && offset < s.End);
                        if (hit)
                        {
                            *outMarks = s.Marks;
                            *outUrlId = s.UrlId;
                            return;
                        }
                    }
                    if (preferLeft && offset == 0)
                    {
                        for (u32 i = 0; i < rich.SpanCount; ++i)
                        {
                            const Span& s = rich.Spans[i];
                            if (s.Start == 0 && s.End > 0)
                            {
                                *outMarks = s.Marks;
                                *outUrlId = s.UrlId;
                                return;
                            }
                        }
                    }
                }

                RichText SliceRich(SArena* arena, const RichText& src, u32 start, u32 end)
                {
                    start = min(start, src.Length);
                    end = min(max(start, end), src.Length);
                    const u32 len = end - start;
                    const SArenaTemp scratch = SArena_BeginScratch(arena);
                    SArray<Span> spans = SArray_Make<Span>(scratch.Arena, src.SpanCount + 2);
                    for (u32 i = 0; i < src.SpanCount; ++i)
                    {
                        const Span& s = src.Spans[i];
                        if (s.End <= start || s.Start >= end) continue;
                        SArray_Push(&spans, Span{ max(s.Start, start) - start, min(s.End, end) - start, s.Marks, s.UrlId });
                    }
                    const RichText out = NormalizeSpans(arena, src.Text + start, len, spans.Data, spans.Count);
                    SArena_EndScratch(scratch);
                    return out;
                }

                RichText ConcatRich(SArena* arena, const RichText& a, const RichText& b)
                {
                    const u32 total = a.Length + b.Length;
                    const SArenaTemp scratch = SArena_BeginScratch(arena);
                    SChar* buf = SArena_PushArrayRaw<SChar>(scratch.Arena, (size_t)total + 1);
                    if (a.Length) SStr_CopyRaw(buf, a.Text, a.Length);
                    if (b.Length) SStr_CopyRaw(buf + a.Length, b.Text, b.Length);
                    buf[total] = u'\0';
                    SArray<Span> spans = SArray_Make<Span>(scratch.Arena, a.SpanCount + b.SpanCount + 2);
                    for (u32 i = 0; i < a.SpanCount; ++i) SArray_Push(&spans, a.Spans[i]);
                    for (u32 i = 0; i < b.SpanCount; ++i)
                    {
                        Span s = b.Spans[i];
                        s.Start += a.Length;
                        s.End += a.Length;
                        SArray_Push(&spans, s);
                    }
                    const RichText out = NormalizeSpans(arena, buf, total, spans.Data, spans.Count);
                    SArena_EndScratch(scratch);
                    return out;
                }

                RichText SpliceRich(SArena* arena, const RichText& src, u32 start, u32 end, const SChar* insert, u32 insertLen, u8 marks, u32 urlId)
                {
                    start = min(start, src.Length);
                    end = min(max(start, end), src.Length);
                    const u32 newLen = src.Length - (end - start) + insertLen;
                    const SArenaTemp scratch = SArena_BeginScratch(arena);
                    SChar* buf = SArena_PushArrayRaw<SChar>(scratch.Arena, (size_t)newLen + 1);
                    if (start) SStr_CopyRaw(buf, src.Text, start);
                    if (insertLen) SStr_CopyRaw(buf + start, insert, insertLen);
                    if (end < src.Length) SStr_CopyRaw(buf + start + insertLen, src.Text + end, src.Length - end);
                    buf[newLen] = u'\0';

                    SArray<Span> spans = SArray_Make<Span>(scratch.Arena, src.SpanCount + 4);
                    for (u32 i = 0; i < src.SpanCount; ++i)
                    {
                        const Span& s = src.Spans[i];
                        if (s.Start < start)
                            SArray_Push(&spans, Span{ s.Start, min(s.End, start), s.Marks, s.UrlId });
                    }
                    if (insertLen && marks)
                        SArray_Push(&spans, Span{ start, start + insertLen, marks, (marks & Mark::Link) ? urlId : UINT32_MAX });
                    for (u32 i = 0; i < src.SpanCount; ++i)
                    {
                        const Span& s = src.Spans[i];
                        if (s.End > end)
                        {
                            const u32 ns = max(s.Start, end) - end + start + insertLen;
                            const u32 ne = s.End - end + start + insertLen;
                            SArray_Push(&spans, Span{ ns, ne, s.Marks, s.UrlId });
                        }
                    }
                    const RichText out = NormalizeSpans(arena, buf, newLen, spans.Data, spans.Count);
                    SArena_EndScratch(scratch);
                    return out;
                }

                RichText ApplyMarkRange(SArena* arena, const RichText& src, u32 start, u32 end, u8 mark, bool add, u32 urlId = UINT32_MAX)
                {
                    start = min(start, src.Length);
                    end = min(max(start, end), src.Length);
                    if (start >= end) return src;
                    const SArenaTemp scratch = SArena_BeginScratch(arena);
                    SArray<Span> spans = SArray_Make<Span>(scratch.Arena, src.SpanCount + 8);
                    u32 cursor = 0;
                    const auto emitSegment = [&](u32 a, u32 b, u8 m, u32 u)
                    {
                        if (a >= b) return;
                        if (b <= start || a >= end)
                        {
                            if (m) SArray_Push(&spans, Span{ a, b, m, u });
                            return;
                        }
                        if (a < start && m) SArray_Push(&spans, Span{ a, start, m, u });
                        const u32 midA = max(a, start);
                        const u32 midB = min(b, end);
                        u8 nm = add ? (u8)(m | mark) : (u8)(m & ~mark);
                        u32 nu = u;
                        if (mark == Mark::Link) nu = add ? urlId : UINT32_MAX;
                        if (nm) SArray_Push(&spans, Span{ midA, midB, nm, nu });
                        if (b > end && m) SArray_Push(&spans, Span{ end, b, m, u });
                    };
                    for (u32 i = 0; i < src.SpanCount; ++i)
                    {
                        const Span& s = src.Spans[i];
                        if (cursor < s.Start) emitSegment(cursor, s.Start, 0, UINT32_MAX);
                        emitSegment(s.Start, s.End, s.Marks, s.UrlId);
                        cursor = s.End;
                    }
                    if (cursor < src.Length) emitSegment(cursor, src.Length, 0, UINT32_MAX);
                    const RichText out = NormalizeSpans(arena, src.Text, src.Length, spans.Data, spans.Count);
                    SArena_EndScratch(scratch);
                    return out;
                }

                bool RangeHasMarkEverywhere(const RichText& src, u32 start, u32 end, u8 mark)
                {
                    start = min(start, src.Length);
                    end = min(max(start, end), src.Length);
                    if (start >= end) return false;
                    u32 covered = start;
                    for (u32 i = 0; i < src.SpanCount; ++i)
                    {
                        const Span& s = src.Spans[i];
                        if (s.End <= covered) continue;
                        if (s.Start > covered) return false;
                        if (!(s.Marks & mark)) return false;
                        covered = min(s.End, end);
                        if (covered >= end) return true;
                    }
                    return covered >= end;
                }

                u32 BlockVisibleLength(const Block& block)
                {
                    if (block.Kind == NodeKind::Rule) return 0;
                    if (block.Kind == NodeKind::Image) return block.ImageAlt.Length;
                    if (block.Kind == NodeKind::Table)
                    {
                        u32 len = 0;
                        for (u32 r = 0; r < block.Table.RowCount; ++r)
                        {
                            if (r) ++len;
                            for (u32 c = 0; c < block.Table.ColumnCount; ++c)
                            {
                                if (c) ++len;
                                len += block.Table.Cell(r, c).Length;
                            }
                        }
                        return len;
                    }
                    return block.Content.Length;
                }

                Pos BlockEndPos(const Block& block, u32 blockIndex)
                {
                    if (block.Kind == NodeKind::Table && block.Table.RowCount && block.Table.ColumnCount)
                    {
                        const u32 r = block.Table.RowCount - 1;
                        const u32 c = block.Table.ColumnCount - 1;
                        return { blockIndex, r, c, block.Table.Cell(r, c).Length };
                    }
                    if (block.Kind == NodeKind::Rule || block.Kind == NodeKind::Image) return { blockIndex, 0, 0, 1 };
                    return { blockIndex, 0, 0, block.Content.Length };
                }

                void RenumberListsRange(Doc* doc, u32 firstBlock, u32 editedCount)
                {
                    if (!doc->Blocks.Count) return;
                    u32 start = min(firstBlock, doc->Blocks.Count - 1);
                    while (start > 0 && IsListKind(doc->Blocks.Data[start - 1].Kind)) --start;
                    u32 end = min(doc->Blocks.Count, firstBlock + max(1u, editedCount));
                    while (end < doc->Blocks.Count && IsListKind(doc->Blocks.Data[end].Kind)) ++end;

                    u32 nextNumber[MaxDepth] = {};
                    bool active[MaxDepth] = {};
                    u8 prevQuote = 0;
                    for (u32 i = start; i < end; ++i)
                    {
                        Block& b = doc->Blocks.Data[i];
                        if (b.QuoteDepth != prevQuote || !IsListKind(b.Kind))
                        {
                            memset(active, 0, sizeof(active));
                            prevQuote = b.QuoteDepth;
                            continue;
                        }
                        const u8 d = min(b.ListDepth, (u8)(MaxDepth - 1));
                        for (u8 k = d + 1; k < MaxDepth; ++k) active[k] = false;
                        if (b.Kind == NodeKind::OrderedItem)
                        {
                            if (!active[d])
                            {
                                active[d] = true;
                                nextNumber[d] = max(1u, b.Number);
                            }
                            if (b.Number != nextNumber[d])
                            {
                                b.Number = nextNumber[d];
                                b.ContentRevision++;
                            }
                            nextNumber[d]++;
                        }
                        else
                        {
                            active[d] = false;
                        }
                    }
                }

                void RenumberLists(Doc* doc)
                {
                    RenumberListsRange(doc, 0, doc->Blocks.Count);
                }
            }

            namespace History
            {
                void Clear(Doc* doc)
                {
                    SArray_Clear(&doc->UndoStack);
                    doc->UndoPos = 0;
                }

                void ApplyBlocks(Doc* doc, u32 firstBlock, u32 oldCount, const Block* newBlocks, u32 newCount)
                {
                    const u32 prevCount = doc->Blocks.Count;
                    const u32 tailCount = prevCount - (firstBlock + oldCount);
                    const u32 targetCount = prevCount - oldCount + newCount;

                    bool listDirty = oldCount != newCount;
                    if (!listDirty)
                    {
                        for (u32 i = 0; i < newCount; ++i)
                        {
                            const Block& prev = doc->Blocks.Data[firstBlock + i];
                            const Block& next = newBlocks[i];
                            if (prev.Kind != next.Kind || prev.QuoteDepth != next.QuoteDepth
                                || prev.ListDepth != next.ListDepth || prev.Number != next.Number)
                            {
                                listDirty = true;
                                break;
                            }
                        }
                    }

                    SArray_Reserve(&doc->Blocks, max(1u, targetCount));
                    if (tailCount && newCount != oldCount)
                        memmove(doc->Blocks.Data + firstBlock + newCount, doc->Blocks.Data + firstBlock + oldCount, sizeof(Block) * tailCount);
                    for (u32 i = 0; i < newCount; ++i) doc->Blocks.Data[firstBlock + i] = newBlocks[i];
                    doc->Blocks.Count = targetCount;
                    if (!doc->Blocks.Count) SArray_Push(&doc->Blocks, DocOps::MakeEmptyBlock(doc));

                    if (doc->Layouts.Count == prevCount)
                    {
                        if (newCount != oldCount || !targetCount)
                        {
                            SArray_Reserve(&doc->Layouts, doc->Blocks.Count);
                            if (tailCount && newCount != oldCount)
                                memmove(doc->Layouts.Data + firstBlock + newCount, doc->Layouts.Data + firstBlock + oldCount, sizeof(BlockLayout) * tailCount);
                            for (u32 i = 0; i < newCount; ++i) doc->Layouts.Data[firstBlock + i] = {};
                            doc->Layouts.Count = doc->Blocks.Count;
                            if (!targetCount) doc->Layouts.Data[0] = {};
                        }
                    }

                    if (listDirty) DocOps::RenumberListsRange(doc, firstBlock, newCount);
                    doc->Revision++;
                    doc->HasTypingMarks = false;
                    doc->LayoutDirtyFrom = min(doc->LayoutDirtyFrom, firstBlock);
                    const u32 dirtyEnd = (newCount != oldCount || !targetCount)
                        ? (doc->Blocks.Count - 1)
                        : min(doc->Blocks.Count - 1, firstBlock + max(1u, newCount) - 1);
                    doc->LayoutDirtyTo = max(doc->LayoutDirtyTo, dirtyEnd);
                }

                void Commit(Doc* doc, u32 firstBlock, u32 oldCount, const Block* newBlocks, u32 newCount, Selection afterSel, bool coalescable)
                {
                    DocOps::EnsureArenas(doc);
                    const u64 nowUs = UI::GetFrameTimeUs();
                    const Selection beforeSel = doc->Sel;

                    if (coalescable && oldCount == 1 && newCount == 1 && doc->UndoPos > 0 && doc->UndoPos == doc->UndoStack.Count)
                    {
                        HistoryEntry& prev = doc->UndoStack.Data[doc->UndoPos - 1];
                        if (prev.Coalescable && prev.FirstBlock == firstBlock && prev.AfterCount == 1
                            && nowUs - prev.TimeUs <= DocOps::c_coalesceWindowUs)
                        {
                            Block* afterCopy = SArena_PushArrayRaw<Block>(doc->DataArena, 1);
                            afterCopy[0] = newBlocks[0];
                            prev.After = afterCopy;
                            prev.AfterSel = afterSel;
                            prev.TimeUs = nowUs;
                            ApplyBlocks(doc, firstBlock, oldCount, newBlocks, newCount);
                            doc->Sel = afterSel;
                            DocOps::MaybeCompact(doc);
                            return;
                        }
                    }

                    doc->UndoStack.Count = doc->UndoPos;
                    if (doc->UndoStack.Count >= DocOps::c_maxHistory) SArray_RemoveAt(&doc->UndoStack, 0);

                    Block* beforeSlice = oldCount ? SArena_PushArrayRaw<Block>(doc->DataArena, oldCount) : nullptr;
                    for (u32 i = 0; i < oldCount; ++i) beforeSlice[i] = doc->Blocks.Data[firstBlock + i];
                    Block* afterSlice = newCount ? SArena_PushArrayRaw<Block>(doc->DataArena, newCount) : nullptr;
                    for (u32 i = 0; i < newCount; ++i) afterSlice[i] = newBlocks[i];

                    SArray_Push(&doc->UndoStack, HistoryEntry{
                        .FirstBlock = firstBlock,
                        .Before = beforeSlice,
                        .BeforeCount = oldCount,
                        .After = afterSlice,
                        .AfterCount = newCount,
                        .BeforeSel = beforeSel,
                        .AfterSel = afterSel,
                        .TimeUs = nowUs,
                        .Coalescable = coalescable,
                    });
                    doc->UndoPos = doc->UndoStack.Count;

                    ApplyBlocks(doc, firstBlock, oldCount, newBlocks, newCount);
                    doc->Sel = afterSel;
                    DocOps::MaybeCompact(doc);
                }
            }

            namespace Codec
            {
                void PushChars(SArray<SChar>* out, const SChar* s, u32 len)
                {
                    if (!len) return;
                    SArray_Reserve(out, out->Count + len);
                    memcpy(out->Data + out->Count, s, (size_t)len * sizeof(SChar));
                    out->Count += len;
                }

                void PushLiteral(SArray<SChar>* out, const SChar* s)
                {
                    PushChars(out, s, SStr_Length(s));
                }

                void PushUint(SArray<SChar>* out, u32 value)
                {
                    SChar buf[16] = {};
                    SStr_Format(buf, S("%u"), value);
                    PushLiteral(out, buf);
                }

                u32 EstimateChars(const Doc& doc)
                {
                    u64 total = 64;
                    for (u32 i = 0; i < doc.Blocks.Count; ++i)
                    {
                        const Block& b = doc.Blocks.Data[i];
                        total += (u64)b.QuoteDepth * 2 + (u64)b.ListDepth * 2 + 12;
                        if (b.Kind == NodeKind::Table)
                        {
                            const u32 cells = b.Table.RowCount * b.Table.ColumnCount;
                            total += (u64)b.Table.ColumnCount * 8 + (u64)cells * 4;
                            for (u32 k = 0; k < cells; ++k)
                                total += b.Table.Cells[k].Length + (u64)b.Table.Cells[k].SpanCount * 8;
                        }
                        else if (b.Kind == NodeKind::Image)
                        {
                            total += b.ImageAlt.Length + b.ImageUrl.Length + 6;
                        }
                        else
                        {
                            total += b.Content.Length + (u64)b.Content.SpanCount * 10 + b.Language.Length;
                        }
                    }
                    return total > 0x3FFFFFFFu ? 0x3FFFFFFFu : (u32)total;
                }

                bool TryDecodeEntity(const SChar* text, u32 len, SChar* outChar)
                {
                    if (len < 3 || text[0] != u'&' || text[len - 1] != u';') return false;
                    if (len == 5 && SStr_EqualsCounted(text, len, S("&amp;"), 5)) { *outChar = u'&'; return true; }
                    if (len == 4 && SStr_EqualsCounted(text, len, S("&lt;"), 4)) { *outChar = u'<'; return true; }
                    if (len == 4 && SStr_EqualsCounted(text, len, S("&gt;"), 4)) { *outChar = u'>'; return true; }
                    if (len == 6 && SStr_EqualsCounted(text, len, S("&quot;"), 6)) { *outChar = u'"'; return true; }
                    if (len == 6 && SStr_EqualsCounted(text, len, S("&nbsp;"), 6)) { *outChar = 0x00A0; return true; }
                    if (text[1] == u'#')
                    {
                        u32 code = 0;
                        if (len > 4 && (text[2] == u'x' || text[2] == u'X'))
                        {
                            for (u32 i = 3; i + 1 < len; ++i)
                            {
                                const SChar c = text[i];
                                u32 d = 0;
                                if (c >= u'0' && c <= u'9') d = (u32)(c - u'0');
                                else if (c >= u'a' && c <= u'f') d = 10 + (u32)(c - u'a');
                                else if (c >= u'A' && c <= u'F') d = 10 + (u32)(c - u'A');
                                else return false;
                                code = code * 16 + d;
                                if (code > 0xFFFF) return false;
                            }
                        }
                        else
                        {
                            for (u32 i = 2; i + 1 < len; ++i)
                            {
                                if (text[i] < u'0' || text[i] > u'9') return false;
                                code = code * 10 + (u32)(text[i] - u'0');
                                if (code > 0xFFFF) return false;
                            }
                        }
                        if (code >= 32 && code <= 0xFFFF)
                        {
                            *outChar = (SChar)code;
                            return true;
                        }
                    }
                    return false;
                }

                RichText ParseInlineRange(Doc* doc, Document* parsed, const SChar* source, const InlineBlock& inlines,
                    u32 rangeStart, u32 rangeEnd, bool inTableCell, bool* outOnlyImage, TextView* outImgUrl, TextView* outImgAlt)
                {
                    if (outOnlyImage) *outOnlyImage = false;
                    const SArenaTemp scratch = SArena_BeginScratch();

                    if (outOnlyImage && rangeStart < rangeEnd)
                    {
                        for (u32 i = 0; i < inlines.Count; ++i)
                        {
                            const Inline& item = inlines.Items[i];
                            if (item.Kind != InlineKind::Image) continue;
                            u32 s = rangeStart;
                            u32 e = rangeEnd;
                            while (s < e && (source[s] == u' ' || source[s] == u'\t')) ++s;
                            while (e > s && (source[e - 1] == u' ' || source[e - 1] == u'\t')) --e;
                            if (item.Start == s && item.End == e)
                            {
                                const SChar* resolved = MarkdownCore::UrlOf(source, item, scratch.Arena);
                                *outOnlyImage = true;
                                if (outImgUrl) *outImgUrl = DocOps::CopyView(doc->DataArena, resolved, SStr_Length(resolved));
                                if (outImgAlt) *outImgAlt = DocOps::CopyView(doc->DataArena, source + item.TextStart, item.TextEnd - item.TextStart);
                                SArena_EndScratch(scratch);
                                return { S(""), 0, nullptr, 0 };
                            }
                        }
                    }

                    SArray<SChar> chars = SArray_Make<SChar>(scratch.Arena, rangeEnd - rangeStart + 16);
                    SArray<Span> spans = SArray_Make<Span>(scratch.Arena, 16);

                    struct ActiveItem { u32 Index; u8 MarkBit; u32 UrlId; };
                    SArray<ActiveItem> stack = SArray_Make<ActiveItem>(scratch.Arena, 16);
                    u32 nextItem = 0;
                    while (nextItem < inlines.Count && inlines.Items[nextItem].End <= rangeStart) ++nextItem;

                    for (u32 at = rangeStart; at < rangeEnd;)
                    {
                        while (stack.Count && inlines.Items[stack.Data[stack.Count - 1].Index].End <= at) SArray_Pop(&stack);

                        bool jumped = false;
                        while (nextItem < inlines.Count && inlines.Items[nextItem].Start <= at)
                        {
                            const Inline& item = inlines.Items[nextItem];
                            if (item.Start < rangeStart || item.End > rangeEnd)
                            {
                                ++nextItem;
                                continue;
                            }
                            if (item.Kind == InlineKind::Escape)
                            {
                                ++nextItem;
                                if (at == item.Start && item.End > item.Start)
                                {
                                    if (item.End == item.Start + 1 && source[item.Start] == u'\\')
                                    {
                                        at = item.End;
                                        jumped = true;
                                        break;
                                    }
                                    if (item.Start + 1 < item.End && source[item.Start] == u'\\')
                                    {
                                        SArray_Push(&chars, source[item.Start + 1]);
                                        at = item.End;
                                        jumped = true;
                                        break;
                                    }
                                }
                                continue;
                            }
                            if (item.Kind == InlineKind::Entity)
                            {
                                ++nextItem;
                                if (at == item.Start && item.End > item.Start)
                                {
                                    SChar decoded = 0;
                                    if (TryDecodeEntity(source + item.Start, item.End - item.Start, &decoded))
                                    {
                                        u8 m = 0;
                                        u32 uid = UINT32_MAX;
                                        for (u32 k = 0; k < stack.Count; ++k)
                                        {
                                            m |= stack.Data[k].MarkBit;
                                            if (stack.Data[k].MarkBit == Mark::Link) uid = stack.Data[k].UrlId;
                                        }
                                        const u32 pos = chars.Count;
                                        SArray_Push(&chars, decoded);
                                        if (m) SArray_Push(&spans, Span{ pos, pos + 1, m, uid });
                                        at = item.End;
                                        jumped = true;
                                        break;
                                    }
                                }
                                continue;
                            }
                            if (item.Kind == InlineKind::Image)
                            {
                                ++nextItem;
                                const u32 altLen = item.TextEnd - item.TextStart;
                                for (u32 k = 0; k < altLen; ++k) SArray_Push(&chars, source[item.TextStart + k]);
                                at = item.End;
                                jumped = true;
                                break;
                            }
                            u8 bit = 0;
                            u32 uid = UINT32_MAX;
                            switch (item.Kind)
                            {
                            case InlineKind::Strong: bit = Mark::Bold; break;
                            case InlineKind::Emphasis: bit = Mark::Italic; break;
                            case InlineKind::Strike: bit = Mark::Strike; break;
                            case InlineKind::Code: bit = Mark::Code; break;
                            case InlineKind::Link:
                            {
                                bit = Mark::Link;
                                const SChar* resolved = MarkdownCore::UrlOf(source, item, scratch.Arena);
                                uid = InternUrl(doc, resolved, SStr_Length(resolved));
                                break;
                            }
                            default: break;
                            }
                            SArray_Push(&stack, ActiveItem{ nextItem, bit, uid });
                            ++nextItem;
                            if (at < item.TextStart)
                            {
                                at = item.TextStart;
                                jumped = true;
                                break;
                            }
                        }
                        if (jumped) continue;

                        bool inHiddenTail = false;
                        for (u32 k = stack.Count; k--;)
                        {
                            const Inline& item = inlines.Items[stack.Data[k].Index];
                            if (at >= item.TextEnd && at < item.End)
                            {
                                at = item.End;
                                inHiddenTail = true;
                                break;
                            }
                        }
                        if (inHiddenTail) continue;

                        u8 marks = 0;
                        u32 urlId = UINT32_MAX;
                        for (u32 k = 0; k < stack.Count; ++k)
                        {
                            marks |= stack.Data[k].MarkBit;
                            if (stack.Data[k].MarkBit == Mark::Link) urlId = stack.Data[k].UrlId;
                        }

                        SChar ch = source[at++];
                        if (inTableCell && ch == u'\\' && at < rangeEnd && source[at] == u'|' && !(marks & Mark::Code))
                        {
                            ch = u'|';
                            ++at;
                        }
                        else if (ch == u'\n')
                        {
                            const u32 lineIdx = LineAt(*parsed, at - 1);
                            if (lineIdx < parsed->Lines.Count && !parsed->Lines.Data[lineIdx].HardBreak) ch = u' ';
                            while (at < rangeEnd && (source[at] == u' ' || source[at] == u'\t')) ++at;
                        }
                        const u32 pos = chars.Count;
                        SArray_Push(&chars, ch);
                        if (marks) SArray_Push(&spans, Span{ pos, pos + 1, marks, urlId });
                    }

                    const RichText out = DocOps::NormalizeSpans(doc->DataArena, chars.Data, chars.Count, spans.Data, spans.Count);
                    SArena_EndScratch(scratch);
                    return out;
                }

                Align ParseColumnAlign(const SChar* text, TextRange cell)
                {
                    u32 s = cell.Start;
                    u32 e = cell.End;
                    while (s < e && (text[s] == u' ' || text[s] == u'\t')) ++s;
                    while (e > s && (text[e - 1] == u' ' || text[e - 1] == u'\t')) --e;
                    if (s >= e) return Align::None;
                    const bool left = text[s] == u':';
                    const bool right = text[e - 1] == u':';
                    if (left && right) return Align::Center;
                    if (right) return Align::Right;
                    if (left) return Align::Left;
                    return Align::None;
                }

                void CountContainers(const Line& line, u8* outQuoteDepth, NodeKind* outListKind, u8* outListDepth, u32* outNumber, bool* outParen)
                {
                    u8 quotes = 0;
                    u8 lists = 0;
                    NodeKind listKind = NodeKind::Paragraph;
                    u32 num = 1;
                    bool paren = false;
                    for (u32 i = 0; i < line.Depth; ++i)
                    {
                        const Container& c = line.Containers[i];
                        if (c.Kind == ContainerKind::Quote) ++quotes;
                        else
                        {
                            ++lists;
                            listKind = c.Kind == ContainerKind::Ordered ? NodeKind::OrderedItem : NodeKind::BulletItem;
                            num = c.Number;
                            paren = c.Parenthesis != 0;
                        }
                    }
                    *outQuoteDepth = quotes;
                    *outListKind = line.Task ? NodeKind::TaskItem : listKind;
                    *outListDepth = lists ? (u8)(lists - 1) : 0;
                    *outNumber = num;
                    *outParen = paren;
                }

                void SerializeRich(const Doc& doc, const RichText& rich, SArray<SChar>* out, bool inTableCell, bool escapeLeading)
                {
                    const auto writeEscaped = [&](const SChar* s, u32 len, bool atStart)
                    {
                        for (u32 i = 0; i < len; ++i)
                        {
                            const SChar c = s[i];
                            bool escape = c == u'\\' || c == u'*' || c == u'_' || c == u'~' || c == u'`' || c == u'[' || c == u']'
                                || c == u'<' || c == u'>' || c == u'&' || (inTableCell && c == u'|');
                            if (!escape && atStart && i == 0 && escapeLeading)
                            {
                                if (c == u'#' || c == u'>' || c == u'-' || c == u'+' || c == u'=') escape = true;
                            }
                            if (!escape && atStart && escapeLeading && c == u'.' && i > 0)
                            {
                                bool allDigits = true;
                                for (u32 d = 0; d < i; ++d) allDigits &= SChar_IsDigitAscii(s[d]);
                                if (allDigits) escape = true;
                            }
                            if (escape) SArray_Push(out, u'\\');
                            if (c == u'\n')
                            {
                                PushLiteral(out, S("  \n"));
                            }
                            else SArray_Push(out, c);
                        }
                    };

                    const auto writeCode = [&](const SChar* s, u32 len)
                    {
                        u32 maxRun = 0;
                        u32 run = 0;
                        for (u32 i = 0; i < len; ++i)
                        {
                            if (s[i] == u'`') { ++run; if (run > maxRun) maxRun = run; }
                            else run = 0;
                        }
                        const u32 ticks = maxRun + 1;
                        const bool pad = len > 0 && (s[0] == u'`' || s[len - 1] == u'`' || (s[0] == u' ' && s[len - 1] == u' '));
                        for (u32 i = 0; i < ticks; ++i) SArray_Push(out, u'`');
                        if (pad) SArray_Push(out, u' ');
                        for (u32 i = 0; i < len; ++i)
                        {
                            if (inTableCell && s[i] == u'|') SArray_Push(out, u'\\');
                            SArray_Push(out, s[i]);
                        }
                        if (pad) SArray_Push(out, u' ');
                        for (u32 i = 0; i < ticks; ++i) SArray_Push(out, u'`');
                    };

                    u32 pos = 0;
                    for (u32 i = 0; i < rich.SpanCount; ++i)
                    {
                        const Span& s = rich.Spans[i];
                        if (pos < s.Start)
                        {
                            writeEscaped(rich.Text + pos, s.Start - pos, pos == 0);
                            pos = s.Start;
                        }
                        const bool hasLink = (s.Marks & Mark::Link) != 0;
                        const bool hasBold = (s.Marks & Mark::Bold) != 0;
                        const bool hasItalic = (s.Marks & Mark::Italic) != 0;
                        const bool hasStrike = (s.Marks & Mark::Strike) != 0;
                        const bool hasCode = (s.Marks & Mark::Code) != 0;

                        if (hasLink) SArray_Push(out, u'[');
                        if (hasBold) PushLiteral(out, S("**"));
                        if (hasItalic) SArray_Push(out, u'*');
                        if (hasStrike) PushLiteral(out, S("~~"));
                        if (hasCode) writeCode(rich.Text + s.Start, s.End - s.Start);
                        else writeEscaped(rich.Text + s.Start, s.End - s.Start, false);
                        if (hasStrike) PushLiteral(out, S("~~"));
                        if (hasItalic) SArray_Push(out, u'*');
                        if (hasBold) PushLiteral(out, S("**"));
                        if (hasLink)
                        {
                            PushLiteral(out, S("]("));
                            const SChar* url = UrlOf(doc, s.UrlId);
                            PushLiteral(out, url);
                            SArray_Push(out, u')');
                        }
                        pos = s.End;
                    }
                    if (pos < rich.Length) writeEscaped(rich.Text + pos, rich.Length - pos, pos == 0);
                }

                void SerializeBlock(const Doc& doc, const Block& b, SArray<SChar>* out)
                {
                    const auto writeQuotePrefix = [&]()
                    {
                        for (u8 q = 0; q < b.QuoteDepth; ++q) PushLiteral(out, S("> "));
                    };

                    writeQuotePrefix();
                    switch (b.Kind)
                    {
                    case NodeKind::Paragraph:
                        SerializeRich(doc, b.Content, out, false, true);
                        break;
                    case NodeKind::Heading:
                    {
                        const u8 lvl = max((u8)1, min(b.Level, (u8)6));
                        for (u8 k = 0; k < lvl; ++k) SArray_Push(out, u'#');
                        SArray_Push(out, u' ');
                        SerializeRich(doc, b.Content, out, false, false);
                        break;
                    }
                    case NodeKind::BulletItem:
                        for (u8 d = 0; d < b.ListDepth; ++d) PushLiteral(out, S("  "));
                        PushLiteral(out, S("- "));
                        SerializeRich(doc, b.Content, out, false, false);
                        break;
                    case NodeKind::OrderedItem:
                        for (u8 d = 0; d < b.ListDepth; ++d) PushLiteral(out, S("  "));
                        PushUint(out, max(1u, b.Number));
                        SArray_Push(out, b.Parenthesis ? u')' : u'.');
                        SArray_Push(out, u' ');
                        SerializeRich(doc, b.Content, out, false, false);
                        break;
                    case NodeKind::TaskItem:
                        for (u8 d = 0; d < b.ListDepth; ++d) PushLiteral(out, S("  "));
                        PushLiteral(out, b.Checked ? S("- [x] ") : S("- [ ] "));
                        SerializeRich(doc, b.Content, out, false, false);
                        break;
                    case NodeKind::Rule:
                        PushLiteral(out, S("---"));
                        break;
                    case NodeKind::Image:
                        PushLiteral(out, S("!["));
                        PushChars(out, b.ImageAlt.Data, b.ImageAlt.Length);
                        PushLiteral(out, S("]("));
                        PushChars(out, b.ImageUrl.Data, b.ImageUrl.Length);
                        SArray_Push(out, u')');
                        break;
                    case NodeKind::CodeBlock:
                    {
                        u32 maxTicks = 2;
                        u32 run = 0;
                        for (u32 i = 0; i < b.Content.Length; ++i)
                        {
                            if (b.Content.Text[i] == u'`') { ++run; if (run > maxTicks) maxTicks = run; }
                            else run = 0;
                        }
                        const u32 fence = maxTicks + 1;
                        for (u32 i = 0; i < fence; ++i) SArray_Push(out, u'`');
                        PushChars(out, b.Language.Data, b.Language.Length);
                        SArray_Push(out, u'\n');
                        if (b.Content.Length)
                        {
                            u32 start = 0;
                            for (u32 i = 0; i <= b.Content.Length; ++i)
                            {
                                if (i == b.Content.Length || b.Content.Text[i] == u'\n')
                                {
                                    writeQuotePrefix();
                                    PushChars(out, b.Content.Text + start, i - start);
                                    SArray_Push(out, u'\n');
                                    start = i + 1;
                                }
                            }
                        }
                        writeQuotePrefix();
                        for (u32 i = 0; i < fence; ++i) SArray_Push(out, u'`');
                        break;
                    }
                    case NodeKind::Table:
                    {
                        const u32 cols = b.Table.ColumnCount;
                        const u32 rows = b.Table.RowCount;
                        if (!cols || !rows) break;
                        const auto writeRow = [&](u32 r)
                        {
                            if (r) { SArray_Push(out, u'\n'); writeQuotePrefix(); }
                            SArray_Push(out, u'|');
                            for (u32 c = 0; c < cols; ++c)
                            {
                                SArray_Push(out, u' ');
                                SerializeRich(doc, b.Table.Cell(r, c), out, true, false);
                                PushLiteral(out, S(" |"));
                            }
                        };
                        writeRow(0);
                        SArray_Push(out, u'\n');
                        writeQuotePrefix();
                        SArray_Push(out, u'|');
                        for (u32 c = 0; c < cols; ++c)
                        {
                            switch (b.Table.Aligns[c])
                            {
                            case Align::Left: PushLiteral(out, S(" :--- |")); break;
                            case Align::Center: PushLiteral(out, S(" :---: |")); break;
                            case Align::Right: PushLiteral(out, S(" ---: |")); break;
                            default: PushLiteral(out, S(" --- |")); break;
                            }
                        }
                        for (u32 r = 1; r < rows; ++r) writeRow(r);
                        break;
                    }
                    }
                }
            }

            namespace InputRules
            {
                bool TryBlockRuleOnSpace(Doc* doc, u32 blockIndex)
                {
                    const Block& b = doc->Blocks.Data[blockIndex];
                    if (b.Kind != NodeKind::Paragraph && b.Kind != NodeKind::BulletItem) return false;
                    const u32 cursor = doc->Sel.Focus.Offset;
                    if (!doc->Sel.IsEmpty() || doc->Sel.Focus.Block != blockIndex || cursor == 0 || cursor > b.Content.Length) return false;
                    if (b.Content.Text[cursor - 1] != u' ') return false;

                    const SChar* text = b.Content.Text;
                    const u32 prefixLen = cursor - 1;
                    if (prefixLen == 0) return false;

                    Block next = b;
                    next.ContentRevision++;
                    bool matched = false;

                    if (b.Kind == NodeKind::BulletItem && prefixLen == 3 && text[0] == u'[' && text[2] == u']'
                        && (text[1] == u' ' || text[1] == u'x' || text[1] == u'X'))
                    {
                        next.Kind = NodeKind::TaskItem;
                        next.Checked = text[1] != u' ';
                        matched = true;
                    }
                    else if (b.Kind == NodeKind::Paragraph)
                    {
                        if (prefixLen <= 6)
                        {
                            bool allHash = true;
                            for (u32 i = 0; i < prefixLen; ++i) allHash &= text[i] == u'#';
                            if (allHash)
                            {
                                next.Kind = NodeKind::Heading;
                                next.Level = (u8)prefixLen;
                                matched = true;
                            }
                        }
                        if (!matched && prefixLen == 1 && (text[0] == u'-' || text[0] == u'*' || text[0] == u'+'))
                        {
                            next.Kind = NodeKind::BulletItem;
                            next.ListDepth = 0;
                            matched = true;
                        }
                        if (!matched && prefixLen == 1 && text[0] == u'>' && b.QuoteDepth + 1 < MaxDepth)
                        {
                            next.QuoteDepth = (u8)(b.QuoteDepth + 1);
                            matched = true;
                        }
                        if (!matched && prefixLen >= 2 && (text[prefixLen - 1] == u'.' || text[prefixLen - 1] == u')'))
                        {
                            bool allDigits = true;
                            u32 num = 0;
                            for (u32 i = 0; i + 1 < prefixLen; ++i)
                            {
                                if (!SChar_IsDigitAscii(text[i])) { allDigits = false; break; }
                                num = min(999999u, num * 10 + (u32)(text[i] - u'0'));
                            }
                            if (allDigits)
                            {
                                next.Kind = NodeKind::OrderedItem;
                                next.ListDepth = 0;
                                next.Number = max(1u, num);
                                next.Parenthesis = text[prefixLen - 1] == u')';
                                matched = true;
                            }
                        }
                        if (!matched && prefixLen == 5 && text[0] == u'-' && text[1] == u' ' && text[2] == u'[' && text[4] == u']'
                            && (text[3] == u' ' || text[3] == u'x' || text[3] == u'X'))
                        {
                            next.Kind = NodeKind::TaskItem;
                            next.ListDepth = 0;
                            next.Checked = text[3] != u' ';
                            matched = true;
                        }
                        if (!matched && prefixLen >= 3 && text[0] == u'`' && text[1] == u'`' && text[2] == u'`')
                        {
                            next.Kind = NodeKind::CodeBlock;
                            next.Language = DocOps::CopyView(doc->DataArena, text + 3, prefixLen - 3);
                            matched = true;
                        }
                        if (!matched && prefixLen == 3 && ((text[0] == u'-' && text[1] == u'-' && text[2] == u'-')
                            || (text[0] == u'*' && text[1] == u'*' && text[2] == u'*')
                            || (text[0] == u'_' && text[1] == u'_' && text[2] == u'_'))
                            && cursor == b.Content.Length)
                        {
                            Block rule = DocOps::MakeEmptyBlock(doc, NodeKind::Rule);
                            rule.QuoteDepth = b.QuoteDepth;
                            Block after = DocOps::MakeEmptyBlock(doc, NodeKind::Paragraph);
                            after.QuoteDepth = b.QuoteDepth;
                            const Block pair[2] = { rule, after };
                            const Pos pos = { blockIndex + 1, 0, 0, 0 };
                            History::Commit(doc, blockIndex, 1, pair, 2, { pos, pos }, false);
                            return true;
                        }
                    }

                    if (!matched) return false;
                    next.Content = DocOps::SliceRich(doc->DataArena, b.Content, cursor, b.Content.Length);
                    if (next.Kind == NodeKind::CodeBlock) next.Content = DocOps::CopyRich(doc->DataArena, next.Content.Text, next.Content.Length, nullptr, 0);
                    const Pos pos = { blockIndex, 0, 0, 0 };
                    History::Commit(doc, blockIndex, 1, &next, 1, { pos, pos }, false);
                    return true;
                }

                bool TryInlineRule(Doc* doc, u32 blockIndex, u32 row, u32 col)
                {
                    const Block& b = doc->Blocks.Data[blockIndex];
                    if (b.Kind == NodeKind::CodeBlock || b.Kind == NodeKind::Rule || b.Kind == NodeKind::Image) return false;
                    if (!doc->Sel.IsEmpty() || doc->Sel.Focus.Block != blockIndex) return false;
                    const RichText& rich = DocOps::CellAt(b, row, col);
                    const u32 cursor = doc->Sel.Focus.Offset;
                    if (cursor < 3 || cursor > rich.Length) return false;

                    u8 marksAtEnd = 0;
                    u32 urlAtEnd = UINT32_MAX;
                    DocOps::MarksAt(rich, cursor, true, &marksAtEnd, &urlAtEnd);
                    if (marksAtEnd & Mark::Code) return false;

                    const SChar ch = rich.Text[cursor - 1];
                    u32 delimLen = 0;
                    u8 mark = 0;
                    if (ch == u'`')
                    {
                        delimLen = 1;
                        mark = Mark::Code;
                    }
                    else if (ch == u'~' && cursor >= 5 && rich.Text[cursor - 2] == u'~')
                    {
                        delimLen = 2;
                        mark = Mark::Strike;
                    }
                    else if (ch == u'*')
                    {
                        if (cursor >= 5 && rich.Text[cursor - 2] == u'*')
                        {
                            delimLen = 2;
                            mark = Mark::Bold;
                        }
                        else
                        {
                            delimLen = 1;
                            mark = Mark::Italic;
                        }
                    }
                    else return false;

                    const u32 closeStart = cursor - delimLen;
                    if (closeStart == 0 || rich.Text[closeStart - 1] == u' ') return false;

                    u32 openStart = UINT32_MAX;
                    for (u32 i = closeStart; i >= delimLen;)
                    {
                        --i;
                        if (delimLen == 2)
                        {
                            if (i > 0 && rich.Text[i] == ch && rich.Text[i - 1] == ch)
                            {
                                if (i - 1 + 2 < closeStart && rich.Text[i + 1] != u' ')
                                {
                                    openStart = i - 1;
                                    break;
                                }
                            }
                        }
                        else
                        {
                            if (rich.Text[i] == ch && (i == 0 || rich.Text[i - 1] != ch) && (i + 1 >= closeStart || rich.Text[i + 1] != ch))
                            {
                                if (i + 1 < closeStart && rich.Text[i + 1] != u' ')
                                {
                                    openStart = i;
                                    break;
                                }
                            }
                        }
                        if (i == 0) break;
                    }
                    if (openStart == UINT32_MAX) return false;

                    const RichText inner = DocOps::SliceRich(doc->DataArena, rich, openStart + delimLen, closeStart);
                    const RichText marked = DocOps::ApplyMarkRange(doc->DataArena, inner, 0, inner.Length, mark, true);
                    const RichText before = DocOps::SliceRich(doc->DataArena, rich, 0, openStart);
                    const RichText after = DocOps::SliceRich(doc->DataArena, rich, cursor, rich.Length);
                    const RichText joined = DocOps::ConcatRich(doc->DataArena, DocOps::ConcatRich(doc->DataArena, before, marked), after);

                    const Block updated = DocOps::WithCell(doc, b, row, col, joined);
                    const Pos pos = { blockIndex, row, col, openStart + inner.Length };
                    History::Commit(doc, blockIndex, 1, &updated, 1, { pos, pos }, false);
                    doc->HasTypingMarks = true;
                    doc->TypingMarks = (u8)(marksAtEnd & ~mark);
                    doc->TypingUrlId = (doc->TypingMarks & Mark::Link) ? urlAtEnd : UINT32_MAX;
                    return true;
                }
            }

            namespace Editing
            {
                bool IsWordChar(SChar c)
                {
                    return c >= 0x80 || SChar_IsDigitAscii(c) || SChar_IsLetterAscii(c) || c == u'_';
                }

                u32 StepChar(const SChar* text, u32 len, u32 offset, bool forward)
                {
                    if (forward)
                    {
                        if (offset >= len) return len;
                        u32 next = offset + 1;
                        if (next < len && SChar_IsHighSurrogate(text[offset]) && SChar_IsLowSurrogate(text[next])) ++next;
                        return next;
                    }
                    if (offset == 0) return 0;
                    u32 prev = offset - 1;
                    if (prev > 0 && SChar_IsLowSurrogate(text[prev]) && SChar_IsHighSurrogate(text[prev - 1])) --prev;
                    return prev;
                }

                u32 StepWord(const SChar* text, u32 len, u32 offset, bool forward)
                {
                    if (forward)
                    {
                        u32 i = offset;
                        while (i < len && !IsWordChar(text[i])) ++i;
                        while (i < len && IsWordChar(text[i])) ++i;
                        return i;
                    }
                    u32 i = offset;
                    while (i > 0 && !IsWordChar(text[i - 1])) --i;
                    while (i > 0 && IsWordChar(text[i - 1])) --i;
                    return i;
                }

                void SelectionBounds(const Doc& doc, Pos* outLow, Pos* outHigh)
                {
                    if (ComparePos(doc.Sel.Anchor, doc.Sel.Focus) <= 0)
                    {
                        *outLow = doc.Sel.Anchor;
                        *outHigh = doc.Sel.Focus;
                    }
                    else
                    {
                        *outLow = doc.Sel.Focus;
                        *outHigh = doc.Sel.Anchor;
                    }
                }

                bool DeleteSelection(Doc* doc, Pos* outAfter)
                {
                    Pos low = {};
                    Pos high = {};
                    SelectionBounds(*doc, &low, &high);
                    if (low == high)
                    {
                        if (outAfter) *outAfter = low;
                        return false;
                    }

                    if (low.Block == high.Block)
                    {
                        const Block& b = doc->Blocks.Data[low.Block];
                        if (b.Kind == NodeKind::Rule || b.Kind == NodeKind::Image)
                        {
                            Block repl = DocOps::MakeEmptyBlock(doc, NodeKind::Paragraph);
                            repl.QuoteDepth = b.QuoteDepth;
                            const Pos pos = { low.Block, 0, 0, 0 };
                            History::Commit(doc, low.Block, 1, &repl, 1, { pos, pos }, false);
                            if (outAfter) *outAfter = pos;
                            return true;
                        }
                        if (b.Kind == NodeKind::Table)
                        {
                            if (low.Row == high.Row && low.Col == high.Col)
                            {
                                const RichText& cell = b.Table.Cell(low.Row, low.Col);
                                const RichText edited = DocOps::SpliceRich(doc->DataArena, cell, low.Offset, high.Offset, nullptr, 0, 0, UINT32_MAX);
                                const Block updated = DocOps::WithCell(doc, b, low.Row, low.Col, edited);
                                const Pos pos = { low.Block, low.Row, low.Col, low.Offset };
                                History::Commit(doc, low.Block, 1, &updated, 1, { pos, pos }, false);
                                if (outAfter) *outAfter = pos;
                                return true;
                            }
                            Block updated = b;
                            updated.ContentRevision++;
                            const u32 total = b.Table.RowCount * b.Table.ColumnCount;
                            RichText* cells = SArena_PushArrayRaw<RichText>(doc->DataArena, total);
                            memcpy(cells, b.Table.Cells, sizeof(RichText) * total);
                            for (u32 r = low.Row; r <= high.Row && r < b.Table.RowCount; ++r)
                            {
                                const u32 cStart = r == low.Row ? low.Col : 0;
                                const u32 cEnd = r == high.Row ? high.Col : b.Table.ColumnCount - 1;
                                for (u32 c = cStart; c <= cEnd && c < b.Table.ColumnCount; ++c)
                                {
                                    const RichText& src = cells[r * b.Table.ColumnCount + c];
                                    const u32 s = (r == low.Row && c == low.Col) ? low.Offset : 0;
                                    const u32 e = (r == high.Row && c == high.Col) ? high.Offset : src.Length;
                                    cells[r * b.Table.ColumnCount + c] = DocOps::SpliceRich(doc->DataArena, src, s, e, nullptr, 0, 0, UINT32_MAX);
                                }
                            }
                            updated.Table.Cells = cells;
                            const Pos pos = { low.Block, low.Row, low.Col, low.Offset };
                            History::Commit(doc, low.Block, 1, &updated, 1, { pos, pos }, false);
                            if (outAfter) *outAfter = pos;
                            return true;
                        }
                        const RichText edited = DocOps::SpliceRich(doc->DataArena, b.Content, low.Offset, high.Offset, nullptr, 0, 0, UINT32_MAX);
                        const Block updated = DocOps::WithCell(doc, b, 0, 0, edited);
                        const Pos pos = { low.Block, 0, 0, low.Offset };
                        History::Commit(doc, low.Block, 1, &updated, 1, { pos, pos }, false);
                        if (outAfter) *outAfter = pos;
                        return true;
                    }

                    const Block& first = doc->Blocks.Data[low.Block];
                    const Block& last = doc->Blocks.Data[high.Block];
                    const u32 spanCount = high.Block - low.Block + 1;

                    if (DocOps::HasRichContent(first.Kind) && DocOps::HasRichContent(last.Kind))
                    {
                        const RichText head = DocOps::SliceRich(doc->DataArena, first.Content, 0, low.Offset);
                        const RichText tail = DocOps::SliceRich(doc->DataArena, last.Content, high.Offset, last.Content.Length);
                        Block merged = first;
                        merged.ContentRevision++;
                        merged.Content = first.Kind == NodeKind::CodeBlock
                            ? DocOps::CopyRich(doc->DataArena, DocOps::ConcatRich(doc->DataArena, head, tail).Text, head.Length + tail.Length, nullptr, 0)
                            : DocOps::ConcatRich(doc->DataArena, head, tail);
                        const Pos pos = { low.Block, 0, 0, low.Offset };
                        History::Commit(doc, low.Block, spanCount, &merged, 1, { pos, pos }, false);
                        if (outAfter) *outAfter = pos;
                        return true;
                    }

                    Block replacement = DocOps::MakeEmptyBlock(doc, NodeKind::Paragraph);
                    if (DocOps::HasRichContent(first.Kind))
                    {
                        replacement = first;
                        replacement.ContentRevision++;
                        replacement.Content = DocOps::SliceRich(doc->DataArena, first.Content, 0, low.Offset);
                    }
                    else if (DocOps::HasRichContent(last.Kind))
                    {
                        replacement = last;
                        replacement.ContentRevision++;
                        replacement.Content = DocOps::SliceRich(doc->DataArena, last.Content, high.Offset, last.Content.Length);
                    }
                    const Pos pos = { low.Block, 0, 0, DocOps::HasRichContent(first.Kind) ? low.Offset : 0 };
                    History::Commit(doc, low.Block, spanCount, &replacement, 1, { pos, pos }, false);
                    if (outAfter) *outAfter = pos;
                    return true;
                }
            }
        }

        void Init(Doc* doc)
        {
            if (!doc) return;
            DocOps::EnsureArenas(doc);
            if (!doc->Blocks.Count) SArray_Push(&doc->Blocks, DocOps::MakeEmptyBlock(doc));
            doc->Sel = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
        }

        void Release(Doc* doc)
        {
            if (!doc) return;
            SArena_Release(doc->DataArena);
            SArena_Release(doc->LayoutArena);
            SArray_ReleaseOwned(&doc->Blocks);
            SArray_ReleaseOwned(&doc->Urls);
            SArray_ReleaseOwned(&doc->UndoStack);
            SArray_ReleaseOwned(&doc->Layouts);
            SString_Release(doc->CachedMarkdown);
            *doc = {};
        }

        static void Clear(Doc* doc)
        {
            if (!doc) return;
            DocOps::EnsureArenas(doc);
            SArena_Reset(doc->DataArena);
            SArena_Reset(doc->LayoutArena);
            SArray_Clear(&doc->Blocks);
            SArray_Clear(&doc->Urls);
            SArray_Clear(&doc->Layouts);
            History::Clear(doc);
            doc->LiveDataBytes = 0;
            doc->TotalHeight = 0.0f;
            doc->NextBlockId = 1;
            doc->LayoutRevision = UINT64_MAX;
            doc->LayoutDirtyFrom = UINT32_MAX;
            doc->LayoutDirtyTo = 0;
            doc->LayoutVisTop = 0.0f;
            doc->LayoutVisBottom = -1.0f;
            SArray_Push(&doc->Blocks, DocOps::MakeEmptyBlock(doc));
            doc->Sel = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
            doc->HasTypingMarks = false;
            doc->Revision++;
            doc->CachedMarkdownRevision = UINT64_MAX;
        }

        static u32 InternUrl(Doc* doc, const SChar* url, u32 length)
        {
            DocOps::EnsureArenas(doc);
            if (!url || !length) return UINT32_MAX;
            for (u32 i = 0; i < doc->Urls.Count; ++i)
            {
                if (doc->Urls.Data[i].Length == length && SStr_EqualsCounted(doc->Urls.Data[i].Data, length, url, length))
                    return i;
            }
            const TextView copy = DocOps::CopyView(doc->DataArena, url, length);
            SArray_Push(&doc->Urls, copy);
            return doc->Urls.Count - 1;
        }

        const SChar* UrlOf(const Doc& doc, u32 urlId)
        {
            return urlId < doc.Urls.Count ? doc.Urls.Data[urlId].Data : S("");
        }

        void Parse(Doc* doc, const SChar* markdown, u32 length)
        {
            if (!doc) return;
            Clear(doc);
            if (!markdown || !length) return;

            SArray_Clear(&doc->Blocks);
            doc->NextBlockId = 1;
            Document parsed = {};
            Update(&parsed, markdown, length, { 0, 0, length }, false);

            const Line* lines = parsed.Lines.Data;
            const u32 count = parsed.Lines.Count;

            for (u32 i = 0; i < count;)
            {
                const Line& line = lines[i];
                if (line.Kind == BlockKind::Blank || line.Kind == BlockKind::Definition || line.Kind == BlockKind::SetextUnderline || line.Kind == BlockKind::FenceClose)
                {
                    ++i;
                    continue;
                }

                u8 quoteDepth = 0;
                NodeKind listKind = NodeKind::Paragraph;
                u8 listDepth = 0;
                u32 listNumber = 1;
                bool listParen = false;
                Codec::CountContainers(line, &quoteDepth, &listKind, &listDepth, &listNumber, &listParen);

                if (line.Kind == BlockKind::Rule)
                {
                    Block b = DocOps::MakeEmptyBlock(doc, NodeKind::Rule);
                    b.QuoteDepth = quoteDepth;
                    SArray_Push(&doc->Blocks, b);
                    ++i;
                    continue;
                }

                if (line.Kind == BlockKind::FenceOpen || line.Kind == BlockKind::Code)
                {
                    Block b = DocOps::MakeEmptyBlock(doc, NodeKind::CodeBlock);
                    b.QuoteDepth = quoteDepth;
                    const SArenaTemp scratch = SArena_BeginScratch();
                    SArray<SChar> code = SArray_Make<SChar>(scratch.Arena, 128);
                    if (line.Kind == BlockKind::FenceOpen)
                    {
                        u32 ls = line.Start + line.TextStart;
                        u32 le = line.Start + line.TextEnd;
                        while (ls < le && (markdown[ls] == u' ' || markdown[ls] == u'\t')) ++ls;
                        u32 wordEnd = ls;
                        while (wordEnd < le && markdown[wordEnd] != u' ' && markdown[wordEnd] != u'\t') ++wordEnd;
                        b.Language = DocOps::CopyView(doc->DataArena, markdown + ls, wordEnd - ls);
                        ++i;
                    }
                    bool firstCodeLine = true;
                    while (i < count && lines[i].Kind == BlockKind::Code)
                    {
                        if (!firstCodeLine) SArray_Push(&code, u'\n');
                        firstCodeLine = false;
                        const u32 cs = lines[i].Start + lines[i].TextStart;
                        const u32 ce = lines[i].Start + lines[i].TextEnd;
                        Codec::PushChars(&code, markdown + cs, ce - cs);
                        ++i;
                    }
                    if (i < count && lines[i].Kind == BlockKind::FenceClose) ++i;
                    b.Content = DocOps::CopyRich(doc->DataArena, code.Data, code.Count, nullptr, 0);
                    SArena_EndScratch(scratch);
                    SArray_Push(&doc->Blocks, b);
                    continue;
                }

                if (line.Kind == BlockKind::TableHeader && i + 1 < count && lines[i + 1].Kind == BlockKind::TableDelimiter)
                {
                    TextRange headerCells[MaxColumns] = {};
                    const u32 cols = max(1u, SplitCells(markdown, line, headerCells));
                    TextRange delimCells[MaxColumns] = {};
                    const u32 dCols = SplitCells(markdown, lines[i + 1], delimCells);

                    u32 rowEnd = i + 2;
                    while (rowEnd < count && lines[rowEnd].Kind == BlockKind::TableRow) ++rowEnd;
                    const u32 bodyRows = rowEnd - (i + 2);
                    const u32 totalRows = max(2u, 1u + bodyRows);

                    Block b = DocOps::MakeTableBlock(doc, cols, totalRows);
                    b.QuoteDepth = quoteDepth;
                    for (u32 c = 0; c < cols; ++c)
                        b.Table.Aligns[c] = c < dCols ? Codec::ParseColumnAlign(markdown, delimCells[c]) : Align::None;

                    RichText* cells = (RichText*)b.Table.Cells;
                    {
                        const InlineBlock& inlines = InlinesOf(&parsed, markdown, i);
                        for (u32 c = 0; c < cols; ++c)
                            cells[c] = Codec::ParseInlineRange(doc, &parsed, markdown, inlines, headerCells[c].Start, headerCells[c].End, true, nullptr, nullptr, nullptr);
                    }
                    for (u32 r = 0; r < bodyRows; ++r)
                    {
                        const u32 lineIdx = i + 2 + r;
                        TextRange rowCells[MaxColumns] = {};
                        const u32 rc = SplitCells(markdown, lines[lineIdx], rowCells);
                        const InlineBlock& inlines = InlinesOf(&parsed, markdown, lineIdx);
                        for (u32 c = 0; c < cols; ++c)
                        {
                            if (c < rc)
                                cells[(r + 1) * cols + c] = Codec::ParseInlineRange(doc, &parsed, markdown, inlines, rowCells[c].Start, rowCells[c].End, true, nullptr, nullptr, nullptr);
                        }
                    }
                    SArray_Push(&doc->Blocks, b);
                    i = rowEnd;
                    continue;
                }

                if (line.Kind == BlockKind::Heading)
                {
                    u32 end = i + 1;
                    while (end < count && lines[end].Kind == BlockKind::Heading && lines[end].Continues) ++end;
                    const InlineBlock& inlines = InlinesOf(&parsed, markdown, i);
                    const u32 rs = lines[i].Start + lines[i].TextStart;
                    const u32 re = lines[end - 1].Start + lines[end - 1].TextEnd;
                    Block b = DocOps::MakeEmptyBlock(doc, NodeKind::Heading);
                    b.Level = max((u8)1, min(line.Level, (u8)6));
                    b.QuoteDepth = quoteDepth;
                    b.Content = Codec::ParseInlineRange(doc, &parsed, markdown, inlines, rs, re, false, nullptr, nullptr, nullptr);
                    SArray_Push(&doc->Blocks, b);
                    i = end;
                    continue;
                }

                const LineRange para = ParagraphOf(parsed, i);
                const InlineBlock& inlines = InlinesOf(&parsed, markdown, i);
                const u32 rs = lines[para.First].Start + lines[para.First].TextStart;
                const u32 re = lines[para.End - 1].Start + lines[para.End - 1].TextEnd;

                bool onlyImage = false;
                TextView imgUrl = {};
                TextView imgAlt = {};
                const RichText rich = Codec::ParseInlineRange(doc, &parsed, markdown, inlines, rs, re, false,
                    listKind == NodeKind::Paragraph ? &onlyImage : nullptr, &imgUrl, &imgAlt);

                if (onlyImage)
                {
                    Block b = DocOps::MakeEmptyBlock(doc, NodeKind::Image);
                    b.QuoteDepth = quoteDepth;
                    b.ImageUrl = imgUrl;
                    b.ImageAlt = imgAlt;
                    SArray_Push(&doc->Blocks, b);
                }
                else
                {
                    Block b = DocOps::MakeEmptyBlock(doc, listKind);
                    b.QuoteDepth = quoteDepth;
                    b.ListDepth = listDepth;
                    b.Number = listNumber;
                    b.Parenthesis = listParen;
                    b.Checked = line.Checked;
                    b.Content = rich;
                    SArray_Push(&doc->Blocks, b);
                }
                i = max(i + 1, para.End);
            }

            Release(&parsed);
            if (!doc->Blocks.Count) SArray_Push(&doc->Blocks, DocOps::MakeEmptyBlock(doc));
            DocOps::RenumberLists(doc);
            doc->LiveDataBytes = doc->DataArena->Used;
            doc->Sel = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
            doc->Revision++;
            doc->CachedMarkdownRevision = UINT64_MAX;
        }

        static void SerializeInto(const Doc& doc, SArray<SChar>* out)
        {
            for (u32 i = 0; i < doc.Blocks.Count; ++i)
            {
                if (i)
                {
                    const Block& prev = doc.Blocks.Data[i - 1];
                    const Block& cur = doc.Blocks.Data[i];
                    const bool tightList = DocOps::IsListKind(prev.Kind) && DocOps::IsListKind(cur.Kind) && prev.QuoteDepth == cur.QuoteDepth;
                    Codec::PushLiteral(out, tightList ? S("\n") : S("\n\n"));
                }
                Codec::SerializeBlock(doc, doc.Blocks.Data[i], out);
            }
        }

        SString Serialize(const Doc& doc, SArena* arena)
        {
            const SArenaTemp scratch = SArena_BeginScratch(arena);
            SArray<SChar> out = SArray_Make<SChar>(scratch.Arena, Codec::EstimateChars(doc));
            SerializeInto(doc, &out);
            const SString result = SString_Make(arena, out.Count + 1, out.Data, out.Count);
            SArena_EndScratch(scratch);
            return result;
        }

        const SChar* CachedMarkdown(Doc* doc, u32* outLength)
        {
            if (!doc)
            {
                if (outLength) *outLength = 0;
                return S("");
            }
            if (doc->CachedMarkdownRevision != doc->Revision)
            {
                const u32 estimate = Codec::EstimateChars(*doc);
                const auto store = [doc](const SChar* data, u32 count)
                {
                    if (!doc->CachedMarkdown.Data) doc->CachedMarkdown = SString_MakeGrowable(max(64u, count + max(64u, count / 16)));
                    SString_Clear(doc->CachedMarkdown);
                    if (count) SString_InsertRange(doc->CachedMarkdown, 0, data, count);
                    doc->CachedMarkdownRevision = doc->Revision;
                };
                if (estimate <= 4096)
                {
                    const SArenaTemp scratch = SArena_BeginScratch();
                    SArray<SChar> out = SArray_Make<SChar>(scratch.Arena, estimate);
                    SerializeInto(*doc, &out);
                    store(out.Data, out.Count);
                    SArena_EndScratch(scratch);
                }
                else
                {
                    SArray<SChar> out = SArray_MakeOwned<SChar>(estimate, "wysiwyg serialize");
                    SerializeInto(*doc, &out);
                    store(out.Data, out.Count);
                    SArray_ReleaseOwned(&out);
                }
            }
            if (outLength) *outLength = doc->CachedMarkdown.Data ? doc->CachedMarkdown.Data->Length : 0;
            return doc->CachedMarkdown.Data ? doc->CachedMarkdown.Data->Base : S("");
        }

        SString PlainText(const Doc& doc, SArena* arena)
        {
            const SArenaTemp scratch = SArena_BeginScratch(arena);
            SArray<SChar> out = SArray_Make<SChar>(scratch.Arena, VisibleLength(doc) + doc.Blocks.Count + 16);
            for (u32 i = 0; i < doc.Blocks.Count; ++i)
            {
                if (i) SArray_Push(&out, u'\n');
                const Block& b = doc.Blocks.Data[i];
                if (b.Kind == NodeKind::Rule) continue;
                if (b.Kind == NodeKind::Image)
                {
                    Codec::PushChars(&out, b.ImageAlt.Data, b.ImageAlt.Length);
                    continue;
                }
                if (b.Kind == NodeKind::Table)
                {
                    for (u32 r = 0; r < b.Table.RowCount; ++r)
                    {
                        if (r) SArray_Push(&out, u'\n');
                        for (u32 c = 0; c < b.Table.ColumnCount; ++c)
                        {
                            if (c) SArray_Push(&out, u'\t');
                            const RichText& cell = b.Table.Cell(r, c);
                            Codec::PushChars(&out, cell.Text, cell.Length);
                        }
                    }
                    continue;
                }
                Codec::PushChars(&out, b.Content.Text, b.Content.Length);
            }
            const SString res = SString_Make(arena, out.Count + 1, out.Data, out.Count);
            SArena_EndScratch(scratch);
            return res;
        }

        SString SelectedPlainText(const Doc& doc, SArena* arena)
        {
            if (doc.Sel.IsEmpty() || !doc.Blocks.Count) return SString_MakeEmpty(arena, 1);
            Pos low = {};
            Pos high = {};
            Editing::SelectionBounds(doc, &low, &high);

            const SArenaTemp scratch = SArena_BeginScratch(arena);
            SArray<SChar> out = SArray_Make<SChar>(scratch.Arena, 128);
            for (u32 bi = low.Block; bi <= high.Block && bi < doc.Blocks.Count; ++bi)
            {
                if (bi > low.Block) SArray_Push(&out, u'\n');
                const Block& b = doc.Blocks.Data[bi];
                if (b.Kind == NodeKind::Rule) continue;
                if (b.Kind == NodeKind::Image)
                {
                    Codec::PushChars(&out, b.ImageAlt.Data, b.ImageAlt.Length);
                    continue;
                }
                if (b.Kind == NodeKind::Table)
                {
                    const u32 rStart = bi == low.Block ? low.Row : 0;
                    const u32 rEnd = bi == high.Block ? high.Row : b.Table.RowCount - 1;
                    for (u32 r = rStart; r <= rEnd && r < b.Table.RowCount; ++r)
                    {
                        if (r > rStart) SArray_Push(&out, u'\n');
                        const u32 cStart = (bi == low.Block && r == low.Row) ? low.Col : 0;
                        const u32 cEnd = (bi == high.Block && r == high.Row) ? high.Col : b.Table.ColumnCount - 1;
                        for (u32 c = cStart; c <= cEnd && c < b.Table.ColumnCount; ++c)
                        {
                            if (c > cStart) SArray_Push(&out, u'\t');
                            const RichText& cell = b.Table.Cell(r, c);
                            const u32 s = (bi == low.Block && r == low.Row && c == low.Col) ? min(low.Offset, cell.Length) : 0;
                            const u32 e = (bi == high.Block && r == high.Row && c == high.Col) ? min(high.Offset, cell.Length) : cell.Length;
                            if (e > s) Codec::PushChars(&out, cell.Text + s, e - s);
                        }
                    }
                    continue;
                }
                const u32 s = bi == low.Block ? min(low.Offset, b.Content.Length) : 0;
                const u32 e = bi == high.Block ? min(high.Offset, b.Content.Length) : b.Content.Length;
                if (e > s) Codec::PushChars(&out, b.Content.Text + s, e - s);
            }
            const SString res = SString_Make(arena, out.Count + 1, out.Data, out.Count);
            SArena_EndScratch(scratch);
            return res;
        }

        SString SelectedMarkdown(const Doc& doc, SArena* arena)
        {
            if (doc.Sel.IsEmpty() || !doc.Blocks.Count) return SString_MakeEmpty(arena, 1);
            Pos low = {};
            Pos high = {};
            Editing::SelectionBounds(doc, &low, &high);

            const SArenaTemp scratch = SArena_BeginScratch(arena);
            SArray<SChar> out = SArray_Make<SChar>(scratch.Arena, 128);
            if (low.Block == high.Block)
            {
                const Block& b = doc.Blocks.Data[low.Block];
                if (DocOps::HasRichContent(b.Kind) && b.Kind != NodeKind::CodeBlock)
                {
                    const bool whole = low.Offset == 0 && high.Offset >= b.Content.Length;
                    if (whole) Codec::SerializeBlock(doc, b, &out);
                    else
                    {
                        const RichText slice = DocOps::SliceRich(scratch.Arena, b.Content, low.Offset, high.Offset);
                        Codec::SerializeRich(doc, slice, &out, false, false);
                    }
                }
                else if (b.Kind == NodeKind::CodeBlock)
                {
                    const u32 s = min(low.Offset, b.Content.Length);
                    const u32 e = min(high.Offset, b.Content.Length);
                    if (s == 0 && e == b.Content.Length) Codec::SerializeBlock(doc, b, &out);
                    else Codec::PushChars(&out, b.Content.Text + s, e - s);
                }
                else if (b.Kind == NodeKind::Table && low.Row == high.Row && low.Col == high.Col)
                {
                    const RichText slice = DocOps::SliceRich(scratch.Arena, b.Table.Cell(low.Row, low.Col), low.Offset, high.Offset);
                    Codec::SerializeRich(doc, slice, &out, false, false);
                }
                else
                {
                    Codec::SerializeBlock(doc, b, &out);
                }
            }
            else
            {
                for (u32 bi = low.Block; bi <= high.Block && bi < doc.Blocks.Count; ++bi)
                {
                    if (bi > low.Block)
                    {
                        const Block& prev = doc.Blocks.Data[bi - 1];
                        const Block& cur = doc.Blocks.Data[bi];
                        const bool tightList = DocOps::IsListKind(prev.Kind) && DocOps::IsListKind(cur.Kind) && prev.QuoteDepth == cur.QuoteDepth;
                        Codec::PushLiteral(&out, tightList ? S("\n") : S("\n\n"));
                    }
                    Block b = doc.Blocks.Data[bi];
                    if (bi == low.Block && DocOps::HasRichContent(b.Kind))
                        b.Content = DocOps::SliceRich(scratch.Arena, b.Content, low.Offset, b.Content.Length);
                    else if (bi == high.Block && DocOps::HasRichContent(b.Kind))
                        b.Content = DocOps::SliceRich(scratch.Arena, b.Content, 0, high.Offset);
                    Codec::SerializeBlock(doc, b, &out);
                }
            }
            const SString res = SString_Make(arena, out.Count + 1, out.Data, out.Count);
            SArena_EndScratch(scratch);
            return res;
        }

        u32 VisibleLength(const Doc& doc)
        {
            u32 len = 0;
            for (u32 i = 0; i < doc.Blocks.Count; ++i)
            {
                if (i) ++len;
                len += DocOps::BlockVisibleLength(doc.Blocks.Data[i]);
            }
            return len;
        }

        u32 PosToOffset(const Doc& doc, Pos pos)
        {
            if (!doc.Blocks.Count) return 0;
            pos = ClampPos(doc, pos);
            u32 offset = 0;
            for (u32 i = 0; i < pos.Block; ++i)
                offset += DocOps::BlockVisibleLength(doc.Blocks.Data[i]) + 1;

            const Block& b = doc.Blocks.Data[pos.Block];
            if (b.Kind == NodeKind::Rule) return offset;
            if (b.Kind == NodeKind::Image) return offset + (pos.Offset ? b.ImageAlt.Length : 0);
            if (b.Kind == NodeKind::Table)
            {
                for (u32 r = 0; r < b.Table.RowCount; ++r)
                {
                    if (r) ++offset;
                    for (u32 c = 0; c < b.Table.ColumnCount; ++c)
                    {
                        if (c) ++offset;
                        if (r == pos.Row && c == pos.Col) return offset + min(pos.Offset, b.Table.Cell(r, c).Length);
                        offset += b.Table.Cell(r, c).Length;
                    }
                }
                return offset;
            }
            return offset + min(pos.Offset, b.Content.Length);
        }

        Pos OffsetToPos(const Doc& doc, u32 offset)
        {
            if (!doc.Blocks.Count) return {};
            u32 cursor = 0;
            for (u32 bi = 0; bi < doc.Blocks.Count; ++bi)
            {
                const Block& b = doc.Blocks.Data[bi];
                const u32 blen = DocOps::BlockVisibleLength(b);
                if (offset <= cursor + blen || bi + 1 == doc.Blocks.Count)
                {
                    const u32 rel = min(offset - min(offset, cursor), blen);
                    if (b.Kind == NodeKind::Rule) return { bi, 0, 0, 0 };
                    if (b.Kind == NodeKind::Image) return { bi, 0, 0, rel ? 1u : 0u };
                    if (b.Kind == NodeKind::Table)
                    {
                        u32 t = 0;
                        for (u32 r = 0; r < b.Table.RowCount; ++r)
                        {
                            if (r) ++t;
                            for (u32 c = 0; c < b.Table.ColumnCount; ++c)
                            {
                                if (c) ++t;
                                const u32 clen = b.Table.Cell(r, c).Length;
                                if (rel <= t + clen || (r + 1 == b.Table.RowCount && c + 1 == b.Table.ColumnCount))
                                    return { bi, r, c, min(rel - min(rel, t), clen) };
                                t += clen;
                            }
                        }
                    }
                    return { bi, 0, 0, min(rel, b.Content.Length) };
                }
                cursor += blen + 1;
            }
            return DocOps::BlockEndPos(doc.Blocks.Data[doc.Blocks.Count - 1], doc.Blocks.Count - 1);
        }

        static i32 ComparePos(Pos a, Pos b)
        {
            if (a.Block != b.Block) return a.Block < b.Block ? -1 : 1;
            if (a.Row != b.Row) return a.Row < b.Row ? -1 : 1;
            if (a.Col != b.Col) return a.Col < b.Col ? -1 : 1;
            if (a.Offset != b.Offset) return a.Offset < b.Offset ? -1 : 1;
            return 0;
        }

        static Pos ClampPos(const Doc& doc, Pos pos)
        {
            if (!doc.Blocks.Count) return {};
            if (pos.Block >= doc.Blocks.Count) pos.Block = doc.Blocks.Count - 1;
            const Block& b = doc.Blocks.Data[pos.Block];
            if (b.Kind == NodeKind::Table && b.Table.RowCount && b.Table.ColumnCount)
            {
                pos.Row = min(pos.Row, b.Table.RowCount - 1);
                pos.Col = min(pos.Col, b.Table.ColumnCount - 1);
                pos.Offset = min(pos.Offset, b.Table.Cell(pos.Row, pos.Col).Length);
                return pos;
            }
            pos.Row = 0;
            pos.Col = 0;
            if (DocOps::IsAtomicKind(b.Kind)) pos.Offset = min(pos.Offset, 1u);
            else pos.Offset = min(pos.Offset, b.Content.Length);
            return pos;
        }

        static void NormalizeSelection(Doc* doc)
        {
            if (!doc || !doc->Blocks.Count) return;
            doc->Sel.Anchor = ClampPos(*doc, doc->Sel.Anchor);
            doc->Sel.Focus = ClampPos(*doc, doc->Sel.Focus);
        }

        bool CanUndo(const Doc& doc) { return doc.UndoPos > 0; }
        bool CanRedo(const Doc& doc) { return doc.UndoPos < doc.UndoStack.Count; }

        bool Undo(Doc* doc)
        {
            if (!doc || !CanUndo(*doc)) return false;
            const HistoryEntry& e = doc->UndoStack.Data[--doc->UndoPos];
            History::ApplyBlocks(doc, e.FirstBlock, e.AfterCount, e.Before, e.BeforeCount);
            doc->Sel = e.BeforeSel;
            NormalizeSelection(doc);
            return true;
        }

        bool Redo(Doc* doc)
        {
            if (!doc || !CanRedo(*doc)) return false;
            const HistoryEntry& e = doc->UndoStack.Data[doc->UndoPos++];
            History::ApplyBlocks(doc, e.FirstBlock, e.BeforeCount, e.After, e.AfterCount);
            doc->Sel = e.AfterSel;
            NormalizeSelection(doc);
            return true;
        }

        ActiveInfo QueryActive(const Doc& doc)
        {
            ActiveInfo info = {};
            if (!doc.Blocks.Count) return info;
            const Pos focus = ClampPos(doc, doc.Sel.Focus);
            const Block& b = doc.Blocks.Data[focus.Block];
            info.Block = b.Kind;
            info.HeadingLevel = b.Kind == NodeKind::Heading ? b.Level : 0;
            info.QuoteDepth = b.QuoteDepth;
            info.ListDepth = DocOps::IsListKind(b.Kind) ? b.ListDepth : 0;
            info.TaskChecked = b.Kind == NodeKind::TaskItem && b.Checked;
            info.InTable = b.Kind == NodeKind::Table;

            if (doc.HasTypingMarks && doc.Sel.IsEmpty())
            {
                info.Marks = doc.TypingMarks;
                info.LinkUrlId = doc.TypingUrlId;
                return info;
            }

            if (b.Kind != NodeKind::CodeBlock && !DocOps::IsAtomicKind(b.Kind))
            {
                const RichText& rich = DocOps::CellAt(b, focus.Row, focus.Col);
                if (doc.Sel.IsEmpty())
                {
                    DocOps::MarksAt(rich, focus.Offset, true, &info.Marks, &info.LinkUrlId);
                }
                else
                {
                    Pos low = {};
                    Pos high = {};
                    Editing::SelectionBounds(doc, &low, &high);
                    if (low.Block == high.Block && low.Row == high.Row && low.Col == high.Col)
                    {
                        constexpr u8 c_allMarks[] = { Mark::Bold, Mark::Italic, Mark::Strike, Mark::Code, Mark::Link };
                        for (u8 m : c_allMarks)
                            if (DocOps::RangeHasMarkEverywhere(rich, low.Offset, high.Offset, m)) info.Marks |= m;
                        if (info.Marks & Mark::Link)
                        {
                            u8 dummy = 0;
                            DocOps::MarksAt(rich, low.Offset, false, &dummy, &info.LinkUrlId);
                        }
                    }
                    else
                    {
                        DocOps::MarksAt(rich, focus.Offset, true, &info.Marks, &info.LinkUrlId);
                    }
                }
            }
            return info;
        }

        bool InsertText(Doc* doc, const SChar* text, u32 length, bool applyInputRules)
        {
            if (!doc || !text || !length) return false;
            if (applyInputRules && length > 1)
            {
                bool hasEarlyTrigger = false;
                for (u32 i = 0; i + 1 < length; ++i)
                {
                    const SChar c = text[i];
                    if (c == u' ' || c == u'*' || c == u'~' || c == u'`') { hasEarlyTrigger = true; break; }
                }
                if (hasEarlyTrigger)
                {
                    u32 start = 0;
                    bool any = false;
                    for (u32 i = 0; i < length; ++i)
                    {
                        const SChar c = text[i];
                        if (c == u' ' || c == u'*' || c == u'~' || c == u'`')
                        {
                            any |= InsertText(doc, text + start, i - start + 1, true);
                            start = i + 1;
                        }
                    }
                    if (start < length) any |= InsertText(doc, text + start, length - start, true);
                    return any;
                }
            }
            DocOps::EnsureArenas(doc);
            if (!doc->Blocks.Count) Init(doc);
            NormalizeSelection(doc);

            const u8 savedMarks = doc->TypingMarks;
            const u32 savedUrlId = doc->TypingUrlId;
            const bool hadTypingMarks = doc->HasTypingMarks;

            Pos pos = doc->Sel.Focus;
            if (!doc->Sel.IsEmpty()) Editing::DeleteSelection(doc, &pos);

            const Block& b = doc->Blocks.Data[pos.Block];
            if (DocOps::IsAtomicKind(b.Kind))
            {
                Block para = DocOps::MakeEmptyBlock(doc, NodeKind::Paragraph);
                para.QuoteDepth = b.QuoteDepth;
                para.Content = DocOps::CopyRich(doc->DataArena, text, length, nullptr, 0);
                const u32 insertAt = pos.Offset ? pos.Block + 1 : pos.Block;
                const Pos after = { insertAt, 0, 0, length };
                History::Commit(doc, insertAt, 0, &para, 1, { after, after }, false);
                return true;
            }

            const RichText& target = DocOps::CellAt(b, pos.Row, pos.Col);
            u8 marks = 0;
            u32 urlId = UINT32_MAX;
            if (b.Kind != NodeKind::CodeBlock)
            {
                if (hadTypingMarks)
                {
                    marks = savedMarks;
                    urlId = savedUrlId;
                }
                else
                {
                    DocOps::MarksAt(target, pos.Offset, true, &marks, &urlId);
                    if (length == 1 && text[0] == u' ' && (marks & (Mark::Code | Mark::Link)))
                    {
                        u8 rightMarks = 0;
                        u32 rightUrl = UINT32_MAX;
                        DocOps::MarksAt(target, pos.Offset, false, &rightMarks, &rightUrl);
                        if (!(rightMarks & Mark::Code)) marks &= ~Mark::Code;
                        if (!(rightMarks & Mark::Link)) { marks &= ~Mark::Link; urlId = UINT32_MAX; }
                    }
                }
            }

            const RichText spliced = DocOps::SpliceRich(doc->DataArena, target, pos.Offset, pos.Offset, text, length, marks, urlId);
            const Block updated = DocOps::WithCell(doc, b, pos.Row, pos.Col, spliced);
            const Pos after = { pos.Block, pos.Row, pos.Col, pos.Offset + length };
            const bool coalescable = length == 1 && text[0] != u'\n';
            History::Commit(doc, pos.Block, 1, &updated, 1, { after, after }, coalescable);

            if (hadTypingMarks)
            {
                doc->HasTypingMarks = true;
                doc->TypingMarks = savedMarks;
                doc->TypingUrlId = savedUrlId;
            }

            if (applyInputRules)
            {
                const SChar last = text[length - 1];
                if (last == u' ') InputRules::TryBlockRuleOnSpace(doc, pos.Block);
                else if (last == u'*' || last == u'~' || last == u'`') InputRules::TryInlineRule(doc, pos.Block, pos.Row, pos.Col);
            }
            return true;
        }

        bool InsertNewline(Doc* doc, bool shift)
        {
            if (!doc) return false;
            DocOps::EnsureArenas(doc);
            if (!doc->Blocks.Count) Init(doc);
            NormalizeSelection(doc);

            Pos pos = doc->Sel.Focus;
            if (!doc->Sel.IsEmpty()) Editing::DeleteSelection(doc, &pos);

            const Block& b = doc->Blocks.Data[pos.Block];
            if (b.Kind == NodeKind::CodeBlock)
            {
                const SChar nl = u'\n';
                const RichText spliced = DocOps::SpliceRich(doc->DataArena, b.Content, pos.Offset, pos.Offset, &nl, 1, 0, UINT32_MAX);
                const Block updated = DocOps::WithCell(doc, b, 0, 0, spliced);
                const Pos after = { pos.Block, 0, 0, pos.Offset + 1 };
                History::Commit(doc, pos.Block, 1, &updated, 1, { after, after }, false);
                return true;
            }

            if (b.Kind == NodeKind::Table)
            {
                if (shift)
                {
                    const SChar nl = u'\n';
                    const RichText& cell = b.Table.Cell(pos.Row, pos.Col);
                    const RichText spliced = DocOps::SpliceRich(doc->DataArena, cell, pos.Offset, pos.Offset, &nl, 1, 0, UINT32_MAX);
                    const Block updated = DocOps::WithCell(doc, b, pos.Row, pos.Col, spliced);
                    const Pos after = { pos.Block, pos.Row, pos.Col, pos.Offset + 1 };
                    History::Commit(doc, pos.Block, 1, &updated, 1, { after, after }, false);
                    return true;
                }
                if (pos.Row + 1 < b.Table.RowCount)
                {
                    const Pos next = { pos.Block, pos.Row + 1, pos.Col, min(pos.Offset, b.Table.Cell(pos.Row + 1, pos.Col).Length) };
                    doc->Sel = { next, next };
                    return true;
                }
                return InsertTableRow(doc, true);
            }

            if (DocOps::IsAtomicKind(b.Kind))
            {
                Block para = DocOps::MakeEmptyBlock(doc, NodeKind::Paragraph);
                para.QuoteDepth = b.QuoteDepth;
                const u32 insertAt = pos.Offset ? pos.Block + 1 : pos.Block;
                const Pos after = { insertAt, 0, 0, 0 };
                History::Commit(doc, insertAt, 0, &para, 1, { after, after }, false);
                return true;
            }

            if (shift)
            {
                const SChar nl = u'\n';
                const RichText spliced = DocOps::SpliceRich(doc->DataArena, b.Content, pos.Offset, pos.Offset, &nl, 1, 0, UINT32_MAX);
                const Block updated = DocOps::WithCell(doc, b, 0, 0, spliced);
                const Pos after = { pos.Block, 0, 0, pos.Offset + 1 };
                History::Commit(doc, pos.Block, 1, &updated, 1, { after, after }, false);
                return true;
            }

            if (b.Kind == NodeKind::Paragraph && b.Content.Length >= 3)
            {
                const SChar* t = b.Content.Text;
                const u32 l = b.Content.Length;
                if (l == 3 && ((t[0] == u'-' && t[1] == u'-' && t[2] == u'-')
                    || (t[0] == u'*' && t[1] == u'*' && t[2] == u'*')
                    || (t[0] == u'_' && t[1] == u'_' && t[2] == u'_')))
                {
                    Block rule = DocOps::MakeEmptyBlock(doc, NodeKind::Rule);
                    rule.QuoteDepth = b.QuoteDepth;
                    Block after = DocOps::MakeEmptyBlock(doc, NodeKind::Paragraph);
                    after.QuoteDepth = b.QuoteDepth;
                    const Block pair[2] = { rule, after };
                    const Pos np = { pos.Block + 1, 0, 0, 0 };
                    History::Commit(doc, pos.Block, 1, pair, 2, { np, np }, false);
                    return true;
                }
                if (t[0] == u'`' && t[1] == u'`' && t[2] == u'`')
                {
                    Block code = DocOps::MakeEmptyBlock(doc, NodeKind::CodeBlock);
                    code.QuoteDepth = b.QuoteDepth;
                    code.Language = DocOps::CopyView(doc->DataArena, t + 3, l - 3);
                    const Pos np = { pos.Block, 0, 0, 0 };
                    History::Commit(doc, pos.Block, 1, &code, 1, { np, np }, false);
                    return true;
                }
            }

            if (b.Content.Length == 0 && (DocOps::IsListKind(b.Kind) || b.QuoteDepth > 0 || b.Kind == NodeKind::Heading))
            {
                Block next = b;
                next.ContentRevision++;
                if (DocOps::IsListKind(b.Kind))
                {
                    if (b.ListDepth > 0) next.ListDepth--;
                    else next.Kind = NodeKind::Paragraph;
                }
                else if (b.Kind == NodeKind::Heading)
                {
                    next.Kind = NodeKind::Paragraph;
                    next.Level = 0;
                }
                else if (b.QuoteDepth > 0)
                {
                    next.QuoteDepth--;
                }
                const Pos np = { pos.Block, 0, 0, 0 };
                History::Commit(doc, pos.Block, 1, &next, 1, { np, np }, false);
                return true;
            }

            Block first = b;
            first.ContentRevision++;
            first.Content = DocOps::SliceRich(doc->DataArena, b.Content, 0, pos.Offset);

            Block second = DocOps::MakeEmptyBlock(doc, NodeKind::Paragraph);
            second.QuoteDepth = b.QuoteDepth;
            if (DocOps::IsListKind(b.Kind))
            {
                second.Kind = b.Kind;
                second.ListDepth = b.ListDepth;
                second.Parenthesis = b.Parenthesis;
                second.Number = b.Number + 1;
                second.Checked = false;
            }
            second.Content = DocOps::SliceRich(doc->DataArena, b.Content, pos.Offset, b.Content.Length);

            const Block pair[2] = { first, second };
            const Pos np = { pos.Block + 1, 0, 0, 0 };
            History::Commit(doc, pos.Block, 1, pair, 2, { np, np }, false);
            return true;
        }

        bool Delete(Doc* doc, bool forward, Input::Unit unit)
        {
            if (!doc || !doc->Blocks.Count) return false;
            NormalizeSelection(doc);
            if (!doc->Sel.IsEmpty()) return Editing::DeleteSelection(doc, nullptr);

            const Pos pos = doc->Sel.Focus;
            const Block& b = doc->Blocks.Data[pos.Block];

            if (DocOps::IsAtomicKind(b.Kind))
            {
                if (doc->Blocks.Count == 1)
                {
                    Block repl = DocOps::MakeEmptyBlock(doc, NodeKind::Paragraph);
                    const Pos np = { 0, 0, 0, 0 };
                    History::Commit(doc, 0, 1, &repl, 1, { np, np }, false);
                    return true;
                }
                const u32 nextBlock = pos.Block > 0 ? pos.Block - 1 : 0;
                const Pos np = pos.Block > 0 ? DocOps::BlockEndPos(doc->Blocks.Data[nextBlock], nextBlock) : Pos{ 0, 0, 0, 0 };
                History::Commit(doc, pos.Block, 1, nullptr, 0, { np, np }, false);
                return true;
            }

            const RichText& rich = DocOps::CellAt(b, pos.Row, pos.Col);

            if (!forward && pos.Offset == 0)
            {
                if (b.Kind == NodeKind::Table) return false;
                if (DocOps::IsListKind(b.Kind) || b.Kind == NodeKind::Heading || b.Kind == NodeKind::CodeBlock)
                {
                    Block next = b;
                    next.ContentRevision++;
                    if (DocOps::IsListKind(b.Kind) && b.ListDepth > 0) next.ListDepth--;
                    else
                    {
                        next.Kind = NodeKind::Paragraph;
                        next.Level = 0;
                        next.Language = { S(""), 0 };
                    }
                    const Pos np = { pos.Block, 0, 0, 0 };
                    History::Commit(doc, pos.Block, 1, &next, 1, { np, np }, false);
                    return true;
                }
                if (b.QuoteDepth > 0)
                {
                    Block next = b;
                    next.ContentRevision++;
                    next.QuoteDepth--;
                    const Pos np = { pos.Block, 0, 0, 0 };
                    History::Commit(doc, pos.Block, 1, &next, 1, { np, np }, false);
                    return true;
                }
                if (pos.Block == 0) return false;
                const Block& prev = doc->Blocks.Data[pos.Block - 1];
                if (DocOps::IsAtomicKind(prev.Kind))
                {
                    const Pos np = { pos.Block - 1, 0, 0, 0 };
                    History::Commit(doc, pos.Block - 1, 1, nullptr, 0, { np, np }, false);
                    return true;
                }
                if (prev.Kind == NodeKind::Table)
                {
                    const Pos np = DocOps::BlockEndPos(prev, pos.Block - 1);
                    doc->Sel = { np, np };
                    return true;
                }
                Block merged = prev;
                merged.ContentRevision++;
                const u32 joinOffset = prev.Content.Length;
                merged.Content = prev.Kind == NodeKind::CodeBlock
                    ? DocOps::CopyRich(doc->DataArena, DocOps::ConcatRich(doc->DataArena, prev.Content, b.Content).Text, prev.Content.Length + b.Content.Length, nullptr, 0)
                    : DocOps::ConcatRich(doc->DataArena, prev.Content, b.Content);
                const Pos np = { pos.Block - 1, 0, 0, joinOffset };
                History::Commit(doc, pos.Block - 1, 2, &merged, 1, { np, np }, false);
                return true;
            }

            if (forward && pos.Offset >= rich.Length)
            {
                if (b.Kind == NodeKind::Table) return false;
                if (pos.Block + 1 >= doc->Blocks.Count) return false;
                const Block& next = doc->Blocks.Data[pos.Block + 1];
                if (DocOps::IsAtomicKind(next.Kind))
                {
                    History::Commit(doc, pos.Block + 1, 1, nullptr, 0, { pos, pos }, false);
                    return true;
                }
                if (next.Kind == NodeKind::Table) return false;
                Block merged = b;
                merged.ContentRevision++;
                merged.Content = b.Kind == NodeKind::CodeBlock
                    ? DocOps::CopyRich(doc->DataArena, DocOps::ConcatRich(doc->DataArena, b.Content, next.Content).Text, b.Content.Length + next.Content.Length, nullptr, 0)
                    : DocOps::ConcatRich(doc->DataArena, b.Content, next.Content);
                History::Commit(doc, pos.Block, 2, &merged, 1, { pos, pos }, false);
                return true;
            }

            u32 target = pos.Offset;
            if (unit == Input::Unit::Word) target = Editing::StepWord(rich.Text, rich.Length, pos.Offset, forward);
            else if (unit == Input::Unit::Line) target = forward ? rich.Length : 0;
            else target = Editing::StepChar(rich.Text, rich.Length, pos.Offset, forward);

            const u32 low = min(pos.Offset, target);
            const u32 high = max(pos.Offset, target);
            if (low == high) return false;

            const RichText edited = DocOps::SpliceRich(doc->DataArena, rich, low, high, nullptr, 0, 0, UINT32_MAX);
            const Block updated = DocOps::WithCell(doc, b, pos.Row, pos.Col, edited);
            const Pos np = { pos.Block, pos.Row, pos.Col, low };
            History::Commit(doc, pos.Block, 1, &updated, 1, { np, np }, false);
            return true;
        }

        bool HandleTab(Doc* doc, bool shift)
        {
            if (!doc || !doc->Blocks.Count) return false;
            NormalizeSelection(doc);
            const Pos pos = doc->Sel.Focus;
            const Block& b = doc->Blocks.Data[pos.Block];

            if (b.Kind == NodeKind::Table)
            {
                if (!shift)
                {
                    if (pos.Col + 1 < b.Table.ColumnCount)
                    {
                        const Pos np = { pos.Block, pos.Row, pos.Col + 1, b.Table.Cell(pos.Row, pos.Col + 1).Length };
                        doc->Sel = { { pos.Block, pos.Row, pos.Col + 1, 0 }, np };
                        return true;
                    }
                    if (pos.Row + 1 < b.Table.RowCount)
                    {
                        const Pos np = { pos.Block, pos.Row + 1, 0, b.Table.Cell(pos.Row + 1, 0).Length };
                        doc->Sel = { { pos.Block, pos.Row + 1, 0, 0 }, np };
                        return true;
                    }
                    if (InsertTableRow(doc, true))
                    {
                        doc->Sel.Focus.Col = 0;
                        doc->Sel.Anchor = doc->Sel.Focus;
                        return true;
                    }
                    return false;
                }
                if (pos.Col > 0)
                {
                    const Pos np = { pos.Block, pos.Row, pos.Col - 1, b.Table.Cell(pos.Row, pos.Col - 1).Length };
                    doc->Sel = { { pos.Block, pos.Row, pos.Col - 1, 0 }, np };
                    return true;
                }
                if (pos.Row > 0)
                {
                    const u32 c = b.Table.ColumnCount - 1;
                    const Pos np = { pos.Block, pos.Row - 1, c, b.Table.Cell(pos.Row - 1, c).Length };
                    doc->Sel = { { pos.Block, pos.Row - 1, c, 0 }, np };
                    return true;
                }
                return true;
            }

            if (DocOps::IsListKind(b.Kind)) return Indent(doc, !shift);

            if (b.Kind == NodeKind::CodeBlock && !shift)
                return InsertText(doc, S("  "), 2, false);

            return false;
        }

        bool ToggleMark(Doc* doc, u8 mark)
        {
            if (!doc || !doc->Blocks.Count || !mark) return false;
            NormalizeSelection(doc);
            Pos low = {};
            Pos high = {};
            if (doc->Sel.IsEmpty())
            {
                const Pos p = doc->Sel.Focus;
                const Block& b = doc->Blocks.Data[p.Block];
                bool expanded = false;
                if (b.Kind != NodeKind::CodeBlock && !DocOps::IsAtomicKind(b.Kind))
                {
                    const RichText& rich = b.Kind == NodeKind::Table ? b.Table.Cell(p.Row, p.Col) : b.Content;
                    if (p.Offset > 0 && p.Offset < rich.Length
                        && Editing::IsWordChar(rich.Text[p.Offset - 1]) && Editing::IsWordChar(rich.Text[p.Offset]))
                    {
                        u32 s = p.Offset;
                        u32 e = p.Offset;
                        while (s > 0 && Editing::IsWordChar(rich.Text[s - 1])) --s;
                        while (e < rich.Length && Editing::IsWordChar(rich.Text[e])) ++e;
                        low = { p.Block, p.Row, p.Col, s };
                        high = { p.Block, p.Row, p.Col, e };
                        expanded = true;
                    }
                }
                if (!expanded)
                {
                    const ActiveInfo info = QueryActive(*doc);
                    doc->HasTypingMarks = true;
                    doc->TypingMarks = (u8)(info.Marks ^ mark);
                    doc->TypingUrlId = (doc->TypingMarks & Mark::Link) ? info.LinkUrlId : UINT32_MAX;
                    return true;
                }
            }
            else
            {
                Editing::SelectionBounds(*doc, &low, &high);
            }

            bool allHave = true;
            for (u32 bi = low.Block; bi <= high.Block && allHave; ++bi)
            {
                const Block& b = doc->Blocks.Data[bi];
                if (b.Kind == NodeKind::CodeBlock || DocOps::IsAtomicKind(b.Kind)) continue;
                if (b.Kind == NodeKind::Table)
                {
                    const u32 rStart = bi == low.Block ? low.Row : 0;
                    const u32 rEnd = bi == high.Block ? high.Row : b.Table.RowCount - 1;
                    for (u32 r = rStart; r <= rEnd && allHave; ++r)
                    {
                        const u32 cStart = (bi == low.Block && r == low.Row) ? low.Col : 0;
                        const u32 cEnd = (bi == high.Block && r == high.Row) ? high.Col : b.Table.ColumnCount - 1;
                        for (u32 c = cStart; c <= cEnd && allHave; ++c)
                        {
                            const RichText& cell = b.Table.Cell(r, c);
                            const u32 s = (bi == low.Block && r == low.Row && c == low.Col) ? low.Offset : 0;
                            const u32 e = (bi == high.Block && r == high.Row && c == high.Col) ? high.Offset : cell.Length;
                            if (s < e && !DocOps::RangeHasMarkEverywhere(cell, s, e, mark)) allHave = false;
                        }
                    }
                }
                else
                {
                    const u32 s = bi == low.Block ? low.Offset : 0;
                    const u32 e = bi == high.Block ? high.Offset : b.Content.Length;
                    if (s < e && !DocOps::RangeHasMarkEverywhere(b.Content, s, e, mark)) allHave = false;
                }
            }

            const bool add = !allHave;
            const u32 spanCount = high.Block - low.Block + 1;
            const SArenaTemp scratch = SArena_BeginScratch();
            Block* updated = SArena_PushArrayRaw<Block>(scratch.Arena, spanCount);
            for (u32 i = 0; i < spanCount; ++i)
            {
                const u32 bi = low.Block + i;
                const Block& b = doc->Blocks.Data[bi];
                updated[i] = b;
                if (b.Kind == NodeKind::CodeBlock || DocOps::IsAtomicKind(b.Kind)) continue;
                if (b.Kind == NodeKind::Table)
                {
                    updated[i].ContentRevision++;
                    const u32 total = b.Table.RowCount * b.Table.ColumnCount;
                    RichText* cells = SArena_PushArrayRaw<RichText>(doc->DataArena, total);
                    memcpy(cells, b.Table.Cells, sizeof(RichText) * total);
                    const u32 rStart = bi == low.Block ? low.Row : 0;
                    const u32 rEnd = bi == high.Block ? high.Row : b.Table.RowCount - 1;
                    for (u32 r = rStart; r <= rEnd; ++r)
                    {
                        const u32 cStart = (bi == low.Block && r == low.Row) ? low.Col : 0;
                        const u32 cEnd = (bi == high.Block && r == high.Row) ? high.Col : b.Table.ColumnCount - 1;
                        for (u32 c = cStart; c <= cEnd; ++c)
                        {
                            RichText& cell = cells[r * b.Table.ColumnCount + c];
                            const u32 s = (bi == low.Block && r == low.Row && c == low.Col) ? low.Offset : 0;
                            const u32 e = (bi == high.Block && r == high.Row && c == high.Col) ? high.Offset : cell.Length;
                            cell = DocOps::ApplyMarkRange(doc->DataArena, cell, s, e, mark, add);
                        }
                    }
                    updated[i].Table.Cells = cells;
                }
                else
                {
                    const u32 s = bi == low.Block ? low.Offset : 0;
                    const u32 e = bi == high.Block ? high.Offset : b.Content.Length;
                    updated[i].ContentRevision++;
                    updated[i].Content = DocOps::ApplyMarkRange(doc->DataArena, b.Content, s, e, mark, add);
                }
            }
            History::Commit(doc, low.Block, spanCount, updated, spanCount, doc->Sel, false);
            SArena_EndScratch(scratch);
            return true;
        }

        bool SetLink(Doc* doc, const SChar* url, u32 urlLen, const SChar* text, u32 textLen)
        {
            if (!doc || !doc->Blocks.Count) return false;
            NormalizeSelection(doc);
            if (!url || !urlLen) return RemoveLink(doc);

            const u32 urlId = InternUrl(doc, url, urlLen);
            Pos low = {};
            Pos high = {};
            Editing::SelectionBounds(*doc, &low, &high);
            const Block& b = doc->Blocks.Data[low.Block];
            if (b.Kind == NodeKind::CodeBlock || DocOps::IsAtomicKind(b.Kind)) return false;

            if (low == high)
            {
                const RichText& rich = DocOps::CellAt(b, low.Row, low.Col);
                u32 linkStart = low.Offset;
                u32 linkEnd = low.Offset;
                for (u32 i = 0; i < rich.SpanCount; ++i)
                {
                    const Span& s = rich.Spans[i];
                    if ((s.Marks & Mark::Link) && low.Offset >= s.Start && low.Offset <= s.End)
                    {
                        linkStart = s.Start;
                        linkEnd = s.End;
                        break;
                    }
                }
                if (linkEnd > linkStart)
                {
                    RichText edited = text && textLen
                        ? DocOps::SpliceRich(doc->DataArena, rich, linkStart, linkEnd, text, textLen, Mark::Link, urlId)
                        : DocOps::ApplyMarkRange(doc->DataArena, rich, linkStart, linkEnd, Mark::Link, true, urlId);
                    const Block updated = DocOps::WithCell(doc, b, low.Row, low.Col, edited);
                    const u32 newEnd = text && textLen ? linkStart + textLen : linkEnd;
                    History::Commit(doc, low.Block, 1, &updated, 1, { { low.Block, low.Row, low.Col, newEnd }, { low.Block, low.Row, low.Col, newEnd } }, false);
                    return true;
                }
                const SChar* label = (text && textLen) ? text : url;
                const u32 labelLen = (text && textLen) ? textLen : urlLen;
                const RichText spliced = DocOps::SpliceRich(doc->DataArena, rich, low.Offset, low.Offset, label, labelLen, Mark::Link, urlId);
                const Block updated = DocOps::WithCell(doc, b, low.Row, low.Col, spliced);
                const Pos after = { low.Block, low.Row, low.Col, low.Offset + labelLen };
                History::Commit(doc, low.Block, 1, &updated, 1, { after, after }, false);
                return true;
            }

            if (low.Block == high.Block && low.Row == high.Row && low.Col == high.Col)
            {
                const RichText& rich = DocOps::CellAt(b, low.Row, low.Col);
                RichText edited = (text && textLen)
                    ? DocOps::SpliceRich(doc->DataArena, rich, low.Offset, high.Offset, text, textLen, Mark::Link, urlId)
                    : DocOps::ApplyMarkRange(doc->DataArena, rich, low.Offset, high.Offset, Mark::Link, true, urlId);
                const Block updated = DocOps::WithCell(doc, b, low.Row, low.Col, edited);
                const u32 newEnd = (text && textLen) ? low.Offset + textLen : high.Offset;
                History::Commit(doc, low.Block, 1, &updated, 1, { { low.Block, low.Row, low.Col, low.Offset }, { low.Block, low.Row, low.Col, newEnd } }, false);
                return true;
            }
            return false;
        }

        bool RemoveLink(Doc* doc)
        {
            if (!doc || !doc->Blocks.Count) return false;
            NormalizeSelection(doc);
            Pos low = {};
            Pos high = {};
            Editing::SelectionBounds(*doc, &low, &high);
            const Block& b = doc->Blocks.Data[low.Block];
            if (b.Kind == NodeKind::CodeBlock || DocOps::IsAtomicKind(b.Kind)) return false;
            const RichText& rich = DocOps::CellAt(b, low.Row, low.Col);

            u32 start = low.Offset;
            u32 end = high.Offset;
            if (low == high)
            {
                for (u32 i = 0; i < rich.SpanCount; ++i)
                {
                    const Span& s = rich.Spans[i];
                    if ((s.Marks & Mark::Link) && low.Offset >= s.Start && low.Offset <= s.End)
                    {
                        start = s.Start;
                        end = s.End;
                        break;
                    }
                }
            }
            if (start >= end) return false;
            const RichText edited = DocOps::ApplyMarkRange(doc->DataArena, rich, start, end, Mark::Link, false);
            const Block updated = DocOps::WithCell(doc, b, low.Row, low.Col, edited);
            History::Commit(doc, low.Block, 1, &updated, 1, doc->Sel, false);
            return true;
        }

        bool SetHeading(Doc* doc, u32 level)
        {
            if (!doc || !doc->Blocks.Count) return false;
            NormalizeSelection(doc);
            Pos low = {};
            Pos high = {};
            Editing::SelectionBounds(*doc, &low, &high);
            const u32 spanCount = high.Block - low.Block + 1;
            const SArenaTemp scratch = SArena_BeginScratch();
            Block* updated = SArena_PushArrayRaw<Block>(scratch.Arena, spanCount);
            bool changed = false;
            for (u32 i = 0; i < spanCount; ++i)
            {
                Block b = doc->Blocks.Data[low.Block + i];
                if (DocOps::HasRichContent(b.Kind))
                {
                    const NodeKind targetKind = level ? NodeKind::Heading : NodeKind::Paragraph;
                    const u8 targetLevel = level ? (u8)min(level, 6u) : 0;
                    if (b.Kind != targetKind || b.Level != targetLevel)
                    {
                        b.Kind = targetKind;
                        b.Level = targetLevel;
                        b.ListDepth = 0;
                        b.ContentRevision++;
                        changed = true;
                    }
                }
                updated[i] = b;
            }
            if (changed) History::Commit(doc, low.Block, spanCount, updated, spanCount, doc->Sel, false);
            SArena_EndScratch(scratch);
            return changed;
        }

        bool ToggleBlock(Doc* doc, NodeKind kind, bool toggleQuote)
        {
            if (!doc || !doc->Blocks.Count) return false;
            NormalizeSelection(doc);
            Pos low = {};
            Pos high = {};
            Editing::SelectionBounds(*doc, &low, &high);
            const u32 spanCount = high.Block - low.Block + 1;
            const SArenaTemp scratch = SArena_BeginScratch();
            Block* updated = SArena_PushArrayRaw<Block>(scratch.Arena, spanCount);

            bool allMatch = true;
            for (u32 i = 0; i < spanCount; ++i)
            {
                const Block& b = doc->Blocks.Data[low.Block + i];
                if (toggleQuote) { if (b.QuoteDepth == 0) allMatch = false; }
                else if (b.Kind != kind) allMatch = false;
            }

            for (u32 i = 0; i < spanCount; ++i)
            {
                Block b = doc->Blocks.Data[low.Block + i];
                if (toggleQuote)
                {
                    b.QuoteDepth = allMatch ? (b.QuoteDepth ? (u8)(b.QuoteDepth - 1) : 0) : min((u8)(b.QuoteDepth + 1), (u8)(MaxDepth - 1));
                    b.ContentRevision++;
                }
                else if (DocOps::HasRichContent(b.Kind))
                {
                    b.Kind = allMatch ? NodeKind::Paragraph : kind;
                    b.Level = 0;
                    if (!DocOps::IsListKind(b.Kind)) b.ListDepth = 0;
                    if (b.Kind == NodeKind::CodeBlock)
                        b.Content = DocOps::CopyRich(doc->DataArena, b.Content.Text, b.Content.Length, nullptr, 0);
                    b.ContentRevision++;
                }
                updated[i] = b;
            }
            History::Commit(doc, low.Block, spanCount, updated, spanCount, doc->Sel, false);
            SArena_EndScratch(scratch);
            return true;
        }

        bool Indent(Doc* doc, bool inward)
        {
            if (!doc || !doc->Blocks.Count) return false;
            NormalizeSelection(doc);
            Pos low = {};
            Pos high = {};
            Editing::SelectionBounds(*doc, &low, &high);
            const u32 spanCount = high.Block - low.Block + 1;
            const SArenaTemp scratch = SArena_BeginScratch();
            Block* updated = SArena_PushArrayRaw<Block>(scratch.Arena, spanCount);
            bool changed = false;
            for (u32 i = 0; i < spanCount; ++i)
            {
                Block b = doc->Blocks.Data[low.Block + i];
                if (DocOps::IsListKind(b.Kind))
                {
                    if (inward && b.ListDepth + 1 < MaxDepth) { b.ListDepth++; b.ContentRevision++; changed = true; }
                    else if (!inward && b.ListDepth > 0) { b.ListDepth--; b.ContentRevision++; changed = true; }
                }
                else if (b.QuoteDepth > 0 && !inward)
                {
                    b.QuoteDepth--;
                    b.ContentRevision++;
                    changed = true;
                }
                updated[i] = b;
            }
            if (changed) History::Commit(doc, low.Block, spanCount, updated, spanCount, doc->Sel, false);
            SArena_EndScratch(scratch);
            return changed;
        }

        bool ToggleTask(Doc* doc, u32 blockIndex)
        {
            if (!doc || blockIndex >= doc->Blocks.Count) return false;
            Block b = doc->Blocks.Data[blockIndex];
            if (b.Kind != NodeKind::TaskItem) return false;
            b.Checked = !b.Checked;
            b.ContentRevision++;
            History::Commit(doc, blockIndex, 1, &b, 1, doc->Sel, false);
            return true;
        }

        bool SetCodeLanguage(Doc* doc, u32 blockIndex, const SChar* lang, u32 length)
        {
            if (!doc || blockIndex >= doc->Blocks.Count) return false;
            Block b = doc->Blocks.Data[blockIndex];
            if (b.Kind != NodeKind::CodeBlock) return false;
            if (b.Language.Length == length && (!length || SStr_EqualsCounted(b.Language.Data, length, lang, length))) return false;
            b.Language = DocOps::CopyView(doc->DataArena, lang, length);
            b.ContentRevision++;
            History::Commit(doc, blockIndex, 1, &b, 1, doc->Sel, false);
            return true;
        }

        bool InsertRule(Doc* doc)
        {
            if (!doc) return false;
            DocOps::EnsureArenas(doc);
            if (!doc->Blocks.Count) Init(doc);
            NormalizeSelection(doc);
            const u32 bi = doc->Sel.Focus.Block;
            const Block& cur = doc->Blocks.Data[bi];
            Block rule = DocOps::MakeEmptyBlock(doc, NodeKind::Rule);
            rule.QuoteDepth = cur.QuoteDepth;
            Block after = DocOps::MakeEmptyBlock(doc, NodeKind::Paragraph);
            after.QuoteDepth = cur.QuoteDepth;

            if (cur.Kind == NodeKind::Paragraph && cur.Content.Length == 0)
            {
                const Block pair[2] = { rule, after };
                const Pos np = { bi + 1, 0, 0, 0 };
                History::Commit(doc, bi, 1, pair, 2, { np, np }, false);
                return true;
            }
            const Block pair[2] = { rule, after };
            const Pos np = { bi + 2, 0, 0, 0 };
            History::Commit(doc, bi + 1, 0, pair, 2, { np, np }, false);
            return true;
        }

        bool InsertTable(Doc* doc, u32 columns, u32 rows)
        {
            if (!doc) return false;
            DocOps::EnsureArenas(doc);
            if (!doc->Blocks.Count) Init(doc);
            NormalizeSelection(doc);
            const u32 bi = doc->Sel.Focus.Block;
            const Block& cur = doc->Blocks.Data[bi];
            Block table = DocOps::MakeTableBlock(doc, columns, rows);
            table.QuoteDepth = cur.QuoteDepth;

            if (cur.Kind == NodeKind::Paragraph && cur.Content.Length == 0)
            {
                const Pos np = { bi, 0, 0, 0 };
                History::Commit(doc, bi, 1, &table, 1, { np, np }, false);
                return true;
            }
            const Pos np = { bi + 1, 0, 0, 0 };
            History::Commit(doc, bi + 1, 0, &table, 1, { np, np }, false);
            return true;
        }

        bool InsertImage(Doc* doc, const SChar* url, u32 urlLen, const SChar* alt, u32 altLen)
        {
            if (!doc) return false;
            DocOps::EnsureArenas(doc);
            if (!doc->Blocks.Count) Init(doc);
            NormalizeSelection(doc);
            const u32 bi = doc->Sel.Focus.Block;
            const Block& cur = doc->Blocks.Data[bi];
            Block img = DocOps::MakeEmptyBlock(doc, NodeKind::Image);
            img.QuoteDepth = cur.QuoteDepth;
            img.ImageUrl = DocOps::CopyView(doc->DataArena, url, urlLen);
            img.ImageAlt = DocOps::CopyView(doc->DataArena, alt, altLen);

            if (cur.Kind == NodeKind::Paragraph && cur.Content.Length == 0)
            {
                const Pos np = { bi, 0, 0, 1 };
                History::Commit(doc, bi, 1, &img, 1, { np, np }, false);
                return true;
            }
            const Pos np = { bi + 1, 0, 0, 1 };
            History::Commit(doc, bi + 1, 0, &img, 1, { np, np }, false);
            return true;
        }

        bool UpdateImage(Doc* doc, u32 blockIndex, const SChar* url, u32 urlLen, const SChar* alt, u32 altLen)
        {
            if (!doc || blockIndex >= doc->Blocks.Count) return false;
            Block b = doc->Blocks.Data[blockIndex];
            if (b.Kind != NodeKind::Image) return false;
            b.ImageUrl = DocOps::CopyView(doc->DataArena, url, urlLen);
            b.ImageAlt = DocOps::CopyView(doc->DataArena, alt, altLen);
            b.ContentRevision++;
            History::Commit(doc, blockIndex, 1, &b, 1, doc->Sel, false);
            return true;
        }

        bool InsertTableRow(Doc* doc, bool after)
        {
            if (!doc || !doc->Blocks.Count) return false;
            NormalizeSelection(doc);
            const Pos pos = doc->Sel.Focus;
            const Block& b = doc->Blocks.Data[pos.Block];
            if (b.Kind != NodeKind::Table) return false;

            const u32 cols = b.Table.ColumnCount;
            const u32 oldRows = b.Table.RowCount;
            const u32 insertRow = after ? pos.Row + 1 : max(1u, pos.Row);
            const u32 newRows = oldRows + 1;

            Block next = b;
            next.ContentRevision++;
            next.Table.RowCount = newRows;
            RichText* cells = SArena_PushArray<RichText>(doc->DataArena, newRows * cols);
            for (u32 r = 0; r < newRows; ++r)
            {
                if (r == insertRow)
                {
                    for (u32 c = 0; c < cols; ++c) cells[r * cols + c] = { S(""), 0, nullptr, 0 };
                }
                else
                {
                    const u32 srcR = r < insertRow ? r : r - 1;
                    for (u32 c = 0; c < cols; ++c) cells[r * cols + c] = b.Table.Cell(srcR, c);
                }
            }
            next.Table.Cells = cells;
            const Pos np = { pos.Block, insertRow, min(pos.Col, cols - 1), 0 };
            History::Commit(doc, pos.Block, 1, &next, 1, { np, np }, false);
            return true;
        }

        bool DeleteTableRow(Doc* doc)
        {
            if (!doc || !doc->Blocks.Count) return false;
            NormalizeSelection(doc);
            const Pos pos = doc->Sel.Focus;
            const Block& b = doc->Blocks.Data[pos.Block];
            if (b.Kind != NodeKind::Table || pos.Row == 0) return false;
            if (b.Table.RowCount <= 2)
            {
                Block para = DocOps::MakeEmptyBlock(doc, NodeKind::Paragraph);
                para.QuoteDepth = b.QuoteDepth;
                const Pos np = { pos.Block, 0, 0, 0 };
                History::Commit(doc, pos.Block, 1, &para, 1, { np, np }, false);
                return true;
            }
            const u32 cols = b.Table.ColumnCount;
            const u32 newRows = b.Table.RowCount - 1;
            Block next = b;
            next.ContentRevision++;
            next.Table.RowCount = newRows;
            RichText* cells = SArena_PushArrayRaw<RichText>(doc->DataArena, newRows * cols);
            for (u32 r = 0, dr = 0; r < b.Table.RowCount; ++r)
            {
                if (r == pos.Row) continue;
                for (u32 c = 0; c < cols; ++c) cells[dr * cols + c] = b.Table.Cell(r, c);
                ++dr;
            }
            next.Table.Cells = cells;
            const u32 nr = min(pos.Row, newRows - 1);
            const Pos np = { pos.Block, nr, pos.Col, 0 };
            History::Commit(doc, pos.Block, 1, &next, 1, { np, np }, false);
            return true;
        }

        bool InsertTableColumn(Doc* doc, bool after)
        {
            if (!doc || !doc->Blocks.Count) return false;
            NormalizeSelection(doc);
            const Pos pos = doc->Sel.Focus;
            const Block& b = doc->Blocks.Data[pos.Block];
            if (b.Kind != NodeKind::Table || b.Table.ColumnCount >= MaxColumns) return false;

            const u32 oldCols = b.Table.ColumnCount;
            const u32 newCols = oldCols + 1;
            const u32 rows = b.Table.RowCount;
            const u32 insertCol = after ? pos.Col + 1 : pos.Col;

            Block next = b;
            next.ContentRevision++;
            next.Table.ColumnCount = newCols;
            for (u32 c = newCols - 1; c > insertCol; --c) next.Table.Aligns[c] = b.Table.Aligns[c - 1];
            next.Table.Aligns[insertCol] = Align::None;
            RichText* cells = SArena_PushArray<RichText>(doc->DataArena, rows * newCols);
            for (u32 r = 0; r < rows; ++r)
            {
                for (u32 c = 0; c < newCols; ++c)
                {
                    if (c == insertCol) cells[r * newCols + c] = { S(""), 0, nullptr, 0 };
                    else cells[r * newCols + c] = b.Table.Cell(r, c < insertCol ? c : c - 1);
                }
            }
            next.Table.Cells = cells;
            const Pos np = { pos.Block, pos.Row, insertCol, 0 };
            History::Commit(doc, pos.Block, 1, &next, 1, { np, np }, false);
            return true;
        }

        bool DeleteTableColumn(Doc* doc)
        {
            if (!doc || !doc->Blocks.Count) return false;
            NormalizeSelection(doc);
            const Pos pos = doc->Sel.Focus;
            const Block& b = doc->Blocks.Data[pos.Block];
            if (b.Kind != NodeKind::Table) return false;
            if (b.Table.ColumnCount <= 1)
            {
                Block para = DocOps::MakeEmptyBlock(doc, NodeKind::Paragraph);
                para.QuoteDepth = b.QuoteDepth;
                const Pos np = { pos.Block, 0, 0, 0 };
                History::Commit(doc, pos.Block, 1, &para, 1, { np, np }, false);
                return true;
            }
            const u32 oldCols = b.Table.ColumnCount;
            const u32 newCols = oldCols - 1;
            const u32 rows = b.Table.RowCount;
            Block next = b;
            next.ContentRevision++;
            next.Table.ColumnCount = newCols;
            for (u32 c = pos.Col; c < newCols; ++c) next.Table.Aligns[c] = b.Table.Aligns[c + 1];
            RichText* cells = SArena_PushArrayRaw<RichText>(doc->DataArena, rows * newCols);
            for (u32 r = 0; r < rows; ++r)
            {
                for (u32 c = 0, dc = 0; c < oldCols; ++c)
                {
                    if (c == pos.Col) continue;
                    cells[r * newCols + dc++] = b.Table.Cell(r, c);
                }
            }
            next.Table.Cells = cells;
            const u32 nc = min(pos.Col, newCols - 1);
            const Pos np = { pos.Block, pos.Row, nc, 0 };
            History::Commit(doc, pos.Block, 1, &next, 1, { np, np }, false);
            return true;
        }

        bool SetTableColumnAlign(Doc* doc, Align align)
        {
            if (!doc || !doc->Blocks.Count) return false;
            NormalizeSelection(doc);
            const Pos pos = doc->Sel.Focus;
            Block b = doc->Blocks.Data[pos.Block];
            if (b.Kind != NodeKind::Table || pos.Col >= b.Table.ColumnCount) return false;
            if (b.Table.Aligns[pos.Col] == align) return false;
            b.Table.Aligns[pos.Col] = align;
            b.ContentRevision++;
            History::Commit(doc, pos.Block, 1, &b, 1, doc->Sel, false);
            return true;
        }

        void SelectAll(Doc* doc)
        {
            if (!doc || !doc->Blocks.Count) return;
            const Pos start = { 0, 0, 0, 0 };
            const Pos end = DocOps::BlockEndPos(doc->Blocks.Data[doc->Blocks.Count - 1], doc->Blocks.Count - 1);
            doc->Sel = { start, end };
            doc->HasTypingMarks = false;
        }

        void ClearSelection(Doc* doc)
        {
            if (!doc || !doc->Blocks.Count) return;
            NormalizeSelection(doc);
            doc->Sel.Anchor = doc->Sel.Focus;
            doc->HasTypingMarks = false;
        }

        bool PasteText(Doc* doc, const SChar* text, u32 length)
        {
            if (!doc || !text || !length) return false;
            DocOps::EnsureArenas(doc);
            if (!doc->Blocks.Count) Init(doc);
            NormalizeSelection(doc);

            const Pos focus = doc->Sel.Focus;
            const Block& b = doc->Blocks.Data[focus.Block];
            if (b.Kind == NodeKind::CodeBlock)
            {
                const SArenaTemp scratch = SArena_BeginScratch();
                SArray<SChar> clean = SArray_Make<SChar>(scratch.Arena, length);
                for (u32 i = 0; i < length; ++i)
                {
                    if (text[i] == u'\r') { if (i + 1 < length && text[i + 1] == u'\n') continue; SArray_Push(&clean, u'\n'); }
                    else SArray_Push(&clean, text[i]);
                }
                const bool changed = InsertText(doc, clean.Data, clean.Count, false);
                SArena_EndScratch(scratch);
                return changed;
            }

            bool hasNewline = false;
            for (u32 i = 0; i < length; ++i) hasNewline |= text[i] == u'\n' || text[i] == u'\r';
            if (!hasNewline && b.Kind != NodeKind::Table)
            {
                Doc temp = {};
                Parse(&temp, text, length);
                if (temp.Blocks.Count == 1 && temp.Blocks.Data[0].Kind == NodeKind::Paragraph && temp.Blocks.Data[0].QuoteDepth == 0)
                {
                    Pos pos = doc->Sel.Focus;
                    if (!doc->Sel.IsEmpty()) Editing::DeleteSelection(doc, &pos);
                    const Block& cur = doc->Blocks.Data[pos.Block];
                    if (DocOps::HasRichContent(cur.Kind))
                    {
                        const RichText& pasted = temp.Blocks.Data[0].Content;
                        const SArenaTemp scratch = SArena_BeginScratch();
                        SArray<Span> remapped = SArray_Make<Span>(scratch.Arena, pasted.SpanCount);
                        for (u32 i = 0; i < pasted.SpanCount; ++i)
                        {
                            Span s = pasted.Spans[i];
                            if ((s.Marks & Mark::Link) && s.UrlId < temp.Urls.Count)
                                s.UrlId = InternUrl(doc, temp.Urls.Data[s.UrlId].Data, temp.Urls.Data[s.UrlId].Length);
                            SArray_Push(&remapped, s);
                        }
                        const RichText before = DocOps::SliceRich(doc->DataArena, cur.Content, 0, pos.Offset);
                        const RichText middle = DocOps::CopyRich(doc->DataArena, pasted.Text, pasted.Length, remapped.Data, remapped.Count);
                        const RichText after = DocOps::SliceRich(doc->DataArena, cur.Content, pos.Offset, cur.Content.Length);
                        const RichText joined = DocOps::ConcatRich(doc->DataArena, DocOps::ConcatRich(doc->DataArena, before, middle), after);
                        const Block updated = DocOps::WithCell(doc, cur, 0, 0, joined);
                        const Pos np = { pos.Block, 0, 0, pos.Offset + middle.Length };
                        History::Commit(doc, pos.Block, 1, &updated, 1, { np, np }, false);
                        SArena_EndScratch(scratch);
                        Release(&temp);
                        return true;
                    }
                }
                Release(&temp);
            }

            if (!hasNewline) return InsertText(doc, text, length, false);

            Doc temp = {};
            Parse(&temp, text, length);
            if (!temp.Blocks.Count) { Release(&temp); return false; }

            Pos pos = doc->Sel.Focus;
            if (!doc->Sel.IsEmpty()) Editing::DeleteSelection(doc, &pos);

            const SArenaTemp scratch = SArena_BeginScratch();
            SArray<Block> inserted = SArray_Make<Block>(scratch.Arena, temp.Blocks.Count + 2);
            const auto remapRich = [&](const RichText& src) -> RichText
            {
                SArray<Span> spans = SArray_Make<Span>(scratch.Arena, src.SpanCount);
                for (u32 i = 0; i < src.SpanCount; ++i)
                {
                    Span s = src.Spans[i];
                    if ((s.Marks & Mark::Link) && s.UrlId < temp.Urls.Count)
                        s.UrlId = InternUrl(doc, temp.Urls.Data[s.UrlId].Data, temp.Urls.Data[s.UrlId].Length);
                    SArray_Push(&spans, s);
                }
                return DocOps::CopyRich(doc->DataArena, src.Text, src.Length, spans.Data, spans.Count);
            };
            const auto copyBlockInto = [&](const Block& src) -> Block
            {
                Block dst = DocOps::CloneBlock(doc->DataArena, src);
                dst.Id = doc->NextBlockId++;
                dst.Content = remapRich(src.Content);
                if (src.Kind == NodeKind::Table)
                {
                    const u32 total = src.Table.RowCount * src.Table.ColumnCount;
                    RichText* cells = SArena_PushArrayRaw<RichText>(doc->DataArena, total);
                    for (u32 i = 0; i < total; ++i) cells[i] = remapRich(src.Table.Cells[i]);
                    dst.Table.Cells = cells;
                }
                return dst;
            };

            const Block& cur = doc->Blocks.Data[pos.Block];
            if (DocOps::HasRichContent(cur.Kind))
            {
                const RichText head = DocOps::SliceRich(doc->DataArena, cur.Content, 0, pos.Offset);
                const RichText tail = DocOps::SliceRich(doc->DataArena, cur.Content, pos.Offset, cur.Content.Length);
                for (u32 i = 0; i < temp.Blocks.Count; ++i)
                {
                    Block nb = copyBlockInto(temp.Blocks.Data[i]);
                    if (i == 0 && head.Length && DocOps::HasRichContent(nb.Kind))
                        nb.Content = DocOps::ConcatRich(doc->DataArena, head, nb.Content);
                    else if (i == 0 && head.Length)
                    {
                        Block hb = cur;
                        hb.ContentRevision++;
                        hb.Content = head;
                        SArray_Push(&inserted, hb);
                    }
                    SArray_Push(&inserted, nb);
                }
                Pos np = DocOps::BlockEndPos(inserted.Data[inserted.Count - 1], pos.Block + inserted.Count - 1);
                if (tail.Length)
                {
                    Block& lastB = inserted.Data[inserted.Count - 1];
                    if (DocOps::HasRichContent(lastB.Kind))
                    {
                        np = { pos.Block + inserted.Count - 1, 0, 0, lastB.Content.Length };
                        lastB.Content = DocOps::ConcatRich(doc->DataArena, lastB.Content, tail);
                    }
                    else
                    {
                        Block tb = DocOps::MakeEmptyBlock(doc, NodeKind::Paragraph);
                        tb.Content = tail;
                        SArray_Push(&inserted, tb);
                    }
                }
                History::Commit(doc, pos.Block, 1, inserted.Data, inserted.Count, { np, np }, false);
            }
            else
            {
                for (u32 i = 0; i < temp.Blocks.Count; ++i) SArray_Push(&inserted, copyBlockInto(temp.Blocks.Data[i]));
                const Pos np = DocOps::BlockEndPos(inserted.Data[inserted.Count - 1], pos.Block + inserted.Count);
                History::Commit(doc, pos.Block + 1, 0, inserted.Data, inserted.Count, { np, np }, false);
            }

            SArena_EndScratch(scratch);
            Release(&temp);
            return true;
        }

        namespace
        {
            namespace LayoutImpl
            {
                constexpr f32 c_headingSizes[] = { 1.7f, 1.4f, 1.2f, 1.05f, 1.0f, 0.92f };
                constexpr f32 c_headingLineHeight = 1.3f;
                constexpr f32 c_ruleHeight = 16.0f;
                constexpr f32 c_minImageHeight = 64.0f;
                constexpr f32 c_defaultImageHeight = 160.0f;
                constexpr f32 c_minColWidth = 56.0f;

                Renderer::FontSpec BlockFont(const Block& b, const Theme& theme, f32* outLineHeight)
                {
                    Renderer::FontSpec font = theme.BodyFont;
                    f32 lh = theme.LineHeight;
                    if (b.Kind == NodeKind::Heading)
                    {
                        const u8 lvl = max((u8)1, min(b.Level, (u8)6));
                        font.Size = max((u16)8, (u16)roundf((f32)theme.BodyFont.Size * c_headingSizes[lvl - 1]));
                        font.Weight = Renderer::FontWeight::SemiBold;
                        lh = max(theme.LineHeight, ceilf((f32)font.Size * c_headingLineHeight));
                    }
                    else if (b.Kind == NodeKind::CodeBlock)
                    {
                        font = theme.CodeFont;
                        lh = theme.CodeLineHeight;
                    }
                    if (outLineHeight) *outLineHeight = max(1.0f, lh);
                    return font;
                }

                Renderer::TextAlign ToTextAlign(Align align)
                {
                    switch (align)
                    {
                    case Align::Center: return Renderer::TextAlign::TopCenter;
                    case Align::Right: return Renderer::TextAlign::TopRight;
                    default: return Renderer::TextAlign::TopLeft;
                    }
                }

                f32 ContentLeftOf(const Block& b, const Theme& theme)
                {
                    f32 left = (f32)b.QuoteDepth * theme.QuoteGap;
                    if (DocOps::IsListKind(b.Kind)) left += (f32)(b.ListDepth + 1) * theme.IndentStep;
                    return left;
                }

                f32 GapBetween(const Block& prev, const Block& cur, const Theme& theme)
                {
                    const bool tightList = DocOps::IsListKind(prev.Kind) && DocOps::IsListKind(cur.Kind) && prev.QuoteDepth == cur.QuoteDepth;
                    return tightList ? theme.ListGap : theme.BlockGap;
                }

                void CollectRichSpans(const RichText& rich, const Theme& theme, bool boldBase, bool mutedBase,
                    SArray<TextCore::SpanInput>* out)
                {
                    if (boldBase || mutedBase)
                    {
                        TextCore::SpanInput base = { .Start = 0, .Length = rich.Length };
                        if (boldBase) base.FontWeight = Renderer::FontWeight::SemiBold;
                        if (mutedBase) base.TextColor = theme.MutedColor;
                        SArray_Push(out, base);
                    }
                    for (u32 i = 0; i < rich.SpanCount; ++i)
                    {
                        const Span& s = rich.Spans[i];
                        if (s.End <= s.Start || s.Start >= rich.Length) continue;
                        TextCore::SpanInput span = { .Start = s.Start, .Length = min(s.End, rich.Length) - s.Start };
                        if (s.Marks & Mark::Bold) span.FontWeight = Renderer::FontWeight::Bold;
                        if (s.Marks & Mark::Italic) span.FontStyle = (u8)Renderer::FontStyle_Italic;
                        if (s.Marks & Mark::Strike) span.Decorations = (u8)(span.Decorations.Or(0) | (u8)Renderer::TextDecoration_Strikethrough);
                        if (s.Marks & Mark::Code)
                        {
                            span.FontFamily = theme.CodeFont.Family;
                            span.FontSize = theme.CodeFont.Size;
                            span.TextColor = theme.CodeText;
                            span.BackgroundColor = theme.InlineCodeBg;
                            span.CornerRadius = theme.InlineCodeRadius;
                            span.HorizontalPadding = theme.InlineCodePadX;
                        }
                        if (s.Marks & Mark::Link)
                        {
                            span.TextColor = theme.AccentColor;
                            span.Decorations = (u8)(span.Decorations.Or(0) | (u8)Renderer::TextDecoration_Underline);
                            span.DecorationColor = theme.LinkUnderlineColor;
                            span.LinkId = i + 1;
                        }
                        SArray_Push(out, span);
                    }
                }

                TextCore::CachedLayout* AcquireRichLayout(const RichText& rich, const Renderer::FontSpec& font, f32 wrapWidth,
                    const Theme& theme, bool boldBase, bool mutedBase, u32* outEpoch)
                {
                    const SArenaTemp scratch = SArena_BeginScratch();
                    SArray<TextCore::SpanInput> spans = SArray_Make<TextCore::SpanInput>(scratch.Arena, rich.SpanCount + 2);
                    CollectRichSpans(rich, theme, boldBase, mutedBase, &spans);

                    TextCore::FlattenedSpans flat = {};
                    if (spans.Count && rich.Length)
                        TextCore::FlattenSpans(scratch.Arena, 0, rich.Length, font, theme.AccentColor, spans.Data, spans.Count, true, &flat);

                    const TextCore::LayoutRequest req = {
                        .Text = rich.Text ? rich.Text : S(""),
                        .Length = rich.Length,
                        .Font = font,
                        .WrapWidth = max(16.0f, wrapWidth),
                        .Spans = flat.Styles,
                        .SpanCount = flat.StyleCount,
                    };
                    TextCore::CachedLayout* cached = TextCore::AcquireLayout(req, scratch.Arena, outEpoch);
                    SArena_EndScratch(scratch);
                    return cached;
                }

                void MeasureBlock(Doc* doc, u32 blockIndex, f32 width, u32 widthKey, const Theme& theme, const RenderCallbacks& callbacks)
                {
                    const Block& b = doc->Blocks.Data[blockIndex];
                    BlockLayout& bl = doc->Layouts.Data[blockIndex];
                    bl.BlockId = b.Id;
                    bl.ContentRevision = b.ContentRevision;
                    bl.WidthKey = widthKey;
                    bl.ThemeKey = theme.Key;
                    bl.ContentLeft = ContentLeftOf(b, theme);
                    bl.ContentWidth = max(32.0f, width - bl.ContentLeft);
                    bl.ContentTop = 0.0f;
                    bl.Cached = nullptr;
                    bl.CachedEpoch = 0;
                    bl.RowTops = nullptr;
                    bl.RowCount = 0;
                    bl.ColLefts = nullptr;
                    bl.ColCount = 0;
                    bl.CellLayouts = nullptr;
                    bl.CellEpochs = nullptr;
                    bl.Measured = true;

                    if (b.Kind == NodeKind::Rule)
                    {
                        bl.Height = c_ruleHeight;
                        return;
                    }

                    if (b.Kind == NodeKind::Image)
                    {
                        f32 h = c_defaultImageHeight;
                        if (callbacks.ResolveImage && b.ImageUrl.Length)
                        {
                            const ImageInfo img = callbacks.ResolveImage(callbacks.ImageUserData, b.ImageUrl.Data);
                            if (img.Width > 0 && img.Height > 0)
                            {
                                const f32 scale = min(1.0f, bl.ContentWidth / (f32)img.Width);
                                h = max(c_minImageHeight, min(theme.ImageMaxHeight, (f32)img.Height * scale));
                            }
                        }
                        bl.Height = h;
                        return;
                    }

                    if (b.Kind == NodeKind::CodeBlock)
                    {
                        f32 lh = theme.CodeLineHeight;
                        const Renderer::FontSpec font = BlockFont(b, theme, &lh);
                        const f32 innerW = max(32.0f, bl.ContentWidth - theme.CodePadX * 2.0f);
                        const SArenaTemp scratch = SArena_BeginScratch();
                        const TextCore::LayoutRequest req = {
                            .Text = b.Content.Text ? b.Content.Text : S(""),
                            .Length = b.Content.Length,
                            .Font = font,
                            .WrapWidth = innerW,
                        };
                        bl.Cached = TextCore::AcquireLayout(req, scratch.Arena, &bl.CachedEpoch);
                        SArena_EndScratch(scratch);
                        const TextCore::Layout* layout = TextCore::LayoutOf(bl.Cached);
                        const u32 lines = layout ? max(1u, layout->LineCount) : 1u;
                        const f32 headerH = theme.ShowCodeHeaders ? theme.CodeHeaderHeight : 0.0f;
                        bl.ContentTop = headerH + theme.CodePadY;
                        bl.Height = headerH + theme.CodePadY * 2.0f + (f32)lines * lh;
                        return;
                    }

                    if (b.Kind == NodeKind::Table)
                    {
                        const u32 cols = max(1u, b.Table.ColumnCount);
                        const u32 rows = max(1u, b.Table.RowCount);
                        f32* colLefts = SArena_PushArray<f32>(doc->LayoutArena, cols + 1);
                        f32* rowTops = SArena_PushArray<f32>(doc->LayoutArena, rows + 1);
                        TextCore::CachedLayout** cellLayouts = SArena_PushArray<TextCore::CachedLayout*>(doc->LayoutArena, rows * cols);
                        u32* cellEpochs = SArena_PushArray<u32>(doc->LayoutArena, rows * cols);

                        const f32 colW = max(c_minColWidth, bl.ContentWidth / (f32)cols);
                        for (u32 c = 0; c <= cols; ++c) colLefts[c] = min(bl.ContentWidth, (f32)c * colW);
                        colLefts[cols] = bl.ContentWidth;

                        f32 y = 0.0f;
                        rowTops[0] = 0.0f;
                        for (u32 r = 0; r < rows; ++r)
                        {
                            f32 rowH = theme.LineHeight + theme.TableCellPadY * 2.0f;
                            for (u32 c = 0; c < cols; ++c)
                            {
                                const f32 cw = max(16.0f, (colLefts[c + 1] - colLefts[c]) - theme.TableCellPadX * 2.0f);
                                const RichText& cell = b.Table.Cell(r, c);
                                u32 epoch = 0;
                                TextCore::CachedLayout* cl = AcquireRichLayout(cell, theme.BodyFont, cw, theme, r == 0, b.QuoteDepth > 0, &epoch);
                                cellLayouts[r * cols + c] = cl;
                                cellEpochs[r * cols + c] = epoch;
                                const TextCore::Layout* layout = TextCore::LayoutOf(cl);
                                const u32 lines = layout ? max(1u, layout->LineCount) : 1u;
                                rowH = max(rowH, (f32)lines * theme.LineHeight + theme.TableCellPadY * 2.0f);
                            }
                            y += ceilf(rowH);
                            rowTops[r + 1] = y;
                        }
                        bl.RowTops = rowTops;
                        bl.RowCount = rows;
                        bl.ColLefts = colLefts;
                        bl.ColCount = cols;
                        bl.CellLayouts = cellLayouts;
                        bl.CellEpochs = cellEpochs;
                        bl.Height = max(theme.LineHeight, y);
                        return;
                    }

                    f32 lh = theme.LineHeight;
                    const Renderer::FontSpec font = BlockFont(b, theme, &lh);
                    bl.Cached = AcquireRichLayout(b.Content, font, bl.ContentWidth, theme, b.Kind == NodeKind::Heading, b.QuoteDepth > 0, &bl.CachedEpoch);
                    const TextCore::Layout* layout = TextCore::LayoutOf(bl.Cached);
                    const u32 lines = layout ? max(1u, layout->LineCount) : 1u;
                    bl.Height = max(lh, (f32)lines * lh);
                }

                const TextCore::Layout* EnsureLayoutFor(Doc* doc, u32 blockIndex, u32 row, u32 col, const Theme& theme, const RenderCallbacks& callbacks)
                {
                    if (blockIndex >= doc->Blocks.Count) return nullptr;
                    const u32 widthKey = (u32)max(1.0f, roundf(doc->LayoutWidth));
                    if (blockIndex >= doc->Layouts.Count) return nullptr;
                    BlockLayout& bl = doc->Layouts.Data[blockIndex];
                    const Block& b = doc->Blocks.Data[blockIndex];
                    const f32 prevH = bl.Height;
                    bool remeasured = false;
                    if (!bl.Measured || bl.BlockId != b.Id || bl.ContentRevision != b.ContentRevision || bl.WidthKey != widthKey || bl.ThemeKey != theme.Key)
                    {
                        MeasureBlock(doc, blockIndex, max(64.0f, doc->LayoutWidth), widthKey, theme, callbacks);
                        remeasured = true;
                    }
                    const auto noteHeightShift = [&]()
                    {
                        if (remeasured && fabsf(bl.Height - prevH) >= 0.001f)
                        {
                            doc->LayoutDirtyFrom = min(doc->LayoutDirtyFrom, blockIndex);
                            doc->LayoutDirtyTo = max(doc->LayoutDirtyTo, blockIndex);
                        }
                    };
                    if (b.Kind == NodeKind::Table)
                    {
                        if (row >= bl.RowCount || col >= bl.ColCount || !bl.CellLayouts) { noteHeightShift(); return nullptr; }
                        const u32 idx = row * bl.ColCount + col;
                        if (!bl.CellLayouts[idx] || !TextCore::TryReuseLayoutWidth(bl.CellLayouts[idx], bl.CellEpochs[idx],
                                max(16.0f, (bl.ColLefts[col + 1] - bl.ColLefts[col]) - theme.TableCellPadX * 2.0f)))
                        {
                            MeasureBlock(doc, blockIndex, max(64.0f, doc->LayoutWidth), widthKey, theme, callbacks);
                            remeasured = true;
                        }
                        noteHeightShift();
                        return TextCore::LayoutOf(bl.CellLayouts[idx]);
                    }
                    if (DocOps::IsAtomicKind(b.Kind)) { noteHeightShift(); return nullptr; }
                    const f32 expectedW = b.Kind == NodeKind::CodeBlock ? max(32.0f, bl.ContentWidth - theme.CodePadX * 2.0f) : bl.ContentWidth;
                    if (!bl.Cached || !TextCore::TryReuseLayoutWidth(bl.Cached, bl.CachedEpoch, max(16.0f, expectedW)))
                    {
                        MeasureBlock(doc, blockIndex, max(64.0f, doc->LayoutWidth), widthKey, theme, callbacks);
                        remeasured = true;
                    }
                    noteHeightShift();
                    return TextCore::LayoutOf(bl.Cached);
                }

                Rect32 CellTextRect(const BlockLayout& bl, u32 row, u32 col, const Theme& theme, Rect32 contentOrigin, f32 scrollY)
                {
                    const i32 bx = contentOrigin.Left + (i32)roundf(bl.ContentLeft);
                    const i32 by = contentOrigin.Top + (i32)roundf(bl.Top - scrollY);
                    const i32 left = bx + (i32)roundf(bl.ColLefts[col] + theme.TableCellPadX);
                    const i32 right = bx + (i32)roundf(bl.ColLefts[col + 1] - theme.TableCellPadX);
                    const i32 top = by + (i32)roundf(bl.RowTops[row] + theme.TableCellPadY);
                    const i32 bottom = by + (i32)roundf(bl.RowTops[row + 1] - theme.TableCellPadY);
                    return { left, top, max(left + 1, right), max(top + 1, bottom) };
                }

                Rect32 BlockTextRect(const Block& b, const BlockLayout& bl, const Theme& theme, Rect32 contentOrigin, f32 scrollY)
                {
                    const i32 bx = contentOrigin.Left + (i32)roundf(bl.ContentLeft);
                    const i32 by = contentOrigin.Top + (i32)roundf(bl.Top - scrollY);
                    if (b.Kind == NodeKind::CodeBlock)
                    {
                        const i32 padX = (i32)roundf(theme.CodePadX);
                        const i32 top = by + (i32)roundf(bl.ContentTop);
                        const i32 bottom = by + (i32)roundf(bl.Height - theme.CodePadY);
                        return { bx + padX, top, max(bx + padX + 1, bx + (i32)roundf(bl.ContentWidth) - padX), max(top + 1, bottom) };
                    }
                    return { bx, by, max(bx + 1, bx + (i32)roundf(bl.ContentWidth)), max(by + 1, by + (i32)roundf(bl.Height)) };
                }

                Rect32 TaskCheckboxRect(const BlockLayout& bl, const Theme& theme, Rect32 contentOrigin, f32 scrollY)
                {
                    const i32 size = max(12, (i32)roundf(theme.BodyFont.Size * 0.95f));
                    const i32 right = contentOrigin.Left + (i32)roundf(bl.ContentLeft) - max(4, (i32)roundf(theme.IndentStep * 0.25f));
                    const i32 top = contentOrigin.Top + (i32)roundf(bl.Top - scrollY + (theme.LineHeight - (f32)size) * 0.5f);
                    return { right - size, top, right, top + size };
                }

                const SChar* LinkUrlAtPoint(const Doc& doc, const RichText& rich, const TextCore::Block& tb, Point32 point)
                {
                    if (!rich.SpanCount) return nullptr;
                    const SArenaTemp scratch = SArena_BeginScratch();
                    SArray<TextCore::LinkMark> marks = SArray_Make<TextCore::LinkMark>(scratch.Arena, rich.SpanCount);
                    for (u32 i = 0; i < rich.SpanCount; ++i)
                    {
                        const Span& s = rich.Spans[i];
                        if ((s.Marks & Mark::Link) && s.End > s.Start)
                            SArray_Push(&marks, TextCore::LinkMark{ .Start = s.Start, .Length = s.End - s.Start, .LinkId = s.UrlId });
                    }
                    const SChar* url = nullptr;
                    if (marks.Count)
                    {
                        if (const Opt<u32> hitId = TextCore::LinkAtPoint(tb, marks.Data, marks.Count, point))
                            url = UrlOf(doc, *hitId);
                    }
                    SArena_EndScratch(scratch);
                    return url;
                }

                u32 BlockAtY(const Doc& doc, f32 y)
                {
                    if (!doc.Layouts.Count) return 0;
                    if (y <= 0.0f) return 0;
                    u32 lo = 0;
                    u32 hi = doc.Layouts.Count - 1;
                    while (lo < hi)
                    {
                        const u32 mid = lo + (hi - lo + 1) / 2;
                        if (doc.Layouts.Data[mid].Top <= y) lo = mid;
                        else hi = mid - 1;
                    }
                    return lo;
                }
                f32 EstimateBlockHeight(const Block& b, f32 width, const Theme& theme)
                {
                    if (b.Kind == NodeKind::Rule) return c_ruleHeight;
                    if (b.Kind == NodeKind::Image) return c_defaultImageHeight;
                    if (b.Kind == NodeKind::Table)
                        return (f32)max(2u, b.Table.RowCount) * (theme.LineHeight + theme.TableCellPadY * 2.0f);
                    const u32 charsPerLine = max(1u, (u32)(width / max(6.0f, (f32)theme.BodyFont.Size * 0.55f)));
                    return max(theme.LineHeight, ceilf((f32)(b.Content.Length / charsPerLine + 1)) * theme.LineHeight);
                }

                void SetEstimatedLayout(BlockLayout* bl, const Block& b, f32 width, const Theme& theme)
                {
                    bl->BlockId = b.Id;
                    bl->ContentRevision = 0;
                    bl->WidthKey = 0;
                    bl->ThemeKey = 0;
                    bl->ContentLeft = ContentLeftOf(b, theme);
                    bl->ContentWidth = max(32.0f, width - bl->ContentLeft);
                    bl->ContentTop = 0.0f;
                    bl->Height = EstimateBlockHeight(b, width, theme);
                    bl->Cached = nullptr;
                    bl->CachedEpoch = 0;
                    bl->RowTops = nullptr;
                    bl->RowCount = 0;
                    bl->ColLefts = nullptr;
                    bl->ColCount = 0;
                    bl->CellLayouts = nullptr;
                    bl->CellEpochs = nullptr;
                    bl->Measured = false;
                }

                bool IsLayoutFresh(const BlockLayout& bl, const Block& b, u32 widthKey, u32 themeKey)
                {
                    return bl.Measured && bl.BlockId == b.Id && bl.ContentRevision == b.ContentRevision
                        && bl.WidthKey == widthKey && bl.ThemeKey == themeKey;
                }
            }
        }

        void VisibleBlockRange(const Doc& doc, f32 scrollY, f32 viewportHeight, u32* outFirst, u32* outLast)
        {
            const u32 count = min(doc.Blocks.Count, doc.Layouts.Count);
            if (!count)
            {
                if (outFirst) *outFirst = 0;
                if (outLast) *outLast = 0;
                return;
            }
            const f32 top = max(0.0f, scrollY);
            const f32 bottom = scrollY + max(0.0f, viewportHeight);
            const u32 first = LayoutImpl::BlockAtY(doc, top);
            const u32 last = min(count - 1, LayoutImpl::BlockAtY(doc, bottom) + 1);
            if (outFirst) *outFirst = first;
            if (outLast) *outLast = last;
        }

        void LayoutDocument(Doc* doc, f32 width, const Theme& theme, const RenderCallbacks& callbacks, f32 scrollY, f32 viewportHeight)
        {
            if (!doc) return;
            DocOps::EnsureArenas(doc);
            if (!doc->Blocks.Count) Init(doc);

            const u32 count = doc->Blocks.Count;
            width = max(64.0f, width);
            const u32 widthKey = (u32)roundf(width);
            const u32 fontGen = Renderer::GetDefaultFontGeneration();
            const u32 metricsGen = Renderer::GetFontMetricsGeneration();
            const f32 visTop = max(0.0f, scrollY - theme.LineHeight * 6.0f);
            const f32 visBottom = scrollY + max(viewportHeight, theme.LineHeight * 24.0f) + theme.LineHeight * 6.0f;
            const u32 focusBlock = min(doc->Sel.Focus.Block, count - 1);

            const bool globalReset = doc->LayoutWidth != width || doc->LayoutThemeKey != theme.Key
                || doc->FontGen != fontGen || doc->MetricsGen != metricsGen || doc->Layouts.Count != count;

            if (!globalReset && doc->LayoutDirtyFrom == UINT32_MAX && doc->LayoutRevision == doc->Revision
                && visTop >= doc->LayoutVisTop && visBottom <= doc->LayoutVisBottom
                && LayoutImpl::IsLayoutFresh(doc->Layouts.Data[focusBlock], doc->Blocks.Data[focusBlock], widthKey, theme.Key))
                return;

            if (globalReset)
            {
                SArena_Reset(doc->LayoutArena);
                doc->LayoutWidth = width;
                doc->LayoutThemeKey = theme.Key;
                doc->FontGen = fontGen;
                doc->MetricsGen = metricsGen;
                if (doc->Layouts.Count != count)
                {
                    SArray_Clear(&doc->Layouts);
                    SArray_Reserve(&doc->Layouts, count);
                    memset(doc->Layouts.Data, 0, sizeof(BlockLayout) * count);
                    doc->Layouts.Count = count;
                }
                f32 y = 0.0f;
                for (u32 i = 0; i < count; ++i)
                {
                    if (i) y += LayoutImpl::GapBetween(doc->Blocks.Data[i - 1], doc->Blocks.Data[i], theme);
                    const Block& b = doc->Blocks.Data[i];
                    BlockLayout& bl = doc->Layouts.Data[i];
                    const f32 estH = LayoutImpl::EstimateBlockHeight(b, width, theme);
                    if ((y + estH >= visTop && y <= visBottom) || i == focusBlock)
                        LayoutImpl::MeasureBlock(doc, i, width, widthKey, theme, callbacks);
                    else
                        LayoutImpl::SetEstimatedLayout(&bl, b, width, theme);
                    bl.Top = y;
                    y += bl.Height;
                }
                doc->TotalHeight = max(theme.LineHeight, y);
                doc->LayoutRevision = doc->Revision;
                doc->LayoutDirtyFrom = UINT32_MAX;
                doc->LayoutDirtyTo = 0;
                doc->LayoutVisTop = visTop;
                doc->LayoutVisBottom = visBottom;
                return;
            }

            if (doc->LayoutDirtyFrom < count || doc->LayoutRevision != doc->Revision)
            {
                const u32 start = doc->LayoutDirtyFrom < count ? doc->LayoutDirtyFrom : 0;
                const u32 dirtyTo = doc->LayoutDirtyTo < count ? doc->LayoutDirtyTo : (count - 1);
                f32 y = start ? (doc->Layouts.Data[start - 1].Top + doc->Layouts.Data[start - 1].Height) : 0.0f;
                bool reachedEnd = true;
                for (u32 i = start; i < count; ++i)
                {
                    if (i) y += LayoutImpl::GapBetween(doc->Blocks.Data[i - 1], doc->Blocks.Data[i], theme);
                    const Block& b = doc->Blocks.Data[i];
                    BlockLayout& bl = doc->Layouts.Data[i];
                    if (!LayoutImpl::IsLayoutFresh(bl, b, widthKey, theme.Key))
                    {
                        const f32 estH = LayoutImpl::EstimateBlockHeight(b, width, theme);
                        if ((y + estH >= visTop && y <= visBottom) || i == focusBlock)
                            LayoutImpl::MeasureBlock(doc, i, width, widthKey, theme, callbacks);
                        else
                            LayoutImpl::SetEstimatedLayout(&bl, b, width, theme);
                    }
                    bl.Top = y;
                    y += bl.Height;
                    if (i >= dirtyTo && i + 1 < count)
                    {
                        const f32 nextY = y + LayoutImpl::GapBetween(b, doc->Blocks.Data[i + 1], theme);
                        if (fabsf(nextY - doc->Layouts.Data[i + 1].Top) < 0.001f)
                        {
                            reachedEnd = false;
                            break;
                        }
                    }
                }
                if (reachedEnd) doc->TotalHeight = max(theme.LineHeight, y);
                doc->LayoutRevision = doc->Revision;
                doc->LayoutDirtyFrom = UINT32_MAX;
                doc->LayoutDirtyTo = 0;
            }

            for (u32 pass = 0; pass < 2; ++pass)
            {
                u32 firstVis = 0;
                u32 lastVis = 0;
                VisibleBlockRange(*doc, visTop, visBottom - visTop, &firstVis, &lastVis);
                u32 earliestShift = UINT32_MAX;
                const auto ensureMeasured = [&](u32 idx)
                {
                    const Block& b = doc->Blocks.Data[idx];
                    BlockLayout& bl = doc->Layouts.Data[idx];
                    if (LayoutImpl::IsLayoutFresh(bl, b, widthKey, theme.Key)) return;
                    const f32 oldH = bl.Height;
                    LayoutImpl::MeasureBlock(doc, idx, width, widthKey, theme, callbacks);
                    if (fabsf(bl.Height - oldH) >= 0.001f) earliestShift = min(earliestShift, idx);
                };
                for (u32 i = firstVis; i <= lastVis; ++i) ensureMeasured(i);
                ensureMeasured(focusBlock);
                if (earliestShift == UINT32_MAX) break;

                f32 y = doc->Layouts.Data[earliestShift].Top + doc->Layouts.Data[earliestShift].Height;
                for (u32 i = earliestShift + 1; i < count; ++i)
                {
                    y += LayoutImpl::GapBetween(doc->Blocks.Data[i - 1], doc->Blocks.Data[i], theme);
                    doc->Layouts.Data[i].Top = y;
                    y += doc->Layouts.Data[i].Height;
                }
                doc->TotalHeight = max(theme.LineHeight, y);
            }
            doc->LayoutVisTop = visTop;
            doc->LayoutVisBottom = visBottom;
        }

        Rect32 BlockRect(const Doc& doc, u32 blockIndex, Rect32 contentOrigin, f32 scrollY)
        {
            if (blockIndex >= doc.Layouts.Count) return contentOrigin;
            const BlockLayout& bl = doc.Layouts.Data[blockIndex];
            const i32 left = contentOrigin.Left + (i32)roundf(bl.ContentLeft);
            const i32 top = contentOrigin.Top + (i32)roundf(bl.Top - scrollY);
            return { left, top, left + (i32)roundf(bl.ContentWidth), top + (i32)roundf(bl.Height) };
        }

        Rect32 CaretRect(Doc* doc, Pos pos, const Theme& theme, Rect32 contentOrigin, f32 scrollY)
        {
            if (!doc || !doc->Blocks.Count || !doc->Layouts.Count)
                return { contentOrigin.Left, contentOrigin.Top, contentOrigin.Left + 2, contentOrigin.Top + (i32)ceilf(theme.LineHeight) };
            pos = ClampPos(*doc, pos);
            const Block& b = doc->Blocks.Data[pos.Block];
            const RenderCallbacks none = {};
            const TextCore::Layout* layout = LayoutImpl::EnsureLayoutFor(doc, pos.Block, pos.Row, pos.Col, theme, none);
            const BlockLayout& bl = doc->Layouts.Data[pos.Block];

            if (DocOps::IsAtomicKind(b.Kind))
            {
                const Rect32 br = BlockRect(*doc, pos.Block, contentOrigin, scrollY);
                const i32 x = pos.Offset ? br.Right - 2 : br.Left;
                return { x, br.Top, x + 2, br.Bottom };
            }

            if (b.Kind == NodeKind::Table)
            {
                const Rect32 cellRect = LayoutImpl::CellTextRect(bl, pos.Row, pos.Col, theme, contentOrigin, scrollY);
                if (!layout) return { cellRect.Left, cellRect.Top, cellRect.Left + 2, cellRect.Top + (i32)ceilf(theme.LineHeight) };
                const TextCore::Block tb = TextCore::PlaceBlock(layout, cellRect, theme.LineHeight, LayoutImpl::ToTextAlign(b.Table.Aligns[pos.Col]));
                return TextCore::CaretRect(tb, pos.Offset);
            }

            f32 lh = theme.LineHeight;
            LayoutImpl::BlockFont(b, theme, &lh);
            const Rect32 textRect = LayoutImpl::BlockTextRect(b, bl, theme, contentOrigin, scrollY);
            if (!layout) return { textRect.Left, textRect.Top, textRect.Left + 2, textRect.Top + (i32)ceilf(lh) };
            const TextCore::Block tb = TextCore::PlaceBlock(layout, textRect, lh, Renderer::TextAlign::TopLeft);
            return TextCore::CaretRect(tb, pos.Offset);
        }

        HitResult HitTest(Doc* doc, Point32 point, const Theme& theme, const RenderCallbacks& callbacks, Rect32 contentOrigin, f32 scrollY)
        {
            HitResult hit = {};
            if (!doc || !doc->Blocks.Count || !doc->Layouts.Count) return hit;

            const f32 y = (f32)(point.Y - contentOrigin.Top) + scrollY;
            const u32 bi = LayoutImpl::BlockAtY(*doc, y);
            const Block& b = doc->Blocks.Data[bi];
            hit.Position = { bi, 0, 0, 0 };

            if (b.Kind == NodeKind::TaskItem)
            {
                const BlockLayout& bl = doc->Layouts.Data[bi];
                const Rect32 cb = LayoutImpl::TaskCheckboxRect(bl, theme, contentOrigin, scrollY);
                if (point.X >= cb.Left - 3 && point.X <= cb.Right + 3 && point.Y >= cb.Top - 3 && point.Y <= cb.Bottom + 3)
                {
                    hit.HitTaskCheckbox = true;
                    hit.TaskBlock = bi;
                    return hit;
                }
            }

            if (b.Kind == NodeKind::Rule || b.Kind == NodeKind::Image)
            {
                const Rect32 br = BlockRect(*doc, bi, contentOrigin, scrollY);
                hit.Position.Offset = point.X >= (br.Left + br.Right) / 2 ? 1u : 0u;
                if (b.Kind == NodeKind::Image && b.ImageUrl.Length)
                {
                    hit.ImageUrl = b.ImageUrl.Data;
                    hit.ImageBlock = bi;
                }
                return hit;
            }

            if (b.Kind == NodeKind::CodeBlock)
            {
                const TextCore::Layout* layout = LayoutImpl::EnsureLayoutFor(doc, bi, 0, 0, theme, callbacks);
                if (layout)
                {
                    f32 lh = theme.CodeLineHeight;
                    LayoutImpl::BlockFont(b, theme, &lh);
                    const Rect32 tr = LayoutImpl::BlockTextRect(b, doc->Layouts.Data[bi], theme, contentOrigin, scrollY);
                    const TextCore::Block tb = TextCore::PlaceBlock(layout, tr, lh, Renderer::TextAlign::TopLeft);
                    hit.Position.Offset = TextCore::IndexAt(tb, point);
                }
                return hit;
            }

            if (b.Kind == NodeKind::Table)
            {
                LayoutImpl::EnsureLayoutFor(doc, bi, 0, 0, theme, callbacks);
                const BlockLayout& bl = doc->Layouts.Data[bi];
                if (!bl.RowCount || !bl.ColCount || !bl.RowTops || !bl.ColLefts) return hit;

                const f32 localY = y - bl.Top;
                const f32 localX = (f32)(point.X - contentOrigin.Left) - bl.ContentLeft;
                u32 row = bl.RowCount - 1;
                for (u32 r = 0; r < bl.RowCount; ++r)
                    if (localY < bl.RowTops[r + 1]) { row = r; break; }
                u32 col = bl.ColCount - 1;
                for (u32 c = 0; c < bl.ColCount; ++c)
                    if (localX < bl.ColLefts[c + 1]) { col = c; break; }

                hit.Position.Row = row;
                hit.Position.Col = col;
                const TextCore::Layout* layout = LayoutImpl::EnsureLayoutFor(doc, bi, row, col, theme, callbacks);
                if (layout)
                {
                    const Rect32 cr = LayoutImpl::CellTextRect(bl, row, col, theme, contentOrigin, scrollY);
                    const TextCore::Block tb = TextCore::PlaceBlock(layout, cr, theme.LineHeight, LayoutImpl::ToTextAlign(b.Table.Aligns[col]));
                    hit.Position.Offset = TextCore::IndexAt(tb, point);
                    hit.LinkUrl = LayoutImpl::LinkUrlAtPoint(*doc, b.Table.Cell(row, col), tb, point);
                }
                return hit;
            }

            const TextCore::Layout* layout = LayoutImpl::EnsureLayoutFor(doc, bi, 0, 0, theme, callbacks);
            if (layout)
            {
                f32 lh = theme.LineHeight;
                LayoutImpl::BlockFont(b, theme, &lh);
                const Rect32 tr = LayoutImpl::BlockTextRect(b, doc->Layouts.Data[bi], theme, contentOrigin, scrollY);
                const TextCore::Block tb = TextCore::PlaceBlock(layout, tr, lh, Renderer::TextAlign::TopLeft);
                hit.Position.Offset = TextCore::IndexAt(tb, point);
                hit.LinkUrl = LayoutImpl::LinkUrlAtPoint(*doc, b.Content, tb, point);
            }
            return hit;
        }

        void Navigate(Doc* doc, const Input::NavigateInfo& nav, const Theme& theme, f32 viewportHeight)
        {
            if (!doc || !doc->Blocks.Count) return;
            NormalizeSelection(doc);
            doc->HasTypingMarks = false;
            const bool keepMark = nav.KeepMark;
            const i32 dx = nav.DeltaX;
            const i32 dy = nav.DeltaY;

            if (dx != 0 && !keepMark && !doc->Sel.IsEmpty() && nav.DeltaUnit == Input::Unit::Char)
            {
                Pos low = {};
                Pos high = {};
                Editing::SelectionBounds(*doc, &low, &high);
                const Pos target = dx < 0 ? low : high;
                doc->Sel = { target, target };
                return;
            }

            Pos focus = doc->Sel.Focus;
            const Block& b = doc->Blocks.Data[focus.Block];

            if (dx != 0)
            {
                doc->Sel.DesiredXValid = false;
                const bool forward = dx > 0;
                if (nav.DeltaUnit == Input::Unit::Document)
                {
                    focus = forward ? DocOps::BlockEndPos(doc->Blocks.Data[doc->Blocks.Count - 1], doc->Blocks.Count - 1) : Pos{ 0, 0, 0, 0 };
                }
                else if (nav.DeltaUnit == Input::Unit::Line)
                {
                    const RichText& rich = DocOps::CellAt(b, focus.Row, focus.Col);
                    focus.Offset = forward ? (DocOps::IsAtomicKind(b.Kind) ? 1u : rich.Length) : 0u;
                }
                else
                {
                    const RichText& rich = DocOps::CellAt(b, focus.Row, focus.Col);
                    const u32 maxOff = DocOps::IsAtomicKind(b.Kind) ? 1u : rich.Length;
                    if (forward)
                    {
                        if (focus.Offset < maxOff)
                        {
                            focus.Offset = nav.DeltaUnit == Input::Unit::Word
                                ? Editing::StepWord(rich.Text, rich.Length, focus.Offset, true)
                                : (DocOps::IsAtomicKind(b.Kind) ? 1u : Editing::StepChar(rich.Text, rich.Length, focus.Offset, true));
                        }
                        else if (b.Kind == NodeKind::Table && (focus.Col + 1 < b.Table.ColumnCount || focus.Row + 1 < b.Table.RowCount))
                        {
                            if (focus.Col + 1 < b.Table.ColumnCount) { focus.Col++; focus.Offset = 0; }
                            else { focus.Row++; focus.Col = 0; focus.Offset = 0; }
                        }
                        else if (focus.Block + 1 < doc->Blocks.Count)
                        {
                            focus = { focus.Block + 1, 0, 0, 0 };
                        }
                    }
                    else
                    {
                        if (focus.Offset > 0)
                        {
                            focus.Offset = nav.DeltaUnit == Input::Unit::Word
                                ? Editing::StepWord(rich.Text, rich.Length, focus.Offset, false)
                                : (DocOps::IsAtomicKind(b.Kind) ? 0u : Editing::StepChar(rich.Text, rich.Length, focus.Offset, false));
                        }
                        else if (b.Kind == NodeKind::Table && (focus.Col > 0 || focus.Row > 0))
                        {
                            if (focus.Col > 0) focus.Col--;
                            else { focus.Row--; focus.Col = b.Table.ColumnCount - 1; }
                            focus.Offset = b.Table.Cell(focus.Row, focus.Col).Length;
                        }
                        else if (focus.Block > 0)
                        {
                            focus = DocOps::BlockEndPos(doc->Blocks.Data[focus.Block - 1], focus.Block - 1);
                        }
                    }
                }
                doc->Sel.Focus = ClampPos(*doc, focus);
                if (!keepMark) doc->Sel.Anchor = doc->Sel.Focus;
                return;
            }

            if (dy != 0)
            {
                const bool down = dy > 0;
                const RenderCallbacks none = {};
                if (nav.DeltaUnit == Input::Unit::Document)
                {
                    focus = down ? DocOps::BlockEndPos(doc->Blocks.Data[doc->Blocks.Count - 1], doc->Blocks.Count - 1) : Pos{ 0, 0, 0, 0 };
                    doc->Sel.Focus = focus;
                    if (!keepMark) doc->Sel.Anchor = focus;
                    return;
                }

                const Rect32 origin = { 0, 0, max(64, (i32)roundf(doc->LayoutWidth)), 100000 };
                const Rect32 curCaret = CaretRect(doc, focus, theme, origin, 0.0f);
                if (!doc->Sel.DesiredXValid)
                {
                    doc->Sel.DesiredX = (f32)curCaret.Left;
                    doc->Sel.DesiredXValid = true;
                }
                const f32 targetX = doc->Sel.DesiredX;

                if (nav.DeltaUnit == Input::Unit::Page)
                {
                    const f32 delta = max(theme.LineHeight * 4.0f, viewportHeight * 0.85f);
                    const f32 targetY = max(0.0f, min(doc->TotalHeight - 1.0f, (f32)curCaret.Top + (down ? delta : -delta)));
                    const HitResult h = HitTest(doc, { (i32)roundf(targetX), (i32)roundf(targetY) }, theme, none, origin, 0.0f);
                    doc->Sel.Focus = h.Position;
                    if (!keepMark) doc->Sel.Anchor = doc->Sel.Focus;
                    return;
                }

                const TextCore::Layout* layout = LayoutImpl::EnsureLayoutFor(doc, focus.Block, focus.Row, focus.Col, theme, none);
                if (layout && layout->LineCount > 1)
                {
                    const TextCore::Caret c = TextCore::CaretFromIndex(layout, focus.Offset);
                    if ((!down && c.LineIndex > 0) || (down && c.LineIndex + 1 < layout->LineCount))
                    {
                        const u32 targetLine = down ? c.LineIndex + 1 : c.LineIndex - 1;
                        f32 lh = theme.LineHeight;
                        LayoutImpl::BlockFont(b, theme, &lh);
                        const BlockLayout& bl = doc->Layouts.Data[focus.Block];
                        const Rect32 tr = b.Kind == NodeKind::Table
                            ? LayoutImpl::CellTextRect(bl, focus.Row, focus.Col, theme, origin, 0.0f)
                            : LayoutImpl::BlockTextRect(b, bl, theme, origin, 0.0f);
                        const TextCore::Block tb = TextCore::PlaceBlock(layout, tr, b.Kind == NodeKind::Table ? theme.LineHeight : lh,
                            b.Kind == NodeKind::Table ? LayoutImpl::ToTextAlign(b.Table.Aligns[focus.Col]) : Renderer::TextAlign::TopLeft);
                        const Rect32 lr = TextCore::LineRect(tb, targetLine);
                        focus.Offset = TextCore::IndexAt(tb, { (i32)roundf(targetX), (lr.Top + lr.Bottom) / 2 });
                        doc->Sel.Focus = ClampPos(*doc, focus);
                        if (!keepMark) doc->Sel.Anchor = doc->Sel.Focus;
                        return;
                    }
                }

                if (b.Kind == NodeKind::Table)
                {
                    if (!down && focus.Row > 0)
                    {
                        focus.Row--;
                        focus.Offset = min(focus.Offset, b.Table.Cell(focus.Row, focus.Col).Length);
                        doc->Sel.Focus = focus;
                        if (!keepMark) doc->Sel.Anchor = focus;
                        return;
                    }
                    if (down && focus.Row + 1 < b.Table.RowCount)
                    {
                        focus.Row++;
                        focus.Offset = min(focus.Offset, b.Table.Cell(focus.Row, focus.Col).Length);
                        doc->Sel.Focus = focus;
                        if (!keepMark) doc->Sel.Anchor = focus;
                        return;
                    }
                }

                if (!down && focus.Block > 0)
                {
                    const u32 prevBi = focus.Block - 1;
                    const BlockLayout& prevBl = doc->Layouts.Data[prevBi];
                    const i32 probeY = max(0, (i32)floorf(prevBl.Top + prevBl.Height - theme.LineHeight * 0.4f));
                    const HitResult h = HitTest(doc, { (i32)roundf(targetX), probeY }, theme, none, origin, 0.0f);
                    doc->Sel.Focus = h.Position;
                    if (!keepMark) doc->Sel.Anchor = doc->Sel.Focus;
                }
                else if (down && focus.Block + 1 < doc->Blocks.Count)
                {
                    const u32 nextBi = focus.Block + 1;
                    const BlockLayout& nextBl = doc->Layouts.Data[nextBi];
                    const i32 probeY = (i32)ceilf(nextBl.Top + theme.LineHeight * 0.4f);
                    const HitResult h = HitTest(doc, { (i32)roundf(targetX), probeY }, theme, none, origin, 0.0f);
                    doc->Sel.Focus = h.Position;
                    if (!keepMark) doc->Sel.Anchor = doc->Sel.Focus;
                }
                else
                {
                    focus = down ? DocOps::BlockEndPos(b, focus.Block) : Pos{ focus.Block, 0, 0, 0 };
                    doc->Sel.Focus = focus;
                    if (!keepMark) doc->Sel.Anchor = focus;
                }
            }
        }

        void SelectWordAt(Doc* doc, Pos pos)
        {
            if (!doc || !doc->Blocks.Count) return;
            pos = ClampPos(*doc, pos);
            const Block& b = doc->Blocks.Data[pos.Block];
            if (DocOps::IsAtomicKind(b.Kind))
            {
                doc->Sel = { { pos.Block, 0, 0, 0 }, { pos.Block, 0, 0, 1 } };
                return;
            }
            const RichText& rich = DocOps::CellAt(b, pos.Row, pos.Col);
            u32 s = pos.Offset;
            u32 e = pos.Offset;
            if (s < rich.Length && Editing::IsWordChar(rich.Text[s]))
            {
                while (s > 0 && Editing::IsWordChar(rich.Text[s - 1])) --s;
                while (e < rich.Length && Editing::IsWordChar(rich.Text[e])) ++e;
            }
            else if (s > 0 && Editing::IsWordChar(rich.Text[s - 1]))
            {
                while (s > 0 && Editing::IsWordChar(rich.Text[s - 1])) --s;
            }
            else if (e < rich.Length)
            {
                ++e;
            }
            doc->Sel = { { pos.Block, pos.Row, pos.Col, s }, { pos.Block, pos.Row, pos.Col, e } };
            doc->HasTypingMarks = false;
        }

        void SelectBlockAt(Doc* doc, u32 blockIndex)
        {
            if (!doc || blockIndex >= doc->Blocks.Count) return;
            doc->Sel = { { blockIndex, 0, 0, 0 }, DocOps::BlockEndPos(doc->Blocks.Data[blockIndex], blockIndex) };
            doc->HasTypingMarks = false;
        }

        void Paint(Doc* doc, const Theme& theme, const RenderCallbacks& callbacks, Rect32 contentOrigin, Rect32 clipRect, f32 scrollY,
            bool focused, bool showCaret, const SChar* placeholder)
        {
            if (!doc || !doc->Blocks.Count || !doc->Layouts.Count) return;

            const bool showPlaceholder = placeholder && placeholder[0] && doc->Blocks.Count == 1
                && doc->Blocks.Data[0].Kind == NodeKind::Paragraph && doc->Blocks.Data[0].Content.Length == 0;

            Pos selLow = {};
            Pos selHigh = {};
            const bool hasSel = !doc->Sel.IsEmpty();
            if (hasSel) Editing::SelectionBounds(*doc, &selLow, &selHigh);

            const f32 visTop = max(0.0f, scrollY + (f32)(clipRect.Top - contentOrigin.Top) - theme.LineHeight);
            const f32 visBottom = scrollY + (f32)(clipRect.Bottom - contentOrigin.Top) + theme.LineHeight;
            u32 firstBlock = 0;
            u32 lastBlock = 0;
            VisibleBlockRange(*doc, visTop, max(0.0f, visBottom - visTop), &firstBlock, &lastBlock);

            const SArenaTemp frameTemp = SArena_BeginScratch(GetArena());
            SArray<TextCore::SpanInput> docHighlights = SArray_Make<TextCore::SpanInput>(frameTemp.Arena, 16);
            if (callbacks.HighlightText)
            {
                const SString fullPlain = PlainText(*doc, frameTemp.Arena);
                const u32 rangeStart = PosToOffset(*doc, { firstBlock, 0, 0, 0 });
                const u32 rangeEnd = PosToOffset(*doc, DocOps::BlockEndPos(doc->Blocks.Data[lastBlock], lastBlock));
                TextCore::HighlightCollector collector = {
                    .Range = {
                        .Text = fullPlain.Data->Base,
                        .TextLength = fullPlain.Data->Length,
                        .Start = rangeStart,
                        .Length = rangeEnd >= rangeStart ? rangeEnd - rangeStart : 0,
                        .FirstLine = firstBlock,
                        .LastLine = lastBlock + 1,
                        .Revision = doc->Revision,
                    },
                    .Spans = SArray_Make<TextCore::SpanInput>(frameTemp.Arena, 32),
                    .Lines = SArray_Make<TextCore::LineBand>(frameTemp.Arena, 8),
                };
                TextHighlightSink sink = collector.Sink();
                callbacks.HighlightText(callbacks.TextUserData, collector.Range, &sink);
                docHighlights = collector.Spans;
            }

            const auto appendLocalHighlights = [&](SArray<TextCore::SpanInput>* dst, u32 globalBase, u32 localLen)
            {
                if (!docHighlights.Count || !localLen) return;
                const u32 globalEnd = globalBase + localLen;
                for (u32 i = 0; i < docHighlights.Count; ++i)
                {
                    const TextCore::SpanInput& hs = docHighlights.Data[i];
                    const u32 s = hs.Start;
                    const u32 e = hs.Start + hs.Length;
                    if (e <= globalBase || s >= globalEnd) continue;
                    TextCore::SpanInput local = hs;
                    local.Start = max(s, globalBase) - globalBase;
                    local.Length = min(e, globalEnd) - max(s, globalBase);
                    SArray_Push(dst, local);
                }
            };

            for (u32 bi = firstBlock; bi <= lastBlock; ++bi)
            {
                const Block& b = doc->Blocks.Data[bi];
                if (!DocOps::IsAtomicKind(b.Kind))
                    LayoutImpl::EnsureLayoutFor(doc, bi, 0, 0, theme, callbacks);
                const BlockLayout& bl = doc->Layouts.Data[bi];
                const i32 blockTop = contentOrigin.Top + (i32)roundf(bl.Top - scrollY);
                const i32 blockBottom = blockTop + (i32)roundf(bl.Height);
                if (blockBottom < clipRect.Top || blockTop > clipRect.Bottom) continue;

                for (u8 q = 0; q < b.QuoteDepth; ++q)
                {
                    const i32 barX = contentOrigin.Left + (i32)roundf((f32)q * theme.QuoteGap + theme.QuoteBarInset);
                    const i32 barW = max(2, (i32)roundf(theme.QuoteBarWidth));
                    Renderer::FillRect({ barX, blockTop, barX + barW, blockBottom }, theme.QuoteBarColor);
                }

                if (b.Kind == NodeKind::BulletItem)
                {
                    const f32 r = max(2.0f, theme.BodyFont.Size * 0.18f);
                    const f32 cx = (f32)contentOrigin.Left + bl.ContentLeft - theme.IndentStep * 0.45f;
                    const f32 cy = (f32)blockTop + theme.LineHeight * 0.5f;
                    Renderer::FillEllipse(cx, cy, r, r, theme.MutedColor);
                }
                else if (b.Kind == NodeKind::OrderedItem)
                {
                    SChar num[20] = {};
                    SStr_Format(num, b.Parenthesis ? S("%u)") : S("%u."), max(1u, b.Number));
                    const Rect32 markerRect = {
                        contentOrigin.Left + (i32)roundf((f32)b.QuoteDepth * theme.QuoteGap),
                        blockTop,
                        contentOrigin.Left + (i32)roundf(bl.ContentLeft) - max(4, (i32)roundf(theme.IndentStep * 0.2f)),
                        blockTop + (i32)ceilf(theme.LineHeight),
                    };
                    Renderer::DrawString(SString_FromCStr(GetArena(), num), markerRect, theme.MutedColor, theme.BodyFont,
                        Renderer::TextAlign::MiddleRight, Renderer::TextOverflow::Visible);
                }
                else if (b.Kind == NodeKind::TaskItem)
                {
                    const Rect32 cb = LayoutImpl::TaskCheckboxRect(bl, theme, contentOrigin, scrollY);
                    const f32 cr = max(2.0f, theme.Radius * 0.45f);
                    if (b.Checked)
                    {
                        Renderer::FillRect(cb, theme.CheckboxFill, cr, cr, cr, cr);
                        Renderer::DrawIcon(Icons::Id::Checkmark, cb, theme.CheckboxMark, max((u16)8, (u16)roundf((f32)(cb.Right - cb.Left) * 0.72f)));
                    }
                    else
                    {
                        Renderer::DrawRect(cb, theme.CheckboxBorder, 1, cr, cr, cr, cr);
                    }
                }

                const Rect32 blockRect = BlockRect(*doc, bi, contentOrigin, scrollY);

                if (b.Kind == NodeKind::Rule)
                {
                    const bool selected = hasSel && bi >= selLow.Block && bi <= selHigh.Block
                        && (bi > selLow.Block || selLow.Offset == 0) && (bi < selHigh.Block || selHigh.Offset > 0);
                    if (selected) Renderer::FillRect(blockRect, theme.SelectionColor);
                    const i32 midY = (blockRect.Top + blockRect.Bottom) / 2;
                    Renderer::FillRect({ blockRect.Left, midY, blockRect.Right, midY + 1 }, theme.RuleColor);
                    continue;
                }

                if (b.Kind == NodeKind::Image)
                {
                    const f32 rad = theme.Radius;
                    const bool selected = hasSel && bi >= selLow.Block && bi <= selHigh.Block
                        && (bi > selLow.Block || selLow.Offset == 0) && (bi < selHigh.Block || selHigh.Offset > 0);
                    ImageInfo img = {};
                    if (callbacks.ResolveImage && b.ImageUrl.Length)
                        img = callbacks.ResolveImage(callbacks.ImageUserData, b.ImageUrl.Data);

                    if (Image::IsValid(img.Handle) && img.Width > 0 && img.Height > 0)
                    {
                        const f32 scale = min(min(1.0f, (f32)(blockRect.Right - blockRect.Left) / (f32)img.Width),
                            (f32)(blockRect.Bottom - blockRect.Top) / (f32)img.Height);
                        const i32 dw = max(1, (i32)roundf((f32)img.Width * scale));
                        const i32 dh = max(1, (i32)roundf((f32)img.Height * scale));
                        const Rect32 dst = { blockRect.Left, blockRect.Top, blockRect.Left + dw, blockRect.Top + dh };
                        Renderer::PushClipRect(dst, rad, rad, rad, rad);
                        Renderer::DrawImage(img.Handle, { (f32)dst.Left, (f32)dst.Top, (f32)dst.Right, (f32)dst.Bottom });
                        Renderer::PopClipRect();
                        if (selected) Renderer::FillRect(dst, theme.SelectionColor, rad, rad, rad, rad);
                    }
                    else
                    {
                        Renderer::FillRect(blockRect, theme.CodeBg, rad, rad, rad, rad);
                        Renderer::DrawRect(blockRect, selected ? theme.AccentColor : theme.CodeBorder, 1, rad, rad, rad, rad);
                        const TextView label = b.ImageAlt.Length ? b.ImageAlt : (b.ImageUrl.Length ? b.ImageUrl : TextView{ S("Image"), 5 });
                        Renderer::DrawString(SString_Make(GetArena(), label.Length + 1, label.Data, label.Length),
                            blockRect, theme.MutedColor, theme.BodyFont, Renderer::TextAlign::Center, Renderer::TextOverflow::Ellipsis);
                    }
                    continue;
                }

                if (b.Kind == NodeKind::CodeBlock)
                {
                    const f32 rad = theme.Radius;
                    Renderer::FillRect(blockRect, theme.CodeBg, rad, rad, rad, rad);
                    Renderer::DrawRect(blockRect, theme.CodeBorder, 1, rad, rad, rad, rad);
                    if (theme.ShowCodeHeaders)
                    {
                        const i32 headerBottom = blockRect.Top + (i32)roundf(theme.CodeHeaderHeight);
                        Renderer::FillRect({ blockRect.Left + 1, headerBottom - 1, blockRect.Right - 1, headerBottom }, theme.CodeBorder);
                        if (b.Language.Length)
                        {
                            const i32 langLeft = blockRect.Left + (i32)roundf(theme.CodePadX);
                            const i32 langRight = max(langLeft, blockRect.Right - (i32)roundf(theme.CodePadX + theme.CodeHeaderReserve));
                            const Rect32 langRect = { langLeft, blockRect.Top, langRight, headerBottom };
                            Renderer::DrawString(SString_Make(GetArena(), b.Language.Length + 1, b.Language.Data, b.Language.Length),
                                langRect, theme.MutedColor, theme.CodeHeaderFont, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
                        }
                    }

                    const TextCore::Layout* layout = TextCore::LayoutOf(bl.Cached);
                    if (layout)
                    {
                        const Rect32 tr = LayoutImpl::BlockTextRect(b, bl, theme, contentOrigin, scrollY);
                        const TextCore::Block tb = TextCore::PlaceBlock(layout, tr, theme.CodeLineHeight, Renderer::TextAlign::TopLeft, &clipRect);
                        const SArenaTemp blockScratch = SArena_BeginScratch();
                        SArray<TextCore::SpanInput> spans = SArray_Make<TextCore::SpanInput>(blockScratch.Arena, 32);
                        if (callbacks.HighlightCode && b.Content.Length)
                        {
                            TextCore::HighlightCollector collector = {
                                .Range = { .Text = b.Content.Text, .TextLength = b.Content.Length, .Start = 0, .Length = b.Content.Length, .Revision = b.ContentRevision },
                                .Spans = SArray_Make<TextCore::SpanInput>(blockScratch.Arena, 32),
                                .Lines = SArray_Make<TextCore::LineBand>(blockScratch.Arena, 8),
                            };
                            TextHighlightSink sink = collector.Sink();
                            callbacks.HighlightCode(callbacks.CodeUserData, b.Language.Data, b.Language.Length,
                                b.Content.Text, b.Content.Length, 0, &sink);
                            for (u32 k = 0; k < collector.Spans.Count; ++k) SArray_Push(&spans, collector.Spans.Data[k]);
                        }
                        appendLocalHighlights(&spans, PosToOffset(*doc, { bi, 0, 0, 0 }), b.Content.Length);

                        TextCore::FlattenedSpans flat = {};
                        if (spans.Count && b.Content.Length)
                            TextCore::FlattenSpans(blockScratch.Arena, 0, b.Content.Length, theme.CodeFont, theme.AccentColor, spans.Data, spans.Count, false, &flat);

                        TextCore::PaintLayers layers = {};
                        flat.PaintInto(&layers);
                        if (hasSel && bi >= selLow.Block && bi <= selHigh.Block)
                        {
                            layers.SelectionStart = bi == selLow.Block ? selLow.Offset : 0;
                            layers.SelectionEnd = bi == selHigh.Block ? selHigh.Offset : b.Content.Length;
                            layers.SelectionColor = theme.SelectionColor;
                            layers.MarkSelectionNewline = bi < selHigh.Block;
                        }
                        TextCore::PreparedLines prepared = {};
                        TextCore::PrepareLines(layout, 0, layout->LineCount, &prepared, blockScratch.Arena);
                        TextCore::DrawLines(tb, prepared, theme.CodeText, Renderer::TextOverflow::Visible, layers);
                        TextCore::ReleasePreparedLines(&prepared);
                        SArena_EndScratch(blockScratch);
                    }
                    continue;
                }

                if (b.Kind == NodeKind::Table)
                {
                    if (!bl.RowCount || !bl.ColCount || !bl.RowTops || !bl.ColLefts) continue;
                    const f32 rad = max(2.0f, theme.Radius * 0.75f);
                    const i32 tx = contentOrigin.Left + (i32)roundf(bl.ContentLeft);
                    const i32 ty = contentOrigin.Top + (i32)roundf(bl.Top - scrollY);
                    const i32 tw = (i32)roundf(bl.ContentWidth);
                    const i32 th = (i32)roundf(bl.Height);

                    const i32 headerH = (i32)roundf(bl.RowTops[1]);
                    Renderer::FillRect({ tx, ty, tx + tw, ty + headerH }, theme.TableHeaderBg, rad, rad, 0.0f, 0.0f);

                    if (focused && doc->Sel.Focus.Block == bi && doc->Sel.Focus.Row < bl.RowCount && doc->Sel.Focus.Col < bl.ColCount)
                    {
                        const u32 ar = doc->Sel.Focus.Row;
                        const u32 ac = doc->Sel.Focus.Col;
                        const Rect32 activeCell = {
                            tx + (i32)roundf(bl.ColLefts[ac]),
                            ty + (i32)roundf(bl.RowTops[ar]),
                            tx + (i32)roundf(bl.ColLefts[ac + 1]),
                            ty + (i32)roundf(bl.RowTops[ar + 1]),
                        };
                        Renderer::FillRect(activeCell, theme.TableActiveCellBg);
                    }

                    for (u32 r = 1; r < bl.RowCount; ++r)
                    {
                        const i32 ry = ty + (i32)roundf(bl.RowTops[r]);
                        Renderer::FillRect({ tx, ry, tx + tw, ry + 1 }, r == 1 ? theme.TableHeaderBorder : theme.TableBorder);
                    }
                    for (u32 c = 1; c < bl.ColCount; ++c)
                    {
                        const i32 cx = tx + (i32)roundf(bl.ColLefts[c]);
                        Renderer::FillRect({ cx, ty, cx + 1, ty + th }, theme.TableBorder);
                    }
                    Renderer::DrawRect({ tx, ty, tx + tw, ty + th }, theme.TableBorder, 1, rad, rad, rad, rad);

                    for (u32 r = 0; r < bl.RowCount; ++r)
                    {
                        for (u32 c = 0; c < bl.ColCount; ++c)
                        {
                            const TextCore::Layout* cl = LayoutImpl::EnsureLayoutFor(doc, bi, r, c, theme, callbacks);
                            if (!cl) continue;
                            const RichText& cell = b.Table.Cell(r, c);
                            const Rect32 cr = LayoutImpl::CellTextRect(bl, r, c, theme, contentOrigin, scrollY);
                            const TextCore::Block tb = TextCore::PlaceBlock(cl, cr, theme.LineHeight, LayoutImpl::ToTextAlign(b.Table.Aligns[c]), &clipRect);

                            const SArenaTemp cellScratch = SArena_BeginScratch();
                            SArray<TextCore::SpanInput> spans = SArray_Make<TextCore::SpanInput>(cellScratch.Arena, cell.SpanCount + 4);
                            LayoutImpl::CollectRichSpans(cell, theme, r == 0, b.QuoteDepth > 0, &spans);
                            appendLocalHighlights(&spans, PosToOffset(*doc, { bi, r, c, 0 }), cell.Length);
                            TextCore::FlattenedSpans flat = {};
                            if (spans.Count && cell.Length)
                                TextCore::FlattenSpans(cellScratch.Arena, 0, cell.Length, theme.BodyFont, theme.AccentColor, spans.Data, spans.Count, false, &flat);

                            TextCore::PaintLayers layers = {};
                            flat.PaintInto(&layers);
                            if (hasSel && bi >= selLow.Block && bi <= selHigh.Block)
                            {
                                const Pos cellStartPos = { bi, r, c, 0 };
                                const Pos cellEndPos = { bi, r, c, cell.Length };
                                if (ComparePos(selHigh, cellStartPos) >= 0 && ComparePos(selLow, cellEndPos) <= 0)
                                {
                                    layers.SelectionStart = (bi == selLow.Block && r == selLow.Row && c == selLow.Col) ? selLow.Offset : 0;
                                    layers.SelectionEnd = (bi == selHigh.Block && r == selHigh.Row && c == selHigh.Col) ? selHigh.Offset : cell.Length;
                                    layers.SelectionColor = theme.SelectionColor;
                                    layers.MarkSelectionNewline = ComparePos(selHigh, cellEndPos) > 0;
                                }
                            }
                            TextCore::PreparedLines prepared = {};
                            TextCore::PrepareLines(cl, 0, cl->LineCount, &prepared, cellScratch.Arena);
                            TextCore::DrawLines(tb, prepared, b.QuoteDepth > 0 ? theme.MutedColor : theme.TextColor, Renderer::TextOverflow::Visible, layers);
                            TextCore::ReleasePreparedLines(&prepared);
                            SArena_EndScratch(cellScratch);
                        }
                    }
                    continue;
                }

                const TextCore::Layout* layout = TextCore::LayoutOf(bl.Cached);
                if (layout)
                {
                    f32 lh = theme.LineHeight;
                    const Renderer::FontSpec font = LayoutImpl::BlockFont(b, theme, &lh);
                    const Rect32 tr = LayoutImpl::BlockTextRect(b, bl, theme, contentOrigin, scrollY);
                    const TextCore::Block tb = TextCore::PlaceBlock(layout, tr, lh, Renderer::TextAlign::TopLeft, &clipRect);

                    if (showPlaceholder && bi == 0)
                    {
                        Renderer::DrawString(SString_FromCStr(GetArena(), placeholder), tr, theme.PlaceholderColor, font,
                            Renderer::TextAlign::TopLeft, Renderer::TextOverflow::Ellipsis);
                    }
                    else
                    {
                        const SArenaTemp blockScratch = SArena_BeginScratch();
                        SArray<TextCore::SpanInput> spans = SArray_Make<TextCore::SpanInput>(blockScratch.Arena, b.Content.SpanCount + 4);
                        LayoutImpl::CollectRichSpans(b.Content, theme, b.Kind == NodeKind::Heading, b.QuoteDepth > 0, &spans);
                        appendLocalHighlights(&spans, PosToOffset(*doc, { bi, 0, 0, 0 }), b.Content.Length);
                        TextCore::FlattenedSpans flat = {};
                        if (spans.Count && b.Content.Length)
                            TextCore::FlattenSpans(blockScratch.Arena, 0, b.Content.Length, font, theme.AccentColor, spans.Data, spans.Count, false, &flat);

                        TextCore::PaintLayers layers = {};
                        flat.PaintInto(&layers);
                        if (hasSel && bi >= selLow.Block && bi <= selHigh.Block)
                        {
                            layers.SelectionStart = bi == selLow.Block ? selLow.Offset : 0;
                            layers.SelectionEnd = bi == selHigh.Block ? selHigh.Offset : b.Content.Length;
                            layers.SelectionColor = theme.SelectionColor;
                            layers.MarkSelectionNewline = bi < selHigh.Block;
                        }
                        const u8 baseDecorations = b.Kind == NodeKind::TaskItem && b.Checked ? (u8)Renderer::TextDecoration_Strikethrough : (u8)Renderer::TextDecoration_None;
                        const Color baseColor = (b.Kind == NodeKind::TaskItem && b.Checked) || b.QuoteDepth > 0 ? theme.MutedColor : theme.TextColor;
                        TextCore::PreparedLines prepared = {};
                        TextCore::PrepareLines(layout, 0, layout->LineCount, &prepared, blockScratch.Arena);
                        TextCore::DrawLines(tb, prepared, baseColor, Renderer::TextOverflow::Visible, layers, baseDecorations);
                        TextCore::ReleasePreparedLines(&prepared);
                        SArena_EndScratch(blockScratch);
                    }
                }
            }

            if (focused && showCaret)
            {
                const Rect32 cr = CaretRect(doc, doc->Sel.Focus, theme, contentOrigin, scrollY);
                if (cr.Bottom >= clipRect.Top && cr.Top <= clipRect.Bottom)
                    Renderer::FillRect({ cr.Left, cr.Top, max(cr.Left + 2, cr.Right), cr.Bottom }, theme.CaretColor);
            }

            SArena_EndScratch(frameTemp);
        }
    }
}
