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

    }

    Element& BeginBody()
    {
        const auto& data = GetCurrentParent()->DataAs<Result>();
        Element& body = BeginContainer(S("__body"), ElementOptions{}
            .Width(SizeFill()).Height(data.Tall ? SizeFill() : SizeFit()).Column().Gap(Sp(Theme::Spacing::XXS)));
        body.Layout.Padding = data.BodyPadding;
        return body;
    }

    void EndBody()
    {
        Element* body = GetCurrentParent();
        Element* alert = VisualParentOf(body);
        S_FAIL_IF(!alert || !alert->Is<Result>() || !body->IDText || SStr_Compare(body->IDText, S("__body")) != 0,
            S("Alert::EndBody must close the open __body region"));
        EndContainer();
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

    static Element& BeginAlert(const SChar* id, const Options& options, const TextOptions& first, bool custom)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const ControlMetrics metrics = GetControlMetrics(size);
        const bool hasAction = !SString_IsEmpty(options._ActionLabel);
        const bool banner = options._Banner;

        const Chrome::Status status = StatusOf(options._Kind);
        const Color surface = Theme::GetColor(Theme::ColorToken::Surface);
        const Color kindColor = Chrome::StatusColor(status);
        const Color fillColor = Chrome::StatusSubtleColor(status);
        const u16 lineHeight = Renderer::MeasureInlineLineHeight(first.Text.ToFontSpec((u16)Theme::FontSize()));

        const u16 textPadV = (u16)(metrics.Padding.Top + metrics.Gap);
        const bool trailing = custom || hasAction || options._Dismissible;
        const u16 firstRow = trailing ? max((u16)metrics.Height.Value, lineHeight) : lineHeight;
        const u16 room = (u16)(firstRow - lineHeight);
        const Physical::Edges bodyPadding = { (u16)(room / 2), 0, (u16)(room - room / 2), 0 };
        const u16 lineInset = (u16)ToLogical(bodyPadding.Top);
        const u16 padV = textPadV > lineInset + Sp(Theme::Spacing::XS) ? (u16)(textPadV - lineInset) : Sp(Theme::Spacing::XS);
        const u16 padH = (u16)(metrics.Padding.Left + metrics.Gap);
        const u16 radius = banner ? (u16)0 : PanelCornerRadius(size);

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFill())
                                      .Height(SizeFit())
                                      .Row()
                                      .AlignItems(AlignItems::Start)
                                      .Gap(metrics.Padding.Left)
                                      .Padding(Padding(padV, trailing ? padV : padH, padV, padH))
                                      .Border(banner ? Border(0, 0, metrics.BorderWidth, 0) : Border(metrics.BorderWidth))
                                      .BorderColor(Color::Lerp(surface, kindColor, c_edgeTint))
                                      .BackgroundColor(fillColor)
                                      .BorderRadius(BorderRadius(radius));

        ElementOptions co = options.WithDefaults(defaults);
        if (trailing && !options.Layout.Padding)
            co.Layout.Padding = Chrome::SafePadding(Chrome::InnerCorners(co), *co.Layout.Padding);

        Element& element = BeginContainer<Result>(id, co);
        element.DataAs<Result>() = { {}, {}, options._Kind, banner, (bool)options._Dismissible, size, bodyPadding,
            options.Layout.Height || options.Layout.MinHeight, CopyFrameString(options._ActionLabel) };

        Icon(S("__icon"), Chrome::StatusIcon(StatusOf(options._Kind)),
            IconOptions{}
                .FontColor(kindColor)
                .FontSize((u16)Em(Theme::Type::Large))
                .Height(SizePhysical(firstRow))
                .FlexShrink(0));

        return element;
    }

    Element& Begin(const SChar* id, const Options& options)
    {
        return BeginAlert(id, options, options._Title, true);
    }

    Result Build(const SChar* id, SString title, SString message, const Options& options)
    {
        const TextOptions text = TextOptions{}.Width(SizeFill()).TextWrap(TextWrap::Wrap).FontSize((u16)Theme::FontSize());
        const TextOptions titleOptions =
            MergeTextOptions(options._Title, TextOptions(text).Bold().FontColor(Theme::GetColor(Theme::ColorToken::Text)));
        const TextOptions messageOptions =
            MergeTextOptions(options._Message, TextOptions(text).FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary)));

        const TextOptions& first = SString_IsEmpty(title) ? messageOptions : titleOptions;
        auto& data = BeginAlert(id, options, first, false).DataAs<Result>();
        data.Title = CopyFrameString(title);
        data.Message = CopyFrameString(message);
        BeginBody();
        if (!SString_IsEmpty(title)) Text(S("__title"), title, TextOptions(titleOptions).TextWrap(titleOptions.Text.Wrapping.Or(TextWrap::NoWrap)));
        if (!SString_IsEmpty(message)) Text(S("__message"), message, TextOptions(messageOptions).TextWrap(messageOptions.Text.Wrapping.Or(TextWrap::NoWrap)));
        EndBody();
        return End();
    }

    Result End()
    {
        Element& element = *GetCurrentParent();
        const auto& data = element.DataAs<Result>();
        const Button::Options buttonOptions = Button::Options{}.Size(data.Size).FlexShrink(0).Disabled(element.Behavior.Disabled);
        const bool action = !SString_IsEmpty(data.ActionLabel) && Button::Build(S("__action"), data.ActionLabel, buttonOptions).Activated();
        bool dismissed = false;
        if (data.Dismissible)
        {
            const Button::Options close = Button::Options(buttonOptions).Ghost().FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary));
            dismissed = Button::BuildIcon(S("__dismiss"), IconId::Close, close).Activated();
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
