#include "loopui/pch.h"
#include "loopui/ui/components/internal/markdown_edits.h"

namespace UI::MarkdownEdits
{
    using namespace MarkdownCore;

    namespace
    {
        bool IsBlank(SChar c) { return c == u' ' || c == u'\t'; }
        bool IsDigit(SChar c) { return c >= u'0' && c <= u'9'; }
        bool IsWordChar(SChar c) { return c >= 0x80 || IsDigit(c) || (SChar_ToLowerAscii(c) >= u'a' && SChar_ToLowerAscii(c) <= u'z'); }

        bool IsCode(const Line& line)
        {
            return line.Kind == BlockKind::Code || line.Kind == BlockKind::FenceOpen || line.Kind == BlockKind::FenceClose;
        }

        struct Rewrite
        {
            const Source& From;
            Selection Before = {};
            Selection After = {};
            SArray<SChar> Text = {};
            u32 Start = 0;
            u32 End = 0;
            bool Started = false;

            Rewrite(const Source& source, Selection selection, SArena* arena)
                : From(source), Before(selection), After(selection), Text(SArray_Make<SChar>(arena, 64)) {}

            u32 Position() const { return Start + Text.Count; }
            void Add(SChar c) { SArray_Push(&Text, c); }
            void Add(const SChar* text, u32 length)
            {
                for (u32 i = 0; i < length; ++i) Add(text[i]);
            }

            void Move(u32 before, u32* after, u32 start, u32 end, u32 position, u32 added, bool closes) const
            {
                if (before < start || (before == start && closes)) return;
                *after = position + added + (before > end ? before - end : 0);
            }

            void Replace(u32 start, u32 end, const SChar* text = nullptr, u32 length = 0, bool closes = false)
            {
                if (start == end && !length) return;
                if (!Started) Start = End = start;
                Started = true;
                Add(From.Text + End, start - End);
                Move(Before.Cursor, &After.Cursor, start, end, Position(), length, closes);
                Move(Before.Mark, &After.Mark, start, end, Position(), length, closes);
                Add(text, length);
                End = end;
            }

            Opt<Change> Finish() const
            {
                if (!Started) return {};
                return Change{ Start, End, Text.Data, Text.Count, After };
            }
        };

        struct Marker
        {
            u32 Start = 0;
            u32 End = 0;
        };

        Marker MarkerAt(const SChar* text, const Line& line, u32 depth)
        {
            const SChar* chars = text + line.Start;
            u32 start = 0;
            u32 at = 0;
            for (u32 i = 0; i <= depth; ++i)
            {
                const ContainerKind kind = line.Containers[i].Kind;
                const bool quote = kind == ContainerKind::Quote;
                const bool opened = i >= line.FirstOpened;
                if (quote || opened) while (at < line.PrefixEnd && IsBlank(chars[at])) ++at;
                start = at;
                if (quote && at < line.PrefixEnd && chars[at] == u'>') at += at + 1 < line.PrefixEnd && chars[at + 1] == u' ' ? 2 : 1;
                else if (opened)
                {
                    if (kind == ContainerKind::Ordered) while (IsDigit(chars[at])) ++at;
                    ++at;
                }
            }
            return { start, at };
        }

        u32 WidthOf(const SChar* text, const Line& opener, u32 depth)
        {
            const Marker marker = MarkerAt(text, opener, depth);
            u32 spaces = 0;
            while (marker.End + spaces < opener.Length && IsBlank(text[opener.Start + marker.End + spaces])) ++spaces;
            return marker.End - marker.Start + (spaces && spaces <= 4 ? spaces : 1);
        }

        u32 OpenerOf(const Line* lines, u32 line, u32 depth)
        {
            while (lines[line].FirstOpened > depth) --line;
            return line;
        }

        Opt<u32> InnermostList(const Line& line)
        {
            for (u32 i = line.Depth; i--;)
                if (line.Containers[i].Kind != ContainerKind::Quote) return i;
            return {};
        }

        u32 OuterEnd(const SChar* text, const Line& line, u32 depth) { return depth ? MarkerAt(text, line, depth - 1).End : 0; }

