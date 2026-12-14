#pragma once
#include "loopui/ui/ui.h"

namespace UI::Internal
{
    template <typename TItem>
    struct ItemScope
    {
        const TItem* Items = nullptr;
        u32 Count = 0;
        u32 Next = 0;
        ElementText Text = {};
        ComponentSize Size = ComponentSize::Medium;

        const TItem& At(u32 index) const
        {
            S_FAIL_IF(index != Next || index >= Count, LOOPUI_S("Emit each visible item once in model order"));
            return Items[index];
        }

        TextOptions LabelOptions() const
        {
            TextOptions options;
            options.Text = Text;
            options.Text.Wrapping = Text.Wrapping.Or(TextWrap::NoWrap);
            return options;
        }
    };

    template <typename TResult, typename TFrame, typename TItem>
    TFrame& BeginItems(Element& root, const TItem* items, u32 count, const ElementText& text, ComponentSize size)
    {
        S_FAIL_IF(count && !items);
        auto& data = root.DataAs<TResult>();
        data.Count = count;
        data.Frame = SArena_Push<TFrame>(GetArena());
        auto& frame = *data.Frame;
        frame.Items = items;
        frame.Count = count;
        frame.Text = text;
        if (text.FontFamily) frame.Text.FontFamily = SString_Cstr(SString_FromCStr(GetArena(), text.FontFamily));
        frame.Size = size;
        return frame;
    }

    template <typename TResult>
    auto& Items()
    {
        auto* frame = GetCurrentParent()->DataAs<TResult>().Frame;
        S_FAIL_IF(!frame, LOOPUI_S("No active item sequence"));
        return *frame;
    }

    template <typename TResult>
    const auto& FinishItems()
    {
        auto& frame = Items<TResult>();
        S_FAIL_IF(frame.Next != frame.Count, LOOPUI_S("Missing items before End"));
        GetCurrentParent()->DataAs<TResult>().Frame = nullptr;
        return frame;
    }
}
