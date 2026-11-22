#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/components/icon.h"
#include "loopui/core/types/sstring.h"

namespace UI::Tabs
{
    struct State;

    State* MakeState(SArena* arena);

    enum class Orientation : u8
    {
        Horizontal = 0,
        Vertical
    };

    struct Item
    {
        SString Label = {};
        u32 StableID = 0;
        Icons::Icon Icon = {};
        u8 Closable : 1 = true;
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("tabs");
        struct Data
        {
            u32 Count = 0;
            i32 ActiveIndex = -1;
            u32 ActiveKey = 0;
            bool Collapsed = false;
            ElementID BarElementID = {};
            ElementID ActiveTabElementID = {};
            ElementID LiftedTabElementID = {};
            Color ActiveBgColor = {};
            Opt<Color> ActiveBorderColor = {};
            BorderRadius ActiveCornerRadius = {};
            f32 HideT = 0.0f;
            bool IsVertical = false;
            bool ShowCoverStrip = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct TabResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("tab");
        struct Data
        {
            AnimFloat OffsetAnim = {};
            SString Label = {};
            u32 Key = 0;
            bool Selected = false;
            bool Closable = false;
            bool IsLifted = false;
            bool Built = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct BarDrag
    {
        u8 Active : 1 = false;
        u8 EndedOutside : 1 = false;
        u8 OutsideBar : 1 = false;
        u32 StableID = 0;
    };

    struct BarGeometry
    {
        Rect32 Bar = {};
        Rect32 List = {};
        i32 ContentEnd = 0;
        ElementID BarID = 0;
        ElementID ListID = 0;
    };

    struct BarResult
    {
        i32 ClickedIndex = -1;
        i32 ClosedIndex = -1;
        i32 RightClickedIndex = -1;
        i32 ReorderFromIndex = -1;
        i32 ReorderToIndex = -1;
        u8 TabsReordered : 1 = false;
        u8 NewTabClicked : 1 = false;
        u8 BarRightClicked : 1 = false;

        Tabs::BarDrag Drag = {};
        Tabs::BarGeometry Geometry = {};
    };

    struct HitTestResult
    {
        i32 Index = -1;
        bool OnBar = false;
    };

    struct BarOptions
    {
        Opt<Color> BackgroundColor = {};
        Opt<UI::Material> Material = {};
        Opt<Padding> Padding = {};
        Opt<u16> Gap = {};
        Opt<u16> Height = {};
        Opt<u16> VerticalWidth = {};
        Opt<u16> CollapsedWidth = {};
    };

    struct ContentOptions
    {
        Opt<Margin> Margin = {};
        Opt<UI::BorderRadius> BorderRadius = {};
    };

    struct TabOptions
    {
        Opt<Color> BackgroundColor = {};
        Opt<Color> ActiveBackgroundColor = {};
        Opt<Color> TextColor = {};
        Opt<Color> ActiveTextColor = {};
        Opt<Color> ActiveBorderColor = {};
        Opt<Padding> Padding = {};
        Opt<Margin> Margin = {};
        Opt<UI::BorderRadius> BorderRadius = {};
        Opt<UI::BorderRadius> ActiveCornerRadius = {};
        Opt<u16> HorizontalMinWidth = {};
        Opt<u16> HorizontalShrinkWidth = {};
        Opt<u16> MaxLabelWidth = {};
        Opt<Renderer::TextOverflow> TextOverflow = {};
        Opt<u16> IconSize = {};
        Opt<Color> IconColor = {};
        Opt<Color> ActiveIconColor = {};
    };

    struct ButtonOptions
    {
        Opt<Color> IconColor = {};
        Opt<u16> IconSize = {};
        Opt<Padding> Padding = {};
        Opt<UI::BorderRadius> BorderRadius = {};
    };

    struct NewTabButtonOptions : ButtonOptions
    {
        Icons::Icon Icon = IconId::Add;
    };

    struct HotKeys
    {
        u8 _Enabled : 1 = true;
        u8 _Wrap : 1 = true;

