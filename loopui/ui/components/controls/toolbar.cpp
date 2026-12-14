#include "loopui/pch.h"
#include "loopui/ui/components/controls/toolbar.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"

namespace UI
{
    namespace
    {
        ElementOptions BarOptions(const ElementOptionsData& options, const ElementOptionsData& defaults)
        {
            ElementOptions bar = MergeElementOptions(options, defaults);
            bar.Layout.Direction = bar.Layout.Direction.Or(FlexDirection::Row);
            bar.Layout.AlignItems = options.Layout.AlignItems.Or(AlignItems::Center);
            bar.Behavior.ArrowNav = bar.Layout.Direction.Or(FlexDirection::Row) == FlexDirection::Column ? ArrowNav::Vertical : ArrowNav::Horizontal;
            return bar;
        }
        bool InVerticalToolbar()
        {
            const Element* parent = GetCurrentParent();
            return parent && parent->Layout.Direction == FlexDirection::Column;
        }
    }
}

namespace UI::Toolbar
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("framed"), Json::MakeBool(data.Framed));
        return value;
    }

    Element& Begin(const SChar* id, const Options& options)
    {
        const bool vertical = options.Layout.Direction.Or(FlexDirection::Row) == FlexDirection::Column;
        ElementOptions defaults = options._Framed ? Chrome::Surface(Chrome::SurfaceRole::Panel).Padding(Padding(Sp(Theme::Spacing::XS)))
                                                  : ElementOptions{}.Padding(Padding(0));
        defaults.Width(vertical ? SizeFit() : SizeFill()).Height(vertical ? SizeFill() : SizeFit()).Gap(Sp(Theme::Spacing::XXS));

        Element& element = BeginContainer<Result>(id, BarOptions(options, defaults));
        element.DataAs<Result>().Framed = options._Framed;
        return element;
    }

    Result End() { return MakeResult<Result>(EndContainer()); }

    DividerResult Separator(const SChar* id)
    {
        if (InVerticalToolbar())
        {
            return Divider(id, DividerOptions{}
                                   .Width(SizePixels(Sp(Theme::Spacing::XL)))
                                   .AlignSelf(AlignSelf::Center)
                                   .Margin(Margin(Sp(Theme::Spacing::XS), 0)));
        }
        return Divider(id, DividerOptions{}
                               .Vertical()
                               .Height(SizePixels(Sp(Theme::Spacing::XL)))
                               .AlignSelf(AlignSelf::Center)
                               .Margin(Margin(0, Sp(Theme::Spacing::XS))));
    }

    ElementResult Spacer(const SChar* id)
    {
        Element& spacer = MakeElement(id, InVerticalToolbar() ? ElementOptions{}.Width(SizePixels(1)).Height(SizeFill())
                                                              : ElementOptions{}.Width(SizeFill()).Height(SizePixels(1)));
        return ResultFromElement(&spacer);
    }
}

namespace UI::StatusBar
{
    Element& Begin(const SChar* id, const Options& options)
    {
        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFill())
                                      .Height(SizeFit())
                                      .Padding(ComponentPadding(ComponentSize::Small))
                                      .Gap(ComponentGap(ComponentSize::Small))
                                      .Border(Border(DividerThickness(), 0, 0, 0))
                                      .BorderColor(Chrome::DividerColor())
                                      .BackgroundColor(Theme::GetColor(Theme::ColorToken::Surface));
        ElementOptions bar = BarOptions(options, defaults);
        bar._Size = options._Size.Or(ComponentSize::Small);

        return BeginContainer<Result>(id, bar);
    }

    Result End() { return MakeResult<Result>(EndContainer()); }

    TextResult Text(const SChar* id, SString text, const TextOptions& options)
    {
        TextOptions defaults = TextOptions{}
                                      .FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary))
                                      .FontSize(Em(Theme::Type::Small))
                                      .TextOverflow(Renderer::TextOverflow::Ellipsis);
        return UI::Text(id, text, TextOptions(MergeElementOptions(options, defaults)));
    }

    Json::Value ItemResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("icon"), CaptureIcon(arena, data.Icon));
        return value;
    }

    Element& BeginItem(const SChar* id, const ItemOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFit())
                                      .Height(SizeFit())
                                      .Padding(ComponentPadding(size))
                                      .Gap(ComponentGap(size))
                                      .BorderRadius(BorderRadius(ControlCornerRadius(size)));
        ElementOptions item = MergeElementOptions(options, defaults);
        item.Layout.Direction = FlexDirection::Row;
        item.Layout.JustifyContent = options.Layout.JustifyContent.Or(JustifyContent::Center);
        item.Layout.AlignItems = AlignItems::Center;
        item.Behavior.MouseClickable = item.Behavior.MouseClickable.Or(true);
        item.Behavior.Hoverable = item.Behavior.Hoverable.Or(true);
        item.Behavior.KeyboardFocusable = options.Behavior.KeyboardFocusable.Or(true);
        item.Style.Cursor = options.Style.Cursor.Or(Cursor::Hand);
        item.Text.FontColor = options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::TextSecondary));
        item.Text.FontSize = options.Text.FontSize.Or(Em(Theme::Type::Small));

        Element& element = BeginContainer<ItemResult>(id, item);
        element.DataAs<ItemResult>() = {};
        return element;
    }

    ItemResult EndItem()
    {
        S_FAIL_IF(!GetCurrentParent()->Is<ItemResult>(), S("StatusBar: EndItem without BeginItem"));
        return MakeResult<ItemResult>(EndContainer());
    }

    ItemResult BuildItem(const SChar* id, SString label, Icons::Icon icon, const ItemOptions& options)
    {
        auto& data = BeginItem(id, options).DataAs<ItemResult>();
        data.Label = CopyFrameString(label);
        data.Icon = icon;

        const auto& text = GetInheritedStyle().Text;
        if (icon) Icon(S("__icon"), icon, IconOptions{}.FontSize(*text.FontSize).FontColor(*text.FontColor));
        if (!SString_IsEmpty(label)) UI::Text(S("__label"), label, TextOptions::Of(options).FontSize(*text.FontSize).FontColor(*text.FontColor));
        return EndItem();
    }
}
