#include "loopui/pch.h"
#include "loopui/ui/components/controls/breadcrumb.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI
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

    Json::Value BreadcrumbResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber(data.Count));
        Json::ObjectSet(arena, &value, S("collapsedCount"), Json::MakeNumber(data.CollapsedCount));
        return value;
    }

    Json::Value BreadcrumbItemResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("icon"), CaptureIcon(arena, data.Icon));
        Json::ObjectSet(arena, &value, S("index"), Json::MakeNumber(data.Index));
        Json::ObjectSet(arena, &value, S("current"), Json::MakeBool(data.Current));
        return value;
    }

    BreadcrumbResult Breadcrumb(const SChar* id, const BreadcrumbItem* items, u32 count, const BreadcrumbOptions& options)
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
        const u32 tailStart = collapse ? (1 + collapsedCount) : 0;
        const Icons::Icon separatorIcon = options._Separator ? options._Separator : Icons::Icon(Icons::Id::ChevronRight);

        Element& element = BeginContainer<BreadcrumbResult>(id, root);
        element.DataAs<BreadcrumbResult>().Count = count;
        element.DataAs<BreadcrumbResult>().CollapsedCount = collapsedCount;

        i32 clicked = -1;
        bool overflowClicked = false;
        const Color separatorColor = Chrome::FieldAffixColor();
        const u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());

        auto emitItem = [&](const SChar* itemID, SString label, Icons::Icon icon, u32 index, bool current, bool renderLabel) -> bool
        {
            Element& crumbElement = BeginContainer<BreadcrumbItemResult>(itemID, CrumbOptions(size, current));
            auto& data = crumbElement.DataAs<BreadcrumbItemResult>();
            data.Label = CopyFrameString(label);
            data.Icon = icon;
            data.Index = index;
            data.Current = current;

            const f32 lit = current ? 1.0f : crumbElement.State.EngagedT();
            const Color color = options.Text.FontColor.Or(
                Color::Lerp(Theme::GetColor(Theme::ColorToken::TextSecondary), Theme::GetColor(Theme::ColorToken::Text), lit));
            if (icon) Icon(S("__icon"), icon, IconOptions{}.FontColor(color).FontSize(fontSize));
            if (renderLabel && !SString_IsEmpty(label))
            {
                Text(S("__label"), label,
                    TextOptions::Of(options).FontColor(color).FontSize(fontSize).TextOverflow(options.Text.Overflow.Or(Renderer::TextOverflow::Ellipsis)));
            }

            const ElementResult crumbResult = EndContainer();
            if (!current && crumbElement.State.EngagedT() != lit) UI::RequestNextFrame(UI::FrameReason::Animation);
            return !current && crumbResult.Activated();
        };

        auto emitCrumb = [&](u32 i)
        {
            if (emitItem(KeyedID(S("__crumb"), i), items[i].Label, items[i].Icon, i, i + 1 == count, true)) clicked = (i32)i;
        };

        auto emitSeparator = [&](u32 sepIndex)
        {
            Icon(KeyedID(S("__sep"), sepIndex), separatorIcon,
                IconOptions{}.FontColor(separatorColor).FontSize(Em(Theme::Type::Caption)));
        };

        if (collapse)
        {
            emitCrumb(0);
            emitSeparator(1);
            overflowClicked = emitItem(S("__ellipsis"), SString_Literal(GetArena(), S("\u2026")), Icons::Id::More, 1, false, false);
            for (u32 i = tailStart; i < count; ++i)
            {
                emitSeparator(i + 1);
                emitCrumb(i);
            }
        }
        else
        {
            for (u32 i = 0; i < count; ++i)
            {
                if (i > 0) emitSeparator(i);
                emitCrumb(i);
            }
        }

        BreadcrumbResult result = MakeResult<BreadcrumbResult>(EndContainer());
        result.Clicked = clicked;
        result.OverflowClicked = overflowClicked;
        return result;
    }
}
