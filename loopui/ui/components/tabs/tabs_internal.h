#pragma once
#include "loopui/ui/components/tabs/tabs.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/components/reorder_core.h"

namespace UI::Tabs
{
    struct Axis
    {
        u8 Vertical : 1 = false;

        constexpr Axis() = default;
        constexpr explicit Axis(Orientation o) : Vertical(o == Orientation::Vertical) {}

        constexpr i32 Main(Point32 p) const { return Vertical ? p.Y : p.X; }
        constexpr i32 Cross(Point32 p) const { return Vertical ? p.X : p.Y; }

        constexpr i32 MainStart(Rect32 r) const { return Vertical ? r.Top : r.Left; }
        constexpr i32 MainEnd(Rect32 r) const { return Vertical ? r.Bottom : r.Right; }
        constexpr i32 CrossStart(Rect32 r) const { return Vertical ? r.Left : r.Top; }
        constexpr i32 CrossEnd(Rect32 r) const { return Vertical ? r.Right : r.Bottom; }

        constexpr i32 MainSize(Size32 s) const { return Vertical ? s.Height : s.Width; }

        constexpr Transform32 MainTranslate(i16 v) const { return Vertical ? Transform32{ 0, v } : Transform32{ v, 0 }; }

        constexpr Rect32 ShiftMain(Rect32 r, i32 delta) const
        {
            if (Vertical)
            {
                r.Top += delta;
                r.Bottom += delta;
            }
            else
            {
                r.Left += delta;
                r.Right += delta;
            }
            return r;
        }
    };

    struct BarMetrics
    {
        Axis TabAxis;
        u8 Disabled : 1 = false;
        u8 ShowCoverStrip : 1 = false;

        Padding BarPad; // outer bar padding; Top is forwarded to the list inset
        Padding TabPad; // per-tab padding; squeezed only when a pinned Bar.Height can't seat it
        Padding ClosePad;
        Padding NewTabPad;
        Padding ThemeInsets; // unmodified theme insets, for the rail's own defaults

        u16 Gap = 0;
        u16 LabelGap = 0;
        u16 CornerRadius = 0;
        u16 MinTabWidth = 0;
        u16 MaxLabelWidth = 0;
        u16 TabContentMinHeight = 0;
        u16 TabHeight = 0; // TabContentMinHeight + TabPad; also the collapsed rail square
        u16 TabIconSize = 0;
        u16 CloseIconSize = 0;
        u16 NewTabIconSize = 0;

        // Vertical rail only.
        u16 RailWidth = 0; // animated
        u8 RenderCollapsed : 1 = false;
    };

    // The builder only reports; the bar decides which of these becomes a click.
    struct TabBuildResult
    {
        ElementID ID = 0;
        u8 Clicked : 1 = false;
        u8 RightClicked : 1 = false;
        u8 MiddleClicked : 1 = false;
        u8 CloseClicked : 1 = false;
        u8 DragStarted : 1 = false;
        u8 DragEnded : 1 = false;
    };

    BarMetrics ResolveBarMetrics(State* state, const Options& options);
    // Extra pinned height goes above the tabs; tab padding shrinks only to fit.
    void FitTabsToPinnedHeight(u16 barHeight, u16 contentMinHeight, Padding* barPad, Padding* tabPad);
    Color DefaultTabContentBackground();
    void RenderTabBackground(Element* element);
    // Both left open; the tab list, caller chrome and EndBar go inside the bar.
    Element& OpenBar(const Options& options, const BarMetrics& m);
    Element& OpenList(const BarMetrics& m);
    TabBuildResult BuildTab(const Options& options, const BarMetrics& m, const Item& item, bool isActive, bool isLifted, f32 opacity);
    // Horizontal: the list's last child, so it follows the tabs. Vertical: built after the list
    // closes, so it doesn't scroll with them.
    ElementResult BuildNewTabButton(const Options& options, const BarMetrics& m);
    // Vertical rail only; false until geometry settles, so the caller retries.
    bool RailScrollActiveIntoView(ElementID listID, ElementID activeTabID);

    struct DragMachine
    {
        ReorderCore::State Core = {};
        ElementID ElemID = 0;
        u8 Outside : 1 = false;
        u8 LeftBar : 1 = false; // Latched across cross-axis tear-out.
        i16 TabMainSize = 0;
        AnimFloat HideAnim = {}; // 0 in the bar, 1 fully torn out
    };

    // Root foreground draws above the bar/content after clipping. IDs survive pool relocation.
    Result::Data* StripDataOf(ElementID rootID);    void RenderCoverStrip(Element* element);
    // Squares off the two corners meeting the content so shoulders can flare from them.
    CornerRadius CoverStripCornerRadius(CornerRadius radius, Axis axis);

    struct State
    {
        DragMachine Drag;

        // Consume rail changes only after geometry settles.
        u32 RailActiveStableID;
        u8 RailActiveValid : 1;

        Orientation Orientation;

        // Retained across bar rebuilds; Animate self-seeds the initial target.
        AnimFloat CollapseAnim;
        // Closes the new-tab button up behind a torn-out tab, as the tabs after it do.
        AnimFloat NewTabOffsetAnim;

        // Previous-frame geometric hover includes child tabs; intent flips after c_hoverHoldMs.
        u8 BarWasMouseOver : 1;
        u8 HoverExpandActive : 1;
        f32 HoverHoldTimer;

        ContentTransition Content;

        // EndBar's one-frame seed avoids replaying accepted clicks or reversing declined ones.
        u32 ContentActiveStableID;
        u32 ContentSeededStableID;
        u8 ContentActiveValid : 1;

        // Frame-scoped (set by BeginBuild/BeginBar, read by BeginContent).
        ElementID _FrameRootElementID = 0;
        Options _FrameOptions = {};

        BarResult _BarResult = {};
        Item* _BarTabs = nullptr;
        const ElementID* _BarTabElements = nullptr;
        u32 _BarCount = 0;
        i32 _BarActiveIndex = -1;
        u8 _BarSnapFrame : 1;
        // Survives Core clearing on a no-op release.
        u8 _BarDragReleased : 1;

        // Retained for HitTestBar outside the build.
        ElementID BarElementID = 0;
        ElementID ListElementID = 0;
        // The group holding the new-tab button and its divider, while it sits in the list after
        // the tabs.
        ElementID NewTabElementID = 0;
    };
}
