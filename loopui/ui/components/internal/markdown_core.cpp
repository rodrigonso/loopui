#include "loopui/pch.h"
#include "loopui/ui/components/internal/markdown_core.h"
#include "loopui/core/perf_internal.h"

namespace UI::MarkdownCore
{
    namespace
    {
        bool IsBlank(SChar c) { return c == u' ' || c == u'\t' || c == u'\r'; }
        bool IsDigit(SChar c) { return c >= u'0' && c <= u'9'; }
        bool IsLetter(SChar c) { return SChar_ToLowerAscii(c) >= u'a' && SChar_ToLowerAscii(c) <= u'z'; }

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
                if (IsDigit(marker.Peek()))
                {
                    u32 number = 0;
                    u32 digits = 0;
                    while (IsDigit(marker.Peek(digits)) && digits <= c_longestNumber) number = number * 10 + (marker.Peek(digits++) - u'0');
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
                while (at < cursor.Length && IsDigit(cursor.Text[at])) ++at;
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

    u32 SplitCells(const SChar* text, const Line& line, Cell (&cells)[MaxColumns])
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

    void Parse(Document* document, const SChar* text, u32 length)
    {
        SArray_Clear(&document->Lines);
        Update(document, text, length, { 0, 0, length });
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

        const SArenaTemp scratch = SArena_BeginScratch();
        SArray<Line> fresh = SArray_Make<Line>(scratch.Arena, 64);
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
        SArena_EndScratch(scratch);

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
                        if (Text[end] == u':' && end > at + 2) scheme = scheme || IsLetter(Text[at + 1]);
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
                    while (end < Length && end - at < c_longest && (IsLetter(Text[end]) || IsDigit(Text[end]) || Text[end] == u'#')) ++end;
                    if (At(end) != u';') return at + 1;
                    u32 value = 0;
                    if (Text[at + 1] == u'#')
                    {
                        const bool hex = SChar_ToLowerAscii(At(at + 2)) == u'x';
                        for (u32 i = at + (hex ? 3 : 2); i < end; ++i)
                        {
                            const SChar digit = SChar_ToLowerAscii(Text[i]);
                            if (!IsDigit(digit) && !(hex && digit >= u'a' && digit <= u'f')) return at + 1;
                            value = value * (hex ? 16 : 10) + (IsDigit(digit) ? digit - u'0' : digit - u'a' + 10);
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
                        case u'W':
                        {
                            at = max(ReadBareUrl(at), at + 1);
                            break;
                        }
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
}
