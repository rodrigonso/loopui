#include "loopui/pch.h"
#include "loopui/ui/components/app_bar.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/runtime/runtime.h"

namespace UI
{
    namespace
    {
        // Window chrome, not control geometry: the bar's height and the caption buttons' width
        // come from what the platform's own title bar measures, so they sit off the spacing
        // scale deliberately rather than by omission.
        constexpr u16 c_appBarHeightDesign = 35;
        constexpr u16 c_captionButtonWidthDesign = 46;
    }

    u16 AppBarHeight()
    {
        const Windowing::AppBarMetrics& metrics = Runtime::GetEnvironment().AppBar;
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
                if (element->Is<AppBarResult>()) return element;
            }
            return nullptr;
        }

        u16 AddInset(u16 value, u16 inset)
        {
            u32 sum = (u32)value + inset;
            return sum > UINT16_MAX ? UINT16_MAX : (u16)sum;
        }

        // One fill eases from the hover colour to the pressed one as hover hands over to press. The
        // close button's are opaque, so two fills cross-fading would let the bar show through.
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
                if (minimize.MouseReleased(MouseButton::Left)) Runtime::RequestWindowCommand(Runtime::WindowCommand::Minimize);

                const bool isMaximized = Runtime::GetEnvironment().Maximized;
                ElementResult primary = CaptionButton(S("__maximize"), isMaximized ? IconId::WindowRestore : IconId::WindowMaximize, false);
                if (primary.MouseReleased(MouseButton::Left)) Runtime::RequestWindowCommand(Runtime::WindowCommand::ToggleMaximize);

                ElementResult close = CaptionButton(S("__close"), IconId::WindowClose, true);
                if (close.MouseReleased(MouseButton::Left)) Runtime::RequestWindowCommand(Runtime::WindowCommand::Close);
            }
            EndContainer();
            AddAppBarControlArea(controls.Geometry.BorderRect);
        }
    }

    void AppBarDragArea(ElementID id, bool replaceDefault)
    {
        Element* element = GetElement(id);
        if (!element) return;

        if (Element* appBar = FindAppBar(element))
        {
            appBar->DataAs<AppBarResult>().DefaultDragAreaReplaced |= replaceDefault;
        }
        AddAppBarDragArea(element->Geometry.BorderRect);
    }

    Json::Value AppBarResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("title"), CaptureString(arena, data.Title));
        return value;
    }

    Element& BeginAppBar(const SChar* id, const AppBarOptions& options)
    {
        const Windowing::AppBarMetrics metrics = Runtime::GetEnvironment().AppBar;

        u16 height = AppBarHeight();

        BeginFloatingLayer(Layer::Chrome);

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFill())
                                      .Height(SizePixels(height))
                                      .BackgroundColor(Theme::GetColor(Theme::ColorToken::Surface));
        ElementOptions outer = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);
        // Where the content sits along the bar: the free space either side of it is drag area, so
        // the bar justifies its content by where it puts that space, and keeps it draggable.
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

        Element& outerElement = BeginContainer<AppBarResult>(id, outer);
        outerElement.DataAs<AppBarResult>() = { {}, metrics, false, false, justify, 0 };

        if (justify == JustifyContent::Center || justify == JustifyContent::End)
        {
            Element& lead = BeginContainer(S("__leading_drag_area"), ElementOptions{}.Width(SizePixels(0)).FlexGrow(1).Height(SizeFill()));
            EndContainer();
            outerElement.DataAs<AppBarResult>().LeadingDragArea = lead.ID;
        }

        ElementOptions contentDefaults =
            ElementOptions{}.Padding(Padding(0, ComponentPadding(EffectiveComponentSize({})).Left)).Width(SizeFit()).Height(SizeFit());
        ElementOptions content = MergeElementOptions(options.Content, contentDefaults);
        content.Layout.Direction = FlexDirection::Row;
        content.Layout.AlignItems = options.Layout.AlignItems.Or(AlignItems::Center);

        BeginContainer(S("__content"), content);

        return outerElement;
    }

    void AppBarPlatformControls()
    {
        Element* appBar = FindAppBar(GetCurrentParent());
        S_FAIL_IF(!appBar, S("AppBarPlatformControls requires an active AppBar"));
        appBar->DataAs<AppBarResult>().PlatformControlsRequested = true;
    }

    AppBarResult EndAppBar()
    {
        EndContainer();
        auto& data = GetCurrentParent()->DataAs<AppBarResult>();

        if (!data.DefaultDragAreaReplaced)
        {
            if (const Element* lead = data.LeadingDragArea.IsValid() ? GetElement(data.LeadingDragArea) : nullptr)
            {
                AddAppBarDragArea(lead->Geometry.BorderRect);
            }
            // Content at the end leaves no space after it; centred content shares it evenly.
            ElementOptions trailing = ElementOptions{}.Width(SizeFill()).Height(SizeFill());
            if (data.Justify == JustifyContent::End) trailing.Width(SizePixels(0));
            if (data.Justify == JustifyContent::Center) trailing.Width(SizePixels(0)).FlexGrow(1);
            Element& dragArea = BeginContainer(S("__drag_area"), trailing);
            EndContainer();
            AddAppBarDragArea(dragArea.Geometry.BorderRect);
        }

        if (data.PlatformControlsRequested && !data.Metrics.ControlsAreNative)
        {
            RenderPlatformControls();
        }
        AppBarResult result = MakeResult<AppBarResult>(EndContainer());
        EndFloatingLayer();
        return result;
    }

    AppBarResult AppBar(const SChar* id, SString title, const AppBarOptions& options)
    {
        Element& root = BeginAppBar(id, options);
        root.DataAs<AppBarResult>().Title = CopyFrameString(title);
        if (!SString_IsEmpty(title))
        {
            Text(S("__title"), title, TextOptions(options.Title).TextWrap(options.Title.Text.Wrapping.Or(TextWrap::NoWrap)));
        }
        AppBarPlatformControls();
        return EndAppBar();
    }
}
