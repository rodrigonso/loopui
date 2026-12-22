#include "tests/unit/support.h"
#include "loopui/core/perf_internal.h"
#include "loopui/ui/components/internal/markdown_edits.h"

namespace UnitTests
{
    using namespace UI::MarkdownCore;

    namespace
    {
        struct Writer
        {
            SArray<SChar> Text = SArray_Make<SChar>(g_arena, 256);

            void Add(SChar c) { SArray_Push(&Text, c); }
            void Add(const SChar* text)
            {
                while (*text) Add(*text++);
            }
            const SChar* Finish()
            {
                Add((SChar)0);
                return Text.Data;
            }
        };

        const SChar* TagOf(InlineKind kind)
        {
            switch (kind)
            {
            case InlineKind::Emphasis: return S("i");
            case InlineKind::Strong: return S("b");
            case InlineKind::Strike: return S("s");
            case InlineKind::Code: return S("c");
            case InlineKind::Link: return S("a");
            case InlineKind::Image: return S("img");
            default: return nullptr;
            }
        }

        void WriteInlines(Writer* out, Document* document, const SChar* text, const Line& line, u32 index)
        {
            const InlineBlock inlines = InlinesOf(document, text, index);
            const u32 end = line.Start + line.TextEnd;
            for (u32 at = line.Start + line.TextStart; at <= end; ++at)
            {
                bool hidden = at == end;
                for (u32 i = inlines.Count; i--;)
                {
                    const Inline& item = inlines.Items[i];
                    hidden = hidden || (at >= item.Start && at < item.TextStart) || (at >= item.TextEnd && at < item.End) || (item.Kind == InlineKind::Entity && at >= item.Start && at < item.End);
                    if (item.TextEnd != at || !TagOf(item.Kind)) continue;
                    out->Add(S("</"));
                    out->Add(TagOf(item.Kind));
                    out->Add(u'>');
                }
                for (u32 i = 0; i < inlines.Count; ++i)
                {
                    const Inline& item = inlines.Items[i];
                    if (item.Kind == InlineKind::Entity && item.Start == at) out->Add(item.Char);
                    if (item.TextStart != at || !TagOf(item.Kind)) continue;
                    out->Add(u'<');
                    out->Add(TagOf(item.Kind));
                    if (item.UrlEnd > item.UrlStart) out->Add(u'=');
                    for (u32 url = item.UrlStart; url < item.UrlEnd; ++url) out->Add(text[url]);
                    out->Add(u'>');
                }
                if (!hidden) out->Add(text[at]);
            }
        }

        void WriteLine(Writer* out, Document* document, const SChar* text, u32 index)
        {
            constexpr const SChar* c_kinds[] = { S(""), S("p"), S("h"), S("="), S("rule"), S("open"), S("close"), S("code"), S("th"), S("t-"), S("td"), S("def"), S("?") };
            const Line line = document->Lines.Data[index];
            for (u32 i = 0; i < line.Depth; ++i)
            {
                const Container& container = line.Containers[i];
                SChar number[16];
                SStr_Format(number, container.Parenthesis ? S("%u)") : S("%u."), (u32)container.Number);
                if (container.Kind == ContainerKind::Quote) out->Add(u'>');
                else if (i < line.FirstOpened) out->Add(u'_');
                else out->Add(container.Kind == ContainerKind::Bullet ? S("-") : number);
            }
            if (line.Task) out->Add(line.Checked ? S("[x]") : S("[ ]"));
            if (line.Continues) out->Add(u'+');
            out->Add(c_kinds[(u32)line.Kind]);
            if (line.Kind == BlockKind::Heading) out->Add((SChar)(u'0' + line.Level));
            if (line.TextStart == line.TextEnd) return;
            out->Add(u' ');
            WriteInlines(out, document, text, line, index);
            if (line.HardBreak) out->Add(S("<br>"));
        }

        void ExpectText(const SChar* actual, const SChar* expected)
        {
            if (Expect(SStr_Compare(actual, expected) == 0, "the text is as expected")) return;
            char text[1024];
            SStr_ToUtf8(expected, SStr_Length(expected) + 1, text, sizeof(text));
            printf("--- expected\n%s\n", text);
            SStr_ToUtf8(actual, SStr_Length(actual) + 1, text, sizeof(text));
            printf("--- actual\n%s\n", text);
        }

        void Parse(Document* document, const SChar* source, u32 length, bool streaming = false)
        {
            Release(document);
            Update(document, source, length, { 0, 0, length }, streaming);
        }

