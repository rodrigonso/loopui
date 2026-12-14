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
        enum class Phase : u8 { Control, Message, Complete };

        struct ActiveField
        {
            Element* Root = nullptr;
            Element* Parent = nullptr;
            ComponentSize Size = ComponentSize::Medium;
            Phase Step = Phase::Control;

            Result::Data& Data() const { return Root->DataAs<Result>(); }
        };

        constexpr u32 c_maxDepth = 16;
        ActiveField g_stack[c_maxDepth] = {};
        u32 g_depth = 0;

        ActiveField& Current(Phase expected, Phase alternate)
        {
            S_FAIL_IF(!g_depth, S("No active FormField"));
            ActiveField& field = g_stack[g_depth - 1];
            S_FAIL_IF((field.Step != expected && field.Step != alternate) || field.Parent != GetCurrentParent(), S("FormField: open the message after the control, once"));
            return field;
        }

        ActiveField& Current(Phase expected) { return Current(expected, expected); }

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
        S_FAIL_IF(g_depth >= c_maxDepth, S("UI::FormField::Begin: maximum nesting depth exceeded"));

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
        element.DataAs<Result>() = { label, effectiveMessage, options._Status, options._Required != 0, horizontal };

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
        Element& control = BeginContainer(S("__control"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFit()));
        g_stack[g_depth++] = { &element, &control, size };
        return element;
    }

    Element& BeginMessage()
    {
        auto& field = Current(Phase::Control);
        EndContainer();
        const auto status = field.Data().Status;
        const Color color = MessageColor(status);
        const u16 fontSize = MessageFontSize(field.Size);
        field.Step = Phase::Message;
        field.Parent = &BeginContainer(S("__message_row"), ElementOptions{}.Row().Width(SizeFill()).Height(SizeFit())
            .AlignItems(AlignItems::Center).Gap(Sp(Theme::Spacing::XS)).FontSize(fontSize).FontColor(color));
        if (status != ValidationState::None)
            Icon(S("__status_icon"), StatusIconFor(status), IconOptions{}.FontColor(color).FontSize(fontSize));
        return *field.Parent;
    }

    void EndMessage()
    {
        auto& field = Current(Phase::Message);
        EndContainer();
        field.Parent = GetCurrentParent();
        field.Step = Phase::Complete;
    }

    Result End()
    {
        auto& field = Current(Phase::Control, Phase::Complete);
        const auto& data = field.Data();
        if (field.Step == Phase::Control && !SString_IsEmpty(data.Message))
        {
            BeginMessage();
            Text(S("__message"), data.Message, TextOptions{}.Width(SizeFill()).FlexGrow(1).FontSize(MessageFontSize(field.Size))
                .FontColor(MessageColor(data.Status)).TextWrap(TextWrap::Wrap));
            EndMessage();
        }
        else if (field.Step == Phase::Control)
            EndContainer();
        if (data.Horizontal) EndContainer();
        --g_depth;
        return MakeResult<Result>(EndContainer());
    }
}
