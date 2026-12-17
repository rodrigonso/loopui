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
        u16 Height = 0;
        u16 CornerRadius = 0;
        u16 BorderWidth = 0;
    };

    ComponentSize EffectiveComponentSize(Opt<ComponentSize> size = {});
    ControlMetrics GetControlMetrics(Opt<ComponentSize> size = {});
    Size ControlMinHeight(Opt<ComponentSize> size = {}, Opt<Border> border = {});

    u16 ControlCornerRadius(Opt<ComponentSize> size = {});
    u16 PanelCornerRadius(Opt<ComponentSize> size = {});
    u16 CornerRadiusForHeight(f32 height);
    u16 CapsuleCornerRadius(i32 thickness);
    u16 ClampCornerRadius(u16 radius, f32 width, f32 height);

    // A composite can report input from a child while its typed data belongs to the root.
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

        // Pass the caller's layout to respect explicit heights and custom borders before WithDefaults.
        ElementOptions Control(Opt<ComponentSize> size = {}, const ElementLayout& layout = {});
        ElementOptions FieldFrame(Opt<ComponentSize> size = {}, FieldStyle style = FieldStyle::Outlined,
            ValidationState status = ValidationState::None, const ElementLayout& layout = {});
        ElementOptions Panel(Opt<ComponentSize> size = {});

        Corners InnerCorners(const ElementOptionsData& surface);
        u16 ContentRadius(const Element& surface);
        Padding SafePadding(Corners corners, Padding base = {});
        Padding RowPadding(Corners corners, f32 height, u16 vertical = 0);

        struct RowRegion
        {
            Padding Insets = {};
            Opt<u16> Radius = {};
            u16 MaxWidth = UINT16_MAX;
            u16 MinInset = 0;

            void FitRows(f32 minHeight);
            u16 RowRadius(f32 height) const;
        };

        // Bounds include the surface border; optional content height excludes border and insets.
        RowRegion InsetRegion(const ElementOptionsData& surface, u16 maxWidth = UINT16_MAX, u16 maxHeight = UINT16_MAX, Opt<i32> contentHeight = {});
    }
}