        void ExpectReads(const SChar* source, const SChar* expected, bool streaming = false)
        {
            Document document = {};
            Parse(&document, source, SStr_Length(source), streaming);
            Writer out = {};
            for (u32 i = 0; i < document.Lines.Count; ++i)
            {
                if (i) out.Add(u'\n');
                WriteLine(&out, &document, source, i);
            }
            Release(&document);
            ExpectText(out.Finish(), expected);
        }

        void ExpectInline(const SChar* source, const SChar* expected, bool streaming = false)
        {
            Writer line = {};
            line.Add(S("p "));
            line.Add(expected);
            ExpectReads(source, line.Finish(), streaming);
        }
    }

    void Markdown_BlockMarkers_StartAndEndBlocks()
    {
        ExpectReads(S("# One\n###### Six ##\n####### no\n#no\n#"), S("h1 One\nh6 Six\np ####### no\n+p #no\nh1"));
        ExpectReads(S("Title\n=====\ntwo\nlines\n---\n---"), S("h1 Title\n+= =====\nh2 two\n+h2 lines\n+= ---\nrule ---"));
        ExpectReads(S("***\n- - -\n__\ntext\n***"), S("rule ***\nrule - - -\np __\n+p text\nrule ***"));
        ExpectReads(S("```c++\n# code\n\n``\n````\nafter"), S("open c++\n+code # code\n+code\n+code ``\n+close\np after"));
        ExpectReads(S("~~~\n```\n~~~"), S("open\n+code ```\n+close"));
        ExpectReads(S("text\n    more\n\n    code\n\tcode"), S("p text\n+p more\n\ncode code\n+code code"));
        ExpectReads(S("<b>x</b>"), S("p <b>x</b>"));
        ExpectReads(S("# a\r\nb\r\n"), S("h1 a\np b\n"));
    }

    void Markdown_ListsAndQuotes_NestByIndentation()
    {
        ExpectReads(S("- a\n  b\nlazy\n- c\n\n  d\n\ne"), S("-p a\n_+p b\n_+p lazy\n-p c\n_\n_p d\n_\np e"));
        ExpectReads(S("1. a\n1. b\n   - c\n5. d\n1) e"), S("1.p a\n2.p b\n_-p c\n3.p d\n1)p e"));
        ExpectReads(S("text\n2. no\n- yes\n-"), S("p text\n+p 2. no\n-p yes\n-"));
        ExpectReads(S("a\n- \nb\n1. "), S("p a\n-\np b\n1."));
        ExpectReads(S("-\n\n  apart"), S("-\n\np apart"));
        ExpectReads(S("> a\nlazy\n> > b\n\n> c\nd\n---"), S(">p a\n>+p lazy\n>>p b\n\n>p c\n>+p d\nrule ---"));
        ExpectReads(S("- > a\n  > b\n- ```\n  x\ny"), S("->p a\n_>+p b\n-open\n_+code x\np y"));
        ExpectReads(S("- [ ] a\n- [X] b\n- [x]c\n[ ] d"), S("-[ ]p a\n-[x]p b\n-p [x]c\n_+p [ ] d"));
        ExpectReads(S(">>>>>>>>> deep"), S(">>>>>>>>p > deep"));
    }

    void Markdown_Tables_NeedMatchingDelimiterRow()
    {
        ExpectReads(S("intro\na | b\n--|:-:\n1 | 2\nlast\n\nx"), S("p intro\nth a | b\n+t- --|:-:\n+td 1 | 2\n+td last\n\np x"));
        ExpectReads(S("a | b\n--|--|--"), S("p a | b\n+p --|--|--"));
        ExpectReads(S("| *a* |\n|-|\n# h"), S("th | <i>a</i> |\n+t- |-|\nh1 h"));

        const SChar* source = S("| a \\| b | | c");
        Document document = {};
        Parse(&document, source, SStr_Length(source));
        TextRange cells[MaxColumns] = {};
        Expect(SplitCells(source, document.Lines.Data[0], cells) == 3, "an escaped bar stays in its cell");
        Expect(cells[0].Start == 2 && cells[0].End == 8 && cells[1].Start == cells[1].End && cells[2].Start == 13, "cells are trimmed");
        const auto columns = [&](u32 count)
        {
            SChar table[MaxColumns * 4 + 8];
            u32 length = 0;
            for (const SChar* part : { S("a|"), S("-|") })
            {
                for (u32 i = 0; i < count; ++i, length += 2) memcpy(table + length, part, 2 * sizeof(SChar));
                table[length++] = u'\n';
            }
            Parse(&document, table, length);
            return document.Lines.Data[0].Kind == BlockKind::TableHeader ? document.Lines.Data[0].Level : 0;
        };
        Expect(columns(MaxColumns) == MaxColumns && columns(MaxColumns + 1) == 0, "a table with too many columns is text");
        Release(&document);
    }