        Opt<Change> RemoveMarker(const Source& source, u32 index, Selection selection, SArena* arena)
        {
            const Line* lines = source.Document->Lines.Data;
            const Line& line = lines[index];
            const u32 kept = line.Depth ? MarkerAt(source.Text, line, line.Depth - 1).Start : 0;
            const SChar* prefix = source.Text + line.Start;

            SArray<SChar> text = SArray_Make<SChar>(arena);
            const auto add = [&](u32 length) { for (u32 i = 0; i < length; ++i) SArray_Push(&text, prefix[i]); };
            if (index && lines[index - 1].Kind == BlockKind::Paragraph && line.FirstOpened + 1 >= line.Depth)
            {
                u32 end = kept;
                while (end && IsBlank(prefix[end - 1])) --end;
                add(end);
                SArray_Push(&text, u'\n');
            }
            add(kept);
            Rewrite rewrite(source, selection, arena);
            rewrite.Replace(line.Start, line.Start + ContentStart(line), text.Data, text.Count);
            return rewrite.Finish();
        }
    }

    u32 ContentStart(const Line& line) { return line.Task ? line.TextStart : line.Kind == BlockKind::Blank && !line.Depth ? 0 : line.PrefixEnd; }

    bool IsInList(const Line& line) { return (bool)InnermostList(line); }

    Opt<Change> BreakLine(const Source& source, Selection selection, SArena* arena)
    {
        const Line* lines = source.Document->Lines.Data;
        const u32 index = LineAt(*source.Document, selection.Low());
        const Line& line = lines[index];
        if (!line.Depth || selection.Low() < line.Start + ContentStart(line)) return {};

        const u32 depth = line.Depth - 1;
        const bool list = line.Containers[depth].Kind != ContainerKind::Quote;
        if (list && line.Kind == BlockKind::Blank && !line.EmptyItem) return {};
        const bool empty = line.Kind == BlockKind::Blank || (line.Task && line.TextStart >= line.TextEnd);
        if (empty && selection.IsEmpty())
        {
            const Opt<Change> outdented = list ? Nest(source, selection, false, arena) : Opt<Change>{};
            return outdented ? outdented : RemoveMarker(source, index, selection, arena);
        }

        const Line& opener = lines[OpenerOf(lines, index, depth)];
        const SChar* chars = source.Text + opener.Start;
        const Marker marker = MarkerAt(source.Text, opener, depth);
        const bool sibling = list && !IsCode(line);
        SArray<SChar> text = SArray_Make<SChar>(arena, 32);
        SArray_Push(&text, u'\n');
        for (u32 i = 0; i < (sibling ? marker.Start : marker.End); ++i) SArray_Push(&text, chars[i] == u'>' || IsBlank(chars[i]) ? chars[i] : u' ');
        if (sibling && line.Containers[depth].Kind == ContainerKind::Ordered)
        {
            SChar number[16] = {};
            const u32 digits = SStr_Format(number, S("%u"), (u32)line.Containers[depth].Number + 1);
            for (u32 i = 0; i < digits; ++i) SArray_Push(&text, number[i]);
        }
        if (sibling) SArray_Push(&text, chars[marker.End - 1]);
        if (list) for (u32 i = WidthOf(source.Text, opener, depth) - (marker.End - marker.Start); i--;) SArray_Push(&text, u' ');
        if (sibling && line.Task) for (u32 i = 0; i < 4; ++i) SArray_Push(&text, S("[ ] ")[i]);

        u32 end = selection.High();
        while (end < source.Length && IsBlank(source.Text[end])) ++end;
        Rewrite rewrite(source, { end, end }, arena);
        rewrite.Replace(selection.Low(), end, text.Data, text.Count);
        return rewrite.Finish();
    }

    Opt<Change> Delete(const Source& source, Selection selection, bool forward, SArena* arena)
    {
        if (!selection.IsEmpty()) return {};
        const SArray<Line>& lines = source.Document->Lines;
        u32 index = LineAt(*source.Document, selection.Cursor);
        if (forward)
        {
            if (selection.Cursor != lines.Data[index].End() || ++index == lines.Count) return {};
        }
        else if (selection.Cursor != lines.Data[index].Start + ContentStart(lines.Data[index])) return {};

        const Line& line = lines.Data[index];
        if (!ContentStart(line)) return {};
        const bool plain = !line.Depth && line.Kind != BlockKind::Code;
        if (!forward && !line.Continues && (!index || !plain)) return RemoveMarker(source, index, selection, arena);

        Rewrite rewrite(source, selection, arena);
        rewrite.Replace(lines.Data[index - 1].End(), line.Start + ContentStart(line));
        return rewrite.Finish();
    }

