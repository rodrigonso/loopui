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
        // Caller-assigned unique non-zero key for cross-frame state; 0 is "none".
        u32 StableID = 0;
        // Collapsed vertical mode only; falls back to Label's first character.
        Icons::Icon Icon = {};
        // Callers opt permanent tabs out.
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
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // Reported only once the pointer has moved far enough to rule out a click.
    // EndedOutside: the drop left this bar, so ignore its resolved reorder.
    // OutsideBar: the same test taken live, for a caller drawing its own ghost.
    struct BarDrag
    {
        u8 Active : 1 = false;
        u8 EndedOutside : 1 = false;
        u8 OutsideBar : 1 = false;
        u32 StableID = 0;
    };

    // As of the last completed layout pass. Bar includes caller chrome pinned
    // inside it; TabsEnd is the trailing edge of the last tab, or of the new-tab
    // button following it, clamped to the list.
    struct BarGeometry
    {
        Rect32 Bar = {};
        Rect32 List = {};
        i32 TabsEnd = 0;
        ElementID BarID = 0;
        ElementID ListID = 0;
    };

    struct BarResult
    {
        // A press/release that never became a drag; callers wanting
        // drag-to-select read Drag instead.
        i32 ClickedIndex = -1;
        i32 ClosedIndex = -1;
        i32 RightClickedIndex = -1;
        i32 ReorderFromIndex = -1;
        i32 ReorderToIndex = -1;
        u8 TabsReordered : 1 = false;
        u8 NewTabClicked : 1 = false;
        // Right-press on the bar with no tab under the pointer.
        // Requires Options::BarRightClickable().
        u8 BarRightClicked : 1 = false;

        Tabs::BarDrag Drag = {};
        Tabs::BarGeometry Geometry = {};
    };

    struct HitTestResult
    {
        i32 Index = -1;     // tab under the point, or -1
        bool OnBar = false; // point is on the bar but not on a tab
    };

    struct BarOptions
    {
        Opt<Color> BackgroundColor = {};
        Opt<UI::Material> Material = {};
        Opt<Padding> Padding = {};
        Opt<u16> Gap = {};
        // Horizontal only: pins the strip's height and bottom-aligns the tabs into
        // it. Sizes the strip, not the tabs — the residue becomes the inset above
        // them. Only a height too short to seat a tab squeezes Tab.Padding.
        Opt<u16> Height = {};
        Opt<u16> VerticalWidth = {};
        Opt<u16> CollapsedWidth = {};
    };

    // The bar needs these before the content exists: the active tab's cover strip
    // must clear the content's margin and radius. BeginContent defaults from them.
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

    // Browser-style shortcuts handled in the active keyboard scope: next/previous,
    // select 1..9, new/close. When tab sets nest, the one nearest focus owns them.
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
        // Dragging a tab clear of the bar fades it out and closes the gap behind
        // it. Independent of AllowReorder: either one makes tabs draggable.
        u8 _AllowTearOut : 1 = false;
        // The tab is a handle for something the caller moves itself: a tile, a pane, a
        // window. Draggable like the other two, but the bar leaves every tab where it
        // sits and only reports the gesture, so the caller's motion is not doubled by the
        // bar's. The click threshold measures raw pointer travel instead of the in-bar
        // offset, which cannot leave the bar and so reads zero towards the near edge.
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
        // A horizontal bar's button follows the last tab, browser-style; a rail's sits
        // below its list. Reported through BarResult::NewTabClicked.
        Options& ShowNewTabButton(bool v = true)
        {
            _ShowNewTabButton = v;
            return *this;
        }
        // A vertical rule between a horizontal bar's last tab and its new-tab button, as tall as
        // a tab's content and centred between the tab's close glyph and the button's. Left out
        // while the last tab is active, so the button sits at the ordinary tab gap. Rails draw none.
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
        // Middle-click a tab to close it; reported through BarResult::ClosedIndex.
        Options& CloseOnMiddleClick(bool v = true)
        {
            _CloseOnMiddleClick = v;
            return *this;
        }
    };

    // Opens one root container holding both the bar and the active tab's content.
    // The caller's content (built between EndBar and EndBuild) is a SIBLING of the
    // bar, not a child. Calls may nest.
    //
    //   Element& root = UI::Tabs::BeginBuild(S("id"), state, opts);
    //   UI::Tabs::BeginBar(state, tabs, count, active);
    //   /* optional chrome pinned inside the bar, after the tabs */
    //   UI::Tabs::BarResult r = UI::Tabs::EndBar(state);
    //   Element& content = UI::Tabs::BeginContent(state, S("content"));
    //   /* active tab body */
    //   UI::Tabs::EndContent(state);
    //   UI::Tabs::EndBuild(state);
    Element& BeginBuild(const SChar* id, State* state, const Options& options = {});

    // Framed rather than self-closing so the caller can pin its own chrome inside
    // the bar, as a sibling of the tab list covered by Geometry.Bar.
    Element& BeginBar(State* state, Item* tabs, u32 count, i32 activeIndex);
    BarResult EndBar(State* state);

    Result EndBuild(State* state);

    // Hit-tests the last completed layout pass, so any tab set can be queried and
    // not just the one being built — this is what makes bar-to-bar drags possible.
    HitTestResult HitTestBar(State* state, Point32 point);

    // The height a horizontal bar lays out at its default padding, for callers that must
    // reserve the strip before the bar is built. Bar.Height overrides it.
    //
    // Derived rather than measured: ResolveBarMetrics also advances the rail's animations
    // and must run exactly once per bar build, so it cannot answer a query.
    u16 DefaultBarHeight(Opt<ComponentSize> size = {});

    // One tab at its default padding, which is ComputeControlHeight(size). Independent of
    // the bar: a pinned Bar.Height changes the room above the tabs, not their height.
    u16 TabHeight(Opt<ComponentSize> size = {});

    // True when a tab shortcut is queued this frame. Peeks without consuming, so a
    // caller routing keyboard input before the bar can decline a key the bar wants.
    bool HasReservedHotkeyEvent();

    // Opens the styled container hosting the active tab's body; its resolved background
    // also fills the active tab unless Tab.ActiveBackgroundColor is set, and its
    // margin/radius default to Options::Content. Always pair with EndContent.
    Element& BeginContent(State* state, const SChar* id, const ElementOptions& options = {});
    ElementResult EndContent(State* state);

    // ---- Bar-free primitives -------------------------------------------------
    //
    // The switching behaviour without the bar or its styling, for callers that draw
    // their own tab buttons. BeginBar/BeginContent are built on these.

    struct ContentTransition
    {
        AnimFloat Slide = {};
        AnimFloat Fade = {};
        u8 _Vertical : 1 = false;
        // Set by BeginTransition so EndTransition closes exactly what was opened,
        // even if the caller stops animating in between.
        u8 _WrapperOpen : 1 = false;
    };

    // Call when the active tab changes; direction is +1 forward, -1 back.
    void SeedTransition(ContentTransition* transition, i32 direction, Orientation orientation = Orientation::Horizontal);

    // Puts the slide and fade on an inner wrapper so the outer container's background,
    // border and clip stay put. Child-layout options are forwarded to the wrapper.
    Element& BeginTransition(ContentTransition* transition, const SChar* id, const ElementOptions& options = {});
    ElementResult EndTransition(ContentTransition* transition);

    // Index selected by the built-in shortcuts, or -1. Consumes the event, so only
    // the strip owning keyboard focus should call it.
    i32 ConsumeHotkeys(u32 count, i32 activeIndex, HotKeys hotkeys = {});
}
