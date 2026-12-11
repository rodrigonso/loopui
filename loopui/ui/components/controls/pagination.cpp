#include "loopui/pch.h"
#include "loopui/ui/components/controls/pagination.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI
{
    namespace
    {
        constexpr u32 c_maxTokens = 64;

        u32 FormatU32(u32 value, SChar* buffer, u32 capacity)
        {
            SChar tmp[16];
            u32 len = 0;
            do
            {
                tmp[len++] = (SChar)(u'0' + (value % 10u));
                value /= 10u;
            } while (value > 0 && len < 16);

            u32 out = 0;
            while (len > 0 && out + 1 < capacity) buffer[out++] = tmp[--len];
            buffer[out] = 0;
            return out;
        }

        // Token value 0 represents an ellipsis; non-zero values are 1-based page numbers.
        u32 BuildPageTokens(u32 currentPage, u32 pageCount, u32 boundary, u32 sibling, u32* outTokens, u32 maxTokens)
        {
            if (pageCount == 0 || maxTokens == 0) return 0;

            u32 count = 0;
            auto push = [&](u32 token)
            {
                if (count < maxTokens) outTokens[count++] = token;
            };

            const u32 fullLimit = 2u * boundary + 2u * sibling + 3u;
            if (pageCount <= fullLimit)
            {
                for (u32 p = 1; p <= pageCount; ++p) push(p);
                return count;
            }

            const u32 windowSpan = 2u * sibling;
            u32 winStart = currentPage > sibling ? currentPage - sibling : 1u;
            u32 winEnd = winStart + windowSpan;
            if (winEnd > pageCount)
            {
                winEnd = pageCount;
                winStart = winEnd > windowSpan ? winEnd - windowSpan : 1u;
            }

            if (winStart <= boundary + 2u)
            {
                winStart = 1u;
                const u32 minEnd = boundary + windowSpan + 2u;
                if (winEnd < minEnd) winEnd = minEnd < pageCount ? minEnd : pageCount;
            }
            if (winEnd + boundary + 1u >= pageCount)
            {
                winEnd = pageCount;
                const u32 span = boundary + windowSpan + 1u;
                const u32 maxStart = pageCount > span ? pageCount - span : 1u;
                if (winStart > maxStart) winStart = maxStart;
            }

            u32 last = 0;
            const u32 startEnd = boundary < pageCount ? boundary : pageCount;
            for (u32 p = 1; p <= startEnd; ++p)
            {
                push(p);
                last = p;
            }

            if (winStart > last + 2u) push(0);
            else if (winStart == last + 2u)
            {
                push(last + 1u);
                last++;
            }

            const u32 midStart = winStart > last + 1u ? winStart : last + 1u;
            const u32 midEnd = winEnd < pageCount ? winEnd : pageCount;
            for (u32 p = midStart; p <= midEnd; ++p)
            {
                push(p);
                last = p;
            }

            const u32 endStart = pageCount >= boundary ? (pageCount - boundary + 1u) : 1u;
            if (endStart > last + 2u) push(0);
            else if (endStart == last + 2u)
            {
                push(last + 1u);
                last++;
            }

            const u32 tailStart = endStart > last + 1u ? endStart : last + 1u;
            for (u32 p = tailStart; p <= pageCount; ++p)
            {
                push(p);
                last = p;
            }

            return count;
        }

        ButtonOptions NavButtonOptions(ComponentSize size, const PaginationOptions& options, bool disabled, bool active)
        {
            ButtonOptions btn = ButtonOptions{}.Size(size).Disabled(disabled);
            btn.Text = options.Text;
            if (active)
            {
                btn.Primary().Selected(true);
            }
            else
            {
                btn.Ghost();
            }
            const u16 minSide = ControlMinHeight(size).Value;
            btn.MinWidth(SizePixels(minSide)).MinHeight(SizePixels(minSide));
            return btn;
        }
    }

    Json::Value PaginationResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("page"), Json::MakeNumber(data.Page));
        Json::ObjectSet(arena, &value, S("pageCount"), Json::MakeNumber(data.PageCount));
        Json::ObjectSet(arena, &value, S("compact"), Json::MakeBool(data.Compact));
        return value;
    }

    PaginationResult Pagination(const SChar* id, u32 currentPage, u32 pageCount, const PaginationOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const bool disabled = options.Behavior.Disabled.Or(false);
        const u32 effectiveCount = pageCount > 0 ? pageCount : 1u;
        u32 page = currentPage < 1u ? 1u : (currentPage > effectiveCount ? effectiveCount : currentPage);

        ElementOptions defaults = ElementOptions{}
                                      .Row()
                                      .Width(SizeFit())
                                      .Height(SizeFit())
                                      .AlignItems(AlignItems::Center)
                                      .Gap(Sp(Theme::Spacing::XS));
        ElementOptions root = MergeElementOptions(options, defaults);
        root.Layout.Direction = FlexDirection::Row;
        root.Layout.AlignItems = AlignItems::Center;
        root.Behavior.ArrowNav = ArrowNav::Horizontal;
        root.Text = {};

        Element& element = BeginContainer<PaginationResult>(id, root);

        u32 nextPage = page;
        const bool atStart = disabled || page <= 1u;
        const bool atEnd = disabled || page >= effectiveCount;

        if (options._ShowEdges)
        {
            if (IconButton(S("__first"), IconId::Previous, NavButtonOptions(size, options, atStart, false)).Activated()) nextPage = 1u;
        }

        if (IconButton(S("__prev"), IconId::ChevronLeft, NavButtonOptions(size, options, atStart, false)).Activated() && page > 1u)
        {
            nextPage = page - 1u;
        }

        if (options._Compact)
        {
            SChar pageBuf[16];
            SChar countBuf[16];
            FormatU32(page, pageBuf, 16);
            FormatU32(effectiveCount, countBuf, 16);
            SString summary = SString_MakeEmpty(GetArena(), 40);
            SString_InsertRange(summary, SString_Length(summary), pageBuf, (u32)SStr_Length(pageBuf));
            SString_InsertRange(summary, SString_Length(summary), S(" / "), 3);
            SString_InsertRange(summary, SString_Length(summary), countBuf, (u32)SStr_Length(countBuf));

            TextOptions labelOpts = TextOptions::Of(options)
                                        .Padding(Padding(0, Sp(Theme::Spacing::S)))
                                        .FontColor(options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::TextSecondary)))
                                        .TextWrap(TextWrap::NoWrap);
            Text(S("__summary"), summary, labelOpts);
        }
        else
        {
            u32 tokens[c_maxTokens];
            const u32 tokenCount = BuildPageTokens(page, effectiveCount, options._BoundaryCount, options._SiblingCount, tokens, c_maxTokens);
            const u16 slotSide = ControlMinHeight(size).Value;
            u32 ellipsisIndex = 0;
            for (u32 i = 0; i < tokenCount; ++i)
            {
                const u32 tok = tokens[i];
                if (tok == 0)
                {
                    TextOptions ellOpts = TextOptions::Of(options)
                                              .Width(SizePixels(slotSide))
                                              .Height(SizePixels(slotSide))
                                              .TextAlign(Renderer::TextAlign::Center)
                                              .FontColor(options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::TextMuted)))
                                              .TextWrap(TextWrap::NoWrap);
                    Text(KeyedID(S("__ellipsis"), ellipsisIndex++), SString_Literal(GetArena(), S("\u2026")), ellOpts);
                }
                else
                {
                    SChar numBuf[16];
                    FormatU32(tok, numBuf, 16);
                    SString label = SString_FromCStr(GetArena(), numBuf);
                    const bool active = tok == page;
                    ButtonOptions btnOpts = NavButtonOptions(size, options, disabled, active).Padding(Padding(ComponentPadding(size).Top, Sp(Theme::Spacing::XS)));
                    if (Button(KeyedID(S("__page"), tok), label, btnOpts).Activated()) nextPage = tok;
                }
            }
        }

        if (IconButton(S("__next"), IconId::ChevronRight, NavButtonOptions(size, options, atEnd, false)).Activated() && page < effectiveCount)
        {
            nextPage = page + 1u;
        }

        if (options._ShowEdges)
        {
            if (IconButton(S("__last"), IconId::Next, NavButtonOptions(size, options, atEnd, false)).Activated()) nextPage = effectiveCount;
        }

        const bool changed = nextPage != page;
        element.DataAs<PaginationResult>() = { nextPage, effectiveCount, options._Compact != 0 };

        PaginationResult result = MakeResult<PaginationResult>(EndContainer());
        result.Page = nextPage;
        result.Changed = changed;
        return result;
    }
}