    void Markdown_InlineMarkers_PairByCommonMarkRules()
    {
        ExpectInline(S("*a* **b** ***c*** ~~d~~ ~e~"), S("<i>a</i> <b>b</b> <i><b>c</b></i> <s>d</s> <s>e</s>"));
        ExpectInline(S("**a *b* c** *a **b** c*"), S("<b>a <i>b</i> c</b> <i>a <b>b</b> c</i>"));
        ExpectInline(S("snake_case_name _a_ 2 * 3 * 4 *open"), S("snake_case_name <i>a</i> 2 * 3 * 4 *open"));
        ExpectInline(S("*a _b* c_ **a*"), S("<i>a _b</i> c_ *<i>a</i>"));
        ExpectInline(S("`a *b*` ``c ` d`` ` e ` `open"), S("<c>a *b*</c> <c>c ` d</c> <c>e</c> `open"));
        ExpectInline(S("\\*a\\* \\q &amp; &#65; &#x42; &nope; &copy"), S("*a* \\q & A B &nope; &copy"));
        ExpectReads(S("a  \nb\\\nc \nd"), S("p a<br>\n+p b<br>\n+p c\n+p d"));
        ExpectReads(S("> *a\n> b*"), S(">p <i>a\n>+p b</i>"));
    }

    void Markdown_Links_ResolveInlineAndDefinedTargets()
    {
        ExpectInline(S("[a *b*](url \"title\") [c](<a b>)"), S("<a=url>a <i>b</i></a> <a=a b>c</a>"));
        ExpectInline(S("![alt](pic.png) [![x](y)](z)"), S("<img=pic.png>alt</img> <a=z><img=y>x</img></a>"));
        ExpectInline(S("[a [b](c) d](e) [f](g(h)i)"), S("[a <a=c>b</a> d](e) <a=g(h)i>f</a>"));
        ExpectInline(S("<https://a.b> <me@a.b> <b> see https://a.b/c_(d). (www.a.b)"),
            S("<a=https://a.b>https://a.b</a> <a=me@a.b>me@a.b</a> <b> see <a=https://a.b/c_(d)>https://a.b/c_(d)</a>. (<a=www.a.b>www.a.b</a>)"));
        ExpectInline(S("*[a*](b) [no] [no](open"), S("*<a=b>a*</a> [no] [no](open"));
        ExpectReads(S("[One]: url 'title'\n[one]: other\n\n[one] [text][ONE] [One][] [two]"),
            S("def [One]: url 'title'\ndef [one]: other\n\np <a=url>one</a> <a=url>text</a> <a=url>One</a> [two]"));
    }

    void Markdown_StreamedEnd_ShowsNoHalfFinishedMarkers()
    {
        for (const SChar* undecided : { S("#"), S("-"), S("1."), S("---"), S("``"), S("|"), S("> ##") }) ExpectReads(undecided, undecided[0] == u'>' ? S(">?") : S("?"), true);
        ExpectReads(S("text\n--"), S("p text\n?"), true);
        ExpectReads(S("```\na\n``"), S("open\n+code a\n+?"), true);
        for (const SChar* bold : { S("**bold"), S("**bold*"), S("**bold**"), S("**bold**\n") })
            ExpectReads(bold, SStr_Length(bold) == 9 ? S("p <b>bold</b>\n") : S("p <b>bold</b>"), true);
        ExpectInline(S("a *b **c"), S("a <i>b <b>c</b></i>"), true);
        ExpectInline(S("a `b"), S("a <c>b</c>"), true);
        ExpectInline(S("a [b](htt"), S("a <a>b</a>"), true);
        ExpectReads(S("**open\n\n**next"), S("p **open\n\np <b>next</b>"), true);
    }

