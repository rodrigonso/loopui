#include "loopui/pch.h"
#include "loopui/ui/components/controls/alert.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/internal/component.h"

namespace UI::Alert
{
    namespace
    {
        constexpr f32 c_edgeTint = 0.35f;

        static_assert((u8)Alert::Kind::Danger == (u8)Chrome::Status::Danger && (u8)Alert::Kind::Warning == (u8)Chrome::Status::Warning
                      && (u8)Alert::Kind::Success == (u8)Chrome::Status::Success);
        Chrome::Status StatusOf(Alert::Kind kind) { return (Chrome::Status)kind; }

        void AlertBody(SString title, SString message, const TextOptions& titleOptions, const TextOptions& messageOptions, u16 lineInset, bool tall)
        {
            BeginContainer(S("__body"), ElementOptions{}
                                            .Width(SizeFill())
                                            .Height(tall ? SizeFill() : SizeFit())
                                            .Column()
                                            .Gap(Sp(Theme::Spacing::XXS))
                                            .Padding(Padding(lineInset, 0, lineInset, 0)));
            {
                if (!SString_IsEmpty(title)) Text(S("__title"), title, TextOptions(titleOptions).TextWrap(titleOptions.Text.Wrapping.Or(TextWrap::NoWrap)));
                if (!SString_IsEmpty(message)) Text(S("__message"), message, TextOptions(messageOptions).TextWrap(messageOptions.Text.Wrapping.Or(TextWrap::NoWrap)));
            }
            EndContainer();
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        constexpr const SChar* kinds[] = { S("info"), S("success"), S("warning"), S("danger") };
        Json::ObjectSet(arena, &value, S("kind"), Json::MakeString(arena, kinds[(u8)data.Kind]));
        Json::ObjectSet(arena, &value, S("title"), CaptureString(arena, data.Title));
        Json::ObjectSet(arena, &value, S("message"), CaptureString(arena, data.Message));
        Json::ObjectSet(arena, &value, S("banner"), Json::MakeBool(data.Banner));
        Json::ObjectSet(arena, &value, S("dismissible"), Json::MakeBool(data.Dismissible));
        return value;
    }

    Result Build(const SChar* id, SString title, SString message, const Options& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const ComponentMetrics metrics = GetComponentMetrics(size);
        const bool disabled = options.Behavior.Disabled.Or(false);
        const bool hasAction = !SString_IsEmpty(options._ActionLabel);
        const bool banner = options._Banner;

        const Chrome::Status status = StatusOf(options._Kind);
        const Color surface = Theme::GetColor(Theme::ColorToken::Surface);
        const Color kindColor = Chrome::StatusColor(status);
        const Color fillColor = Chrome::StatusSubtleColor(status);
        const TextOptions text = TextOptions{}.Width(SizeFill()).TextWrap(TextWrap::Wrap).FontSize((u16)Theme::FontSize());
        const TextOptions titleOptions =
            MergeTextOptions(options._Title, TextOptions(text).Bold().FontColor(Theme::GetColor(Theme::ColorToken::Text)));
        const TextOptions messageOptions =
            MergeTextOptions(options._Message, TextOptions(text).FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary)));

        const TextOptions& first = SString_IsEmpty(title) ? messageOptions : titleOptions;
        const u16 lineHeight = Renderer::MeasureInlineLineHeight(first.Text.ToFontSpec((u16)Theme::FontSize()));

        const u16 textPadV = (u16)(metrics.Insets.Top + metrics.Gap);
        const bool trailing = hasAction || options._Dismissible;
        const u16 firstRow = trailing ? (u16)(ComputeControlHeight(size) + 0.5f) : lineHeight;
        const u16 lineInset = firstRow > lineHeight ? (u16)((firstRow - lineHeight) / 2) : (u16)0;
        const u16 padV = textPadV > lineInset + Sp(Theme::Spacing::XS) ? (u16)(textPadV - lineInset) : Sp(Theme::Spacing::XS);
        const u16 padH = (u16)(metrics.Insets.Left + metrics.Gap);
        const u16 radius = banner ? (u16)0 : Theme::PanelRadius();

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFill())
                                      .Height(SizeFit())
                                      .Row()
                                      .AlignItems(AlignItems::Start)
                                      .Gap(metrics.Insets.Left)
                                      .Padding(Padding(padV, trailing ? padV : padH, padV, padH))
                                      .Border(banner ? Border(0, 0, ControlBorder().Bottom, 0) : ControlBorder())
                                      .BorderColor(Color::Lerp(surface, kindColor, c_edgeTint))
                                      .BackgroundColor(fillColor)
                                      .BorderRadius(BorderRadius(radius));

        ElementOptions co = MergeElementOptions(options, defaults);

        Element& element = BeginContainer<Result>(id, co);
        element.DataAs<Result>() = { CopyFrameString(title), CopyFrameString(message), options._Kind, banner, (bool)options._Dismissible };

        bool action = false;
        bool dismissed = false;
        {
            Icon(S("__icon"), Chrome::StatusIcon(StatusOf(options._Kind)),
                IconOptions{}
                    .FontColor(kindColor)
                    .FontSize((u16)Em(Theme::Type::Large))
                    .Height(SizePixels(lineHeight))
                    .Margin(Margin(lineInset, 0, 0, 0))
                    .FlexShrink(0));

            AlertBody(title, message, titleOptions, messageOptions, lineInset, options.Layout.Height || options.Layout.MinHeight);

            const Button::Options buttonOptions = Button::Options{}.Size(size).FlexShrink(0).Disabled(disabled);
            if (hasAction) action = Button::Build(S("__action"), options._ActionLabel, buttonOptions).Activated();
            if (options._Dismissible)
            {
                const Button::Options close = Button::Options(buttonOptions).Ghost().FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary));
                dismissed = Button::BuildIcon(S("__dismiss"), IconId::Close, close).Activated();
            }
        }

        Result result = MakeResult<Result>(EndContainer());
        result.ActionActivated = action;
        result.Dismissed = dismissed;
        return result;
    }

    Result BuildBanner(const SChar* id, SString title, SString message, const Options& options)
    {
        Options banner = options;
        banner._Banner = true;
        return Build(id, title, message, banner);
    }
}
