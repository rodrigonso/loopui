#include "loopui/pch.h"
#include "loopui/ui/components/empty_state.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/component.h"

namespace UI
{
    namespace
    {
        // The illustration's disc, and the share of it its glyph takes.
        constexpr u16 c_artDesign[(u32)ComponentSize::Count] = { 40, 56, 72 };
        constexpr f32 c_glyphScale = 0.5f;

        // The text's measure: past this a centred paragraph is hard to read, so the description
        // wraps instead of running the width of a wide view.
        constexpr u16 c_measureDesign = 360;

        // The icon on a muted disc, with an extra gap under it to set it apart from the text.
        void Illustration(Icons::Icon icon, ComponentSize size, u16 gap)
        {
            const u16 art = Theme::Sp(c_artDesign[(u32)size]);
            BeginContainer(S("__art"), ElementOptions{}
                                           .Width(SizePixels(art))
                                           .Height(SizePixels(art))
                                           .Horizontal()
                                           .JustifyContent(JustifyContent::Center)
                                           .AlignItems(AlignItems::Center)
                                           .FlexShrink(0)
                                           .Margin(Margin(0, 0, 0, gap))
                                           .BgColor(Theme::GetColor(Theme::ColorToken::SurfaceMuted))
                                           .CornerRadius(CornerRadius((u16)(art / 2))));
            Icon(S("__icon"), icon,
                IconOptions{}.FontSize((u16)((f32)art * c_glyphScale + 0.5f)).FontColor(Theme::GetColor(Theme::ColorToken::TextMuted)));
            EndContainer();
        }
    } // namespace

    Json::Value EmptyStateResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("title"), CaptureString(arena, data.Title));
        Json::ObjectSet(arena, &value, S("description"), CaptureString(arena, data.Description));
        Json::ObjectSet(arena, &value, S("icon"), CaptureIcon(arena, data.Icon));
        return value;
    }

    EmptyStateResult EmptyState(const SChar* id, SString title, SString description, const EmptyStateOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const ComponentMetrics metrics = GetComponentMetrics(size);
        const bool disabled = options.Behavior.Disabled.Or(false);
        const u16 fontSize = (u16)Theme::FontSize();

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFill())
                                      .Height(SizeFit())
                                      .Vertical()
                                      .AlignItems(AlignItems::Center)
                                      .JustifyContent(JustifyContent::Center)
                                      .Gap(metrics.Gap)
                                      .Padding(Padding(Theme::Sp(Theme::Spacing::XL), Theme::Sp(Theme::Spacing::XXL)));

        ElementOptions co = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);

        Element& element = BeginContainer<EmptyStateResult>(id, co);
        element.DataAs<EmptyStateResult>() = { CopyFrameString(title), CopyFrameString(description), options._Icon };

        bool action = false;
        {
            if (options._Icon) Illustration(options._Icon, size, metrics.Gap);

            const TextOptions textOptions = TextOptions{}
                                                   .Width(SizeFill())
                                                   .MaxWidth(SizePixels(Theme::Sp(c_measureDesign)))
                                                   .TextWrap(TextWrap::Wrap)
                                                   .TextAlign(Renderer::TextAlign::Center);

            if (!SString_IsEmpty(title))
                Text(S("__title"), title,
                    MergeTextOptions(options._Title,
                        TextOptions(textOptions)
                            .FontSize((u16)((f32)fontSize * Theme::Type::Large + 0.5f))
                            .Bold()
                            .FontColor(Theme::GetColor(Theme::ColorToken::Text))));

            if (!SString_IsEmpty(description))
                Text(S("__description"), description,
                    MergeTextOptions(options._Description,
                        TextOptions(textOptions).FontSize(fontSize).FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary))));

            if (!SString_IsEmpty(options._ActionLabel))
                action = Button(S("__action"), options._ActionLabel,
                    ButtonOptions{}.Primary().Size(size).Margin(Margin(0, metrics.Gap, 0, 0)).Disabled(disabled))
                             .Activated();
        }

        EmptyStateResult result = MakeResult<EmptyStateResult>(EndContainer());
        result.ActionActivated = action;
        return result;
    }
}