    void Markdown_RandomEdits_MatchFullParseAndReportEveryChange()
    {
        constexpr const SChar* c_pieces[] = { S("\n"), S("\n"), S("\n\n"), S("  "), S("    "), S("- "), S("1. "), S("> "), S("# "), S("```"), S("---"), S("\n===\n"),
            S("|"), S("\n-|-\n"), S("a | b"), S("*"), S("**"), S("`"), S("["), S("]"), S("](u)"), S("[a]"), S("\n\n[a]: u\n"), S("[ ] "), S("word"), S("word "), S("\\") };
        constexpr u32 c_capacity = 600;
        u32 seed = 7;
        const auto random = [&](u32 limit)
        {
            seed = seed * 1664525u + 1013904223u;
            return (seed >> 8) % limit;
        };

        for (u32 round = 0; round < 60; ++round)
        {
            const SArenaTemp temp = SArena_BeginTemp(g_arena);
            const bool streaming = round % 3 == 0;
            SChar text[c_capacity + 64] = {};
            u32 length = 0;
            Document document = {};
            Update(&document, text, 0, {}, streaming);
            for (u32 step = 0; step < 120; ++step)
            {
                const SArenaTemp stepTemp = SArena_BeginTemp(g_arena);
                const u32 oldCount = document.Lines.Count;
                const SChar** looks = SArena_PushArrayRaw<const SChar*>(g_arena, oldCount);
                for (u32 i = 0; i < oldCount; ++i)
                {
                    Writer out = {};
                    WriteLine(&out, &document, text, i);
                    looks[i] = out.Finish();
                }

                const SChar* piece = c_pieces[random(_countof(c_pieces))];
                Edit edit = { .Start = streaming ? length : random(length + 1), .NewLength = SStr_Length(piece) };
                if (length + edit.NewLength > c_capacity || (!streaming && random(4) == 0))
                {
                    edit = { .Start = random(length + 1) };
                    edit.OldLength = min(random(30), length - edit.Start);
                    piece = S("");
                }
                memmove(text + edit.Start + edit.NewLength, text + edit.Start + edit.OldLength, sizeof(SChar) * (length - edit.Start - edit.OldLength));
                memcpy(text + edit.Start, piece, sizeof(SChar) * edit.NewLength);
                length += edit.NewLength - edit.OldLength;

                const LineRange changed = Update(&document, text, length, edit, streaming);
                Document whole = {};
                Update(&whole, text, length, { 0, 0, length }, streaming);
                bool same = whole.Lines.Count == document.Lines.Count && whole.Definitions.Count == document.Definitions.Count;
                for (u32 i = 0; i < whole.Lines.Count && same; ++i) same = whole.Lines.Data[i] == document.Lines.Data[i];
                bool reported = changed.First < changed.End && changed.End <= document.Lines.Count;
                for (u32 i = 0; i < document.Lines.Count && same && reported; ++i)
                {
                    if (i >= changed.First && i < changed.End) continue;
                    Writer out = {};
                    WriteLine(&out, &document, text, i);
                    const u32 old = i < changed.First ? i : i + oldCount - document.Lines.Count;
                    reported = old < oldCount && SStr_Compare(out.Finish(), looks[old]) == 0;
                }
                Release(&whole);
                SArena_EndTemp(stepTemp);
                if (Expect(same, "an edit leaves the same lines as a full parse") && Expect(reported, "every line that looks different is reported")) continue;
                char source[c_capacity * 2] = {};
                SStr_ToUtf8(text, length, source, sizeof(source));
                printf("--- after %u..+%u-%u, changed %u..%u\n%s\n", edit.Start, edit.NewLength, edit.OldLength, changed.First, changed.End, source);
                Release(&document);
                return;
            }
            Release(&document);
            SArena_EndTemp(temp);
        }
    }

    void Markdown_LocalEdit_ParsesOnlyTheBlock()
    {
        Writer source = {};
        for (u32 i = 0; i < 2000; ++i) source.Add(S("# Title\n\nSome *text*\nover lines\n\n- item\n\n"));
        for (u32 i = 0; i < 500; ++i) source.Add(S("a long *paragraph\n"));
        const u32 length = source.Text.Count;
        source.Finish();
        Document document = {};
        Parse(&document, source.Text.Data, length);

        const auto parsedLines = [&](u32 at)
        {
            Perf::Enable(true);
            Perf::Reset();
            const LineRange changed = Update(&document, source.Text.Data, length, { at, 1, 1 });
            Expect(changed.End - changed.First <= 2, "only the block changes");
            const u64 lines = Perf::Get(Perf::Counter::MarkdownLines);
            Perf::Enable(false);
            return lines;
        };
        Expect(parsedLines(document.Lines.Data[7000 + 2].Start) <= 4, "an edit stops after its block");
        Expect(InlinesOf(&document, source.Text.Data, 14100).Lines.First == 14100 && document.Inlines.Lines.End == 14101, "a long paragraph is styled by line");
        Release(&document);
    }

    void Markdown_HostileInput_StaysLinear()
    {
        constexpr const SChar* c_pieces[] = { S("["), S("![[a](b)"), S("*a_ "), S("**a *a "), S("`a``b"), S("[a](b \""), S("<a"), S("&a"), S("a**b"), S("~a~~b") };
        for (const SChar* piece : c_pieces)
        {
            const SArenaTemp temp = SArena_BeginTemp(g_arena);
            Writer source = {};
            for (u32 i = 0; i < 50000; ++i) source.Add(piece);
            const u32 length = source.Text.Count;
            source.Finish();
            Document document = {};
            Parse(&document, source.Text.Data, length);
            Expect(InlinesOf(&document, source.Text.Data, 0).Lines.End == 1, "the line is parsed");
            Release(&document);
            SArena_EndTemp(temp);
        }
    }

