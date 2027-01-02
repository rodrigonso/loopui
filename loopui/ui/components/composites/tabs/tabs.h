#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/core/types/sstring.h"

namespace UI::Tabs
{
    struct State;

    State* MakeState();
    void ReleaseState(State* state);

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
        u8 Disabled : 1 = false;
        u8 Pinned : 1 = false;
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("tabs");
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
            Physical::Corners ActiveCornerRadius = {};
            u16 DividerHeight = 0;
            u16 OverflowFadeWidth = 0;
            f32 HideT = 0.0f;
            bool IsVertical = false;
            bool ShowCoverStrip = false;
            bool ShowInactiveTabDividers = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct ItemContext
    {
        Color TextColor = {};
        Color IconColor = {};
        u16 IconSize = 0;
        bool Active = false;
        bool Disabled = false;
        bool IconOnly = false;
    };

    struct ItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("tab");
        struct Data
        {
            Animation::Float OffsetAnim = {};
            Animation::Float Selection = {};
            Animation::Float Presence = {};
            SString Label = {};
            u32 Key = 0;
            bool Selected = false;
            bool Closable = false;
            bool Disabled = false;
            bool Pinned = false;
            bool Reorderable = false;
            bool TearOut = false;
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
        Physical::Rect Bar = {};
        Physical::Rect List = {};
        i32 ContentEnd = 0;
        ElementID BarID = {};
        ElementID ListID = {};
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
        Opt<Padding> Padding = {};
        Opt<u16> Gap = {};
        Opt<Size> Height = {};
        Opt<Size> VerticalWidth = {};
        Opt<Size> CollapsedWidth = {};
        Opt<u16> OverflowFadeWidth = {};
    };

    enum class PageTransition : u8
    {
        None,
        Fade,
        SlideFade
    };

    struct ContentOptions
    {
        Opt<Margin> Margin = {};
        Opt<UI::BorderRadius> BorderRadius = {};
        PageTransition Transition = PageTransition::None;
        Opt<f32> DurationMs = {};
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
        Opt<Size> HorizontalMinWidth = {};
        Opt<Size> HorizontalShrinkWidth = {};
        Opt<Size> MaxLabelWidth = {};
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

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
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
        u8 _ShowDragShadow : 1 = true;
        u8 _ShowCoverStrip : 1 = true;
        u8 _ShowInactiveTabDividers : 1 = true;
        u8 _ShowNewTabButton : 1 = false;
        u8 _ShowNewTabDivider : 1 = true;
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
        Options& ShowDragShadow(bool v = true)
        {
            _ShowDragShadow = v;
            return *this;
        }
        Options& ShowCoverStrip(bool v = true)
        {
            _ShowCoverStrip = v;
            return *this;
        }
        Options& ShowInactiveTabDividers(bool v = true)
        {
            _ShowInactiveTabDividers = v;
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

    Element& Begin(const SChar* id, State* state, const Options& options = {});

    BarResult BuildBar(State* state, const Item* tabs, u32 count, i32 activeIndex);
    Element& BeginBar(State* state, const Item* tabs, u32 count, i32 activeIndex);
    Element& BeginItem(State* state, u32 index);
    const ItemContext& GetItemContext(const State* state);
    ItemResult EndItem(State* state);
    ItemResult BuildItem(State* state, u32 index);
    BarResult EndBar(State* state);
    Result End(State* state);

    HitTestResult HitTestBar(const State* state, Physical::Point point);

    Size DefaultBarHeight(Opt<ComponentSize> size = {});

    bool HasReservedHotkeyEvent();

    Element& BeginContent(State* state, const SChar* id, const ElementOptions& options = {});
    ElementResult EndContent(State* state);

    struct ContentTransition
    {
        Animation::Float Progress = {};
        f32 Distance = 0.0f;
        u8 _Vertical : 1 = false;
        u8 _WrapperOpen : 1 = false;
    };

    void SeedTransition(ContentTransition* transition, i32 direction, Orientation orientation = Orientation::Horizontal);

    Element& BeginTransition(ContentTransition* transition, const SChar* id, const ElementOptions& options = {});
    ElementResult EndTransition(ContentTransition* transition);

    i32 ConsumeHotkeys(u32 count, i32 activeIndex, HotKeys hotkeys = {});
}
