#include "loopui/pch.h"
#include "loopui/ui/components/controls/form_field.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI::FormField
{
    namespace
    {
        enum : u8 { c_phaseControl = 0, c_phaseMessage = 1, c_phaseComplete = 2 };

        Result::Data& Current(u8 expected, u8 alternate)
        {
            Element* root = nullptr;
            u32 depth = 0;
            for (Element* el = GetCurrentParent(); el && depth < 3; el = LogicalParentOf(el), ++depth)
            {
                if (el->Is<Result>()) { root = el; break; }
            }
            S_FAIL_IF(!root, S("No active FormField"));
            auto& data = root->DataAs<Result>();
            const u32 expectedDepth = (data.Horizontal ? 1u : 0u) + (data.Step == c_phaseComplete ? 0u : 1u);
            S_FAIL_IF((data.Step != expected && data.Step != alternate) || depth != expectedDepth,
                S("FormField: open the message after the control, once"));
            return data;
        }

        Result::Data& Current(u8 expected) { return Current(expected, expected); }

        IconId StatusIconFor(ValidationState status)
        {
            switch (status)
            {
            case ValidationState::Error: return IconId::Error;
            case ValidationState::Warning: return IconId::Warning;
            case ValidationState::Success: return IconId::Completed;
            default: return IconId::Info;
            }
        }

        u16 LabelFontSize(ComponentSize size)
        {
            switch (size)
            {
            case ComponentSize::Small: return Em(Theme::Type::Caption);
            case ComponentSize::Large: return Em(Theme::Type::Body);
            default: return Em(Theme::Type::Compact);
            }
        }

        u16 MessageFontSize(ComponentSize size)
        {
            return size == ComponentSize::Large ? Em(Theme::Type::Small) : Em(Theme::Type::Caption);
        }

        Color MessageColor(ValidationState status)
        {
            return status == ValidationState::None ? Theme::GetColor(Theme::ColorToken::TextMuted) : Chrome::ValidationColor(status);
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("message"), CaptureString(arena, data.Message));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        Json::ObjectSet(arena, &value, S("required"), Json::MakeBool(data.Required));
        Json::ObjectSet(arena, &value, S("horizontal"), Json::MakeBool(data.Horizontal));
        return value;
    }

    Element& Begin(const SChar* id, const Options& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const bool horizontal = options._Horizontal != 0;
        const bool hasMessage = !SString_IsEmpty(options._Message);
        const SString effectiveMessage = hasMessage ? CopyFrameString(options._Message) : CopyFrameString(options._HelperText);
        const SString label = CopyFrameString(options._Label);

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFill())
                                      .Height(SizeFit())
                                      .Gap(horizontal ? Sp(Theme::Spacing::M) : Sp(Theme::Spacing::XS));
        defaults.Layout.Direction = horizontal ? FlexDirection::Row : FlexDirection::Column;
        defaults.Layout.AlignItems = AlignItems::Start;

        ElementOptions root = MergeElementOptions(options, defaults);
        Element& element = BeginContainer<Result>(id, root);
        element.DataAs<Result>() = { label, effectiveMessage, options._Status, size, c_phaseControl, options._Required != 0, horizontal };

        if (!SString_IsEmpty(label))
        {
            ElementOptions row = ElementOptions{}.Row().Width(horizontal ? options._LabelWidth.Or(SizeFit()) : SizeFill()).Height(SizeFit())
                .AlignItems(AlignItems::Center).Gap(Sp(Theme::Spacing::XXS));
            if (horizontal) row.MinHeight(ControlMinHeight(size));
            const u16 labelSize = LabelFontSize(size);
            BeginContainer(S("__label_row"), row);
            Text(S("__label"), label, TextOptions{}.FontSize(labelSize).FontColor(Theme::GetColor(Theme::ColorToken::Text))
                .TextOverflow(Renderer::TextOverflow::Ellipsis).TextWrap(TextWrap::NoWrap));
            if (options._Required)
                Text(S("__required"), SString_Literal(GetArena(), S("*")), TextOptions{}.FontSize(labelSize)
                    .FontColor(Theme::GetColor(Theme::ColorToken::Danger)).TextWrap(TextWrap::NoWrap));
            EndContainer();
        }

        if (horizontal)
            BeginContainer(S("__body"), ElementOptions{}.Column().Width(SizeFill()).FlexGrow(1).Height(SizeFit()).Gap(Sp(Theme::Spacing::XS)));
        BeginContainer(S("__control"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFit()));
        return element;
    }

    Element& BeginMessage()
    {
        auto& data = Current(c_phaseControl);
        EndContainer();
        const Color color = MessageColor(data.Status);
        const u16 fontSize = MessageFontSize(data.Size);
        data.Step = c_phaseMessage;
        Element& row = BeginContainer(S("__message_row"), ElementOptions{}.Row().Width(SizeFill()).Height(SizeFit())
            .AlignItems(AlignItems::Center).Gap(Sp(Theme::Spacing::XS)).FontSize(fontSize).FontColor(color));
        if (data.Status != ValidationState::None)
            Icon(S("__status_icon"), StatusIconFor(data.Status), IconOptions{}.FontColor(color).FontSize(fontSize));
        return row;
    }

    void EndMessage()
    {
        auto& data = Current(c_phaseMessage);
        EndContainer();
        data.Step = c_phaseComplete;
    }

    Result End()
    {
        auto& data = Current(c_phaseControl, c_phaseComplete);
        if (data.Step == c_phaseControl && !SString_IsEmpty(data.Message))
        {
            BeginMessage();
            Text(S("__message"), data.Message, TextOptions{}.Width(SizeFill()).FlexGrow(1).FontSize(MessageFontSize(data.Size))
                .FontColor(MessageColor(data.Status)).TextWrap(TextWrap::Wrap));
            EndMessage();
        }
        else if (data.Step == c_phaseControl)
            EndContainer();
        if (data.Horizontal) EndContainer();
        return MakeResult<Result>(EndContainer());
    }
}
