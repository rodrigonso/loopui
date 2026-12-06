#include "loopui/pch.h"
#include "loopui/ui/components/controls/empty_state.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/internal/component.h"

namespace UI
{
    namespace
    {
        constexpr u16 c_artDesign[(u32)ComponentSize::Count] = { 40, 56, 72 };
        constexpr f32 c_glyphScale = 0.5f;

        constexpr u16 c_measureDesign = 360;

        void Illustration(Icons::Icon icon, ComponentSize size, u16 gap)
        {
            const u16 art = Theme::Sp(c_artDesign[(u32)size]);
            BeginContainer(S("__art"), ElementOptions{}
                                           .Width(SizePixels(art))
                                           .Height(SizePixels(art))
                                           .Row()
                                           .JustifyContent(JustifyContent::Center)
                                           .AlignItems(AlignItems::Center)
                                           .FlexShrink(0)
                                           .Margin(Margin(0, 0, gap, 0))
                                           .BackgroundColor(Theme::GetColor(Theme::ColorToken::SurfaceMuted))
                                           .BorderRadius(BorderRadius((u16)(art / 2))));
            Icon(S("__icon"), icon,
                IconOptions{}.FontSize((u16)((f32)art * c_glyphScale + 0.5f)).FontColor(Theme::GetColor(Theme::ColorToken::TextMuted)));
            EndContainer();
        }
    }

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
                                      .Column()
                                      .AlignItems(AlignItems::Center)
                                      .JustifyContent(JustifyContent::Center)
                                      .Gap(metrics.Gap)
                                      .Padding(Padding(Theme::Sp(Theme::Spacing::XXL), Theme::Sp(Theme::Spacing::XL)));

        ElementOptions co = MergeElementOptions(options, defaults);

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
                    ButtonOptions{}.Primary().Size(size).Margin(Margin(metrics.Gap, 0, 0, 0)).Disabled(disabled))
                             .Activated();
        }

        EmptyStateResult result = MakeResult<EmptyStateResult>(EndContainer());
        result.ActionActivated = action;
        return result;
    }
}
