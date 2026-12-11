#include "loopui/pch.h"
#include "loopui/ui/components/controls/form_field.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI
{
    namespace
    {
        struct ActiveField
        {
            SString Message = {};
            ValidationState Status = ValidationState::None;
            ComponentSize Size = ComponentSize::Medium;
            u8 Horizontal : 1 = false;
            u8 HasStatusMessage : 1 = false;
        };

        constexpr u32 c_maxDepth = 16;
        ActiveField g_stack[c_maxDepth] = {};
        u32 g_depth = 0;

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

        void EmitMessageRow(const ActiveField& field)
        {
            if (SString_IsEmpty(field.Message)) return;

            const bool hasStatus = field.HasStatusMessage && field.Status != ValidationState::None;
            const Color color = hasStatus ? Chrome::ValidationColor(field.Status) : Theme::GetColor(Theme::ColorToken::TextMuted);
            const u16 fontSize = MessageFontSize(field.Size);

            BeginContainer(S("__message_row"),
                ElementOptions{}.Row().Width(SizeFill()).Height(SizeFit()).AlignItems(AlignItems::Center).Gap(Sp(Theme::Spacing::XS)));
            if (hasStatus)
            {
                Icon(S("__status_icon"), StatusIconFor(field.Status), IconOptions{}.FontColor(color).FontSize(fontSize));
            }
            Text(S("__message"), field.Message,
                TextOptions{}.Width(SizeFill()).FlexGrow(1).FontSize(fontSize).FontColor(color).TextWrap(TextWrap::Wrap));
            EndContainer();
        }
    }

    Json::Value FormFieldResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("message"), CaptureString(arena, data.Message));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        Json::ObjectSet(arena, &value, S("required"), Json::MakeBool(data.Required));
        Json::ObjectSet(arena, &value, S("horizontal"), Json::MakeBool(data.Horizontal));
        return value;
    }

    Element& BeginFormField(const SChar* id, const FormFieldOptions& options)
    {
        S_FAIL_IF(g_depth >= c_maxDepth, S("UI::BeginFormField: maximum nesting depth exceeded"));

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
        Element& element = BeginContainer<FormFieldResult>(id, root);
        element.DataAs<FormFieldResult>() = { label, effectiveMessage, options._Status, options._Required != 0, horizontal };

        if (!SString_IsEmpty(label))
        {
            const u16 labelSize = LabelFontSize(size);
            ElementOptions labelRow = ElementOptions{}
                                          .Row()
                                          .Width(horizontal ? options._LabelWidth.Or(SizeFit()) : SizeFill())
                                          .Height(SizeFit())
                                          .AlignItems(AlignItems::Center)
                                          .Gap(Sp(Theme::Spacing::XXS));
            if (horizontal) labelRow.MinHeight(ControlMinHeight(size));

            BeginContainer(S("__label_row"), labelRow);
            Text(S("__label"), label,
                TextOptions{}
                    .FontSize(labelSize)
                    .FontColor(Theme::GetColor(Theme::ColorToken::Text))
                    .TextOverflow(Renderer::TextOverflow::Ellipsis)
                    .TextWrap(TextWrap::NoWrap));
            if (options._Required)
            {
                Text(S("__required"), SString_Literal(GetArena(), S("*")),
                    TextOptions{}.FontSize(labelSize).FontColor(Theme::GetColor(Theme::ColorToken::Danger)).TextWrap(TextWrap::NoWrap));
            }
            EndContainer();
        }

        if (horizontal)
        {
            BeginContainer(S("__body"),
                ElementOptions{}.Column().Width(SizeFill()).FlexGrow(1).Height(SizeFit()).Gap(Sp(Theme::Spacing::XS)));
        }

        BeginContainer(S("__control"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFit()));

        g_stack[g_depth++] = {
            effectiveMessage,
            options._Status,
            size,
            (u8)horizontal,
            (u8)(hasMessage || options._Status != ValidationState::None),
        };
        return element;
    }

    FormFieldResult EndFormField()
    {
        S_FAIL_IF(g_depth == 0, S("UI::EndFormField: no matching BeginFormField"));
        const ActiveField field = g_stack[--g_depth];

        EndContainer(); // __control
        EmitMessageRow(field);
        if (field.Horizontal) EndContainer(); // __body

        return MakeResult<FormFieldResult>(EndContainer());
    }
}
