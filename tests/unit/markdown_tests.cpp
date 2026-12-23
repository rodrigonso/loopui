#include "tests/unit/support.h"
#include "loopui/core/perf_internal.h"
#include "loopui/ui/components/internal/markdown_core.h"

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
        const SChar* first = SerializeToArena(&doc);

        Wysiwyg::Doc reparsed = {};
        Wysiwyg::Init(&reparsed);
        Wysiwyg::Parse(&reparsed, first, SStr_Length(first));
        const SChar* second = SerializeToArena(&reparsed);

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
        Expect(doc.Blocks.Data[2].ListDepth == 1, "tab indents bullet item");
        Wysiwyg::InsertText(&doc, S("sub"), 3);
        Wysiwyg::Indent(&doc, false);
        Expect(doc.Blocks.Data[2].ListDepth == 0, "shift+tab outdents bullet item");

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
        Expect(doc.HasTypingMarks && (doc.TypingMarks & Wysiwyg::Mark::Bold), "collapsed toggle stores mark");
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
}