    namespace
    {
        using namespace UI::MarkdownEdits;

        bool g_hideMarkers = false;

        template <typename Command> void ExpectEdit(const SChar* source, const SChar* expected, Command&& command)
        {
            Writer text = {};
            Selection selection = {};
            bool marked = false;
            for (const SChar* c = source; *c; ++c)
            {
                if (*c == u'|') selection.Cursor = text.Text.Count;
                else if (*c == u'^') selection.Mark = text.Text.Count;
                else text.Add(*c);
                marked = marked || *c == u'^';
            }
            if (!marked) selection.Mark = selection.Cursor;
            const u32 length = text.Text.Count;
            const SChar* chars = text.Finish();

            Document document = {};
            Update(&document, chars, length, { 0, 0, length }, false);
            const Opt<Change> change = command(Source{ &document, chars, length, g_hideMarkers }, selection);
            Release(&document);
            if (!expected || !change)
            {
                ExpectText(change ? S("(changed)") : S("(unchanged)"), expected ? expected : S("(unchanged)"));
                return;
            }

            Writer result = {};
            for (u32 i = 0; i < change->Start; ++i) result.Add(chars[i]);
            for (u32 i = 0; i < change->Length; ++i) result.Add(change->Text[i]);
            for (u32 i = change->End; i < length; ++i) result.Add(chars[i]);
            Writer actual = {};
            for (u32 i = 0; i <= result.Text.Count; ++i)
            {
                if (i == change->After.Cursor) actual.Add(u'|');
                if (i == change->After.Mark && !change->After.IsEmpty()) actual.Add(u'^');
                if (i < result.Text.Count) actual.Add(result.Text.Data[i]);
            }
            ExpectText(actual.Finish(), expected);
        }

        void ExpectBreak(const SChar* source, const SChar* expected)
        {
            ExpectEdit(source, expected, [](const Source& from, Selection selection) { return BreakLine(from, selection, g_arena); });
        }

        void ExpectDelete(const SChar* source, const SChar* expected, bool forward = false)
        {
            ExpectEdit(source, expected, [=](const Source& from, Selection selection) { return Delete(from, selection, forward, g_arena); });
        }

        void ExpectNest(const SChar* source, const SChar* expected, bool inward = true)
        {
            ExpectEdit(source, expected, [=](const Source& from, Selection selection) { return Nest(from, selection, inward, g_arena); });
        }

        void ExpectToggle(InlineKind kind, const SChar* source, const SChar* expected)
        {
            ExpectEdit(source, expected, [=](const Source& from, Selection selection) { return ToggleInline(from, selection, kind, g_arena); });
        }

        void ExpectType(const SChar* typed, const SChar* source, const SChar* expected, Opt<Formats> formats = {})
        {
            ExpectEdit(source, expected, [=](const Source& from, Selection selection) { return Replace(from, selection, typed, SStr_Length(typed), formats, g_arena); });
        }

        void ExpectCopy(const SChar* source, const SChar* expected)
        {
            ExpectEdit(source, nullptr, [=](const Source& from, Selection selection)
            {
                ExpectText(Copy(from, selection, g_arena), expected);
                return Opt<Change>{};
            });
        }

        void ExpectExcerpt(const SChar* marked, const SChar* expected)
        {
            Writer text = {};
            Selection selection = {};
            bool found = false;
            for (const SChar* c = marked; *c; ++c)
            {
                if (*c != u'^') text.Add(*c);
                else (found ? selection.Cursor : selection.Mark) = text.Text.Count;
                found = found || *c == u'^';
            }
            const u32 length = text.Text.Count;
            const SChar* chars = text.Finish();
            Document document = {};
            Update(&document, chars, length, { 0, 0, length }, false);
            ExpectText(Excerpt({ &document, chars, length, true }, selection, g_arena), expected);
            Release(&document);
        }

        void ExpectStops(const SChar* source, const SChar* expected)
        {
            ExpectEdit(source, nullptr, [=](const Source& from, Selection)
            {
                Writer actual = {};
                for (u32 i = 0; i <= from.Length; ++i)
                {
                    if (CaretStop(from, i) == i) actual.Add(u'|');
                    if (i < from.Length) actual.Add(from.Text[i]);
                }
                ExpectText(actual.Finish(), expected);
                return Opt<Change>{};
            });
        }

        void ExpectHeading(u32 level, const SChar* source, const SChar* expected)
        {
            ExpectEdit(source, expected, [=](const Source& from, Selection selection) { return SetHeading(from, selection, level, g_arena); });
        }
    }

