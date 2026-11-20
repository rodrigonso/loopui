#include "loopui/pch.h"
#include "loopui/ui/components/link.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"

namespace UI
{
    Json::Value LinkResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("underlined"), Json::MakeBool(data.Underlined));
        return value;
    }

    LinkResult Link(const SChar* id, SString label, const LinkOptions& options)
    {
        const u16 styleFlags = options.Text.StyleFlags.Or(Renderer::TextStyle_None);
        const bool alwaysUnderlined = (styleFlags & Renderer::TextStyle_Underline) != 0;
        const bool disabled = options.Behavior.Disabled.Or(false);

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFit())
                                      .Height(SizeFit())
                                      .Padding(Padding(0, Sp(Theme::Spacing::XXS)))
                                      .BorderRadius(BorderRadius(ControlCornerRadius(ComponentSize::Small)));
        ElementOptions root = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);
        root.Layout.Direction = FlexDirection::Row;
        root.Layout.AlignItems = AlignItems::Center;
        root.Behavior.MouseClickable = root.Behavior.MouseClickable.Or(true);
        root.Behavior.Hoverable = root.Behavior.Hoverable.Or(true);
        // A link marks itself with its underline, not with a filled box under the pointer.
        root.Behavior.SuppressHoverOverlay = true;
        root.Behavior.SuppressPressedOverlay = true;
        root.Behavior.KeyboardFocusable = options.Behavior.KeyboardFocusable.Or(true);
        root.Style.Cursor = options.Style.Cursor.Or(Cursor::Hand);
        root.Text = {};

        Element& element = BeginContainer<LinkResult>(id, root);

        // Hot is last frame's, which is the frame the pointer was seen over the link.
        const bool underlined = alwaysUnderlined || (!disabled && element.State.IsHot);
        auto& data = element.DataAs<LinkResult>();
        data.Label = CopyFrameString(label);
        data.Underlined = underlined;

        TextOptions labelOptions = {};
        labelOptions.Text = options.Text;
        labelOptions.Text.FontColor = options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::Accent));
        labelOptions.Text.StyleFlags = (u16)(underlined ? (styleFlags | Renderer::TextStyle_Underline) : styleFlags);
        Text(S("__label"), label, TextOptions(labelOptions).TextWrap(labelOptions.Text.Wrapping.Or(TextWrap::NoWrap)));

        LinkResult result = MakeResult<LinkResult>(EndContainer());
        // Hover only becomes known at the end of the build, so a change shows on the next frame.
        if (!alwaysUnderlined && !disabled && (bool)element.State.IsHot != underlined) Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
        return result;
    }
}
