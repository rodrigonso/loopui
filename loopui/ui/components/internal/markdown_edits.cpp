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

        void Push(SArray<SChar>* out, const SChar* text, u32 length)
        {
            for (u32 i = 0; i < length; ++i) SArray_Push(out, text[i]);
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
            void Add(const SChar* text, u32 length) { Push(&Text, text, length); }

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

        TextRange MarkerAt(const SChar* text, const Line& line, u32 depth)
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
            const TextRange marker = MarkerAt(text, opener, depth);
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
            if (index && lines[index - 1].Kind == BlockKind::Paragraph && line.FirstOpened + 1 >= line.Depth)
            {
                u32 end = kept;
                while (end && IsBlank(prefix[end - 1])) --end;
                Push(&text, prefix, end);
                SArray_Push(&text, u'\n');
            }
            Push(&text, prefix, kept);
            Rewrite rewrite(source, selection, arena);
            rewrite.Replace(line.Start, line.Start + ContentStart(line, false), text.Data, text.Count);
            return rewrite.Finish();
        }
    }

    u32 ContentStart(const Line& line, bool hideMarkers)
    {
        const bool hidden = hideMarkers && line.Kind == BlockKind::Heading && !line.Setext && line.TextStart > line.PrefixEnd + line.Level;
        if (hidden || line.Task) return line.TextStart;
        return line.Depth || line.Kind == BlockKind::Code ? line.PrefixEnd : 0;
    }

    bool IsInList(const Line& line) { return (bool)InnermostList(line); }

    bool IsInWord(const Source& source, u32 offset)
    {
        return offset && offset < source.Length && IsWordChar(source.Text[offset - 1]) && IsWordChar(source.Text[offset]);
    }

    namespace
    {
        bool IsSpan(const Inline& item) { return item.Kind != InlineKind::Escape && item.Kind != InlineKind::Entity; }
        bool IsEmphasis(InlineKind kind) { return kind == InlineKind::Strong || kind == InlineKind::Emphasis || kind == InlineKind::Strike; }
        bool IsFormat(InlineKind kind) { return IsEmphasis(kind) || kind == InlineKind::Code; }
    }

    bool IsUnfinished(const Source& source, const InlineBlock& inlines, const Inline& item)
    {
        if (!IsEmphasis(item.Kind) || !item.Start) return false;
        const u32 before = item.Start - 1;
        if (source.Text[before] != source.Text[item.Start]) return false;
        for (u32 i = 0; i < inlines.Count; ++i)
        {
            const Inline& other = inlines.Items[i];
            if ((before >= other.Start && before < other.TextStart) || (before >= other.TextEnd && before < other.End)) return false;
        }
        return true;
    }

    bool IsHidden(const Source& source, const InlineBlock& inlines, const Inline& item)
    {
        if (!source.HideMarkers || item.TextStart == item.TextEnd) return false;
        const bool open = item.Start >= source.Opened.Start && item.End <= source.Opened.End;
        return !open && !IsUnfinished(source, inlines, item);
    }

    namespace
    {
        const SChar* MarkerOf(InlineKind kind)
        {
            switch (kind)
            {
            case InlineKind::Strong: return S("**");
            case InlineKind::Emphasis: return S("*");
            case InlineKind::Strike: return S("~~");
            case InlineKind::Code: return S("`");
            default: return S("[");
            }
        }

        TextRange HiddenRun(const Source& source, const InlineBlock& inlines, u32 offset)
        {
            TextRange run = { offset, offset };
            for (bool again = true; again;)
            {
                again = false;
                for (u32 i = 0; i < inlines.Count; ++i)
                {
                    const Inline& item = inlines.Items[i];
                    if (!IsSpan(item) || !IsHidden(source, inlines, item)) continue;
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
    }

    u32 CaretStop(const Source& source, u32 offset)
    {
        const u32 index = LineAt(*source.Document, offset);
        const Line& line = source.Document->Lines.Data[index];
        if (source.HideMarkers && line.Kind == BlockKind::Rule) return line.End();
        const u32 start = line.Start + ContentStart(line, source.HideMarkers);
        if (offset <= start) return start;
        if (!source.HideMarkers) return offset;

        const InlineBlock& inlines = InlinesOf(source.Document, source.Text, index);
        for (u32 i = 0; i < inlines.Count; ++i)
        {
            const Inline& item = inlines.Items[i];
            if (IsSpan(item) || offset <= item.Start || offset >= item.End || !IsHidden(source, inlines, item)) continue;
            offset = item.Kind == InlineKind::Entity ? item.End : item.Start;
        }
        const TextRange run = HiddenRun(source, inlines, offset);
        u32 stop = max(run.Start, start);
        for (u32 i = 0; i < inlines.Count; ++i)
        {
            const Inline& item = inlines.Items[i];
            if (IsSpan(item) && !IsEmphasis(item.Kind) && item.TextEnd >= run.Start && item.End <= run.End) stop = max(stop, item.End);
        }
        return stop;
    }

    Formats FormatsAt(const Source& source, u32 offset)
    {
        const InlineBlock& inlines = InlinesOf(source.Document, source.Text, LineAt(*source.Document, offset));
        Formats formats = 0;
        for (u32 i = 0; i < inlines.Count; ++i)
        {
            const Inline& item = inlines.Items[i];
            if (IsFormat(item.Kind) && offset >= item.TextStart && offset <= item.TextEnd) formats |= FormatOf(item.Kind);
        }
        return formats;
    }

    namespace
    {
        struct RangeEnds
        {
            InlineBlock First = {};
            InlineBlock Last = {};
            bool Joined = false;
            TextRange Low = {};
            TextRange High = {};
            TextRange Shown = {};

            RangeEnds(const Source& source, u32 low, u32 high, SArena* arena) : Low{ low, low }, High{ high, high }, Shown{ low, high }
            {
                const u32 lines[] = { LineAt(*source.Document, low), LineAt(*source.Document, high) };
                Joined = lines[1] < ParagraphOf(*source.Document, lines[0]).End;
                const auto hasInlines = [&](u32 line, u32 offset)
                {
                    const Line& at = source.Document->Lines.Data[line];
                    return offset >= at.Start + ContentStart(at, source.HideMarkers);
                };
                if (hasInlines(lines[0], low))
                {
                    First = InlinesOf(source.Document, source.Text, lines[0]);
                    First.Items = SArena_PushCopy<Inline>(arena, First.Items, First.Count);
                    Low = HiddenRun(source, First, low);
                }
                if (hasInlines(lines[1], high))
                {
                    Last = Joined ? First : InlinesOf(source.Document, source.Text, lines[1]);
                    High = HiddenRun(source, Last, high);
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
            Formats Kinds() const
            {
                Formats kinds = 0;
                for (u32 i = 0; i < Items.Count; ++i) kinds |= FormatOf(Items.Data[i].Kind);
                return kinds;
            }
            void CopyTo(SArray<SChar>* out, const SChar* text) const
            {
                for (u32 i = 0; i < Items.Count; ++i) Push(out, text + Start(i), Length(i));
            }
            bool HasEmphasis() const
            {
                return Kinds() & (FormatOf(InlineKind::Strong) | FormatOf(InlineKind::Emphasis) | FormatOf(InlineKind::Strike));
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

        void Join(const Source& source, Markers* closers, Markers* openers)
        {
            u32 joined = 0;
            while (closers->Items.Count && joined < openers->Items.Count)
            {
                const u32 last = closers->Items.Count - 1;
                const InlineKind kind = closers->Items.Data[last].Kind;
                const u32 length = closers->Length(last);
                if (!IsFormat(kind) || kind != openers->Items.Data[joined].Kind || length != openers->Length(joined)
                    || source.Text[closers->Start(last)] != source.Text[openers->Start(joined)]) break;
                --closers->Items.Count;
                ++joined;
            }
            openers->Items.Count -= joined;
            if (joined) memmove(openers->Items.Data, openers->Items.Data + joined, openers->Items.Count * sizeof(Inline));
        }

        Opt<Change> JoinPrevious(const Source& source, const InlineBlock& inlines, u32 caret, const SChar* text, u32 length, u32 trail,
            Formats formats, SArena* arena)
        {
            u32 at = caret;
            while (at && IsBlank(source.Text[at - 1])) --at;
            const TextRange run = HiddenRun(source, inlines, at);
            Formats closed = 0;
            for (u32 i = 0; i < inlines.Count; ++i)
            {
                const Inline& item = inlines.Items[i];
                if (IsFormat(item.Kind) && item.TextEnd >= run.Start && item.End <= at) closed |= FormatOf(item.Kind);
            }
            if (!closed || closed != formats || run.Start == at) return {};

            SArray<SChar> out = SArray_Make<SChar>(arena, length + 32);
            Push(&out, source.Text + at, caret - at);
            Push(&out, text, length - trail);
            u32 after = run.Start + out.Count;
            Push(&out, source.Text + run.Start, at - run.Start);
            Push(&out, text + length - trail, trail);
            if (trail) after = run.Start + out.Count;
            return Change{ run.Start, caret, out.Data, out.Count, { after, after }, trail ? Opt<Formats>(formats) : Opt<Formats>{} };
        }
    }

    Opt<Change> Replace(const Source& source, Selection selection, const SChar* text, u32 length, Opt<Formats> formats, SArena* arena)
    {
        if (!source.HideMarkers) return {};
        const u32 low = selection.Low();
        const u32 high = selection.High();
        const RangeEnds ends(source, low, high, arena);
        u32 start = ends.Low.Start;
        u32 end = ends.High.End;

        bool breaks = false;
        for (u32 i = 0; i < length; ++i) breaks |= text[i] == u'\n';
        u32 lead = 0;
        while (!breaks && lead < length && IsBlank(text[lead])) ++lead;
        u32 trail = 0;
        while (!breaks && trail < length - lead && IsBlank(text[length - 1 - trail])) ++trail;
        const u32 core = length - lead - trail;
        const bool typing = low == high && !breaks;
        if (typing && !formats && !lead && !trail) return {};

        if (typing && formats && core)
            if (const Opt<Change> joined = JoinPrevious(source, ends.First, low, text, length, trail, formats.Value, arena)) return joined;

        Markers before = { SArray_Make<Inline>(arena), true };
        Markers after = { SArray_Make<Inline>(arena), false };
        Markers open = { SArray_Make<Inline>(arena), false };
        Markers close = { SArray_Make<Inline>(arena), true };
        const u32 seen = typing || ends.Low.End >= high ? low : ends.Low.End;
        const bool caret = typing || seen == low;
        Formats around = 0;
        Formats inherited = 0;
        bool leaving = false;
        const auto sort = [&](const InlineBlock& inlines, bool first, bool last)
        {
            for (u32 i = 0; i < inlines.Count; ++i)
            {
                const Inline& item = inlines.Items[i];
                if (!IsSpan(item) || !IsHidden(source, inlines, item)) continue;
                const bool isBefore = first && item.TextStart < start && item.End > start;
                const bool isAfter = last && item.TextEnd > end && item.Start < end;
                const bool covered = !isBefore && !isAfter && item.Start >= start && item.End <= end;
                if (!isBefore && !isAfter && !covered) continue;
                const bool contains = first && !breaks && item.TextStart <= seen && (caret ? item.TextEnd >= seen : item.TextEnd > seen);
                if (contains && IsFormat(item.Kind)) inherited |= FormatOf(item.Kind);
                leaving = leaving || (contains && formats && IsFormat(item.Kind) && !(formats.Value & FormatOf(item.Kind)));
                const bool inside = contains && core && !leaving;
                if (inside && IsFormat(item.Kind)) around |= FormatOf(item.Kind);
                if (isBefore && isAfter)
                {
                    if (!breaks && !(leaving && core)) continue;
                    before.Add(item);
                    after.Add(item);
                }
                else if (isBefore) (inside ? close : before).Add(item);
                else if (isAfter) (inside ? open : after).Add(item);
                else if (inside)
                {
                    open.Add(item);
                    close.Add(item);
                }
            }
        };
        sort(ends.First, true, ends.Joined);
        if (!ends.Joined) sort(ends.Last, false, true);
        if (typing && !core && !before.HasEmphasis()) return {};

        Formats added = core && formats && !breaks ? (Formats)(formats.Value & ~around) : (Formats)0;
        u32 blanksBefore = 0;
        while (before.HasEmphasis() && start - blanksBefore > before.Items.Data[0].TextStart && IsBlank(source.Text[start - blanksBefore - 1])) ++blanksBefore;
        u32 blanksAfter = 0;
        while (after.HasEmphasis() && end + blanksAfter < after.Items.Data[after.Items.Count - 1].TextEnd && IsBlank(source.Text[end + blanksAfter])) ++blanksAfter;
        if (added && added == after.Kinds() && !trail && !blanksAfter)
        {
            open = after;
            after.Items = {};
            added = 0;
        }
        if (!breaks)
        {
            const bool apart = blanksBefore || lead;
            if (core && !apart && !added) Join(source, &before, &open);
            if (core && !trail && !blanksAfter && !added) Join(source, &close, &after);
            if (!core && !apart && !blanksAfter) Join(source, &before, &after);
        }
        const bool plain = !before.Items.Count && !after.Items.Count && !open.Items.Count && !close.Items.Count && !added;
        if (plain && start == low && end == high) return {};

        SArray<SChar> out = SArray_Make<SChar>(arena, length + 32);
        constexpr InlineKind c_kinds[] = { InlineKind::Strong, InlineKind::Emphasis, InlineKind::Strike, InlineKind::Code };
        const auto addNew = [&](bool closing)
        {
            for (u32 i = 0; i < LoopUI::ArrayCount(c_kinds); ++i)
            {
                const InlineKind kind = c_kinds[closing ? LoopUI::ArrayCount(c_kinds) - 1 - i : i];
                if (added & FormatOf(kind)) Push(&out, MarkerOf(kind), (u32)SStr_Length(MarkerOf(kind)));
            }
        };

        const u32 origin = start - blanksBefore;
        u32 cursor = origin;
        before.CopyTo(&out, source.Text);
        Push(&out, source.Text + origin, blanksBefore);
        Push(&out, text, lead);
        if (!core && out.Count && (blanksBefore || lead)) cursor = origin + out.Count;
        open.CopyTo(&out, source.Text);
        addNew(false);
        Push(&out, text + lead, core);
        if (core) cursor = origin + out.Count;
        addNew(true);
        close.CopyTo(&out, source.Text);
        Push(&out, text + lead + core, trail);
        if (trail) cursor = origin + out.Count;
        Push(&out, source.Text + end, blanksAfter);
        after.CopyTo(&out, source.Text);

        Change change = { origin, end + blanksAfter, out.Data, out.Count, { cursor, cursor } };
        const bool apart = trail || (!core && before.Items.Count && cursor > origin);
        if (apart && !breaks) change.Typing = formats ? formats.Value : inherited;
        return change;
    }

    namespace
    {
        Opt<Change> Splice(const Source& source, Selection selection, u32 start, u32 end, const SChar* text, u32 length, SArena* arena)
        {
            if (const Opt<Change> change = Replace(source, { end, start }, text, length, {}, arena)) return change;
            Rewrite rewrite(source, selection, arena);
            rewrite.Replace(start, end, text, length);
            return rewrite.Finish();
        }
    }

    namespace
    {
        struct CutMarkers
        {
            Markers Open = {};
            Markers Close = {};

            CutMarkers(const Source& source, const RangeEnds& ends, TextRange range, SArena* arena)
                : Open{ SArray_Make<Inline>(arena), false }, Close{ SArray_Make<Inline>(arena), true }
            {
                for (u32 i = 0; i < ends.First.Count; ++i)
                {
                    const Inline& item = ends.First.Items[i];
                    if (IsHidden(source, ends.First, item) && IsSpan(item) && item.Start < range.Start && item.TextEnd > range.Start) Open.Add(item);
                }
                for (u32 i = 0; i < ends.Last.Count; ++i)
                {
                    const Inline& item = ends.Last.Items[i];
                    if (IsHidden(source, ends.Last, item) && IsSpan(item) && item.End > range.End && item.TextStart < range.End) Close.Add(item);
                }
            }
        };
    }

    const SChar* Copy(const Source& source, Selection selection, SArena* arena)
    {
        const RangeEnds ends(source, selection.Low(), selection.High(), arena);
        const TextRange range = ends.Shown;
        const CutMarkers markers(source, ends, range, arena);
        SArray<SChar> out = SArray_Make<SChar>(arena, range.End - range.Start + 32);
        markers.Open.CopyTo(&out, source.Text);
        Push(&out, source.Text + range.Start, range.End - range.Start);
        markers.Close.CopyTo(&out, source.Text);
        SArray_Push(&out, (SChar)0);
        return out.Data;
    }

    namespace
    {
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

        SArray<u32> DefinitionsFor(const Source& source, LineRange lines, TextRange range, SArena* arena)
        {
            SArray<u32> found = SArray_Make<u32>(arena);
            for (u32 i = lines.First; i < lines.End;)
            {
                const InlineBlock& inlines = InlinesOf(source.Document, source.Text, i);
                for (u32 j = 0; j < inlines.Count; ++j)
                {
                    const Inline& item = inlines.Items[j];
                    if ((item.Kind != InlineKind::Link && item.Kind != InlineKind::Image) || !IsDefined(item)) continue;
                    if (item.End <= range.Start || item.Start >= range.End) continue;
                    const u32 line = LineAt(*source.Document, item.UrlStart);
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

    const SChar* Excerpt(const Source& source, Selection selection, SArena* arena)
    {
        const SArray<Line>& lines = source.Document->Lines;
        TextRange range = { selection.Low(), selection.High() };
        u32 first = LineAt(*source.Document, range.Start);
        u32 last = LineAt(*source.Document, range.End);
        const auto hiddenRun = [&](u32 line, u32 offset) { return HiddenRun(source, InlinesOf(source.Document, source.Text, line), offset); };
        while (first < last && IsPast(lines.Data[first], hiddenRun(first, range.Start).End)) range.Start = lines.Data[++first].Start;
        while (first < last && (lines.Data[last].Kind == BlockKind::FenceOpen
            || hiddenRun(last, range.End).Start <= lines.Data[last].Start + lines.Data[last].TextStart)) range.End = lines.Data[--last].End();
        if (range.Start >= range.End) return S("");

        const Line& top = lines.Data[first];
        const Line& bottom = lines.Data[last];
        const u32 textStart = top.Start + top.TextStart;
        const RangeEnds ends(source, max(range.Start, textStart), max(range.End, textStart), arena);
        range = ends.Shown;
        const auto widen = [&](const InlineBlock& inlines)
        {
            for (u32 i = 0; i < inlines.Count; ++i)
            {
                const Inline& item = inlines.Items[i];
                if (!IsHidden(source, inlines, item) || !IsIndivisible(item)) continue;
                if (range.Start > item.Start && range.Start < item.End) range.Start = item.Start;
                if (range.End > item.Start && range.End < item.End) range.End = item.End;
            }
        };
        widen(ends.First);
        widen(ends.Last);

        const u32 block = BlockStart(lines.Data, first);
        const bool onlyCode = top.Kind == BlockKind::Code && bottom.Kind == BlockKind::Code && block == BlockStart(lines.Data, last);
        const bool wholeLines = ends.Low.Start <= textStart && ends.High.End >= bottom.Start + bottom.TextEnd;
        const bool onlyText = first == last && (IsText(top) ? !wholeLines : top.Kind == BlockKind::FenceOpen || IsInOneCell(source.Text, top, range));
        const bool blocks = !onlyCode && !onlyText;
        if (blocks && !IsText(top)) range.Start = textStart;
        if (blocks && !IsText(bottom)) range.End = bottom.End();

        const BlockKind opener = lines.Data[block].Kind;
        const u32 from = opener == BlockKind::FenceOpen || opener == BlockKind::TableHeader ? block : first;
        const u32 indent = LeadingBlanks(source.Text, lines.Data[from]);
        const u32 outdent = opener == BlockKind::Code ? indent - min(indent, 4u) : indent;
        SArray<SChar> out = SArray_Make<SChar>(arena, range.End - range.Start + 64);
        const auto add = [&](u32 start, u32 end)
        {
            for (u32 i = LineAt(*source.Document, start); start < end; ++i)
            {
                const Line& line = lines.Data[i];
                if (start == line.Start) start += onlyCode ? line.TextStart : min(outdent, LeadingBlanks(source.Text, line));
                const u32 next = min(end, line.End() + 1);
                if (start < next) Push(&out, source.Text + start, next - start);
                start = next;
            }
        };

        for (u32 i = from; blocks && i < first; ++i)
        {
            const BlockKind kind = lines.Data[i].Kind;
            if (kind == BlockKind::FenceOpen || kind == BlockKind::TableHeader || kind == BlockKind::TableDelimiter) add(lines.Data[i].Start, lines.Data[i + 1].Start);
        }
        if (blocks) add(top.Start, textStart);
        const CutMarkers markers(source, ends, range, arena);
        markers.Open.CopyTo(&out, source.Text);
        add(range.Start, range.End);
        markers.Close.CopyTo(&out, source.Text);
        for (u32 i = last + 1; blocks && i < lines.Count && lines.Data[i].Continues; ++i)
        {
            const BlockKind kind = lines.Data[i].Kind;
            if (kind != BlockKind::FenceClose && kind != BlockKind::TableDelimiter && kind != BlockKind::SetextUnderline) continue;
            SArray_Push(&out, u'\n');
            add(lines.Data[i].Start, lines.Data[i].End());
            break;
        }

        const SArray<u32> definitions = DefinitionsFor(source, { first, last + 1 }, range, arena);
        for (u32 i = 0; i < definitions.Count; ++i)
        {
            const Line& line = lines.Data[definitions.Data[i]];
            Push(&out, S("\n\n"), i ? 1 : 2);
            Push(&out, source.Text + line.Start + line.TextStart, line.TextEnd - line.TextStart);
        }
        SArray_Push(&out, (SChar)0);
        return out.Data;
    }

    Opt<Change> BreakLine(const Source& source, Selection selection, SArena* arena)
    {
        const Line* lines = source.Document->Lines.Data;
        const u32 index = LineAt(*source.Document, selection.Low());
        const Line& line = lines[index];
        const u32 marker = line.Start + line.PrefixEnd;
        if (source.HideMarkers && line.Kind == BlockKind::Heading && line.TextStart < line.TextEnd
            && selection.IsEmpty() && selection.Cursor > marker && selection.Cursor == line.Start + ContentStart(line, true))
        {
            selection = { marker, marker };
            if (!line.Depth) return Splice(source, selection, marker, marker, S("\n"), 1, arena);
        }
        if (!line.Depth || selection.Low() < line.Start + ContentStart(line, false)) return {};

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
        const TextRange item = MarkerAt(source.Text, opener, depth);
        const bool sibling = list && !IsCode(line);
        SArray<SChar> text = SArray_Make<SChar>(arena, 32);
        SArray_Push(&text, u'\n');
        for (u32 i = 0; i < (sibling ? item.Start : item.End); ++i) SArray_Push(&text, chars[i] == u'>' || IsBlank(chars[i]) ? chars[i] : u' ');
        if (sibling && line.Containers[depth].Kind == ContainerKind::Ordered)
        {
            SChar number[16] = {};
            const u32 digits = SStr_Format(number, S("%u"), (u32)line.Containers[depth].Number + 1);
            Push(&text, number, digits);
        }
        if (sibling) SArray_Push(&text, chars[item.End - 1]);
        if (list) for (u32 i = WidthOf(source.Text, opener, depth) - (item.End - item.Start); i--;) SArray_Push(&text, u' ');
        if (sibling && line.Task) Push(&text, S("[ ] "), 4);

        u32 end = selection.High();
        while (end < source.Length && IsBlank(source.Text[end])) ++end;
        return Splice(source, { end, end }, selection.Low(), end, text.Data, text.Count, arena);
    }

    Opt<Change> Delete(const Source& source, Selection selection, bool forward, SArena* arena)
    {
        if (!selection.IsEmpty()) return {};
        const SArray<Line>& lines = source.Document->Lines;
        const bool hide = source.HideMarkers;
        u32 index = LineAt(*source.Document, selection.Cursor);
        const auto isRule = [&](u32 line) { return hide && line < lines.Count && lines.Data[line].Kind == BlockKind::Rule; };
        const auto cut = [&](u32 start, u32 end) { return Splice(source, selection, start, end, nullptr, 0, arena); };
        if (isRule(index)) return cut(lines.Data[index].Start + lines.Data[index].PrefixEnd, lines.Data[index].End());
        if (forward)
        {
            if (selection.Cursor != lines.Data[index].End() || ++index == lines.Count) return {};
            if (isRule(index)) return cut(lines.Data[index - 1].End(), lines.Data[index].End());
        }
        else if (selection.Cursor != lines.Data[index].Start + ContentStart(lines.Data[index], hide)) return {};

        const Line& line = lines.Data[index];
        const u32 start = ContentStart(line, hide);
        if (!forward)
        {
            if (start > ContentStart(line, false)) return SetHeading(source, selection, 0, arena);
            if (!start) return index && isRule(index - 1) ? cut(lines.Data[index - 1].Start, line.Start) : Opt<Change>{};
            if (!line.Continues) return RemoveMarker(source, index, selection, arena);
        }
        return start ? cut(lines.Data[index - 1].End(), line.Start + start) : Opt<Change>{};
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
            const TextRange marker = MarkerAt(source.Text, line, depth);
            SChar digits[16] = {};
            const u32 length = SStr_Format(digits, S("%u"), ++number);
            const u32 start = line.Start + marker.Start;
            const u32 numberEnd = line.Start + marker.End - 1;
            if (length <= numberEnd - start) rewrite.Replace(start, numberEnd, digits, length);
        }
        return rewrite.Finish();
    }

    const Inline* Enclosing(const InlineBlock& inlines, InlineKind kind, u32 start, u32 end)
    {
        for (u32 i = 0; i < inlines.Count; ++i)
        {
            const Inline& item = inlines.Items[i];
            if (item.Kind == kind && item.Start <= start && item.End >= end) return &item;
        }
        return nullptr;
    }

    namespace
    {
        TextRange Formattable(const Source& source, Selection selection, const InlineBlock& inlines, u32 low, u32 high)
        {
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

        bool CanSplit(const InlineBlock& inlines, const Inline& item, TextRange range)
        {
            for (u32 i = 0; i < inlines.Count; ++i)
            {
                const Inline& other = inlines.Items[i];
                if (&other != &item && other.Start >= item.TextStart && other.End <= item.TextEnd && other.TextStart <= range.Start && other.TextEnd >= range.End) return false;
            }
            return true;
        }

        template <typename Visit> void ForEachParagraph(const Source& source, Selection selection, Visit&& visit)
        {
            const u32 last = LineAt(*source.Document, selection.High());
            for (u32 i = LineAt(*source.Document, selection.Low()); i <= last;)
            {
                const LineRange paragraph = ParagraphOf(*source.Document, i);
                const Line* lines = source.Document->Lines.Data;
                const Line& line = lines[i];
                i = paragraph.End;
                if (IsCode(line) || line.Kind == BlockKind::TableDelimiter) continue;
                const InlineBlock& inlines = InlinesOf(source.Document, source.Text, paragraph.First);
                TextRange parts[MaxColumns] = { { lines[paragraph.First].Start + lines[paragraph.First].TextStart,
                    lines[paragraph.End - 1].Start + lines[paragraph.End - 1].TextEnd } };
                const bool table = IsTable(line);
                const u32 count = table ? SplitCells(source.Text, line, parts) : 1;
                for (u32 j = 0; j < count; ++j)
                {
                    if (table && (selection.High() < parts[j].Start || selection.Low() > parts[j].End)) continue;
                    const TextRange range = Formattable(source, selection, inlines, parts[j].Start, parts[j].End);
                    if (range.Start < range.End || selection.IsEmpty()) visit(inlines, range);
                }
            }
        }
    }

    Opt<Change> ToggleInline(const Source& source, Selection selection, InlineKind kind, SArena* arena)
    {
        const bool link = kind == InlineKind::Link;
        const SChar* open = MarkerOf(kind);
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
            if (formatted)
            {
                const Inline& item = *Enclosing(inlines, kind, range.Start, range.End);
                if (selection.IsEmpty() || !IsFormat(kind) || !CanSplit(inlines, item, range)) return unwrap(item);
                u32 before = range.Start;
                while (before > item.TextStart && IsBlank(source.Text[before - 1])) --before;
                u32 after = range.End;
                while (after < item.TextEnd && IsBlank(source.Text[after])) ++after;
                if (before > item.TextStart) rewrite.Replace(before, before, source.Text + item.TextEnd, item.End - item.TextEnd);
                else rewrite.Replace(item.Start, item.TextStart);
                if (after < item.TextEnd) rewrite.Replace(after, after, source.Text + item.Start, item.TextStart - item.Start, true);
                else rewrite.Replace(item.TextEnd, item.End);
                return;
            }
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