    Opt<Change> Nest(const Source& source, Selection selection, bool inward, SArena* arena)
    {
        const Line* lines = source.Document->Lines.Data;
        const u32 count = source.Document->Lines.Count;
        u32 first = LineAt(*source.Document, selection.Low());
        const Opt<u32> list = InnermostList(lines[first]);
        if (!list) return {};
        const u32 depth = list.Value;
        first = OpenerOf(lines, first, depth);
        u32 end = LineAt(*source.Document, selection.High()) + 1;
        while (end < count && lines[end].Depth > depth && lines[end].FirstOpened > depth) ++end;

        u32 columns = 0;
        if (inward)
        {
            if (!first || lines[first].FirstOpened < depth || lines[first - 1].Depth <= depth) return {};
            columns = WidthOf(source.Text, lines[OpenerOf(lines, first - 1, depth)], depth);
        }
        else
        {
            if (!depth || lines[first].Containers[depth - 1].Kind == ContainerKind::Quote) return {};
            const u32 parent = OpenerOf(lines, first, depth - 1);
            if (parent == first) return {};
            columns = WidthOf(source.Text, lines[parent], depth - 1);
        }

        Rewrite rewrite(source, selection, arena);
        u32 number = 0;
        for (u32 i = first; i < end; ++i)
        {
            const Line& line = lines[i];
            if (line.Depth <= depth || (line.Kind == BlockKind::Blank && !line.EmptyItem)) continue;
            const u32 at = line.Start + OuterEnd(source.Text, line, depth);
            if (!inward)
            {
                u32 blanks = at;
                for (u32 removed = 0; removed < columns && blanks < line.End() && IsBlank(source.Text[blanks]); ++blanks)
                    removed += source.Text[blanks] == u'\t' ? 4 : 1;
                rewrite.Replace(at, blanks);
                continue;
            }
            SChar spaces[16];
            for (u32 j = 0; j < columns; ++j) spaces[j] = u' ';
            rewrite.Replace(at, at, spaces, columns);
            if (line.FirstOpened > depth || line.Containers[depth].Kind != ContainerKind::Ordered) continue;
            const Marker marker = MarkerAt(source.Text, line, depth);
            SChar digits[16] = {};
            const u32 length = SStr_Format(digits, S("%u"), ++number);
            const u32 start = line.Start + marker.Start;
            const u32 numberEnd = line.Start + marker.End - 1;
            if (length <= numberEnd - start) rewrite.Replace(start, numberEnd, digits, length);
        }
        return rewrite.Finish();
    }

    namespace
    {
        const Inline* Enclosing(const InlineBlock& inlines, InlineKind kind, u32 start, u32 end)
        {
            for (u32 i = 0; i < inlines.Count; ++i)
            {
                const Inline& item = inlines.Items[i];
                if (item.Kind == kind && item.Start <= start && item.End >= end) return &item;
            }
            return nullptr;
        }

        struct TextRange
        {
            u32 Start = 0;
            u32 End = 0;
        };

        TextRange Formattable(const Source& source, Selection selection, const InlineBlock& inlines, LineRange paragraph)
        {
            const Line* lines = source.Document->Lines.Data;
            const u32 low = lines[paragraph.First].Start + lines[paragraph.First].TextStart;
            const u32 high = lines[paragraph.End - 1].Start + lines[paragraph.End - 1].TextEnd;
            TextRange range = { max(selection.Low(), low), min(selection.High(), high) };
            if (selection.IsEmpty())
            {
                range = { selection.Cursor, selection.Cursor };
                while (range.Start > low && IsWordChar(source.Text[range.Start - 1])) --range.Start;
                while (range.End < high && IsWordChar(source.Text[range.End])) ++range.End;
            }
            const auto isSpace = [&](u32 at) { return IsBlank(source.Text[at]) || source.Text[at] == u'\n'; };
            while (range.Start < range.End && isSpace(range.Start)) ++range.Start;
            while (range.Start < range.End && isSpace(range.End - 1)) --range.End;

            for (u32 i = 0; range.Start < range.End && i < inlines.Count; ++i)
            {
                const Inline& item = inlines.Items[i];
                if (range.Start >= item.End || range.End <= item.Start) continue;
                if (item.Kind != InlineKind::Code && range.Start >= item.TextStart && range.End <= item.TextEnd) continue;
                range = { min(range.Start, item.Start), max(range.End, item.End) };
            }
            return range;
        }

