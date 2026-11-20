#include "loopui/pch.h"
#include "loopui/ui/components/tabs/tabs.h"
#include "loopui/ui/components/tabs/tabs_internal.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/divider.h"
#include "loopui/ui/input/builtin_actions.h"
#include "loopui/runtime/runtime.h"

namespace UI::Tabs
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber(data.Count));
        Json::ObjectSet(arena, &value, S("activeIndex"), Json::MakeNumber(data.ActiveIndex));
        Json::ObjectSet(arena, &value, S("activeKey"), data.ActiveKey ? Json::MakeNumber(data.ActiveKey) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("collapsed"), Json::MakeBool(data.Collapsed));
        Json::ObjectSet(arena, &value, S("vertical"), Json::MakeBool(data.IsVertical));
        return value;
    }

    Json::Value TabResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("key"), data.Key ? Json::MakeNumber(data.Key) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("selected"), Json::MakeBool(data.Selected));
        Json::ObjectSet(arena, &value, S("closable"), Json::MakeBool(data.Closable));
        return value;
    }

    namespace
    {
        struct DragFrame
        {
            i32 DragIndex = -1;
            ReorderCore::Model Model = {};
            ReorderCore::Result Result = {};
        };

        bool PointerOutsideBar(const State* state, bool wasOutside, Point32 pointer)
        {
            Element* bar = GetElement(state->BarElementID);
            if (!bar) return false;

            Rect32 r = bar->Geometry.BorderRect;
            if (wasOutside)
            {
                const i32 margin = (i32)Sp(Theme::Spacing::S);
                r.Left += margin;
                r.Top += margin;
                r.Right -= margin;
                r.Bottom -= margin;
                if (r.Right <= r.Left || r.Bottom <= r.Top) return true;
            }
            return !PointInRect(TransformPoint(pointer, bar->Geometry.CumulativeScrollTransform), r);
        }

        ReorderCore::Input DragInput(State* state, Element* tab, Point32 pointer)
        {
            state->Drag.Outside = state->_FrameOptions._AllowTearOut && PointerOutsideBar(state, state->Drag.Outside, pointer);
            state->Drag.LeftBar |= state->Drag.Outside;

            const Axis axis(state->Orientation);
            const DragState engine = GetDragState(tab->ID);
            ReorderCore::Input input = {};
            input.Pointer = (f32)axis.Main(TransformPoint(pointer, tab->Geometry.CumulativeScrollTransform));
            input.Threshold = input.Hysteresis = (f32)Sp(Theme::Spacing::XS);
            input.ForceDrag = state->Drag.LeftBar || (state->_FrameOptions._AllowHostDrag && abs(axis.Cross(pointer) - axis.Cross(engine.PressPosition)) > input.Threshold);
            input.Cancel = engine.Cancelled;
            if (Element* container = VisualParentOf(tab))
            {
                input.MinOffset = (f32)(axis.MainStart(container->Geometry.ContentRect) - axis.MainStart(tab->Geometry.BorderRect));
                input.MaxOffset = (f32)(axis.MainEnd(container->Geometry.ContentRect) + axis.MainSize(container->Geometry.OverflowSize) - axis.MainEnd(tab->Geometry.BorderRect));
            }
            return input;
        }

        ReorderCore::Input SampleDragInput(State* state, DragFrame* frame, Element* tab)
        {
            const DragState drag = GetDragState(tab->ID);
            for (const DragSample* sample = drag.Samples; sample; sample = sample->Next)
            {
                ReorderCore::Input input = DragInput(state, tab, sample->Position);
                input.AllowDrop = false;
                ReorderCore::Update(&state->Drag.Core, frame->Model, input);
            }
            return DragInput(state, tab, drag.Position);
        }

        f32 DragUpdateTearOut(State* state, const Options& options)
        {
            DragMachine* drag = &state->Drag;
            drag->Outside = options._AllowTearOut && drag->Core.Active() && PointerOutsideBar(state, drag->Outside, GetDragState(drag->ElemID).Position);
            if (drag->Outside) drag->LeftBar = true;
            return Animate(&drag->HideAnim, drag->Outside ? 1.0f : 0.0f, Motion::State);
        }

        bool DragSync(State* state, Item* tabs, u32 count, DragFrame* frame, bool dragAllowed)
        {
            DragMachine* drag = &state->Drag;
            auto* items = count > 0 ? (ReorderCore::Item*)SArena_Alloc(GetArena(), sizeof(ReorderCore::Item) * count, alignof(ReorderCore::Item)) : nullptr;
            for (u32 i = 0; i < count; ++i) items[i] = { .Key = tabs[i].StableID };
            frame->Model = { items, count };

            const bool open = drag->Core.Active();
            const bool snap = ReorderCore::Sync(&drag->Core, frame->Model, dragAllowed);
            const DragState engine = GetDragState(drag->ElemID);
            if (open && (!engine.SourceID.IsValid() || engine.Cancelled)) ReorderCore::Cancel(&drag->Core);
            if (open && !drag->Core.Active())
            {
                CancelDrag(drag->ElemID);
                Runtime::RequestNextFrame(Runtime::FrameReason::Input);
            }
            if (!drag->Core.Arranged()) *drag = {};
            frame->DragIndex = (i32)ReorderCore::Find(frame->Model, drag->Core.SourceKey);
            return snap;
        }

        void DragBegin(State* state, DragFrame* frame, ElementID tabID, u32 index, u32 stableID)
        {
            state->Drag = {};
            Element* tab = GetElement(tabID);
            if (!tab) return;
            const Axis axis(state->Orientation);
            const DragState engine = GetDragState(tabID);
            if (!engine.SourceID.IsValid() || engine.Cancelled) return;
            const f32 origin = (f32)axis.Main(TransformPoint(engine.PressPosition, tab->Geometry.CumulativeScrollTransform));
            ReorderCore::Begin(&state->Drag.Core, frame->Model, stableID, origin);
            state->Drag.ElemID = tabID;
            state->Drag.TabMainSize = (i16)axis.MainSize(tab->Geometry.DesiredSize);
            frame->DragIndex = (i32)index;
        }

        void DragRelease(State* state, DragFrame* frame, ElementID tabID)
        {
            if (tabID != state->Drag.ElemID || !state->Drag.Core.Active()) return;
            if (!GetDragState(tabID).Released) return;
            // Suppress clicks now; commit release after all tab geometry is built.
            if (Element* tab = GetElement(tabID))
            {
                ReorderCore::Input input = SampleDragInput(state, frame, tab);
                input.AllowDrop = false;
                ReorderCore::Update(&state->Drag.Core, frame->Model, input);
            }
        }

        void DragUpdate(State* state, DragFrame* frame, const ElementID* tabElements, bool reorderAllowed)
        {
            if (!state->Drag.Core.Active() || frame->DragIndex < 0) return;
            Element* tab = GetElement(tabElements[frame->DragIndex]);
            if (!tab) return;

            const Axis axis(state->Orientation);
            auto* items = const_cast<ReorderCore::Item*>(frame->Model.Items);
            for (i64 i = 0; i < frame->Model.Count; ++i)
            {
                if (Element* item = GetElement(tabElements[i]))
                {
                    items[i].Start = (f32)axis.MainStart(item->Geometry.BorderRect);
                    items[i].Extent = (f32)(axis.MainEnd(item->Geometry.BorderRect) - axis.MainStart(item->Geometry.BorderRect));
                }
            }

            ReorderCore::Input input = SampleDragInput(state, frame, tab);
            input.AllowDrop = reorderAllowed && !state->Drag.Outside && !state->_FrameOptions._AllowHostDrag;
            input.Released = GetDragState(tab->ID).Released;
            frame->Result = ReorderCore::Update(&state->Drag.Core, frame->Model, input);
        }

        void DragCommit(State* state, DragFrame* frame, BarResult* result)
        {
            if (!state->Drag.ElemID.IsValid() || !GetDragState(state->Drag.ElemID).Released) return;
            state->_BarDragReleased = frame->Result.Dragging;
            const auto& move = frame->Result.Reorder;
            if (move.Valid)
            {
                result->TabsReordered = true;
                result->ReorderFromIndex = (i32)ReorderCore::Find(frame->Model, move.SourceKey);
                const i32 insertion = (i32)ReorderCore::Find(frame->Model, move.AnchorKey) + (move.After ? 1 : 0);
                result->ReorderToIndex = insertion > result->ReorderFromIndex ? insertion - 1 : insertion;
            }
            else
            {
                state->Drag = {};
                frame->DragIndex = -1;
            }
            Runtime::RequestNextFrame(Runtime::FrameReason::Input);
        }

        void DragAnimateTabs(State* state, const DragFrame& frame, const ElementID* tabElements, u32 count, u16 tabGap)
        {
            const Axis axis(state->Orientation);
            const DragMachine& drag = state->Drag;
            const bool arranged = drag.Core.Arranged() && !state->_FrameOptions._AllowHostDrag;
            auto* offsets = arranged && count > 0 ? (f32*)SArena_Alloc(GetArena(), sizeof(f32) * count, alignof(f32)) : nullptr;
            if (arranged) ReorderCore::Displacements(drag.Core, frame.Model, offsets);
            for (u32 i = 0; i < count; ++i)
            {
                Element* tab = GetElement(tabElements[i]);
                if (!tab) continue;
                auto* anim = &tab->DataAs<TabResult>();
                f32 offset = arranged ? offsets[i] : 0;
                if (arranged && drag.Outside && (i32)i > frame.DragIndex) offset = -(f32)(drag.TabMainSize + tabGap);
                const bool source = arranged && (i32)i == frame.DragIndex;
                const f32 animated = Animate(&anim->OffsetAnim, offset, source ? 0.0f : Motion::State);
                tab->VisualTransform = axis.MainTranslate((i16)animated);
            }
        }

        // The new-tab group trails the last tab, so it closes up with the tabs behind a torn-out one.
        void DragAnimateNewTab(State* state, const DragFrame& frame, Element* group, u16 tabGap, bool snap)
        {
            const DragMachine& drag = state->Drag;
            const bool closing = drag.Core.Arranged() && !state->_FrameOptions._AllowHostDrag && drag.Outside && frame.DragIndex >= 0;
            if (snap) Snap(&state->NewTabOffsetAnim, 0.0f);
            const f32 animated = Animate(&state->NewTabOffsetAnim, closing ? -(f32)(drag.TabMainSize + tabGap) : 0.0f, Motion::State);
            group->VisualTransform = Axis(state->Orientation).MainTranslate((i16)animated);
        }

        void DragSnapTabs(const ElementID* tabElements, u32 count)
        {
            for (u32 i = 0; i < count; ++i)
            {
                if (Element* tab = GetElement(tabElements[i]))
                {
                    Snap(&tab->DataAs<TabResult>().OffsetAnim, 0.0f);
                    tab->State.HotT = tab->State.ActiveT = 0.0f;
                }
            }
        }

        bool PointHitsElement(Element* element, Point32 point)
        {
            if (!element) return false;
            Point32 local = TransformPoint(point, element->Geometry.CumulativeScrollTransform);
            return PointInRect(local, element->Geometry.BorderRect) && PointInRect(local, element->Geometry.ClipRect);
        }

        constexpr i32 PreviousTabIndex(u32 count, i32 activeIndex, bool wrap)
        {
            if (count == 0) return -1;
            const i32 last = (i32)count - 1;
            if (activeIndex < 0) return last;
            if (activeIndex == 0) return wrap ? last : 0;
            if (activeIndex > last) return last;
            return activeIndex - 1;
        }

        constexpr i32 NextTabIndex(u32 count, i32 activeIndex, bool wrap)
        {
            if (count == 0) return -1;
            const i32 last = (i32)count - 1;
            if (activeIndex < 0) return 0;
            if (activeIndex < last) return activeIndex + 1;
            return wrap ? 0 : last;
        }

        constexpr i32 NumberedTabIndex(u32 count, u32 number)
        {
            if (count == 0 || number == 0 || number > 9) return -1;
            const i32 target = number == 9 ? (i32)count - 1 : (i32)number - 1;
            return target < (i32)count ? target : -1;
        }

        static_assert(PreviousTabIndex(3, 0, true) == 2);
        static_assert(PreviousTabIndex(3, 0, false) == 0);
        static_assert(NextTabIndex(3, 2, true) == 0);
        static_assert(NextTabIndex(3, 2, false) == 2);
        static_assert(NumberedTabIndex(7, 8) == -1);
        static_assert(NumberedTabIndex(3, 9) == 2);

        constexpr u32 c_selectTabCount = (u32)(sizeof(Input::Builtins::Handles::SelectTab) / sizeof(Input::Builtins::Handles::SelectTab[0]));

        bool IsTabAction(Input::ActionHandle action)
        {
            const Input::Builtins::Handles& actions = Input::Builtins::Get();
            if (action == actions.NewTab || action == actions.CloseTab || action == actions.NextTab || action == actions.PreviousTab)
            {
                return true;
            }
            for (u32 i = 0; i < c_selectTabCount; i++)
            {
                if (action == actions.SelectTab[i]) return true;
            }
            return false;
        }

        bool ConsumeTabAction(Input::ActionHandle action)
        {
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind != EventKind::Action || evt->Action != action) continue;
                ConsumeEvent(evt);
                return true;
            }
            return false;
        }

        bool IsTabRoot(const Element* element)
        {
            return element && element->Is<Result>();
        }

        bool OwnsTabHotKeys(Element* root)
        {
            if (!root || !IsInActiveKeyboardNavRoot(root)) return false;

            const KeyboardFocusInfo focus = GetKeyboardFocus();
            Element* target = GetElement(focus.TargetID);
            if (!target) return true;

            for (Element* element = target; element; element = LogicalParentOf(element))
            {
                if (!IsTabRoot(element)) continue;
                return element->ID == root->ID;
            }
            // Focus can sit in sibling chrome within the same nav root; fall back to
            // build order when no nested tab set owns it.
            return true;
        }

        void ProcessTabHotKeys(State* state, const Options& options, BarResult* result)
        {
            if (!options.HotKeys._Enabled || options.Behavior.Disabled.Or(false) || state->Drag.Core.Active())
            {
                return;
            }

            if (!OwnsTabHotKeys(GetElement(state->_FrameRootElementID))) return;

            const Input::Builtins::Handles& actions = Input::Builtins::Get();

            if (options._ShowNewTabButton && ConsumeTabAction(actions.NewTab))
            {
                result->NewTabClicked = true;
            }

            const u32 count = state->_BarCount;
            const i32 activeIndex = state->_BarActiveIndex;
            if (count == 0) return;

            const i32 selected = ConsumeHotkeys(count, activeIndex, options.HotKeys);
            if (selected >= 0 && result->ClickedIndex < 0) result->ClickedIndex = selected;

            if (options._ShowCloseButtons && activeIndex >= 0 && activeIndex < (i32)count && state->_BarTabs && state->_BarTabs[activeIndex].Closable && ConsumeTabAction(actions.CloseTab) && result->ClosedIndex < 0)
            {
                result->ClosedIndex = activeIndex;
            }
        }

        // Reads the last completed layout pass, so callers get the same one-frame-old
        // rects the framework itself lays out against.
        void ResolveBarGeometry(State* state, BarResult* result)
        {
            result->Geometry.BarID = state->BarElementID;
            result->Geometry.ListID = state->ListElementID;

            if (Element* bar = GetElement(state->BarElementID)) result->Geometry.Bar = bar->Geometry.BorderRect;

            Element* list = GetElement(state->ListElementID);
            if (!list) return;
            result->Geometry.List = list->Geometry.BorderRect;

            const Axis axis(state->Orientation);
            i32 end = axis.MainStart(result->Geometry.List);
            for (Element* tab = FirstChildOf(list); tab; tab = NextSiblingOf(tab))
            {
                end = max(end, axis.MainEnd(tab->Geometry.BorderRect));
            }
            // Horizontal tabs shrink and clip rather than scroll.
            result->Geometry.TabsEnd = min(end, axis.MainEnd(result->Geometry.List));
        }

        void ResolveBarDrag(State* state, BarResult* result)
        {
            const ElementID* tabElements = state->_BarTabElements;
            Item* tabs = state->_BarTabs;
            const u32 count = state->_BarCount;
            if (!tabElements || !tabs || count == 0) return;

            if (state->Drag.Core.Phase != ReorderCore::Phase::Dragging && !state->_BarDragReleased) return;

            const DragState drag = GetDragState();
            if (!drag.SourceID.IsValid() || drag.Cancelled) return;

            for (u32 i = 0; i < count; i++)
            {
                const ElementID tabID = tabElements[i];
                if (tabID == 0 || drag.SourceID != tabID) continue;

                if (drag.DragID.IsValid())
                {
                    result->Drag.Active = true;
                    result->Drag.OutsideBar = state->Drag.Outside;
                    result->Drag.StableID = tabs[i].StableID;
                    return;
                }
                if (drag.Released)
                {
                    // Caller chrome beside the tabs still belongs to this bar.
                    result->Drag.StableID = tabs[i].StableID;
                    result->Drag.EndedOutside = !PointHitsElement(GetElement(state->BarElementID), drag.Position);
                    return;
                }
            }
        }

        i32 FindTabIndexByStableID(Item* tabs, u32 count, u32 stableID)
        {
            if (!stableID) return -1;
            for (u32 i = 0; i < count; ++i) if (tabs[i].StableID == stableID) return (i32)i;
            return -1;
        }

        // Seed before BeginContent; accepted clicks must not replay, declined clicks must not reverse.
        void SeedContentTransition(State* state, const Options& options, i32 clickedIndex)
        {
            const u32 seeded = state->ContentSeededStableID;
            state->ContentSeededStableID = 0;

            Item* tabs = state->_BarTabs;
            const u32 count = state->_BarCount;
            const i32 activeIndex = state->_BarActiveIndex;
            if (!options._AnimateTransitions || state->_BarSnapFrame || !tabs || count == 0) return;

            if (activeIndex >= 0 && (u32)activeIndex < count)
            {
                const u32 activeStableID = tabs[activeIndex].StableID;
                if (state->ContentActiveValid && activeStableID != state->ContentActiveStableID && activeStableID != seeded)
                {
                    const i32 from = FindTabIndexByStableID(tabs, count, state->ContentActiveStableID);
                    SeedTransition(&state->Content, (from < 0 || activeIndex > from) ? 1 : -1, state->Orientation);
                }
                state->ContentActiveStableID = activeStableID;
                state->ContentActiveValid = 1;
            }

            if (clickedIndex >= 0 && (u32)clickedIndex < count && clickedIndex != activeIndex)
            {
                SeedTransition(&state->Content, clickedIndex > activeIndex ? 1 : -1, state->Orientation);
                state->ContentSeededStableID = tabs[clickedIndex].StableID;
            }
        }

    } // namespace

    void SeedTransition(ContentTransition* transition, i32 direction, Orientation orientation)
    {
        if (!transition || direction == 0) return;
        transition->_Vertical = (orientation == Orientation::Vertical);

        const f32 distance = (f32)((direction > 0 ? 1 : -1) * (i32)Theme::Sp(Theme::Spacing::M));
        AnimateFrom(&transition->Slide, distance, 0.0f, Motion::Enter);
        AnimateFrom(&transition->Fade, 0.0f, 1.0f, Motion::Enter);
    }

    Element& BeginTransition(ContentTransition* transition, const SChar* id, const ElementOptions& options)
    {
        Element& container = BeginContainer(id, options);
        if (!transition) return container;

        const f32 offset = Animate(&transition->Slide, 0.0f, Motion::Enter);
        const f32 fade = Animate(&transition->Fade, 1.0f, Motion::Enter);

        ElementOptions wrapperOpts = ElementOptions{}.Width(SizeFill()).Height(SizeFill()).Opacity(fade);
        wrapperOpts.Layout.Direction = options.Layout.Direction;
        wrapperOpts.Layout.RowGap = options.Layout.RowGap;
        wrapperOpts.Layout.ColumnGap = options.Layout.ColumnGap;
        wrapperOpts.Layout.JustifyContent = options.Layout.JustifyContent;
        wrapperOpts.Layout.AlignItems = options.Layout.AlignItems;
        wrapperOpts.Layout.AlignContent = options.Layout.AlignContent;
        wrapperOpts.Layout.Wrap = options.Layout.Wrap;
        wrapperOpts.Layout.Reverse = options.Layout.Reverse;

        Element& wrapper = BeginContainer(S("__tabs_transition"), wrapperOpts);
        wrapper.VisualTransform = transition->_Vertical ? Transform32{ 0, (i32)offset } : Transform32{ (i32)offset, 0 };

        transition->_WrapperOpen = 1;
        return container;
    }

    ElementResult EndTransition(ContentTransition* transition)
    {
        if (transition && transition->_WrapperOpen)
        {
            transition->_WrapperOpen = 0;
            EndContainer(); // close __tabs_transition
        }
        return EndContainer();
    }

    i32 ConsumeHotkeys(u32 count, i32 activeIndex, HotKeys hotkeys)
    {
        if (count == 0 || !hotkeys._Enabled) return -1;

        const Input::Builtins::Handles& actions = Input::Builtins::Get();

        if (ConsumeTabAction(actions.PreviousTab)) return PreviousTabIndex(count, activeIndex, hotkeys._Wrap);
        if (ConsumeTabAction(actions.NextTab)) return NextTabIndex(count, activeIndex, hotkeys._Wrap);

        for (u32 number = 1; number <= c_selectTabCount; number++)
        {
            const i32 target = NumberedTabIndex(count, number);
            if (target < 0) continue;
            if (ConsumeTabAction(actions.SelectTab[number - 1])) return target;
        }
        return -1;
    }

    State* MakeState(SArena* arena)
    {
        return SArena_PushAndZeroStruct(arena, State);
    }

    Element& BeginBuild(const SChar* id, State* state, const Options& options)
    {
        state->_FrameOptions = options;

        const bool isVertical = (options._Orientation == Orientation::Vertical);
        state->Orientation = options._Orientation;

        ElementOptions rootOpts = {};
        rootOpts.Layout = options.Layout;
        rootOpts.Layout.Width = options.Layout.Width.Or(SizeFill());
        rootOpts.Layout.Height = options.Layout.Height.Or(SizeFill());
        rootOpts.Layout.Direction = isVertical ? FlexDirection::Row : FlexDirection::Column;
        rootOpts.Style.RenderForeground = options._ShowCoverStrip ? RenderCoverStrip : nullptr;
        Element& root = BeginContainer<Result>(id, rootOpts);
        auto& data = root.DataAs<Result>();
        data = {};
        data.ShowCoverStrip = options._ShowCoverStrip;
        data.IsVertical = isVertical;
        data.Collapsed = options._Collapsed;
        data.ActiveBorderColor = options.Tab.ActiveBorderColor;
        state->_FrameRootElementID = root.ID;
        return root;
    }

    Element& BeginBar(State* state, Item* tabs, u32 count, i32 activeIndex)
    {
        const Options& options = state->_FrameOptions;
        BarResult result = {};

        DragFrame frame = {};
        state->_BarDragReleased = 0;

        const bool enabled = !options.Behavior.Disabled.Or(false);
        const bool reorderAllowed = enabled && options._AllowReorder;
        const bool dragAllowed = enabled && (options._AllowReorder || options._AllowTearOut || options._AllowHostDrag);
        const bool snapFrameActive = DragSync(state, tabs, count, &frame, dragAllowed);

        const BarMetrics m = ResolveBarMetrics(state, options);

        auto& rootData = GetElement(state->_FrameRootElementID)->DataAs<Result>();
        rootData.Count = count;
        rootData.ActiveIndex = activeIndex;
        rootData.ActiveKey = activeIndex >= 0 && (u32)activeIndex < count ? tabs[activeIndex].StableID : 0;
        Result::Data* stripRD = m.ShowCoverStrip ? &rootData : nullptr;

        Element& barElement = OpenBar(options, m);
        const ElementID barID = barElement.ID;
        state->BarElementID = barID;
        if (stripRD) stripRD->BarElementID = barID;

        // BuildTab needs the fade before the final drag geometry pass.
        const f32 hideT = DragUpdateTearOut(state, options);

        const ElementID listID = OpenList(m).ID;
        state->ListElementID = listID;

        SArena* frameArena = GetArena();
        ElementID* tabElements = count > 0 ? (ElementID*)SArena_Alloc(frameArena, sizeof(ElementID) * count, alignof(ElementID)) : nullptr;
        for (u32 i = 0; i < count; i++) tabElements[i] = 0;

        for (u32 index = 0; index < count; index++)
        {
            const bool isActiveTab = (activeIndex == (i32)index);
            // Host dragging lifts the caller's surface, not the tab.
            const bool isLifted = (frame.DragIndex == (i32)index) && state->Drag.Core.Arranged() && !options._AllowHostDrag;

            TabBuildResult tab = BuildTab(options, m, tabs[index], isActiveTab, isLifted, isLifted ? 1.0f - hideT : 1.0f);
            tabElements[index] = tab.ID;

            // Invisible tabs must not leave a notch in the strip.
            if (stripRD && isLifted && !isActiveTab && hideT < 1.0f) stripRD->LiftedTabElementID = tab.ID;

            if (tabs[index].Closable && (tab.CloseClicked || (tab.MiddleClicked && options._CloseOnMiddleClick)))
            {
                result.ClosedIndex = (i32)index;
                CancelDrag(state->Drag.ElemID);
                state->Drag = {};
                frame.DragIndex = -1;
            }

            if (dragAllowed)
            {
                if (tab.DragStarted) DragBegin(state, &frame, tab.ID, index, tabs[index].StableID);
                if (tab.DragEnded) DragRelease(state, &frame, tab.ID);
            }

            const bool suppressClick = tab.DragEnded && state->Drag.Core.Phase == ReorderCore::Phase::Dragging;
            if (tab.Clicked && !suppressClick) result.ClickedIndex = (i32)index;
            if (tab.RightClicked) result.RightClickedIndex = (i32)index;
        }

        const ElementID activeTabID = (activeIndex >= 0 && (u32)activeIndex < count) ? tabElements[activeIndex] : 0;
        if (stripRD)
        {
            if (Element* activeEl = GetElement(activeTabID))
            {
                stripRD->ActiveTabElementID = activeTabID;
                stripRD->ActiveBgColor = activeEl->Style.BackgroundColor;
                stripRD->ActiveCornerRadius = activeEl->Style.BorderRadius;
                if (frame.DragIndex == activeIndex) stripRD->HideT = hideT;
            }
        }

        if (dragAllowed)
        {
            DragUpdate(state, &frame, tabElements, reorderAllowed);
        }

        DragCommit(state, &frame, &result);

        if (snapFrameActive) DragSnapTabs(tabElements, count);

        if (state->Drag.Core.Arranged() && !options._AllowHostDrag)
        {
            for (u32 i = 0; i < count; i++)
            {
                if (Element* tab = GetElement(tabElements[i]))
                {
                    tab->Behavior.SuppressHoverOverlay = true;
                    tab->Behavior.SuppressPressedOverlay = true;
                }
            }
        }

        DragAnimateTabs(state, frame, tabElements, count, m.Gap);

        Element* bar = GetElement(barID);
        if (activeTabID != 0 && bar && bar->State.KeyboardFocusTargetState == KeyboardFocusState::None)
        {
            bar->State.KeyboardFocusTargetID = activeTabID;
            bar->State.KeyboardFocusTargetState = KeyboardFocusState::Hot;
            bar->State.KeyboardFocusInitialized = true;
        }

        // The rail needs settled geometry to scroll, so a change is only consumed once it
        // could be acted on — otherwise the first frame, where ContentRect is still zero,
        // swallows the trigger and an initially out-of-view tab never scrolls in.
        if (activeTabID != 0)
        {
            const u32 activeStableID = tabs[activeIndex].StableID;
            const bool changed = !state->RailActiveValid || activeStableID != state->RailActiveStableID;
            bool consumed = true;

            if (m.TabAxis.Vertical && changed)
            {
                consumed = RailScrollActiveIntoView(listID, activeTabID);
            }

            if (consumed)
            {
                state->RailActiveStableID = activeStableID;
                state->RailActiveValid = 1;
            }
        }

        // A horizontal bar's button follows its last tab inside the list. A rail's is a sibling of
        // the list, so it doesn't move with the scroll extent. Grouped with its divider so the two
        // move, measure and hit-test as one.
        const bool newTabTrails = options._ShowNewTabButton && !m.TabAxis.Vertical;
        ElementResult newTab = {};
        state->NewTabElementID = ElementID{};
        if (newTabTrails)
        {
            BeginContainer(S("__tabs_newtab_group"), ElementOptions{}
                                                         .Width(SizeFit())
                                                         .Height(SizeFit())
                                                         .FlexDirection(FlexDirection::Row)
                                                         .AlignItems(AlignItems::Center)
                                                         .AlignSelf(AlignSelf::Center)
                                                         .Gap(m.Gap)
                                                         .FlexShrink(0));
            // Beside an active last tab, whose background already divides the two, it is left out
            // entirely so the button sits at the ordinary tab gap.
            const bool lastActive = count == 0 || activeIndex == (i32)count - 1;
            if (options._ShowNewTabDivider && !lastActive)
            {
                // Centred between the last tab's trailing glyph (its close button's, else where
                // its padding starts) and the button's glyph, the nearer side taking up the
                // difference as margin.
                const u16 tabMargin = options.Tab.Margin.Or(Margin{}).Right;
                u16 tabInset = (u16)((tabMargin == MarginAuto ? 0 : tabMargin) + m.TabPad.Right);
                if (options._ShowCloseButtons && tabs[count - 1].Closable) tabInset = (u16)(tabInset + c_controlBorderWidth + m.ClosePad.Right);
                const u16 glyphInset = (u16)(c_controlBorderWidth + m.NewTabPad.Left);
                const Margin centring(0, tabInset > glyphInset ? (u16)(tabInset - glyphInset) : (u16)0, 0, glyphInset > tabInset ? (u16)(glyphInset - tabInset) : (u16)0);
                Divider(S("__tabs_newtab_divider"), DividerOptions{}
                                                        .Vertical()
                                                        .Height(SizePixels(m.TabContentMinHeight))
                                                        .Margin(centring));
            }
            newTab = BuildNewTabButton(options, m);
            ElementResult group = EndContainer();
            if (group.Box)
            {
                DragAnimateNewTab(state, frame, group.Box, m.Gap, snapFrameActive);
                state->NewTabElementID = group.Box->ID;
            }
        }
        EndContainer(); // close __tabs_scroll
        if (options._ShowNewTabButton && m.TabAxis.Vertical) newTab = BuildNewTabButton(options, m);
        if (newTab.Activated()) result.NewTabClicked = true;

        state->_BarResult = result;
        state->_BarTabs = tabs;
        state->_BarTabElements = tabElements;
        state->_BarCount = count;
        state->_BarActiveIndex = activeIndex;
        state->_BarSnapFrame = snapFrameActive ? 1 : 0;

        return *GetElement(barID);
    }

    BarResult EndBar(State* state)
    {
        const Options& options = state->_FrameOptions;
        const bool isVertical = (options._Orientation == Orientation::Vertical);
        BarResult result = state->_BarResult;

        // MouseOver, not IsHot: IsHot is exclusive to the deepest hot element, so a child
        // tab claiming it would read as the cursor leaving the bar. The resulting 1-frame
        // lag is absorbed by the width animation.
        ElementResult barResult = EndContainer(); // close bar
        state->BarWasMouseOver = (isVertical && barResult.MouseOver()) ? 1 : 0;
        if (options._BarRightClickable) result.BarRightClicked = barResult.MouseClicked(MouseButton::Right);

        ProcessTabHotKeys(state, options, &result);

        ResolveBarGeometry(state, &result);
        ResolveBarDrag(state, &result);
        SeedContentTransition(state, options, result.ClickedIndex);

        state->_BarResult = {};
        state->_BarTabs = nullptr;
        state->_BarTabElements = nullptr;
        state->_BarCount = 0;
        state->_BarActiveIndex = -1;

        return result;
    }

    HitTestResult HitTestBar(State* state, Point32 point)
    {
        HitTestResult result = {};
        if (!state) return result;

        i32 index = 0;
        for (Element* tab = FirstChildOf(GetElement(state->ListElementID)); tab; tab = NextSiblingOf(tab))
        {
            // The new-tab button and its divider trailing the tabs count as bar.
            if (tab->ID == state->NewTabElementID) continue;
            if (PointHitsElement(tab, point)) result.Index = index;
            index++;
        }
        if (result.Index < 0) result.OnBar = PointHitsElement(GetElement(state->BarElementID), point);
        return result;
    }

    bool HasReservedHotkeyEvent()
    {
        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            if (evt->Kind == EventKind::Action && IsTabAction(evt->Action)) return true;
        }
        return false;
    }

    Result EndBuild(State* state)
    {
        S_FAIL_IF(!state);
        S_FAIL_IF(!state->_FrameRootElementID.IsValid());

        // Consumed so an unbalanced EndBuild trips the guard above rather than popping a
        // foreign container.
        state->_FrameRootElementID = 0;

        return MakeResult<Result>(EndContainer());
    }

    Element& BeginContent(State* state, const SChar* id, const ElementOptions& options)
    {
        // Size-scaled like the bar's, so the active tab still merges into the content edge
        // at every component size.
        u16 ecr = ControlCornerRadius(EffectiveComponentSize(state->_FrameOptions._Size));

        ElementOptions opts = options;
        opts.Layout.Width = options.Layout.Width.Or(SizeFill());
        opts.Layout.Height = options.Layout.Height.Or(SizeFill());
        opts.Layout.Border = options.Layout.Border.Or(Border{ 1 });
        opts.Layout.Overflow = options.Layout.Overflow.Or(Overflow::Hidden);
        // Defaulted from Options::Content, which the bar read to place its first tab, so
        // the two cannot disagree.
        opts.Layout.Margin = options.Layout.Margin.Or(state->_FrameOptions.Content.Margin.Or(Margin{}));
        opts.Style.BackgroundColor = options.Style.BackgroundColor.Or(DefaultTabContentBackground());
        opts.Style.BorderRadius = options.Style.BorderRadius.Or(state->_FrameOptions.Content.BorderRadius.Or(BorderRadius(ecr)));
        opts.Style.BorderColor = options.Style.BorderColor.Or(Chrome::EdgeColor(Chrome::Edge::Quiet));

        if (state->_FrameOptions._AnimateTransitions)
        {
            return BeginTransition(&state->Content, id, opts);
        }
        return BeginContainer(id, opts);
    }

    ElementResult EndContent(State* state) { return EndTransition(&state->Content); }
}