    void Markdown_EnterKey_ContinuesOrEndsContainers()
    {
        ExpectBreak(S("text|"), nullptr);
        ExpectBreak(S("- one|"), S("- one\n- |"));
        ExpectBreak(S("- one| two"), S("- one\n- |two"));
        ExpectBreak(S("- a^bc|d"), S("- a\n- |d"));
        ExpectBreak(S("9) nine|"), S("9) nine\n10) |"));
        ExpectBreak(S("- [x] done|"), S("- [x] done\n- [ ] |"));
        ExpectBreak(S("> quote|"), S("> quote\n> |"));
        ExpectBreak(S("> 1.  a\n>     - b|"), S("> 1.  a\n>     - b\n>     - |"));
        ExpectBreak(S("- > a|"), S("- > a\n  > |"));
        ExpectBreak(S("- a\n\n  b|"), S("- a\n\n  b\n- |"));
        ExpectBreak(S("- ```\n  code|"), S("- ```\n  code\n  |"));
        ExpectBreak(S("- a\n- |"), S("- a\n\n|"));
        ExpectBreak(S("- a\n  - |"), S("- a\n- |"));
        ExpectBreak(S("- a\n  - [ ] |"), S("- a\n- [ ] |"));
        ExpectBreak(S("- [ ] |"), S("|"));
        ExpectBreak(S("> a\n> |"), S("> a\n\n|"));
        ExpectBreak(S("> - a\n> - |"), S("> - a\n>\n> |"));
        ExpectBreak(S("- a\n|"), nullptr);
    }

    void Markdown_DeleteKeys_TakeHiddenMarkersWhole()
    {
        ExpectDelete(S("a\n|b"), nullptr);
        ExpectDelete(S("- a|b"), nullptr);
        ExpectDelete(S("- |a"), S("|a"));
        ExpectDelete(S("- [x] |a"), S("|a"));
        ExpectDelete(S("a\n- |b"), S("a\n\n|b"));
        ExpectDelete(S("- a\n  - |b"), S("- a\n\n  |b"));
        ExpectDelete(S("> > |a"), S("> |a"));
        ExpectDelete(S("- a\n  |b"), S("- a|b"));
        ExpectDelete(S("> a\n> |b"), S("> a|b"));

        ExpectDelete(S("    |code"), S("|code"));
        ExpectDelete(S("- a|\n- b"), S("- a|b"), true);
        ExpectDelete(S("a|\nb"), nullptr, true);
        ExpectDelete(S("- a|"), nullptr, true);
    }

    void Markdown_NestedItem_MovesWithItsContents()
    {
        ExpectNest(S("text|"), nullptr);
        ExpectNest(S("- a|"), nullptr);
        ExpectNest(S("- a\n- b|\n  - c\n\n  d\n- e"), S("- a\n  - b|\n    - c\n\n    d\n- e"));
        ExpectNest(S("1. a\n2. ^b\n3. |c"), S("1. a\n   1. ^b\n   2. |c"));
        ExpectNest(S("> - a\n> - b|"), S("> - a\n>   - b|"));
        ExpectNest(S("- a\n- |"), S("- a\n  - |"));
        ExpectNest(S("- a\n- [ ] |"), S("- a\n  - [ ] |"));
        ExpectNest(S("- a|"), nullptr, false);
        ExpectNest(S("- a\n  - b|\n    - c"), S("- a\n- b|\n  - c"), false);
        ExpectNest(S("> - a\n>   - b|"), S("> - a\n> - b|"), false);
        ExpectNest(S("> - |a"), nullptr, false);
    }