        template <typename Visit> void ForEachParagraph(const Source& source, Selection selection, Visit&& visit)
        {
            const u32 last = LineAt(*source.Document, selection.High());
            for (u32 i = LineAt(*source.Document, selection.Low()); i <= last;)
            {
                const LineRange paragraph = ParagraphOf(*source.Document, i);
                const Line& line = source.Document->Lines.Data[i];
                i = paragraph.End;
                if (IsCode(line)) continue;
                const InlineBlock& inlines = InlinesOf(source.Document, source.Text, paragraph.First);
                const TextRange range = Formattable(source, selection, inlines, paragraph);
                if (range.Start < range.End || selection.IsEmpty()) visit(inlines, range);
            }
        }
    }

    Opt<Change> ToggleInline(const Source& source, Selection selection, InlineKind kind, SArena* arena)
    {
        const bool link = kind == InlineKind::Link;
        const SChar* open = link ? S("[") : kind == InlineKind::Strong ? S("**") : kind == InlineKind::Emphasis ? S("*")
            : kind == InlineKind::Strike ? S("~~") : S("`");
        const u32 length = (u32)SStr_Length(open);

        bool formatted = true;
        ForEachParagraph(source, selection, [&](const InlineBlock& inlines, TextRange range)
        {
            formatted = formatted && Enclosing(inlines, kind, range.Start, range.End);
        });

        Rewrite rewrite(source, selection, arena);
        const auto unwrap = [&](const Inline& item)
        {
            rewrite.Replace(item.Start, item.TextStart);
            rewrite.Replace(item.TextEnd, item.End);
        };
        ForEachParagraph(source, selection, [&](const InlineBlock& inlines, TextRange range)
        {
            if (formatted) return unwrap(*Enclosing(inlines, kind, range.Start, range.End));
            if (range.Start == range.End && !link)
            {
                const u32 at = range.Start;
                u32 run = 0;
                while (run < at && at + run < source.Length && source.Text[at - run - 1] == open[0] && source.Text[at + run] == open[0]) ++run;
                if (kind == InlineKind::Emphasis ? run % 2 == 1 : run >= length) return rewrite.Replace(at - length, at + length);
            }
            rewrite.Replace(range.Start, range.Start, open, length);
            u32 reached = range.Start;
            for (u32 i = 0; i < inlines.Count; ++i)
            {
                const Inline& item = inlines.Items[i];
                if (item.Kind != kind || item.Start < reached || item.End > range.End) continue;
                unwrap(item);
                reached = item.End;
            }
            rewrite.Replace(range.End, range.End, link ? S("](") : open, link ? 2 : length, true);
            if (!link) return;
            if (range.Start < range.End) rewrite.After = { rewrite.Position(), rewrite.Position() };
            rewrite.Add(u')');
        });
        return rewrite.Finish();
    }

    Opt<Change> SetHeading(const Source& source, Selection selection, u32 level, SArena* arena)
    {
        const SArray<Line>& lines = source.Document->Lines;
        u32 first = LineAt(*source.Document, selection.Low());
        u32 last = LineAt(*source.Document, selection.High());
        while (lines.Data[first].Continues && (lines.Data[first].Setext || lines.Data[first].Kind == BlockKind::SetextUnderline)) --first;
        while (lines.Data[last].Setext && last + 1 < lines.Count) ++last;

        if (lines.Data[first].Kind == BlockKind::Heading && lines.Data[first].Level == level) level = 0;
        const u32 length = level ? level + 1 : 0;
        const SChar* marker = &S("###### ")[7 - length];

        Rewrite rewrite(source, selection, arena);
        for (u32 i = first; i <= last; ++i)
        {
            const Line& line = lines.Data[i];
            const bool heading = line.Kind == BlockKind::Heading;
            const u32 text = line.Start + line.TextStart;
            if (line.Kind == BlockKind::SetextUnderline) rewrite.Replace(lines.Data[i - 1].End(), line.End());
            else if (line.Setext && line.Continues) rewrite.Replace(lines.Data[i - 1].End(), text, S(" "), 1);
            else if (!line.Task && (heading || line.Kind == BlockKind::Paragraph || (line.Kind == BlockKind::Blank && first == last)))
            {
                rewrite.Replace(line.Start + line.PrefixEnd, text, marker, length);
                if (heading) rewrite.Replace(line.Start + line.TextEnd, line.End());
            }
        }
        return rewrite.Finish();
    }
}
