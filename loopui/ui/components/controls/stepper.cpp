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
        constexpr u16 c_connectorThickness = 2;

        StepState ResolveState(const Item& item, u32 index, u32 activeStep)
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

        void EmitConnector(const SChar* id, StepState state, bool vertical)
        {
            const u16 thickness = Sp(c_connectorThickness);
            const Size minLength = SizePixels(Sp(Theme::Spacing::M));
            ElementOptions connector = ElementOptions{}.FlexGrow(1)
                .BackgroundColor(state == StepState::Completed ? Theme::GetColor(Theme::ColorToken::Accent) : Chrome::DividerColor())
                .BorderRadius(CapsuleCornerRadius(thickness));
            if (vertical) connector.Width(SizePixels(thickness)).Height(SizeFill()).MinHeight(minLength);
            else connector.Width(SizeFill()).MinWidth(minLength).Height(SizePixels(thickness));
            BeginContainer(id, connector);
            EndContainer();
        }

        void EmitIndicator(const Element& step, Icons::Icon icon, ComponentSize size)
        {
            const auto& item = step.DataAs<ItemResult>();
            const StepState state = item.State;
            Color fill = Theme::GetColor(Theme::ColorToken::SurfaceSubtle);
            Color fg = Theme::GetColor(Theme::ColorToken::TextSecondary);
            Color border = Chrome::EdgeColor(Chrome::Edge::Control);

            if (state == StepState::Completed)
            {
                icon = IconId::Checkmark;
                fill = Theme::GetColor(Theme::ColorToken::AccentSubtle);
                border = fg = Theme::GetColor(Theme::ColorToken::Accent);
            }
            else if (state == StepState::Active)
            {
                fill = Theme::GetColor(Theme::ColorToken::Accent);
                border = fill;
                fg = Chrome::ContentOn(fill);
            }
            else if (state == StepState::Error)
            {
                if (!icon) icon = IconId::Error;
                fill = Theme::GetColor(Theme::ColorToken::DangerSubtle);
                border = fg = Theme::GetColor(Theme::ColorToken::Danger);
            }

            const u16 fontSize = size == ComponentSize::Small ? Em(Theme::Type::Caption) : Em(Theme::Type::Compact);
            const Size side = step.Layout.MinHeight;
            ElementOptions indicator = ElementOptions{}
                                           .Row()
                                           .Width(side)
                                           .Height(side)
                                           .MinWidth(side)
                                           .MinHeight(side)
                                           .AlignItems(AlignItems::Center)
                                           .JustifyContent(JustifyContent::Center)
                                           .BackgroundColor(fill)
                                           .Border(ControlBorder())
                                           .BorderColor(border)
                                           .BorderRadius(ControlCornerRadius(size));
            if (state == StepState::Active && fill.A == 255)
            {
                indicator.BoxShadow(Theme::Shadow(Theme::Elevation::Control));
            }

            BeginContainer(S("__indicator"), indicator);
            if (icon)
            {
                Icon(S("__glyph"), icon, IconOptions{}.FontColor(fg).FontSize(fontSize));
            }
            else
            {
                SChar number[16];
                SStr_Format(number, S("%u"), item.Index + 1u);
                Text(S("__number"), SString_FromCStr(GetArena(), number),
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

        ElementOptions root = options.WithDefaults(defaults);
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
        ElementOptions stepOpts = Chrome::Control(f.Size)
                                      .Row()
                                      .Width(f.Vertical ? SizeFill() : SizeFit())
                                      .AlignItems(f.Vertical ? AlignItems::Stretch : AlignItems::Center);
        if (stepDisabled) stepOpts.Disabled(true);
        if (f.CanClick) stepOpts.Clickable().Hoverable().KeyboardFocusable().SetCursor(Cursor::Hand);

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
                    .Width(stepEl.Layout.MinHeight)
                    .Height(SizeFill())
                    .AlignItems(AlignItems::Center)
                    .Gap(Sp(Theme::Spacing::XS)));
        }
        EmitIndicator(stepEl, item.Icon, f.Size);
        ElementOptions content = ElementOptions{}.Column().Width(SizeFit()).Height(SizeFit()).Gap(Sp(Theme::Spacing::XXS));
        if (f.Vertical)
        {
            if (!isLast) EmitConnector(S("__connector"), state, true);
            EndContainer();
            content.Width(SizeFill()).FlexGrow(1).Padding(Padding(Sp(Theme::Spacing::XXS), 0, isLast ? 0 : Sp(Theme::Spacing::L), 0));
        }
        BeginContainer(S("__content"), content);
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
            EmitConnector(KeyedID(S("__connector"), i), stepEl->DataAs<ItemResult>().State, false);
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
