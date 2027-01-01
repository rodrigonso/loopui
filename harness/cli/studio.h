#pragma once
#include "loopui/loopui.h"
#include "loopui_shaders/StudioDots.h"

namespace Harness::Cli::Studio
{
    inline u16 Rim() { return UI::Sp(UI::Theme::Spacing::L); }
    inline u16 BarHeight(u16 designHeight) { return max((u16)UI::ToLogical(UI::AppBar::Height()), UI::Sp(designHeight)); }

    inline UI::ElementOptions Frame()
    {
        return UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill());
    }

    inline UI::ElementOptions Workspace(UI::Theme::ColorToken fill)
    {
        return UI::Chrome::Panel().Width(UI::SizeFill()).Height(UI::SizeFill())
            .BackgroundColor(UI::Theme::GetColor(fill))
            .BoxShadow(UI::Theme::Shadow(UI::Theme::Elevation::Control));
    }

    inline void Dots(f32 spacing, f32 opacity)
    {
        UI::Shader(S("dots"), Shaders::StudioDots({ spacing, UI::Settings::IsEffectiveThemeDark() ? 1.0f : 0.0f, opacity }),
            UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(0, 0, 0, 0)));
    }

    inline void BeginBar(u16 height)
    {
        UI::AppBar::Begin(S("app_bar"), UI::AppBar::Options{}.Height(UI::SizePixels(height))
            .BackgroundColor(Color{}).ContentPadding(UI::Padding(0, Rim())).JustifyContent(UI::JustifyContent::SpaceBetween));
    }

    inline void Logo(Image::Handle logo)
    {
        const auto side = UI::SizePixels(UI::Sp(20));
        UI::Image(S("app_logo"), logo, UI::ImageOptions{}.Width(side).Height(side).FlexShrink(0)
            .BorderRadius(UI::BorderRadius(UI::Theme::CornerRadius(4))));
    }

    inline void Brand(Image::Handle logo, const SChar* name)
    {
        auto& brand = UI::BeginContainer(S("brand"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center)
            .FlexShrink(1).MinWidth(UI::SizePixels(0)).Gap(UI::Sp(6)));
        Logo(logo);
        UI::Text(S("app_title"), SString_FromCStr(UI::GetArena(), name), UI::TextOptions{}.FontWeight(Renderer::FontWeight::SemiBold)
            .FlexShrink(1).MinWidth(UI::SizePixels(0)).TextOverflow(Renderer::TextOverflow::Ellipsis));
        UI::EndContainer();
        UI::AppBar::DragArea(brand.ID);
    }

    inline void DockIcon(UI::Sheet::Side side, Color color)
    {
        const bool left = side == UI::Sheet::Side::Left;
        const u16 stroke = UI::Sp(1);
        UI::BeginContainer(left ? S("dock_left") : S("dock_right"), UI::ElementOptions{}
            .Width(UI::SizePixels(UI::Sp(15))).Height(UI::SizePixels(UI::Sp(12)))
            .Row().JustifyContent(left ? UI::JustifyContent::Start : UI::JustifyContent::End)
            .Border(UI::Border(stroke)).BorderColor(color).BorderRadius(UI::BorderRadius(UI::Sp(2)))
            .Padding(UI::Padding(0, UI::Sp(4))));
        UI::MakeElement(S("divider"), UI::ElementOptions{}.Width(UI::SizePixels(stroke)).Height(UI::SizeFill()).BackgroundColor(color));
        UI::EndContainer();
    }

    struct SidePanel
    {
        UI::Popover::State* Flyout = nullptr;
        bool Pinned = true;

        bool Compact() const { return UI::GetWindowSize().Width < UI::Sp(760); }
        bool Docked() const { return Pinned && !Compact(); }
        bool IsOpen() const { return Compact() ? UI::Popover::IsOpen(Flyout) : Pinned; }

        void Show()
        {
            if (Compact()) UI::Popover::Open(Flyout);
            else Pinned = true;
        }

        void Toggle()
        {
            if (Compact()) UI::Popover::Toggle(Flyout);
            else Pinned = !Pinned;
            UI::RequestNextFrame(UI::FrameReason::Layout);
        }

        void BuildFlyout(u16 width, u16 top, u16 bottom, UI::Sheet::Side side, auto build)
        {
            if (!Compact())
            {
                if (UI::Popover::IsOpen(Flyout)) UI::Popover::Reset(Flyout);
                return;
            }
            const Physical::Size window = UI::GetWindowPixels();
            const i32 rim = UI::ToPhysical(Rim()), extent = UI::ToPhysical(width), y = UI::ToPhysical(top);
            const i32 x = side == UI::Sheet::Side::Left ? rim : (i32)window.Width - rim - extent;
            const u32 height = (u32)max(1, (i32)window.Height - y - UI::ToPhysical(bottom));
            UI::Popover::Begin(S("panel_flyout"), Flyout, Physical::Rect{ x, y, x + extent, y },
                UI::Popover::Options{}.Width(UI::SizePixels(width)).Height(UI::SizePhysical(height))
                    .AnchorGap(0).Padding(UI::Padding(UI::Sp(8), 0)));
            if (UI::Popover::AcceptsContent(Flyout)) build();
            UI::Popover::End(Flyout);
        }
    };
}
