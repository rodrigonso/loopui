#include "loopui/pch.h"
#include "loopui/ui/components/controls/stepper.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/item_scope.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI::Stepper
{
    namespace
    {
        constexpr u16 c_circleSize[(u32)ComponentSize::Count] = {
            DesignControlHeight(ComponentSize::Small),
            DesignControlHeight(ComponentSize::Medium),
            DesignControlHeight(ComponentSize::Large),
        };
        constexpr u16 c_connectorThickness = 2;

        Stepper::StepState ResolveState(const Item& item, u32 index, u32 activeStep)
        {
            if (item.State != Stepper::StepState::Auto) return item.State;
            if (index < activeStep) return Stepper::StepState::Completed;
            if (index == activeStep) return Stepper::StepState::Active;
            return Stepper::StepState::Pending;
        }

        const SChar* StepStateName(Stepper::StepState state)
        {
            switch (state)
            {
            case Stepper::StepState::Completed: return S("completed");
            case Stepper::StepState::Active: return S("active");
            case Stepper::StepState::Error: return S("error");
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

        void EmitStepCircle(u32 index, Stepper::StepState state, Icons::Icon icon, ComponentSize size, u16 circlePx)
        {
            Color fill = Theme::GetColor(Theme::ColorToken::SurfaceSubtle);
            Color fg = Theme::GetColor(Theme::ColorToken::TextSecondary);
            Color border = Chrome::EdgeColor(Chrome::Edge::Control);

            if (state == Stepper::StepState::Completed)
            {
                fill = Theme::GetColor(Theme::ColorToken::AccentSubtle);
                border = Theme::GetColor(Theme::ColorToken::Accent);
                fg = Theme::GetColor(Theme::ColorToken::Accent);
            }
            else if (state == Stepper::StepState::Active)
            {
                fill = Theme::GetColor(Theme::ColorToken::Accent);
                border = fill;
                fg = Chrome::ContentOn(fill);
            }
            else if (state == Stepper::StepState::Error)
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
            if (state == Stepper::StepState::Active && fill.A == 255)
            {
                circle.BoxShadow(Theme::Shadow(Theme::Elevation::Control));
            }

            BeginContainer(S("__indicator"), circle);
            if (state == Stepper::StepState::Completed)
            {
                Icon(S("__glyph"), IconId::Checkmark, IconOptions{}.FontColor(fg).FontSize(fontSize));
            }
            else if (state == Stepper::StepState::Error)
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

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber(data.Count));
        Json::ObjectSet(arena, &value, S("activeStep"), Json::MakeNumber(data.ActiveStep));
        Json::ObjectSet(arena, &value, S("vertical"), Json::MakeBool(data.Vertical));
        Json::ObjectSet(arena, &value, S("interactive"), Json::MakeBool(data.Interactive));
        return value;
    }

    Json::Value ItemResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("description"), CaptureString(arena, data.Description));
        Json::ObjectSet(arena, &value, S("index"), Json::MakeNumber(data.Index));
        Json::ObjectSet(arena, &value, S("state"), Json::MakeString(arena, StepStateName(data.State)));
        Json::ObjectSet(arena, &value, S("disabled"), Json::MakeBool(data.Disabled));
        return value;
    }

    struct BuildFrame : Internal::ItemScope<Item>
    {
        bool Vertical = false;
        bool AllowFuture = false;
        bool CanClick = false;
        i32 Clicked = -1;
    };

    Element& Begin(const SChar* id, const Item* items, u32 count, u32 activeStep, const Options& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const bool vertical = options.Layout.Direction.Or(FlexDirection::Row) == FlexDirection::Column;
        const bool interactive = options._Interactive != 0;

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFill())
                                      .Height(SizeFit())
                                      .Gap(vertical ? 0 : Sp(Theme::Spacing::S));
        defaults.Layout.Direction = vertical ? FlexDirection::Column : FlexDirection::Row;
        defaults.Layout.AlignItems = vertical ? AlignItems::Start : AlignItems::Center;

        ElementOptions root = MergeElementOptions(options, defaults);
        if (interactive) root.Behavior.ArrowNav = vertical ? ArrowNav::Vertical : ArrowNav::Horizontal;
        root.Text = {};

        Element& element = BeginContainer<Result>(id, root);
        auto& f = Internal::BeginItems<Result, BuildFrame>(element, items, count, options.Text, size);
        f.Vertical = vertical;
        f.AllowFuture = options._AllowFutureNavigation;
        auto& data = element.DataAs<Result>();
        data.ActiveStep = activeStep;
        data.Vertical = vertical;
        data.Interactive = interactive;
        return element;
    }

    Element& BeginItem(u32 i)
    {
        auto& f = Internal::Items<Result>();
        const auto& data = GetCurrentParent()->DataAs<Result>();
        const Item& item = f.At(i);
        const StepState state = ResolveState(item, i, data.ActiveStep);
        const bool stepDisabled = GetCurrentParent()->Behavior.Disabled || item.Disabled;
        f.CanClick = data.Interactive && !stepDisabled && (f.AllowFuture || state != StepState::Pending);
        const bool isLast = i + 1 == f.Count;
        const u16 circlePx = Sp(c_circleSize[(u32)f.Size]);
        ElementOptions stepOpts = ElementOptions{}
                                      .Row()
                                      .Width(f.Vertical ? SizeFill() : SizeFit())
                                      .Height(SizeFit())
                                      .AlignItems(f.Vertical ? AlignItems::Stretch : AlignItems::Center)
                                      .Gap(Sp(Theme::Spacing::S))
                                      .Padding(f.Vertical ? Padding(0, Sp(Theme::Spacing::XXS)) : Padding(Sp(Theme::Spacing::XXS)))
                                      .BorderRadius(BorderRadius(ControlCornerRadius(f.Size)));
        if (stepDisabled) stepOpts.Disabled(true);
        if (f.CanClick)
        {
            stepOpts.Behavior.MouseClickable = true;
            stepOpts.Behavior.Hoverable = true;
            stepOpts.Behavior.KeyboardFocusable = true;
            stepOpts.Style.Cursor = Cursor::Hand;
        }

        Element& stepEl = BeginContainer<ItemResult>(KeyedID(S("__step"), i), stepOpts);
        stepEl.DataAs<ItemResult>() = {
            CopyFrameString(item.Label),
            CopyFrameString(item.Description),
            i,
            state,
            stepDisabled,
        };

        if (f.Vertical)
        {
            BeginContainer(S("__rail"),
                ElementOptions{}
                    .Column()
                    .Width(SizePixels(circlePx))
                    .Height(SizeFill())
                    .AlignItems(AlignItems::Center)
                    .Gap(Sp(Theme::Spacing::XS))
                    .Padding(Padding(0, 0, isLast ? 0 : Sp(Theme::Spacing::XS), 0)));
            EmitStepCircle(i, state, item.Icon, f.Size, circlePx);
            if (!isLast)
            {
                const Color connColor = state == Stepper::StepState::Completed ? Theme::GetColor(Theme::ColorToken::Accent) : Chrome::DividerColor();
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
        }
        else
        {
            EmitStepCircle(i, state, item.Icon, f.Size, circlePx);
            BeginContainer(S("__content"), ElementOptions{}.Column().Width(SizeFit()).Height(SizeFit()).Gap(Sp(Theme::Spacing::XXS)));
        }
        return stepEl;
    }

    ItemResult EndItem()
    {
        Element* stepEl = LogicalParentOf(GetCurrentParent());
        Element* root = stepEl ? LogicalParentOf(stepEl) : nullptr;
        S_FAIL_IF(!stepEl || !stepEl->Is<ItemResult>() || !root || !root->Is<Result>(), S("No active Stepper item"));
        EndContainer();
        const auto step = MakeResult<ItemResult>(EndContainer());
        auto& f = Internal::Items<Result>();
        const u32 i = f.Next++;
        if (f.CanClick && step.Activated()) f.Clicked = (i32)i;
        if (!f.Vertical && f.Next < f.Count)
        {
            const Color connColor = step.Box->DataAs<ItemResult>().State == StepState::Completed ? Theme::GetColor(Theme::ColorToken::Accent) : Chrome::DividerColor();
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
        return step;
    }

    ItemResult BuildItem(u32 index)
    {
        const auto& f = Internal::Items<Result>();
        const auto& item = BeginItem(index).DataAs<ItemResult>();
        const auto token = item.State == StepState::Error ? Theme::ColorToken::Danger
                         : item.State == StepState::Pending ? Theme::ColorToken::TextSecondary : Theme::ColorToken::Text;
        TextOptions title = f.LabelOptions()
            .FontSize(f.Text.FontSize.Or((u16)Theme::FontSize()))
            .FontColor(f.Text.FontColor.Or(Theme::GetColor(token)))
            .TextOverflow(f.Text.Overflow.Or(Renderer::TextOverflow::Ellipsis));
        if (f.Vertical) title.Width(SizeFill());
        Text(S("__label"), item.Label, title);
        if (!SString_IsEmpty(item.Description))
        {
            TextOptions description = TextOptions{}
                .FontSize(f.Size == ComponentSize::Large ? Em(Theme::Type::Small) : Em(Theme::Type::Caption))
                .FontColor(Theme::GetColor(Theme::ColorToken::TextMuted))
                .TextWrap(f.Vertical ? TextWrap::Wrap : TextWrap::NoWrap);
            if (f.Vertical) description.Width(SizeFill());
            Text(S("__description"), item.Description, description);
        }
        return EndItem();
    }

    Result End()
    {
        const i32 clicked = Internal::FinishItems<Result>().Clicked;
        Result result = MakeResult<Result>(EndContainer());
        result.Clicked = clicked;
        return result;
    }

    Result Build(const SChar* id, const Item* items, u32 count, u32 activeStep, const Options& options)
    {
        Begin(id, items, count, activeStep, options);
        for (u32 i = 0; i < count; ++i) BuildItem(i);
        return End();
    }
}