    void Markdown_InlineFormat_TogglesAroundSelection()
    {
        ExpectToggle(InlineKind::Strong, S("a ^word| b"), S("a **^word|** b"));
        ExpectToggle(InlineKind::Strong, S("a **^word|** b"), S("a ^word| b"));
        ExpectToggle(InlineKind::Strong, S("a wo|rd b"), S("a **wo|rd** b"));
        ExpectToggle(InlineKind::Strong, S("a **wo|rd** b"), S("a wo|rd b"));
        ExpectToggle(InlineKind::Strong, S("**a ^word| b**"), S("**a** ^word| **b**"));
        ExpectToggle(InlineKind::Strong, S("**^word| b**"), S("^word| **b**"));
        ExpectToggle(InlineKind::Strong, S("***a ^b|***"), S("***a** ^b|*"));
        ExpectToggle(InlineKind::Strong, S("**a *b^c|d* e**"), S("a *b^c|d* e"));
        ExpectToggle(InlineKind::Strong, S("a^ word |b"), S("a^ **word** |b"));
        ExpectToggle(InlineKind::Strong, S("^a **b** c|"), S("**^a b c|**"));
        ExpectToggle(InlineKind::Strong, S("^one\n\n- two|"), S("**^one**\n\n- **two|**"));
        ExpectToggle(InlineKind::Strong, S("^**one**\n\ntwo|"), S("**^one**\n\n**two|**"));
        ExpectToggle(InlineKind::Strong, S("a `b^c|d` e"), S("a **`b^c|d`** e"));
        ExpectToggle(InlineKind::Strong, S("|"), S("**|**"));
        ExpectToggle(InlineKind::Strong, S("**|**"), S("|"));
        ExpectToggle(InlineKind::Emphasis, S("**|**"), S("***|***"));
        ExpectToggle(InlineKind::Emphasis, S("***|***"), S("**|**"));
        ExpectToggle(InlineKind::Code, S("^x|"), S("`^x|`"));
        ExpectToggle(InlineKind::Link, S("^site|"), S("[site](|)"));
        ExpectToggle(InlineKind::Link, S("|"), S("[|]()"));
        ExpectToggle(InlineKind::Link, S("[si|te](url)"), S("si|te"));
        ExpectToggle(InlineKind::Strong, S("```\n^x|\n```"), nullptr);
    }

    void Markdown_HeadingCommand_ReplacesEitherSyntax()
    {
        ExpectHeading(2, S("te|xt"), S("## te|xt"));
        ExpectHeading(2, S("# te|xt #"), S("## te|xt"));
        ExpectHeading(2, S("## te|xt"), S("te|xt"));
        ExpectHeading(0, S("## te|xt"), S("te|xt"));
        ExpectHeading(0, S("te|xt"), nullptr);
        ExpectHeading(3, S("|"), S("### |"));
        ExpectHeading(3, S("- a|"), S("- ### a|"));
        ExpectHeading(3, S("two\nli|nes\n===\nb"), S("### two li|nes\nb"));
        ExpectHeading(1, S("^a\n\nb|"), S("# ^a\n\n# b|"));
    }

    void Markdown_HiddenMarkers_LeaveOneCaretStop()
    {
        g_hideMarkers = true;
        ExpectStops(S("a **b** c"), S("|a| |**b|** |c|"));
        ExpectStops(S("***b*** c"), S("|***b|*** |c|"));
        ExpectStops(S("`b` [t](u)"), S("|`b`| |[t](u)|"));
        ExpectStops(S("# Hi"), S("# |H|i|"));
        ExpectStops(S("#"), S("|#|"));
        ExpectStops(S("***"), S("***|"));
        ExpectStops(S("a&amp;\\*"), S("|a|&amp;|\\*|"));
        ExpectStops(S("**b*"), S("|*|*|b|*|"));
        g_hideMarkers = false;
        ExpectStops(S("- **b**"), S("- |*|*|b|*|*|"));
    }

    void Markdown_TextInHiddenMarkers_KeepsThemInPairs()
    {
        constexpr Formats strong = FormatOf(InlineKind::Strong);
        g_hideMarkers = true;
        ExpectType(S("x"), S("**bo|ld**"), nullptr);
        ExpectType(S(" "), S("`code|`"), nullptr);
        ExpectType(S(" "), S("**bold|**"), S("**bold** |"));
        ExpectType(S("w"), S("**bold** |"), S("**bold w|**"), strong);
        ExpectType(S("w"), S("**bold** |"), nullptr, (Formats)0);
        ExpectType(S("x"), S("a|"), S("a**x|**"), strong);
        ExpectType(S("x"), S("|**b**"), S("**x|b**"), strong);
        ExpectType(S("x"), S("**bold|**"), S("**bold**x|"), (Formats)0);
        ExpectType(S("x"), S("**bo|ld**"), S("**bo**x|**ld**"), (Formats)0);
        ExpectType(S("\n"), S("**bo|ld**"), S("**bo**\n|**ld**"));

        ExpectType(S("x"), S("**^bold|**"), S("**x|**"));
        ExpectType(S("x"), S("a^b **c|d**"), S("ax|**d**"));
        ExpectType(S(""), S("**^bold|** c"), S("| c"));
        ExpectType(S(""), S("**one ^two|**"), S("**one** |"));
        ExpectType(S(""), S("**^one| two**"), S("| **two**"));
        ExpectType(S(""), S("**a^b** c **d|e**"), nullptr);
        ExpectType(S(""), S("[te^xt](u) a|b"), S("[te|](u)b"));
        ExpectType(S(""), S("**a^b**\n\n*c|d*"), S("**a|***d*"));
        g_hideMarkers = false;
        ExpectType(S(" "), S("**bold|**"), nullptr);
    }

