#include "loopui/pch.h"
#include "loopui/ui/components/controls/app_bar.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/ui_internal.h"

namespace UI::AppBar
{
    namespace
    {
        constexpr u16 c_appBarHeightDesign = 36;
        constexpr u16 c_captionButtonWidthDesign = 46;
    }

    u16 Height()
    {
        const Windowing::AppBarMetrics& metrics = UI::GetEnvironment().AppBar;
        u16 defaultHeight = Sp(c_appBarHeightDesign);
        return metrics.MinimumHeight > defaultHeight ? metrics.MinimumHeight : defaultHeight;
    }

    namespace
    {
        struct CaptionButtonResult : ElementResult
        {
            static constexpr const SChar* TypeName = S("captionButton");
            struct Data
            {
                Color HoverColor = {};
                Color PressedColor = {};
            };
            static Json::Value CaptureData(const Data& data, SArena* arena)
            {
                Json::Value value = Json::MakeObject(arena, 2);
                Json::ObjectSet(arena, &value, S("hoverColor"), CaptureColor(arena, data.HoverColor));
                Json::ObjectSet(arena, &value, S("pressedColor"), CaptureColor(arena, data.PressedColor));
                return value;
            }
        };

        Element* FindAppBar(Element* element)
        {
            for (; element; element = LogicalParentOf(element))
            {
                if (element->Is<Result>()) return element;
            }
            return nullptr;
        }

        bool IsDistributedJustify(JustifyContent justify)
        {
            return justify == JustifyContent::SpaceBetween || justify == JustifyContent::SpaceAround || justify == JustifyContent::SpaceEvenly;
        }

        void AddGapDragAreas(const Element* content)
        {
            const Physical::Rect bounds = content->Geometry.BorderRect;
            if (bounds.Right <= bounds.Left || bounds.Bottom <= bounds.Top) return;
            i32 cursor = bounds.Left;
            for (const Element* child = FirstChildOf(content); child; child = NextSiblingOf(child))
            {
                if (child->Layout.Position == Position::Absolute) continue;
                const Physical::Rect r = child->Geometry.BorderRect;
                if (r.Right <= r.Left) continue;
                if (r.Left > cursor) AddDragArea({ cursor, bounds.Top, min(r.Left, bounds.Right), bounds.Bottom });
                cursor = max(cursor, r.Right);
            }
            if (cursor < bounds.Right) AddDragArea({ cursor, bounds.Top, bounds.Right, bounds.Bottom });
        }

        u16 AddInset(u16 value, u16 inset)
        {
            u32 sum = (u32)value + inset;
            return sum > UINT16_MAX ? UINT16_MAX : (u16)sum;
        }

        void RenderCaptionButton(Element* element)
        {
            auto* data = &element->DataAs<CaptionButtonResult>();
            const ElementState& state = element->State;
            const f32 engaged = state.EngagedT();
            if (engaged <= 0.0f) return;
            const f32 pressed = state.ActiveT / (state.HotT + state.ActiveT);
            Renderer::FillRect(element->Geometry.BorderRect, Color::Lerp(data->HoverColor, data->PressedColor, pressed).ScaleAlpha(engaged));
        }

        CaptionButtonResult CaptionButton(const SChar* id, IconId icon, bool isCloseButton)
        {
            ElementOptions buttonOptions = ElementOptions{}.Width(SizePixels(Sp(c_captionButtonWidthDesign))).Height(SizeFill());
            buttonOptions.Layout.JustifyContent = JustifyContent::Center;
            buttonOptions.Layout.AlignItems = AlignItems::Center;
            buttonOptions.Style.RenderBackground = RenderCaptionButton;
            buttonOptions.Behavior.MouseClickable = true;
            buttonOptions.Behavior.KeyboardFocusable = false;

            Element& element = BeginContainer<CaptionButtonResult>(id, buttonOptions);
            auto& data = element.DataAs<CaptionButtonResult>();
            data.HoverColor = Theme::GetColor(isCloseButton ? Theme::ColorToken::Danger : Theme::ColorToken::Hover);
            data.PressedColor = isCloseButton ? data.HoverColor.Darken(0.7f) : Theme::GetColor(Theme::ColorToken::Pressed);
            {
                Color iconColor = Theme::GetColor(Theme::ColorToken::Text);
                if (isCloseButton)
                {
                    iconColor = Color::Lerp(iconColor, Chrome::ContentOn(data.HoverColor), element.State.EngagedT());
                }
                Icon(S("__icon"), icon, IconOptions{}.FontColor(iconColor).FontSize(Em(Theme::Type::Caption)));
            }
            return MakeResult<CaptionButtonResult>(EndContainer());
        }

        void RenderPlatformControls()
        {
            Element& controls =
                BeginContainer(S("__platform_controls"), ElementOptions{}.Width(SizeFit()).Height(SizeFill()).Row().AlignItems(AlignItems::Stretch));
            {
                ElementResult minimize = CaptionButton(S("__minimize"), IconId::WindowMinimize, false);
                if (minimize.MouseReleased(::Input::PointerButton::Left)) UI::RequestWindowCommand(UI::WindowCommand::Minimize);

                const bool isMaximized = UI::GetEnvironment().Maximized;
                ElementResult primary = CaptionButton(S("__maximize"), isMaximized ? IconId::WindowRestore : IconId::WindowMaximize, false);
                if (primary.MouseReleased(::Input::PointerButton::Left)) UI::RequestWindowCommand(UI::WindowCommand::ToggleMaximize);

                ElementResult close = CaptionButton(S("__close"), IconId::WindowClose, true);
                if (close.MouseReleased(::Input::PointerButton::Left)) UI::RequestWindowCommand(UI::WindowCommand::Close);
            }
            EndContainer();
            AddControlArea(controls.Geometry.BorderRect);
        }
    }

