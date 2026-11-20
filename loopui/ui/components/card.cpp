#include "loopui/pch.h"
#include "loopui/ui/components/card.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"

namespace UI
{
    namespace
    {
        constexpr u16 c_cardPadding[(u32)ComponentSize::Count] = { Theme::Spacing::L, Theme::Spacing::XL, Theme::Spacing::XXL };
        constexpr u16 c_cardGap[(u32)ComponentSize::Count] = { Theme::Spacing::S, Theme::Spacing::M, Theme::Spacing::L };

        ElementOptions CardSurface(CardVariant variant)
        {
            switch (variant)
            {
            case CardVariant::Elevated:
                return Chrome::Surface(Chrome::SurfaceRole::Panel)
                    .BackgroundColor(Theme::GetColor(Theme::ColorToken::SurfaceRaised))
                    .BoxShadow(Theme::Shadow(Theme::Elevation::Raised));
            case CardVariant::Filled:
                // The edge stays, transparent, so switching variant never moves the content.
                return Chrome::Surface(Chrome::SurfaceRole::Panel)
                    .BorderColor(Chrome::EdgeColor(Chrome::Edge::None))
                    .BackgroundColor(Theme::GetColor(Theme::ColorToken::SurfaceMuted));
            default: return Chrome::Surface(Chrome::SurfaceRole::Panel);
            }
        }
    }

    Json::Value CardResult::CaptureData(const Data& data, SArena* arena)
    {
        static const SChar* const variants[] = { S("outlined"), S("elevated"), S("filled") };
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("variant"), Json::MakeString(arena, variants[(u8)data.Variant]));
        Json::ObjectSet(arena, &value, S("interactive"), Json::MakeBool(data.Interactive));
        return value;
    }

    Json::Value CardHeaderResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("title"), CaptureString(arena, data.Title));
        Json::ObjectSet(arena, &value, S("subtitle"), CaptureString(arena, data.Subtitle));
        return value;
    }

    Element& BeginCard(const SChar* id, const CardOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        ElementOptions defaults = CardSurface(options._Variant)
                                      .Column()
                                      .Width(SizeFill())
                                      .Height(SizeFit())
                                      .Padding(Padding(Sp(c_cardPadding[(u32)size])))
                                      .Gap(Sp(c_cardGap[(u32)size]));
        ElementOptions card = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);

        const bool interactive = options.Behavior.MouseClickable.Or(false);
        if (interactive)
        {
            card.Behavior.Hoverable = options.Behavior.Hoverable.Or(true);
            card.Behavior.KeyboardFocusable = options.Behavior.KeyboardFocusable.Or(true);
            card.Style.Cursor = options.Style.Cursor.Or(Cursor::Hand);
        }

        Element& element = BeginContainer<CardResult>(id, card);
        element.DataAs<CardResult>() = { options._Variant, interactive };
        return element;
    }

    CardResult EndCard() { return MakeResult<CardResult>(EndContainer()); }

    CardHeaderResult CardHeader(const SChar* id, SString title, SString subtitle, const CardHeaderOptions& options)
    {
        ElementOptions header = MergeElementOptions(options, ElementOptions{}.Column().Width(SizeFill()).Height(SizeFit()).Gap(Sp(Theme::Spacing::XXS)));
        Element& element = BeginContainer<CardHeaderResult>(id, header);
        auto& data = element.DataAs<CardHeaderResult>();
        data.Title = CopyFrameString(title);
        data.Subtitle = subtitle.Data ? CopyFrameString(subtitle) : SString{};

        Text(S("__title"), title,
            MergeTextOptions(options._Title,
                TextOptions{}
                    .Width(SizeFill())
                    .Bold()
                    .FontColor(Theme::GetColor(Theme::ColorToken::Text))
                    .TextOverflow(Renderer::TextOverflow::Ellipsis)
                    .TextWrap(TextWrap::NoWrap)));
        if (!SString_IsEmpty(subtitle))
        {
            Text(S("__subtitle"), subtitle,
                MergeTextOptions(options._Subtitle,
                    TextOptions{}
                        .Width(SizeFill())
                        .FontSize(Em(Theme::Type::Small))
                        .FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary))
                        .TextOverflow(Renderer::TextOverflow::Ellipsis)
                        .TextWrap(TextWrap::NoWrap)));
        }
        return MakeResult<CardHeaderResult>(EndContainer());
    }
}
