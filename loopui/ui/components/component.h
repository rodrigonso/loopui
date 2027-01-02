#pragma once
#include "loopui/core/crash.h"
#include "loopui/ui/ui.h"

namespace UI
{
    enum class FieldStyle : u8
    {
        Outlined = 0,
        Bare,
    };

    enum class ValidationState : u8
    {
        None = 0,
        Error,
        Warning,
        Success,
    };

    struct ControlMetrics
    {
        UI::Padding Padding = {};
        u16 Gap = 0;
        Size Height = {};
        u16 CornerRadius = 0;
        u16 BorderWidth = 0;
    };

    ComponentSize EffectiveComponentSize(Opt<ComponentSize> size = {});
    ControlMetrics GetControlMetrics(Opt<ComponentSize> size = {});
    Size ControlMinHeight(Opt<ComponentSize> size = {}, Opt<Border> border = {});

    u16 ControlCornerRadius(Opt<ComponentSize> size = {});
    u16 PanelCornerRadius(Opt<ComponentSize> size = {});
    u16 CornerRadiusForHeight(f32 height);
    u16 CornerRadiusForHeight(Size height);
    u16 CapsuleCornerRadius(i32 thickness);
    u16 ClampCornerRadius(u16 radius, f32 width, f32 height);

    template <typename TResult> TResult MakeResult(const ElementResult& base, const Element* root)
    {
        S_FAIL_IF(!root || !root->Is<TResult>(), LOOPUI_S("Component result does not match its root type"));
        TResult result = {};
        static_cast<ElementResult&>(result) = base;
        return result;
    }

    template <typename TResult> TResult MakeResult(const ElementResult& base) { return MakeResult<TResult>(base, base.Box); }

    namespace Chrome
    {
        enum class Emphasis : u8
        {
            Neutral,
            Accent,
            Danger,
            Outline,
            Quiet,
        };

        struct Paint
        {
            Color Fill;
            Color Content;
            Color Outline;
        };

        Paint FillFor(Emphasis emphasis);
        Color ContentOn(Color fill);
        Color ValidationColor(ValidationState status);

        ElementOptions Control(Opt<ComponentSize> size = {}, const ElementLayout& layout = {});
        ElementOptions FieldFrame(Opt<ComponentSize> size = {}, FieldStyle style = FieldStyle::Outlined,
            ValidationState status = ValidationState::None, const ElementLayout& layout = {});
        ElementOptions Panel(Opt<ComponentSize> size = {});

        Logical::Corners InnerCorners(const ElementOptionsData& surface);
        u16 ContentRadius(const Element& surface);
        Padding SafePadding(Logical::Corners corners, Padding base = {});
        Padding RowPadding(Logical::Corners corners, Size height, u16 vertical = 0);

        struct RowRegion
        {
            Padding Insets = {};
            Opt<u16> Radius = {};
            u16 MaxWidth = UINT16_MAX;
            u16 MinInset = 0;

            void FitRows(Size minHeight);
            u16 RowRadius(Size height) const;
        };

        RowRegion InsetRegion(const ElementOptionsData& surface, Opt<Size> maxWidth = {}, Opt<Size> maxHeight = {}, Opt<Size> contentHeight = {});
    }
}
