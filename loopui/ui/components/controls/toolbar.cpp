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

    Json::Value ToolbarResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("framed"), Json::MakeBool(data.Framed));
        return value;
    }

    Element& BeginToolbar(const SChar* id, const ToolbarOptions& options)
    {
        const bool vertical = options.Layout.Direction.Or(FlexDirection::Row) == FlexDirection::Column;
        ElementOptions defaults = options._Framed ? Chrome::Surface(Chrome::SurfaceRole::Panel).Padding(Padding(Sp(Theme::Spacing::XS)))
                                                  : ElementOptions{}.Padding(Padding(0));
        defaults.Width(vertical ? SizeFit() : SizeFill()).Height(vertical ? SizeFill() : SizeFit()).Gap(Sp(Theme::Spacing::XXS));

        Element& element = BeginContainer<ToolbarResult>(id, BarOptions(options, defaults));
        element.DataAs<ToolbarResult>().Framed = options._Framed;
        return element;
    }

    ToolbarResult EndToolbar() { return MakeResult<ToolbarResult>(EndContainer()); }

    DividerResult ToolbarSeparator(const SChar* id)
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

    ElementResult ToolbarSpacer(const SChar* id)
    {
        Element& spacer = MakeElement(id, InVerticalToolbar() ? ElementOptions{}.Width(SizePixels(1)).Height(SizeFill())
                                                              : ElementOptions{}.Width(SizeFill()).Height(SizePixels(1)));
        return ResultFromElement(&spacer);
    }

    Element& BeginStatusBar(const SChar* id, const StatusBarOptions& options)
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

        return BeginContainer<StatusBarResult>(id, bar);
    }

    StatusBarResult EndStatusBar() { return MakeResult<StatusBarResult>(EndContainer()); }

    TextResult StatusBarText(const SChar* id, SString text, const TextOptions& options)
    {
        TextOptions defaults = TextOptions{}
                                      .FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary))
                                      .FontSize(Em(Theme::Type::Small))
                                      .TextOverflow(Renderer::TextOverflow::Ellipsis);
        return Text(id, text, TextOptions(MergeElementOptions(options, defaults)));
    }

    Json::Value StatusBarItemResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("icon"), CaptureIcon(arena, data.Icon));
        return value;
    }

    StatusBarItemResult StatusBarItem(const SChar* id, SString label, Icons::Icon icon, const StatusBarItemOptions& options)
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
        item.Text = {};

        Element& element = BeginContainer<StatusBarItemResult>(id, item);
        auto& data = element.DataAs<StatusBarItemResult>();
        data.Label = CopyFrameString(label);
        data.Icon = icon;

        const Color color = options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::TextSecondary));
        const u16 fontSize = options.Text.FontSize.Or(Em(Theme::Type::Small));
        if (icon) Icon(S("__icon"), icon, IconOptions{}.FontColor(color).FontSize(fontSize));
        if (!SString_IsEmpty(label)) Text(S("__label"), label, TextOptions::Of(options).FontColor(color).FontSize(fontSize));

        return MakeResult<StatusBarItemResult>(EndContainer());
    }
}
