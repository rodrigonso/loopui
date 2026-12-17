#include "loopui/pch.h"
#include "loopui/ui/components/controls/pagination.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI::Pagination
{
    namespace
    {
        constexpr u32 c_maxTokens = 64;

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

    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("page"), Json::MakeNumber(data.Page));
        Json::ObjectSet(arena, &value, S("pageCount"), Json::MakeNumber(data.PageCount));
        Json::ObjectSet(arena, &value, S("compact"), Json::MakeBool(data.Compact));
        return value;
    }

    Result Build(const SChar* id, u32 currentPage, u32 pageCount, const Options& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const bool disabled = options.Behavior.Disabled.Or(false);
        const u32 effectiveCount = max(1u, pageCount);
        const u32 page = min(max(1u, currentPage), effectiveCount);

        ElementOptions root = options.WithDefaults(ElementOptions{}.Width(SizeFit()).Height(SizeFit()).Gap(Sp(Theme::Spacing::XS)));
        root.Row().AlignItems(AlignItems::Center);
        root.Behavior.ArrowNav = ArrowNav::Horizontal;
        root.Text = {};

        Element& element = BeginContainer<Result>(id, root);

        u32 nextPage = page;
        const bool atStart = disabled || page <= 1u;
        const bool atEnd = disabled || page >= effectiveCount;
        const Size slotSide = ControlMinHeight(size);
        auto navButton = [&](bool inactive) {
            Button::Options button = {};
            button.Size(size).Ghost().Disabled(inactive).MinWidth(slotSide).MinHeight(slotSide);
            button.Text = options.Text;
            return button;
        };

        if (options._ShowEdges && Button::BuildIcon(S("__first"), IconId::Previous, navButton(atStart)).Activated()) nextPage = 1u;

        if (Button::BuildIcon(S("__prev"), IconId::ChevronLeft, navButton(atStart)).Activated() && page > 1u)
        {
            nextPage = page - 1u;
        }

        if (options._Compact)
        {
            SChar summary[32];
            SStr_Format(summary, S("%u / %u"), page, effectiveCount);

            TextOptions labelOpts = TextOptions::Of(options)
                                        .Padding(Padding(0, Sp(Theme::Spacing::S)))
                                        .FontColor(options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::TextSecondary)))
                                        .TextWrap(TextWrap::NoWrap);
            Text(S("__summary"), SString_FromCStr(GetArena(), summary), labelOpts);
        }
        else
        {
            u32 tokens[c_maxTokens];
            const u32 tokenCount = BuildPageTokens(page, effectiveCount, options._BoundaryCount, options._SiblingCount, tokens, c_maxTokens);
            // Keep short page numbers square like the arrows; allow wider numbers to grow.
            const Padding pagePadding(ComponentPadding(size).Top, Sp(Theme::Spacing::XS));
            u32 ellipsisIndex = 0;
            for (u32 i = 0; i < tokenCount; ++i)
            {
                const u32 tok = tokens[i];
                if (tok == 0)
                {
                    TextOptions ellOpts = TextOptions::Of(options)
                                              .Width(slotSide)
                                              .Height(slotSide)
                                              .TextAlign(Renderer::TextAlign::Center)
                                              .FontColor(options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::TextMuted)))
                                              .TextWrap(TextWrap::NoWrap);
                    Text(KeyedID(S("__ellipsis"), ellipsisIndex++), SString_Literal(GetArena(), S("\u2026")), ellOpts);
                }
                else
                {
                    SChar numBuf[16];
                    SStr_Format(numBuf, S("%u"), tok);
                    auto button = navButton(disabled);
                    button.Padding(pagePadding);
                    if (tok == page) button.Primary().Selected();
                    if (Button::Build(KeyedID(S("__page"), tok), SString_FromCStr(GetArena(), numBuf), button).Activated()) nextPage = tok;
                }
            }
        }

        if (Button::BuildIcon(S("__next"), IconId::ChevronRight, navButton(atEnd)).Activated() && page < effectiveCount)
        {
            nextPage = page + 1u;
        }

        if (options._ShowEdges && Button::BuildIcon(S("__last"), IconId::Next, navButton(atEnd)).Activated()) nextPage = effectiveCount;

        const bool changed = nextPage != page;
        element.DataAs<Result>() = { nextPage, effectiveCount, options._Compact != 0 };

        Result result = MakeResult<Result>(EndContainer());
        result.Page = nextPage;
        result.Changed = changed;
        return result;
    }
}
