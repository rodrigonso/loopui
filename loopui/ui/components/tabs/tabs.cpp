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
        constexpr u16 c_dragScrollSpeedDesign = 600;

        Axis AxisOf(const State* state) { return Axis(state->_FrameOptions._Orientation); }

        struct DragFrame
        {
            i32 DragIndex = -1;
            ReorderCore::Item* Items = nullptr;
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

        ReorderCore::Input DragInput(const State* state, Element* tab, Point32 pointer)
        {
            const Axis axis = AxisOf(state);
            const DragState engine = GetDragState(tab->ID);
            const bool outside = state->_FrameOptions._AllowTearOut && PointerOutsideBar(state, state->Drag.Outside, pointer);
            ReorderCore::Input input = {};
            input.Pointer = (f32)axis.Main(TransformPoint(pointer, tab->Geometry.CumulativeScrollTransform));
            input.Threshold = input.Hysteresis = (f32)Sp(Theme::Spacing::XS);
            input.ForceDrag = outside;
            input.Cancel = engine.Cancelled;
            if (Element* container = VisualParentOf(tab))
            {
                const i32 scrolled = container->Internal.Scrollable ? axis.Main({ container->Scroll.Transform.TranslateX, container->Scroll.Transform.TranslateY }) : 0;
                input.MinOffset = (f32)(axis.MainStart(container->Geometry.ContentRect) + scrolled - axis.MainStart(tab->Geometry.BorderRect));
                input.MaxOffset = (f32)(axis.MainEnd(container->Geometry.ContentRect) + scrolled - axis.MainEnd(tab->Geometry.BorderRect));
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
            return Animate(&drag->HideAnim, drag->Outside ? 1.0f : 0.0f, Motion::State);
        }

        bool DragSync(State* state, Item* tabs, u32 count, DragFrame* frame, bool dragAllowed)
        {
            DragMachine* drag = &state->Drag;
            auto* items = count > 0 ? (ReorderCore::Item*)SArena_Alloc(GetArena(), sizeof(ReorderCore::Item) * count, alignof(ReorderCore::Item)) : nullptr;
            for (u32 i = 0; i < count; ++i) items[i] = { .Key = tabs[i].StableID };
            frame->Items = items;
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
            const Axis axis = AxisOf(state);
            const DragState engine = GetDragState(tabID);
            if (!engine.SourceID.IsValid() || engine.Cancelled) return;
            const f32 origin = (f32)axis.Main(TransformPoint(engine.PressPosition, tab->Geometry.CumulativeScrollTransform));
            ReorderCore::Begin(&state->Drag.Core, frame->Model, stableID, origin);
            state->Drag.ElemID = tabID;
            state->Drag.TabMainSize = (i16)axis.MainSize(tab->Geometry.DesiredSize);
            frame->DragIndex = (i32)index;
        }

        void DragUpdate(State* state, DragFrame* frame, const ElementID* tabElements, bool reorderAllowed)
        {
            if (!state->Drag.Core.Active() || frame->DragIndex < 0) return;
            Element* tab = GetElement(tabElements[frame->DragIndex]);
            if (!tab) return;

            const Axis axis = AxisOf(state);
            for (i64 i = 0; i < frame->Model.Count; ++i)
            {
                if (Element* item = GetElement(tabElements[i]))
                {
                    frame->Items[i].Start = (f32)axis.MainStart(item->Geometry.BorderRect);
                    frame->Items[i].Extent = (f32)(axis.MainEnd(item->Geometry.BorderRect) - axis.MainStart(item->Geometry.BorderRect));
                }
            }

            ReorderCore::Input input = SampleDragInput(state, frame, tab);
            input.AllowDrop = reorderAllowed && !state->Drag.Outside;
            input.Released = GetDragState(tab->ID).Released;
            frame->Result = ReorderCore::Update(&state->Drag.Core, frame->Model, input);
        }

        void DragAutoScroll(const State* state, ElementID listID, Axis axis, u16 edge)
        {
            if (state->Drag.Core.Phase != ReorderCore::Phase::Dragging || state->Drag.Outside || edge == 0) return;
            const DragState drag = GetDragState(state->Drag.ElemID);
            Element* list = GetElement(listID);
            if (!list || !list->Internal.Scrollable || drag.Released) return;

            const i32 shift = axis.Main({ list->Geometry.CumulativeScrollTransform.TranslateX, list->Geometry.CumulativeScrollTransform.TranslateY });
            const i32 start = axis.MainStart(list->Geometry.ContentRect) - shift;
            const i32 end = axis.MainEnd(list->Geometry.ContentRect) - shift;
            const i32 pointer = axis.Main(drag.Position);
            i32 depth = 0;
            if (pointer < start + edge) depth = -min((i32)edge, start + edge - pointer);
            else if (pointer > end - edge) depth = min((i32)edge, pointer - (end - edge));
            if (depth == 0) return;

            const f32 speed = (f32)Sp(c_dragScrollSpeedDesign) * (f32)depth / (f32)edge;
            const f32 step = speed * Runtime::GetFrameDeltaMs() / 1000.0f;
            const f32 scrolled = axis.Vertical ? list->Scroll.TargetY : list->Scroll.TargetX;
            const i32 target = (i32)(scrolled + (step > 0.0f ? max(step, 1.0f) : min(step, -1.0f)));
            ScrollTo(listID, axis.Vertical ? Transform32{ 0, target } : Transform32{ target, 0 });
            Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
        }

        void DragCommit(State* state, DragFrame* frame, BarResult* result)
        {
            if (!state->Drag.ElemID.IsValid() || !GetDragState(state->Drag.ElemID).Released) return;
            if (frame->Result.Dragging && frame->DragIndex >= 0) state->_BarDragKey = (u32)frame->Model.Items[frame->DragIndex].Key;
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
            const Axis axis = AxisOf(state);
            const DragMachine& drag = state->Drag;
            const bool arranged = drag.Core.Arranged();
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
                if (arranged) tab->Behavior.SuppressHoverOverlay = tab->Behavior.SuppressPressedOverlay = true;
            }
        }

        void DragAnimateNewTab(State* state, const DragFrame& frame, Element* group, u16 tabGap, bool snap)
        {
            const DragMachine& drag = state->Drag;
            const bool closing = drag.Core.Arranged() && drag.Outside && frame.DragIndex >= 0;
            if (snap) Snap(&state->NewTabOffsetAnim, 0.0f);
            const f32 animated = Animate(&state->NewTabOffsetAnim, closing ? -(f32)(drag.TabMainSize + tabGap) : 0.0f, Motion::State);
            group->VisualTransform = AxisOf(state).MainTranslate((i16)animated);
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

        void ResolveBarGeometry(State* state, BarResult* result)
        {
            result->Geometry.BarID = state->BarElementID;
            result->Geometry.ListID = state->ListElementID;

            if (Element* bar = GetElement(state->BarElementID)) result->Geometry.Bar = bar->Geometry.BorderRect;

            Element* list = GetElement(state->ListElementID);
            if (!list) return;
            result->Geometry.List = list->Geometry.BorderRect;

            const Axis axis = AxisOf(state);
            i32 end = axis.MainStart(result->Geometry.List);
            for (Element* tab = FirstChildOf(list); tab; tab = NextSiblingOf(tab))
            {
                end = max(end, axis.MainEnd(tab->Geometry.BorderRect));
            }
            end = min(end, axis.MainEnd(result->Geometry.List));
            if (Element* newTab = GetElement(state->NewTabElementID)) end = max(end, axis.MainEnd(newTab->Geometry.BorderRect));
            result->Geometry.ContentEnd = end;
        }

        void ResolveBarDrag(State* state, BarResult* result)
        {
            if (!state->_BarDragKey) return;
            const DragState drag = GetDragState();
            if (!drag.SourceID.IsValid() || drag.Cancelled) return;

            if (drag.DragID.IsValid())
            {
                result->Drag.Active = true;
                result->Drag.OutsideBar = state->Drag.Outside;
                result->Drag.StableID = state->_BarDragKey;
            }
            else if (drag.Released)
            {
                result->Drag.StableID = state->_BarDragKey;
                result->Drag.EndedOutside = !PointHitsElement(GetElement(state->BarElementID), drag.Position);
            }
        }

        i32 FindTabIndexByStableID(Item* tabs, u32 count, u32 stableID)
        {
            for (u32 i = 0; i < count; ++i) if (tabs[i].StableID == stableID) return (i32)i;
            return -1;
        }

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
                if (state->ContentActiveStableID && activeStableID != state->ContentActiveStableID && activeStableID != seeded)
                {
                    const i32 from = FindTabIndexByStableID(tabs, count, state->ContentActiveStableID);
                    SeedTransition(&state->Content, (from < 0 || activeIndex > from) ? 1 : -1, state->_FrameOptions._Orientation);
                }
                state->ContentActiveStableID = activeStableID;
            }

            if (clickedIndex >= 0 && (u32)clickedIndex < count && clickedIndex != activeIndex)
            {
                SeedTransition(&state->Content, clickedIndex > activeIndex ? 1 : -1, state->_FrameOptions._Orientation);
                state->ContentSeededStableID = tabs[clickedIndex].StableID;
            }
        }

        struct BarBuild
        {
            Item* Tabs = nullptr;
            u32 Count = 0;
            i32 ActiveIndex = -1;
            ElementID* TabElements = nullptr;
            DragFrame Drag = {};
            f32 HideT = 0.0f;
            i32 FocusIndex = -1;
            i32 ClickedIndex = -1;
            u8 Snap : 1 = false;
            u8 ClickEndedDrag : 1 = false;
            u8 ActiveFresh : 1 = false;
            u8 FocusFresh : 1 = false;

            bool HasActive() const { return ActiveIndex >= 0 && (u32)ActiveIndex < Count; }
            ElementID ActiveTab() const { return HasActive() ? TabElements[ActiveIndex] : ElementID{}; }
        };

        Result::Data& PublishRootData(State* state, const BarBuild& b)
        {
            auto& data = GetElement(state->_FrameRootElementID)->DataAs<Result>();
            data.Count = b.Count;
            data.ActiveIndex = b.ActiveIndex;
            data.ActiveKey = b.HasActive() ? b.Tabs[b.ActiveIndex].StableID : 0;
            return data;
        }

        void BuildTabs(State* state, const BarMetrics& m, BarBuild* b, Result::Data* strip, bool dragAllowed, BarResult* result)
        {
            const Options& options = state->_FrameOptions;
            const KeyboardFocusInfo focus = GetKeyboardFocus();
            const i32 tabStop = b->HasActive() ? b->ActiveIndex : 0;
            for (u32 index = 0; index < b->Count; index++)
            {
                const Item& item = b->Tabs[index];
                S_FAIL_IF(item.StableID == 0, S("Tabs::Item::StableID must be non-zero"));
                const bool isActive = b->ActiveIndex == (i32)index;
                const bool isLifted = b->Drag.DragIndex == (i32)index && state->Drag.Core.Arranged();

                const TabBuildResult tab = BuildTab(options, m, item, isActive, (i32)index == tabStop, isLifted, isLifted ? 1.0f - b->HideT : 1.0f);
                b->TabElements[index] = tab.ID;
                if (isActive) b->ActiveFresh = tab.Fresh;
                if (focus.State != KeyboardFocusState::None && focus.TargetID == tab.ID && GetElement(tab.ID)->State.FocusT > 0.0f)
                {
                    b->FocusIndex = (i32)index;
                    b->FocusFresh = tab.Fresh;
                }
                if (strip && isLifted && !isActive && b->HideT < 1.0f) strip->LiftedTabElementID = tab.ID;

                if (item.Closable && (tab.CloseClicked || tab.RemoveKey || (tab.MiddleClicked && options._CloseOnMiddleClick)))
                {
                    result->ClosedIndex = (i32)index;
                    CancelDrag(state->Drag.ElemID);
                    state->Drag = {};
                    b->Drag.DragIndex = -1;
                }
                if (dragAllowed && tab.DragStarted) DragBegin(state, &b->Drag, tab.ID, index, item.StableID);
                if (tab.Clicked)
                {
                    b->ClickedIndex = (i32)index;
                    b->ClickEndedDrag = tab.DragEnded;
                }
                if (tab.RightClicked) result->RightClickedIndex = (i32)index;
            }
        }

        void PublishActiveTab(Result::Data* strip, const BarBuild& b)
        {
            Element* active = GetElement(b.ActiveTab());
            if (!strip || !active) return;
            strip->ActiveTabElementID = active->ID;
            strip->ActiveBgColor = active->Style.BackgroundColor;
            strip->ActiveCornerRadius = active->Style.BorderRadius;
            if (b.Drag.DragIndex == b.ActiveIndex) strip->HideT = b.HideT;
        }

        void FinishDrag(State* state, const BarMetrics& m, BarBuild* b, ElementID listID, bool dragAllowed, bool reorderAllowed, BarResult* result)
        {
            if (dragAllowed)
            {
                DragUpdate(state, &b->Drag, b->TabElements, reorderAllowed);
                DragAutoScroll(state, listID, m.TabAxis, m.TabHeight);
            }
            const bool dragged = b->Drag.Result.Dragging || state->Drag.Core.Phase == ReorderCore::Phase::Dragging;
            if (b->ClickedIndex >= 0 && !(b->ClickEndedDrag && dragged)) result->ClickedIndex = b->ClickedIndex;

            DragCommit(state, &b->Drag, result);
            if (state->Drag.Core.Phase == ReorderCore::Phase::Dragging) state->_BarDragKey = (u32)state->Drag.Core.SourceKey;
            if (b->Snap) DragSnapTabs(b->TabElements, b->Count);
            DragAnimateTabs(state, b->Drag, b->TabElements, b->Count, m.Gap);
        }

        void RevealTabs(State* state, const BarBuild& b, ElementID listID, Axis axis)
        {
            if (b.HasActive())
            {
                const u32 key = b.Tabs[b.ActiveIndex].StableID;
                if (key == state->RevealedActiveStableID || (!b.ActiveFresh && ScrollTabIntoView(listID, b.ActiveTab(), axis))) state->RevealedActiveStableID = key;
            }

            if (b.FocusIndex < 0) state->RevealedFocusID = 0;
            else if (b.TabElements[b.FocusIndex] != state->RevealedFocusID && !b.FocusFresh && ScrollTabIntoView(listID, b.TabElements[b.FocusIndex], axis))
            {
                state->RevealedFocusID = b.TabElements[b.FocusIndex];
            }
        }

        ElementResult BuildNewTabArea(State* state, const BarMetrics& m, const BarBuild& b)
        {
            const Options& options = state->_FrameOptions;
            state->NewTabElementID = ElementID{};
            if (!options._ShowNewTabButton) return {};
            if (m.TabAxis.Vertical) return BuildNewTabButton(options, m);

            BeginContainer(S("__tabs_newtab_group"), ElementOptions{}
                                                         .Width(SizeFit())
                                                         .Height(SizePixels(m.TabHeight))
                                                         .FlexDirection(FlexDirection::Row)
                                                         .AlignItems(AlignItems::Center)
                                                         .AlignSelf(AlignSelf::End)
                                                         .Gap(m.Gap)
                                                         .FlexShrink(0));
            const bool lastActive = b.Count == 0 || b.ActiveIndex == (i32)b.Count - 1;
            if (options._ShowNewTabDivider && !lastActive)
            {
                const u16 tabMargin = options.Tab.Margin.Or(Margin{}).Right;
                u16 tabInset = (u16)((tabMargin == MarginAuto ? 0 : tabMargin) + m.TabPad.Right);
                if (options._ShowCloseButtons && b.Tabs[b.Count - 1].Closable) tabInset = (u16)(tabInset + c_controlBorderWidth + m.ClosePad.Right);
                const u16 glyphInset = (u16)(c_controlBorderWidth + m.NewTabPad.Left);
                const Margin centring(0, tabInset > glyphInset ? (u16)(tabInset - glyphInset) : (u16)0, 0, glyphInset > tabInset ? (u16)(glyphInset - tabInset) : (u16)0);
                Divider(S("__tabs_newtab_divider"), DividerOptions{}
                                                        .Vertical()
                                                        .Height(SizePixels(m.TabContentMinHeight))
                                                        .Margin(centring));
            }
            const ElementResult button = BuildNewTabButton(options, m);
            const ElementResult group = EndContainer();
            if (group.Box)
            {
                DragAnimateNewTab(state, b.Drag, group.Box, m.Gap, b.Snap);
                state->NewTabElementID = group.Box->ID;
            }
            return button;
        }
    }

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
            EndContainer();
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
        const bool enabled = !options.Behavior.Disabled.Or(false);
        const bool reorderAllowed = enabled && options._AllowReorder;
        const bool dragAllowed = enabled && (options._AllowReorder || options._AllowTearOut);

        BarResult result = {};
        BarBuild b = {};
        b.Tabs = tabs;
        b.Count = count;
        b.ActiveIndex = activeIndex;
        b.TabElements = count > 0 ? (ElementID*)SArena_Alloc(GetArena(), sizeof(ElementID) * count, alignof(ElementID)) : nullptr;
        for (u32 i = 0; i < count; i++) b.TabElements[i] = 0;
        state->_BarDragKey = 0;
        b.Snap = DragSync(state, tabs, count, &b.Drag, dragAllowed);

        const BarMetrics m = ResolveBarMetrics(state, options);
        Result::Data& rootData = PublishRootData(state, b);
        Result::Data* strip = m.ShowCoverStrip ? &rootData : nullptr;

        const ElementID barID = OpenBar(options, m).ID;
        state->BarElementID = barID;
        if (strip) strip->BarElementID = barID;
        b.HideT = DragUpdateTearOut(state, options);

        const ElementID listID = OpenList(m).ID;
        state->ListElementID = listID;
        BuildTabs(state, m, &b, strip, dragAllowed, &result);
        PublishActiveTab(strip, b);
        FinishDrag(state, m, &b, listID, dragAllowed, reorderAllowed, &result);
        RevealTabs(state, b, listID, m.TabAxis);
        EndContainer();

        if (BuildNewTabArea(state, m, b).Activated()) result.NewTabClicked = true;

        state->_BarResult = result;
        state->_BarTabs = tabs;
        state->_BarCount = count;
        state->_BarActiveIndex = activeIndex;
        state->_BarSnapFrame = b.Snap ? 1 : 0;

        return *GetElement(barID);
    }

    BarResult EndBar(State* state)
    {
        const Options& options = state->_FrameOptions;
        const bool isVertical = (options._Orientation == Orientation::Vertical);
        BarResult result = state->_BarResult;

        ElementResult barResult = EndContainer();
        state->BarWasMouseOver = (isVertical && barResult.MouseOver()) ? 1 : 0;
        if (options._BarRightClickable) result.BarRightClicked = barResult.MouseClicked(MouseButton::Right);

        ProcessTabHotKeys(state, options, &result);

        ResolveBarGeometry(state, &result);
        ResolveBarDrag(state, &result);
        SeedContentTransition(state, options, result.ClickedIndex);

        state->_BarResult = {};
        state->_BarTabs = nullptr;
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

        state->_FrameRootElementID = 0;

        return MakeResult<Result>(EndContainer());
    }

    Element& BeginContent(State* state, const SChar* id, const ElementOptions& options)
    {
        u16 ecr = ControlCornerRadius(EffectiveComponentSize(state->_FrameOptions._Size));

        ElementOptions opts = options;
        opts.Layout.Width = options.Layout.Width.Or(SizeFill());
        opts.Layout.Height = options.Layout.Height.Or(SizeFill());
        opts.Layout.Border = options.Layout.Border.Or(Border{ 1 });
        opts.Layout.Overflow = options.Layout.Overflow.Or(Overflow::Hidden);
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
