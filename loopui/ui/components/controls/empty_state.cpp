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
        element.DataAs<Result>() = { {}, {}, options._Icon, size, CopyFrameString(options._ActionLabel) };
        return element;
    }

    Result Build(const SChar* id, SString title, SString description, const Options& options)
    {
        Element& element = Begin(id, options);
        auto& data = element.DataAs<Result>();
        data.Title = CopyFrameString(title);
        data.Description = CopyFrameString(description);

        const ComponentSize size = data.Size;
        const ComponentMetrics metrics = GetComponentMetrics(size);
        const u16 fontSize = (u16)Theme::FontSize();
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

        return End();
    }

    Result End()
    {
        Element& element = *GetCurrentParent();
        S_FAIL_IF(!element.Is<Result>(), S("EmptyState: End without Begin"));
        const auto& data = element.DataAs<Result>();
        const bool action = !SString_IsEmpty(data.ActionLabel)
                            && Button::Build(S("__action"), data.ActionLabel,
                                   Button::Options{}
                                       .Primary()
                                       .Size(data.Size)
                                       .Margin(Margin(GetComponentMetrics(data.Size).Gap, 0, 0, 0))
                                       .Disabled(element.Behavior.Disabled))
                                   .Activated();
        Result result = MakeResult<Result>(EndContainer());
        result.ActionActivated = action;
        return result;
    }
}
