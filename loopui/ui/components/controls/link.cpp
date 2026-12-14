#include "loopui/pch.h"
#include "loopui/ui/components/controls/link.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI::Link
{
    namespace
    {
        void ApplyUnderline(Element* parent)
        {
            for (Element* child = FirstChildOf(parent); child; child = NextSiblingOf(child))
            {
                if (child->Is<TextResult>()) child->DataAs<TextResult>().Decorations |= Renderer::TextDecoration_Underline;
                ApplyUnderline(child);
            }
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("underlined"), Json::MakeBool(data.Underlined));
        return value;
    }

    Element& Begin(const SChar* id, const Options& options)
    {
        const u8 decorations = options.Text.ResolvedDecorations();
        const bool alwaysUnderlined = (decorations & Renderer::TextDecoration_Underline) != 0;
        const bool disabled = options.Behavior.Disabled.Or(false);

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFit())
                                      .Height(SizeFit())
                                      .Padding(Padding(0, Sp(Theme::Spacing::XXS)))
                                      .BorderRadius(BorderRadius(ControlCornerRadius(ComponentSize::Small)));
        ElementOptions root = MergeElementOptions(options, defaults);
        root.Layout.Direction = FlexDirection::Row;
        root.Layout.AlignItems = AlignItems::Center;
        root.Behavior.MouseClickable = root.Behavior.MouseClickable.Or(true);
        root.Behavior.Hoverable = root.Behavior.Hoverable.Or(true);
        root.Behavior.SuppressHoverOverlay = true;
        root.Behavior.SuppressPressedOverlay = true;
        root.Behavior.KeyboardFocusable = options.Behavior.KeyboardFocusable.Or(true);
        root.Style.Cursor = options.Style.Cursor.Or(Cursor::Hand);
        root.Text.FontColor = options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::Accent));

        Element& element = BeginContainer<Result>(id, root);

        const bool underlined = alwaysUnderlined || (!disabled && element.State.IsHot);
        auto& data = element.DataAs<Result>();
        data.Label = {};
        data.HoverUnderline = !alwaysUnderlined && !disabled;
        data.Underlined = underlined;

        return element;
    }

    Result Build(const SChar* id, SString label, const Options& options)
    {
        Element& element = Begin(id, options);
        element.DataAs<Result>().Label = CopyFrameString(label);
        TextOptions labelOptions = {};
        labelOptions.Text = options.Text;
        labelOptions.Text.FontColor = options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::Accent));
        Text(S("__label"), label, TextOptions(labelOptions).TextWrap(labelOptions.Text.Wrapping.Or(TextWrap::NoWrap)));

        return End();
    }

    Result End()
    {
        Element& element = *GetCurrentParent();
        const auto& data = element.DataAs<Result>();
        if (data.Underlined) ApplyUnderline(&element);
        Result result = MakeResult<Result>(EndContainer());
        if (data.HoverUnderline && (bool)element.State.IsHot != data.Underlined) UI::RequestNextFrame(UI::FrameReason::Animation);
        return result;
    }
}