        HotKeys& Enabled(bool v = true)
        {
            _Enabled = v;
            return *this;
        }
        HotKeys& Wrap(bool v = true)
        {
            _Wrap = v;
            return *this;
        }
    };

    struct Options : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_PLACE_BUILDERS(Options)
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_INTERACTION_BUILDERS(Options)
        S_UI_SIZE_BUILDERS(Options)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS

        BarOptions Bar = {};
        TabOptions Tab = {};
        ContentOptions Content = {};
        ButtonOptions CloseButton = {};
        NewTabButtonOptions NewTabButton = {};
        Tabs::HotKeys HotKeys = {};

        Orientation _Orientation = Orientation::Horizontal;
        u8 _ShowCloseButtons : 1 = false;
        u8 _AllowReorder : 1 = false;
        u8 _AllowTearOut : 1 = false;
        u8 _AllowHostDrag : 1 = false;
        u8 _ShowCoverStrip : 1 = true;
        u8 _ShowNewTabButton : 1 = false;
        u8 _ShowNewTabDivider : 1 = false;
        u8 _Collapsed : 1 = false;
        u8 _AutoExpandOnHover : 1 = true;
        u8 _AnimateTransitions : 1 = true;
        u8 _BarRightClickable : 1 = false;
        u8 _CloseOnMiddleClick : 1 = false;

        Options& Orientation(Tabs::Orientation o)
        {
            _Orientation = o;
            return *this;
        }
        Options& ShowCloseButtons(bool v = true)
        {
            _ShowCloseButtons = v;
            return *this;
        }
        Options& AllowReorder(bool v = true)
        {
            _AllowReorder = v;
            return *this;
        }
        Options& AllowTearOut(bool v = true)
        {
            _AllowTearOut = v;
            return *this;
        }
        Options& AllowHostDrag(bool v = true)
        {
            _AllowHostDrag = v;
            return *this;
        }
        Options& ShowCoverStrip(bool v = true)
        {
            _ShowCoverStrip = v;
            return *this;
        }
        Options& ShowNewTabButton(bool v = true)
        {
            _ShowNewTabButton = v;
            return *this;
        }
        Options& ShowNewTabDivider(bool v = true)
        {
            _ShowNewTabDivider = v;
            return *this;
        }
        Options& Collapsed(bool v = true)
        {
            _Collapsed = v;
            return *this;
        }
        Options& AutoExpandOnHover(bool v = true)
        {
            _AutoExpandOnHover = v;
            return *this;
        }
        Options& AnimateTransitions(bool v = true)
        {
            _AnimateTransitions = v;
            return *this;
        }
        Options& BarRightClickable(bool v = true)
        {
            _BarRightClickable = v;
            return *this;
        }
        Options& CloseOnMiddleClick(bool v = true)
        {
            _CloseOnMiddleClick = v;
            return *this;
        }
    };

    Element& BeginBuild(const SChar* id, State* state, const Options& options = {});

    Element& BeginBar(State* state, Item* tabs, u32 count, i32 activeIndex);
    BarResult EndBar(State* state);

    Result EndBuild(State* state);

    HitTestResult HitTestBar(State* state, Point32 point);

    u16 DefaultBarHeight(Opt<ComponentSize> size = {});

    u16 TabHeight(Opt<ComponentSize> size = {});

    bool HasReservedHotkeyEvent();

    Element& BeginContent(State* state, const SChar* id, const ElementOptions& options = {});
    ElementResult EndContent(State* state);

    struct ContentTransition
    {
        AnimFloat Slide = {};
        AnimFloat Fade = {};
        u8 _Vertical : 1 = false;
        u8 _WrapperOpen : 1 = false;
    };

    void SeedTransition(ContentTransition* transition, i32 direction, Orientation orientation = Orientation::Horizontal);

    Element& BeginTransition(ContentTransition* transition, const SChar* id, const ElementOptions& options = {});
    ElementResult EndTransition(ContentTransition* transition);

    i32 ConsumeHotkeys(u32 count, i32 activeIndex, HotKeys hotkeys = {});
}