    void DragArea(ElementID id, bool replaceDefault)
    {
        Element* element = GetElement(id);
        if (!element) return;

        if (Element* appBar = FindAppBar(element))
        {
            appBar->DataAs<Result>().DefaultDragAreaReplaced |= replaceDefault;
        }
        AddDragArea(element->Geometry.BorderRect);
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("title"), CaptureString(arena, data.Title));
        return value;
    }

    Element& Begin(const SChar* id, const Options& options)
    {
        const auto& environment = GetEnvironment();
        const auto& metrics = environment.AppBar;

        BeginFloatingLayer(Layer::Chrome);

        ElementOptions defaults = ElementOptions{}.Width(SizeFill()).Height(SizePixels(Height()));
        if (environment.WindowMaterial == WindowMaterial::Solid) defaults.BackgroundColor(Theme::GetColor(Theme::ColorToken::Surface));
        ElementOptions outer = options.WithDefaults(defaults);
        const JustifyContent justify = options.Layout.JustifyContent.Or(JustifyContent::Start);
        outer.Layout.Direction = FlexDirection::Row;
        outer.Layout.JustifyContent = JustifyContent::Start;
        outer.Layout.AlignItems = options.Layout.AlignItems.Or(AlignItems::Center);
        outer.Layout.Position = Position::Absolute;
        Padding padding = outer.Layout.Padding.Or(Padding{});
        padding.Left = AddInset(padding.Left, metrics.LeadingControlInset);
        padding.Right = AddInset(padding.Right, metrics.TrailingControlInset);
        outer.Layout.Padding = padding;
        outer.Style.Layer = Layer::Chrome;

        Element& outerElement = BeginContainer<Result>(id, outer);
        outerElement.DataAs<Result>() = { {}, metrics, false, false, justify, {}, (bool)options.Content.Layout.Width, options.PlatformControlInset };

        if (justify == JustifyContent::Center || justify == JustifyContent::End)
        {
            Element& lead = BeginContainer(S("__leading_drag_area"), ElementOptions{}.Width(SizePixels(0)).FlexGrow(1).Height(SizeFill()));
            EndContainer();
            outerElement.DataAs<Result>().LeadingDragArea = lead.ID;
        }

        const bool distributed = IsDistributedJustify(justify);
        ElementOptions contentDefaults = ElementOptions{}
                                             .Padding(Padding(0, ComponentPadding(EffectiveComponentSize()).Left))
                                             .Width(distributed ? SizeFill() : SizeFit())
                                             .Height(SizeFill());
        if (distributed) contentDefaults.JustifyContent(justify);
        ElementOptions content = options.Content.WithDefaults(contentDefaults);
        content.Layout.Direction = FlexDirection::Row;
        content.Layout.AlignItems = options.Layout.AlignItems.Or(AlignItems::Center);

        BeginContainer(S("__content"), content);

        return outerElement;
    }

    void PlatformControls()
    {
        Element* appBar = FindAppBar(GetCurrentParent());
        S_FAIL_IF(!appBar, S("AppBar::PlatformControls requires an active AppBar"));
        appBar->DataAs<Result>().PlatformControlsRequested = true;
        Internal::g_Context->AppBar.PlatformControlsBar = appBar;
        Internal::g_Context->AppBar.PlatformControlsInset = appBar->DataAs<Result>().ControlInset;
    }

    Result End()
    {
        ElementResult content = EndContainer();
        auto& data = GetCurrentParent()->DataAs<Result>();
        if (data.DefaultDragAreaReplaced && data.Justify == JustifyContent::Start && !data.ContentWidthSet)
            content.Box->Layout.Width = SizeFill();

        if (!data.DefaultDragAreaReplaced)
        {
            if (IsDistributedJustify(data.Justify) && !data.ContentWidthSet)
            {
                AddGapDragAreas(content.Box);
            }
            else
            {
                if (const Element* lead = GetElement(data.LeadingDragArea))
                {
                    AddDragArea(lead->Geometry.BorderRect);
                }
                ElementOptions trailing = ElementOptions{}.Width(SizeFill()).Height(SizeFill());
                if (data.Justify == JustifyContent::End) trailing.Width(SizePixels(0));
                if (data.Justify == JustifyContent::Center) trailing.Width(SizePixels(0)).FlexGrow(1);
                Element& dragArea = BeginContainer(S("__drag_area"), trailing);
                EndContainer();
                AddDragArea(dragArea.Geometry.BorderRect);
            }
        }

        if (data.PlatformControlsRequested && !data.Metrics.ControlsAreNative)
        {
            RenderPlatformControls();
        }
        Result result = MakeResult<Result>(EndContainer());
        EndFloatingLayer();
        return result;
    }

    Result Build(const SChar* id, SString title, const Options& options)
    {
        Element& root = Begin(id, options);
        root.DataAs<Result>().Title = CopyFrameString(title);
        if (!SString_IsEmpty(title))
        {
            Text(S("__title"), title, TextOptions(options.Title).TextWrap(options.Title.Text.Wrapping.Or(TextWrap::NoWrap)));
        }
        PlatformControls();
        return End();
    }
}
