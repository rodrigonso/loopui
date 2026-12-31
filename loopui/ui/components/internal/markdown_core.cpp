#include "loopui/pch.h"
#include "loopui/ui/components/internal/markdown_core.h"
#include "loopui/core/perf_internal.h"
#include "loopui/ui/components/internal/component.h"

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

        bool Contains(const SChar* set, SChar c)
        {
            for (; *set; ++set)
                if (*set == c) return true;
            return false;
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
            u32 TitleStart = 0;
            u32 TitleEnd = 0;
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
            *target = {};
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
            if (last >= end || text[last] != close) return true;
            target->TitleStart = title + 1;
            target->TitleEnd = last;
            target->End = last + 1;
            return true;
        }

        u32 Unescape(const SChar* text, u32 length, SChar* out)
        {
            u32 count = 0;
            for (u32 i = 0; i < length; ++i)
            {
                if (text[i] == u'\\' && i + 1 < length && IsAsciiPunctuation(text[i + 1])) ++i;
                out[count++] = text[i];
            }
            return count;
        }

        namespace HtmlSyntax
        {
            struct Section
            {
                const SChar* Open = nullptr;
                const SChar* Close = nullptr;
            };
            constexpr Section c_sections[] = {
                { S("<!--"), S("-->") }, { S("<?"), S("?>") }, { S("<![CDATA["), S("]]>") }, { S("<!"), S(">") },
                { S("<script"), S("</script>") }, { S("<pre"), S("</pre>") }, { S("<style"), S("</style>") }, { S("<textarea"), S("</textarea>") },
            };
            constexpr u8 c_inlineSections = 4;
            constexpr u8 c_element = (u8)LoopUI::ArrayCount(c_sections) + 1;
            constexpr const SChar* c_elements[] = {
                S("address"), S("article"), S("aside"), S("base"), S("basefont"), S("blockquote"), S("body"), S("caption"), S("center"), S("col"),
                S("colgroup"), S("dd"), S("details"), S("dialog"), S("dir"), S("div"), S("dl"), S("dt"), S("fieldset"), S("figcaption"),
                S("figure"), S("footer"), S("form"), S("frame"), S("frameset"), S("h1"), S("h2"), S("h3"), S("h4"), S("h5"), S("h6"), S("head"),
                S("header"), S("hr"), S("html"), S("iframe"), S("legend"), S("li"), S("link"), S("main"), S("menu"), S("menuitem"), S("nav"),
                S("noframes"), S("ol"), S("optgroup"), S("option"), S("p"), S("param"), S("search"), S("section"), S("summary"), S("table"),
                S("tbody"), S("td"), S("tfoot"), S("th"), S("thead"), S("title"), S("tr"), S("track"), S("ul"),
            };

            bool IsNameChar(SChar c) { return SChar_IsLetterAscii(c) || SChar_IsDigitAscii(c); }

            bool StartsWith(const SChar* text, u32 at, u32 end, const SChar* literal)
            {
                const u32 length = SStr_Length(literal);
                return at + length <= end && SStr_EqualsCountedIgnoreCaseAscii(text + at, length, literal, length);
            }

            u32 CloseEnd(const SChar* text, u32 at, u32 end, u8 section)
            {
                const SChar* close = c_sections[section - 1].Close;
                for (; at < end; ++at)
                    if (StartsWith(text, at, end, close)) return at + SStr_Length(close);
                return 0;
            }

            u8 SectionAt(const SChar* text, u32 at, u32 end)
            {
                for (u8 i = 0; i < LoopUI::ArrayCount(c_sections); ++i)
                {
                    const SChar* open = c_sections[i].Open;
                    if (!StartsWith(text, at, end, open)) continue;
                    const u32 next = at + SStr_Length(open);
                    const SChar after = next < end ? text[next] : u'\n';
                    const bool named = i >= c_inlineSections;
                    const bool declaration = i + 1 == c_inlineSections;
                    if (named ? IsSpace(after) || after == u'>' : !declaration || SChar_IsLetterAscii(after)) return i + 1;
                }
                return 0;
            }

            u8 BlockAt(const SChar* text, u32 at, u32 end)
            {
                if (at >= end || text[at] != u'<') return 0;
                if (const u8 section = SectionAt(text, at, end)) return section;
                const u32 name = at + 1 + StartsWith(text, at, end, S("</"));
                u32 stop = name;
                while (stop < end && IsNameChar(text[stop])) ++stop;
                if (stop < end && !IsSpace(text[stop]) && text[stop] != u'>' && !StartsWith(text, stop, end, S("/>"))) return 0;
                for (const SChar* element : c_elements)
                    if (SStr_EqualsCountedIgnoreCaseAscii(text + name, stop - name, element, SStr_Length(element))) return c_element;
                return 0;
            }

            u32 TagEnd(const SChar* text, u32 at, u32 end)
            {
                const u8 section = SectionAt(text, at, end);
                if (section && section <= c_inlineSections) return max(at, CloseEnd(text, at + 2, end, section));
                const bool closing = StartsWith(text, at, end, S("</"));
                u32 next = at + 1 + closing;
                if (text[at] != u'<' || next >= end || !SChar_IsLetterAscii(text[next])) return at;
                while (next < end && (IsNameChar(text[next]) || text[next] == u'-')) ++next;
                const auto skipSpace = [&]()
                {
                    const u32 from = next;
                    while (next < end && IsSpace(text[next])) ++next;
                    return next > from;
                };
                while (skipSpace() && !closing && next < end && (SChar_IsLetterAscii(text[next]) || Contains(S("_:"), text[next])))
                {
                    while (next < end && (IsNameChar(text[next]) || Contains(S("_:.-"), text[next]))) ++next;
                    const u32 name = next;
                    skipSpace();
                    if (next == end || text[next] != u'=')
                    {
                        next = name;
                        continue;
                    }
                    ++next;
                    skipSpace();
                    if (next == end) return at;
                    const u32 value = next;
                    const SChar quote = text[value];
                    if (Contains(S("\"'"), quote))
                    {
                        do ++next; while (next < end && text[next] != quote);
                        if (next == end) return at;
                        ++next;
                        continue;
                    }
                    while (next < end && !IsSpace(text[next]) && !Contains(S("\"'=<>`"), text[next])) ++next;
                    if (next == value) return at;
                }
                if (!closing && next < end && text[next] == u'/') ++next;
                return next < end && text[next] == u'>' ? next + 1 : at;
            }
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

            u8 OpenHtml(const Line& line) { return line.Kind == BlockKind::Html ? line.Level : 0; }

            bool SameState(const Line& a, const Line& b)
            {
                if (OpenHtml(a) != OpenHtml(b)) return false;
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
                const u32 next = cursor.Position + 1;
                if (cursor.Peek() == u'-' && next < cursor.Length && IsBlank(cursor.Text[next])) return 0;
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

            void ReadHtml(Line* line, const Cursor& cursor, u8 section)
            {
                line->Kind = BlockKind::Html;
                line->PrefixEnd = line->TextStart = cursor.Position;
                line->TextEnd = line->Length;
                const bool ends = section != HtmlSyntax::c_element && HtmlSyntax::CloseEnd(cursor.Text, cursor.Position, cursor.Length, section);
                line->Level = ends ? 0 : section;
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
                const u8 openHtml = all ? OpenHtml(before) : 0;
                if (openHtml && (openHtml != HtmlSyntax::c_element || !cursor.IsBlankAhead()))
                {
                    line.Continues = true;
                    return ReadHtml(&line, cursor, openHtml);
                }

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
                    if (const u8 section = HtmlSyntax::BlockAt(mark.Text, mark.Position, mark.Length)) return ReadHtml(&line, cursor, section);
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

    u32 LanguageLength(const SChar* info, u32 length)
    {
        u32 end = 0;
        while (end < length && !Contains(S(" \t\n`"), info[end])) ++end;
        return end;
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
                u32 MissingHtmlEnds = 0;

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

                void PushLink(const Bracket& bracket, u32 textEnd, u32 end, const LinkTarget& target)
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
                    SArray_Push(&Items, {
                        .Kind = bracket.Image ? InlineKind::Image : InlineKind::Link,
                        .Start = bracket.Position,
                        .TextStart = textStart,
                        .TextEnd = textEnd,
                        .End = end,
                        .UrlStart = target.UrlStart,
                        .UrlEnd = target.UrlEnd,
                        .TitleStart = target.TitleStart,
                        .TitleEnd = target.TitleEnd,
                    });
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
                            PushLink(bracket, at, end + 1, { Map[target.UrlStart], Map[target.UrlEnd], Map[target.TitleStart], Map[target.TitleEnd] });
                            return end + 1;
                        }
                        if (Unfinished && (!parsed || end == Length))
                        {
                            PushLink(bracket, at, Length, {});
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
                    PushLink(bracket, at, end, target);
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
                    if (At(end) == u'>' && (scheme || address))
                    {
                        PushAutolink(at, at + 1, end, end + 1);
                        return end + 1;
                    }
                    const u8 section = HtmlSyntax::SectionAt(Text, at, Length);
                    const u32 sectionBit = section <= HtmlSyntax::c_inlineSections ? 1u << section >> 1 : 0;
                    const u32 tagEnd = MissingHtmlEnds & sectionBit ? at : HtmlSyntax::TagEnd(Text, at, Length);
                    if (tagEnd == at)
                    {
                        MissingHtmlEnds |= sectionBit;
                        return at + 1;
                    }
                    SArray_Push(&Items, { InlineKind::Html, 0, at, at, tagEnd, tagEnd });
                    return tagEnd;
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
                        if (value < u' ' || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) return at + 1;
                    }
                    else
                    {
                        for (const NamedEntity& entity : c_entities)
                            if (SStr_EqualsCounted(Text + at + 1, end - at - 1, entity.Name, SStr_Length(entity.Name))) value = entity.Char;
                        if (!value) return at + 1;
                    }
                    SArray_Push(&Items, { InlineKind::Entity, value, at, at, end + 1, end + 1 });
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
        u32 count = length;
        if (bare) SStr_CopyRaw(out + schemeLength, url, length);
        else count = Unescape(url, length, out + schemeLength);
        out[schemeLength + count] = u'\0';
        return out;
    }

    const SChar* TitleOf(const SChar* text, const Inline& link, SArena* arena)
    {
        const u32 length = link.TitleEnd - link.TitleStart;
        SChar* out = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
        out[Unescape(text + link.TitleStart, length, out)] = u'\0';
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
                return line.Depth || line.Kind == BlockKind::Code || line.Kind == BlockKind::Html ? line.PrefixEnd : 0;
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
                return item.Kind != InlineKind::Html && item.TextStart != item.TextEnd && !IsUnfinished(text, inlines, item);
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
                return line.Kind == BlockKind::Paragraph || line.Kind == BlockKind::Heading || line.Kind == BlockKind::Code
                    || line.Kind == BlockKind::Html;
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

    u16 Typography::CodeSizeAt(u16 fontSize) const
    {
        return max((u16)1, (u16)((f32)fontSize * (f32)CodeSize / (f32)max(Font.Size, (u16)1) + 0.5f));
    }

    namespace Style
    {
        f32 HeadingSize(u32 level)
        {
            constexpr f32 c_sizes[] = { 1.7f, 1.4f, 1.2f, 1.05f, 1.0f, 0.92f };
            return c_sizes[clamp(level, 1u, 6u) - 1];
        }

        f32 SpaceAbove(bool heading, bool belowHeading, bool apart, bool nested)
        {
            if (heading) return 1.2f;
            if (belowHeading) return 0.5f;
            if (apart) return 0.8f;
            return nested ? 0.25f : 0.5f;
        }

        void ApplyCode(TextSpan* span, const Typography& type, u16 fontSize)
        {
            span->FontFamily = type.CodeFont;
            span->FontSize = type.CodeSizeAt(fontSize);
            span->BackgroundColor = Theme::GetColor(Theme::ColorToken::SurfaceSubtle);
            span->CornerRadius = Sp(Theme::Spacing::XS);
            span->HorizontalPadding = Sp(Theme::Spacing::XXS);
        }

        void ApplyLink(TextSpan* span, bool active)
        {
            const Color accent = Theme::GetColor(Theme::ColorToken::Accent);
            span->TextColor = accent;
            span->Decorations = (u8)(span->Decorations.Or(0) | (u8)Renderer::TextDecoration_Underline);
            span->DecorationColor = active ? accent : Theme::GetColor(Theme::ColorToken::TextMuted);
        }

        static i32 MarkerRight(const Rect32& indent, const Typography& type) { return indent.Right - type.Em(0.45f); }

        Rect32 TaskBox(const Rect32& indent, const Typography& type)
        {
            const i32 size = type.Em(1.0f);
            const i32 right = MarkerRight(indent, type);
            const i32 top = (indent.Top + indent.Bottom - size) / 2;
            return { right - size, top, right, top + size };
        }

        void DrawMarker(const Container& item, Opt<bool> checked, Rect32 indent, const Typography& type)
        {
            if (checked)
            {
                const Rect32 box = TaskBox(indent, type);
                const u16 radius = Sp(3);
                if (*checked)
                {
                    Renderer::FillRect(box, Theme::GetColor(Theme::ColorToken::Accent), radius, radius, radius, radius);
                    Renderer::DrawIcon(Icons::Id::Checkmark, box, Theme::GetColor(Theme::ColorToken::AccentForeground), type.Em(0.8f));
                }
                else Renderer::DrawRect(box, Theme::GetColor(Theme::ColorToken::BorderStrong), 1, radius, radius, radius, radius);
                return;
            }
            const Color color = Theme::GetColor(Theme::ColorToken::TextSecondary);
            indent.Right = MarkerRight(indent, type);
            if (item.Kind == ContainerKind::Bullet)
            {
                const f32 radius = (f32)type.Font.Size * 0.17f;
                Renderer::FillEllipse((f32)indent.Right - radius * 2.0f, (f32)(indent.Top + indent.Bottom) * 0.5f, radius, radius, color);
                return;
            }
            SChar number[16] = {};
            SStr_Format(number, item.Parenthesis ? S("%u)") : S("%u."), (u32)item.Number);
            Renderer::DrawString(SString_FromCStr(GetArena(), number), indent, color, type.Font, Renderer::TextAlign::MiddleRight);
        }

        void DrawQuoteBar(i32 left, i32 top, i32 bottom)
        {
            Renderer::FillRect({ left, top, left + Sp(3), bottom }, Theme::GetColor(Theme::ColorToken::BorderStrong));
        }

        void DrawRule(const Rect32& row)
        {
            const i32 middle = (row.Top + row.Bottom) / 2;
            Renderer::FillRect({ row.Left, middle, row.Right, middle + 1 }, Theme::GetColor(Theme::ColorToken::BorderStrong));
        }

        void DrawCodePanel(const Rect32& rect, const Typography& type, const SChar* language, u32 length)
        {
            const u16 radius = ControlCornerRadius();
            Renderer::FillRect(rect, Theme::GetColor(Theme::ColorToken::SurfaceSunken), radius, radius, radius, radius);
            Renderer::DrawRect(rect, Theme::GetColor(Theme::ColorToken::Border), 1, radius, radius, radius, radius);
            if (!type.CodeHeader || !length) return;
            const i32 padding = type.Em(CodePadding);
            Renderer::FontSpec font = type.Font;
            font.Size = Em(Theme::Type::Caption);
            Renderer::DrawString(SString_Make(GetArena(), length + 1, language, length),
                { rect.Left + padding, rect.Top, rect.Right - padding - type.CodeHeader, rect.Top + type.CodeHeader },
                Theme::GetColor(Theme::ColorToken::TextSecondary), font, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
        }

        void DrawPicture(::Image::Handle image, const Rect32& rect, const Typography& type, const SChar* label, u32 length, bool selected)
        {
            const u16 radius = ControlCornerRadius();
            if (::Image::GetInfo(image).Status == ::Image::Status::Ready)
            {
                Renderer::PushClipRect(rect, radius, radius, radius, radius);
                Renderer::DrawImage(image, { (f32)rect.Left, (f32)rect.Top, (f32)rect.Right, (f32)rect.Bottom });
                Renderer::PopClipRect();
            }
            else
            {
                Renderer::FillRect(rect, Theme::GetColor(Theme::ColorToken::SurfaceSunken), radius, radius, radius, radius);
                Renderer::DrawString(SString_Make(GetArena(), length + 1, label, length), rect, Theme::GetColor(Theme::ColorToken::TextSecondary),
                    type.Font, Renderer::TextAlign::Center, Renderer::TextOverflow::Ellipsis);
            }
            if (selected) Renderer::FillRect(rect, Theme::GetColor(Theme::ColorToken::Selection), radius, radius, radius, radius);
        }
    }

    namespace Wysiwyg
    {
        static u32 AddResource(Doc* doc, const Resource& resource);
        static u32 InternLink(Doc* doc, const Resource& link);
        static const Resource& ResourceOf(const Doc& doc, u32 id);
        static Pos ClampPos(const Doc& doc, Pos pos);
        static void NormalizeSelection(Doc* doc);
        static u32 StepOffset(Doc* doc, Pos pos, Input::Unit unit, bool forward, const Typography* type);

        Nesting Nesting::OuterQuotes() const
        {
            u32 depth = Depth;
            while (depth && IsList(depth - 1)) --depth;
            return Outer(depth);
        }

        u32 Nesting::SharedDepth(const Nesting& other) const
        {
            const u32 limit = min(Depth, other.Depth);
            u32 depth = 0;
            while (depth < limit && IsList(depth) == other.IsList(depth)) ++depth;
            return depth;
        }

        void Nesting::InsertQuote(u32 level)
        {
            ListBits = (u8)(Outer(level).ListBits | (ListBits >> level) << (level + 1));
            ++Depth;
        }

        void Nesting::RemoveQuote(u32 level)
        {
            ListBits = (u8)(Outer(level).ListBits | (ListBits >> (level + 1)) << level);
            --Depth;
        }

        namespace
        {
            struct PosRange
            {
                Pos Low = {};
                Pos High = {};

                bool IsEmpty() const { return Low == High; }
            };

            bool SameCell(Pos a, Pos b)
            {
                a.Offset = b.Offset;
                return a == b;
            }

            PosRange SelectionBounds(const Doc& doc)
            {
                const Pos anchor = ClampPos(doc, doc.Sel.Anchor);
                const Pos focus = ClampPos(doc, doc.Sel.Focus);
                return anchor < focus ? PosRange{ anchor, focus } : PosRange{ focus, anchor };
            }

            namespace DocOps
            {
                constexpr size_t c_dataSlack = 512u * 1024u;
                constexpr size_t c_layoutSlack = 64u * 1024u;

                bool IsListKind(NodeKind kind) { return kind == NodeKind::BulletItem || kind == NodeKind::OrderedItem || kind == NodeKind::TaskItem; }
                bool IsAtomicKind(NodeKind kind) { return kind == NodeKind::Rule || kind == NodeKind::Image; }
                bool HasRichContent(NodeKind kind) { return !IsAtomicKind(kind) && kind != NodeKind::Table; }
                bool IsVerbatim(NodeKind kind) { return kind == NodeKind::CodeBlock || kind == NodeKind::Html; }
                bool HoldsMarks(NodeKind kind) { return !IsAtomicKind(kind) && !IsVerbatim(kind); }
                bool IsEmptyParagraph(const Block& b) { return b.Kind == NodeKind::Paragraph && !b.Content.Length; }
                bool IsTightList(const Block& prev, const Block& cur)
                {
                    return IsListKind(prev.Kind) && IsListKind(cur.Kind) && prev.Path.OuterQuotes() == cur.Path.OuterQuotes();
                }

                void EnsureArenas(Doc* doc)
                {
                    if (!doc->DataArena) doc->DataArena = SArena_Create({ .Name = "wysiwyg data", .Trim = SArenaTrim::Decommit });
                    if (!doc->LayoutArena) doc->LayoutArena = SArena_Create({ .Name = "wysiwyg layout", .Trim = SArenaTrim::Decommit });
                    if (!doc->Blocks.OwnedArena) doc->Blocks = SArray_MakeOwned<Block>(16, "wysiwyg blocks");
                    if (!doc->Resources.OwnedArena) doc->Resources = SArray_MakeOwned<Resource>(16, "wysiwyg resources");
                    if (!doc->UndoStack.OwnedArena) doc->UndoStack = SArray_MakeOwned<HistoryEntry>(16, "wysiwyg history");
                    if (!doc->Layouts.OwnedArena) doc->Layouts = SArray_MakeOwned<BlockLayout>(16, "wysiwyg layouts");
                    if (!doc->Source.OwnedArena) doc->Source = SArray_MakeOwned<SChar>(256, "wysiwyg source");
                    if (!doc->Origins.OwnedArena) doc->Origins = SArray_MakeOwned<BlockOrigin>(16, "wysiwyg origins");
                    if (!doc->Inlines.OwnedArena) doc->Inlines = SArray_MakeOwned<InlineOrigin>(16, "wysiwyg inlines");
                    if (!doc->Definitions.OwnedArena) doc->Definitions = SArray_MakeOwned<DefinitionOrigin>(16, "wysiwyg definitions");
                }

                TextView CopyView(SArena* arena, const SChar* chars, u32 length)
                {
                    if (!chars || !length) return {};
                    SChar* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
                    SStr_CopyRaw(copy, chars, length);
                    copy[length] = u'\0';
                    return { copy, length };
                }
                Resource CopyResource(SArena* arena, const Resource& r)
                {
                    const auto view = [arena](const TextView& v) { return CopyView(arena, v.Data, v.Length); };
                    return { view(r.Url), view(r.Title), view(r.Label) };
                }
                RichText CopyRich(SArena* arena, const SChar* text, u32 length, const Span* spans = nullptr, u32 spanCount = 0, const u32* origins = nullptr)
                {
                    const TextView copy = CopyView(arena, text, length);
                    return {
                        copy.Data,
                        copy.Length,
                        spanCount ? SArena_PushCopy(arena, spans, spanCount) : nullptr,
                        spanCount,
                        origins && length ? SArena_PushCopy(arena, origins, length) : nullptr,
                    };
                }

                u32 CellCountOf(const Block& b)
                {
                    if (b.Kind == NodeKind::Table) return b.Table.RowCount * b.Table.ColumnCount;
                    return IsAtomicKind(b.Kind) ? 0 : 1;
                }
                const RichText* CellsOf(const Block& b) { return b.Kind == NodeKind::Table ? b.Table.Cells : &b.Content; }
                u32 CellIndex(const Block& b, Pos pos) { return b.Kind == NodeKind::Table ? pos.Row * b.Table.ColumnCount + pos.Col : 0; }
                const RichText& CellAt(const Block& b, Pos pos) { return CellsOf(b)[CellIndex(b, pos)]; }

                Pos CellEdge(const Block& b, u32 blockIndex, u32 cell, bool atEnd)
                {
                    Pos pos = { .Block = blockIndex };
                    if (b.Kind == NodeKind::Table)
                    {
                        pos.Row = cell / b.Table.ColumnCount;
                        pos.Col = cell % b.Table.ColumnCount;
                    }
                    if (atEnd) pos.Offset = CellsOf(b)[cell].Length;
                    return pos;
                }
                Pos BlockEnd(const Block& b, u32 blockIndex)
                {
                    if (IsAtomicKind(b.Kind)) return { .Block = blockIndex, .Offset = 1 };
                    return CellEdge(b, blockIndex, CellCountOf(b) - 1, true);
                }
                Pos BlockEndPos(const Doc& doc, u32 blockIndex) { return BlockEnd(doc.Blocks.Data[blockIndex], blockIndex); }
                Pos DocumentEdge(const Doc& doc, bool atEnd) { return atEnd && doc.Blocks.Count ? BlockEndPos(doc, doc.Blocks.Count - 1) : Pos{}; }

                Block Edited(const Block& b)
                {
                    Block out = b;
                    ++out.ContentRevision;
                    return out;
                }
                void TakeOrigin(Block* b, const Block& from)
                {
                    b->Origin = from.Origin;
                    b->ContentRevision = from.ContentRevision + 1;
                }
                Block WithCells(const Block& b, const RichText* cells)
                {
                    Block out = Edited(b);
                    if (b.Kind == NodeKind::Table) out.Table.Cells = cells;
                    else out.Content = *cells;
                    return out;
                }
                RichText* CopyCells(SArena* arena, const Block& b) { return SArena_PushCopy(arena, CellsOf(b), CellCountOf(b)); }
                Block WithCell(SArena* arena, const Block& b, Pos at, const RichText& cell)
                {
                    RichText* cells = CopyCells(arena, b);
                    cells[CellIndex(b, at)] = cell;
                    return WithCells(b, cells);
                }

                Block CloneBlock(SArena* arena, const Block& src)
                {
                    const auto view = [arena](const TextView& v) { return CopyView(arena, v.Data, v.Length); };
                    const auto rich = [arena](const RichText& r) { return CopyRich(arena, r.Text, r.Length, r.Spans, r.SpanCount, r.Origins); };
                    Block out = src;
                    out.Content = rich(src.Content);
                    out.Info = view(src.Info);
                    out.Image = CopyResource(arena, src.Image);
                    out.ImageAlt = view(src.ImageAlt);
                    if (src.Kind == NodeKind::Table)
                    {
                        RichText* cells = CopyCells(arena, src);
                        for (u32 i = 0; i < CellCountOf(src); ++i) cells[i] = rich(cells[i]);
                        out.Table.Cells = cells;
                        if (src.Table.Origins) out.Table.Origins = SArena_PushCopy(arena, src.Table.Origins, CellCountOf(src));
                    }
                    return out;
                }
                const Block* CloneBlocks(SArena* arena, const Block* blocks, u32 count)
                {
                    Block* out = SArena_PushArrayRaw<Block>(arena, count);
                    for (u32 i = 0; i < count; ++i) out[i] = CloneBlock(arena, blocks[i]);
                    return out;
                }
                void CompactData(Doc* doc)
                {
                    if (doc->DataArena->Used <= doc->LiveDataBytes * 2 + c_dataSlack) return;
                    SArena* next = SArena_Create({ .Name = "wysiwyg data", .Trim = SArenaTrim::Decommit });
                    for (u32 i = 0; i < doc->Resources.Count; ++i) doc->Resources.Data[i] = CopyResource(next, doc->Resources.Data[i]);
                    for (u32 i = 0; i < doc->Blocks.Count; ++i) doc->Blocks.Data[i] = CloneBlock(next, doc->Blocks.Data[i]);
                    for (u32 i = 0; i < doc->UndoStack.Count; ++i)
                    {
                        HistoryEntry& entry = doc->UndoStack.Data[i];
                        entry.Before = CloneBlocks(next, entry.Before, entry.BeforeCount);
                        entry.After = CloneBlocks(next, entry.After, entry.AfterCount);
                    }
                    doc->LiveDataBytes = next->Used;
                    SArena_Release(doc->DataArena);
                    doc->DataArena = next;
                }
                void CompactLayouts(Doc* doc)
                {
                    if (doc->LayoutArena->Used <= doc->LiveLayoutBytes * 2 + c_layoutSlack) return;
                    SArena* next = SArena_Create({ .Name = "wysiwyg layout", .Trim = SArenaTrim::Decommit });
                    for (u32 i = 0; i < doc->Layouts.Count; ++i)
                    {
                        BlockLayout& bl = doc->Layouts.Data[i];
                        if (!bl.Cells) continue;
                        bl.RowTops = SArena_PushCopy(next, bl.RowTops, bl.RowCount + 1);
                        bl.ColLefts = SArena_PushCopy(next, bl.ColLefts, bl.ColCount + 1);
                        bl.Cells = SArena_PushCopy(next, bl.Cells, (size_t)bl.RowCount * bl.ColCount);
                    }
                    doc->LiveLayoutBytes = next->Used;
                    SArena_Release(doc->LayoutArena);
                    doc->LayoutArena = next;
                }

                Block MakeEmptyBlock(Doc* doc, NodeKind kind = NodeKind::Paragraph) { return { .Id = doc->NextBlockId++, .Kind = kind }; }
                Block Beside(const Block& neighbour, Block b)
                {
                    b.Path = IsListKind(neighbour.Kind) ? neighbour.Path.OuterQuotes() : neighbour.Path;
                    return b;
                }
                RichText* EmptyCells(SArena* arena, u32 count)
                {
                    RichText* cells = SArena_PushArrayRaw<RichText>(arena, count);
                    for (u32 i = 0; i < count; ++i) cells[i] = {};
                    return cells;
                }
                Block MakeTableBlock(Doc* doc, u32 cols, u32 rows)
                {
                    Block b = MakeEmptyBlock(doc, NodeKind::Table);
                    b.Table.ColumnCount = max(1u, min(cols, MaxColumns));
                    b.Table.RowCount = max(2u, rows);
                    b.Table.Cells = EmptyCells(doc->DataArena, CellCountOf(b));
                    return b;
                }

                TextStyle NormalizeStyle(TextStyle style)
                {
                    if (!(style.Marks & Mark::Link)) style.LinkId = UINT32_MAX;
                    if (style.Marks & Mark::Image) style.Marks &= ~(Mark::Code | Mark::Html);
                    else style.ImageId = UINT32_MAX;
                    if (style.Marks & Mark::Code) style.Marks &= ~Mark::Html;
                    return style;
                }
                RichText NormalizeSpans(SArena* arena, const SChar* text, u32 length, const SArray<Span>& raw, const u32* origins = nullptr)
                {
                    const SArenaTemp scratch = SArena_BeginScratch(arena);
                    SArray<Span> out = SArray_Make<Span>(scratch.Arena, raw.Count + 1);
                    for (u32 i = 0; i < raw.Count; ++i)
                    {
                        Span s = raw.Data[i];
                        s.End = min(s.End, length);
                        if (!s.Style.Marks || s.Start >= s.End) continue;
                        s.Style = NormalizeStyle(s.Style);
                        Span* last = SArray_Last(&out);
                        if (last && last->End == s.Start && last->Style == s.Style) last->End = s.End;
                        else SArray_Push(&out, s);
                    }
                    const RichText result = CopyRich(arena, text, length, out.Data, out.Count, origins);
                    SArena_EndScratch(scratch);
                    return result;
                }
                void AppendSpans(SArray<Span>* out, const RichText& src, u32 start, u32 end, u32 at)
                {
                    for (u32 i = 0; i < src.SpanCount; ++i)
                    {
                        const Span& s = src.Spans[i];
                        const u32 from = max(s.Start, start);
                        const u32 to = min(s.End, end);
                        if (from < to) SArray_Push(out, { from - start + at, to - start + at, s.Style });
                    }
                }
                RichText SpliceRich(SArena* arena, const RichText& src, u32 start, u32 end, const RichText& insert = {})
                {
                    start = min(start, src.Length);
                    end = min(max(start, end), src.Length);
                    const u32 tail = start + insert.Length;
                    const u32 length = tail + src.Length - end;
                    const SArenaTemp scratch = SArena_BeginScratch(arena);
                    SChar* chars = SArena_PushArrayRaw<SChar>(scratch.Arena, (size_t)length + 1);
                    SStr_CopyRaw(chars, src.Text, start);
                    SStr_CopyRaw(chars + start, insert.Text, insert.Length);
                    SStr_CopyRaw(chars + tail, src.Text + end, src.Length - end);
                    SArray<Span> spans = SArray_Make<Span>(scratch.Arena, src.SpanCount + insert.SpanCount + 2);
                    AppendSpans(&spans, src, 0, start, 0);
                    AppendSpans(&spans, insert, 0, insert.Length, start);
                    AppendSpans(&spans, src, end, src.Length, tail);
                    u32* origins = src.Origins || insert.Origins ? SArena_PushArrayRaw<u32>(scratch.Arena, (size_t)length + 1) : nullptr;
                    for (u32 i = 0; origins && i < length; ++i)
                    {
                        const bool inserted = i >= start && i < tail;
                        const u32* from = inserted ? insert.Origins : src.Origins;
                        origins[i] = from ? from[inserted ? i - start : i < start ? i : i - tail + end] : CharOrigin::None;
                    }
                    const RichText out = NormalizeSpans(arena, chars, length, spans, origins);
                    SArena_EndScratch(scratch);
                    return out;
                }
                RichText SliceRich(SArena* arena, const RichText& src, u32 start, u32 end)
                {
                    start = min(start, src.Length);
                    end = min(max(start, end), src.Length);
                    const SArenaTemp scratch = SArena_BeginScratch(arena);
                    SArray<Span> spans = SArray_Make<Span>(scratch.Arena, src.SpanCount + 1);
                    AppendSpans(&spans, src, start, end, 0);
                    const RichText out = NormalizeSpans(arena, src.Text + start, end - start, spans, src.Origins ? src.Origins + start : nullptr);
                    SArena_EndScratch(scratch);
                    return out;
                }
                RichText WithoutMarks(RichText rich)
                {
                    rich.SpanCount = 0;
                    rich.Origins = nullptr;
                    return rich;
                }
                RichText JoinContent(SArena* arena, NodeKind kind, const RichText& a, const RichText& b)
                {
                    RichText joined = SpliceRich(arena, a, a.Length, a.Length, b);
                    return HoldsMarks(kind) ? joined : WithoutMarks(joined);
                }
                RichText ApplyMarkRange(SArena* arena, const RichText& src, u32 start, u32 end, u8 mark, bool add, u32 linkId = UINT32_MAX)
                {
                    end = min(end, src.Length);
                    if (start >= end) return src;
                    for (u32 i = 0; i < src.SpanCount; ++i)
                    {
                        const Span& s = src.Spans[i];
                        if (!(s.Style.Marks & Mark::Image) || s.End <= start || s.Start >= end) continue;
                        start = min(start, s.Start);
                        end = max(end, s.End);
                    }
                    const SArenaTemp scratch = SArena_BeginScratch(arena);
                    SArray<Span> spans = SArray_Make<Span>(scratch.Arena, src.SpanCount * 2 + 4);
                    AppendSpans(&spans, src, 0, start, 0);
                    u32* origins = src.Origins ? SArena_PushCopy(scratch.Arena, src.Origins, src.Length) : nullptr;
                    u32 at = start;
                    const auto markUpTo = [&](u32 to, TextStyle style)
                    {
                        if (at >= to) return;
                        const TextStyle before = style;
                        style.Marks = add ? (u8)(style.Marks | mark) : (u8)(style.Marks & ~mark);
                        if (add && mark == Mark::Link) style.LinkId = linkId;
                        style = NormalizeStyle(style);
                        for (u32 i = at; origins && style != before && i < to; ++i) origins[i] |= CharOrigin::Restyled;
                        SArray_Push(&spans, { at, to, style });
                        at = to;
                    };
                    for (u32 i = 0; i < src.SpanCount; ++i)
                    {
                        const Span& s = src.Spans[i];
                        if (s.End <= start || s.Start >= end) continue;
                        markUpTo(s.Start, {});
                        markUpTo(min(s.End, end), s.Style);
                    }
                    markUpTo(end, {});
                    AppendSpans(&spans, src, end, src.Length, end);
                    const RichText out = NormalizeSpans(arena, src.Text, src.Length, spans, origins);
                    SArena_EndScratch(scratch);
                    return out;
                }
                bool HasMarkEverywhere(const RichText& src, u32 start, u32 end, u8 mark)
                {
                    end = min(end, src.Length);
                    if (start >= end) return false;
                    for (u32 i = 0; i < src.SpanCount && start < end; ++i)
                    {
                        const Span& s = src.Spans[i];
                        if (s.End <= start) continue;
                        if (s.Start > start || !(s.Style.Marks & mark)) return false;
                        start = s.End;
                    }
                    return start >= end;
                }
                TextStyle MarksAt(const RichText& rich, u32 offset, bool preferLeft)
                {
                    if (preferLeft && offset) --offset;
                    for (u32 i = 0; i < rich.SpanCount; ++i)
                        if (rich.Spans[i].Start <= offset && offset < rich.Spans[i].End) return rich.Spans[i].Style;
                    return {};
                }
                TextRange WordAt(const RichText& rich, u32 offset)
                {
                    const bool afterWord = offset && !TextCore::IsWordAt(rich.Text, rich.Length, offset) && TextCore::IsWordAt(rich.Text, rich.Length, offset - 1);
                    TextCore::Selection word = {};
                    TextCore::SelectWordAt(&word, { .Text = rich.Text, .Length = rich.Length, .Multiline = true }, offset - afterWord);
                    return { word.Low(), word.High() };
                }

                u32 TextLengthOf(const Block& b)
                {
                    if (b.Kind == NodeKind::Image) return b.ImageAlt.Length;
                    const u32 cells = CellCountOf(b);
                    u32 length = cells ? cells - 1 : 0;
                    for (u32 i = 0; i < cells; ++i) length += CellsOf(b)[i].Length;
                    return length;
                }

                template <typename Visit> void VisitCells(const Block& b, u32 blockIndex, const PosRange& range, Visit&& visit)
                {
                    const u32 count = CellCountOf(b);
                    const bool starts = range.Low.Block == blockIndex;
                    const bool ends = range.High.Block == blockIndex;
                    const u32 last = ends ? CellIndex(b, range.High) : count;
                    for (u32 first = starts ? CellIndex(b, range.Low) : 0, cell = first; cell < count && cell <= last; ++cell)
                    {
                        const u32 start = starts && cell == first ? range.Low.Offset : 0;
                        visit(cell, TextRange{ start, ends && cell == last ? range.High.Offset : CellsOf(b)[cell].Length });
                    }
                }

                bool ContinuesNumbering(const Block* previous, const Block& b)
                {
                    return previous && previous->Kind == NodeKind::OrderedItem && b.Kind == NodeKind::OrderedItem && previous->Parenthesis == b.Parenthesis;
                }

                Nesting PathWithin(const Block& b, const Nesting& open)
                {
                    const u32 limit = MaxDepth - IsListKind(b.Kind);
                    Nesting path = {};
                    bool shared = true;
                    for (u32 level = 0; level < b.Path.Depth && path.Depth < limit; ++level)
                    {
                        const bool list = b.Path.IsList(level);
                        const bool continues = shared && path.Depth < open.Depth && open.IsList(path.Depth) == list;
                        if (list && !continues) continue;
                        shared = continues;
                        path.Push(list);
                    }
                    return path;
                }

                struct ListWalk
                {
                    Nesting Open = {};
                    const Block* Items[MaxDepth + 1] = {};

                    Nesting Enter(const Block& b)
                    {
                        const Nesting path = PathWithin(b, Open);
                        const u32 shared = path.SharedDepth(Open);
                        const bool opensQuote = path.Depth > shared;
                        for (u32 level = shared + !opensQuote; level <= MaxDepth; ++level) Items[level] = nullptr;
                        return path;
                    }
                    void Leave(const Block& b, const Nesting& path, bool blank = false)
                    {
                        const bool item = IsListKind(b.Kind);
                        if (item || !blank) Items[path.Depth] = item ? &b : nullptr;
                        Open = path;
                        if (!item) return;
                        Open.Push(true);
                        Items[Open.Depth] = nullptr;
                    }
                    bool Continues(const Block& b) const
                    {
                        ListWalk walk = *this;
                        const Nesting path = walk.Enter(b);
                        return ContinuesNumbering(walk.Items[path.Depth], b);
                    }
                };

                void RenumberLists(Doc* doc, u32 firstBlock, u32 editedCount)
                {
                    const auto inList = [&](u32 i) { return IsListKind(doc->Blocks.Data[i].Kind) || doc->Blocks.Data[i].Path.ListBits; };
                    u32 start = min(firstBlock, doc->Blocks.Count - 1);
                    while (start && inList(start - 1)) --start;
                    u32 end = min(doc->Blocks.Count, firstBlock + max(1u, editedCount));
                    while (end < doc->Blocks.Count && inList(end)) ++end;

                    ListWalk walk = {};
                    for (u32 i = start; i < end; ++i)
                    {
                        Block& b = doc->Blocks.Data[i];
                        const Nesting path = walk.Enter(b);
                        const Block* previous = walk.Items[path.Depth];
                        if (b.Kind == NodeKind::OrderedItem)
                            b.Number = ContinuesNumbering(previous, b) ? previous->Number + 1 : max(1u, b.StartNumber);
                        walk.Leave(b, path);
                    }
                }
            }

            namespace History
            {
                constexpr u32 c_maxEntries = 128;
                constexpr u64 c_coalesceWindowUs = 2000000;

                Selection Caret(Pos pos) { return { pos, pos }; }

                template <typename T> void ReplaceRange(SArray<T>* items, u32 first, u32 oldCount, u32 newCount)
                {
                    const u32 tail = items->Count - first - oldCount;
                    SArray_Reserve(items, items->Count - oldCount + newCount);
                    memmove(items->Data + first + newCount, items->Data + first + oldCount, sizeof(T) * tail);
                    items->Count = first + newCount + tail;
                }

                void ApplyBlocks(Doc* doc, u32 first, u32 oldCount, const Block* blocks, u32 newCount)
                {
                    bool renumber = oldCount != newCount;
                    for (u32 i = 0; i < newCount && !renumber; ++i)
                    {
                        const Block& prev = doc->Blocks.Data[first + i];
                        renumber = prev.Kind != blocks[i].Kind || prev.Path != blocks[i].Path || prev.StartNumber != blocks[i].StartNumber;
                    }
                    if (oldCount != newCount && doc->Layouts.Count == doc->Blocks.Count)
                    {
                        ReplaceRange(&doc->Layouts, first, oldCount, newCount);
                        for (u32 i = 0; i < newCount; ++i) doc->Layouts.Data[first + i] = {};
                    }
                    ReplaceRange(&doc->Blocks, first, oldCount, newCount);
                    if (newCount) memcpy(doc->Blocks.Data + first, blocks, sizeof(Block) * newCount);
                    if (renumber) DocOps::RenumberLists(doc, first, newCount);

                    ++doc->Revision;
                    doc->HasTypingMarks = false;
                    const u32 last = doc->Blocks.Count - 1;
                    doc->LayoutDirtyFrom = min(doc->LayoutDirtyFrom, first);
                    doc->LayoutDirtyTo = max(doc->LayoutDirtyTo, newCount == oldCount ? min(last, first + newCount - 1) : last);
                }

                bool Commit(Doc* doc, u32 first, u32 oldCount, const Block* blocks, u32 newCount, Selection after, bool coalescable = false)
                {
                    const u64 now = UI::GetFrameTimeUs();
                    HistoryEntry* entry = doc->UndoPos ? &doc->UndoStack.Data[doc->UndoPos - 1] : nullptr;
                    const bool extends = coalescable && entry && entry->Coalescable && doc->UndoPos == doc->UndoStack.Count
                        && entry->FirstBlock == first && now - entry->TimeUs <= c_coalesceWindowUs;
                    if (!extends)
                    {
                        doc->UndoStack.Count = doc->UndoPos;
                        if (doc->UndoStack.Count == c_maxEntries) SArray_RemoveAt(&doc->UndoStack, 0);
                        entry = SArray_Push(&doc->UndoStack, {
                            .FirstBlock = first,
                            .Before = SArena_PushCopy(doc->DataArena, doc->Blocks.Data + first, oldCount),
                            .BeforeCount = oldCount,
                            .BeforeSel = doc->Sel,
                            .Coalescable = coalescable,
                        });
                        doc->UndoPos = doc->UndoStack.Count;
                    }
                    entry->After = SArena_PushCopy(doc->DataArena, blocks, newCount);
                    entry->AfterCount = newCount;
                    entry->AfterSel = after;
                    entry->TimeUs = now;
                    ApplyBlocks(doc, first, oldCount, entry->After, newCount);
                    doc->Sel = after;
                    DocOps::CompactData(doc);
                    return true;
                }
            }

            namespace Codec
            {
                constexpr SChar c_unnamedImage = 0xFFFC;
                constexpr const SChar* c_escaped = S("\\*_~`[]<>&");

                void Write(SArray<SChar>* out, const SChar* chars, u32 count)
                {
                    if (!count) return;
                    SArray_Reserve(out, out->Count + count);
                    memcpy(out->Data + out->Count, chars, (size_t)count * sizeof(SChar));
                    out->Count += count;
                }
                void Write(SArray<SChar>* out, const SChar* literal) { Write(out, literal, SStr_Length(literal)); }
                void Write(SArray<SChar>* out, TextView view) { Write(out, view.Data, view.Length); }
                void Repeat(SArray<SChar>* out, SChar c, u32 count)
                {
                    while (count--) SArray_Push(out, c);
                }
                u32 LongestRun(const SChar* text, u32 length, SChar c)
                {
                    u32 longest = 0;
                    u32 run = 0;
                    for (u32 i = 0; i < length; ++i)
                    {
                        run = text[i] == c ? run + 1 : 0;
                        longest = max(longest, run);
                    }
                    return longest;
                }

                bool IsReference(const Inline& item)
                {
                    const bool link = item.Kind == InlineKind::Link || item.Kind == InlineKind::Image;
                    return link && (item.UrlStart < item.Start || item.UrlStart >= item.End);
                }
                bool IsFootnote(const SChar* source, const Inline& item) { return item.Kind == InlineKind::Link && IsReference(item) && source[item.TextStart] == u'^'; }
                TextView LabelOf(const SChar* source, const Inline& item)
                {
                    const bool full = item.TextEnd + 3 < item.End;
                    const u32 start = full ? item.TextEnd + 2 : item.TextStart;
                    const u32 end = full ? item.End - 1 : item.TextEnd;
                    return { source + start, end - start };
                }

                TextStyle StyleOf(Doc* doc, const SChar* source, const Inline& item, TextStyle style, SArena* scratch)
                {
                    if (style.Marks & Mark::Image) return style;
                    const auto resource = [&]() -> Resource
                    {
                        const SChar* url = MarkdownCore::UrlOf(source, item, scratch);
                        const SChar* title = MarkdownCore::TitleOf(source, item, scratch);
                        return { { url, SStr_Length(url) }, { title, SStr_Length(title) }, IsReference(item) ? LabelOf(source, item) : TextView{} };
                    };
                    switch (item.Kind)
                    {
                    case InlineKind::Strong: style.Marks |= Mark::Bold; break;
                    case InlineKind::Emphasis: style.Marks |= Mark::Italic; break;
                    case InlineKind::Strike: style.Marks |= Mark::Strike; break;
                    case InlineKind::Code: style.Marks |= Mark::Code; break;
                    case InlineKind::Html: style.Marks |= Mark::Html; break;
                    case InlineKind::Link:
                        style.Marks |= Mark::Link;
                        style.LinkId = InternLink(doc, resource());
                        break;
                    case InlineKind::Image:
                        style.Marks |= Mark::Image;
                        style.ImageId = AddResource(doc, resource());
                        break;
                    default: break;
                    }
                    return style;
                }

                RichText ParseInlines(Doc* doc, Document* parsed, const SChar* source, u32 lineIndex, TextRange range)
                {
                    struct Open
                    {
                        u32 TextEnd = 0;
                        u32 End = 0;
                        TextStyle Style = {};
                        u32 Item = UINT32_MAX;
                        bool Opaque = false;
                    };
                    const SArenaTemp scratch = SArena_BeginScratch(doc->DataArena);
                    const bool tracked = doc->Source.Count;
                    const u32 firstItem = doc->Inlines.Count;
                    SArray<SChar> chars = SArray_Make<SChar>(scratch.Arena, range.End - range.Start + 1);
                    u32* origins = tracked ? SArena_PushArrayRaw<u32>(scratch.Arena, (size_t)(range.End - range.Start) + 1) : nullptr;
                    SArray<Span> spans = SArray_Make<Span>(scratch.Arena, 16);
                    SArray<Open> stack = SArray_Make<Open>(scratch.Arena, 8);
                    const InlineBlock& inlines = InlinesOf(parsed, source, lineIndex);
                    const Line* line = parsed->Lines.Data + lineIndex;
                    const bool cell = IsTable(*line);
                    u32 next = 0;

                    const auto style = [&]() { return stack.Count ? SArray_Last(&stack)->Style : TextStyle{}; };
                    const auto emit = [&](SChar c, u32 from, u32 coded = 0)
                    {
                        if (tracked)
                        {
                            const u32 origin = from + doc->FrontMatterEnd;
                            const bool opaque = c == c_unnamedImage || (stack.Count && SArray_Last(&stack)->Opaque);
                            origins[chars.Count] = origin | coded | (opaque ? CharOrigin::Opaque : 0);
                            for (u32 i = 0; i < stack.Count; ++i)
                            {
                                if (stack.Data[i].Item == UINT32_MAX) continue;
                                InlineOrigin& item = doc->Inlines.Data[stack.Data[i].Item];
                                if (!item.Count++) item.First = origin;
                            }
                        }
                        const TextStyle s = style();
                        Span* last = SArray_Last(&spans);
                        if (last && last->End == chars.Count && last->Style == s) ++last->End;
                        else if (s.Marks) SArray_Push(&spans, { chars.Count, chars.Count + 1, s });
                        SArray_Push(&chars, c);
                    };

                    for (u32 at = range.Start; at < range.End;)
                    {
                        while (stack.Count && SArray_Last(&stack)->End <= at) SArray_Pop(&stack);
                        if (stack.Count && SArray_Last(&stack)->TextEnd <= at)
                        {
                            at = SArray_Last(&stack)->End;
                            continue;
                        }
                        if (at >= line->Start + line->TextEnd && line->End() < range.End)
                        {
                            const u32 lineEnd = line->Start + line->TextEnd;
                            const bool backslash = line->HardBreak && line->TextEnd == line->Length;
                            if (at <= line->End()) emit(line->HardBreak ? u'\n' : u' ', lineEnd - backslash, CharOrigin::Coded);
                            ++line;
                            at = max(at, line->Start + line->TextStart);
                            const u32 index = (u32)(line - parsed->Lines.Data);
                            if (index == inlines.Lines.End)
                            {
                                InlinesOf(parsed, source, index);
                                SArray_Clear(&stack);
                                next = 0;
                            }
                            continue;
                        }
                        if (next < inlines.Count && inlines.Items[next].Start <= at)
                        {
                            const Inline& item = inlines.Items[next++];
                            if (item.Start < range.Start || item.End > range.End || item.End <= at) continue;
                            if (!doc->Fragment && IsFootnote(source, item)) continue;
                            if (item.Kind == InlineKind::Entity)
                            {
                                SChar units[2];
                                const u32 count = SChar_EncodeUtf16(item.CodePoint, units);
                                for (u32 i = 0; i < count; ++i) emit(units[i], item.Start, CharOrigin::Coded);
                                at = item.End;
                            }
                            else if (item.Kind == InlineKind::Escape)
                            {
                                for (u32 i = item.TextStart; i < item.TextEnd; ++i) emit(source[i], item.Start, CharOrigin::Coded);
                                at = item.End;
                            }
                            else
                            {
                                const TextStyle outer = style();
                                const bool insideImage = outer.Marks & Mark::Image;
                                const bool link = item.Kind == InlineKind::Link;
                                const bool opaque = insideImage || item.Kind == InlineKind::Code || item.Kind == InlineKind::Html
                                    || item.Kind == InlineKind::Image || (link && source[item.Start] != u'[');
                                Open open = { item.TextEnd, item.End, StyleOf(doc, source, item, outer, scratch.Arena), UINT32_MAX, opaque };
                                if (tracked && !insideImage)
                                {
                                    open.Item = doc->Inlines.Count;
                                    SArray_Push(&doc->Inlines, {
                                        .Start = item.Start + doc->FrontMatterEnd,
                                        .End = item.End + doc->FrontMatterEnd,
                                        .Outer = outer,
                                        .Kind = item.Kind,
                                        .Reference = IsReference(item),
                                        .Bare = link && source[item.Start] != u'[' && source[item.Start] != u'<',
                                    });
                                }
                                SArray_Push(&stack, open);
                                at = max(at, item.TextStart);
                                if (item.Kind != InlineKind::Image) continue;
                                while (at < item.TextEnd && IsSpace(source[at])) ++at;
                                if (at == item.TextEnd) emit(c_unnamedImage, item.Start);
                            }
                            continue;
                        }
                        const bool pipe = cell && source[at] == u'\\' && at + 1 < range.End && source[at + 1] == u'|';
                        emit(source[at + pipe], at, pipe ? CharOrigin::Coded : 0);
                        at += 1 + pipe;
                    }
                    u32 kept = firstItem;
                    for (u32 i = firstItem; i < doc->Inlines.Count; ++i)
                        if (doc->Inlines.Data[i].Count) doc->Inlines.Data[kept++] = doc->Inlines.Data[i];
                    doc->Inlines.Count = kept;
                    const RichText out = DocOps::NormalizeSpans(doc->DataArena, chars.Data, chars.Count, spans, origins);
                    SArena_EndScratch(scratch);
                    return out;
                }

                Align ParseAlign(const SChar* text, TextRange cell)
                {
                    if (cell.Start >= cell.End) return Align::None;
                    const bool left = text[cell.Start] == u':';
                    const bool right = text[cell.End - 1] == u':';
                    return left && right ? Align::Center : right ? Align::Right : left ? Align::Left : Align::None;
                }
                bool IsList(const Line& line, u32 depth) { return line.Containers[depth].Kind != ContainerKind::Quote; }
                void Nest(Block* b, const Line& line, u32 depth)
                {
                    for (u32 i = 0; i < depth; ++i) b->Path.Push(IsList(line, i));
                }
                Block MakeListItem(Doc* doc, const Line& line, u32 depth)
                {
                    const Container& item = line.Containers[depth];
                    Block b = DocOps::MakeEmptyBlock(doc, item.Kind == ContainerKind::Ordered ? NodeKind::OrderedItem : NodeKind::BulletItem);
                    b.StartNumber = item.Number;
                    b.Parenthesis = item.Parenthesis;
                    Nest(&b, line, depth);
                    return b;
                }

                RichText ReadVerbatim(Doc* doc, const Document& parsed, const SChar* source, u32* at)
                {
                    const Line* lines = parsed.Lines.Data;
                    const SArenaTemp scratch = SArena_BeginScratch(doc->DataArena);
                    SArray<SChar> text = SArray_Make<SChar>(scratch.Arena, 128);
                    const BlockKind kind = lines[*at].Kind;
                    for (const u32 first = *at; *at < parsed.Lines.Count && lines[*at].Kind == kind && (*at == first || lines[*at].Continues); ++*at)
                    {
                        const Line& line = lines[*at];
                        if (*at > first) SArray_Push(&text, u'\n');
                        Write(&text, source + line.Start + line.TextStart, line.TextEnd - line.TextStart);
                    }
                    const RichText out = DocOps::CopyRich(doc->DataArena, text.Data, text.Count);
                    SArena_EndScratch(scratch);
                    return out;
                }

                u32 ParseCodeBlock(Doc* doc, const Document& parsed, const SChar* source, u32 at)
                {
                    const Line* lines = parsed.Lines.Data;
                    const u32 count = parsed.Lines.Count;
                    Block b = DocOps::MakeEmptyBlock(doc, NodeKind::CodeBlock);
                    Nest(&b, lines[at], lines[at].Depth);
                    if (lines[at].Kind == BlockKind::FenceOpen)
                    {
                        const SChar* info = source + lines[at].Start + lines[at].TextStart;
                        b.Info = DocOps::CopyView(doc->DataArena, info, lines[at].TextEnd - lines[at].TextStart);
                        ++at;
                    }
                    if (at < count && lines[at].Kind == BlockKind::Code) b.Content = ReadVerbatim(doc, parsed, source, &at);
                    if (at < count && lines[at].Kind == BlockKind::FenceClose) ++at;
                    SArray_Push(&doc->Blocks, b);
                    return at;
                }

                u32 ParseHtml(Doc* doc, const Document& parsed, const SChar* source, u32 at)
                {
                    const Line* lines = parsed.Lines.Data;
                    Block b = DocOps::MakeEmptyBlock(doc, NodeKind::Html);
                    Nest(&b, lines[at], lines[at].Depth);
                    b.Content = ReadVerbatim(doc, parsed, source, &at);
                    SArray_Push(&doc->Blocks, b);
                    return at;
                }

                u32 ParseTable(Doc* doc, Document* parsed, const SChar* source, u32 at)
                {
                    const Line* lines = parsed->Lines.Data;
                    TextRange cells[MaxColumns] = {};
                    const u32 cols = max(1u, SplitCells(source, lines[at], cells));
                    u32 end = at + 2;
                    while (end < parsed->Lines.Count && lines[end].Kind == BlockKind::TableRow) ++end;

                    Block b = DocOps::MakeTableBlock(doc, cols, end - at - 1);
                    Nest(&b, lines[at], lines[at].Depth);
                    const u32 aligned = SplitCells(source, lines[at + 1], cells);
                    for (u32 c = 0; c < min(cols, aligned); ++c) b.Table.Aligns[c] = ParseAlign(source, cells[c]);

                    RichText* rich = DocOps::EmptyCells(doc->DataArena, DocOps::CellCountOf(b));
                    CellOrigin* origins = doc->Source.Count ? SArena_PushArray<CellOrigin>(doc->DataArena, DocOps::CellCountOf(b)) : nullptr;
                    for (u32 line = at, row = 0; line < end; line += line == at ? 2 : 1, ++row)
                    {
                        const u32 filled = min(cols, SplitCells(source, lines[line], cells));
                        for (u32 c = 0; c < filled; ++c)
                        {
                            RichText& cell = rich[row * cols + c];
                            cell = ParseInlines(doc, parsed, source, line, cells[c]);
                            if (origins) origins[row * cols + c] = { { cells[c].Start + doc->FrontMatterEnd, cells[c].End + doc->FrontMatterEnd }, cell.Length };
                        }
                    }
                    b.Table.Cells = rich;
                    b.Table.Origins = origins;
                    SArray_Push(&doc->Blocks, b);
                    return end;
                }

                bool HoldsOnlyImage(const RichText& rich)
                {
                    return rich.SpanCount == 1 && rich.Spans->Style.Marks == Mark::Image && !rich.Spans->Start && rich.Spans->End == rich.Length;
                }

                u32 ParseText(Doc* doc, Document* parsed, const SChar* source, u32 at)
                {
                    const Line* lines = parsed->Lines.Data;
                    const Line& line = lines[at];
                    u32 end = at + 1;
                    while (end < parsed->Lines.Count && lines[end].Continues && lines[end].Kind == line.Kind) ++end;
                    const TextRange range = { line.Start + line.TextStart, lines[end - 1].Start + lines[end - 1].TextEnd };

                    const bool paragraph = line.Kind == BlockKind::Paragraph;
                    const bool opens = line.FirstOpened < line.Depth;
                    const bool startsItem = paragraph && opens && IsList(line, line.Depth - 1);
                    const bool fillsItem = paragraph && !opens && at && lines[at - 1].EmptyItem && lines[at - 1].Depth == line.Depth;
                    Block b = {};
                    if (startsItem) b = MakeListItem(doc, line, line.Depth - 1);
                    else if (fillsItem) b = SArray_Pop(&doc->Blocks);
                    else
                    {
                        b = DocOps::MakeEmptyBlock(doc, line.Kind == BlockKind::Heading ? NodeKind::Heading : NodeKind::Paragraph);
                        Nest(&b, line, line.Depth);
                    }
                    if (b.Kind == NodeKind::Heading) b.Level = max((u8)1, min(line.Level, (u8)6));
                    if (line.Task) b.Kind = NodeKind::TaskItem;
                    b.Checked = line.Checked;
                    b.Content = ParseInlines(doc, parsed, source, at, range);
                    if (b.Kind == NodeKind::Paragraph && HoldsOnlyImage(b.Content))
                    {
                        b.Kind = NodeKind::Image;
                        b.Image = ResourceOf(*doc, b.Content.Spans->Style.ImageId);
                        if (b.Content.Text[0] != c_unnamedImage) b.ImageAlt = { b.Content.Text, b.Content.Length };
                        b.Content = {};
                    }
                    SArray_Push(&doc->Blocks, b);
                    return end;
                }

                SChar BulletOf(const SChar* source, const Line& line, u32 depth)
                {
                    u32 skipped = line.Depth - depth;
                    for (u32 at = line.PrefixEnd; at-- > 0;)
                        if (!IsBlank(source[line.Start + at]) && !--skipped && Contains(S("-*+"), source[line.Start + at])) return source[line.Start + at];
                    return u'-';
                }
                void TrackBlocks(Doc* doc, const Document& parsed, const SChar* source, u32 firstBlock, LineRange range)
                {
                    const Line* lines = parsed.Lines.Data;
                    const Line& first = lines[range.First];
                    const Line& last = lines[range.End - 1];
                    const u32 base = doc->FrontMatterEnd;
                    const bool underlined = range.End < parsed.Lines.Count && lines[range.End].Kind == BlockKind::SetextUnderline;
                    const Line& bottom = lines[range.End - !underlined];
                    u32 end = bottom.End();
                    while (end > bottom.Start && source[end - 1] == u'\r') --end;

                    const bool fills = firstBlock == doc->Blocks.Count;
                    if (fills) --firstBlock;
                    for (u32 i = firstBlock; i < doc->Blocks.Count; ++i)
                    {
                        Block& b = doc->Blocks.Data[i];
                        const bool leads = i + 1 < doc->Blocks.Count;
                        BlockOrigin origin = {
                            .Start = base + first.Start,
                            .TextStart = base + first.Start + first.TextStart,
                            .TextEnd = base + last.Start + last.TextEnd,
                            .End = base + end,
                            .Length = b.Content.Length,
                            .Number = b.StartNumber,
                            .Path = b.Path,
                            .Kind = b.Kind,
                            .Level = b.Level,
                            .Checked = b.Checked,
                            .Parenthesis = b.Parenthesis,
                            .Setext = underlined,
                            .Leads = leads,
                            .Follows = i > firstBlock,
                        };
                        for (u32 depth = 0; depth < first.Depth; ++depth) origin.Indents[depth] = (u8)first.Containers[depth].Indent;
                        if (fills)
                        {
                            origin.Start = doc->Origins.Data[b.Origin].Start;
                            memcpy(origin.Indents, doc->Origins.Data[b.Origin].Indents, sizeof(origin.Indents));
                            origin.Follows = doc->Origins.Data[b.Origin].Follows;
                            doc->Origins.Data[b.Origin] = origin;
                            continue;
                        }
                        if (DocOps::IsListKind(b.Kind) && first.Containers[b.Path.Depth].Kind == ContainerKind::Bullet)
                            b.Bullet = BulletOf(source, first, b.Path.Depth);
                        if (!leads)
                        {
                            const bool text = first.Kind == BlockKind::Paragraph || first.Kind == BlockKind::Heading;
                            origin.Patchable = text && b.Content.Length;
                            if (first.Kind == BlockKind::FenceOpen)
                            {
                                origin.Fence = first.FenceChar;
                                origin.FenceLength = first.Level;
                                origin.Open = last.Kind != BlockKind::FenceClose;
                            }
                            if (first.Kind == BlockKind::Html) origin.Open = last.Level && last.Level != HtmlSyntax::c_element;
                        }
                        b.Origin = doc->Origins.Count;
                        SArray_Push(&doc->Origins, origin);
                    }
                }

                void ParseBlocks(Doc* doc, const SChar* source, u32 length)
                {
                    const bool tracked = doc->Source.Count;
                    Document parsed = {};
                    Update(&parsed, source, length, { 0, 0, length }, false);
                    for (u32 i = 0; i < parsed.Lines.Count;)
                    {
                        const Line& line = parsed.Lines.Data[i];
                        const u32 firstLine = i;
                        const u32 firstBlock = doc->Blocks.Count;
                        const u32 filled = line.Kind == BlockKind::Paragraph;
                        for (u32 depth = line.FirstOpened; depth + filled < line.Depth; ++depth)
                            if (IsList(line, depth)) SArray_Push(&doc->Blocks, MakeListItem(doc, line, depth));
                        switch (line.Kind)
                        {
                        case BlockKind::Rule:
                            Nest(SArray_Push(&doc->Blocks, DocOps::MakeEmptyBlock(doc, NodeKind::Rule)), line, line.Depth);
                            ++i;
                            break;
                        case BlockKind::FenceOpen:
                        case BlockKind::Code: i = ParseCodeBlock(doc, parsed, source, i); break;
                        case BlockKind::Html: i = ParseHtml(doc, parsed, source, i); break;
                        case BlockKind::TableHeader: i = ParseTable(doc, &parsed, source, i); break;
                        case BlockKind::Heading:
                        case BlockKind::Paragraph: i = ParseText(doc, &parsed, source, i); break;
                        default: ++i; break;
                        }
                        if (tracked && (doc->Blocks.Count > firstBlock || line.Kind == BlockKind::Paragraph))
                            TrackBlocks(doc, parsed, source, firstBlock, { firstLine, i });
                        if (tracked && line.Kind == BlockKind::Definition)
                        {
                            const u32 start = line.Start + line.TextStart;
                            const Opt<u64> label = LabelHash(source, start + 1, Definitions::LabelEnd(source, line));
                            SArray_Push(&doc->Definitions, { label.Or(0), { start + doc->FrontMatterEnd, line.Start + line.TextEnd + doc->FrontMatterEnd } });
                        }
                    }
                    MarkdownCore::Release(&parsed);
                    if (doc->Blocks.Count) DocOps::RenumberLists(doc, 0, doc->Blocks.Count);
                    doc->LiveDataBytes = doc->DataArena->Used;
                }

                bool StartsLine(const SChar* text, u32 at)
                {
                    while (at && text[at - 1] == u' ') --at;
                    return !at || text[at - 1] == u'\n';
                }
                bool FollowsLineNumber(const SChar* text, u32 at)
                {
                    u32 first = at;
                    while (first && SChar_IsDigitAscii(text[first - 1])) --first;
                    return first < at && StartsLine(text, first);
                }
                bool IsDelimiterRow(const RichText& rich, u32 at)
                {
                    bool dash = false;
                    for (; at < rich.Length && rich.Text[at] != u'\n'; ++at)
                    {
                        if (!Contains(S(" |-:"), rich.Text[at])) return false;
                        dash |= rich.Text[at] == u'-';
                    }
                    return dash;
                }
                bool EndsText(const RichText& rich, u32 at)
                {
                    while (at < rich.Length && Contains(S(" \n"), rich.Text[at])) ++at;
                    return at == rich.Length;
                }

                bool IsBlank(const RichText& rich)
                {
                    for (u32 i = 0; i < rich.SpanCount; ++i)
                        if (rich.Spans[i].Style.Marks & Mark::Code) return false;
                    return EndsText(rich, 0);
                }
                bool FitsCell(const SChar* code, u32 length)
                {
                    for (u32 i = 1; i < length; ++i)
                        if (code[i] == u'|' && code[i - 1] == u'\\') return false;
                    return true;
                }

                struct LinePrefix
                {
                    Nesting Path = {};
                    const u32* ItemWidths = nullptr;

                    void Write(SArray<SChar>* out, bool blank = false) const
                    {
                        const u32 depth = blank ? Path.OuterQuotes().Depth : Path.Depth;
                        for (u32 level = 0; level < depth; ++level)
                        {
                            if (Path.IsList(level)) Repeat(out, u' ', ItemWidths[level]);
                            else Codec::Write(out, S("> "));
                        }
                    }
                };
                constexpr u8 c_escapeTyped = 0;
                constexpr u8 c_escapeMarks = 1;
                constexpr u8 c_escapeAll = 2;

                struct InlineContext
                {
                    u8 Escaping = c_escapeAll;
                    bool Standalone = false;
                    const LinePrefix* Lines = nullptr;
                    TextRange Home = {};
                    const SChar* Original = nullptr;
                    const SChar* Italic = S("*");
                };

                bool WriteBreak(const Doc& doc, const RichText& rich, u32 offset, const InlineContext& context, SArray<SChar>* out)
                {
                    const SChar* source = doc.Source.Data;
                    const u32 at = rich.Origins[offset] & CharOrigin::Offset;
                    if (at >= context.Home.Start && at < context.Home.End)
                    {
                        u32 next = offset + 1;
                        while (next < rich.Length && rich.Origins[next] == CharOrigin::None) ++next;
                        const u32 following = next < rich.Length ? rich.Origins[next] & CharOrigin::Offset : 0;
                        const u32 limit = following > at ? min(following, context.Home.End) : context.Home.End;
                        u32 end = at;
                        while (end < limit && source[end] != u'\n') ++end;
                        end = min(limit, end + 1);
                        while (end < limit && Contains(S(" \t>"), source[end])) ++end;
                        Write(out, source + at, end - at);
                        return true;
                    }
                    if (context.Original[offset] == u'\n') return false;
                    SArray_Push(out, u'\n');
                    if (context.Lines) context.Lines->Write(out);
                    return true;
                }
                void WriteEscaped(const Doc& doc, const RichText& rich, u32 start, u32 end, NodeKind kind, const InlineContext& context, SArray<SChar>* out)
                {
                    const bool cell = kind == NodeKind::Table;
                    const bool multiline = !cell && kind != NodeKind::Heading;
                    const bool tracked = context.Escaping < c_escapeAll && rich.Origins;
                    for (u32 i = start; i < end; ++i)
                    {
                        const SChar c = rich.Text[i];
                        const bool lineStart = multiline && StartsLine(rich.Text, i);
                        const u32 origin = tracked ? rich.Origins[i] : CharOrigin::None;
                        const bool known = origin != CharOrigin::None && !(origin & CharOrigin::Opaque);
                        const bool coded = known && (origin & CharOrigin::Coded);
                        if (c == u'\n')
                        {
                            if (coded && multiline && !lineStart && WriteBreak(doc, rich, i, context, out)) continue;
                            Write(out, !multiline ? S(" ") : lineStart ? S("\\\n") : S("  \n"));
                            continue;
                        }
                        const SChar* raw = known ? doc.Source.Data + (origin & CharOrigin::Offset) : nullptr;
                        if (coded && (*raw == u'\\' || *raw == u'&'))
                        {
                            u32 length = 2;
                            while (*raw == u'&' && raw[length - 1] != u';') ++length;
                            Write(out, raw, length);
                            i += i + 1 < end && SChar_IsHighSurrogate(c);
                            continue;
                        }
                        if (lineStart && c == u' ') continue;
                        const bool leading = (lineStart && (Contains(S("#-+="), c) || (Contains(S("|:"), c) && IsDelimiterRow(rich, i))))
                            || (multiline && (c == u'.' || c == u')') && FollowsLineNumber(rich.Text, i));
                        const bool closing = c == u'#' && kind == NodeKind::Heading && EndsText(rich, i + 1);
                        bool escapes = leading || closing || Contains(c_escaped, c);
                        if (known) escapes = context.Escaping == c_escapeMarks && (leading || closing || Contains(S("\\*_~`&<"), c) || (lineStart && c == u'>'));
                        else if (tracked && (c == u'(' || c == u':'))
                            escapes |= out->Count && *SArray_Last(out) == u']' && !IsEscaped(out->Data, 0, out->Count - 1);
                        if (escapes || (cell && c == u'|')) SArray_Push(out, u'\\');
                        SArray_Push(out, c);
                    }
                }
                bool EndsTag(const RichText& rich, u32 offset)
                {
                    for (u32 i = 0; i < rich.SpanCount; ++i)
                    {
                        const Span& s = rich.Spans[i];
                        if (!(s.Style.Marks & Mark::Html) || s.Start >= offset || s.End < offset) continue;
                        for (u32 at = s.Start; at < offset;)
                        {
                            const u32 next = HtmlSyntax::TagEnd(rich.Text, at, s.End);
                            if (next == offset) return true;
                            at = max(at + 1, next);
                        }
                    }
                    return false;
                }
                void WriteHtml(const Doc& doc, const RichText& rich, u32 start, u32 end, NodeKind kind, const InlineContext& context, SArray<SChar>* out)
                {
                    const bool cell = kind == NodeKind::Table;
                    const bool alone = !start && end == rich.Length;
                    while (start < end)
                    {
                        const u32 next = HtmlSyntax::TagEnd(rich.Text, start, end);
                        const bool opensBlock = !cell && kind != NodeKind::Heading && !alone
                            && StartsLine(rich.Text, start) && HtmlSyntax::BlockAt(rich.Text, start, end);
                        if (next == start || opensBlock || (cell && !FitsCell(rich.Text + start, next - start)))
                        {
                            WriteEscaped(doc, rich, start, start + 1, kind, context, out);
                            ++start;
                            continue;
                        }
                        for (; start < next; ++start)
                        {
                            if (cell && rich.Text[start] == u'|') SArray_Push(out, u'\\');
                            SArray_Push(out, rich.Text[start] == u'\n' ? u' ' : rich.Text[start]);
                        }
                    }
                }
                void WriteCode(const SChar* text, u32 length, bool cell, SArray<SChar>* out)
                {
                    const u32 ticks = LongestRun(text, length, u'`') + 1;
                    bool blank = true;
                    for (u32 i = 0; i < length; ++i) blank &= Contains(S(" \n"), text[i]);
                    const bool spaced = text[0] == u' ' && text[length - 1] == u' ';
                    const bool pad = !blank && (spaced || text[0] == u'`' || text[length - 1] == u'`');
                    Repeat(out, u'`', ticks);
                    Repeat(out, u' ', pad);
                    for (u32 i = 0; i < length; ++i)
                    {
                        if (cell && text[i] == u'|') SArray_Push(out, u'\\');
                        SArray_Push(out, text[i] == u'\n' ? u' ' : text[i]);
                    }
                    Repeat(out, u' ', pad);
                    Repeat(out, u'`', ticks);
                }
                void WriteResource(const Resource& resource, bool cell, bool labels, SArray<SChar>* out)
                {
                    if (labels && resource.Label.Length)
                    {
                        Write(out, S("]["));
                        for (u32 i = 0; i < resource.Label.Length; ++i)
                        {
                            const SChar c = resource.Label.Data[i];
                            if (c != u'\r') SArray_Push(out, c == u'\n' ? u' ' : c);
                        }
                        SArray_Push(out, u']');
                        return;
                    }
                    const SChar* url = resource.Url.Data;
                    i32 depth = 0;
                    bool angled = !*url && resource.Title.Length;
                    Write(out, S("]("));
                    for (const SChar* c = url; *c; ++c)
                    {
                        depth += (*c == u'(') - (*c == u')');
                        angled |= *c <= u' ' || *c == u'<' || depth < 0;
                    }
                    angled |= depth != 0;
                    if (angled) SArray_Push(out, u'<');
                    for (const SChar* c = url; *c; ++c)
                    {
                        if (Contains(S("\\<>`"), *c) || (cell && *c == u'|')) SArray_Push(out, u'\\');
                        SArray_Push(out, *c == u'\n' ? u' ' : *c);
                    }
                    if (angled) SArray_Push(out, u'>');
                    if (resource.Title.Length) Write(out, S(" \""));
                    for (const SChar* c = resource.Title.Data; *c; ++c)
                    {
                        if (Contains(S("\\<`\""), *c) || (cell && *c == u'|')) SArray_Push(out, u'\\');
                        SArray_Push(out, *c == u'\n' ? u' ' : *c);
                    }
                    if (resource.Title.Length) SArray_Push(out, u'"');
                    SArray_Push(out, u')');
                }
                void WriteImage(TextView alt, const Resource& image, bool cell, bool labels, SArray<SChar>* out)
                {
                    Write(out, S("!["));
                    for (u32 i = 0; i < alt.Length; ++i)
                    {
                        const SChar c = alt.Data[i];
                        if (c == c_unnamedImage) continue;
                        if (Contains(c_escaped, c) || (cell && c == u'|')) SArray_Push(out, u'\\');
                        SArray_Push(out, c == u'\n' ? u' ' : c);
                    }
                    WriteResource(image, cell, labels, out);
                }

                struct MarkRun
                {
                    u32 Start = 0;
                    u32 End = 0;
                    bool Opens = false;
                    bool Closes = false;
                };
                void EncodeNeighbours(const SArray<MarkRun>& runs, u32 start, SArray<SChar>* out, SArena* scratch)
                {
                    if (!runs.Count) return;
                    const u32 count = out->Count - start;
                    const SChar* text = SArena_PushCopy(scratch, out->Data + start, count);
                    bool* coded = SArena_PushArray<bool>(scratch, count);
                    u32 first = count;
                    const auto isPunctuation = [&](u32 at) { return coded[at] || IsPunctuation(text[at]); };
                    const auto encode = [&](u32 at)
                    {
                        if (isPunctuation(at) || IsSpace(text[at])) return false;
                        coded[at] = true;
                        if (at && SChar_IsLowSurrogate(text[at])) coded[--at] = true;
                        else if (at + 1 < count && SChar_IsHighSurrogate(text[at])) coded[at + 1] = true;
                        first = min(first, at);
                        return true;
                    };
                    for (bool changed = true; changed;)
                    {
                        changed = false;
                        for (u32 i = 0; i < runs.Count; ++i)
                        {
                            const MarkRun& run = runs.Data[i];
                            if (run.Start == start || run.End == out->Count) continue;
                            const u32 before = run.Start - start - 1;
                            const u32 after = run.End - start;
                            const bool underscore = text[before + 1] == u'_';
                            if (run.Opens && (underscore || isPunctuation(after))) changed |= encode(before);
                            if (run.Closes && (underscore || isPunctuation(before))) changed |= encode(after);
                        }
                    }

                    out->Count = start + first;
                    for (u32 i = first; i < count; ++i)
                    {
                        if (!coded[i])
                        {
                            SArray_Push(out, text[i]);
                            continue;
                        }
                        const bool pair = i + 1 < count && SChar_IsHighSurrogate(text[i]);
                        SChar reference[16] = {};
                        SStr_Format(reference, S("&#%u;"), pair ? SChar_DecodeSurrogatePair(text[i], text[i + 1]) : (u32)text[i]);
                        Write(out, reference);
                        i += pair;
                    }
                }

                const SChar* KeepLines(const Doc& doc, const RichText& rich, SArena* scratch)
                {
                    SChar* text = nullptr;
                    for (u32 i = 1; i + 1 < rich.Length; ++i)
                    {
                        const u32 origin = rich.Origins[i];
                        if (origin == CharOrigin::None || !(origin & CharOrigin::Coded) || (origin & CharOrigin::Opaque)) continue;
                        if (rich.Text[i] != u' ' || Contains(S("\\&"), doc.Source.Data[origin & CharOrigin::Offset])) continue;
                        if (Contains(S(" \n"), rich.Text[i - 1]) || Contains(S(" \n"), rich.Text[i + 1])) continue;
                        if (!text) text = SArena_PushCopy(scratch, rich.Text, rich.Length + 1);
                        text[i] = u'\n';
                    }
                    return text ? text : rich.Text;
                }
                u8 MarkOf(InlineKind kind)
                {
                    switch (kind)
                    {
                    case InlineKind::Strong: return Mark::Bold;
                    case InlineKind::Emphasis: return Mark::Italic;
                    case InlineKind::Strike: return Mark::Strike;
                    case InlineKind::Code: return Mark::Code;
                    case InlineKind::Html: return Mark::Html;
                    case InlineKind::Link: return Mark::Link;
                    case InlineKind::Image: return Mark::Image;
                    default: return 0;
                    }
                }
                TextStyle StyleAt(const RichText& rich, u32 offset)
                {
                    for (u32 i = 0; i < rich.SpanCount && rich.Spans[i].Start <= offset; ++i)
                        if (offset < rich.Spans[i].End) return rich.Spans[i].Style;
                    return {};
                }
                bool IsIntact(const Doc& doc, const RichText& rich, u32 at, u32 length, const InlineOrigin& item, const InlineContext& context)
                {
                    const SChar* source = doc.Source.Data + item.Start;
                    const bool delimited = item.Kind == InlineKind::Code || item.Kind == InlineKind::Image || (item.Kind == InlineKind::Link && !item.Bare);
                    if ((context.Escaping == c_escapeMarks && !delimited) || (context.Standalone && item.Reference)) return false;
                    if (item.Count > length - at) return false;
                    for (u32 i = at; i < at + item.Count; ++i)
                    {
                        const u32 origin = rich.Origins[i];
                        const u32 offset = origin & CharOrigin::Offset;
                        if ((origin & CharOrigin::Restyled) || offset < item.Start || offset >= item.End) return false;
                    }
                    const u8 mark = MarkOf(item.Kind);
                    const auto joins = [&](u32 offset) { return rich.Origins[offset] == CharOrigin::None && (StyleAt(rich, offset).Marks & mark); };
                    if ((at && joins(at - 1)) || (at + item.Count < rich.Length && joins(at + item.Count))) return false;
                    if (item.Start >= context.Home.Start && item.End <= context.Home.End) return true;
                    for (u32 i = 0; i < item.End - item.Start; ++i)
                        if (source[i] == u'\n') return false;
                    return true;
                }
                const InlineOrigin* IntactAt(const Doc& doc, const RichText& rich, u32 at, u32 length, const InlineContext& context)
                {
                    const u32 origin = rich.Origins[at];
                    if (origin & CharOrigin::Restyled) return nullptr;
                    const u32 offset = origin & CharOrigin::Offset;
                    u32 low = 0;
                    for (u32 high = doc.Inlines.Count; low < high;)
                    {
                        const u32 middle = low + (high - low) / 2;
                        if (doc.Inlines.Data[middle].First < offset) low = middle + 1;
                        else high = middle;
                    }
                    for (; low < doc.Inlines.Count && doc.Inlines.Data[low].First == offset; ++low)
                        if (IsIntact(doc, rich, at, length, doc.Inlines.Data[low], context)) return &doc.Inlines.Data[low];
                    return nullptr;
                }

                void SerializeRich(const Doc& doc, const RichText& content, NodeKind kind, const InlineContext& outer, SArray<SChar>* out)
                {
                    constexpr u8 c_order[] = { Mark::Link, Mark::Bold, Mark::Italic, Mark::Strike };
                    const bool cell = kind == NodeKind::Table;
                    u8 open[4] = {};
                    u32 depth = 0;
                    u32 linkId = UINT32_MAX;
                    u32 written = 0;
                    u32 openStars = 0;
                    bool openTriple = false;
                    bool ambiguous = false;
                    const u32 start = out->Count;
                    const SArenaTemp scratch = SArena_BeginScratch(out->Arena);
                    SArray<MarkRun> runs = SArray_Make<MarkRun>(scratch.Arena, 8);
                    const bool labels = doc.Source.Count && !outer.Standalone;
                    const bool tracked = outer.Escaping < c_escapeAll && content.Origins;
                    InlineContext context = outer;
                    context.Original = content.Text;
                    RichText rich = content;
                    if (tracked && context.Lines && !cell && kind != NodeKind::Heading) rich.Text = KeepLines(doc, content, scratch.Arena);
                    const auto writeMark = [&](u8 mark, bool opens)
                    {
                        const SChar* syntax = mark == Mark::Bold ? S("**") : mark == Mark::Italic ? context.Italic : S("~~");
                        MarkRun* run = runs.Count ? SArray_Last(&runs) : nullptr;
                        if (!run || run->End != out->Count || SArray_Last(out)[0] != syntax[0])
                        {
                            const bool insideWord = out->Count > start && !IsSpace(SArray_Last(out)[0]);
                            run = SArray_Push(&runs, { .Start = out->Count });
                            ambiguous |= opens && insideWord && openTriple && syntax[0] == u'*';
                        }
                        ambiguous |= opens && run->Closes;
                        Write(out, syntax);
                        run->End = out->Count;
                        (opens ? run->Opens : run->Closes) = true;
                        if (syntax[0] != u'*') return;
                        openStars += opens ? 1 : -1;
                        openTriple = openStars && (openTriple || run->End - run->Start == 3);
                    };
                    const auto closeAllBut = [&](TextStyle style)
                    {
                        u32 keep = 0;
                        while (keep < depth && (style.Marks & open[keep]) && (open[keep] != Mark::Link || style.LinkId == linkId)) ++keep;
                        while (depth > keep)
                        {
                            const u8 mark = open[--depth];
                            if (mark == Mark::Link) WriteResource(ResourceOf(doc, linkId), cell, labels, out);
                            else writeMark(mark, false);
                        }
                    };
                    const auto separateBang = [&]()
                    {
                        if (!out->Count || *SArray_Last(out) != u'!' || IsEscaped(out->Data, 0, out->Count - 1)) return;
                        SArray_Pop(out);
                        Write(out, S("\\!"));
                    };
                    const auto openMarks = [&](TextStyle style)
                    {
                        for (u8 mark : c_order)
                        {
                            bool skip = !(style.Marks & mark);
                            for (u32 i = 0; i < depth; ++i) skip |= open[i] == mark;
                            if (skip) continue;
                            open[depth++] = mark;
                            if (mark != Mark::Link)
                            {
                                writeMark(mark, true);
                                continue;
                            }
                            linkId = style.LinkId;
                            separateBang();
                            SArray_Push(out, u'[');
                        }
                    };
                    u32 length = rich.Length;
                    for (u32 i = length; i && Contains(S(" \n"), rich.Text[i - 1]); --i)
                        if (rich.Text[i - 1] == u'\n') length = i - 1;
                    for (u32 at = 0, i = 0; at < length;)
                    {
                        const Span* span = i < rich.SpanCount ? &rich.Spans[i] : nullptr;
                        const bool styled = span && span->Start <= at;
                        if (const InlineOrigin* item = tracked && styled ? IntactAt(doc, rich, at, length, context) : nullptr)
                        {
                            closeAllBut(item->Outer);
                            WriteEscaped(doc, rich, written, at, kind, context, out);
                            openMarks(item->Outer);
                            if (doc.Source.Data[item->Start] == u'[') separateBang();
                            Write(out, doc.Source.Data + item->Start, item->End - item->Start);
                            written = at = at + item->Count;
                            while (i < rich.SpanCount && rich.Spans[i].End <= at) ++i;
                            continue;
                        }
                        const u32 end = min(length, styled ? span->End : span ? span->Start : length);
                        const TextStyle style = styled ? span->Style : TextStyle{};
                        const bool code = (style.Marks & Mark::Code) && (!cell || FitsCell(rich.Text + at, end - at));
                        const bool image = style.Marks & Mark::Image;
                        const bool trims = !code && !image;
                        u32 first = at;
                        u32 last = end;
                        i += styled;
                        at = end;
                        while (trims && first < last && IsSpace(rich.Text[first])) ++first;
                        while (trims && last > first && IsSpace(rich.Text[last - 1])) --last;
                        closeAllBut(style);
                        if (first == last) continue;
                        WriteEscaped(doc, rich, written, first, kind, context, out);
                        openMarks(style);
                        if (code) WriteCode(rich.Text + first, last - first, cell, out);
                        else if (image) WriteImage({ rich.Text + first, last - first }, ResourceOf(doc, style.ImageId), cell, labels, out);
                        else if (style.Marks & Mark::Html) WriteHtml(doc, rich, first, last, kind, context, out);
                        else WriteEscaped(doc, rich, first, last, kind, context, out);
                        written = last;
                    }
                    closeAllBut({});
                    WriteEscaped(doc, rich, written, length, kind, context, out);

                    if (!ambiguous) EncodeNeighbours(runs, start, out, scratch.Arena);
                    SArena_EndScratch(scratch);
                    if (!ambiguous) return;
                    out->Count = start;
                    context.Italic = S("_");
                    SerializeRich(doc, content, kind, context, out);
                }

                u32 MarkerWidth(const Block& b)
                {
                    u32 width = 2;
                    if (b.Kind == NodeKind::OrderedItem)
                        for (u32 n = max(1u, b.Number); n; n /= 10) ++width;
                    return width;
                }

                void SerializeTable(const Doc& doc, const Block& b, const LinePrefix& prefix, const InlineContext& context, SArray<SChar>* out)
                {
                    const auto startRow = [&]()
                    {
                        SArray_Push(out, u'\n');
                        prefix.Write(out);
                    };
                    for (u32 r = 0; r < b.Table.RowCount; ++r)
                    {
                        if (r) startRow();
                        SArray_Push(out, u'|');
                        for (u32 c = 0; c < b.Table.ColumnCount; ++c)
                        {
                            SArray_Push(out, u' ');
                            SerializeRich(doc, b.Table.Cell(r, c), NodeKind::Table, context, out);
                            Write(out, S(" |"));
                        }
                        if (r) continue;
                        startRow();
                        SArray_Push(out, u'|');
                        for (u32 c = 0; c < b.Table.ColumnCount; ++c)
                        {
                            const Align align = b.Table.Aligns[c];
                            Write(out, align == Align::Left || align == Align::Center ? S(" :---") : S(" ---"));
                            Write(out, align == Align::Right || align == Align::Center ? S(": |") : S(" |"));
                        }
                    }
                }
                bool OpensHtml(const RichText& text)
                {
                    u32 at = 0;
                    while (at < text.Length && text.Text[at] == u' ') ++at;
                    return at < 4 && HtmlSyntax::BlockAt(text.Text, at, text.Length);
                }
                void WriteLines(const Block& b, const LinePrefix& prefix, SArray<SChar>* out)
                {
                    const TextView text = { b.Content.Text, b.Content.Length };
                    for (u32 i = 0; i < text.Length; ++i)
                    {
                        SArray_Push(out, text.Data[i]);
                        if (text.Data[i] != u'\n') continue;
                        prefix.Write(out, i + 1 == text.Length || text.Data[i + 1] == u'\n');
                    }
                }
                const BlockOrigin* OriginOf(const Doc& doc, const Block& b) { return b.Origin < doc.Origins.Count ? &doc.Origins.Data[b.Origin] : nullptr; }
                bool KeepsUnderline(const Doc& doc, const Block& b)
                {
                    const BlockOrigin* origin = OriginOf(doc, b);
                    return origin && origin->Setext && b.Kind == NodeKind::Heading && origin->Kind == b.Kind && origin->Level == b.Level && !IsBlank(b.Content);
                }
                void SerializeCode(const Doc& doc, const Block& b, const LinePrefix& prefix, SArray<SChar>* out)
                {
                    const BlockOrigin* origin = OriginOf(doc, b);
                    const bool fenced = origin && origin->Kind == NodeKind::CodeBlock && origin->Fence;
                    const SChar mark = LongestRun(b.Info.Data, b.Info.Length, u'`') ? u'~' : fenced ? origin->Fence : u'`';
                    const u32 fence = max(max(3u, fenced ? origin->FenceLength : 0u), LongestRun(b.Content.Text, b.Content.Length, mark) + 1);
                    Repeat(out, mark, fence);
                    Write(out, b.Info);
                    SArray_Push(out, u'\n');
                    if (b.Content.Length)
                    {
                        prefix.Write(out, b.Content.Text[0] == u'\n');
                        WriteLines(b, prefix, out);
                        SArray_Push(out, u'\n');
                    }
                    prefix.Write(out);
                    Repeat(out, mark, fence);
                }
                void SerializeContent(const Doc& doc, const Block& b, const LinePrefix& prefix, const InlineContext& outer, SArray<SChar>* out)
                {
                    LinePrefix lines = prefix;
                    if (DocOps::IsListKind(b.Kind)) lines.Path.Push(true);
                    InlineContext context = outer;
                    context.Lines = &lines;
                    SerializeRich(doc, b.Content, KeepsUnderline(doc, b) ? NodeKind::Paragraph : b.Kind, context, out);
                }
                void SerializeBlock(const Doc& doc, const Block& b, const LinePrefix& prefix, bool holdsPlace, const InlineContext& context, SArray<SChar>* out)
                {
                    const bool labels = doc.Source.Count && !context.Standalone;
                    const bool underlined = KeepsUnderline(doc, b);
                    prefix.Write(out, DocOps::IsEmptyParagraph(b) && !holdsPlace);
                    switch (b.Kind)
                    {
                    case NodeKind::Rule: Write(out, S("---")); return;
                    case NodeKind::Table: SerializeTable(doc, b, prefix, context, out); return;
                    case NodeKind::Image: WriteImage(b.ImageAlt, b.Image, false, labels, out); return;
                    case NodeKind::CodeBlock: SerializeCode(doc, b, prefix, out); return;
                    case NodeKind::Html:
                        if (!OpensHtml(b.Content)) break;
                        WriteLines(b, prefix, out);
                        return;
                    case NodeKind::Heading:
                        if (underlined) break;
                        Repeat(out, u'#', max((u8)1, min(b.Level, (u8)6)));
                        SArray_Push(out, u' ');
                        break;
                    case NodeKind::BulletItem:
                    case NodeKind::TaskItem:
                        SArray_Push(out, b.Bullet);
                        Write(out, b.Kind == NodeKind::BulletItem ? S(" ") : b.Checked ? S(" [x] ") : S(" [ ] "));
                        break;
                    case NodeKind::OrderedItem:
                    {
                        SChar marker[16] = {};
                        SStr_Format(marker, b.Parenthesis ? S("%u) ") : S("%u. "), max(1u, b.Number));
                        Write(out, marker);
                        break;
                    }
                    case NodeKind::Paragraph: break;
                    }
                    if (holdsPlace) Write(out, S("&nbsp;"));
                    else SerializeContent(doc, b, prefix, context, out);
                    if (!underlined) return;
                    SArray_Push(out, u'\n');
                    prefix.Write(out);
                    Write(out, b.Level == 1 ? S("===") : S("---"));
                }

                struct StyleCursor
                {
                    const RichText* Rich = nullptr;
                    u32 Offset = 0;
                    u32 Index = 0;

                    bool Next()
                    {
                        while (Offset < Rich->Length && Contains(S(" \n"), Rich->Text[Offset])) ++Offset;
                        while (Index < Rich->SpanCount && Rich->Spans[Index].End <= Offset) ++Index;
                        return Offset < Rich->Length;
                    }
                    const Span* Current() const { return Index < Rich->SpanCount && Rich->Spans[Index].Start <= Offset ? &Rich->Spans[Index] : nullptr; }
                };
                bool SameView(TextView a, TextView b) { return SStr_EqualsCounted(a.Data, a.Length, b.Data, b.Length); }
                bool SameTarget(const Doc& a, u32 left, const Doc& b, u32 right)
                {
                    const Resource& first = ResourceOf(a, left);
                    const Resource& second = ResourceOf(b, right);
                    return SameView(first.Url, second.Url) && SameView(first.Title, second.Title);
                }
                bool IsAutolink(const Doc& doc, const RichText& rich, const Span& span)
                {
                    const TextView url = ResourceOf(doc, span.Style.LinkId).Url;
                    const u32 length = span.End - span.Start;
                    return length <= url.Length && SStr_EqualsCounted(url.Data + url.Length - length, length, rich.Text + span.Start, length);
                }
                bool SameRich(const Doc& doc, const RichText& expected, const Doc& probe, const RichText& actual)
                {
                    StyleCursor a = { &expected };
                    StyleCursor b = { &actual };
                    for (;; ++a.Offset, ++b.Offset)
                    {
                        const bool more = a.Next();
                        if (more != b.Next()) return false;
                        if (!more) return true;
                        if (expected.Text[a.Offset] != actual.Text[b.Offset]) return false;
                        const TextStyle want = a.Current() ? a.Current()->Style : TextStyle{};
                        const TextStyle got = b.Current() ? b.Current()->Style : TextStyle{};
                        const bool linked = got.Marks == (want.Marks | Mark::Link) && !(want.Marks & Mark::Link);
                        if (linked ? !IsAutolink(probe, actual, *b.Current()) : got.Marks != want.Marks) return false;
                        if ((want.Marks & Mark::Link) && !SameTarget(doc, want.LinkId, probe, got.LinkId)) return false;
                        if ((want.Marks & Mark::Image) && !SameTarget(doc, want.ImageId, probe, got.ImageId)) return false;
                    }
                }
                void AppendDefinitions(const Doc& doc, SArray<SChar>* text)
                {
                    if (!doc.Definitions.Count) return;
                    const u32 length = text->Count;
                    u32 open = UINT32_MAX;
                    Write(text, S("\n\n"));
                    for (u32 i = 0; i < length; ++i)
                    {
                        const SChar c = text->Data[i];
                        if ((c != u'[' && c != u']') || IsEscaped(text->Data, 0, i)) continue;
                        const u32 start = open;
                        open = c == u'[' ? i + 1 : UINT32_MAX;
                        if (c == u'[' || start == UINT32_MAX) continue;
                        const Opt<u64> label = LabelHash(text->Data, start, i);
                        for (u32 d = 0; label && d < doc.Definitions.Count; ++d)
                        {
                            const DefinitionOrigin& definition = doc.Definitions.Data[d];
                            if (definition.Label != label.Value) continue;
                            Write(text, doc.Source.Data + definition.Text.Start, definition.Text.End - definition.Text.Start);
                            SArray_Push(text, u'\n');
                            break;
                        }
                    }
                }
                bool ReadsAs(const Doc& doc, const Block& b, SArray<SChar>* text)
                {
                    AppendDefinitions(doc, text);
                    const SArenaTemp scratch = SArena_BeginScratch(text->Arena);
                    Doc probe = { .DataArena = scratch.Arena };
                    probe.Blocks = SArray_Make<Block>(scratch.Arena, 4);
                    probe.Resources = SArray_Make<Resource>(scratch.Arena, 8);
                    ParseBlocks(&probe, text->Data, text->Count);
                    const Block& read = probe.Blocks.Data[0];
                    bool same = probe.Blocks.Count == 1 && read.Kind == b.Kind && read.Checked == b.Checked && !read.Path.Depth
                        && (b.Kind != NodeKind::Heading || read.Level == b.Level) && DocOps::CellCountOf(read) == DocOps::CellCountOf(b)
                        && read.Table.ColumnCount == b.Table.ColumnCount;
                    for (u32 i = 0; same && i < DocOps::CellCountOf(b); ++i)
                    {
                        const bool table = b.Kind == NodeKind::Table;
                        same = SameRich(doc, table ? b.Table.Cells[i] : b.Content, probe, table ? read.Table.Cells[i] : read.Content);
                    }
                    SArena_EndScratch(scratch);
                    return same;
                }
                bool HasOrigins(const Block& b)
                {
                    if (b.Kind != NodeKind::Table) return b.Content.Origins;
                    for (u32 i = 0; i < DocOps::CellCountOf(b); ++i)
                        if (b.Table.Cells[i].Origins) return true;
                    return false;
                }
                u8 EscapingFor(const Doc& doc, const Block& b, const SArena* avoid, bool standalone = false)
                {
                    const bool table = b.Kind == NodeKind::Table;
                    if (!doc.Source.Count || (!table && !DocOps::HoldsMarks(b.Kind)) || !HasOrigins(b)) return c_escapeAll;
                    if (b.EscapingRevision == b.ContentRevision) return b.Escaping;
                    const SArenaTemp scratch = SArena_BeginScratch(avoid);
                    const u32 widths[MaxDepth] = { MarkerWidth(b) };
                    SArray<SChar> full = SArray_Make<SChar>(scratch.Arena, b.Content.Length * 5 / 4 + 64);
                    SerializeBlock(doc, b, { {}, widths }, false, { .Standalone = standalone }, &full);
                    u8 escaping = c_escapeTyped;
                    for (; escaping < c_escapeAll; ++escaping)
                    {
                        SArray<SChar> text = SArray_Make<SChar>(scratch.Arena, full.Count + 64);
                        SerializeBlock(doc, b, { {}, widths }, false, { .Escaping = escaping, .Standalone = standalone }, &text);
                        if (SStr_EqualsCounted(text.Data, text.Count, full.Data, full.Count) || ReadsAs(doc, b, &text)) break;
                    }
                    SArena_EndScratch(scratch);
                    b.Escaping = escaping;
                    b.EscapingRevision = b.ContentRevision;
                    return escaping;
                }
                bool HoldsPlace(const Block* blocks, u32 count, u32 index, const DocOps::ListWalk& walk)
                {
                    const Block& b = blocks[index];
                    if (b.Content.Length == 1 && b.Content.Text[0] == 0xA0) return true;
                    const bool paragraph = b.Kind == NodeKind::Paragraph;
                    const bool item = b.Kind == NodeKind::BulletItem || b.Kind == NodeKind::OrderedItem;
                    if ((!paragraph && !item) || !IsBlank(b.Content)) return false;
                    u32 next = index + 1;
                    while (paragraph && next < count && DocOps::IsEmptyParagraph(blocks[next])) ++next;
                    if (next == count) return false;
                    const Block& after = blocks[next];
                    DocOps::ListWalk kept = walk;
                    kept.Leave(b, kept.Enter(b));
                    if (paragraph) return walk.Continues(after) && !kept.Continues(after);
                    return (after.Kind == NodeKind::Paragraph || after.Kind == NodeKind::Image) && DocOps::PathWithin(after, kept.Open) == kept.Open;
                }
                void WriteSeparator(const LinePrefix& prefix, const Nesting& open, bool item, SArray<SChar>* out)
                {
                    const Nesting& path = prefix.Path;
                    u32 kept = path.SharedDepth(open);
                    const bool continuesList = item && kept == path.Depth && kept < open.Depth && open.IsList(kept);
                    while (!continuesList && kept && !path.IsList(kept - 1)) --kept;
                    LinePrefix{ path.Outer(kept), prefix.ItemWidths }.Write(out, true);
                    SArray_Push(out, u'\n');
                }
                struct BlockWriter
                {
                    const Doc& From;
                    const Block* Blocks = nullptr;
                    u32 Count = 0;
                    bool Excerpt = false;
                    SArray<SChar>* Out = nullptr;
                    SArray<u32> Dropped = {};
                    DocOps::ListWalk Walk = {};
                    u32 ItemWidths[MaxDepth] = {};
                    u32 NextDefinition = 0;
                    u32 CopiedOrigin = UINT32_MAX;
                    bool PreviousHasText = false;

                    const SChar* Source() const { return From.Source.Data; }
                    bool IsBlankSource(u32 start, u32 end) const
                    {
                        while (start < end && SChar_IsSpaceAscii(Source()[start])) ++start;
                        return start == end;
                    }
                    bool OpensWithBlankLine(u32 start, u32 end) const
                    {
                        while (start < end && Source()[start] != u'\n') ++start;
                        for (++start; start < end && Contains(S("> \t\r"), Source()[start]);) ++start;
                        return start < end && Source()[start] == u'\n';
                    }
                    void DropDefinitions(u32 before)
                    {
                        for (; NextDefinition < From.Definitions.Count && From.Definitions.Data[NextDefinition].Text.Start < before; ++NextDefinition)
                            SArray_Push(&Dropped, NextDefinition);
                    }
                    void Copy(u32 start, u32 end)
                    {
                        DropDefinitions(start);
                        while (NextDefinition < From.Definitions.Count && From.Definitions.Data[NextDefinition].Text.Start < end) ++NextDefinition;
                        if (end > start) Write(Out, Source() + start, end - start);
                    }

                    static bool KeepsText(const RichText& rich, TextRange range, u32 length)
                    {
                        if (rich.Length != length || (length && !rich.Origins)) return false;
                        for (u32 i = 0; i < length; ++i)
                        {
                            const u32 offset = rich.Origins[i] & CharOrigin::Offset;
                            if ((rich.Origins[i] & CharOrigin::Restyled) || offset < range.Start || offset >= range.End) return false;
                        }
                        return true;
                    }
                    static bool KeepsCell(const Block& b, u32 cell) { return KeepsText(b.Table.Cells[cell], b.Table.Origins[cell].Text, b.Table.Origins[cell].Length); }
                    static bool IsUnchanged(const Block& b, const BlockOrigin& origin)
                    {
                        if (b.Checked != origin.Checked) return false;
                        if (b.ContentRevision == 1) return true;
                        if (b.Kind != NodeKind::Table) return DocOps::HoldsMarks(b.Kind) && KeepsText(b.Content, { origin.TextStart, origin.TextEnd }, origin.Length);
                        for (u32 i = 0; i < DocOps::CellCountOf(b); ++i)
                            if (!b.Table.Origins || !KeepsCell(b, i)) return false;
                        return true;
                    }
                    bool IsPatchable(const Block& b, const BlockOrigin& origin) const
                    {
                        if (b.Kind != NodeKind::Table) return origin.Patchable && !IsBlank(b.Content);
                        if (!b.Table.Origins) return false;
                        for (u32 i = 0; i < DocOps::CellCountOf(b); ++i)
                        {
                            if (KeepsCell(b, i)) continue;
                            u32 before = b.Table.Origins[i].Text.Start;
                            u32 after = b.Table.Origins[i].Text.End;
                            if (!after) return false;
                            while (before > origin.Start && Contains(S(" \t"), Source()[before - 1])) --before;
                            while (after < origin.End && Contains(S(" \t"), Source()[after])) ++after;
                            if (before == origin.Start || Source()[before - 1] != u'|') return false;
                            if (IsBlank(b.Table.Cells[i]) && (after == origin.End || Source()[after] != u'|')) return false;
                        }
                        return true;
                    }
                    bool KeepsPlace(const Block& b, const Nesting& path) const
                    {
                        const BlockOrigin* origin = Excerpt ? nullptr : OriginOf(From, b);
                        if (!origin || origin->Follows || b.Kind != origin->Kind || path != origin->Path) return false;
                        if (b.Kind != NodeKind::Table && !(b.Kind == NodeKind::CodeBlock && origin->Fence)) return false;
                        for (u32 level = 0; level < path.Depth; ++level)
                            if (path.IsList(level) && ItemWidths[level] != origin->Indents[level]) return false;
                        return true;
                    }
                    bool OpensDeeper(const BlockOrigin& origin) const
                    {
                        u32 indent = 0;
                        for (u32 at = origin.Start; at < origin.TextStart && Contains(S(" \t>"), Source()[at]); ++at)
                            indent = Source()[at] == u'>' ? 0 : indent + (Source()[at] == u'\t' ? 4 : 1);
                        for (u32 level = origin.Path.Depth; level && origin.Path.IsList(level - 1); --level)
                            indent -= min(indent, (u32)origin.Indents[level - 1]);
                        return indent;
                    }
                    bool FollowsCopy(const Block& b) const { return CopiedOrigin != UINT32_MAX && CopiedOrigin + 1 == b.Origin; }
                    bool EndsOpen(u32 first, u32 last) const
                    {
                        const u32 following = Blocks[last].Origin + 1;
                        if (last + 1 < Count) return Blocks[last + 1].Origin == following && Blocks[last + 1].Path == From.Origins.Data[following].Path;
                        if (following < From.Origins.Count || Dropped.Count) return false;
                        return !first || FollowsCopy(Blocks[first]) || NextDefinition == From.Definitions.Count
                            || From.Definitions.Data[NextDefinition].Text.Start >= OriginOf(From, Blocks[first])->Start;
                    }

                    u32 CopyableBlocks(u32 index) const
                    {
                        const BlockOrigin* first = Excerpt ? nullptr : OriginOf(From, Blocks[index]);
                        if (!first || first->Follows) return 0;
                        if (!FollowsCopy(Blocks[index]) && Walk.Open.Depth > first->Path.Depth && OpensDeeper(*first)) return 0;
                        DocOps::ListWalk walk = Walk;
                        for (u32 i = index; i < Count; ++i)
                        {
                            const Block& b = Blocks[i];
                            const BlockOrigin* origin = OriginOf(From, b);
                            if (!origin || b.Origin != Blocks[index].Origin + i - index) return 0;
                            const bool holdsPlace = HoldsPlace(Blocks, Count, i, walk);
                            const Nesting path = walk.Enter(b);
                            if (path != origin->Path || b.Kind != origin->Kind || b.Level != origin->Level) return 0;
                            if (b.StartNumber != origin->Number || b.Parenthesis != origin->Parenthesis) return 0;
                            for (u32 level = 0; level < first->Path.Depth; ++level)
                                if (path.IsList(level) && ItemWidths[level] != origin->Indents[level]) return 0;
                            const bool unchanged = IsUnchanged(b, *origin);
                            const bool empty = DocOps::HasRichContent(b.Kind) && IsBlank(b.Content);
                            if (holdsPlace && (empty || !unchanged)) return 0;
                            if (!origin->Leads)
                            {
                                if (!unchanged && !IsPatchable(b, *origin)) return 0;
                                return origin->Open && !EndsOpen(index, i) ? 0 : i + 1 - index;
                            }
                            if (!unchanged) return 0;
                            walk.Leave(b, path, empty && !holdsPlace && b.Kind != NodeKind::TaskItem);
                        }
                        return 0;
                    }

                    InlineContext ContextFor(const Block& b) const { return { .Escaping = EscapingFor(From, b, Out->Arena, Excerpt), .Standalone = Excerpt }; }
                    void PatchCells(const Block& b, const BlockOrigin& origin)
                    {
                        const InlineContext context = ContextFor(b);
                        u32 at = origin.Start;
                        for (u32 i = 0; i < DocOps::CellCountOf(b); ++i)
                        {
                            const TextRange text = b.Table.Origins[i].Text;
                            if (KeepsCell(b, i)) continue;
                            Copy(at, text.Start);
                            SerializeRich(From, b.Table.Cells[i], NodeKind::Table, context, Out);
                            at = text.End;
                        }
                        Copy(at, origin.End);
                    }
                    void PatchText(const Block& b, const BlockOrigin& origin, const LinePrefix& prefix)
                    {
                        Copy(origin.Start, origin.TextStart);
                        if (b.Checked != origin.Checked)
                        {
                            u32 box = Out->Count - 1;
                            while (Out->Data[box] != u']') --box;
                            Out->Data[box - 1] = b.Checked ? u'x' : u' ';
                        }
                        InlineContext context = ContextFor(b);
                        context.Home = { origin.Start, origin.End };
                        SerializeContent(From, b, prefix, context, Out);
                        Copy(origin.TextEnd, origin.End);
                    }
                    void CopyBlock(const Block& b, const LinePrefix& prefix)
                    {
                        const BlockOrigin& origin = *OriginOf(From, b);
                        if (IsUnchanged(b, origin)) Copy(origin.Start, origin.End);
                        else if (b.Kind == NodeKind::Table) PatchCells(b, origin);
                        else PatchText(b, origin, prefix);
                    }

                    void Separate(u32 index, bool copied, const LinePrefix& prefix, bool empty)
                    {
                        const Block& b = Blocks[index];
                        const Nesting& path = prefix.Path;
                        const bool item = DocOps::IsListKind(b.Kind);
                        const bool afterItem = DocOps::IsListKind(Blocks[index - 1].Kind);
                        const bool nested = afterItem && path.SharedDepth(Walk.Open) == Walk.Open.Depth;
                        const BlockOrigin* origin = Excerpt ? nullptr : OriginOf(From, b);
                        if (origin && b.Origin && !origin->Follows)
                        {
                            const u32 start = From.Origins.Data[b.Origin - 1].End;
                            const bool adjacent = (copied || KeepsPlace(b, path)) && FollowsCopy(b);
                            if (adjacent || (path == origin->Path && OpensWithBlankLine(start, origin->Start) && !(nested && !PreviousHasText)))
                            {
                                Copy(start, origin->Start);
                                return;
                            }
                        }
                        const u32 number = copied ? b.StartNumber : b.Number;
                        const bool interrupts = item && !empty && (b.Kind != NodeKind::OrderedItem || number == 1);
                        const bool tight = nested ? !PreviousHasText || interrupts
                            : afterItem && item && path.OuterQuotes() == Walk.Open.OuterQuotes();
                        SArray_Push(Out, u'\n');
                        if (!tight) WriteSeparator(prefix, Walk.Open, item, Out);
                    }
                    void WriteBlocks()
                    {
                        bool keeps = false;
                        for (u32 i = 0; i < Count;)
                        {
                            const u32 copied = CopyableBlocks(i);
                            const u32 end = i + max(1u, copied);
                            for (const u32 first = i; i < end; ++i)
                            {
                                const Block& b = Blocks[i];
                                const bool item = DocOps::IsListKind(b.Kind);
                                const bool empty = DocOps::HasRichContent(b.Kind) && IsBlank(b.Content);
                                const bool holdsPlace = HoldsPlace(Blocks, Count, i, Walk);
                                const LinePrefix prefix = { Walk.Enter(b), ItemWidths };
                                if (i && i == first) Separate(i, copied, prefix, empty);
                                if (item) ItemWidths[prefix.Path.Depth] = copied ? OriginOf(From, b)->Indents[prefix.Path.Depth] : MarkerWidth(b);
                                if (!copied) SerializeBlock(From, b, prefix, holdsPlace, ContextFor(b), Out);
                                else if (i + 1 == end) CopyBlock(b, prefix);
                                PreviousHasText = holdsPlace || !empty || b.Kind == NodeKind::TaskItem;
                                Walk.Leave(b, prefix.Path, !PreviousHasText);
                                keeps = copied || KeepsPlace(b, prefix.Path);
                            }
                            CopiedOrigin = keeps ? Blocks[end - 1].Origin : UINT32_MAX;
                        }
                    }

                    void WriteLead()
                    {
                        const BlockOrigin& first = From.Origins.Data[0];
                        const bool blank = IsBlankSource(0, first.Start);
                        const bool leads = Blocks[0].Origin == 0;
                        if (!first.Start || (blank && !leads)) return;
                        Copy(0, first.Start);
                        const bool untyped = first.Kind == NodeKind::Paragraph && !first.Length;
                        if (blank || CopyableBlocks(0) || (leads && !untyped)) return;
                        const bool ended = *SArray_Last(Out) == u'\n';
                        const u32 line = Out->Count - 1 - (Out->Count > 1 && Out->Data[Out->Count - 2] == u'\r');
                        Repeat(Out, u'\n', !ended ? 2 : line && Out->Data[line - 1] != u'\n');
                    }
                    void WriteTail()
                    {
                        const BlockOrigin& last = From.Origins.Data[From.Origins.Count - 1];
                        DropDefinitions(last.End);
                        for (u32 i = 0; i < Dropped.Count; ++i)
                        {
                            if (Out->Count) Repeat(Out, u'\n', i ? 1 : 2);
                            const TextRange text = From.Definitions.Data[Dropped.Data[i]].Text;
                            Write(Out, Source() + text.Start, text.End - text.Start);
                        }
                        const bool follows = CopiedOrigin + 1 == From.Origins.Count || Dropped.Count;
                        if (!follows && !IsBlankSource(last.End, From.SourceLength) && !OpensWithBlankLine(last.End, From.SourceLength)) SArray_Push(Out, u'\n');
                        Copy(last.End, From.SourceLength);
                    }
                    void UseCrlf(u32 start)
                    {
                        u32 added = 0;
                        for (u32 i = start; i < Out->Count; ++i) added += Out->Data[i] == u'\n' && (i == start || Out->Data[i - 1] != u'\r');
                        if (!added) return;
                        const u32 count = Out->Count;
                        SArray_Reserve(Out, count + added);
                        Out->Count = count + added;
                        for (u32 from = count, to = Out->Count; from > start && from < to;)
                        {
                            const SChar c = Out->Data[--from];
                            Out->Data[--to] = c;
                            if (c == u'\n' && (from == start || Out->Data[from - 1] != u'\r')) Out->Data[--to] = u'\r';
                        }
                    }
                };

                void SerializeBlocks(const Doc& doc, const Block* blocks, u32 count, SArray<SChar>* out, bool excerpt = false)
                {
                    const SArenaTemp scratch = SArena_BeginScratch(out->Arena);
                    const u32 start = out->Count;
                    const bool tracked = !excerpt && doc.Origins.Count && count;
                    BlockWriter writer = { .From = doc, .Blocks = blocks, .Count = count, .Excerpt = excerpt, .Out = out, .Dropped = SArray_Make<u32>(scratch.Arena, 8) };
                    if (tracked) writer.WriteLead();
                    writer.WriteBlocks();
                    if (tracked)
                    {
                        writer.WriteTail();
                        bool blank = count == 1 && DocOps::IsEmptyParagraph(blocks[0]) && writer.CopiedOrigin == UINT32_MAX;
                        for (u32 i = start; i < out->Count && blank; ++i) blank = SChar_IsSpaceAscii(out->Data[i]);
                        if (blank) out->Count = start;
                        if (doc.CrlfEndings) writer.UseCrlf(start);
                    }
                    SArena_EndScratch(scratch);
                }
            }

            namespace Editing
            {
                bool BeginEdit(Doc* doc)
                {
                    if (!doc) return false;
                    if (!doc->Blocks.Count) Init(doc);
                    NormalizeSelection(doc);
                    return true;
                }
                void SetTyping(Doc* doc, TextStyle style)
                {
                    style.Marks &= ~(Mark::Image | Mark::Html);
                    doc->Typing = DocOps::NormalizeStyle(style);
                    doc->HasTypingMarks = true;
                }

                bool ReplaceBlock(Doc* doc, u32 index, const Block& b, Selection after) { return History::Commit(doc, index, 1, &b, 1, after); }
                bool CommitCell(Doc* doc, Pos at, const RichText& cell, u32 caret, bool coalescable = false)
                {
                    const Block updated = DocOps::WithCell(doc->DataArena, doc->Blocks.Data[at.Block], at, cell);
                    at.Offset = caret;
                    return History::Commit(doc, at.Block, 1, &updated, 1, History::Caret(at), coalescable);
                }
                template <typename Edit> bool EditBlocks(Doc* doc, const PosRange& range, Edit&& edit)
                {
                    const u32 first = range.Low.Block;
                    const u32 count = range.High.Block - first + 1;
                    const SArenaTemp scratch = SArena_BeginScratch(doc->DataArena);
                    Block* blocks = SArena_PushCopy(scratch.Arena, doc->Blocks.Data + first, count);
                    bool changed = false;
                    for (u32 i = 0; i < count; ++i)
                    {
                        if (!edit(&blocks[i], first + i)) continue;
                        ++blocks[i].ContentRevision;
                        changed = true;
                    }
                    if (changed) History::Commit(doc, first, count, blocks, count, doc->Sel);
                    SArena_EndScratch(scratch);
                    return changed;
                }
                bool InsertBlock(Doc* doc, Block b, u32 caretOffset)
                {
                    const u32 at = doc->Sel.Focus.Block;
                    b = DocOps::Beside(doc->Blocks.Data[at], b);
                    const bool replaces = DocOps::IsEmptyParagraph(doc->Blocks.Data[at]);
                    const u32 index = replaces ? at : at + 1;
                    return History::Commit(doc, index, replaces, &b, 1, History::Caret({ .Block = index, .Offset = caretOffset }));
                }
                bool InsertBesideAtomic(Doc* doc, const RichText& content)
                {
                    const Pos at = doc->Sel.Focus;
                    Block b = DocOps::Beside(doc->Blocks.Data[at.Block], DocOps::MakeEmptyBlock(doc));
                    b.Content = content;
                    const u32 index = at.Block + at.Offset;
                    return History::Commit(doc, index, 0, &b, 1, History::Caret({ .Block = index, .Offset = content.Length }));
                }

                bool DeleteSelection(Doc* doc)
                {
                    const PosRange range = SelectionBounds(*doc);
                    if (range.IsEmpty()) return false;
                    const Pos low = range.Low;
                    const Pos high = range.High;
                    const Block& first = doc->Blocks.Data[low.Block];
                    const Block& last = doc->Blocks.Data[high.Block];
                    SArena* arena = doc->DataArena;
                    if (low.Block == high.Block && !DocOps::IsAtomicKind(first.Kind))
                    {
                        RichText* cells = DocOps::CopyCells(arena, first);
                        DocOps::VisitCells(first, low.Block, range, [&](u32 cell, TextRange text)
                        {
                            cells[cell] = DocOps::SpliceRich(arena, cells[cell], text.Start, text.End);
                        });
                        return ReplaceBlock(doc, low.Block, DocOps::WithCells(first, cells), History::Caret(low));
                    }
                    const bool head = DocOps::HasRichContent(first.Kind);
                    const bool tail = DocOps::HasRichContent(last.Kind);
                    const bool keepsFirst = first.Kind == NodeKind::Table && low != DocOps::CellEdge(first, low.Block, 0, false);
                    const bool keepsLast = last.Kind == NodeKind::Table && high != DocOps::BlockEnd(last, high.Block);
                    if (keepsFirst || keepsLast)
                    {
                        const auto remaining = [&](const Block& b, u32 index)
                        {
                            RichText* cells = DocOps::CopyCells(arena, b);
                            DocOps::VisitCells(b, index, range, [&](u32 cell, TextRange text)
                            {
                                cells[cell] = DocOps::SpliceRich(arena, cells[cell], text.Start, text.End);
                            });
                            return DocOps::WithCells(b, cells);
                        };
                        Block kept[2] = {};
                        u32 count = 0;
                        const bool startsInFirst = keepsFirst || head;
                        if (startsInFirst) kept[count++] = remaining(first, low.Block);
                        if (keepsLast || tail) kept[count++] = remaining(last, high.Block);
                        const Pos caret = startsInFirst ? low : Pos{ .Block = low.Block };
                        return History::Commit(doc, low.Block, high.Block - low.Block + 1, kept, count, History::Caret(caret));
                    }
                    Block merged = head ? DocOps::Edited(first) : tail ? DocOps::Edited(last) : DocOps::Beside(first, DocOps::MakeEmptyBlock(doc));
                    if (head || tail)
                    {
                        const RichText before = head ? DocOps::SliceRich(arena, first.Content, 0, low.Offset) : RichText{};
                        const RichText after = tail ? DocOps::SliceRich(arena, last.Content, high.Offset, last.Content.Length) : RichText{};
                        merged.Content = DocOps::JoinContent(arena, merged.Kind, before, after);
                    }
                    const Pos caret = { .Block = low.Block, .Offset = head ? low.Offset : 0 };
                    return History::Commit(doc, low.Block, high.Block - low.Block + 1, &merged, 1, History::Caret(caret));
                }

                TextStyle StyleForTyping(const RichText& rich, u32 offset, SChar first)
                {
                    TextStyle style = DocOps::MarksAt(rich, offset, true);
                    const TextStyle next = DocOps::MarksAt(rich, offset, false);
                    if (first == u' ') style.Marks &= ~(Mark::Code | Mark::Link) | next.Marks;
                    if (style.ImageId != next.ImageId) style.Marks &= ~Mark::Image;
                    if (Codec::EndsTag(rich, offset)) style.Marks &= ~Mark::Html;
                    return style;
                }
                bool TypeText(Doc* doc, const SChar* text, u32 length)
                {
                    const bool typing = doc->HasTypingMarks;
                    TextStyle style = doc->Typing;
                    DeleteSelection(doc);
                    const Pos at = doc->Sel.Focus;
                    const Block& b = doc->Blocks.Data[at.Block];
                    if (DocOps::IsAtomicKind(b.Kind)) return InsertBesideAtomic(doc, DocOps::CopyRich(doc->DataArena, text, length));
                    const RichText& rich = DocOps::CellAt(b, at);
                    const TextStyle around = StyleForTyping(rich, at.Offset, text[0]);
                    if (!DocOps::HoldsMarks(b.Kind)) style = {};
                    else if (!typing || around.Marks & (Mark::Image | Mark::Html)) style = around;
                    const Span span = { 0, length, style };
                    const RichText typed = DocOps::SpliceRich(doc->DataArena, rich, at.Offset, at.Offset, { text, length, &span, 1 });
                    CommitCell(doc, at, typed, at.Offset + length, length == 1 && text[0] != u'\n');
                    if (typing) SetTyping(doc, style);
                    return true;
                }

                bool Outdent(Block* b, bool leavesQuotes)
                {
                    if (!b->Path.Depth) return false;
                    const u32 innermost = b->Path.Depth - 1u;
                    if (!leavesQuotes && !(DocOps::IsListKind(b->Kind) && b->Path.IsList(innermost))) return false;
                    b->Path = b->Path.Outer(innermost);
                    return true;
                }
                bool LiftBlock(Doc* doc, u32 index)
                {
                    Block b = DocOps::Edited(doc->Blocks.Data[index]);
                    const bool paragraph = b.Kind == NodeKind::Paragraph;
                    if (!Outdent(&b, paragraph))
                    {
                        if (paragraph) return false;
                        b.Kind = NodeKind::Paragraph;
                        b.Level = 0;
                        b.Info = {};
                    }
                    return ReplaceBlock(doc, index, b, History::Caret({ .Block = index }));
                }
                bool MergeWithNext(Doc* doc, u32 index)
                {
                    const Block& upper = doc->Blocks.Data[index];
                    const Block& lower = doc->Blocks.Data[index + 1];
                    const Selection seam = History::Caret(DocOps::BlockEndPos(*doc, index));
                    if (DocOps::IsAtomicKind(upper.Kind)) return History::Commit(doc, index, 1, nullptr, 0, History::Caret({ .Block = index }));
                    if (DocOps::IsAtomicKind(lower.Kind)) return History::Commit(doc, index + 1, 1, nullptr, 0, seam);
                    if (lower.Kind == NodeKind::Table) return false;
                    if (upper.Kind == NodeKind::Table)
                    {
                        doc->Sel = seam;
                        return true;
                    }
                    Block merged = DocOps::Edited(upper);
                    if (!upper.Content.Length && upper.Kind == lower.Kind && upper.Path == lower.Path) merged.Origin = lower.Origin;
                    merged.Content = DocOps::JoinContent(doc->DataArena, upper.Kind, upper.Content, lower.Content);
                    return History::Commit(doc, index, 2, &merged, 1, seam);
                }
                bool RemoveAtomic(Doc* doc, u32 index)
                {
                    if (doc->Blocks.Count == 1) return ReplaceBlock(doc, index, DocOps::MakeEmptyBlock(doc), {});
                    return History::Commit(doc, index, 1, nullptr, 0, History::Caret(index ? DocOps::BlockEndPos(*doc, index - 1) : Pos{}));
                }

                TextRange LinkRangeAt(const RichText& rich, u32 offset)
                {
                    for (u32 i = 0; i < rich.SpanCount;)
                    {
                        const Span& first = rich.Spans[i];
                        const auto continues = [&](const Span& s, u32 at) { return s.Start == at && s.Style.LinkId == first.Style.LinkId && s.Style.Marks & Mark::Link; };
                        TextRange link = { first.Start, first.End };
                        for (++i; i < rich.SpanCount && continues(rich.Spans[i], link.End); ++i) link.End = rich.Spans[i].End;
                        if (first.Style.Marks & Mark::Link && link.Start <= offset && offset <= link.End) return link;
                    }
                    return { offset, offset };
                }
                TextRange LinkRange(const RichText& rich, const PosRange& range)
                {
                    return range.IsEmpty() ? LinkRangeAt(rich, range.Low.Offset) : TextRange{ range.Low.Offset, range.High.Offset };
                }

                const Block* FocusTable(Doc* doc)
                {
                    if (!BeginEdit(doc)) return nullptr;
                    const Block& b = doc->Blocks.Data[doc->Sel.Focus.Block];
                    return b.Kind == NodeKind::Table ? &b : nullptr;
                }
                bool ReshapeTable(Doc* doc, Pos at, i32 rows, i32 columns)
                {
                    const Block& b = doc->Blocks.Data[at.Block];
                    if ((rows < 0 && b.Table.RowCount <= 2) || (columns < 0 && b.Table.ColumnCount <= 1))
                        return ReplaceBlock(doc, at.Block, DocOps::Beside(b, DocOps::MakeEmptyBlock(doc)), History::Caret({ .Block = at.Block }));

                    constexpr u32 c_added = UINT32_MAX;
                    const auto sourceOf = [](u32 index, u32 edge, i32 delta)
                    {
                        if (!delta || index < edge) return index;
                        if (delta < 0) return index + 1;
                        return index == edge ? c_added : index - 1;
                    };
                    Block next = DocOps::Edited(b);
                    next.Table.RowCount += rows;
                    next.Table.ColumnCount += columns;
                    RichText* cells = DocOps::EmptyCells(doc->DataArena, DocOps::CellCountOf(next));
                    for (u32 c = 0; c < next.Table.ColumnCount; ++c)
                    {
                        const u32 column = sourceOf(c, at.Col, columns);
                        next.Table.Aligns[c] = column == c_added ? Align::None : b.Table.Aligns[column];
                        for (u32 r = 0; r < next.Table.RowCount; ++r)
                        {
                            const u32 row = sourceOf(r, at.Row, rows);
                            if (row != c_added && column != c_added) cells[r * next.Table.ColumnCount + c] = b.Table.Cell(row, column);
                        }
                    }
                    next.Table.Cells = cells;
                    next.Table.Origins = nullptr;
                    const Pos caret = { at.Block, min(at.Row, next.Table.RowCount - 1), min(at.Col, next.Table.ColumnCount - 1), 0 };
                    return ReplaceBlock(doc, at.Block, next, History::Caret(caret));
                }

                Resource Inlined(Resource resource)
                {
                    resource.Label = {};
                    return resource;
                }
                u32 ImportSource(Doc* doc, const Doc& from)
                {
                    const u32 base = doc->Source.Count;
                    if (!from.Source.Count || (u64)base + from.Source.Count > CharOrigin::Offset) return UINT32_MAX;
                    Codec::Write(&doc->Source, from.Source.Data, from.Source.Count);
                    for (u32 i = 0; i < from.Inlines.Count; ++i)
                    {
                        InlineOrigin item = from.Inlines.Data[i];
                        if (item.Reference) continue;
                        item.Start += base;
                        item.End += base;
                        item.First += base;
                        item.Outer.LinkId = InternLink(doc, Inlined(ResourceOf(from, item.Outer.LinkId)));
                        SArray_Push(&doc->Inlines, item);
                    }
                    return base;
                }
                RichText ImportRich(Doc* doc, const Doc& from, const RichText& src, u32 base)
                {
                    const SArenaTemp scratch = SArena_BeginScratch(doc->DataArena);
                    Span* spans = src.SpanCount ? SArena_PushCopy(scratch.Arena, src.Spans, src.SpanCount) : nullptr;
                    for (u32 i = 0; i < src.SpanCount; ++i)
                    {
                        TextStyle& style = spans[i].Style;
                        style.LinkId = InternLink(doc, Inlined(ResourceOf(from, style.LinkId)));
                        if (style.Marks & Mark::Image) style.ImageId = AddResource(doc, Inlined(ResourceOf(from, style.ImageId)));
                    }
                    u32* origins = src.Origins && base != UINT32_MAX ? SArena_PushCopy(scratch.Arena, src.Origins, src.Length) : nullptr;
                    for (u32 i = 0; origins && i < src.Length; ++i)
                        if (origins[i] != CharOrigin::None) origins[i] += base;
                    const RichText out = DocOps::CopyRich(doc->DataArena, src.Text, src.Length, spans, src.SpanCount, origins);
                    SArena_EndScratch(scratch);
                    return out;
                }
                Block ImportBlock(Doc* doc, const Doc& from, const Block& src, u32 base)
                {
                    Block out = DocOps::CloneBlock(doc->DataArena, src);
                    out.Id = doc->NextBlockId++;
                    out.Origin = UINT32_MAX;
                    out.Image.Label = {};
                    out.Table.Origins = nullptr;
                    if (DocOps::IsAtomicKind(src.Kind)) return out;
                    RichText* cells = DocOps::CopyCells(doc->DataArena, src);
                    for (u32 i = 0; i < DocOps::CellCountOf(src); ++i) cells[i] = ImportRich(doc, from, cells[i], base);
                    return DocOps::WithCells(out, cells);
                }
                bool PasteVerbatim(Doc* doc, const SChar* text, u32 length)
                {
                    const SArenaTemp scratch = SArena_BeginScratch(doc->DataArena);
                    SArray<SChar> code = SArray_Make<SChar>(scratch.Arena, length);
                    for (u32 i = 0; i < length; ++i)
                    {
                        if (text[i] != u'\r') SArray_Push(&code, text[i]);
                        else if (i + 1 == length || text[i + 1] != u'\n') SArray_Push(&code, u'\n');
                    }
                    const bool changed = InsertText(doc, code.Data, code.Count, false);
                    SArena_EndScratch(scratch);
                    return changed;
                }
                bool PasteLine(Doc* doc, const SChar* text, u32 length)
                {
                    u32 start = 0;
                    u32 end = length;
                    while (start < end && SChar_IsSpaceAscii(text[start])) ++start;
                    while (end > start && SChar_IsSpaceAscii(text[end - 1])) --end;
                    if (start == end) return InsertText(doc, text, length, false);

                    Doc pasted = { .Fragment = true };
                    Parse(&pasted, text + start, end - start);
                    const Block& line = pasted.Blocks.Data[0];
                    const bool plain = !pasted.Definitions.Count && pasted.Blocks.Count == 1 && line.Kind == NodeKind::Paragraph && !line.Path.Depth;
                    if (plain) DeleteSelection(doc);
                    const Pos at = doc->Sel.Focus;
                    const Block& b = doc->Blocks.Data[at.Block];
                    const bool styled = plain && DocOps::HasRichContent(b.Kind) && !(StyleForTyping(b.Content, at.Offset, text[0]).Marks & (Mark::Image | Mark::Html));
                    if (styled)
                    {
                        SArena* arena = doc->DataArena;
                        RichText insert = ImportRich(doc, pasted, line.Content, ImportSource(doc, pasted));
                        insert = DocOps::SpliceRich(arena, insert, 0, 0, { text, start });
                        insert = DocOps::SpliceRich(arena, insert, insert.Length, insert.Length, { text + end, length - end });
                        const RichText joined = DocOps::SpliceRich(arena, b.Content, at.Offset, at.Offset, insert);
                        CommitCell(doc, at, joined, at.Offset + insert.Length);
                    }
                    Release(&pasted);
                    return styled || InsertText(doc, text, length, false);
                }
                bool PasteBlocks(Doc* doc, const SChar* text, u32 length)
                {
                    Doc pasted = { .Fragment = true };
                    Parse(&pasted, text, length);
                    DeleteSelection(doc);
                    const Pos at = doc->Sel.Focus;
                    const Block current = doc->Blocks.Data[at.Block];
                    const bool splits = DocOps::HasRichContent(current.Kind);
                    SArena* arena = doc->DataArena;
                    const SArenaTemp scratch = SArena_BeginScratch(arena);
                    SArray<Block> blocks = SArray_Make<Block>(scratch.Arena, pasted.Blocks.Count + 2);
                    const u32 base = ImportSource(doc, pasted);
                    RichText tail = {};
                    u32 next = 0;
                    if (splits)
                    {
                        Block head = DocOps::Edited(current);
                        head.Content = DocOps::SliceRich(arena, current.Content, 0, at.Offset);
                        tail = DocOps::SliceRich(arena, current.Content, at.Offset, current.Content.Length);
                        if (pasted.Blocks.Data[0].Kind == NodeKind::Paragraph)
                        {
                            const RichText first = ImportRich(doc, pasted, pasted.Blocks.Data[next++].Content, base);
                            head.Content = DocOps::JoinContent(arena, head.Kind, head.Content, first);
                        }
                        if (next || head.Content.Length) SArray_Push(&blocks, head);
                    }
                    for (; next < pasted.Blocks.Count; ++next) SArray_Push(&blocks, ImportBlock(doc, pasted, pasted.Blocks.Data[next], base));

                    const u32 index = splits ? at.Block : at.Block + 1;
                    Block* last = SArray_Last(&blocks);
                    const Pos caret = DocOps::BlockEnd(*last, index + blocks.Count - 1);
                    if (tail.Length && DocOps::HasRichContent(last->Kind) && DocOps::HoldsMarks(last->Kind))
                        last->Content = DocOps::JoinContent(arena, last->Kind, last->Content, tail);
                    else if (tail.Length)
                    {
                        Block rest = DocOps::Beside(current, DocOps::MakeEmptyBlock(doc));
                        rest.Content = tail;
                        if (!at.Offset && rest.Kind == current.Kind && blocks.Data[0].Origin == UINT32_MAX) DocOps::TakeOrigin(&rest, current);
                        SArray_Push(&blocks, rest);
                    }
                    History::Commit(doc, index, splits, blocks.Data, blocks.Count, History::Caret(caret));
                    SArena_EndScratch(scratch);
                    Release(&pasted);
                    return true;
                }
            }

            namespace InputRules
            {
                bool IsTrigger(SChar c) { return Contains(S(" *~`"), c); }

                bool ReadTaskBox(const SChar* text, u32 length, Block* next)
                {
                    if (length != 3 || text[0] != u'[' || text[2] != u']' || (text[1] != u' ' && SChar_ToLowerAscii(text[1]) != u'x')) return false;
                    next->Kind = NodeKind::TaskItem;
                    next->Checked = text[1] != u' ';
                    return true;
                }
                bool ReadNumber(const SChar* text, u32 length, Block* next)
                {
                    constexpr u32 c_maxNumber = 999999;
                    const SChar end = text[length - 1];
                    if (length < 2 || (end != u'.' && end != u')')) return false;
                    u32 number = 0;
                    for (u32 i = 0; i + 1 < length; ++i)
                    {
                        if (!SChar_IsDigitAscii(text[i])) return false;
                        number = min(c_maxNumber, number * 10 + (u32)(text[i] - u'0'));
                    }
                    next->Kind = NodeKind::OrderedItem;
                    next->StartNumber = max(1u, number);
                    next->Parenthesis = end == u')';
                    return true;
                }
                bool ReadBlockPrefix(SArena* arena, const SChar* text, u32 length, Block* next)
                {
                    if (!length) return false;
                    if (next->Kind == NodeKind::BulletItem) return ReadTaskBox(text, length, next);
                    if (next->Kind != NodeKind::Paragraph) return false;
                    const u32 run = RunLength(text, 0, length);
                    switch (text[0])
                    {
                    case u'#':
                        if (run != length || run > 6) return false;
                        next->Kind = NodeKind::Heading;
                        next->Level = (u8)run;
                        return true;
                    case u'`':
                        if (run < 3 || LanguageLength(text + run, length - run) != length - run) return false;
                        next->Kind = NodeKind::CodeBlock;
                        next->Info = DocOps::CopyView(arena, text + run, length - run);
                        return true;
                    case u'>':
                        if (length != 1 || next->Path.Depth >= MaxDepth) return false;
                        next->Path.Push(false);
                        return true;
                    case u'-':
                    case u'*':
                    case u'+':
                        if (length > 2) return text[0] == u'-' && text[1] == u' ' && ReadTaskBox(text + 2, length - 2, next);
                        if (length != 1) return false;
                        next->Kind = NodeKind::BulletItem;
                        return true;
                    default: return ReadNumber(text, length, next);
                    }
                }

                bool IsRuleText(const Block& b)
                {
                    const RichText& c = b.Content;
                    return b.Kind == NodeKind::Paragraph && c.Length >= 3 && c.Length <= 4 && Contains(S("-*_"), c.Text[0])
                        && RunLength(c.Text, 0, 3) == 3 && (c.Length == 3 || c.Text[3] == u' ');
                }
                bool CommitRule(Doc* doc, u32 index, bool replaces)
                {
                    const Block& b = doc->Blocks.Data[doc->Sel.Focus.Block];
                    const Block pair[] = { DocOps::Beside(b, DocOps::MakeEmptyBlock(doc, NodeKind::Rule)), DocOps::Beside(b, DocOps::MakeEmptyBlock(doc)) };
                    return History::Commit(doc, index, replaces, pair, 2, History::Caret({ .Block = index + 1 }));
                }

                bool TryBlockRule(Doc* doc)
                {
                    const Pos at = doc->Sel.Focus;
                    const Block& b = doc->Blocks.Data[at.Block];
                    if (!DocOps::HasRichContent(b.Kind) || at.Offset < 2 || b.Content.Text[at.Offset - 1] != u' ') return false;
                    if (at.Offset == 4 && b.Content.Length == 4 && IsRuleText(b)) return CommitRule(doc, at.Block, true);
                    Block next = DocOps::Edited(b);
                    if (!ReadBlockPrefix(doc->DataArena, b.Content.Text, at.Offset - 1, &next)) return false;
                    next.Content = DocOps::SliceRich(doc->DataArena, b.Content, at.Offset, b.Content.Length);
                    if (!DocOps::HoldsMarks(next.Kind)) next.Content = DocOps::WithoutMarks(next.Content);
                    return Editing::ReplaceBlock(doc, at.Block, next, History::Caret({ .Block = at.Block }));
                }
                bool TryInlineRule(Doc* doc)
                {
                    const Pos at = doc->Sel.Focus;
                    const Block& b = doc->Blocks.Data[at.Block];
                    if (!DocOps::HoldsMarks(b.Kind) || at.Offset < 3) return false;
                    const RichText& rich = DocOps::CellAt(b, at);
                    const TextStyle style = DocOps::MarksAt(rich, at.Offset, true);
                    if (style.Marks & (Mark::Code | Mark::Image | Mark::Html)) return false;
                    const SChar ch = rich.Text[at.Offset - 1];
                    const bool twice = rich.Text[at.Offset - 2] == ch;
                    const u8 mark = ch == u'`' ? Mark::Code : ch == u'*' ? (twice ? Mark::Bold : Mark::Italic) : ch == u'~' && twice ? Mark::Strike : Mark::None;
                    if (!mark) return false;
                    const u32 size = mark == Mark::Bold || mark == Mark::Strike ? 2 : 1;
                    const u32 close = at.Offset - size;
                    if (!close || rich.Text[close - 1] == u' ' || rich.Text[close - 1] == ch) return false;
                    const auto opensAt = [&](u32 i)
                    {
                        if (i + size >= close || rich.Text[i] != ch || rich.Text[i + size - 1] != ch) return false;
                        return rich.Text[i + size] != ch && rich.Text[i + size] != u' ' && (size == 2 || !i || rich.Text[i - 1] != ch);
                    };
                    u32 open = close;
                    while (open && !opensAt(open - 1)) --open;
                    if (!open--) return false;
                    SArena* arena = doc->DataArena;
                    const RichText inner = DocOps::SliceRich(arena, rich, open + size, close);
                    const RichText marked = DocOps::ApplyMarkRange(arena, inner, 0, inner.Length, mark, true);
                    Editing::CommitCell(doc, at, DocOps::SpliceRich(arena, rich, open, at.Offset, marked), open + inner.Length);
                    Editing::SetTyping(doc, { (u8)(style.Marks & ~mark), style.LinkId });
                    return true;
                }
            }
        }

        void Init(Doc* doc)
        {
            if (!doc) return;
            DocOps::EnsureArenas(doc);
            if (!doc->Blocks.Count) SArray_Push(&doc->Blocks, DocOps::MakeEmptyBlock(doc));
            doc->Sel = {};
        }

        void Release(Doc* doc)
        {
            if (!doc) return;
            SArena_Release(doc->DataArena);
            SArena_Release(doc->LayoutArena);
            SArray_ReleaseOwned(&doc->Blocks);
            SArray_ReleaseOwned(&doc->Resources);
            SArray_ReleaseOwned(&doc->UndoStack);
            SArray_ReleaseOwned(&doc->Layouts);
            SArray_ReleaseOwned(&doc->Source);
            SArray_ReleaseOwned(&doc->Origins);
            SArray_ReleaseOwned(&doc->Inlines);
            SArray_ReleaseOwned(&doc->Definitions);
            SString_Release(doc->CachedMarkdown);
            *doc = {};
        }

        static void Clear(Doc* doc)
        {
            DocOps::EnsureArenas(doc);
            SArena_Reset(doc->DataArena);
            SArena_Reset(doc->LayoutArena);
            SArray_Clear(&doc->Blocks);
            SArray_Clear(&doc->Resources);
            SArray_Clear(&doc->Layouts);
            SArray_Clear(&doc->UndoStack);
            SArray_Clear(&doc->Source);
            SArray_Clear(&doc->Origins);
            SArray_Clear(&doc->Inlines);
            SArray_Clear(&doc->Definitions);
            doc->SourceLength = 0;
            doc->FrontMatterEnd = 0;
            doc->CrlfEndings = false;
            doc->UndoPos = 0;
            doc->LiveDataBytes = 0;
            doc->LiveLayoutBytes = 0;
            doc->TotalHeight = 0.0f;
            doc->NextBlockId = 1;
            doc->LayoutRevision = UINT64_MAX;
            doc->LayoutDirtyFrom = UINT32_MAX;
            doc->LayoutDirtyTo = 0;
            doc->LayoutVisTop = 0.0f;
            doc->LayoutVisBottom = -1.0f;
            doc->Sel = {};
            doc->HasTypingMarks = false;
            ++doc->Revision;
        }

        static u32 AddResource(Doc* doc, const Resource& resource)
        {
            SArray_Push(&doc->Resources, DocOps::CopyResource(doc->DataArena, resource));
            return doc->Resources.Count - 1;
        }

        static u32 InternLink(Doc* doc, const Resource& link)
        {
            const auto same = [](TextView a, TextView b) { return SStr_EqualsCounted(a.Data, a.Length, b.Data, b.Length); };
            if (!link.Url.Length && !link.Title.Length) return UINT32_MAX;
            for (u32 i = 0; i < doc->Resources.Count; ++i)
            {
                const Resource& known = doc->Resources.Data[i];
                if (same(known.Url, link.Url) && same(known.Title, link.Title) && same(known.Label, link.Label)) return i;
            }
            return AddResource(doc, link);
        }

        static const Resource& ResourceOf(const Doc& doc, u32 id)
        {
            static constexpr Resource c_none = {};
            return id < doc.Resources.Count ? doc.Resources.Data[id] : c_none;
        }

        const SChar* UrlOf(const Doc& doc, u32 linkId) { return ResourceOf(doc, linkId).Url.Data; }

        static void StoreMarkdown(Doc* doc, const SChar* text, u32 length)
        {
            doc->CachedMarkdownRevision = doc->Revision;
            SString& cached = doc->CachedMarkdown;
            if (!cached.Data) cached = SString_MakeGrowable(max(64u, length + length / 16));
            const SChar* base = cached.Data->Base;
            const u32 count = cached.Data->Length;
            if (length && text >= base && text + length <= base + count)
            {
                const u32 start = (u32)(text - base);
                SString_RemoveRange(cached, start + length, count);
                SString_RemoveRange(cached, 0, start);
                return;
            }
            SString_Clear(cached);
            if (length) SString_InsertRange(cached, 0, text, length);
        }

        static u32 FrontMatterLength(const SChar* text, u32 length)
        {
            const auto lineEnd = [&](u32 at)
            {
                while (at < length && text[at] != u'\n') ++at;
                return at;
            };
            const auto isFence = [&](u32 start, u32 end, SChar mark)
            {
                while (end > start && IsBlank(text[end - 1])) --end;
                return end == start + 3 && text[start] == mark && RunLength(text, start, end) == 3;
            };
            const auto isKey = [&](u32 start, u32 end)
            {
                u32 colon = start;
                while (colon < end && text[colon] != u':' && !IsBlank(text[colon])) ++colon;
                return colon > start && colon < end && text[colon] == u':' && (colon + 1 == end || IsBlank(text[colon + 1]));
            };
            u32 end = lineEnd(0);
            if (!isFence(0, end, u'-')) return 0;
            bool keyed = false;
            for (u32 start = end + 1; start < length; start = end + 1)
            {
                end = lineEnd(start);
                if (isFence(start, end, u'-') || isFence(start, end, u'.')) return keyed ? min(length, end + 1) : 0;
                if (keyed || text[start] == u'#') continue;
                if (!isKey(start, end)) return 0;
                keyed = true;
            }
            return 0;
        }

        static void TrackSource(Doc* doc, const SChar* text, u32 length)
        {
            if (!length || length > CharOrigin::Offset) return;
            Codec::Write(&doc->Source, text, length);
            doc->SourceLength = length;
            u32 breaks = 0;
            u32 returns = 0;
            for (u32 i = 0; i < length; ++i)
            {
                if (text[i] != u'\n') continue;
                ++breaks;
                returns += i && text[i - 1] == u'\r';
            }
            doc->CrlfEndings = breaks && breaks == returns;
        }

        static Block MakeUntypedBlock(Doc* doc)
        {
            Block b = DocOps::MakeEmptyBlock(doc);
            if (!doc->Source.Count) return b;
            u32 start = doc->SourceLength;
            while (start > doc->FrontMatterEnd && IsBlank(doc->Source.Data[start - 1])) --start;
            if (start && doc->Source.Data[start - 1] != u'\n') start = doc->SourceLength;
            b.Origin = doc->Origins.Count;
            SArray_Push(&doc->Origins, { .Start = start, .TextStart = start, .TextEnd = start, .End = doc->SourceLength });
            return b;
        }

        void Parse(Doc* doc, const SChar* markdown, u32 length)
        {
            if (!doc) return;
            Clear(doc);
            TrackSource(doc, markdown, length);
            if (!doc->Fragment) doc->FrontMatterEnd = FrontMatterLength(markdown, length);
            if (length > doc->FrontMatterEnd) Codec::ParseBlocks(doc, markdown + doc->FrontMatterEnd, length - doc->FrontMatterEnd);
            if (!doc->Blocks.Count) SArray_Push(&doc->Blocks, MakeUntypedBlock(doc));
            StoreMarkdown(doc, markdown, length);
        }

        void Append(Doc* doc, const SChar* text, u32 length)
        {
            if (!doc || !length) return;
            u32 before = 0;
            CachedMarkdown(doc, &before);
            SString_InsertRange(doc->CachedMarkdown, before, text, length);
            Parse(doc, doc->CachedMarkdown.Data->Base, before + length);
        }

        SString Serialize(const Doc& doc, SArena* arena)
        {
            const SArenaTemp scratch = SArena_BeginScratch(arena);
            SArray<SChar> out = SArray_Make<SChar>(scratch.Arena, 256);
            Codec::SerializeBlocks(doc, doc.Blocks.Data, doc.Blocks.Count, &out);
            const SString result = SString_Make(arena, out.Count + 1, out.Data, out.Count);
            SArena_EndScratch(scratch);
            return result;
        }

        const SChar* CachedMarkdown(Doc* doc, u32* outLength)
        {
            if (doc && doc->CachedMarkdownRevision != doc->Revision)
            {
                const SArenaTemp scratch = SArena_BeginScratch();
                SArray<SChar> out = SArray_Make<SChar>(scratch.Arena, max(doc->SourceLength, VisibleLength(*doc)) * 5 / 4 + doc->Blocks.Count * 8 + 64);
                Codec::SerializeBlocks(*doc, doc->Blocks.Data, doc->Blocks.Count, &out);
                StoreMarkdown(doc, out.Data, out.Count);
                SArena_EndScratch(scratch);
            }
            if (outLength) *outLength = doc ? doc->CachedMarkdown.Data->Length : 0;
            return doc ? doc->CachedMarkdown.Data->Base : S("");
        }

        static SString WritePlainText(const Doc& doc, const PosRange& range, SArena* arena)
        {
            const SArenaTemp scratch = SArena_BeginScratch(arena);
            SArray<SChar> out = SArray_Make<SChar>(scratch.Arena, 256);
            for (u32 i = range.Low.Block; i <= range.High.Block && i < doc.Blocks.Count; ++i)
            {
                const Block& b = doc.Blocks.Data[i];
                if (i > range.Low.Block) SArray_Push(&out, u'\n');
                if (b.Kind == NodeKind::Image) Codec::Write(&out, b.ImageAlt);
                bool any = false;
                DocOps::VisitCells(b, i, range, [&](u32 cell, TextRange text)
                {
                    if (any) SArray_Push(&out, cell % b.Table.ColumnCount ? u'\t' : u'\n');
                    any = true;
                    Codec::Write(&out, DocOps::CellsOf(b)[cell].Text + text.Start, text.End - text.Start);
                });
            }
            const SString result = SString_Make(arena, out.Count + 1, out.Data, out.Count);
            SArena_EndScratch(scratch);
            return result;
        }

        SString PlainText(const Doc& doc, SArena* arena)
        {
            return WritePlainText(doc, { {}, DocOps::DocumentEdge(doc, true) }, arena);
        }

        SString SelectedPlainText(const Doc& doc, SArena* arena)
        {
            return doc.Sel.IsEmpty() ? SString_MakeEmpty(arena, 1) : WritePlainText(doc, SelectionBounds(doc), arena);
        }

        SString SelectedMarkdown(const Doc& doc, SArena* arena)
        {
            const PosRange range = SelectionBounds(doc);
            if (range.IsEmpty()) return SString_MakeEmpty(arena, 1);
            const Pos low = range.Low;
            const Pos high = range.High;
            const Block& first = doc.Blocks.Data[low.Block];
            const u32 count = high.Block - low.Block + 1;
            const bool whole = first.Kind != NodeKind::Table && !low.Offset && high == DocOps::BlockEndPos(doc, low.Block);

            const SArenaTemp scratch = SArena_BeginScratch(arena);
            SArray<SChar> out = SArray_Make<SChar>(scratch.Arena, 128);
            if (SameCell(low, high) && !DocOps::IsAtomicKind(first.Kind) && !whole)
            {
                const RichText slice = DocOps::SliceRich(arena, DocOps::CellAt(first, low), low.Offset, high.Offset);
                const Block copied = { .Content = slice };
                if (DocOps::HoldsMarks(first.Kind))
                    Codec::SerializeRich(doc, slice, NodeKind::Paragraph, { .Escaping = Codec::EscapingFor(doc, copied, arena, true), .Standalone = true }, &out);
                else Codec::Write(&out, slice.Text, slice.Length);
            }
            else
            {
                Block* blocks = SArena_PushCopy(arena, &first, count);
                Block& last = blocks[count - 1];
                if (DocOps::HasRichContent(last.Kind)) last.Content = DocOps::SliceRich(arena, last.Content, 0, high.Offset);
                if (DocOps::HasRichContent(first.Kind)) blocks->Content = DocOps::SliceRich(arena, blocks->Content, low.Offset, blocks->Content.Length);
                for (u32 i = 0; i < count; ++i)
                {
                    blocks[i].Origin = UINT32_MAX;
                    blocks[i].EscapingRevision = 0;
                }
                Codec::SerializeBlocks(doc, blocks, count, &out, true);
            }
            const SString result = SString_Make(arena, out.Count + 1, out.Data, out.Count);
            SArena_EndScratch(scratch);
            return result;
        }

        u32 VisibleLength(const Doc& doc)
        {
            u32 length = doc.Blocks.Count ? doc.Blocks.Count - 1 : 0;
            for (u32 i = 0; i < doc.Blocks.Count; ++i) length += DocOps::TextLengthOf(doc.Blocks.Data[i]);
            return length;
        }

        u32 PosToOffset(const Doc& doc, Pos pos)
        {
            if (!doc.Blocks.Count) return 0;
            pos = ClampPos(doc, pos);
            u32 offset = 0;
            for (u32 i = 0; i < pos.Block; ++i) offset += DocOps::TextLengthOf(doc.Blocks.Data[i]) + 1;
            const Block& b = doc.Blocks.Data[pos.Block];
            if (DocOps::IsAtomicKind(b.Kind)) return offset + (pos.Offset ? DocOps::TextLengthOf(b) : 0);
            for (u32 i = 0; i < DocOps::CellIndex(b, pos); ++i) offset += DocOps::CellsOf(b)[i].Length + 1;
            return offset + pos.Offset;
        }

        Pos OffsetToPos(const Doc& doc, u32 offset)
        {
            for (u32 i = 0; i < doc.Blocks.Count; ++i)
            {
                const Block& b = doc.Blocks.Data[i];
                const u32 length = DocOps::TextLengthOf(b);
                if (offset > length && i + 1 < doc.Blocks.Count)
                {
                    offset -= length + 1;
                    continue;
                }
                offset = min(offset, length);
                if (DocOps::IsAtomicKind(b.Kind)) return { .Block = i, .Offset = offset ? 1u : 0u };
                u32 cell = 0;
                while (offset > DocOps::CellsOf(b)[cell].Length) offset -= DocOps::CellsOf(b)[cell++].Length + 1;
                Pos pos = DocOps::CellEdge(b, i, cell, false);
                pos.Offset = offset;
                return pos;
            }
            return {};
        }

        static Pos ClampPos(const Doc& doc, Pos pos)
        {
            if (!doc.Blocks.Count) return {};
            pos.Block = min(pos.Block, doc.Blocks.Count - 1);
            const Block& b = doc.Blocks.Data[pos.Block];
            const bool table = b.Kind == NodeKind::Table;
            pos.Row = table ? min(pos.Row, b.Table.RowCount - 1) : 0;
            pos.Col = table ? min(pos.Col, b.Table.ColumnCount - 1) : 0;
            pos.Offset = min(pos.Offset, DocOps::IsAtomicKind(b.Kind) ? 1u : DocOps::CellAt(b, pos).Length);
            return pos;
        }

        static void NormalizeSelection(Doc* doc)
        {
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
            const PosRange range = SelectionBounds(doc);
            const Pos focus = ClampPos(doc, doc.Sel.Focus);
            const Block& b = doc.Blocks.Data[focus.Block];
            info.Block = b.Kind;
            info.HeadingLevel = b.Kind == NodeKind::Heading ? b.Level : 0;
            info.QuoteDepth = (u8)b.Path.QuoteDepth();
            info.ListDepth = DocOps::IsListKind(b.Kind) ? (u8)b.Path.ListDepth() : 0;
            info.TaskChecked = b.Kind == NodeKind::TaskItem && b.Checked;
            info.InTable = b.Kind == NodeKind::Table;

            TextStyle style = {};
            if (range.IsEmpty() && doc.HasTypingMarks) style = doc.Typing;
            else if (DocOps::HoldsMarks(b.Kind) && !range.IsEmpty() && SameCell(range.Low, range.High))
            {
                const RichText& rich = DocOps::CellAt(b, focus);
                constexpr u8 c_marks[] = { Mark::Bold, Mark::Italic, Mark::Strike, Mark::Code, Mark::Link };
                for (u8 mark : c_marks)
                    if (DocOps::HasMarkEverywhere(rich, range.Low.Offset, range.High.Offset, mark)) style.Marks |= mark;
                if (style.Marks & Mark::Link) style.LinkId = DocOps::MarksAt(rich, range.Low.Offset, false).LinkId;
            }
            else if (DocOps::HoldsMarks(b.Kind)) style = DocOps::MarksAt(DocOps::CellAt(b, focus), focus.Offset, true);
            info.Marks = style.Marks;
            info.LinkId = style.LinkId;
            return info;
        }

        bool InsertText(Doc* doc, const SChar* text, u32 length, bool applyInputRules)
        {
            if (!text || !length || !Editing::BeginEdit(doc)) return false;
            if (!applyInputRules) return Editing::TypeText(doc, text, length);
            for (u32 start = 0, end = 0; start < length; start = end)
            {
                while (end < length && !InputRules::IsTrigger(text[end])) ++end;
                end = min(end + 1, length);
                Editing::TypeText(doc, text + start, end - start);
                if (!InputRules::TryBlockRule(doc)) InputRules::TryInlineRule(doc);
            }
            return true;
        }

        bool InsertNewline(Doc* doc, bool shift)
        {
            if (!Editing::BeginEdit(doc)) return false;
            Editing::DeleteSelection(doc);
            const Pos at = doc->Sel.Focus;
            const Block& b = doc->Blocks.Data[at.Block];
            SArena* arena = doc->DataArena;
            if (DocOps::IsAtomicKind(b.Kind)) return Editing::InsertBesideAtomic(doc, {});
            if (shift || DocOps::IsVerbatim(b.Kind))
                return Editing::CommitCell(doc, at, DocOps::SpliceRich(arena, DocOps::CellAt(b, at), at.Offset, at.Offset, { S("\n"), 1 }), at.Offset + 1);
            if (b.Kind == NodeKind::Table)
            {
                if (at.Row + 1 == b.Table.RowCount) return InsertTableRow(doc, true);
                doc->Sel = History::Caret(ClampPos(*doc, { at.Block, at.Row + 1, at.Col, at.Offset }));
                doc->HasTypingMarks = false;
                return true;
            }
            if (InputRules::IsRuleText(b)) return InputRules::CommitRule(doc, at.Block, true);
            if (b.Content.Text[0] == u'`')
            {
                Block code = DocOps::Edited(b);
                code.Content = {};
                if (InputRules::ReadBlockPrefix(arena, b.Content.Text, b.Content.Length, &code))
                    return Editing::ReplaceBlock(doc, at.Block, code, History::Caret({ .Block = at.Block }));
            }
            if (!b.Content.Length && Editing::LiftBlock(doc, at.Block)) return true;

            Block pair[] = { DocOps::Edited(b), DocOps::Beside(b, DocOps::MakeEmptyBlock(doc)) };
            if (DocOps::IsListKind(b.Kind))
            {
                pair[1].Kind = b.Kind;
                pair[1].Path = b.Path;
                pair[1].Parenthesis = b.Parenthesis;
                pair[1].Bullet = b.Bullet;
                pair[1].StartNumber = b.Number + 1;
            }
            if (!at.Offset && b.Content.Length && pair[1].Kind == b.Kind)
            {
                DocOps::TakeOrigin(&pair[1], b);
                pair[0].Origin = UINT32_MAX;
                pair[1].StartNumber = b.StartNumber;
            }
            pair[0].Content = DocOps::SliceRich(arena, b.Content, 0, at.Offset);
            pair[1].Content = DocOps::SliceRich(arena, b.Content, at.Offset, b.Content.Length);
            return History::Commit(doc, at.Block, 1, pair, 2, History::Caret({ .Block = at.Block + 1 }));
        }

        bool Delete(Doc* doc, bool forward, Input::Unit unit, const Typography* type)
        {
            if (!Editing::BeginEdit(doc)) return false;
            if (Editing::DeleteSelection(doc)) return true;
            const Pos at = doc->Sel.Focus;
            const Block& b = doc->Blocks.Data[at.Block];
            if (DocOps::IsAtomicKind(b.Kind)) return Editing::RemoveAtomic(doc, at.Block);
            const RichText& rich = DocOps::CellAt(b, at);
            if (at.Offset == (forward ? rich.Length : 0))
            {
                if (b.Kind == NodeKind::Table) return false;
                if (forward) return at.Block + 1 < doc->Blocks.Count && Editing::MergeWithNext(doc, at.Block);
                return Editing::LiftBlock(doc, at.Block) || (at.Block && Editing::MergeWithNext(doc, at.Block - 1));
            }
            const u32 to = StepOffset(doc, at, unit, forward, type);
            const u32 low = min(at.Offset, to);
            const u32 high = max(at.Offset, to);
            return low < high && Editing::CommitCell(doc, at, DocOps::SpliceRich(doc->DataArena, rich, low, high), low);
        }

        bool HandleTab(Doc* doc, bool shift)
        {
            if (!Editing::BeginEdit(doc)) return false;
            const Pos at = doc->Sel.Focus;
            const Block& b = doc->Blocks.Data[at.Block];
            if (DocOps::IsListKind(b.Kind)) return Indent(doc, !shift);
            if (DocOps::IsVerbatim(b.Kind)) return !shift && InsertText(doc, S("  "), 2, false);
            if (b.Kind != NodeKind::Table) return false;

            const u32 cell = DocOps::CellIndex(b, at);
            if (shift && !cell) return true;
            const u32 next = shift ? cell - 1 : cell + 1;
            if (next == DocOps::CellCountOf(b)) return Editing::ReshapeTable(doc, { .Block = at.Block, .Row = at.Row + 1 }, 1, 0);
            doc->Sel = { DocOps::CellEdge(b, at.Block, next, false), DocOps::CellEdge(b, at.Block, next, true) };
            doc->HasTypingMarks = false;
            return true;
        }

        bool ToggleMark(Doc* doc, u8 mark)
        {
            if (!mark || !Editing::BeginEdit(doc)) return false;
            PosRange range = SelectionBounds(*doc);
            if (range.IsEmpty())
            {
                const Pos at = range.Low;
                const Block& b = doc->Blocks.Data[at.Block];
                const RichText rich = DocOps::HoldsMarks(b.Kind) ? DocOps::CellAt(b, at) : RichText{};
                const TextRange word = DocOps::WordAt(rich, at.Offset);
                if (word.Start >= at.Offset || at.Offset >= word.End || !TextCore::IsWordAt(rich.Text, rich.Length, at.Offset))
                {
                    const ActiveInfo info = QueryActive(*doc);
                    Editing::SetTyping(doc, { (u8)(info.Marks ^ mark), info.LinkId });
                    return true;
                }
                range.Low.Offset = word.Start;
                range.High.Offset = word.End;
            }

            bool add = false;
            for (u32 i = range.Low.Block; i <= range.High.Block; ++i)
            {
                const Block& b = doc->Blocks.Data[i];
                if (!DocOps::HoldsMarks(b.Kind)) continue;
                DocOps::VisitCells(b, i, range, [&](u32 cell, TextRange text)
                {
                    add |= text.Start < text.End && !DocOps::HasMarkEverywhere(DocOps::CellsOf(b)[cell], text.Start, text.End, mark);
                });
            }
            return Editing::EditBlocks(doc, range, [&](Block* b, u32 index)
            {
                if (!DocOps::HoldsMarks(b->Kind)) return false;
                RichText* cells = DocOps::CopyCells(doc->DataArena, *b);
                DocOps::VisitCells(*b, index, range, [&](u32 cell, TextRange text)
                {
                    cells[cell] = DocOps::ApplyMarkRange(doc->DataArena, cells[cell], text.Start, text.End, mark, add);
                });
                *b = DocOps::WithCells(*b, cells);
                return true;
            });
        }

        bool SetLink(Doc* doc, const SChar* url, u32 urlLen, const SChar* text, u32 textLen)
        {
            if (!url || !urlLen) return RemoveLink(doc);
            if (!Editing::BeginEdit(doc)) return false;
            const PosRange range = SelectionBounds(*doc);
            const Block& b = doc->Blocks.Data[range.Low.Block];
            if (!DocOps::HoldsMarks(b.Kind) || !SameCell(range.Low, range.High)) return false;

            SArena* arena = doc->DataArena;
            const RichText& rich = DocOps::CellAt(b, range.Low);
            const TextRange link = Editing::LinkRange(rich, range);
            const u32 length = link.End - link.Start;
            if (!textLen && !length)
            {
                text = url;
                textLen = urlLen;
            }
            const bool relabels = textLen && !SStr_EqualsCounted(rich.Text + link.Start, length, text, textLen);
            const TextView title = length ? ResourceOf(*doc, DocOps::MarksAt(rich, link.Start, false).LinkId).Title : TextView{};
            const u32 linkId = InternLink(doc, { { url, urlLen }, title });
            const Span span = { 0, textLen, { Mark::Link, linkId } };
            const RichText linked = relabels
                ? DocOps::SpliceRich(arena, rich, link.Start, link.End, { text, textLen, &span, 1 })
                : DocOps::ApplyMarkRange(arena, rich, link.Start, link.End, Mark::Link, true, linkId);
            Pos end = range.Low;
            end.Offset = relabels ? link.Start + textLen : link.End;
            const Selection after = { range.IsEmpty() ? end : range.Low, end };
            return Editing::ReplaceBlock(doc, end.Block, DocOps::WithCell(arena, b, end, linked), after);
        }

        bool RemoveLink(Doc* doc)
        {
            if (!Editing::BeginEdit(doc)) return false;
            const PosRange range = SelectionBounds(*doc);
            const Block& b = doc->Blocks.Data[range.Low.Block];
            if (!DocOps::HoldsMarks(b.Kind) || !SameCell(range.Low, range.High)) return false;
            const RichText& rich = DocOps::CellAt(b, range.Low);
            const TextRange link = Editing::LinkRange(rich, range);
            if (link.Start == link.End) return false;
            const RichText plain = DocOps::ApplyMarkRange(doc->DataArena, rich, link.Start, link.End, Mark::Link, false);
            return Editing::ReplaceBlock(doc, range.Low.Block, DocOps::WithCell(doc->DataArena, b, range.Low, plain), doc->Sel);
        }

        bool SetHeading(Doc* doc, u32 level)
        {
            if (!Editing::BeginEdit(doc)) return false;
            const NodeKind kind = level ? NodeKind::Heading : NodeKind::Paragraph;
            const u8 target = (u8)min(level, 6u);
            return Editing::EditBlocks(doc, SelectionBounds(*doc), [&](Block* b, u32)
            {
                if (!DocOps::HasRichContent(b->Kind) || (b->Kind == kind && b->Level == target)) return false;
                if (DocOps::IsListKind(b->Kind)) b->Path = b->Path.OuterQuotes();
                b->Kind = kind;
                b->Level = target;
                b->Info = {};
                return true;
            });
        }

        bool ToggleBlock(Doc* doc, NodeKind kind, bool toggleQuote)
        {
            if (!Editing::BeginEdit(doc)) return false;
            const PosRange range = SelectionBounds(*doc);
            Nesting shared = doc->Blocks.Data[range.Low.Block].Path;
            bool add = false;
            for (u32 i = range.Low.Block; i <= range.High.Block; ++i)
            {
                const Block& b = doc->Blocks.Data[i];
                shared = shared.Outer(shared.SharedDepth(b.Path));
                add |= toggleQuote ? !b.Path.QuoteDepth() : DocOps::HasRichContent(b.Kind) && b.Kind != kind;
            }
            if (toggleQuote)
            {
                return Editing::EditBlocks(doc, range, [&](Block* b, u32)
                {
                    if (add && b->Path.Depth + DocOps::IsListKind(b->Kind) >= MaxDepth) return false;
                    if (add) b->Path.InsertQuote(shared.Depth);
                    else b->Path.RemoveQuote((shared.QuoteDepth() ? shared : b->Path).OuterQuotes().Depth - 1u);
                    return true;
                });
            }
            const NodeKind target = add ? kind : NodeKind::Paragraph;
            return Editing::EditBlocks(doc, range, [&](Block* b, u32)
            {
                if (!DocOps::HasRichContent(b->Kind) || b->Kind == target) return false;
                if (DocOps::IsListKind(target) && b->Path.Depth >= MaxDepth) return false;
                if (DocOps::IsListKind(b->Kind) && !DocOps::IsListKind(target)) b->Path = b->Path.OuterQuotes();
                b->Kind = target;
                b->Level = 0;
                b->Info = {};
                if (!DocOps::HoldsMarks(target)) b->Content = DocOps::WithoutMarks(b->Content);
                return true;
            });
        }

        bool Indent(Doc* doc, bool inward)
        {
            if (!Editing::BeginEdit(doc)) return false;
            return Editing::EditBlocks(doc, SelectionBounds(*doc), [&](Block* b, u32)
            {
                const bool list = DocOps::IsListKind(b->Kind);
                if (!inward) return Editing::Outdent(b, !list);
                if (!list || b->Path.Depth + 1u >= MaxDepth) return false;
                b->Path.Push(true);
                return true;
            });
        }

        bool ToggleTask(Doc* doc, u32 blockIndex)
        {
            if (!doc || blockIndex >= doc->Blocks.Count || doc->Blocks.Data[blockIndex].Kind != NodeKind::TaskItem) return false;
            Block b = DocOps::Edited(doc->Blocks.Data[blockIndex]);
            b.Checked = !b.Checked;
            return Editing::ReplaceBlock(doc, blockIndex, b, doc->Sel);
        }

        bool SetCodeLanguage(Doc* doc, u32 blockIndex, const SChar* lang, u32 length)
        {
            if (!doc || blockIndex >= doc->Blocks.Count || doc->Blocks.Data[blockIndex].Kind != NodeKind::CodeBlock) return false;
            Block b = DocOps::Edited(doc->Blocks.Data[blockIndex]);
            const TextView old = b.Language();
            length = LanguageLength(lang, length);
            if (SStr_EqualsCounted(old.Data, old.Length, lang, length)) return false;
            const SArenaTemp scratch = SArena_BeginScratch(doc->DataArena);
            SArray<SChar> info = SArray_Make<SChar>(scratch.Arena, 32);
            Codec::Write(&info, lang, length);
            Codec::Write(&info, b.Info.Data + old.Length, b.Info.Length - old.Length);
            b.Info = DocOps::CopyView(doc->DataArena, info.Data, info.Count);
            SArena_EndScratch(scratch);
            return Editing::ReplaceBlock(doc, blockIndex, b, doc->Sel);
        }

        bool InsertRule(Doc* doc)
        {
            if (!Editing::BeginEdit(doc)) return false;
            const u32 at = doc->Sel.Focus.Block;
            const bool replaces = DocOps::IsEmptyParagraph(doc->Blocks.Data[at]);
            return InputRules::CommitRule(doc, replaces ? at : at + 1, replaces);
        }

        bool InsertTable(Doc* doc, u32 columns, u32 rows)
        {
            if (!Editing::BeginEdit(doc)) return false;
            return Editing::InsertBlock(doc, DocOps::MakeTableBlock(doc, columns, rows), 0);
        }

        bool InsertImage(Doc* doc, const SChar* url, u32 urlLen, const SChar* alt, u32 altLen)
        {
            if (!Editing::BeginEdit(doc)) return false;
            Block image = DocOps::MakeEmptyBlock(doc, NodeKind::Image);
            image.Image.Url = DocOps::CopyView(doc->DataArena, url, urlLen);
            image.ImageAlt = DocOps::CopyView(doc->DataArena, alt, altLen);
            return Editing::InsertBlock(doc, image, 1);
        }

        bool UpdateImage(Doc* doc, u32 blockIndex, const SChar* url, u32 urlLen, const SChar* alt, u32 altLen)
        {
            if (!doc || blockIndex >= doc->Blocks.Count || doc->Blocks.Data[blockIndex].Kind != NodeKind::Image) return false;
            Block b = DocOps::Edited(doc->Blocks.Data[blockIndex]);
            if (!SStr_EqualsCounted(b.Image.Url.Data, b.Image.Url.Length, url, urlLen)) b.Image.Label = {};
            b.Image.Url = DocOps::CopyView(doc->DataArena, url, urlLen);
            b.ImageAlt = DocOps::CopyView(doc->DataArena, alt, altLen);
            return Editing::ReplaceBlock(doc, blockIndex, b, doc->Sel);
        }

        bool InsertTableRow(Doc* doc, bool after)
        {
            if (!Editing::FocusTable(doc)) return false;
            Pos at = doc->Sel.Focus;
            at.Row = after ? at.Row + 1 : max(1u, at.Row);
            return Editing::ReshapeTable(doc, at, 1, 0);
        }

        bool DeleteTableRow(Doc* doc)
        {
            return Editing::FocusTable(doc) && doc->Sel.Focus.Row && Editing::ReshapeTable(doc, doc->Sel.Focus, -1, 0);
        }

        bool InsertTableColumn(Doc* doc, bool after)
        {
            const Block* table = Editing::FocusTable(doc);
            if (!table || table->Table.ColumnCount >= MaxColumns) return false;
            Pos at = doc->Sel.Focus;
            at.Col += after;
            return Editing::ReshapeTable(doc, at, 0, 1);
        }

        bool DeleteTableColumn(Doc* doc)
        {
            return Editing::FocusTable(doc) && Editing::ReshapeTable(doc, doc->Sel.Focus, 0, -1);
        }

        bool SetTableColumnAlign(Doc* doc, Align align)
        {
            const Block* table = Editing::FocusTable(doc);
            const Pos at = doc ? doc->Sel.Focus : Pos{};
            if (!table || table->Table.Aligns[at.Col] == align) return false;
            Block b = DocOps::Edited(*table);
            b.Table.Aligns[at.Col] = align;
            b.Table.Origins = nullptr;
            return Editing::ReplaceBlock(doc, at.Block, b, doc->Sel);
        }

        void SelectAll(Doc* doc)
        {
            if (!doc) return;
            doc->Sel = { {}, DocOps::DocumentEdge(*doc, true) };
            doc->HasTypingMarks = false;
        }

        void ClearSelection(Doc* doc)
        {
            if (!doc) return;
            doc->Sel = History::Caret(ClampPos(*doc, doc->Sel.Focus));
            doc->HasTypingMarks = false;
        }

        bool PasteText(Doc* doc, const SChar* text, u32 length)
        {
            if (!text || !length || !Editing::BeginEdit(doc)) return false;
            const NodeKind kind = doc->Blocks.Data[doc->Sel.Focus.Block].Kind;
            if (DocOps::IsVerbatim(kind)) return Editing::PasteVerbatim(doc, text, length);
            for (u32 i = 0; i < length; ++i)
                if (text[i] == u'\n' || text[i] == u'\r') return Editing::PasteBlocks(doc, text, length);
            return kind == NodeKind::Table ? InsertText(doc, text, length, false) : Editing::PasteLine(doc, text, length);
        }

        namespace
        {
            namespace LayoutImpl
            {
                constexpr f32 c_cellPadX = 0.55f;
                constexpr f32 c_cellPadY = 0.35f;
                constexpr f32 c_defaultImageHeight = 160.0f;
                constexpr f32 c_minColWidth = 56.0f;
                constexpr f32 c_minTextWidth = 16.0f;
                constexpr u32 c_maxLayoutPasses = 4;
                constexpr f32 c_heightTolerance = 0.001f;

                Renderer::FontSpec FontOf(const Block& b, const Typography& type)
                {
                    Renderer::FontSpec font = type.Font;
                    if (b.Kind == NodeKind::Heading)
                    {
                        font.Size = type.Em(Style::HeadingSize(b.Level));
                        font.Weight = Renderer::FontWeight::SemiBold;
                    }
                    else if (b.Kind == NodeKind::CodeBlock)
                    {
                        font.Family = type.CodeFont;
                        font.Size = type.CodeSize;
                    }
                    return font;
                }

                f32 LineHeightOf(const Block& b, const Typography& type)
                {
                    const f32 height = b.Kind == NodeKind::Heading ? (f32)type.Em(Style::HeadingSize(b.Level) * Style::HeadingLineHeight) : type.LineHeight();
                    const Renderer::FontSpec font = FontOf(b, type);
                    return font == type.Font ? height : max(height, ceilf(Renderer::MeasureFontMetrics(font).LineHeight));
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

                f32 IndentOf(const Nesting& path, const Typography& type)
                {
                    return (f32)(path.QuoteDepth() * type.Em(Style::QuoteIndent) + path.ListDepth() * type.Em(Style::ListIndent));
                }

                f32 ContentLeftOf(const Block& b, const Typography& type)
                {
                    return IndentOf(b.Path, type) + (DocOps::IsListKind(b.Kind) ? (f32)type.Em(Style::ListIndent) : 0.0f);
                }

                f32 TextWidthOf(const Block& b, const BlockLayout& bl, const Typography& type)
                {
                    if (b.Kind == NodeKind::CodeBlock) return max(32.0f, bl.ContentWidth - (f32)type.Em(Style::CodePadding) * 2.0f);
                    return max(c_minTextWidth, bl.ContentWidth);
                }

                f32 CellWidthOf(const BlockLayout& bl, u32 col, const Typography& type)
                {
                    return max(c_minTextWidth, bl.ColLefts[col + 1] - bl.ColLefts[col] - (f32)type.Em(c_cellPadX) * 2.0f);
                }

                f32 RowHeightOf(f32 lines, const Typography& type) { return lines * type.LineHeight() + (f32)type.Em(c_cellPadY) * 2.0f; }

                f32 GapBetween(const Block& prev, const Block& cur, const Typography& type)
                {
                    const bool tight = DocOps::IsTightList(prev, cur);
                    return type.Em(Style::SpaceAbove(cur.Kind == NodeKind::Heading, prev.Kind == NodeKind::Heading, !tight, tight));
                }

                void CollectSpans(const Block& b, u32 row, const RichText& rich, const Typography& type, SArray<TextCore::SpanInput>* out)
                {
                    const Renderer::FontSpec font = FontOf(b, type);
                    const Color muted = Theme::GetColor(Theme::ColorToken::TextSecondary);
                    const bool done = b.Kind == NodeKind::TaskItem && b.Checked;
                    TextCore::SpanInput base = { .Start = 0, .Length = rich.Length };
                    if (font != type.Font)
                    {
                        base.FontFamily = font.Family;
                        base.FontSize = font.Size;
                        base.FontWeight = font.Weight;
                    }
                    if (b.Kind == NodeKind::Table && row == 0) base.FontWeight = Renderer::FontWeight::SemiBold;
                    if (done || b.Path.QuoteDepth()) base.TextColor = muted;
                    if (done) base.Decorations = (u8)Renderer::TextDecoration_Strikethrough;
                    SArray_Push(out, base);

                    for (u32 i = 0; i < rich.SpanCount; ++i)
                    {
                        const Span& s = rich.Spans[i];
                        const u8 marks = s.Style.Marks;
                        TextCore::SpanInput span = { .Start = s.Start, .Length = s.End - s.Start };
                        if (marks & Mark::Bold) span.FontWeight = Renderer::FontWeight::Bold;
                        if (marks & Mark::Italic) span.FontStyle = (u8)Renderer::FontStyle_Italic;
                        if (marks & Mark::Strike) span.Decorations = (u8)Renderer::TextDecoration_Strikethrough;
                        if (marks & Mark::Code) Style::ApplyCode(&span, type, font.Size);
                        if (marks & Mark::Image) span.TextColor = muted;
                        if (marks & Mark::Link)
                        {
                            Style::ApplyLink(&span);
                            span.LinkId = i + 1;
                        }
                        SArray_Push(out, span);
                    }
                }

                TextLayout AcquireTextLayout(const Block& b, u32 row, const RichText& rich, f32 width, const Typography& type)
                {
                    const SArenaTemp scratch = SArena_BeginScratch();
                    TextCore::FlattenedSpans flat = {};
                    if (rich.Length)
                    {
                        SArray<TextCore::SpanInput> spans = SArray_Make<TextCore::SpanInput>(scratch.Arena, rich.SpanCount + 1);
                        CollectSpans(b, row, rich, type, &spans);
                        TextCore::FlattenSpans(scratch.Arena, 0, rich.Length, type.Font, {}, spans.Data, spans.Count, true, &flat);
                    }
                    const TextCore::LayoutRequest request = {
                        .Text = rich.Text,
                        .Length = rich.Length,
                        .Font = type.Font,
                        .WrapWidth = width,
                        .Spans = flat.Styles,
                        .SpanCount = flat.StyleCount,
                    };
                    TextLayout text = {};
                    text.Cached = TextCore::AcquireLayout(request, scratch.Arena, &text.Epoch);
                    SArena_EndScratch(scratch);
                    return text;
                }

                f32 LinesOf(const TextLayout& text)
                {
                    const TextCore::Layout* layout = TextCore::LayoutOf(text.Cached);
                    return (f32)(layout ? max(1u, layout->LineCount) : 1u);
                }

                ImageInfo ImageOf(const Block& b, const RenderCallbacks& callbacks)
                {
                    return callbacks.ResolveImage && b.Image.Url.Length ? callbacks.ResolveImage(callbacks.ImageUserData, b.Image.Url.Data) : ImageInfo{};
                }

                f32 MeasureImage(const Block& b, f32 width, const RenderCallbacks& callbacks)
                {
                    const ImageInfo image = ImageOf(b, callbacks);
                    if (!image.Width || !image.Height) return c_defaultImageHeight;
                    return max(1.0f, roundf((f32)image.Height * min(1.0f, width / (f32)image.Width)));
                }

                void MeasureTable(SArena* arena, const Block& b, const Typography& type, BlockLayout* bl)
                {
                    const u32 cols = b.Table.ColumnCount;
                    const u32 rows = b.Table.RowCount;
                    f32* colLefts = SArena_PushArray<f32>(arena, cols + 1);
                    f32* rowTops = SArena_PushArray<f32>(arena, rows + 1);
                    bl->ColLefts = colLefts;
                    bl->ColCount = cols;
                    bl->RowTops = rowTops;
                    bl->RowCount = rows;
                    TextLayout* cells = SArena_PushArray<TextLayout>(arena, (size_t)rows * cols);
                    bl->Cells = cells;

                    const f32 colWidth = max(c_minColWidth, bl->ContentWidth / (f32)cols);
                    for (u32 c = 1; c < cols; ++c) colLefts[c] = min(bl->ContentWidth, (f32)c * colWidth);
                    colLefts[cols] = bl->ContentWidth;

                    for (u32 r = 0; r < rows; ++r)
                    {
                        f32 lines = 1.0f;
                        for (u32 c = 0; c < cols; ++c)
                        {
                            const u32 cell = r * cols + c;
                            cells[cell] = AcquireTextLayout(b, r, b.Table.Cells[cell], CellWidthOf(*bl, c, type), type);
                            lines = max(lines, LinesOf(cells[cell]));
                        }
                        rowTops[r + 1] = rowTops[r] + RowHeightOf(lines, type);
                    }
                    bl->Height = rowTops[rows];
                }

                void MeasureBlock(Doc* doc, u32 index, const Typography& type, const RenderCallbacks& callbacks)
                {
                    const Block& b = doc->Blocks.Data[index];
                    BlockLayout& bl = doc->Layouts.Data[index];
                    const f32 left = ContentLeftOf(b, type);
                    bl = {
                        .BlockId = b.Id,
                        .ContentRevision = b.ContentRevision,
                        .Top = bl.Top,
                        .ContentLeft = left,
                        .ContentWidth = max(32.0f, doc->LayoutWidth - left),
                        .Measured = true,
                    };
                    switch (b.Kind)
                    {
                    case NodeKind::Rule: bl.Height = type.Em(1.0f); return;
                    case NodeKind::Image: bl.Height = MeasureImage(b, bl.ContentWidth, callbacks); return;
                    case NodeKind::Table: MeasureTable(doc->LayoutArena, b, type, &bl); return;
                    default: break;
                    }

                    bl.Text = AcquireTextLayout(b, 0, b.Content, TextWidthOf(b, bl, type), type);
                    bl.Height = LinesOf(bl.Text) * LineHeightOf(b, type);
                    if (b.Kind == NodeKind::CodeBlock)
                    {
                        const u16 padding = type.Em(Style::CodePadding);
                        bl.ContentTop = type.CodeHeader ? type.CodeHeader : padding;
                        bl.Height += bl.ContentTop + padding;
                    }
                }

                f32 EstimateHeight(const Block& b, f32 width, const Typography& type)
                {
                    if (b.Kind == NodeKind::Rule) return type.Em(1.0f);
                    if (b.Kind == NodeKind::Image) return c_defaultImageHeight;
                    if (b.Kind == NodeKind::Table) return (f32)b.Table.RowCount * RowHeightOf(1.0f, type);
                    const u32 charsPerLine = max(1u, (u32)(width / max(6.0f, (f32)type.Font.Size * 0.55f)));
                    return (f32)(b.Content.Length / charsPerLine + 1) * type.LineHeight();
                }

                void EstimateBlock(Doc* doc, u32 index, const Typography& type)
                {
                    const Block& b = doc->Blocks.Data[index];
                    const f32 left = ContentLeftOf(b, type);
                    doc->Layouts.Data[index] = {
                        .BlockId = b.Id,
                        .Height = EstimateHeight(b, doc->LayoutWidth, type),
                        .ContentLeft = left,
                        .ContentWidth = max(32.0f, doc->LayoutWidth - left),
                    };
                }

                bool IsLayoutFresh(const Doc& doc, u32 index)
                {
                    const BlockLayout& bl = doc.Layouts.Data[index];
                    const Block& b = doc.Blocks.Data[index];
                    return bl.Measured && bl.BlockId == b.Id && bl.ContentRevision == b.ContentRevision;
                }

                const TextLayout& TextAt(const BlockLayout& bl, Pos pos) { return bl.Cells ? bl.Cells[pos.Row * bl.ColCount + pos.Col] : bl.Text; }

                bool CanReuseLayout(const Doc& doc, Pos pos, const Typography& type)
                {
                    if (!IsLayoutFresh(doc, pos.Block)) return false;
                    const Block& b = doc.Blocks.Data[pos.Block];
                    const BlockLayout& bl = doc.Layouts.Data[pos.Block];
                    const TextLayout& text = TextAt(bl, pos);
                    return TextCore::TryReuseLayoutWidth(text.Cached, text.Epoch, bl.Cells ? CellWidthOf(bl, pos.Col, type) : TextWidthOf(b, bl, type));
                }

                const TextCore::Layout* EnsureLayout(Doc* doc, Pos pos, const Typography& type)
                {
                    if (pos.Block >= min(doc->Blocks.Count, doc->Layouts.Count)) return nullptr;
                    const Block& b = doc->Blocks.Data[pos.Block];
                    if (DocOps::IsAtomicKind(b.Kind)) return nullptr;
                    BlockLayout& bl = doc->Layouts.Data[pos.Block];
                    if (!CanReuseLayout(*doc, pos, type))
                    {
                        const f32 oldHeight = bl.Height;
                        MeasureBlock(doc, pos.Block, type, {});
                        if (fabsf(bl.Height - oldHeight) >= c_heightTolerance)
                        {
                            doc->LayoutDirtyFrom = min(doc->LayoutDirtyFrom, pos.Block);
                            doc->LayoutDirtyTo = max(doc->LayoutDirtyTo, pos.Block);
                        }
                    }
                    return TextCore::LayoutOf(TextAt(bl, pos).Cached);
                }

                struct Viewpoint
                {
                    Rect32 Origin = {};
                    f32 ScrollY = 0.0f;

                    i32 X(f32 x) const { return Origin.Left + (i32)roundf(x); }
                    i32 Y(f32 y) const { return Origin.Top + (i32)roundf(y - ScrollY); }
                };

                Rect32 TextRectOf(const Block& b, const BlockLayout& bl, Pos pos, const Typography& type, const Viewpoint& view)
                {
                    const i32 x = view.X(bl.ContentLeft);
                    const i32 y = view.Y(bl.Top);
                    Rect32 rect = { x, y, x + (i32)roundf(bl.ContentWidth), y + (i32)roundf(bl.Height) };
                    if (b.Kind == NodeKind::Table)
                    {
                        const i32 padX = type.Em(c_cellPadX);
                        const i32 padY = type.Em(c_cellPadY);
                        rect = {
                            x + (i32)roundf(bl.ColLefts[pos.Col]) + padX,
                            y + (i32)roundf(bl.RowTops[pos.Row]) + padY,
                            x + (i32)roundf(bl.ColLefts[pos.Col + 1]) - padX,
                            y + (i32)roundf(bl.RowTops[pos.Row + 1]) - padY,
                        };
                    }
                    else if (b.Kind == NodeKind::CodeBlock)
                    {
                        const i32 padding = type.Em(Style::CodePadding);
                        rect = { rect.Left + padding, y + (i32)roundf(bl.ContentTop), rect.Right - padding, rect.Bottom - padding };
                    }
                    rect.Right = max(rect.Left + 1, rect.Right);
                    rect.Bottom = max(rect.Top + 1, rect.Bottom);
                    return rect;
                }

                struct PlacedText
                {
                    TextCore::Block Text = {};
                    Rect32 Rect = {};
                    f32 LineHeight = 0.0f;

                    explicit operator bool() const { return Text.Layout != nullptr; }
                };

                PlacedText PlaceText(Doc* doc, Pos pos, const Typography& type, const Viewpoint& view, const Rect32* clip = nullptr)
                {
                    const TextCore::Layout* layout = EnsureLayout(doc, pos, type);
                    const Block& b = doc->Blocks.Data[pos.Block];
                    PlacedText placed = { .Rect = TextRectOf(b, doc->Layouts.Data[pos.Block], pos, type, view), .LineHeight = LineHeightOf(b, type) };
                    const Renderer::TextAlign align = b.Kind == NodeKind::Table ? ToTextAlign(b.Table.Aligns[pos.Col]) : Renderer::TextAlign::TopLeft;
                    if (layout) placed.Text = TextCore::PlaceBlock(layout, placed.Rect, placed.LineHeight, align, clip);
                    return placed;
                }

                u32 IndexOnLine(const PlacedText& placed, u32 line, f32 x)
                {
                    const Rect32 rect = TextCore::LineRect(placed.Text, line);
                    return TextCore::IndexAt(placed.Text, { (i32)roundf(x), (rect.Top + rect.Bottom) / 2 });
                }

                Rect32 MarkerRect(const BlockLayout& bl, const Typography& type, const Viewpoint& view)
                {
                    const i32 right = view.X(bl.ContentLeft);
                    const i32 top = view.Y(bl.Top);
                    return { right - type.Em(Style::ListIndent), top, right, top + (i32)type.LineHeight() };
                }

                const SChar* LinkUrlAtPoint(const Doc& doc, const RichText& rich, const TextCore::Block& block, Point32 point)
                {
                    const SArenaTemp scratch = SArena_BeginScratch();
                    SArray<TextCore::LinkMark> links = SArray_Make<TextCore::LinkMark>(scratch.Arena, rich.SpanCount + 1);
                    for (u32 i = 0; i < rich.SpanCount; ++i)
                    {
                        const Span& s = rich.Spans[i];
                        if (s.Style.Marks & Mark::Link) SArray_Push(&links, { .Start = s.Start, .Length = s.End - s.Start, .LinkId = s.Style.LinkId });
                    }
                    const Opt<u32> hit = links.Count ? TextCore::LinkAtPoint(block, links.Data, links.Count, point) : Opt<u32>{};
                    SArena_EndScratch(scratch);
                    return hit ? UrlOf(doc, *hit) : nullptr;
                }

                u32 BlockAtY(const Doc& doc, f32 y)
                {
                    u32 low = 0;
                    u32 high = max(1u, doc.Layouts.Count) - 1;
                    while (low < high)
                    {
                        const u32 mid = low + (high - low + 1) / 2;
                        if (doc.Layouts.Data[mid].Top <= y) low = mid;
                        else high = mid - 1;
                    }
                    return low;
                }
            }
        }

        void VisibleBlockRange(const Doc& doc, f32 scrollY, f32 viewportHeight, u32* outFirst, u32* outLast)
        {
            const u32 count = min(doc.Blocks.Count, doc.Layouts.Count);
            *outFirst = count ? LayoutImpl::BlockAtY(doc, scrollY) : 0;
            *outLast = count ? min(count - 1, LayoutImpl::BlockAtY(doc, scrollY + max(0.0f, viewportHeight)) + 1) : 0;
        }

        static u32 AnchorBlock(const Doc& doc, f32 scrollY, f32 viewportHeight)
        {
            u32 first = 0;
            u32 last = 0;
            VisibleBlockRange(doc, scrollY, viewportHeight, &first, &last);
            for (u32 i = first; i <= last; ++i)
                if (LayoutImpl::IsLayoutFresh(doc, i)) return i;
            return first;
        }

        static void ResizeImages(Doc* doc, const RenderCallbacks& callbacks, f32 top, f32 bottom)
        {
            u32 first = 0;
            u32 last = 0;
            VisibleBlockRange(*doc, top, bottom - top, &first, &last);
            for (u32 i = first; i <= last; ++i)
            {
                const Block& b = doc->Blocks.Data[i];
                BlockLayout& bl = doc->Layouts.Data[i];
                if (b.Kind != NodeKind::Image || !LayoutImpl::IsLayoutFresh(*doc, i)) continue;
                if (fabsf(LayoutImpl::MeasureImage(b, bl.ContentWidth, callbacks) - bl.Height) < LayoutImpl::c_heightTolerance) continue;
                bl.Measured = false;
                doc->LayoutDirtyFrom = min(doc->LayoutDirtyFrom, i);
                doc->LayoutDirtyTo = max(doc->LayoutDirtyTo, i);
            }
        }

        f32 LayoutDocument(Doc* doc, f32 width, const Typography& type, const RenderCallbacks& callbacks, f32 scrollY, f32 viewportHeight)
        {
            if (!doc) return 0.0f;
            if (!doc->Blocks.Count) Init(doc);

            const u32 count = doc->Blocks.Count;
            const f32 startY = scrollY;
            width = max(64.0f, width);
            const u32 fontGen = Renderer::GetDefaultFontGeneration();
            const u32 metricsGen = Renderer::GetFontMetricsGeneration();
            const f32 overscan = type.LineHeight() * 6.0f;
            const f32 span = max(viewportHeight, type.LineHeight() * 24.0f) + overscan;
            const auto visTop = [&]() { return max(0.0f, scrollY - overscan); };
            const auto visBottom = [&]() { return scrollY + span; };
            const u32 focusBlock = min(doc->Sel.Focus.Block, count - 1);

            const bool reset = doc->LayoutWidth != width || doc->LayoutType != type
                || doc->FontGen != fontGen || doc->MetricsGen != metricsGen || doc->Layouts.Count != count;
            if (!reset) ResizeImages(doc, callbacks, visTop(), visBottom());
            const bool edited = reset || doc->LayoutDirtyFrom < count || doc->LayoutRevision != doc->Revision;
            if (!edited && visTop() >= doc->LayoutVisTop && visBottom() <= doc->LayoutVisBottom && LayoutImpl::IsLayoutFresh(*doc, focusBlock)) return 0.0f;

            const bool anchored = scrollY > 0.0f && doc->LayoutRevision == doc->Revision && doc->Layouts.Count == count;
            const u32 anchor = anchored ? AnchorBlock(*doc, scrollY, viewportHeight) : 0;
            const f32 anchorTop = anchored ? doc->Layouts.Data[anchor].Top : 0.0f;
            const auto followAnchor = [&]()
            {
                if (anchored) scrollY = max(0.0f, startY + doc->Layouts.Data[anchor].Top - anchorTop);
            };

            if (!reset) DocOps::CompactLayouts(doc);
            else
            {
                SArena_Reset(doc->LayoutArena);
                doc->LiveLayoutBytes = 0;
                SArray_Reserve(&doc->Layouts, count);
                doc->Layouts.Count = count;
                for (u32 i = 0; i < count; ++i) doc->Layouts.Data[i] = {};
                doc->LayoutWidth = width;
                doc->LayoutType = type;
                doc->FontGen = fontGen;
                doc->MetricsGen = metricsGen;
                doc->LayoutDirtyFrom = 0;
                doc->LayoutDirtyTo = count - 1;
            }

            const auto topOf = [&](u32 index)
            {
                if (!index) return 0.0f;
                const BlockLayout& prev = doc->Layouts.Data[index - 1];
                return prev.Top + prev.Height + LayoutImpl::GapBetween(doc->Blocks.Data[index - 1], doc->Blocks.Data[index], type);
            };
            const auto totalHeight = [&]()
            {
                const BlockLayout& last = doc->Layouts.Data[count - 1];
                return max(type.LineHeight(), last.Top + last.Height);
            };

            if (edited)
            {
                const bool ranged = doc->LayoutDirtyFrom < count;
                const u32 dirtyTo = ranged ? min(doc->LayoutDirtyTo, count - 1) : count - 1;
                for (u32 i = ranged ? doc->LayoutDirtyFrom : 0; i < count; ++i)
                {
                    const f32 top = topOf(i);
                    if (!LayoutImpl::IsLayoutFresh(*doc, i))
                    {
                        const bool visible = top <= visBottom() && top + LayoutImpl::EstimateHeight(doc->Blocks.Data[i], width, type) >= visTop();
                        if (visible || i == focusBlock) LayoutImpl::MeasureBlock(doc, i, type, callbacks);
                        else LayoutImpl::EstimateBlock(doc, i, type);
                    }
                    doc->Layouts.Data[i].Top = top;
                    if (i >= dirtyTo && i + 1 < count && fabsf(topOf(i + 1) - doc->Layouts.Data[i + 1].Top) < LayoutImpl::c_heightTolerance) break;
                }
                doc->TotalHeight = totalHeight();
                doc->LayoutRevision = doc->Revision;
                doc->LayoutDirtyFrom = UINT32_MAX;
                doc->LayoutDirtyTo = 0;
                followAnchor();
            }

            for (u32 pass = 0; pass < LayoutImpl::c_maxLayoutPasses; ++pass)
            {
                u32 first = 0;
                u32 last = 0;
                VisibleBlockRange(*doc, visTop(), visBottom() - visTop(), &first, &last);
                u32 moved = count;
                const auto measure = [&](u32 index)
                {
                    if (LayoutImpl::IsLayoutFresh(*doc, index)) return;
                    const f32 oldHeight = doc->Layouts.Data[index].Height;
                    LayoutImpl::MeasureBlock(doc, index, type, callbacks);
                    if (fabsf(doc->Layouts.Data[index].Height - oldHeight) >= LayoutImpl::c_heightTolerance) moved = min(moved, index);
                };
                for (u32 i = first; i <= last; ++i) measure(i);
                measure(focusBlock);
                if (moved == count) break;
                for (u32 i = moved + 1; i < count; ++i) doc->Layouts.Data[i].Top = topOf(i);
                doc->TotalHeight = totalHeight();
                followAnchor();
            }
            doc->LayoutVisTop = visTop();
            doc->LayoutVisBottom = visBottom();
            return scrollY - startY;
        }

        Rect32 BlockRect(const Doc& doc, u32 blockIndex, Rect32 contentOrigin, f32 scrollY)
        {
            if (blockIndex >= doc.Layouts.Count) return contentOrigin;
            const LayoutImpl::Viewpoint view = { contentOrigin, scrollY };
            const BlockLayout& bl = doc.Layouts.Data[blockIndex];
            const i32 left = view.X(bl.ContentLeft);
            const i32 top = view.Y(bl.Top);
            return { left, top, left + (i32)roundf(bl.ContentWidth), top + (i32)roundf(bl.Height) };
        }

        Rect32 CaretRect(Doc* doc, Pos pos, const Typography& type, Rect32 contentOrigin, f32 scrollY)
        {
            const auto caretAt = [](Rect32 rect, f32 height) { return Rect32{ rect.Left, rect.Top, rect.Left + 2, rect.Top + (i32)ceilf(height) }; };
            if (!doc || !doc->Blocks.Count || doc->Layouts.Count != doc->Blocks.Count) return caretAt(contentOrigin, type.LineHeight());
            pos = ClampPos(*doc, pos);
            if (DocOps::IsAtomicKind(doc->Blocks.Data[pos.Block].Kind))
            {
                const Rect32 rect = BlockRect(*doc, pos.Block, contentOrigin, scrollY);
                const i32 x = pos.Offset ? rect.Right - 2 : rect.Left;
                return { x, rect.Top, x + 2, rect.Bottom };
            }
            const LayoutImpl::PlacedText placed = LayoutImpl::PlaceText(doc, pos, type, { contentOrigin, scrollY });
            return placed ? TextCore::CaretRect(placed.Text, pos.Offset) : caretAt(placed.Rect, placed.LineHeight);
        }

        HitResult HitTest(Doc* doc, Point32 point, const Typography& type, Rect32 contentOrigin, f32 scrollY)
        {
            HitResult hit = {};
            if (!doc || !doc->Blocks.Count || doc->Layouts.Count != doc->Blocks.Count) return hit;

            const LayoutImpl::Viewpoint view = { contentOrigin, scrollY };
            const f32 y = (f32)(point.Y - contentOrigin.Top) + scrollY;
            const u32 index = LayoutImpl::BlockAtY(*doc, y);
            const Block& b = doc->Blocks.Data[index];
            const BlockLayout& bl = doc->Layouts.Data[index];
            hit.Position.Block = index;

            if (b.Kind == NodeKind::TaskItem)
            {
                constexpr i32 c_slop = 3;
                const Rect32 box = Style::TaskBox(LayoutImpl::MarkerRect(bl, type, view), type);
                if (PointInRect(point, { box.Left - c_slop, box.Top - c_slop, box.Right + c_slop + 1, box.Bottom + c_slop + 1 }))
                {
                    hit.HitTaskCheckbox = true;
                    hit.TaskBlock = index;
                    return hit;
                }
            }

            if (DocOps::IsAtomicKind(b.Kind))
            {
                const Rect32 rect = BlockRect(*doc, index, contentOrigin, scrollY);
                hit.Position.Offset = point.X >= (rect.Left + rect.Right) / 2;
                if (b.Image.Url.Length)
                {
                    hit.ImageUrl = b.Image.Url.Data;
                    hit.ImageBlock = index;
                }
                return hit;
            }

            if (b.Kind == NodeKind::Table)
            {
                LayoutImpl::EnsureLayout(doc, hit.Position, type);
                const f32 localX = (f32)(point.X - contentOrigin.Left) - bl.ContentLeft;
                const f32 localY = y - bl.Top;
                while (hit.Position.Row + 1 < bl.RowCount && localY >= bl.RowTops[hit.Position.Row + 1]) ++hit.Position.Row;
                while (hit.Position.Col + 1 < bl.ColCount && localX >= bl.ColLefts[hit.Position.Col + 1]) ++hit.Position.Col;
            }

            const LayoutImpl::PlacedText placed = LayoutImpl::PlaceText(doc, hit.Position, type, view);
            if (!placed) return hit;
            hit.Position.Offset = TextCore::IndexAt(placed.Text, point);
            hit.LinkUrl = LayoutImpl::LinkUrlAtPoint(*doc, DocOps::CellAt(b, hit.Position), placed.Text, point);
            return hit;
        }

        static u32 StepOffset(Doc* doc, Pos pos, Input::Unit unit, bool forward, const Typography* type)
        {
            const Block& b = doc->Blocks.Data[pos.Block];
            if (DocOps::IsAtomicKind(b.Kind)) return forward;
            const RichText& rich = DocOps::CellAt(b, pos);
            const TextCore::Layout* layout = type ? LayoutImpl::EnsureLayout(doc, pos, *type) : nullptr;
            const TextCore::SelectionText text = {
                .Text = layout ? layout->Text : rich.Text,
                .Length = rich.Length,
                .Layout = layout,
                .Multiline = true,
            };
            return TextCore::StepIndex(text, pos.Offset, unit, forward);
        }

        namespace
        {
            namespace Navigation
            {
                Pos NextCell(const Doc& doc, Pos pos, bool forward)
                {
                    const Block& b = doc.Blocks.Data[pos.Block];
                    const u32 cell = DocOps::CellIndex(b, pos);
                    if (forward ? cell + 1 < DocOps::CellCountOf(b) : cell > 0)
                        return DocOps::CellEdge(b, pos.Block, forward ? cell + 1 : cell - 1, !forward);
                    if (forward) return pos.Block + 1 < doc.Blocks.Count ? Pos{ .Block = pos.Block + 1 } : pos;
                    return pos.Block ? DocOps::BlockEndPos(doc, pos.Block - 1) : pos;
                }

                Pos MoveHorizontal(Doc* doc, Pos pos, Input::Unit unit, bool forward, const Typography& type)
                {
                    if (unit == Input::Unit::Document) return DocOps::DocumentEdge(*doc, forward);
                    const Block& b = doc->Blocks.Data[pos.Block];
                    const u32 length = DocOps::IsAtomicKind(b.Kind) ? 1 : DocOps::CellAt(b, pos).Length;
                    if (pos.Offset == (forward ? length : 0)) return unit == Input::Unit::Line ? pos : NextCell(*doc, pos, forward);
                    pos.Offset = StepOffset(doc, pos, unit, forward, &type);
                    return pos;
                }

                Pos MoveVertical(Doc* doc, Pos pos, Input::Unit unit, bool down, const Typography& type, f32 viewportHeight)
                {
                    if (unit == Input::Unit::Document || doc->Layouts.Count != doc->Blocks.Count) return DocOps::DocumentEdge(*doc, down);

                    const LayoutImpl::Viewpoint view = { { 0, 0, (i32)roundf(doc->LayoutWidth), 0 }, 0.0f };
                    const Rect32 caret = CaretRect(doc, pos, type, view.Origin, view.ScrollY);
                    if (!doc->Sel.DesiredXValid)
                    {
                        doc->Sel.DesiredX = (f32)caret.Left;
                        doc->Sel.DesiredXValid = true;
                    }
                    const f32 x = doc->Sel.DesiredX;
                    const auto hit = [&](f32 y)
                    {
                        const i32 probe = (i32)roundf(max(0.0f, min(doc->TotalHeight - 1.0f, y)));
                        return HitTest(doc, { (i32)roundf(x), probe }, type, view.Origin, view.ScrollY).Position;
                    };
                    if (unit == Input::Unit::Page)
                    {
                        const f32 page = max(type.LineHeight() * 4.0f, viewportHeight * 0.85f);
                        return hit((f32)caret.Top + (down ? page : -page));
                    }

                    const Block& b = doc->Blocks.Data[pos.Block];
                    if (const TextCore::Layout* layout = LayoutImpl::EnsureLayout(doc, pos, type))
                    {
                        const u32 line = TextCore::CaretFromIndex(layout, pos.Offset).LineIndex;
                        if (down ? line + 1 < layout->LineCount : line > 0)
                        {
                            pos.Offset = LayoutImpl::IndexOnLine(LayoutImpl::PlaceText(doc, pos, type, view), down ? line + 1 : line - 1, x);
                            return pos;
                        }
                    }
                    if (b.Kind == NodeKind::Table && (down ? pos.Row + 1 < b.Table.RowCount : pos.Row > 0))
                    {
                        pos = { pos.Block, down ? pos.Row + 1 : pos.Row - 1, pos.Col, 0 };
                        const LayoutImpl::PlacedText placed = LayoutImpl::PlaceText(doc, pos, type, view);
                        if (placed) pos.Offset = LayoutImpl::IndexOnLine(placed, down ? 0 : placed.Text.Layout->LineCount - 1, x);
                        return pos;
                    }

                    if (down ? pos.Block + 1 == doc->Blocks.Count : pos.Block == 0) return DocOps::DocumentEdge(*doc, down);
                    const BlockLayout& next = doc->Layouts.Data[down ? pos.Block + 1 : pos.Block - 1];
                    const f32 inset = type.LineHeight() * 0.4f;
                    return hit(down ? ceilf(next.Top + inset) : floorf(next.Top + next.Height - inset));
                }
            }
        }

        void Navigate(Doc* doc, const Input::NavigateInfo& nav, const Typography& type, f32 viewportHeight)
        {
            if (!doc || !doc->Blocks.Count || (!nav.DeltaX && !nav.DeltaY)) return;
            NormalizeSelection(doc);
            doc->HasTypingMarks = false;

            Pos focus = doc->Sel.Focus;
            if (nav.DeltaX)
            {
                const bool forward = nav.DeltaX > 0;
                doc->Sel.DesiredXValid = false;
                if (nav.DeltaUnit == Input::Unit::Char && !nav.KeepMark && !doc->Sel.IsEmpty())
                {
                    const PosRange range = SelectionBounds(*doc);
                    focus = forward ? range.High : range.Low;
                }
                else focus = Navigation::MoveHorizontal(doc, focus, nav.DeltaUnit, forward, type);
            }
            else focus = Navigation::MoveVertical(doc, focus, nav.DeltaUnit, nav.DeltaY > 0, type, viewportHeight);

            doc->Sel.Focus = ClampPos(*doc, focus);
            if (!nav.KeepMark) doc->Sel.Anchor = doc->Sel.Focus;
        }

        void SelectWordAt(Doc* doc, Pos pos)
        {
            if (!doc || !doc->Blocks.Count) return;
            pos = ClampPos(*doc, pos);
            const Block& b = doc->Blocks.Data[pos.Block];
            if (DocOps::IsAtomicKind(b.Kind)) return SelectBlockAt(doc, pos.Block);
            const TextRange word = DocOps::WordAt(DocOps::CellAt(b, pos), pos.Offset);
            doc->Sel = { pos, pos };
            doc->Sel.Anchor.Offset = word.Start;
            doc->Sel.Focus.Offset = word.End;
            doc->HasTypingMarks = false;
        }

        void SelectBlockAt(Doc* doc, u32 blockIndex)
        {
            if (!doc || blockIndex >= doc->Blocks.Count) return;
            doc->Sel = { { .Block = blockIndex }, DocOps::BlockEndPos(*doc, blockIndex) };
            doc->HasTypingMarks = false;
        }

        namespace
        {
            struct Painter
            {
                Doc* Target = nullptr;
                const Typography& Type;
                const PaintOptions& Options;
                const RenderCallbacks& Callbacks;
                LayoutImpl::Viewpoint View = {};
                Rect32 Clip = {};
                PosRange Selected = {};
                SArray<TextCore::SpanInput> Highlights = {};

                void CollectHighlights(u32 first, u32 last, SArena* arena)
                {
                    if (!Callbacks.HighlightText) return;
                    const SString text = PlainText(*Target, arena);
                    const u32 start = PosToOffset(*Target, { .Block = first });
                    TextCore::HighlightCollector collector = {
                        .Range = {
                            .Text = text.Data->Base,
                            .TextLength = text.Data->Length,
                            .Start = start,
                            .Length = PosToOffset(*Target, DocOps::BlockEndPos(*Target, last)) - start,
                            .FirstLine = first,
                            .LastLine = last + 1,
                            .Revision = Target->Revision,
                        },
                        .Spans = SArray_Make<TextCore::SpanInput>(arena, 32),
                        .Lines = SArray_Make<TextCore::LineBand>(arena, 8),
                    };
                    TextHighlightSink sink = collector.Sink();
                    Callbacks.HighlightText(Callbacks.TextUserData, collector.Range, &sink);
                    Highlights = collector.Spans;
                }

                void AddHighlights(u32 textStart, u32 length, SArray<TextCore::SpanInput>* out) const
                {
                    for (u32 i = 0; i < Highlights.Count; ++i)
                    {
                        TextCore::SpanInput span = Highlights.Data[i];
                        const u32 start = max(span.Start, textStart);
                        const u32 end = min(span.Start + span.Length, textStart + length);
                        if (start >= end) continue;
                        span.Start = start - textStart;
                        span.Length = end - start;
                        SArray_Push(out, span);
                    }
                }

                void AddCodeHighlights(const Block& b, SArena* arena, SArray<TextCore::SpanInput>* out) const
                {
                    if (!Callbacks.HighlightCode || !b.Content.Length) return;
                    TextCore::HighlightCollector collector = {
                        .Range = { .Text = b.Content.Text, .TextLength = b.Content.Length, .Start = 0, .Length = b.Content.Length, .Revision = b.ContentRevision },
                        .Spans = *out,
                        .Lines = SArray_Make<TextCore::LineBand>(arena, 8),
                    };
                    TextHighlightSink sink = collector.Sink();
                    const TextView language = b.Language();
                    Callbacks.HighlightCode(Callbacks.CodeUserData, language.Data, language.Length, b.Content.Text, b.Content.Length, 0, &sink);
                    *out = collector.Spans;
                }

                void PaintText(Pos at, u32 textStart)
                {
                    const LayoutImpl::PlacedText placed = LayoutImpl::PlaceText(Target, at, Type, View, &Clip);
                    if (!placed) return;
                    const Block& b = Target->Blocks.Data[at.Block];
                    const RichText& rich = DocOps::CellAt(b, at);

                    const SArenaTemp scratch = SArena_BeginScratch();
                    SArray<TextCore::SpanInput> spans = SArray_Make<TextCore::SpanInput>(scratch.Arena, rich.SpanCount + 8);
                    LayoutImpl::CollectSpans(b, at.Row, rich, Type, &spans);
                    if (b.Kind == NodeKind::CodeBlock) AddCodeHighlights(b, scratch.Arena, &spans);
                    AddHighlights(textStart, rich.Length, &spans);

                    TextCore::FlattenedSpans flat = {};
                    if (rich.Length)
                        TextCore::FlattenSpans(scratch.Arena, 0, rich.Length, Type.Font, {}, spans.Data, spans.Count, false, &flat);
                    TextCore::PaintLayers layers = {};
                    flat.PaintInto(&layers);

                    Pos end = at;
                    end.Offset = rich.Length;
                    if (!Selected.IsEmpty() && Selected.High >= at && Selected.Low <= end)
                    {
                        layers.SelectionStart = SameCell(at, Selected.Low) ? Selected.Low.Offset : 0;
                        layers.SelectionEnd = SameCell(at, Selected.High) ? Selected.High.Offset : rich.Length;
                        layers.SelectionColor = Theme::GetColor(Theme::ColorToken::Selection);
                        layers.MarkSelectionNewline = Selected.High > end;
                    }

                    u32 firstLine = 0;
                    u32 lastLine = 0;
                    TextCore::VisibleLines(placed.Text, &firstLine, &lastLine);
                    TextCore::PreparedLines prepared = {};
                    TextCore::PrepareLines(placed.Text.Layout, firstLine, lastLine, &prepared, scratch.Arena);
                    TextCore::DrawLines(placed.Text, prepared, Options.TextColor, Renderer::TextOverflow::Visible, layers);
                    TextCore::ReleasePreparedLines(&prepared);
                    SArena_EndScratch(scratch);
                }

                void PaintMarker(const Block& b, const BlockLayout& bl) const
                {
                    if (!DocOps::IsListKind(b.Kind)) return;
                    const Container item = {
                        .Kind = b.Kind == NodeKind::OrderedItem ? ContainerKind::Ordered : ContainerKind::Bullet,
                        .Parenthesis = b.Parenthesis,
                        .Number = b.Number,
                    };
                    const Opt<bool> checked = b.Kind == NodeKind::TaskItem ? Opt<bool>(b.Checked) : Opt<bool>{};
                    Style::DrawMarker(item, checked, LayoutImpl::MarkerRect(bl, Type, View), Type);
                }

                void PaintQuoteBars(u32 index, const Rect32& rect) const
                {
                    const Nesting& path = Target->Blocks.Data[index].Path;
                    const u32 continued = index ? path.SharedDepth(Target->Blocks.Data[index - 1].Path) : 0;
                    for (u32 level = 0; level < path.Depth; ++level)
                    {
                        if (path.IsList(level)) continue;
                        const i32 top = level < continued ? BlockRect(*Target, index - 1, View.Origin, View.ScrollY).Bottom : rect.Top;
                        Style::DrawQuoteBar(View.X(LayoutImpl::IndentOf(path.Outer(level), Type)), top, rect.Bottom);
                    }
                }

                void PaintImage(const Block& b, Rect32 rect, bool selected) const
                {
                    const ImageInfo image = LayoutImpl::ImageOf(b, Callbacks);
                    if (image.Width && image.Height) rect.Right = min(rect.Right, rect.Left + (i32)image.Width);
                    const TextView label = b.ImageAlt.Length ? b.ImageAlt : b.Image.Url.Length ? b.Image.Url : TextView{ S("Image"), 5 };
                    Style::DrawPicture(image.Handle, rect, Type, label.Data, label.Length, selected);
                }

                void PaintCodePanel(u32 index, const Rect32& rect) const
                {
                    const bool renaming = Options.Editable && Target->Sel.Focus.Block == index;
                    const TextView language = renaming ? TextView{} : Target->Blocks.Data[index].Language();
                    Style::DrawCodePanel(rect, Type, language.Data, language.Length);
                }

                void PaintTable(u32 index, Rect32 rect)
                {
                    const Block& b = Target->Blocks.Data[index];
                    const BlockLayout& bl = Target->Layouts.Data[index];
                    using Token = Theme::ColorToken;
                    const f32 radius = max(2.0f, (f32)ControlCornerRadius() * 0.75f);
                    const Color border = Theme::GetColor(Token::Border);
                    const auto rowTop = [&](u32 row) { return rect.Top + (i32)roundf(bl.RowTops[row]); };
                    const auto colLeft = [&](u32 col) { return rect.Left + (i32)roundf(bl.ColLefts[col]); };

                    u32 first = 0;
                    while (first < bl.RowCount && rowTop(first + 1) < Clip.Top) ++first;
                    u32 end = first;
                    while (end < bl.RowCount && rowTop(end) <= Clip.Bottom) ++end;

                    Renderer::FillRect({ rect.Left, rect.Top, rect.Right, rowTop(1) }, Theme::GetColor(Token::SurfaceSubtle), radius, radius, 0.0f, 0.0f);
                    const Pos focus = Target->Sel.Focus;
                    if (Options.Focused && focus.Block == index && focus.Row < bl.RowCount && focus.Col < bl.ColCount)
                        Renderer::FillRect({ colLeft(focus.Col), rowTop(focus.Row), colLeft(focus.Col + 1), rowTop(focus.Row + 1) }, Theme::GetColor(Token::AccentSubtle));
                    for (u32 r = max(1u, first); r < end; ++r)
                        Renderer::FillRect({ rect.Left, rowTop(r), rect.Right, rowTop(r) + 1 }, r == 1 ? Theme::GetColor(Token::BorderStrong) : border);
                    for (u32 c = 1; c < bl.ColCount; ++c)
                        Renderer::FillRect({ colLeft(c), rect.Top, colLeft(c) + 1, rect.Bottom }, border);
                    Renderer::DrawRect(rect, border, 1, radius, radius, radius, radius);

                    u32 textStart = Highlights.Count ? PosToOffset(*Target, { .Block = index, .Row = first }) : 0;
                    for (u32 r = first; r < end; ++r)
                    {
                        for (u32 c = 0; c < bl.ColCount; ++c)
                        {
                            PaintText({ .Block = index, .Row = r, .Col = c }, textStart);
                            textStart += b.Table.Cell(r, c).Length + 1;
                        }
                    }
                }

                void PaintBlock(u32 index)
                {
                    const Pos start = { .Block = index };
                    const Block& b = Target->Blocks.Data[index];
                    LayoutImpl::EnsureLayout(Target, start, Type);
                    const Rect32 rect = BlockRect(*Target, index, View.Origin, View.ScrollY);
                    if (rect.Bottom < Clip.Top || rect.Top > Clip.Bottom) return;

                    PaintQuoteBars(index, rect);
                    PaintMarker(b, Target->Layouts.Data[index]);

                    const bool selected = Selected.Low <= start && Selected.High > start;
                    switch (b.Kind)
                    {
                    case NodeKind::Rule:
                        if (selected) Renderer::FillRect(rect, Theme::GetColor(Theme::ColorToken::Selection));
                        Style::DrawRule(rect);
                        return;
                    case NodeKind::Image: PaintImage(b, rect, selected); return;
                    case NodeKind::Table: PaintTable(index, rect); return;
                    case NodeKind::CodeBlock: PaintCodePanel(index, rect); break;
                    default: break;
                    }
                    PaintText(start, Highlights.Count ? PosToOffset(*Target, start) : 0);
                }
            };
        }

        void Paint(Doc* doc, const Typography& type, const PaintOptions& options, const RenderCallbacks& callbacks,
            Rect32 contentOrigin, Rect32 clipRect, f32 scrollY)
        {
            if (!doc || !doc->Blocks.Count || doc->Layouts.Count != doc->Blocks.Count) return;

            const LayoutImpl::Viewpoint view = { contentOrigin, scrollY };
            const f32 visTop = max(0.0f, scrollY + (f32)(clipRect.Top - contentOrigin.Top) - type.LineHeight());
            const f32 visBottom = scrollY + (f32)(clipRect.Bottom - contentOrigin.Top) + type.LineHeight();
            u32 first = 0;
            u32 last = 0;
            VisibleBlockRange(*doc, visTop, visBottom - visTop, &first, &last);

            if (options.Placeholder && options.Placeholder[0] && doc->Blocks.Count == 1 && DocOps::IsEmptyParagraph(doc->Blocks.Data[0]))
            {
                const LayoutImpl::PlacedText placed = LayoutImpl::PlaceText(doc, {}, type, view);
                Renderer::DrawString(SString_FromCStr(GetArena(), options.Placeholder), placed.Rect, Theme::GetColor(Theme::ColorToken::TextMuted), type.Font,
                    Renderer::TextAlign::TopLeft, Renderer::TextOverflow::Ellipsis);
            }

            const SArenaTemp scratch = SArena_BeginScratch(GetArena());
            Painter painter = {
                .Target = doc,
                .Type = type,
                .Options = options,
                .Callbacks = callbacks,
                .View = view,
                .Clip = clipRect,
                .Selected = SelectionBounds(*doc),
            };
            painter.CollectHighlights(first, last, scratch.Arena);
            for (u32 i = first; i <= last; ++i) painter.PaintBlock(i);
            SArena_EndScratch(scratch);

            if (!options.Focused || !options.ShowCaret) return;
            const Rect32 caret = CaretRect(doc, doc->Sel.Focus, type, contentOrigin, scrollY);
            if (caret.Bottom >= clipRect.Top && caret.Top <= clipRect.Bottom)
                Renderer::FillRect({ caret.Left, caret.Top, max(caret.Left + 2, caret.Right), caret.Bottom }, Theme::GetColor(Theme::ColorToken::Text));
        }
    }
}
