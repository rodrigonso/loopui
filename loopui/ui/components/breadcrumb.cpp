#include "loopui/pch.h"
#include "loopui/ui/components/breadcrumb.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/text/text.h"

namespace UI
{
    namespace
    {
        // Every crumb but the current one leads somewhere, so only those take the pointer and focus.
        ElementOptions CrumbOptions(ComponentSize size, bool current)
        {
            ElementOptions crumb = ElementOptions{}
                                       .Horizontal()
                                       .AlignItems(AlignItems::Center)
                                       .Width(SizeFit())
                                       .Height(SizeFit())
                                       .MinHeight(ControlMinHeight(size))
                                       .Padding(Padding(Sp(Theme::Spacing::XS), ComponentPadding(size).Top))
                                       .Gap(Sp(Theme::Spacing::XS))
                                       .Overflow(Overflow::Hidden)
                                       .CornerRadius(CornerRadius(ControlCornerRadius(size)));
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
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber(data.Count));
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

        // The inset leaves room for an item's focus ring, which the clip would otherwise cut.
        ElementOptions defaults = ElementOptions{}.Width(SizeFit()).Height(SizeFit()).Padding(Padding(Sp(Theme::Spacing::XXS))).Gap(Sp(Theme::Spacing::XXS));
        ElementOptions root = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);
        root.Layout.Direction = Direction::Horizontal;
        root.Layout.AlignItems = AlignItems::Center;
        // Hidden lets the row shrink in a narrow parent, and the labels ellipsize instead.
        root.Layout.Overflow = options.Layout.Overflow.Or(Overflow::Hidden);
        root.Behavior.KeyboardNavRootX = true;
        root.Behavior.KeyboardNavRootTransparent = true;
        root.Text = {};

        Element& element = BeginContainer<BreadcrumbResult>(id, root);
        element.DataAs<BreadcrumbResult>().Count = count;

        i32 clicked = -1;
        const Color separatorColor = Chrome::FieldAffixColor();
        const u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        for (u32 i = 0; i < count; ++i)
        {
            const BreadcrumbItem& item = items[i];
            const bool current = i + 1 == count;

            if (i > 0)
            {
                Icon(KeyedID(S("__sep"), i), Icons::Icon(Icons::Id::ChevronRight),
                    IconOptions{}.FontColor(separatorColor).FontSize(Em(Theme::Type::Caption)));
            }

            Element& crumbElement = BeginContainer<BreadcrumbItemResult>(KeyedID(S("__crumb"), i), CrumbOptions(size, current));
            auto& data = crumbElement.DataAs<BreadcrumbItemResult>();
            data.Label = CopyFrameString(item.Label);
            data.Icon = item.Icon;
            data.Index = i;
            data.Current = current;

            // The current place reads as primary text; the way back reads secondary and brightens
            // as the pointer reaches or presses it. The blend is last frame's; a caller's colour wins.
            const f32 lit = current ? 1.0f : crumbElement.State.EngagedT();
            const Color color = options.Text.FontColor.Or(
                Color::Lerp(Theme::GetColor(Theme::ColorToken::TextSecondary), Theme::GetColor(Theme::ColorToken::Text), lit));
            if (item.Icon) Icon(S("__icon"), item.Icon, IconOptions{}.FontColor(color).FontSize(fontSize));
            if (!SString_IsEmpty(item.Label))
            {
                Text(S("__label"), item.Label,
                    TextOptions::Of(options).FontColor(color).FontSize(fontSize).TextOverflow(options.Text.Overflow.Or(Renderer::TextOverflow::Ellipsis)));
            }

            const ElementResult crumbResult = EndContainer();
            if (!current && crumbResult.Activated()) clicked = (i32)i;
            // The blend settles at the end of the build, so its last step shows on the next frame.
            if (!current && crumbElement.State.EngagedT() != lit) Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
        }

        BreadcrumbResult result = MakeResult<BreadcrumbResult>(EndContainer());
        result.Clicked = clicked;
        return result;
    }
}
