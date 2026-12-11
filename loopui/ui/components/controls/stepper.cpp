#include "loopui/pch.h"
#include "loopui/ui/components/controls/stepper.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI
{
    namespace
    {
        constexpr u16 c_circleSize[(u32)ComponentSize::Count] = {
            DesignControlHeight(ComponentSize::Small),
            DesignControlHeight(ComponentSize::Medium),
            DesignControlHeight(ComponentSize::Large),
        };
        constexpr u16 c_connectorThickness = 2;

        StepState ResolveState(const StepperItem& item, u32 index, u32 activeStep)
        {
            if (item.State != StepState::Auto) return item.State;
            if (index < activeStep) return StepState::Completed;
            if (index == activeStep) return StepState::Active;
            return StepState::Pending;
        }

        const SChar* StepStateName(StepState state)
        {
            switch (state)
            {
            case StepState::Completed: return S("completed");
            case StepState::Active: return S("active");
            case StepState::Error: return S("error");
            default: return S("pending");
            }
        }

        SString FormatStepNumber(SArena* arena, u32 number)
        {
            SChar tmp[16];
            u32 len = 0;
            do
            {
                tmp[len++] = (SChar)(u'0' + (number % 10u));
                number /= 10u;
            } while (number > 0 && len < 16);

            SString out = SString_MakeEmpty(arena, len + 1);
            while (len > 0) SString_InsertChar(out, SString_Length(out), tmp[--len]);
            return out;
        }

        void EmitStepCircle(u32 index, StepState state, Icons::Icon icon, ComponentSize size, u16 circlePx)
        {
            Color fill = Theme::GetColor(Theme::ColorToken::SurfaceSubtle);
            Color fg = Theme::GetColor(Theme::ColorToken::TextSecondary);
            Color border = Chrome::EdgeColor(Chrome::Edge::Control);

            if (state == StepState::Completed)
            {
                fill = Theme::GetColor(Theme::ColorToken::AccentSubtle);
                border = Theme::GetColor(Theme::ColorToken::Accent);
                fg = Theme::GetColor(Theme::ColorToken::Accent);
            }
            else if (state == StepState::Active)
            {
                fill = Theme::GetColor(Theme::ColorToken::Accent);
                border = fill;
                fg = Chrome::ContentOn(fill);
            }
            else if (state == StepState::Error)
            {
                fill = Theme::GetColor(Theme::ColorToken::DangerSubtle);
                border = Theme::GetColor(Theme::ColorToken::Danger);
                fg = Theme::GetColor(Theme::ColorToken::Danger);
            }

            const u16 fontSize = size == ComponentSize::Small ? Em(Theme::Type::Caption) : Em(Theme::Type::Compact);
            ElementOptions circle = ElementOptions{}
                                        .Row()
                                        .Width(SizePixels(circlePx))
                                        .Height(SizePixels(circlePx))
                                        .MinWidth(SizePixels(circlePx))
                                        .MinHeight(SizePixels(circlePx))
                                        .AlignItems(AlignItems::Center)
                                        .JustifyContent(JustifyContent::Center)
                                        .BackgroundColor(fill)
                                        .Border(Border(c_controlBorderWidth))
                                        .BorderColor(border)
                                        .BorderRadius(BorderRadius(circlePx / 2));
            if (state == StepState::Active && fill.A == 255)
            {
                circle.BoxShadow(Theme::Shadow(Theme::Elevation::Control));
            }

            BeginContainer(S("__indicator"), circle);
            if (state == StepState::Completed)
            {
                Icon(S("__glyph"), IconId::Checkmark, IconOptions{}.FontColor(fg).FontSize(fontSize));
            }
            else if (state == StepState::Error)
            {
                Icon(S("__glyph"), icon ? icon : Icons::Icon(IconId::Error), IconOptions{}.FontColor(fg).FontSize(fontSize));
            }
            else if (icon)
            {
                Icon(S("__glyph"), icon, IconOptions{}.FontColor(fg).FontSize(fontSize));
            }
            else
            {
                Text(S("__number"), FormatStepNumber(GetArena(), index + 1u),
                    TextOptions{}.FontColor(fg).FontSize(fontSize).Bold().TextWrap(TextWrap::NoWrap));
            }
            EndContainer();
        }
    }

    Json::Value StepperResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber(data.Count));
        Json::ObjectSet(arena, &value, S("activeStep"), Json::MakeNumber(data.ActiveStep));
        Json::ObjectSet(arena, &value, S("vertical"), Json::MakeBool(data.Vertical));
        Json::ObjectSet(arena, &value, S("interactive"), Json::MakeBool(data.Interactive));
        return value;
    }

    Json::Value StepperItemResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("description"), CaptureString(arena, data.Description));
        Json::ObjectSet(arena, &value, S("index"), Json::MakeNumber(data.Index));
        Json::ObjectSet(arena, &value, S("state"), Json::MakeString(arena, StepStateName(data.State)));
        Json::ObjectSet(arena, &value, S("disabled"), Json::MakeBool(data.Disabled));
        return value;
    }

    StepperResult Stepper(const SChar* id, const StepperItem* items, u32 count, u32 activeStep, const StepperOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const bool disabled = options.Behavior.Disabled.Or(false);
        const bool vertical = options.Layout.Direction.Or(FlexDirection::Row) == FlexDirection::Column;
        const bool interactive = options._Interactive != 0;
        const u16 circlePx = Sp(c_circleSize[(u32)size]);

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFill())
                                      .Height(SizeFit())
                                      .Gap(vertical ? 0 : Sp(Theme::Spacing::S));
        defaults.Layout.Direction = vertical ? FlexDirection::Column : FlexDirection::Row;
        defaults.Layout.AlignItems = vertical ? AlignItems::Start : AlignItems::Center;

        ElementOptions root = MergeElementOptions(options, defaults);
        if (interactive) root.Behavior.ArrowNav = vertical ? ArrowNav::Vertical : ArrowNav::Horizontal;
        root.Text = {};

        Element& element = BeginContainer<StepperResult>(id, root);
        element.DataAs<StepperResult>() = { count, activeStep, vertical, interactive };

        i32 clicked = -1;
        const u16 labelSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        const u16 descSize = size == ComponentSize::Large ? Em(Theme::Type::Small) : Em(Theme::Type::Caption);

        for (u32 i = 0; i < count; ++i)
        {
            const StepperItem& item = items[i];
            const StepState state = ResolveState(item, i, activeStep);
            const bool stepDisabled = disabled || item.Disabled != 0;
            const bool canClick = interactive && !stepDisabled && (options._AllowFutureNavigation || state != StepState::Pending);
            const bool isLast = (i + 1u == count);

            const Color defaultLabelColor =
                state == StepState::Error
                    ? Theme::GetColor(Theme::ColorToken::Danger)
                    : (state == StepState::Pending ? Theme::GetColor(Theme::ColorToken::TextSecondary) : Theme::GetColor(Theme::ColorToken::Text));
            const Color labelColor = options.Text.FontColor.Or(defaultLabelColor);

            ElementOptions stepOpts = ElementOptions{}
                                          .Row()
                                          .Width(vertical ? SizeFill() : SizeFit())
                                          .Height(SizeFit())
                                          .AlignItems(vertical ? AlignItems::Stretch : AlignItems::Center)
                                          .Gap(Sp(Theme::Spacing::S))
                                          .Padding(vertical ? Padding(0, Sp(Theme::Spacing::XXS)) : Padding(Sp(Theme::Spacing::XXS)))
                                          .BorderRadius(BorderRadius(ControlCornerRadius(size)));
            if (stepDisabled) stepOpts.Disabled(true);
            if (canClick)
            {
                stepOpts.Behavior.MouseClickable = true;
                stepOpts.Behavior.Hoverable = true;
                stepOpts.Behavior.KeyboardFocusable = true;
                stepOpts.Style.Cursor = Cursor::Hand;
            }

            Element& stepEl = BeginContainer<StepperItemResult>(KeyedID(S("__step"), i), stepOpts);
            stepEl.DataAs<StepperItemResult>() = {
                CopyFrameString(item.Label),
                CopyFrameString(item.Description),
                i,
                state,
                stepDisabled,
            };

            if (vertical)
            {
                BeginContainer(S("__rail"),
                    ElementOptions{}
                        .Column()
                        .Width(SizePixels(circlePx))
                        .Height(SizeFill())
                        .AlignItems(AlignItems::Center)
                        .Gap(Sp(Theme::Spacing::XS))
                        .Padding(Padding(0, 0, isLast ? 0 : Sp(Theme::Spacing::XS), 0)));
                EmitStepCircle(i, state, item.Icon, size, circlePx);
                if (!isLast)
                {
                    const Color connColor = state == StepState::Completed ? Theme::GetColor(Theme::ColorToken::Accent) : Chrome::DividerColor();
                    BeginContainer(S("__connector"),
                        ElementOptions{}
                            .Width(SizePixels(Sp(c_connectorThickness)))
                            .Height(SizeFill())
                            .FlexGrow(1)
                            .MinHeight(SizePixels(Sp(Theme::Spacing::M)))
                            .BackgroundColor(connColor)
                            .BorderRadius(BorderRadius(1)));
                    EndContainer();
                }
                EndContainer();

                BeginContainer(S("__content"),
                    ElementOptions{}
                        .Column()
                        .Width(SizeFill())
                        .FlexGrow(1)
                        .Height(SizeFit())
                        .Padding(Padding(Sp(Theme::Spacing::XXS), 0, isLast ? 0 : Sp(Theme::Spacing::L), 0))
                        .Gap(Sp(Theme::Spacing::XXS)));
                TextOptions titleOpts = TextOptions::Of(options)
                                            .Width(SizeFill())
                                            .FontSize(labelSize)
                                            .FontColor(labelColor)
                                            .TextWrap(options.Text.Wrapping.Or(TextWrap::NoWrap))
                                            .TextOverflow(options.Text.Overflow.Or(Renderer::TextOverflow::Ellipsis));
                Text(S("__label"), CopyFrameString(item.Label), titleOpts);
                if (!SString_IsEmpty(item.Description))
                {
                    Text(S("__description"), CopyFrameString(item.Description),
                        TextOptions{}
                            .Width(SizeFill())
                            .FontSize(descSize)
                            .FontColor(Theme::GetColor(Theme::ColorToken::TextMuted))
                            .TextWrap(TextWrap::Wrap));
                }
                EndContainer();
            }
            else
            {
                EmitStepCircle(i, state, item.Icon, size, circlePx);

                BeginContainer(S("__content"),
                    ElementOptions{}.Column().Width(SizeFit()).Height(SizeFit()).Gap(Sp(Theme::Spacing::XXS)));
                TextOptions titleOpts = TextOptions::Of(options)
                                            .FontSize(labelSize)
                                            .FontColor(labelColor)
                                            .TextWrap(options.Text.Wrapping.Or(TextWrap::NoWrap))
                                            .TextOverflow(options.Text.Overflow.Or(Renderer::TextOverflow::Ellipsis));
                Text(S("__label"), CopyFrameString(item.Label), titleOpts);
                if (!SString_IsEmpty(item.Description))
                {
                    Text(S("__description"), CopyFrameString(item.Description),
                        TextOptions{}
                            .FontSize(descSize)
                            .FontColor(Theme::GetColor(Theme::ColorToken::TextMuted))
                            .TextWrap(TextWrap::NoWrap));
                }
                EndContainer();
            }

            const ElementResult stepRes = EndContainer();
            if (canClick && stepRes.Activated()) clicked = (i32)i;

            if (!vertical && !isLast)
            {
                const Color connColor = state == StepState::Completed ? Theme::GetColor(Theme::ColorToken::Accent) : Chrome::DividerColor();
                BeginContainer(KeyedID(S("__connector"), i),
                    ElementOptions{}
                        .Width(SizeFill())
                        .FlexGrow(1)
                        .MinWidth(SizePixels(Sp(Theme::Spacing::M)))
                        .Height(SizePixels(Sp(c_connectorThickness)))
                        .BackgroundColor(connColor)
                        .BorderRadius(BorderRadius(1)));
                EndContainer();
            }
        }

        StepperResult result = MakeResult<StepperResult>(EndContainer());
        result.Clicked = clicked;
        return result;
    }
}
