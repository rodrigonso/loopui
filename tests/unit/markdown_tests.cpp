#include "tests/unit/support.h"
#include "loopui/core/perf_internal.h"
#include "loopui/ui/components/internal/markdown_core.h"
#include <initializer_list>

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
            case InlineKind::Html: return S("html");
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
                    if (item.Kind == InlineKind::Entity && item.Start == at)
                    {
                        SChar units[3] = {};
                        SChar_EncodeUtf16(item.CodePoint, units);
                        out->Add(units);
                    }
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
            constexpr const SChar* c_kinds[] = { S(""), S("p"), S("h"), S("="), S("rule"), S("open"), S("close"), S("code"), S("th"), S("t-"), S("td"), S("html"), S("def"), S("?") };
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
        ExpectReads(S("<b>x</b>"), S("p <html><b></html>x<html></b></html>"));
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
        ExpectReads(S("a\n- |"), S("p a\n-p |"));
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
        ExpectInline(S("&#127881; &#x1F389; &#x10FFFF; &#x110000; &#xD83C;"), S("\U0001F389 \U0001F389 \U0010FFFF &#x110000; &#xD83C;"));
        ExpectReads(S("a  \nb\\\nc \nd"), S("p a<br>\n+p b<br>\n+p c\n+p d"));
        ExpectReads(S("> *a\n> b*"), S(">p <i>a\n>+p b</i>"));
    }

    void Markdown_Html_ReadsBlocksAndTags()
    {
        ExpectReads(S("<div>\n*a*\n\n*b*"), S("html <div>\n+html *a*\n\np <i>b</i>"));
        ExpectReads(S("text\n<!-- a\n\n  b --> c\nd"), S("p text\nhtml <!-- a\n+html\n+html   b --> c\np d"));
        ExpectReads(S("<pre>\n  a\n\n# b\n</pre>\n# c"), S("html <pre>\n+html   a\n+html\n+html # b\n+html </pre>\nh1 c"));
        ExpectReads(S("> <!-- a\nb"), S(">html <!-- a\np b"));
        ExpectReads(S("- <p>\n  a\n- b"), S("-html <p>\n_+html a\n-p b"));
        ExpectReads(S("<divide>\n<thinking>\n<!a>"), S("p <html><divide></html>\n+p <html><thinking></html>\nhtml <!a>"));

        ExpectInline(S("a<br>*b*<br/>"), S("a<html><br></html><i>b</i><html><br/></html>"));
        ExpectInline(S("x <a b='*' c=\"*\" d=e f> y </a >"), S("x <html><a b='*' c=\"*\" d=e f></html> y <html></a ></html>"));
        ExpectInline(S("x <!-- *a* --> <? *b* ?>"), S("x <html><!-- *a* --></html> <html><? *b* ?></html>"));
        ExpectInline(S("a < b > c <1> <a b=> <a b='c> \\<b> `<b>`"), S("a < b > c <1> <a b=> <a b='c> <b> <c><b></c>"));
        ExpectInline(S("<https://a.b>"), S("<a=https://a.b>https://a.b</a>"));
    }

    void Markdown_Links_ResolveInlineAndDefinedTargets()
    {
        ExpectInline(S("[a *b*](url \"title\") [c](<a b>)"), S("<a=url>a <i>b</i></a> <a=a b>c</a>"));
        ExpectInline(S("![alt](pic.png) [![x](y)](z)"), S("<img=pic.png>alt</img> <a=z><img=y>x</img></a>"));
        ExpectInline(S("[a [b](c) d](e) [f](g(h)i)"), S("[a <a=c>b</a> d](e) <a=g(h)i>f</a>"));
        ExpectInline(S("<https://a.b> <me@a.b> <b> see https://a.b/c_(d). (www.a.b)"),
            S("<a=https://a.b>https://a.b</a> <a=me@a.b>me@a.b</a> <html><b></html> see <a=https://a.b/c_(d)>https://a.b/c_(d)</a>. (<a=www.a.b>www.a.b</a>)"));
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

                const SChar* piece = c_pieces[random(LoopUI::ArrayCount(c_pieces))];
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
        constexpr const SChar* c_pieces[] = { S("["), S("![[a](b)"), S("*a_ "), S("**a *a "), S("`a``b"), S("[a](b \""), S("<a"), S("<!--"), S("<a b=\""), S("&a"), S("a**b"), S("~a~~b") };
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
        void ExpectExcerpt(const SChar* marked, const SChar* expected)
        {
            Writer text = {};
            u32 start = 0;
            u32 end = 0;
            bool found = false;
            for (const SChar* c = marked; *c; ++c)
            {
                if (*c != u'^') text.Add(*c);
                else (found ? end : start) = text.Text.Count;
                found = found || *c == u'^';
            }
            const u32 length = text.Text.Count;
            const SChar* chars = text.Finish();
            Document document = {};
            Update(&document, chars, length, { 0, 0, length }, false);
            ExpectText(Excerpt(&document, chars, start, end, g_arena), expected);
            Release(&document);
        }

        const SChar* SerializeToArena(const Wysiwyg::Doc* doc)
        {
            const SString s = Wysiwyg::Serialize(*doc, g_arena);
            const u32 len = SString_Length(s);
            SChar* z = SArena_PushArray<SChar>(g_arena, len + 1);
            if (len) memcpy(z, s.Data->Base, len * sizeof(SChar));
            z[len] = 0;
            return z;
        }

        const SChar* Normalized(const Wysiwyg::Doc* doc)
        {
            Wysiwyg::Doc plain = *doc;
            plain.Source = {};
            plain.SourceLength = 0;
            plain.CrlfEndings = false;
            plain.Origins = {};
            plain.Inlines = {};
            plain.Definitions = {};
            return SerializeToArena(&plain);
        }

        u32 EndOf(const SChar* text, u32 length, const SChar* word)
        {
            const u32 size = SStr_Length(word);
            for (u32 at = 0; at + size <= length; ++at)
                if (SStr_EqualsCounted(text + at, size, word, size)) return at + size;
            Expect(false, "the word is in the text");
            return 0;
        }

        Wysiwyg::Pos EndOf(const Wysiwyg::Doc& doc, const SChar* word)
        {
            const SString text = Wysiwyg::PlainText(doc, g_arena);
            return Wysiwyg::OffsetToPos(doc, EndOf(text.Data->Base, SString_Length(text), word));
        }

        void ExpectTyping(const SChar* source, std::initializer_list<const SChar*> words)
        {
            Wysiwyg::Doc doc = {};
            Wysiwyg::Init(&doc);
            Wysiwyg::Parse(&doc, source, SStr_Length(source));
            const SChar* expected = source;
            for (const SChar* word : words)
            {
                const Wysiwyg::Pos caret = EndOf(doc, word);
                doc.Sel = { caret, caret };
                Wysiwyg::InsertText(&doc, S("x"), 1);

                const u32 length = SStr_Length(expected);
                const u32 at = EndOf(expected, length, word);
                SChar* typed = SArena_PushArray<SChar>(g_arena, length + 2);
                memcpy(typed, expected, at * sizeof(SChar));
                typed[at] = u'x';
                memcpy(typed + at + 1, expected + at, (length - at) * sizeof(SChar));
                expected = typed;
                ExpectText(SerializeToArena(&doc), expected);
            }
            while (Wysiwyg::Undo(&doc)) {}
            ExpectText(SerializeToArena(&doc), source);
            while (Wysiwyg::Redo(&doc)) {}
            ExpectText(SerializeToArena(&doc), expected);
            Wysiwyg::Release(&doc);
        }

        const SChar* WithCrlf(const SChar* text)
        {
            SArray<SChar> out = SArray_Make<SChar>(g_arena);
            for (; *text; ++text)
            {
                if (*text == u'\n') SArray_Push(&out, u'\r');
                SArray_Push(&out, *text);
            }
            SArray_Push(&out, u'\0');
            return out.Data;
        }

        template <typename EditT>
        void ExpectEdit(const SChar* source, u32 anchor, u32 focus, EditT&& edit, const SChar* expected)
        {
            Wysiwyg::Doc doc = {};
            Wysiwyg::Init(&doc);
            Wysiwyg::Parse(&doc, source, SStr_Length(source));
            doc.Sel = { Wysiwyg::OffsetToPos(doc, anchor), Wysiwyg::OffsetToPos(doc, focus) };
            edit(&doc);
            const SChar* edited = SerializeToArena(&doc);
            ExpectText(edited, expected);
            Wysiwyg::Parse(&doc, edited, SStr_Length(edited));
            ExpectText(SerializeToArena(&doc), expected);
            Wysiwyg::Release(&doc);
        }

        const SChar* WithoutBlanks(const SChar* text)
        {
            SArray<SChar> out = SArray_Make<SChar>(g_arena);
            u32 lineStart = 0;
            bool empty = true;
            for (; *text; ++text)
            {
                if (*text != u' ' && *text != u'\n') SArray_Push(&out, *text);
                empty &= *text == u' ' || *text == u'>' || *text == u'\n';
                if (*text != u'\n') continue;
                if (empty) out.Count = lineStart;
                lineStart = out.Count;
                empty = true;
            }
            if (empty) out.Count = lineStart;
            SArray_Push(&out, u'\0');
            return out.Data;
        }

        void ExpectCodec(const SChar* source, const SChar* expected)
        {
            Wysiwyg::Doc doc = {};
            Wysiwyg::Init(&doc);
            for (const SChar* text : { source, expected })
            {
                Wysiwyg::Parse(&doc, text, SStr_Length(text));
                ExpectText(Normalized(&doc), expected);
            }
            Wysiwyg::Release(&doc);
        }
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
        ExpectExcerpt(S("a <b^r> *b*^ c"), S("r> *b*"));
        ExpectExcerpt(S("^a\n\n<pre>\n  x\n\n  y\n</pre>\n^\nb"), S("a\n\n<pre>\n  x\n\n  y\n</pre>"));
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

    void Markdown_WysiwygCodec_RoundTripsBlocksMarksAndEscapes()
    {
        const SChar* source = S(
            "# Heading 1\n\n"
            "## Heading 2\n\n"
            "A **bold**, *italic*, ~~struck~~, `code`, [link](https://example.com) and \\*escaped\\* line.\n\n"
            "- bullet one\n"
            "  - nested bullet\n"
            "- [ ] todo\n"
            "- [x] done\n\n"
            "1. first\n"
            "2. second\n\n"
            "> quoted text\n\n"
            "```cpp\n"
            "int x = 1;\n"
            "```\n\n"
            "---\n\n"
            "| Name | Count |\n"
            "| --- | ---: |\n"
            "| **Pens** | 12 |\n\n"
            "![alt text](https://example.com/pic.png)");

        Wysiwyg::Doc doc = {};
        Wysiwyg::Init(&doc);
        Wysiwyg::Parse(&doc, source, SStr_Length(source));
        const SChar* first = Normalized(&doc);

        Wysiwyg::Doc reparsed = {};
        Wysiwyg::Init(&reparsed);
        Wysiwyg::Parse(&reparsed, first, SStr_Length(first));
        const SChar* second = Normalized(&reparsed);

        ExpectText(second, first);
        Expect(doc.Blocks.Count == reparsed.Blocks.Count, "round-trip preserves block count");
        Expect(doc.Blocks.Data[0].Kind == Wysiwyg::NodeKind::Heading && doc.Blocks.Data[0].Level == 1, "parses h1");
        Expect(doc.Blocks.Data[1].Kind == Wysiwyg::NodeKind::Heading && doc.Blocks.Data[1].Level == 2, "parses h2");

        Wysiwyg::Release(&reparsed);
        Wysiwyg::Release(&doc);
    }

    void Markdown_WysiwygEditing_InputRulesAndListNesting()
    {
        Wysiwyg::Doc doc = {};
        Wysiwyg::Init(&doc);
        Wysiwyg::Parse(&doc, S(""), 0);

        Wysiwyg::InsertText(&doc, S("## "), 3);
        Expect(doc.Blocks.Data[0].Kind == Wysiwyg::NodeKind::Heading && doc.Blocks.Data[0].Level == 2, "## space triggers H2");
        Wysiwyg::InsertText(&doc, S("Title"), 5);
        ExpectText(SerializeToArena(&doc), S("## Title"));

        Wysiwyg::InsertNewline(&doc, false);
        Expect(doc.Blocks.Count == 2 && doc.Blocks.Data[1].Kind == Wysiwyg::NodeKind::Paragraph, "enter after heading starts paragraph");

        Wysiwyg::InsertText(&doc, S("- "), 2);
        Expect(doc.Blocks.Data[1].Kind == Wysiwyg::NodeKind::BulletItem, "- space triggers bullet");
        Wysiwyg::InsertText(&doc, S("one"), 3);
        Wysiwyg::InsertNewline(&doc, false);
        Expect(doc.Blocks.Count == 3 && doc.Blocks.Data[2].Kind == Wysiwyg::NodeKind::BulletItem, "enter continues bullet list");
        Wysiwyg::Indent(&doc, true);
        Expect(doc.Blocks.Data[2].Path.ListDepth() == 1, "tab indents bullet item");
        Wysiwyg::InsertText(&doc, S("sub"), 3);
        Wysiwyg::Indent(&doc, false);
        Expect(doc.Blocks.Data[2].Path.ListDepth() == 0, "shift+tab outdents bullet item");

        Wysiwyg::InsertNewline(&doc, false);
        Wysiwyg::InsertNewline(&doc, false);
        Expect(doc.Blocks.Count == 4 && doc.Blocks.Data[3].Kind == Wysiwyg::NodeKind::Paragraph, "enter on empty list item exits to paragraph");

        Wysiwyg::InsertText(&doc, S("- [ ] "), 6);
        Expect(doc.Blocks.Data[3].Kind == Wysiwyg::NodeKind::TaskItem && !doc.Blocks.Data[3].Checked, "- [ ] triggers task item");
        Wysiwyg::ToggleTask(&doc, 3);
        Expect(doc.Blocks.Data[3].Checked, "toggle task checks box");

        Wysiwyg::Release(&doc);
    }

    void Markdown_WysiwygInlineMarks_ToggleMergeAndPersist()
    {
        Wysiwyg::Doc doc = {};
        Wysiwyg::Init(&doc);
        Wysiwyg::Parse(&doc, S("hello"), 5);
        doc.Sel.Anchor = { 0, 0, 0, 5 };
        doc.Sel.Focus = { 0, 0, 0, 5 };
        Wysiwyg::InsertText(&doc, S(" "), 1);

        Wysiwyg::ToggleMark(&doc, Wysiwyg::Mark::Bold);
        Expect(doc.HasTypingMarks && (doc.Typing.Marks & Wysiwyg::Mark::Bold), "collapsed toggle stores mark");
        Wysiwyg::InsertText(&doc, S("bold"), 4);
        ExpectText(SerializeToArena(&doc), S("hello **bold**"));

        Wysiwyg::ToggleMark(&doc, Wysiwyg::Mark::Bold);
        Wysiwyg::InsertText(&doc, S(" end"), 4);
        ExpectText(SerializeToArena(&doc), S("hello **bold** end"));

        doc.Sel.Anchor = { 0, 0, 0, 6 };
        doc.Sel.Focus = { 0, 0, 0, 10 };
        Wysiwyg::ToggleMark(&doc, Wysiwyg::Mark::Bold);
        ExpectText(SerializeToArena(&doc), S("hello bold end"));

        doc.Sel.Anchor = { 0, 0, 0, 6 };
        doc.Sel.Focus = { 0, 0, 0, 10 };
        Wysiwyg::SetLink(&doc, S("https://example.com"), 19);
        ExpectText(SerializeToArena(&doc), S("hello [bold](https://example.com) end"));

        Wysiwyg::RemoveLink(&doc);
        ExpectText(SerializeToArena(&doc), S("hello bold end"));

        Wysiwyg::Release(&doc);
    }

    void Markdown_WysiwygTables_NavigateAndMutateCells()
    {
        Wysiwyg::Doc doc = {};
        Wysiwyg::Init(&doc);
        Wysiwyg::Parse(&doc, S("intro"), 5);
        doc.Sel.Anchor = { 0, 0, 0, 5 };
        doc.Sel.Focus = { 0, 0, 0, 5 };

        Wysiwyg::InsertTable(&doc, 2, 2);
        Expect(doc.Blocks.Count == 2 && doc.Blocks.Data[1].Kind == Wysiwyg::NodeKind::Table, "inserts table block");
        Expect(doc.Sel.Focus.Block == 1 && doc.Sel.Focus.Row == 0 && doc.Sel.Focus.Col == 0, "focuses first table cell");

        Wysiwyg::InsertText(&doc, S("Item"), 4);
        Wysiwyg::HandleTab(&doc, false);
        Wysiwyg::InsertText(&doc, S("Qty"), 3);
        Wysiwyg::HandleTab(&doc, false);
        Wysiwyg::InsertText(&doc, S("Pen"), 3);
        Wysiwyg::HandleTab(&doc, false);
        Wysiwyg::InsertText(&doc, S("5"), 1);

        Wysiwyg::HandleTab(&doc, false);
        Expect(doc.Blocks.Data[1].Table.RowCount == 3, "tab on last cell appends row");
        Wysiwyg::InsertText(&doc, S("Cup"), 3);

        Wysiwyg::SetTableColumnAlign(&doc, Wysiwyg::Align::Right);
        Expect(doc.Blocks.Data[1].Table.Aligns[0] == Wysiwyg::Align::Right, "sets column alignment");

        Wysiwyg::InsertTableColumn(&doc, true);
        Expect(doc.Blocks.Data[1].Table.ColumnCount == 3, "inserts column");
        Wysiwyg::DeleteTableColumn(&doc);
        Expect(doc.Blocks.Data[1].Table.ColumnCount == 2, "deletes column");
        Wysiwyg::DeleteTableRow(&doc);
        Expect(doc.Blocks.Data[1].Table.RowCount == 2, "deletes row");

        const SChar* md = SerializeToArena(&doc);
        const u32 mdLen = SStr_Length(md);
        const auto has = [&](const SChar* needle) { return SStr_ContainsCountedIgnoreCaseAscii(md, mdLen, needle, SStr_Length(needle)); };
        Expect(has(S("Item")) && has(S("Qty")) && has(S("Pen")) && has(S("5")),
            "table serializes cells");

        Wysiwyg::Release(&doc);
    }

    void Markdown_WysiwygHistory_UndoRedoAndCompaction()
    {
        Wysiwyg::Doc doc = {};
        Wysiwyg::Init(&doc);
        Wysiwyg::Parse(&doc, S("start"), 5);
        doc.Sel.Anchor = { 0, 0, 0, 5 };
        doc.Sel.Focus = { 0, 0, 0, 5 };

        Wysiwyg::InsertText(&doc, S(" a"), 2);
        ExpectText(SerializeToArena(&doc), S("start a"));
        Wysiwyg::InsertNewline(&doc, false);
        Wysiwyg::InsertText(&doc, S("second"), 6);
        ExpectText(SerializeToArena(&doc), S("start a\n\nsecond"));

        Expect(Wysiwyg::Undo(&doc), "undo reverts second block text");
        Expect(Wysiwyg::Undo(&doc), "undo reverts newline split");
        ExpectText(SerializeToArena(&doc), S("start a"));

        Expect(Wysiwyg::Undo(&doc), "undo reverts first insertion");
        ExpectText(SerializeToArena(&doc), S("start"));

        Expect(Wysiwyg::Redo(&doc), "redo restores first insertion");
        ExpectText(SerializeToArena(&doc), S("start a"));

        Expect(Wysiwyg::Redo(&doc), "redo restores newline split");
        Expect(Wysiwyg::Redo(&doc), "redo restores second block text");
        ExpectText(SerializeToArena(&doc), S("start a\n\nsecond"));

        Wysiwyg::Release(&doc);
    }

    void Markdown_WysiwygSource_StaysExactUntilEdited()
    {
        constexpr const SChar* c_sources[] = {
            S("![logo](a.png) text"),
            S("[a](b.md \"Title\")"),
            S("[a](<my file.md>)"),
            S("1. one\n   - two"),
            S("&copy; __bold__\n***\ntext\n\n\n"),
            S("\n\n"),
        };
        for (const SChar* source : c_sources)
        {
            Wysiwyg::Doc doc = {};
            Wysiwyg::Init(&doc);
            Wysiwyg::Parse(&doc, source, SStr_Length(source));
            u32 length = 0;
            ExpectText(Wysiwyg::CachedMarkdown(&doc, &length), source);
            Expect(length == SStr_Length(source), "the length matches the source");
            Wysiwyg::Release(&doc);
        }

        Wysiwyg::Doc doc = {};
        Wysiwyg::Init(&doc);
        Wysiwyg::Parse(&doc, S("**bo"), 4);
        Wysiwyg::Append(&doc, S("ld** &amp;"), 10);
        ExpectText(Wysiwyg::CachedMarkdown(&doc), S("**bold** &amp;"));
        Expect(doc.Blocks.Count == 1 && doc.Blocks.Data[0].Content.Length == 6, "appended text completes the markup before it");
        Wysiwyg::Release(&doc);
    }

    void Markdown_WysiwygCodec_KeepsMeaningOfAwkwardText()
    {
        ExpectCodec(S("**a\\*b**"), S("**a\\*b**"));
        ExpectCodec(S("**a*b*c**"), S("**a*b*c**"));
        ExpectCodec(S("**_a_&#98;_c_**"), S("**_a_&#98;_c_**"));
        ExpectCodec(S("**bold!**&#116;wo"), S("**bold!**&#116;wo"));
        ExpectCodec(S("**Done!**&#127881;"), S("**Done!**&#127881;"));
        ExpectCodec(S("[**a** b](u)"), S("[**a** b](u)"));
        ExpectCodec(S("[a](<my file.md>)"), S("[a](<my file.md>)"));
        ExpectCodec(S("a\\\nb"), S("a  \nb"));
        ExpectCodec(S("> one\n> two"), S("> one two"));
        ExpectCodec(S("1. a\n   - b\n2. c"), S("1. a\n   - b\n2. c"));
        ExpectCodec(S("- a\n- \n- b"), S("- a\n- \n- b"));
        ExpectCodec(S("-\n  a\n- "), S("- a\n- "));
        ExpectCodec(S("- a\n\n  - \n- b"), S("- a\n\n  - \n- b"));
        ExpectCodec(S("- \n  2. b"), S("- \n  2. b"));
        ExpectCodec(S("- [ ] \n\n  2. b"), S("- [ ] \n\n  2. b"));
        ExpectCodec(S("> - a\n>\n>   2. b"), S("> - a\n> \n>   2. b"));
        ExpectCodec(S("| a |\n| --- |\n| `x\\|y` |"), S("| a |\n| --- |\n| `x\\|y` |"));
        ExpectCodec(S("a\\\n\\| - |"), S("a  \n\\| - |"));
        ExpectCodec(S("a` `b"), S("a` `b"));
        ExpectCodec(S("# a \\#"), S("# a \\#"));
        ExpectCodec(S("1\\. not a list"), S("1\\. not a list"));
        ExpectCodec(S("&copy; &lt;b&gt;"), S("\u00a9 \\<b\\>"));
    }

    void Markdown_WysiwygCodec_KeepsTitlesAndInlineImages()
    {
        ExpectCodec(S("[a](b.md 'the \"T\"')"), S("[a](b.md \"the \\\"T\\\"\")"));
        ExpectCodec(S("[a](<> (t))"), S("[a](<> \"t\")"));
        ExpectCodec(S("[a][r] [b]\n\n[r]: x \"T\"\n[b]: y"), S("[a](x \"T\") [b](y)"));
        ExpectCodec(S("![logo](a.png \"T\")"), S("![logo](a.png \"T\")"));
        ExpectCodec(S("see ![a \\] b](a.png \"T\") now"), S("see ![a \\] b](a.png \"T\") now"));
        ExpectCodec(S("[![build](b.svg)](ci) [![docs](d.svg)](site)"), S("[![build](b.svg)](ci) [![docs](d.svg)](site)"));
        ExpectCodec(S("![](a)![](a) x"), S("![](a)![](a) x"));
        ExpectCodec(S("- ![a](b)\n- **![a](b)**"), S("- ![a](b)\n- **![a](b)**"));
        ExpectCodec(S("x ![a *b* `c`](d)"), S("x ![a b c](d)"));
        ExpectCodec(S("| a |\n| --- |\n| ![x\\|y](z) |"), S("| a |\n| --- |\n| ![x\\|y](z) |"));
    }

    void Markdown_WysiwygCodec_KeepsBlocksInsideListItems()
    {
        ExpectCodec(S("1. a\n\n   b\n\n2. c"), S("1. a\n\n   b\n\n2. c"));
        ExpectCodec(S("- a\n\n  ```c\n  x\n\n    y\n  ```\n- b"), S("- a\n\n  ```c\n  x\n\n    y\n  ```\n\n- b"));
        ExpectCodec(S("- a\n\n  | b |\n  | --- |\n  | c |"), S("- a\n\n  | b |\n  | --- |\n  | c |"));
        ExpectCodec(S("- a\n\n  ![b](c)\n\n  ---"), S("- a\n\n  ![b](c)\n\n  ---"));
        ExpectCodec(S("- a\n  - b\n\n  c\n\nd"), S("- a\n  - b\n\n  c\n\nd"));
        ExpectCodec(S("> 1. a\n>\n>    b\n> 2. c"), S("> 1. a\n> \n>    b\n> \n> 2. c"));
        ExpectCodec(S("- # a\n- - b"), S("- \n  # a\n\n- \n  - b"));
        ExpectCodec(S("- ` `\n\n  ---"), S("- ` `\n\n  ---"));
        ExpectCodec(S("- &nbsp;\n\n  a"), S("- &nbsp;\n\n  a"));
        ExpectCodec(S("1. a\n\n&nbsp;\n\n1. b"), S("1. a\n\n&nbsp;\n\n1. b"));
    }

    void Markdown_WysiwygQuotes_StayInsideListItems()
    {
        using namespace Wysiwyg;
        constexpr const SChar* c_kept[] = {
            S("- a\n\n  > b"),
            S("1. a\n\n   > b\n\n   c\n\n2. d"),
            S("- a\n  - b\n\n    > c\n\n- d"),
            S("- a\n  > - b\n  > - c\n\n- d"),
            S("> 1. a\n> \n>    > b\n> \n> 2. c"),
            S("> - a\n>   > 1. b\n>   > \n>   >    c\n>   > \n>   > 2. d"),
            S("- a\n\n  > ```c\n  > x\n  > \n  >   y\n  > ```"),
            S("- a\n\n  > | b |\n  > | --- |\n  > | c |"),
            S("1. a\n   > 1. b\n   > 2. c\n\n2. d\n   > 1. e"),
        };
        for (const SChar* source : c_kept) ExpectCodec(source, source);
        ExpectCodec(S("- > a\n- b"), S("- \n  > a\n\n- b"));
        ExpectCodec(S("1. a\n\n> b\n\n1. c"), S("1. a\n\n> b\n\n1. c"));
        ExpectCodec(S("> 1. a\n\n&nbsp;\n\n> 1. b"), S("> 1. a\n\n&nbsp;\n\n> 1. b"));
        ExpectCodec(S("1. a\n\n&nbsp;\n\n1) b"), S("1. a\n\n&nbsp;\n\n1) b"));

        const auto quote = [](Doc* doc) { ToggleBlock(doc, NodeKind::Paragraph, true); };
        const auto enter = [](Doc* doc) { InsertNewline(doc, false); };
        const auto type = [](Doc* doc) { InsertText(doc, S("x"), 1); };
        const auto outdent = [](Doc* doc) { Indent(doc, false); };
        ExpectEdit(S("1. a\n\n   > b\n2. c"), 3, 3, type, S("1. a\n\n   > bx\n2. c"));
        ExpectEdit(S("1. a\n\n   b\n2. c"), 2, 2, quote, S("1. a\n\n   > b\n\n2. c"));
        ExpectEdit(S("1. a\n\n   > b\n2. c"), 2, 2, quote, S("1. a\n\n   b\n\n2. c"));
        ExpectEdit(S("- a\n  - b\n  - c\n- d"), 2, 5, quote, S("- a\n  > - b\n  > - c\n\n- d"));
        ExpectEdit(S("- a\n  - b"), 0, 3, quote, S("> - a\n>   - b"));
        ExpectEdit(S("> - a\n>\n>   > b"), 0, 3, quote, S("- a\n\n  > b"));
        ExpectEdit(S("- a\n\n  b"), 2, 2, [](Doc* doc) { InsertText(doc, S(">"), 1); InsertText(doc, S(" "), 1); }, S("- a\n\n  > b"));
        ExpectEdit(S("- a\n\n  > b"), 3, 3, [&](Doc* doc) { enter(doc); enter(doc); type(doc); }, S("- a\n\n  > b\n\n  x"));
        ExpectEdit(S("- a\n\n  > b"), 3, 3, outdent, S("- a\n\n  b"));
        ExpectEdit(S("- a\n  > - b"), 2, 2, outdent, S("- a\n  > - b"));
        ExpectEdit(S("- a\n  > - b"), 2, 2, [](Doc* doc) { SetHeading(doc, 2); }, S("- a\n\n  > ## b"));
        ExpectEdit(S("- - - - - - - - a"), 14, 14, [](Doc* doc) { Expect(!ToggleBlock(doc, NodeKind::Paragraph, true) && !Indent(doc, true), "nesting stops at the deepest level"); },
            S("- - - - - - - - a"));
    }

    void Markdown_WysiwygHtml_SurvivesEdits()
    {
        using namespace Wysiwyg;
        constexpr const SChar* c_kept[] = {
            S("a<br>b"),
            S("<kbd>Ctrl</kbd> and H<sub>2</sub>O"),
            S("**a<br>b** [x<br>y](u)"),
            S("<b>*a b*</b> <!-- a_b --> <i title=\"*x*\">y</i>"),
            S("# a <br> b"),
            S("| a |\n| --- |\n| b<br>c \\| <i> |"),
            S("<details>\n<summary>More</summary>\n\n**a**\n\n</details>"),
            S("<div align=\"center\">\n  a_b *c*\n</div>"),
            S("<!-- a\n\n  b -->\n\nc"),
            S("<pre>\n  a\n\n\n    b\n</pre>"),
            S("  <hr>"),
            S("> <div>\n>   a\n> </div>"),
            S("- a\n\n  <div>\n    b\n  </div>"),
            S("1. a\n\n   <!-- b\n\n   c -->\n\n2. d"),
        };
        for (const SChar* source : c_kept) ExpectCodec(source, source);
        ExpectCodec(S("a <b\nc=d> e"), S("a <b c=d> e"));
        ExpectCodec(S("a\n<br>"), S("a <br>"));

        const auto type = [](const SChar* text) { return [text](Doc* doc) { InsertText(doc, text, SStr_Length(text)); }; };
        const auto paste = [](const SChar* text) { return [text](Doc* doc) { PasteText(doc, text, SStr_Length(text)); }; };
        ExpectEdit(S("a<br>b"), 5, 5, type(S("*x")), S("a<br>\\*xb"));
        ExpectEdit(S("a<br>b"), 1, 1, type(S("*x")), S("a\\*x<br>b"));
        ExpectEdit(S("a<br>b"), 4, 4, type(S(" id=\"_x_\"")), S("a<br id=\"_x_\">b"));
        ExpectEdit(S("<i></i>"), 3, 3, type(S("*")), S("<i>\\*</i>"));
        ExpectEdit(S("a<br>b"), 4, 5, [](Doc* doc) { Delete(doc, false); }, S("a\\<brb"));
        ExpectEdit(S("a<br>b"), 0, 6, [](Doc* doc) { ToggleMark(doc, Mark::Bold); }, S("**a<br>b**"));
        ExpectEdit(S("ab"), 1, 1, type(S("<b>")), S("a\\<b\\>b"));
        ExpectEdit(S("ab"), 1, 1, paste(S("<br>")), S("a<br>b"));
        ExpectEdit(S("<div>\na\n</div>"), 7, 7, [](Doc* doc) { InsertNewline(doc, false); InsertText(doc, S("*b"), 2); }, S("<div>\na\n*b\n</div>"));
        ExpectEdit(S("<div>\n*a*"), 0, 6, [](Doc* doc) { Delete(doc, true); }, S("\\*a\\*"));
        ExpectEdit(S("<div>\na\n</div>"), 6, 7, paste(S("**b**")), S("<div>\n**b**\n</div>"));
    }

    void Markdown_WysiwygEditing_KeepsFormatsAndSpaces()
    {
        using namespace Wysiwyg;
        const auto bold = [](Doc* doc) { ToggleMark(doc, Mark::Bold); };
        const auto paste = [](const SChar* text) { return [text](Doc* doc) { PasteText(doc, text, SStr_Length(text)); }; };
        const auto link = [](Doc* doc) { SetLink(doc, S("new"), 3); };
        const auto number = [](Doc* doc) { ToggleBlock(doc, NodeKind::OrderedItem); };

        ExpectEdit(S("one two"), 0, 4, bold, S("**one** two"));
        ExpectEdit(S("one *two*"), 0, 7, bold, S("**one *two***"));
        ExpectEdit(S("[a **b** c](old)"), 1, 1, link, S("[a **b** c](new)"));
        ExpectEdit(S("[a](old \"T\")"), 1, 1, link, S("[a](new \"T\")"));
        ExpectEdit(S("- ac"), 1, 1, paste(S(" b ")), S("- a b c"));
        ExpectEdit(S("a x"), 2, 3, paste(S("![b](c)![d](e \"T\")")), S("a ![b](c)![d](e \"T\")"));
        ExpectEdit(S("a ![bc](d)"), 3, 3, paste(S("x")), S("a ![bxc](d)"));
        ExpectEdit(S("a ![bc](d)"), 4, 4, paste(S("x")), S("a ![bc](d)x"));
        ExpectEdit(S("a ![bc](d)"), 0, 3, bold, S("**a ![bc](d)**"));
        ExpectEdit(S("a ![bc](d) e"), 3, 6, link, S("a [![bc](d) e](new)"));
        ExpectEdit(S("- a"), 1, 1, paste(S("b\n\nc")), S("- ab\n\nc"));
        ExpectEdit(S("bold!two"), 0, 5, bold, S("**bold!**&#116;wo"));
        ExpectEdit(S("```c\nx\n```"), 0, 0, [](Doc* doc) { SetCodeLanguage(doc, 0, S("c++ x"), 5); }, S("```c++\nx\n```"));
        ExpectEdit(S("```js title=\"a b\" {1,3}\nx\n```"), 0, 0, [](Doc* doc)
        {
            SetCodeLanguage(doc, 0, S(""), 0);
            SetCodeLanguage(doc, 0, S("ts"), 2);
        }, S("```ts title=\"a b\" {1,3}\nx\n```"));
        ExpectEdit(S("~~~~js `a`\nx\n~~~\n~~~~"), 0, 0, [](Doc* doc) { InsertText(doc, S("y"), 1); }, S("~~~~js `a`\nyx\n~~~\n~~~~"));
        ExpectEdit(S("a\n\n5. b"), 0, 0, number, S("1. a\n\n5. b"));
        ExpectEdit(S("a\n\n5. b"), 0, 0, [&](Doc* doc) { number(doc); Undo(doc); }, S("a\n\n5. b"));
        ExpectEdit(S("a\n\nb"), 0, 3, [](Doc* doc) { Expect(!RemoveLink(doc), "nothing to remove across blocks"); }, S("a\n\nb"));
        const auto enter = [](Doc* doc) { InsertNewline(doc, false); };
        ExpectEdit(S("1. a\n\n   bc\n\n2. d"), 3, 3, enter, S("1. a\n\n   b\n\n   c\n\n2. d"));
        ExpectEdit(S("1. a\n\n   b\n\n2. c"), 3, 3, [&](Doc* doc) { enter(doc); enter(doc); }, S("1. a\n\n   b\n\n&nbsp;\n\n2. c"));
        ExpectEdit(S("1. a\n2. b"), 1, 1, [&](Doc* doc) { enter(doc); enter(doc); }, S("1. a\n\n&nbsp;\n\n2. b"));
        ExpectEdit(S("1. a\n2. b\n\n> 1. c"), 0, 0, [](Doc* doc) { InsertText(doc, S("x"), 1); }, S("1. xa\n2. b\n\n> 1. c"));
        ExpectEdit(S("| a\\\\\\|b |\n| --- |"), 0, 4, [](Doc* doc) { ToggleMark(doc, Mark::Code); }, S("| a\\\\\\|b |\n| --- |"));
        ExpectEdit(S("- a\n\n  b"), 0, 1, [](Doc* doc) { Delete(doc, false); }, S("- &nbsp;\n\n  b"));
        ExpectEdit(S("- a\n\n  b"), 2, 2, [](Doc* doc) { Delete(doc, false); }, S("- a\n\nb"));
        ExpectEdit(S("a"), 0, 0, [](Doc* doc) { Expect(!Delete(doc, false) && !CanUndo(*doc), "deleting nothing leaves no undo step"); }, S("a"));
    }

    void Markdown_WysiwygTyping_KeepsUntouchedSource()
    {
        const SChar* mixed = S(
            "---\ntitle: Hello\ntags: [a, b]\n---\n\n"
            "Setext title\n============\n\n"
            "Soft\nwrapped [ref][id], https://example.com and $a_b*c$.[^1] See [[wiki]].\n\n\n"
            "> [!NOTE]\n> Keep *this*\n> apart.\n\n"
            "    indented\n\n"
            "- loose\n\n- list\n\n"
            "* star\n* next\n\n"
            "1. first\n1. second\n1. third\n\n"
            "| Name | b |\n|---|:-:|\n| `c` | yes |\n\n"
            "[id]: https://example.com \"T\"\n[unused]: <u>\n\n"
            "[^1]: https://example.com\n[^2]: Prose *note*.\n\n"
            "last\n");
        const SChar* nested = S(
            "- one\n\n  > quo*ted*\n  > text\n\n  ```js\n  code\n  ```\n-  wide\n   more\n\n"
            "> lead\nlazy\n>\n> > deep\n\n"
            "|name|size|\n|-|:-|\n|cell||\n");
        for (const SChar* source : { mixed, WithCrlf(mixed) })
            ExpectTyping(source, { S("last"), S("Setext title"), S("wrapped"), S("this"), S("loose"), S("star"), S("third"), S("yes"), S("Name"), S("note") });
        for (const SChar* source : { nested, WithCrlf(nested) })
            ExpectTyping(source, { S("one"), S("ted"), S("text"), S("code"), S("wide"), S("more"), S("lead"), S("lazy"), S("deep"), S("name"), S("cell") });
        ExpectTyping(S("above\n~~~~\ncode\n~~~~\nbelow"), { S("code"), S("below") });
    }

    void Markdown_WysiwygBlockEdits_KeepUntouchedSource()
    {
        using namespace Wysiwyg;
        const auto cut = [](Doc* doc, const SChar* from, const SChar* to)
        {
            doc->Sel = { EndOf(*doc, from), EndOf(*doc, to) };
            Delete(doc, false);
        };

        ExpectEdit(S("* a\n* b\n\n\nOne\ntwo three\n***\nUnder\n---\n\n1) c\n1) d\n"), 11, 11,
            [](Doc* doc) { InsertNewline(doc, false); },
            S("* a\n* b\n\n\nOne\ntwo\n\nthree\n\n***\nUnder\n---\n\n1) c\n1) d\n"));
        ExpectEdit(S("Soft\none.\n\n\nTwo_a\nthree\n\n- a\n\n- b\n"), 10, 10,
            [](Doc* doc) { Delete(doc, false); },
            S("Soft\none.Two_a\nthree\n\n- a\n\n- b\n"));
        ExpectEdit(S("a\nb\n\n\n* c\n\n* d\n"), 3, 3,
            [](Doc* doc) { InsertNewline(doc, false); InsertText(doc, S("new"), 3); },
            S("a\nb\n\nnew\n\n\n* c\n\n* d\n"));
        ExpectEdit(S("* a\n* b\n"), 1, 1,
            [](Doc* doc) { InsertNewline(doc, false); InsertText(doc, S("n"), 1); },
            S("* a\n* n\n* b\n"));
        ExpectEdit(S("One\n\n\nGone\n===\n\n***\n\nlast_one\n"), 0, 0,
            [&](Doc* doc) { cut(doc, S("One"), S("Gone")); },
            S("One\n\n***\n\nlast_one\n"));
        ExpectEdit(S("[a] b\n\n[a]: u\n\nGone\n\nlast\n"), 0, 0,
            [&](Doc* doc) { cut(doc, S("b"), S("Gone")); },
            S("[a] b\n\nlast\n\n[a]: u\n"));
        ExpectEdit(S("One\n\n\n* a\n* b\n"), 3, 3,
            [](Doc* doc) { PasteText(doc, S("x\n\n> y"), 6); },
            S("Onex\n\n> y\n\n\n* a\n* b\n"));
        ExpectEdit(S("One\ntwo\r\n\r\n* a"), 0, 0,
            [](Doc* doc) { InsertNewline(doc, false); Undo(doc); },
            S("One\ntwo\r\n\r\n* a"));
        ExpectEdit(S("a\r\n\r\n1. b\r\n1. c\r\n"), 1, 1,
            [](Doc* doc) { InsertNewline(doc, false); InsertText(doc, S("new"), 3); },
            S("a\r\n\r\nnew\r\n\r\n1. b\r\n1. c\r\n"));
        ExpectEdit(S("* one\n\n  *  [X] __a__ [b]\n     more_\n  * [ ] [c]\n"), 0, 0,
            [](Doc* doc)
            {
                ToggleTask(doc, 1);
                ToggleTask(doc, 2);
                doc->Sel.Anchor = doc->Sel.Focus = EndOf(*doc, S("[c]"));
                InsertText(doc, S("d"), 1);
            },
            S("* one\n\n  *  [ ] __a__ [b]\n     more_\n  * [x] [c]d\n"));
    }

    void Markdown_WysiwygEditedBlock_KeepsSyntaxItDoesNotKnow()
    {
        using namespace Wysiwyg;
        const auto add = [](const SChar* word, const SChar* text)
        {
            return [word, text](Doc* doc)
            {
                const Pos caret = EndOf(*doc, word);
                doc->Sel = { caret, caret };
                InsertText(doc, text, SStr_Length(text), false);
            };
        };
        ExpectEdit(S("Text[^1] and [!NOTE] [[wiki|name]] $a_b*c$ end"), 0, 0, add(S("end"), S("x")), S("Text[^1] and [!NOTE] [[wiki|name]] $a_b*c$ endx"));
        ExpectEdit(S("[^1]: note *text*"), 0, 0, add(S("note"), S("s")), S("[^1]: notes *text*"));
        ExpectEdit(S("a \\_ &copy; b\\\nc"), 0, 0, add(S("c"), S("x")), S("a \\_ &copy; b\\\ncx"));
        ExpectEdit(S("$a_b$ end"), 0, 0, add(S("end"), S("[b]*")), S("$a_b$ end\\[b\\]\\*"));
        ExpectEdit(S("[a] b"), 0, 0, add(S("[a]"), S("(u)")), S("[a]\\(u) b"));
        ExpectEdit(S("2 * 3 * 4"), 3, 4, [](Doc* doc)
        {
            Delete(doc, false);
            doc->Sel = { OffsetToPos(*doc, 4), OffsetToPos(*doc, 5) };
            Delete(doc, false);
        }, S("2 \\*3\\* 4"));

        const SChar* links = S("See [the docs][d] and [d].\n\n[d]: https://example.com \"T\"");
        ExpectEdit(links, 0, 0, add(S("See"), S("x")), S("Seex [the docs][d] and [d].\n\n[d]: https://example.com \"T\""));
        ExpectEdit(links, 0, 0, add(S("the"), S("x")), S("See [thex docs][d] and [d].\n\n[d]: https://example.com \"T\""));
        ExpectEdit(links, 0, 0, add(S("and d"), S("x")), S("See [the docs][d] and [dx][d].\n\n[d]: https://example.com \"T\""));
        ExpectEdit(S("ab"), 1, 1, [](Doc* doc) { PasteText(doc, S("$x_y$"), 5); }, S("a$x_y$b"));
    }

    void Markdown_WysiwygFrontMatter_StaysOutsideTheText()
    {
        using namespace Wysiwyg;
        const auto type = [](Doc* doc) { InsertText(doc, S("x"), 1); };
        ExpectEdit(S("---\ntitle: a\n---\nBody"), 0, 0, type, S("---\ntitle: a\n---\nxBody"));
        ExpectEdit(S("---\ntitle: a\n---\nBody"), 0, 4, [](Doc* doc) { Delete(doc, false); }, S("---\ntitle: a\n---\n"));
        ExpectEdit(S("---\ntitle: a\n---\n"), 0, 0, type, S("---\ntitle: a\n---\n\nx"));

        for (const SChar* source : { S("---\n\nAbout: a\n\n---\n"), S("---\nAbout\n---\n") })
        {
            Doc doc = {};
            Init(&doc);
            Parse(&doc, source, SStr_Length(source));
            Expect(doc.Blocks.Data[0].Kind == NodeKind::Rule, "a rule above text starts no front matter");
            Release(&doc);
            ExpectTyping(source, { S("About") });
        }
    }

    void Markdown_WysiwygSelectionDelete_KeepsTheRestOfTables()
    {
        using namespace Wysiwyg;
        const auto erase = [](Doc* doc) { Delete(doc, false); };
        const SChar* below = S("One two\n\n| a | b |\n|---|:-:|\n| c1 | d1 |\n");
        ExpectEdit(below, 3, 8, erase, S("One\n\n| a | b |\n|---|:-:|\n| c1 | d1 |\n"));
        ExpectEdit(below, 3, 9, erase, S("One\n\n|  | b |\n|---|:-:|\n| c1 | d1 |\n"));
        ExpectEdit(below, 3, 13, erase, S("One\n\n|  |  |\n|---|:-:|\n| 1 | d1 |\n"));
        ExpectEdit(below, 3, 17, erase, S("One\n"));
        ExpectEdit(below, 9, 3, [](Doc* doc) { Delete(doc, false); Undo(doc); }, below);
        ExpectEdit(S("| a | b |\n|---|---|\n| c1 | d1 |\n\nlast words\n"), 8, 15, erase, S("| a | b |\n|---|---|\n| c1 | d |\n\nwords\n"));
        ExpectEdit(S("| a | b |\n|---|---|\n\n| c | d |\n|---|---|\n"), 3, 7, erase, S("| a | b |\n|---|---|\n\n|  | d |\n|---|---|\n"));
    }

    void Markdown_WysiwygSplitAtStart_KeepsEarlierEdits()
    {
        using namespace Wysiwyg;
        const auto typeThenGoHome = [](Doc* doc)
        {
            InsertText(doc, S("x"), 1);
            doc->Sel.Anchor.Offset = doc->Sel.Focus.Offset = 0;
        };
        ExpectEdit(S("* one\n* two\n"), 3, 3, [&](Doc* doc) { typeThenGoHome(doc); InsertNewline(doc, false); }, S("* \n* onex\n* two\n"));
        ExpectEdit(S("one\n\ntwo\n"), 3, 3, [&](Doc* doc) { typeThenGoHome(doc); PasteText(doc, S("# T\n\n---"), 8); }, S("# T\n\n---\n\nonex\n\ntwo\n"));
    }

    void Markdown_WysiwygRandomEdits_SurviveReloadAndUndo()
    {
        using namespace Wysiwyg;
        constexpr const SChar* c_pieces[] = { S("word"), S("two words"), S(" "), S("*"), S("**"), S("`"), S("- "), S("1. "), S("# "), S("> "), S("|"), S("\\"),
            S("["), S("](u)"), S("<b>"), S("&amp;"), S("~~"), S("_"), S("---"), S("+ "), S("="), S("!"), S("2) ") };
        constexpr const SChar* c_pastes[] = { S("- a\n  - b\n- c"), S("a\n\n**b** c"), S("| a | b |\n| - | - |\n| 1 | 2 |"), S("> q\n>\n> r"), S("```c\nx\n```"), S(" x "), S("![p](q)![r](s \"T\") t"), S("1. a\n\n   b\n\n   | c |\n   | - |\n2. d"), S("x<br>y <kbd>z</kbd>"), S("- a\n\n  > b\n  >\n  > 1. c\n- d") };
        constexpr const SChar* c_start = S("# Title\n\nA<br>b <i id=\"c\">d</i> <!-- e -->\n\nSome **bold *both*** [link](u \"T\") text ![pic](i.png \"T\").\n\n[![badge](b)](u) ![](e)\n\n- one\n  1. two\n- [ ] three\n\n1. first\n\n   more\n\n   ```c\n   y\n   ```\n2. second\n   - inner\n\n     > deep\n     >\n     > 1. deeper\n\n   last\n\n> 1. quote\n>\n>    more\n> 2. end\n\n| a | b |\n| --- | :---: |\n| `c` | d |\n\n```cpp\nint x;\n```");
        u32 seed = 11;
        const auto random = [&](u32 limit)
        {
            seed = seed * 1664525u + 1013904223u;
            return (seed >> 8) % limit;
        };

        for (u32 round = 0; round < 100; ++round)
        {
            Doc doc = {};
            Init(&doc);
            Parse(&doc, c_start, SStr_Length(c_start));
            const SChar* before = SerializeToArena(&doc);
            for (u32 step = 0; step < 24; ++step)
            {
                if (random(3) == 0)
                {
                    const u32 length = VisibleLength(doc);
                    const u32 at = random(length + 1);
                    doc.Sel = { OffsetToPos(doc, at), OffsetToPos(doc, random(2) ? at : min(length, at + random(12))) };
                }
                const SChar* piece = c_pieces[random(LoopUI::ArrayCount(c_pieces))];
                const SChar* paste = c_pastes[random(LoopUI::ArrayCount(c_pastes))];
                const u32 op = random(20);
                switch (op)
                {
                case 0: case 1: case 2: case 3: case 4: case 5: InsertText(&doc, piece, SStr_Length(piece)); break;
                case 6: InsertNewline(&doc, random(3) == 0); break;
                case 7: Delete(&doc, false, random(2) ? UI::Input::Unit::Char : UI::Input::Unit::Word); break;
                case 8: Delete(&doc, true); break;
                case 9: HandleTab(&doc, random(2) == 0); break;
                case 10: ToggleMark(&doc, Mark::Bold); break;
                case 11: ToggleMark(&doc, random(2) ? Mark::Italic : Mark::Code); break;
                case 12: SetLink(&doc, S("a (b"), 4); break;
                case 13: RemoveLink(&doc); break;
                case 14: ToggleBlock(&doc, (NodeKind)random(6), random(4) == 0); break;
                case 15: PasteText(&doc, paste, SStr_Length(paste)); break;
                case 16: random(2) ? InsertTableRow(&doc, random(2) == 0) : InsertTableColumn(&doc, random(2) == 0); break;
                case 17: random(2) ? DeleteTableRow(&doc) : DeleteTableColumn(&doc); break;
                case 18: random(2) ? InsertRule(&doc) : InsertTable(&doc, 2, 2); break;
                case 19: Indent(&doc, random(2) == 0); break;
                }
                const SChar* saved = SerializeToArena(&doc);
                Doc reloaded = {};
                Init(&reloaded);
                Parse(&reloaded, saved, SStr_Length(saved));
                const SChar* again = Normalized(&reloaded);
                const bool stable = SStr_Compare(WithoutBlanks(Normalized(&doc)), WithoutBlanks(again)) == 0;
                Release(&reloaded);
                if (!stable)
                {
                    ExpectText(again, saved);
                    Release(&doc);
                    return;
                }
            }
            while (Undo(&doc)) {}
            ExpectText(SerializeToArena(&doc), before);
            Release(&doc);
        }
    }
}