    void Markdown_CopiedPart_BringsItsMarkers()
    {
        g_hideMarkers = true;
        ExpectCopy(S("a ^plain| b"), S("plain"));
        ExpectCopy(S("**b^ol|d**"), S("**ol**"));
        ExpectCopy(S("**b^old** and *i|t*"), S("**old** and *i*"));
        ExpectCopy(S("^**a**| b"), S("**a**"));
        g_hideMarkers = false;
        ExpectCopy(S("**b^ol|d**"), S("ol"));
    }

    void Markdown_Excerpt_KeepsFormatsAndBlocks()
    {
        ExpectExcerpt(S("a^^ b"), S(""));
        ExpectExcerpt(S("a ^plain^ b"), S("plain"));
        ExpectExcerpt(S("**b^ol^d**"), S("**ol**"));
        ExpectExcerpt(S("a^ *b*\n^\nc"), S(" *b*"));
        ExpectExcerpt(S("a \\^*^ b"), S("\\*"));
        ExpectExcerpt(S("[li^nk^](url)"), S("[nk](url)"));
        ExpectExcerpt(S("<https://^example^.com>"), S("<https://example.com>"));

        ExpectExcerpt(S("## **^Ti^tle**"), S("**Ti**"));
        ExpectExcerpt(S("## **^Title^**"), S("## **Title**"));
        ExpectExcerpt(S("^Title^\n===\nb"), S("Title\n==="));
        ExpectExcerpt(S("## Ti^tle\n\ntext^"), S("## tle\n\ntext"));
        ExpectExcerpt(S("**bold^**\n\nnext^ one"), S("next"));
        ExpectExcerpt(S("- a\n  - [x] ^b\n    c\n  - d\n- ^e"), S("- [x] b\n  c\n- d"));
        ExpectExcerpt(S("- one ^two\n  - three^\n"), S("- two\n  - three"));
        ExpectExcerpt(S("> on^e\n> two\n>\n> - th^ree"), S("> e\n> two\n>\n> - th"));
        ExpectExcerpt(S("a^\n\n***\n\n^b"), S("***"));
    }

    void Markdown_Excerpt_BringsLinesItDependsOn()
    {
        ExpectExcerpt(S("> ```c\n> i^nt a;\n>   int^ b;\n> ```"), S("nt a;\n  int"));
        ExpectExcerpt(S("^```c\nint a;\n```^"), S("```c\nint a;\n```"));
        ExpectExcerpt(S("- x\n\n  ```c\n  int a;\n    in^t b;\n  ```\n  af^ter"), S("```c\nt b;\n```\naf"));
        ExpectExcerpt(S("be^fore\n~~~\na\nb^c\n~~~"), S("fore\n~~~\na\nb\n~~~"));
        ExpectExcerpt(S("be^fore\n~~~\na\nb^c"), S("fore\n~~~\na\nb"));
        ExpectExcerpt(S("a\n\n      co^de\n\nb^"), S("    de\n\nb"));

        ExpectExcerpt(S("| a | b |\n|---|---|\n| **o^n^e** | 2 |"), S("**n**"));
        ExpectExcerpt(S("| a | b |\n|---|---|\n| 1 | 2 |\n| o^ne | t^wo |\n| 3 | 4 |"), S("| a | b |\n|---|---|\n| one | two |"));
        ExpectExcerpt(S("| ^a | b^ |\n|---|---|\n| 1 | 2 |"), S("| a | b |\n|---|---|"));
        ExpectExcerpt(S("te^xt\n\n| a |\n|---|\n| 1^ |\n| 2 |"), S("xt\n\n| a |\n|---|\n| 1 |"));

        ExpectExcerpt(S("^[a] and [b][a]^ [c]\n\n[c]: x\n[a]: y"), S("[a] and [b][a]\n\n[a]: y"));
        ExpectExcerpt(S("see [th^is one]^\n\n> [this one]: y"), S("[this one]\n\n[this one]: y"));
        ExpectExcerpt(S("^[a]\n\n[a]: y^"), S("[a]\n\n[a]: y"));
    }

    void Markdown_KeysAtHiddenBlockMarkers_ActOnTheBlock()
    {
        g_hideMarkers = true;
        ExpectDelete(S("# |Hi"), S("|Hi"));
        ExpectDelete(S("a\n***|\nb"), S("a\n|\nb"));
        ExpectDelete(S("***\n|b"), S("|b"));
        ExpectDelete(S("a|\n***"), S("a|"), true);
        ExpectBreak(S("# |Hi"), S("\n|# Hi"));
        ExpectBreak(S("- # |Hi"), S("- \n- |# Hi"));
        ExpectBreak(S("- **a|b**"), S("- **a**\n- |**b**"));
        g_hideMarkers = false;
    }
}
