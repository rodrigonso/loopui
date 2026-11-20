#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"
#include "loopui/ui/components/divider.h"
#include "loopui/ui/components/text/text.h"

namespace UI
{
    // .Framed() sets the strip on a panel surface; left alone it is bare and sits in whatever
    // holds it. The size passes to the buttons inside.
    struct ToolbarOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(ToolbarOptions)
        S_UI_PLACE_BUILDERS(ToolbarOptions)
        S_UI_SURFACE_BUILDERS(ToolbarOptions)
        S_UI_DIRECTION_BUILDERS(ToolbarOptions)
        S_UI_ARRANGE_BUILDERS(ToolbarOptions)
        S_UI_INTERACTION_BUILDERS(ToolbarOptions)
        S_UI_SIZE_BUILDERS(ToolbarOptions)

        ToolbarOptions() = default;
        ToolbarOptions(const ElementOptions& options) { static_cast<ElementOptions&>(*this) = options; }

        bool _Framed = false;

        ToolbarOptions& Framed(bool v = true)
        {
            _Framed = v;
            return *this;
        }
    };

    struct ToolbarResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("toolbar");
        struct Data
        {
            bool Framed = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // A horizontal strip of icon and ghost buttons. Tab enters it and the arrow keys move between
    // its buttons.
    Element& BeginToolbar(const SChar* id, const ToolbarOptions& options = {});
    ToolbarResult EndToolbar();
    // A short vertical rule between groups of toolbar buttons.
    DividerResult ToolbarSeparator(const SChar* id);
    // Takes the free width, pushing whatever follows to the far end.
    ElementResult ToolbarSpacer(const SChar* id);

    // Small by default, so the buttons and items inside come out slim.
    struct StatusBarOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(StatusBarOptions)
        S_UI_PLACE_BUILDERS(StatusBarOptions)
        S_UI_SURFACE_BUILDERS(StatusBarOptions)
        S_UI_DIRECTION_BUILDERS(StatusBarOptions)
        S_UI_ARRANGE_BUILDERS(StatusBarOptions)
        S_UI_INTERACTION_BUILDERS(StatusBarOptions)
        S_UI_SIZE_BUILDERS(StatusBarOptions)

        StatusBarOptions() = default;
        StatusBarOptions(const ElementOptions& options) { static_cast<ElementOptions&>(*this) = options; }
    };

    struct StatusBarResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("statusBar");
    };

    // A slim bar along the bottom of a window or panel: a hairline above, muted caption text and
    // small items. Use ToolbarSpacer to push items to the right.
    Element& BeginStatusBar(const SChar* id, const StatusBarOptions& options = {});
    StatusBarResult EndStatusBar();

    // Muted status text.
    TextResult StatusBarText(const SChar* id, SString text, const TextOptions& options = {});

    // A status bar item lays out its own icon and label, and its text options are its label's.
    struct StatusBarItemOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(StatusBarItemOptions)
        S_UI_PLACE_BUILDERS(StatusBarItemOptions)
        S_UI_SURFACE_BUILDERS(StatusBarItemOptions)
        S_UI_TEXT_BUILDERS(StatusBarItemOptions)
        S_UI_INTERACTION_BUILDERS(StatusBarItemOptions)
        S_UI_SIZE_BUILDERS(StatusBarItemOptions)
        S_UI_NO_FLOW_BUILDERS
    };

    struct StatusBarItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("statusBarItem");
        struct Data
        {
            SString Label = {};
            Icons::Icon Icon = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // A clickable status entry: an optional icon and a label, reporting Activated().
    StatusBarItemResult StatusBarItem(const SChar* id, SString label, Icons::Icon icon = {}, const StatusBarItemOptions& options = {});
}
