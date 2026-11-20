#pragma once
#include "loopui/ui/ui.h"

namespace UI
{
    struct DividerOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(DividerOptions)
        S_UI_PLACE_BUILDERS(DividerOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_INTERACTION_BUILDERS(DividerOptions)
        S_UI_NO_SURFACE_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        S_UI_NO_SIZE_BUILDERS

        Opt<Color> _Color = {}; // rule colour; default Theme::ColorToken::BorderSubtle

        // Which way the rule runs. A rule has no children to lay out, so it takes these rather
        // than a flex direction.
        DividerOptions& Horizontal()
        {
            Layout.Direction = FlexDirection::Row;
            return *this;
        }
        DividerOptions& Vertical()
        {
            Layout.Direction = FlexDirection::Column;
            return *this;
        }

        DividerOptions& Color(::Color c)
        {
            _Color = c;
            return *this;
        }
    };

    struct DividerResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("divider");
    };

    // One design pixel, floored at one physical pixel so the rule cannot round away. Callers
    // that reserve space for a rule they do not draw themselves — a row-height array with a
    // separator row in it, a Params::DividerThickness — use this on both sides so the reserved
    // band and the painted stroke cannot disagree.
    u16 DividerThickness();

    // A hairline rule between items. .Horizontal() and .Vertical() say which way the rule runs.
    // Horizontal is the default.
    //
    // The rule owns its thin axis; set the long one to say how far it runs, which is how an
    // inset rule between toolbar buttons is written:
    //
    //     UI::Divider(S("toolbar_sep"), UI::DividerOptions{}
    //         .Vertical()
    //         .Height(UI::SizePixels(UI::Sp(UI::Theme::Spacing::XL)))
    //         .AlignSelf(UI::AlignSelf::Center));
    //
    // Left alone a rule fills its long axis. Prefer this over a thin element with a background
    // colour: a divider is a stroke, and strokes keep their authored weight over frost, where a
    // fill is dimmed as though it were a surface of its own.
    DividerResult Divider(const SChar* id, const DividerOptions& options = {});
}
