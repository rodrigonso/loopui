#include "loopui/pch.h"
#include "loopui/ui/components/controls/breadcrumb.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/item_scope.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI::Breadcrumb
{
    namespace
    {
        ElementOptions CrumbOptions(ComponentSize size, bool current)
        {
            ElementOptions crumb = ElementOptions{}
                                       .Row()
                                       .AlignItems(AlignItems::Center)
                                       .Width(SizeFit())
                                       .Height(SizeFit())
                                       .MinHeight(ControlMinHeight(size))
                                       .Padding(Padding(ComponentPadding(size).Top, Sp(Theme::Spacing::XS)))
                                       .Gap(Sp(Theme::Spacing::XS))
                                       .Overflow(Overflow::Hidden)
                                       .BorderRadius(BorderRadius(ControlCornerRadius(size)));
            if (!current)
            {
                crumb.Behavior.MouseClickable = true;
                crumb.Behavior.Hoverable = true;
                crumb.Behavior.KeyboardFocusable = true;
                crumb.Style.Cursor = Cursor::Hand;
            }
            return crumb;
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber(data.Count));
        Json::ObjectSet(arena, &value, S("collapsedCount"), Json::MakeNumber(data.CollapsedCount));
        return value;
    }

    Json::Value ItemResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("icon"), CaptureIcon(arena, data.Icon));
        Json::ObjectSet(arena, &value, S("index"), Json::MakeNumber(data.Index));
        Json::ObjectSet(arena, &value, S("current"), Json::MakeBool(data.Current));
        return value;
    }

    struct BuildFrame : Internal::ItemScope<Item>
    {
        Icons::Icon Separator = {};
        u32 Hidden = 0;
        f32 Lit = 0;
        i32 Clicked = -1;
        bool OverflowClicked = false;
    };

    Element& Begin(const SChar* id, const Item* items, u32 count, const Options& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);

        ElementOptions defaults = ElementOptions{}.Width(SizeFit()).Height(SizeFit()).Padding(Padding(Sp(Theme::Spacing::XXS))).Gap(Sp(Theme::Spacing::XXS));
        ElementOptions root = MergeElementOptions(options, defaults);
        root.Layout.Direction = FlexDirection::Row;
        root.Layout.AlignItems = AlignItems::Center;
        root.Layout.Overflow = options.Layout.Overflow.Or(Overflow::Hidden);
        root.Behavior.ArrowNav = ArrowNav::Horizontal;
        root.Text = {};

        const bool collapse = options._MaxItems >= 2 && count > options._MaxItems;
        const u32 collapsedCount = collapse ? (count - options._MaxItems) : 0;
        Element& element = BeginContainer<Result>(id, root);
        auto& f = Internal::BeginItems<Result, BuildFrame>(element, items, count, options.Text, size);
        f.Hidden = collapsedCount;
        f.Separator = options._Separator ? options._Separator : Icons::Icon(Icons::Id::ChevronRight);
        element.DataAs<Result>().CollapsedCount = collapsedCount;
        return element;
    }

    u32 VisibleItemCount()
    {
        const auto& f = Internal::Items<Result>();
        return f.Count - f.Hidden;
    }

    u32 VisibleItemIndex(u32 visibleIndex)
    {
        const auto& f = Internal::Items<Result>();
        S_FAIL_IF(visibleIndex >= f.Count - f.Hidden);
        return visibleIndex ? visibleIndex + f.Hidden : 0;
    }

    namespace
    {
        Color LabelColor(const BuildFrame& f)
        {
            return f.Text.FontColor.Or(Color::Lerp(Theme::GetColor(Theme::ColorToken::TextSecondary), Theme::GetColor(Theme::ColorToken::Text), f.Lit));
        }

        void Separator(const BuildFrame& f, u32 index)
        {
            Icon(KeyedID(S("__sep"), index), f.Separator, IconOptions{}.FontColor(Chrome::FieldAffixColor()).FontSize(Em(Theme::Type::Caption)));
        }

        Element& BeginCrumb(BuildFrame& f, const SChar* id, const Item& item, u32 index, bool current)
        {
            Element& crumb = BeginContainer<ItemResult>(id, CrumbOptions(f.Size, current));
            crumb.DataAs<ItemResult>() = { CopyFrameString(item.Label), item.Icon, index, current };
            f.Lit = current ? 1.0f : crumb.State.EngagedT();
            return crumb;
        }

        ItemResult EndCrumb()
        {
            auto result = MakeResult<ItemResult>(EndContainer());
            const auto& f = Internal::Items<Result>();
            if (!result.Box->DataAs<ItemResult>().Current && result.Box->State.EngagedT() != f.Lit) UI::RequestNextFrame(UI::FrameReason::Animation);
            return result;
        }
    }

    Element& BeginItem(u32 index)
    {
        auto& f = Internal::Items<Result>();
        const Item& item = f.At(index);
        if (index) Separator(f, f.Hidden ? index + 1 : index);
        return BeginCrumb(f, KeyedID(S("__crumb"), index), item, index, index + 1 == f.Count);
    }

    ItemResult EndItem()
    {
        ItemResult result = EndCrumb();
        auto& f = Internal::Items<Result>();
        if (f.Next + 1 < f.Count && result.Activated()) f.Clicked = (i32)f.Next;
        if (++f.Next == 1 && f.Hidden)
        {
            Separator(f, 1);
            BeginCrumb(f, S("__ellipsis"), { SString_Literal(GetArena(), S("\u2026")), Icons::Id::More }, 1, false);
            Icon(S("__icon"), Icons::Id::More, IconOptions{}.FontColor(LabelColor(f)).FontSize(f.Text.FontSize.Or((u16)Theme::FontSize())));
            f.OverflowClicked = EndCrumb().Activated();
            f.Next += f.Hidden;
        }
        return result;
    }

    ItemResult BuildItem(u32 index)
    {
        const auto& f = Internal::Items<Result>();
        const auto& item = BeginItem(index).DataAs<ItemResult>();
        const Color color = LabelColor(f);
        const u16 size = f.Text.FontSize.Or((u16)Theme::FontSize());
        if (item.Icon) Icon(S("__icon"), item.Icon, IconOptions{}.FontColor(color).FontSize(size));
        if (!SString_IsEmpty(item.Label))
            Text(S("__label"), item.Label, f.LabelOptions().FontColor(color).FontSize(size).TextOverflow(f.Text.Overflow.Or(Renderer::TextOverflow::Ellipsis)));
        return EndItem();
    }

    Result End()
    {
        const auto& f = Internal::FinishItems<Result>();
        Result result = MakeResult<Result>(EndContainer());
        result.Clicked = f.Clicked;
        result.OverflowClicked = f.OverflowClicked;
        return result;
    }

    Result Build(const SChar* id, const Item* items, u32 count, const Options& options)
    {
        Begin(id, items, count, options);
        for (u32 i = 0, n = VisibleItemCount(); i < n; ++i) BuildItem(VisibleItemIndex(i));
        return End();
    }
}
