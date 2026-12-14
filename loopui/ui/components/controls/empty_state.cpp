#include "loopui/pch.h"
#include "loopui/ui/components/controls/empty_state.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/internal/component.h"

namespace UI::EmptyState
{
    namespace
    {
        constexpr u16 c_artDesign[(u32)ComponentSize::Count] = { 40, 56, 72 };
        constexpr f32 c_glyphScale = 0.5f;

        constexpr u16 c_measureDesign = 360;

        void Illustration(Icons::Icon icon, ComponentSize size, u16 gap)
        {
            const u16 art = Sp(c_artDesign[(u32)size]);
            BeginContainer(S("__art"), ElementOptions{}
                                           .Width(SizePixels(art))
                                           .Height(SizePixels(art))
                                           .Row()
                                           .JustifyContent(JustifyContent::Center)
                                           .AlignItems(AlignItems::Center)
                                           .FlexShrink(0)
                                           .Margin(Margin(0, 0, gap, 0))
                                           .BackgroundColor(Theme::GetColor(Theme::ColorToken::SurfaceSubtle))
                                           .BorderRadius(BorderRadius((u16)(art / 2))));
            Icon(S("__icon"), icon,
                IconOptions{}.FontSize((u16)((f32)art * c_glyphScale + 0.5f)).FontColor(Theme::GetColor(Theme::ColorToken::TextMuted)));
            EndContainer();
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("title"), CaptureString(arena, data.Title));
        Json::ObjectSet(arena, &value, S("description"), CaptureString(arena, data.Description));
        Json::ObjectSet(arena, &value, S("icon"), CaptureIcon(arena, data.Icon));
        return value;
    }

    Element& Begin(const SChar* id, const Options& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const ComponentMetrics metrics = GetComponentMetrics(size);

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFill())
                                      .Height(SizeFit())
                                      .Column()
                                      .AlignItems(AlignItems::Center)
                                      .JustifyContent(JustifyContent::Center)
                                      .Gap(metrics.Gap)
                                      .Padding(Padding(Sp(Theme::Spacing::XXL), Sp(Theme::Spacing::XL)));

        ElementOptions co = MergeElementOptions(options, defaults);

        Element& element = BeginContainer<Result>(id, co);
        element.DataAs<Result>() = {};
        return element;
    }

    Result Build(const SChar* id, SString title, SString description, const Options& options)
    {
        Element& element = Begin(id, options);
        element.DataAs<Result>() = { CopyFrameString(title), CopyFrameString(description), options._Icon };

        const ComponentSize size = EffectiveComponentSize(options._Size);
        const ComponentMetrics metrics = GetComponentMetrics(size);
        const bool disabled = element.Behavior.Disabled;
        const u16 fontSize = (u16)Theme::FontSize();
        bool action = false;
        {
            if (options._Icon) Illustration(options._Icon, size, metrics.Gap);

            const TextOptions textOptions = TextOptions{}
                                                   .Width(SizeFill())
                                                   .MaxWidth(SizePixels(Sp(c_measureDesign)))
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
                action = Button::Build(S("__action"), options._ActionLabel,
                    Button::Options{}.Primary().Size(size).Margin(Margin(metrics.Gap, 0, 0, 0)).Disabled(disabled))
                             .Activated();
        }

        Result result = End();
        result.ActionActivated = action;
        return result;
    }

    Result End()
    {
        S_FAIL_IF(!GetCurrentParent()->Is<Result>(), S("EmptyState: End without Begin"));
        return MakeResult<Result>(EndContainer());
    }
}
