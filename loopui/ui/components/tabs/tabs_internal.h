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

        Padding BarPad;
        Padding TabPad;
        Padding ClosePad;
        Padding NewTabPad;
        Padding ThemeInsets;

        u16 Gap = 0;
        u16 LabelGap = 0;
        u16 BorderRadius = 0;
        u16 MinTabWidth = 0;
        u16 ShrinkTabWidth = 0;
        u16 MaxLabelWidth = 0;
        u16 TabContentMinHeight = 0;
        u16 TabHeight = 0;
        u16 TabIconSize = 0;
        u16 CloseIconSize = 0;
        u16 NewTabIconSize = 0;

        u16 RailWidth = 0;
        u8 RenderCollapsed : 1 = false;
    };

    struct TabBuildResult
    {
        ElementID ID = 0;
        u8 Clicked : 1 = false;
        u8 RightClicked : 1 = false;
        u8 MiddleClicked : 1 = false;
        u8 CloseClicked : 1 = false;
        u8 RemoveKey : 1 = false;
        u8 DragStarted : 1 = false;
        u8 DragEnded : 1 = false;
        u8 Fresh : 1 = false;
    };

    BarMetrics ResolveBarMetrics(State* state, const Options& options);
    void FitTabsToPinnedHeight(u16 barHeight, u16 contentMinHeight, Padding* barPad, Padding* tabPad);
    Color DefaultTabContentBackground();
    void RenderTabBackground(Element* element);
    Element& OpenBar(const Options& options, const BarMetrics& m);
    Element& OpenList(const BarMetrics& m);
    TabBuildResult BuildTab(const Options& options, const BarMetrics& m, const Item& item, bool isActive, bool isTabStop, bool isLifted, f32 opacity);
    ElementResult BuildNewTabButton(const Options& options, const BarMetrics& m);
    bool ScrollTabIntoView(ElementID listID, ElementID tabID, Axis axis);

    struct DragMachine
    {
        ReorderCore::State Core = {};
        ElementID ElemID = 0;
        u8 Outside : 1 = false;
        i16 TabMainSize = 0;
        AnimFloat HideAnim = {};
    };

    void RenderCoverStrip(Element* element);
    BorderRadius CoverStripCornerRadius(BorderRadius radius, Axis axis);

    struct State
    {
        DragMachine Drag;

        u32 RevealedActiveStableID;
        u8 RevealedActiveValid : 1;
        ElementID RevealedFocusID;

        Orientation Orientation;

        AnimFloat CollapseAnim;
        AnimFloat NewTabOffsetAnim;

        u8 BarWasMouseOver : 1;
        u8 HoverExpandActive : 1;
        u64 HoverChangeSinceUs;

        ContentTransition Content;

        u32 ContentActiveStableID;
        u32 ContentSeededStableID;
        u8 ContentActiveValid : 1;

        ElementID _FrameRootElementID = 0;
        Options _FrameOptions = {};

        BarResult _BarResult = {};
        Item* _BarTabs = nullptr;
        const ElementID* _BarTabElements = nullptr;
        u32 _BarCount = 0;
        i32 _BarActiveIndex = -1;
        u8 _BarSnapFrame : 1;
        u8 _BarDragReleased : 1;

        ElementID BarElementID = 0;
        ElementID ListElementID = 0;
        ElementID NewTabElementID = 0;
    };
}
