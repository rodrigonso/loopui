#include "loopui/pch.h"
#include "loopui/core/emoji_internal.h"
#include "loopui/core/utils.h"
#include "loopui/ui/components/composites/tabs/tabs.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/reorder_core.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/divider.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/input/actions.h"

namespace UI::Tabs
{
    namespace
    {
        struct Axis
        {
            u8 Vertical : 1 = false;

            constexpr Axis() = default;
            constexpr explicit Axis(Orientation o) : Vertical(o == Orientation::Vertical) {}

            constexpr i32 Main(Point32 p) const { return Vertical ? p.Y : p.X; }

            constexpr i32 MainStart(Rect32 r) const { return Vertical ? r.Top : r.Left; }
            constexpr i32 MainEnd(Rect32 r) const { return Vertical ? r.Bottom : r.Right; }
            constexpr i32 CrossStart(Rect32 r) const { return Vertical ? r.Left : r.Top; }
            constexpr i32 CrossEnd(Rect32 r) const { return Vertical ? r.Right : r.Bottom; }

            constexpr i32 MainSize(Size32 s) const { return Vertical ? s.Height : s.Width; }

            constexpr Transform32 MainTranslate(f32 v) const { return Vertical ? Transform32{ 0.0f, v } : Transform32{ v, 0.0f }; }
        };

        // Hit testing and the outline must use the same rounded drag offset, before clipping.
        Rect32 VisualBorder(const Element* element)
        {
            const auto& offset = element->VisualTransform;
            return TransformRect(element->Geometry.BorderRect, ScrollOffset{ (i32)roundf(offset.TranslateX), (i32)roundf(offset.TranslateY) });
        }

        struct BarMetrics
        {
            Axis TabAxis;
            u8 Disabled : 1 = false;
            u8 ShowCoverStrip : 1 = false;

            Padding BarPad;
            Padding TabPad;
            Padding ClosePad;
            Padding NewTabPad;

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

            bool DetachedHorizontal() const { return !TabAxis.Vertical && !ShowCoverStrip; }
        };

        struct BarBuild
        {
            const Item* Tabs = nullptr;
            u32 Count = 0;
            i32 ActiveIndex = -1;
            Element** TabElements = nullptr;
            ReorderCore::Item* DragItems = nullptr;
            f32 HideT = 0.0f;
            u8 Snap : 1 = false;
            u8 ActiveFresh : 1 = false;
            u8 ReorderAllowed : 1 = false;
            u8 TearOutAllowed : 1 = false;

            BarMetrics Metrics = {};
            BarResult Result = {};
            ItemContext Context = {};
            i32 TabStop = -1;
            u32 Next = 0;
            Element* Body = nullptr;

            bool HasActive() const { return ActiveIndex >= 0 && (u32)ActiveIndex < Count; }
            u32 ActiveKey() const { return HasActive() ? Tabs[ActiveIndex].StableID : 0; }
            Element* ActiveTab() const { return HasActive() ? TabElements[ActiveIndex] : nullptr; }
            ReorderCore::Model DragModel() const { return { DragItems, DragItems ? Count : 0 }; }
            bool DragAllowed() const { return ReorderAllowed || TearOutAllowed; }
        };

        bool IsClosable(const Item& item) { return item.Closable && !item.Pinned && !item.Disabled; }

        bool PointHitsElement(const Element* element, Point32 point)
        {
            if (!element || element->Style.Opacity <= 0.0f) return false;
            const auto& geometry = element->Geometry;
            const Point32 local = TransformPoint(point, geometry.CumulativeScrollTransform);
            return PointInRect(local, geometry.ClipRect) && PointInRect(local, VisualBorder(element));
        }
    }

    struct State
    {
        struct DragMachine
        {
            ReorderCore::State Core = {};
            ElementID ElemID = {};
            u8 Outside : 1 = false;
            i32 TabMainSize = 0;
            Animation::Float HideAnim = {};
        };

        DragMachine Drag = {};

        u32 ActiveKey = 0;
        u32 SeededKey = 0;
        i32 ViewportExtent = 0;
        Size32 Window = {};

        Animation::Float CollapseAnim = {};
        Animation::Float NewTabOffsetAnim = {};

        u8 BarWasMouseOver : 1 = false;
        u8 HoverExpandActive : 1 = false;
        u64 HoverChangeSinceUs = 0;

        ContentTransition Content = {};

        struct BuildFrame
        {
            Element* Root = nullptr;
            Element* ContentBody = nullptr;
            Options Style = {};

            BarBuild* Bar = nullptr;
        } Frame = {};

        // HitTestBar can run outside Begin/End.
        ElementID BarElementID = {};
        ElementID ListElementID = {};
    };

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

    Json::Value ItemResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 8);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("key"), data.Key ? Json::MakeNumber(data.Key) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("selected"), Json::MakeBool(data.Selected));
        Json::ObjectSet(arena, &value, S("closable"), Json::MakeBool(data.Closable));
        Json::ObjectSet(arena, &value, S("disabled"), Json::MakeBool(data.Disabled));
        Json::ObjectSet(arena, &value, S("pinned"), Json::MakeBool(data.Pinned));
        Json::ObjectSet(arena, &value, S("reorderable"), Json::MakeBool(data.Reorderable));
        Json::ObjectSet(arena, &value, S("tearOut"), Json::MakeBool(data.TearOut));
        return value;
    }

    namespace
    {
        UI::Internal::StatePool<State> g_statePool("UI::Tabs::State");

        namespace Rendering
        {
            void RenderTabBackground(Element* element)
            {
                const BorderRadius corners = element->Style.BorderRadius;
                auto fill = [&](Color color) {
                    Renderer::FillRect(element->Geometry.BorderRect, color, corners.TopLeft, corners.TopRight, corners.BottomRight, corners.BottomLeft);
                };
                fill(element->Style.BackgroundColor);
                if (element->DataAs<ItemResult>().IsLifted) fill(Theme::GetColor(Theme::ColorToken::Hover));
            }

            constexpr i32 c_coverStripOverlapPx = 1;

            struct CoverStripGeom
            {
                Axis TabAxis{ Orientation::Horizontal };
                f32 MainStart = 0;
                f32 MainEnd = 0;
                f32 CrossFar = 0;
                f32 CrossNear = 0;
                f32 Baseline = 0;
                f32 Radius = 0;
                bool StartShoulder = false;
                bool EndShoulder = false;
            };

            Rect32 InRootSpace(Rect32 r, const Element* element, const Element* root)
            {
                const i32 dx = element->Geometry.CumulativeScrollTransform.TranslateX - root->Geometry.CumulativeScrollTransform.TranslateX;
                const i32 dy = element->Geometry.CumulativeScrollTransform.TranslateY - root->Geometry.CumulativeScrollTransform.TranslateY;
                return { r.Left - dx, r.Top - dy, r.Right - dx, r.Bottom - dy };
            }

            Rect32 MainAxisClip(const Element* tab, const Element* root, Axis axis, i32 shoulder)
            {
                const Rect32 clip = InRootSpace(tab->Geometry.ClipRect, tab, root);
                const Rect32 box = root->Geometry.BorderRect;
                const i32 reach = shoulder + 1;
                return axis.Vertical ? Rect32{ box.Left, clip.Top - reach, box.Right, clip.Bottom + reach } : Rect32{ clip.Left - reach, box.Top, clip.Right + reach, box.Bottom };
            }

            CoverStripGeom ResolveCoverStripGeom(const Element* root, const Element* bar, const Element* tab, const Result::Data& data)
            {
                const Axis axis(data.IsVertical ? Orientation::Vertical : Orientation::Horizontal);
                const Rect32 tr = InRootSpace(VisualBorder(tab), tab, root);
                const Rect32 barRect = InRootSpace(bar->Geometry.BorderRect, bar, root);
                const i32 r = ClampCornerRadius(Chrome::LargestCorner(data.ActiveCornerRadius), (f32)(tr.Right - tr.Left), (f32)(tr.Bottom - tr.Top));
                return {
                    .TabAxis = axis,
                    .MainStart = (f32)axis.MainStart(tr),
                    .MainEnd = (f32)axis.MainEnd(tr),
                    .CrossFar = (f32)axis.CrossStart(tr),
                    .CrossNear = (f32)axis.CrossEnd(tr),
                    .Baseline = (f32)(axis.CrossEnd(tr) + c_coverStripOverlapPx),
                    .Radius = (f32)r,
                    .StartShoulder = axis.MainStart(tr) - r >= axis.MainStart(barRect),
                    .EndShoulder = axis.MainEnd(tr) + r <= axis.MainEnd(barRect),
                };
            }

            struct OutlineTracer
            {
                Renderer::PathBuilder* Path;
                Axis TabAxis;

                f32 X(f32 main, f32 cross) const { return TabAxis.Vertical ? cross : main; }
                f32 Y(f32 main, f32 cross) const { return TabAxis.Vertical ? main : cross; }

                void MoveTo(f32 main, f32 cross) const { Path->MoveTo(X(main, cross), Y(main, cross)); }
                void LineTo(f32 main, f32 cross) const { Path->LineTo(X(main, cross), Y(main, cross)); }

                void ArcTo(f32 fromMain, f32 fromCross, f32 main, f32 cross, f32 centerMain, f32 centerCross, f32 radius) const
                {
                    const f32 endX = X(main, cross), endY = Y(main, cross);
                    if (radius <= 0.0f)
                    {
                        Path->LineTo(endX, endY);
                        return;
                    }

                    const f32 startX = X(fromMain, fromCross), startY = Y(fromMain, fromCross);
                    const f32 cx = X(centerMain, centerCross), cy = Y(centerMain, centerCross);

                    const f32 startRadians = atan2f(startY - cy, startX - cx);
                    const f32 endRadians = atan2f(endY - cy, endX - cx);
                    f32 sweepRadians = endRadians - startRadians;
                    if (sweepRadians > PI) sweepRadians -= TWO_PI;
                    if (sweepRadians < -PI) sweepRadians += TWO_PI;
                    Path->Arc(cx, cy, radius, radius, startRadians, sweepRadians).LineTo(endX, endY);
                }
            };

            void TraceCoverStrip(Renderer::PathBuilder* path, const CoverStripGeom& g, bool includeBody)
            {
                const OutlineTracer t{ path, g.TabAxis };
                const f32 s = g.MainStart, e = g.MainEnd;
                const f32 far = g.CrossFar, near = g.CrossNear;
                const f32 r = g.Radius, base = g.Baseline;

                if (g.StartShoulder)
                {
                    t.MoveTo(s - r, base);
                    t.ArcTo(s - r, base, s, near - r, s - r, near - r, r);
                }
                else
                {
                    t.MoveTo(s, base);
                }

                if (includeBody)
                {
                    t.LineTo(s, far + r);
                    t.ArcTo(s, far + r, s + r, far, s + r, far + r, r);
                    t.LineTo(e - r, far);
                    t.ArcTo(e - r, far, e, far + r, e - r, far + r, r);
                    t.LineTo(e, near - r);
                }
                else
                {
                    t.LineTo(s, near);
                    t.LineTo(e, near);
                    if (g.EndShoulder) t.LineTo(e, near - r);
                }

                if (g.EndShoulder)
                {
                    t.ArcTo(e, near - r, e + r, base, e + r, near - r, r);
                }
                else
                {
                    t.LineTo(e, base);
                }

                if (!includeBody) path->Close();
            }

            Rect32 StripBounds(const CoverStripGeom& g)
            {
                const i32 mainLo = (i32)floorf(g.MainStart - g.Radius) - 1;
                const i32 mainHi = (i32)ceilf(g.MainEnd + g.Radius) + 1;
                const i32 crossLo = (i32)floorf(min(g.CrossFar, g.Baseline)) - 1;
                const i32 crossHi = (i32)ceilf(max(g.CrossFar, g.Baseline)) + 1;

                return g.TabAxis.Vertical ? Rect32{ crossLo, mainLo, crossHi, mainHi } : Rect32{ mainLo, crossLo, mainHi, crossHi };
            }

            u32 SubtractRect(Rect32 area, Rect32 hole, Rect32* out)
            {
                if (hole.Right <= area.Left || hole.Left >= area.Right || hole.Bottom <= area.Top || hole.Top >= area.Bottom)
                {
                    out[0] = area;
                    return 1;
                }

                u32 n = 0;
                if (hole.Top > area.Top) out[n++] = { area.Left, area.Top, area.Right, hole.Top };
                if (hole.Bottom < area.Bottom) out[n++] = { area.Left, hole.Bottom, area.Right, area.Bottom };

                const i32 top = max(area.Top, hole.Top);
                const i32 bottom = min(area.Bottom, hole.Bottom);
                if (hole.Left > area.Left) out[n++] = { area.Left, top, hole.Left, bottom };
                if (hole.Right < area.Right) out[n++] = { hole.Right, top, area.Right, bottom };
                return n;
            }

            void DrawStrip(const Result::Data* rd, const CoverStripGeom& g)
            {
                const f32 alpha = 1.0f - rd->HideT;
                const Color borderColor = rd->ActiveBorderColor.Or(Chrome::EdgeColor(Chrome::Edge::Quiet));

                auto trace = [&](bool includeBody, Renderer::PathStyle style)
                {
                    Renderer::PathBuilder path(GetArena(), 10);
                    TraceCoverStrip(&path, g, includeBody);
                    Renderer::DrawPath(path.View(), style);
                };

                trace(false, Renderer::PathStyle{}.Fill(rd->ActiveBgColor.ScaleAlpha(alpha)));
                trace(true, Renderer::PathStyle{}.Stroke(borderColor.ScaleAlpha(alpha), 1.0f).AlignStrokeToPixelGrid());
            }

            void RenderCoverStrip(Element* element)
            {
                DefaultRenderForeground(element);

                const auto* rd = &element->DataAs<Result>();
                if (rd->HideT >= 1.0f) return;
                const Element* bar = GetElement(rd->BarElementID);
                const Element* tab = GetElement(rd->ActiveTabElementID);
                if (!bar || !tab || !tab->Internal.Visible) return;

                const CoverStripGeom g = ResolveCoverStripGeom(element, bar, tab, *rd);
                Renderer::PushClipRect(MainAxisClip(tab, element, g.TabAxis, (i32)g.Radius));
                Element* lifted = GetElement(rd->LiftedTabElementID);
                if (!lifted)
                {
                    DrawStrip(rd, g);
                }
                else
                {
                    Rect32 parts[4];
                    const u32 partCount = SubtractRect(StripBounds(g), InRootSpace(VisualBorder(lifted), lifted, element), parts);
                    for (u32 i = 0; i < partCount; i++)
                    {
                        Renderer::PushClipRect(parts[i]);
                        DrawStrip(rd, g);
                        Renderer::PopClipRect();
                    }
                }
                Renderer::PopClipRect();
            }
        }

        namespace Drag
        {
            constexpr u16 c_dragScrollSpeedDesign = 600;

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

            void EnsureModel(BarBuild& bar)
            {
                if (bar.DragItems || !bar.Count) return;
                bar.DragItems = SArena_PushArrayRaw<ReorderCore::Item>(GetArena(), bar.Count);
                for (u32 i = 0; i < bar.Count; ++i)
                    bar.DragItems[i] = { .Key = bar.Tabs[i].StableID, .Reorderable = !bar.Tabs[i].Disabled };
            }

            void Prepare(State* state)
            {
                BarBuild& bar = *state->Frame.Bar;
                const Options& options = state->Frame.Style;
                const bool enabled = !bar.Metrics.Disabled && options.Behavior.MouseClickable.Or(true) && options.Behavior.Draggable.Or(true);
                bar.ReorderAllowed = enabled && options._AllowReorder;
                bar.TearOutAllowed = enabled && options._AllowTearOut;

                auto& drag = state->Drag;
                if (!drag.Core.Arranged()) return;
                if (drag.Core.Active()) EnsureModel(bar);
                bar.Snap = ReorderCore::Sync(&drag.Core, bar.DragModel(), bar.DragAllowed());
                if (bar.Snap)
                {
                    drag = {};
                    return;
                }

                const DragState engine = GetDragState(drag.ElemID);
                if (!drag.Core.Active() || !engine.SourceID.IsValid() || engine.Cancelled)
                {
                    CancelDrag(drag.ElemID);
                    drag = {};
                    RequestNextFrame(FrameReason::Input);
                    return;
                }
                drag.Outside = bar.TearOutAllowed && PointerOutsideBar(state, drag.Outside, engine.Position);
                bar.HideT = Animation::To(&drag.HideAnim, drag.Outside ? 1.0f : 0.0f, Motion::State);
            }

            void Begin(State* state, u32 index)
            {
                state->Drag = {};
                BarBuild& bar = *state->Frame.Bar;
                const Element* tab = bar.TabElements[index];
                const Axis axis = bar.Metrics.TabAxis;
                const DragState engine = GetDragState(tab->ID);
                if (!engine.SourceID.IsValid() || engine.Cancelled) return;
                EnsureModel(bar);
                const f32 origin = (f32)axis.Main(TransformPoint(engine.PressPosition, tab->Geometry.CumulativeScrollTransform));
                if (!ReorderCore::Begin(&state->Drag.Core, bar.DragModel(), bar.Tabs[index].StableID, origin)) return;
                state->Drag.ElemID = tab->ID;
                state->Drag.TabMainSize = axis.MainSize(tab->Geometry.DesiredSize);
                state->Drag.Outside = bar.TearOutAllowed && PointerOutsideBar(state, false, engine.Position);
            }

            ReorderCore::Move Update(State* state, BarBuild& bar, const DragState& drag)
            {
                const i32 source = (i32)state->Drag.Core.SourceIndex;
                Element* tab = bar.TabElements[source];

                // Only the contiguous run containing the source participates in preview and drop.
                const Item* tabs = bar.Tabs;
                i32 first = source;
                i32 last = source;
                while (first > 0 && tabs[first - 1].Pinned == tabs[first].Pinned) --first;
                while (last + 1 < (i32)bar.Count && tabs[last + 1].Pinned == tabs[last].Pinned) ++last;
                const Axis axis = bar.Metrics.TabAxis;
                for (i32 i = 0; i < (i32)bar.Count; ++i)
                {
                    const Rect32 rect = bar.TabElements[i]->Geometry.BorderRect;
                    bar.DragItems[i].DropTarget = i >= first && i <= last;
                    bar.DragItems[i].Start = (f32)axis.MainStart(rect);
                    bar.DragItems[i].Extent = (f32)(axis.MainEnd(rect) - axis.MainStart(rect));
                }

                ReorderCore::Input input = {};
                input.Pointer = (f32)axis.Main(TransformPoint(drag.Position, tab->Geometry.CumulativeScrollTransform));
                input.Hysteresis = (f32)Sp(Theme::Spacing::XS);
                input.AllowDrop = bar.ReorderAllowed && !state->Drag.Outside;
                input.Released = drag.Released;
                if (Element* container = VisualParentOf(tab))
                {
                    const i32 scrolled = container->Internal.Scrollable ? axis.Main({ container->Scroll.Transform.TranslateX, container->Scroll.Transform.TranslateY }) : 0;
                    input.MinOffset = (f32)(axis.MainStart(container->Geometry.ContentRect) + scrolled - axis.MainStart(tab->Geometry.BorderRect));
                    input.MaxOffset = (f32)(axis.MainEnd(container->Geometry.ContentRect) + scrolled - axis.MainEnd(tab->Geometry.BorderRect));
                }
                return ReorderCore::Update(&state->Drag.Core, bar.DragModel(), input);
            }

            void AutoScroll(ElementID listID, const BarMetrics& metrics, Point32 position)
            {
                const Axis axis = metrics.TabAxis;
                const i32 edge = metrics.TabHeight;
                Element* list = GetElement(listID);
                if (!list || !list->Internal.Scrollable || !edge) return;

                const i32 shift = axis.Main({ list->Geometry.CumulativeScrollTransform.TranslateX, list->Geometry.CumulativeScrollTransform.TranslateY });
                const i32 start = axis.MainStart(list->Geometry.ContentRect) - shift;
                const i32 end = axis.MainEnd(list->Geometry.ContentRect) - shift;
                const i32 pointer = axis.Main(position);
                i32 depth = 0;
                if (pointer < start + edge) depth = -min(edge, start + edge - pointer);
                else if (pointer > end - edge) depth = min(edge, pointer - (end - edge));
                if (depth == 0) return;

                const f32 speed = (f32)Sp(c_dragScrollSpeedDesign) * (f32)depth / (f32)edge;
                const f32 step = speed * UI::GetFrameDeltaMs() / 1000.0f;
                const f32& scrollTarget = axis.Vertical ? list->Scroll.TargetY : list->Scroll.TargetX;
                const f32 previous = scrollTarget;
                const i32 target = (i32)(previous + (depth > 0 ? max(step, 1.0f) : min(step, -1.0f)));
                ScrollTo(listID, axis.Vertical ? ScrollOffset{ 0, target } : ScrollOffset{ target, 0 });
                if (scrollTarget != previous) UI::RequestNextFrame(UI::FrameReason::Animation);
            }

            void Process(State* state, BarBuild& bar)
            {
                const DragState drag = GetDragState(state->Drag.ElemID);
                if (!drag.SourceID.IsValid() || drag.Cancelled) return;
                BarResult& result = bar.Result;
                // Update clears the source on a release without a valid drop.
                result.Drag.StableID = (u32)state->Drag.Core.SourceKey;
                const auto move = Update(state, bar, drag);
                if (!drag.Released)
                {
                    if (state->Drag.Core.Active() && !state->Drag.Outside)
                        AutoScroll(state->ListElementID, bar.Metrics, drag.Position);
                    result.Drag.Active = true;
                    result.Drag.OutsideBar = state->Drag.Outside;
                    return;
                }
                result.Drag.EndedOutside = !PointHitsElement(GetElement(state->BarElementID), drag.Position);
                if (move.Valid)
                {
                    // A single tab moves after a later anchor or before an earlier one.
                    result.TabsReordered = true;
                    result.ReorderFromIndex = (i32)state->Drag.Core.SourceIndex;
                    result.ReorderToIndex = (i32)state->Drag.Core.DropIndex;
                }
                else
                {
                    state->Drag = {};
                }
                UI::RequestNextFrame(UI::FrameReason::Input);
            }

            void AnimateTabs(const State::DragMachine& drag, const BarBuild& bar)
            {
                const bool arranged = drag.Core.Arranged();
                const auto arrangement = ReorderCore::Arrange(drag.Core, bar.DragModel());
                for (u32 i = 0; i < bar.Count; ++i)
                {
                    Element* tab = bar.TabElements[i];
                    auto& anim = tab->DataAs<ItemResult>().OffsetAnim;
                    if (bar.Snap)
                    {
                        Animation::Snap(&anim, 0.0f);
                        tab->State.HotT = tab->State.ActiveT = 0.0f;
                        tab->State.HotSettling = tab->State.ActiveSettling = false;
                    }
                    if (!arranged && (!anim.Initialized || (anim.Finished && anim.Target == 0.0f)))
                        continue;
                    f32 offset = ReorderCore::DisplacementAt(arrangement, i);
                    if (arranged && drag.Outside && i > drag.Core.SourceIndex) offset = -(f32)(drag.TabMainSize + bar.Metrics.Gap);
                    const bool source = i == drag.Core.SourceIndex;
                    const f32 animated = Animation::To(&anim, offset, source ? 0.0f : Motion::State);
                    tab->VisualTransform = bar.Metrics.TabAxis.MainTranslate(animated);
                    if (arranged) tab->Behavior.SuppressHoverOverlay = tab->Behavior.SuppressPressedOverlay = true;
                }
            }

            void AnimateNewTab(State* state, Element* group)
            {
                const BarBuild& bar = *state->Frame.Bar;
                const State::DragMachine& drag = state->Drag;
                const bool closing = drag.Core.Arranged() && drag.Outside;
                if (bar.Snap) Animation::Snap(&state->NewTabOffsetAnim, 0.0f);
                const f32 animated = Animation::To(&state->NewTabOffsetAnim, closing ? -(f32)(drag.TabMainSize + bar.Metrics.Gap) : 0.0f, Motion::State);
                group->VisualTransform = bar.Metrics.TabAxis.MainTranslate(animated);
            }

            void Finish(State* state)
            {
                BarBuild& bar = *state->Frame.Bar;
                if (state->Drag.Core.Active()) Process(state, bar);
                AnimateTabs(state->Drag, bar);
            }
        }

        namespace BarLayout
        {
            constexpr u16 c_minTabWidthDesign = 140;
            constexpr u16 c_shrinkTabWidthDesign = 96;
            constexpr u16 c_maxLabelWidthDesign = 144;
            constexpr u16 c_railWidthDesign = 180;
            constexpr u64 c_hoverHoldUs = 200000;

            void UpdateRailHover(State* state, const Options& options)
            {
                if (options._Orientation != Orientation::Vertical || !options._Collapsed || !options._AutoExpandOnHover
                    || options.Behavior.Disabled.Or(false) || !options.Behavior.Hoverable.Or(true))
                {
                    state->HoverChangeSinceUs = 0;
                    state->HoverExpandActive = false;
                    return;
                }

                if (state->BarWasMouseOver == state->HoverExpandActive)
                {
                    state->HoverChangeSinceUs = 0;
                    return;
                }

                const u64 now = UI::GetFrameTimeUs();
                if (!state->HoverChangeSinceUs) state->HoverChangeSinceUs = now;
                const u64 elapsed = now - state->HoverChangeSinceUs;
                if (elapsed >= c_hoverHoldUs)
                {
                    state->HoverExpandActive = state->BarWasMouseOver;
                    state->HoverChangeSinceUs = 0;
                }
                else
                {
                    UI::RequestFrameAfter(c_hoverHoldUs - elapsed);
                }
            }

            void ResolveRail(State* state, const Options& options, BarMetrics& m)
            {
                UpdateRailHover(state, options);
                if (!m.TabAxis.Vertical) return;

                const u16 expanded = options.Bar.VerticalWidth.Or(Sp(c_railWidthDesign));
                const u16 collapsed = options.Bar.CollapsedWidth.Or((u16)(m.TabHeight + m.BarPad.Left + m.BarPad.Right));
                const bool wantCollapsed = options._Collapsed && !state->HoverExpandActive;
                const f32 width = Animation::To(&state->CollapseAnim, (f32)(wantCollapsed ? collapsed : expanded), Motion::Expand);
                m.RailWidth = (u16)width;
                m.RenderCollapsed = expanded > collapsed && width <= (expanded + collapsed) * 0.5f;
            }

            BorderRadius ContentCorners(const Options& options)
            {
                return options.Content.BorderRadius.Or(BorderRadius(PanelCornerRadius(options._Size)));
            }

            BorderRadius ResolveTabCornerRadius(const Options& options, const BarMetrics& m, bool isActive)
            {
                if (isActive && options.Tab.ActiveCornerRadius) return *options.Tab.ActiveCornerRadius;
                const BorderRadius radius = options.Tab.BorderRadius.Or(BorderRadius(m.BorderRadius));
                if (!m.ShowCoverStrip || (!isActive && (m.TabAxis.Vertical || options.Tab.BorderRadius))) return radius;
                return m.TabAxis.Vertical ? BorderRadius(radius.TopLeft, 0, 0, radius.BottomLeft)
                                          : BorderRadius(radius.TopLeft, radius.TopRight, 0, 0);
            }

            void ApplyInteraction(ElementOptionsData& target, const Options& options, bool focusable)
            {
                const auto& input = options.Behavior;
                auto& behavior = target.Behavior;
                const bool enabled = !input.Disabled.Or(false) && !behavior.Disabled.Or(false);
                behavior.MouseClickable = enabled && input.MouseClickable.Or(true);
                behavior.Hoverable = enabled && input.Hoverable.Or(true);
                behavior.KeyboardFocusable = enabled && focusable && input.KeyboardFocusable.Or(true);
                behavior.KeyboardActivatable = *behavior.KeyboardFocusable && input.KeyboardActivatable.Or(false);
                behavior.CaptureTab = *behavior.KeyboardFocusable && input.CaptureTab.Or(false);
                behavior.SkipTabOrder = behavior.SkipTabOrder.Or(false) || input.SkipTabOrder.Or(false);
                behavior.SuppressHoverOverlay = !*behavior.Hoverable || behavior.SuppressHoverOverlay.Or(input.SuppressHoverOverlay.Or(false));
                behavior.SuppressPressedOverlay = behavior.SuppressPressedOverlay.Or(input.SuppressPressedOverlay);
                behavior.SuppressKeyboardFocusRing = input.SuppressKeyboardFocusRing;
                behavior.TouchAction = input.TouchAction;
                target.Style.Cursor = options.Style.Cursor;
            }

            Element& OpenTab(State* state, u32 index)
            {
                BarBuild& b = *state->Frame.Bar;
                const Options& options = state->Frame.Style;
                const BarMetrics& m = b.Metrics;
                const Item& item = b.Tabs[index];
                const bool vertical = m.TabAxis.Vertical;
                const bool active = b.ActiveIndex == (i32)index;
                const bool lifted = state->Drag.Core.SourceIndex == index;
                const bool iconOnly = m.RenderCollapsed || (!vertical && item.Pinned && item.Icon);
                const bool fitLabel = !vertical && item.Pinned && !iconOnly;
                const Color text = Theme::GetColor(Theme::ColorToken::Text);
                const Color label = active ? options.Tab.ActiveTextColor.Or(text) : options.Tab.TextColor.Or(text);
                const Color icon = options.Tab.IconColor.Or(label);
                b.Context = { label, active ? options.Tab.ActiveIconColor.Or(icon) : icon, m.TabIconSize,
                    active, m.Disabled || item.Disabled, iconOnly };

                Padding pad = m.TabPad;
                if (vertical && !iconOnly && item.Icon)
                {
                    const auto tw = Renderer::MeasureIcon(item.Icon, m.TabIconSize);
                    if (m.TabHeight > tw.Natural.Width) pad.Left = SquareIconInset(m.TabHeight, tw.Natural.Width);
                }
                Color bg = active ? options.Tab.ActiveBackgroundColor.Or(Theme::GetColor(Theme::ColorToken::Background)) : options.Tab.BackgroundColor.Or(Color{});
                const bool needsLiftFill = lifted && bg.A < 255;
                if (needsLiftFill) bg = options.Bar.BackgroundColor.Or(Theme::GetColor(Theme::ColorToken::Surface));
                const Size width = iconOnly ? SizePixels(m.TabHeight) : vertical ? SizeFill() : fitLabel ? SizeFit() : SizePixels(m.MinTabWidth);
                ElementOptions o = Chrome::Control()
                    .Margin(options.Tab.Margin.Or(Margin{})).Row().Gap(0).AlignItems(AlignItems::Center)
                    .RenderBackground(Rendering::RenderTabBackground).BackgroundColor(bg)
                    .BorderRadius(ResolveTabCornerRadius(options, m, active))
                    .Layer(lifted ? Layer::Drag : active ? Layer::Raised : Layer::Normal)
                    .Selected(active).SkipTabOrder((i32)index != b.TabStop || b.Context.Disabled)
                    .Disabled(item.Disabled && !m.Disabled)
                    .Padding(iconOnly ? Padding(0) : pad).Width(width)
                    .Height(iconOnly ? SizePixels(m.TabHeight) : SizeFit())
                    .MinWidth(vertical || item.Pinned ? SizeFit() : SizePixels(m.ShrinkTabWidth))
                    .MinHeight(iconOnly ? SizeFit() : SizePixels(m.TabHeight))
                    .FlexShrink(vertical || item.Pinned ? 0 : 1)
                    .Overflow(vertical ? Overflow::Visible : Overflow::Hidden)
                    .JustifyContent(iconOnly ? JustifyContent::Center : JustifyContent::SpaceBetween);
                if (active || b.Context.Disabled) o.SuppressHoverOverlay().SuppressPressedOverlay();
                if (b.DragAllowed() && !item.Disabled) o.Draggable(DragMode::Threshold);
                if (lifted) o.Opacity(1.0f - b.HideT);
                ApplyInteraction(o, options, true);

                Element& tab = BeginContainer<ItemResult>(KeyedID(S("__tabs_item"), item.StableID), o);
                tab.DataAs<ItemResult>().IsLifted = needsLiftFill;
                if (m.ShowCoverStrip && lifted && !active && b.HideT < 1.0f)
                    state->Frame.Root->DataAs<Result>().LiftedTabElementID = tab.ID;

                b.Body = &tab;
                if (!iconOnly)
                {
                    b.Body = &BeginContainer(S("__tabs_lbl"), ElementOptions{}
                        .Width(fitLabel ? SizeFit() : SizePixels(0)).Height(SizeFit()).MaxWidth(SizePixels(m.MaxLabelWidth)).FlexGrow(1)
                        .Row().AlignItems(AlignItems::Center).Gap(m.LabelGap).Overflow(Overflow::Hidden));
                }
                return tab;
            }

            bool BuildCloseButton(const Options& options, const BarMetrics& m, const Item& item)
            {
                if (!options._ShowCloseButtons || !IsClosable(item)) return false;

                Button::Options closeOpts = Button::Options{}.Ghost()
                    .Padding(m.ClosePad).Margin(Margin(0, 0, 0, m.TabPad.Right))
                    .BorderRadius(options.CloseButton.BorderRadius.Or(BorderRadius(Theme::CornerRadius(2))))
                    .FlexShrink(0).AlignSelf(AlignSelf::Center)
                    .FontColor(options.CloseButton.IconColor.Or(Theme::GetColor(Theme::ColorToken::Text)))
                    .FontSize(m.CloseIconSize);
                ApplyInteraction(closeOpts, options, false);
                return Button::BuildIcon(S("__tabs_close"), IconId::Close, closeOpts).Activated();
            }

            void FitBarHeight(BarMetrics& m, u16 barHeight, bool hasCustomBarPad)
            {
                Padding& bar = m.BarPad;
                Padding& tab = m.TabPad;
                const u16 reservedV = m.ShowCoverStrip ? bar.Bottom : (hasCustomBarPad ? (u16)(bar.Top + bar.Bottom) : (u16)0);
                const u16 room = barHeight > reservedV ? (u16)(barHeight - reservedV) : 0;

                if (room < m.TabContentMinHeight + tab.Top + tab.Bottom)
                {
                    const u16 slack = room > m.TabContentMinHeight ? (u16)(room - m.TabContentMinHeight) : 0;
                    tab.Top = (u16)(slack / 2);
                    tab.Bottom = (u16)(slack - tab.Top);
                }

                const u16 tabHeight = (u16)(m.TabContentMinHeight + tab.Top + tab.Bottom);
                const u16 freeV = room > tabHeight ? (u16)(room - tabHeight) : 0;
                if (m.ShowCoverStrip) bar.Top = freeV;
                else if (!hasCustomBarPad)
                {
                    bar.Top = (u16)(freeV / 2);
                    bar.Bottom = (u16)(freeV - bar.Top);
                }
            }

            Padding DefaultBarPadding(const Padding& insets, u16 gap, bool isVertical, bool showCoverStrip = true)
            {
                if (isVertical) return Padding((u16)(insets.Top + gap), 0, insets.Top, insets.Left);
                return Padding(insets.Top, (u16)(insets.Left + gap), showCoverStrip ? (u16)0 : insets.Top, (u16)(insets.Left + gap));
            }

            BarMetrics ResolveMetrics(State* state, const Options& options)
            {
                const bool isVertical = (options._Orientation == Orientation::Vertical);
                const ControlMetrics metrics = GetControlMetrics(options._Size);
                const Padding insets = metrics.Padding;

                BarMetrics m;
                m.TabAxis = Axis(options._Orientation);
                m.Disabled = options.Behavior.Disabled.Or(false);
                m.ShowCoverStrip = options._ShowCoverStrip;

                m.Gap = options.Bar.Gap.Or(metrics.Gap);
                m.LabelGap = metrics.Gap;
                m.BorderRadius = metrics.CornerRadius;
                m.MinTabWidth = options.Tab.HorizontalMinWidth.Or(Sp(c_minTabWidthDesign));
                m.ShrinkTabWidth = min(m.MinTabWidth, options.Tab.HorizontalShrinkWidth.Or(Sp(c_shrinkTabWidthDesign)));
                m.MaxLabelWidth = options.Tab.MaxLabelWidth.Or(Sp(c_maxLabelWidthDesign));
                m.TabIconSize = options.Tab.IconSize.Or((u16)Theme::FontSize());
                m.TabContentMinHeight = metrics.Height - insets.Top - insets.Bottom;

                m.BarPad = options.Bar.Padding.Or(options.Layout.Padding.Or(DefaultBarPadding(insets, m.Gap, isVertical, m.ShowCoverStrip)));
                m.TabPad = options.Tab.Padding.Or(insets);
                if (!isVertical && options.Bar.Height)
                    FitBarHeight(m, *options.Bar.Height, options.Bar.Padding || options.Layout.Padding);
                m.TabHeight = (u16)(m.TabContentMinHeight + m.TabPad.Top + m.TabPad.Bottom);

                if (options._ShowCloseButtons)
                {
                    m.CloseIconSize = options.CloseButton.IconSize.Or(Em(Theme::Type::Caption));
                    const auto icon = Renderer::MeasureIcon(IconId::Close, m.CloseIconSize);
                    m.ClosePad = options.CloseButton.Padding.Or(FitAffixPadding(icon.Natural.Width, icon.LineBox.Height, insets.Top, m.TabContentMinHeight));
                    if (!options.Tab.Padding)
                    {
                        const u16 closeBox = (u16)(icon.LineBox.Height + m.ClosePad.Top + m.ClosePad.Bottom + c_controlBorderFrame);
                        const u16 slack = m.TabContentMinHeight > closeBox ? (u16)((m.TabContentMinHeight - closeBox) / 2u) : 0;
                        m.TabPad.Right = min(m.TabPad.Right, (u16)(m.TabPad.Top + slack));
                    }
                }

                if (m.ShowCoverStrip)
                {
                    const Margin margin = options.Content.Margin.Or(Margin{});
                    const BorderRadius corners = ContentCorners(options);
                    const u16 shoulder = min(Chrome::LargestCorner(ResolveTabCornerRadius(options, m, true)), (u16)(m.TabHeight / 2));
                    auto reserve = [shoulder](u16& pad, u16 edge, u16 radius) {
                        pad = max(pad, (u16)((edge == MarginAuto ? 0 : edge) + radius + shoulder));
                    };
                    if (isVertical)
                    {
                        reserve(m.BarPad.Top, margin.Top, corners.TopLeft);
                        if (!options._ShowNewTabButton) reserve(m.BarPad.Bottom, margin.Bottom, corners.BottomLeft);
                    }
                    else
                    {
                        reserve(m.BarPad.Left, margin.Left, corners.TopLeft);
                        if (!options._ShowNewTabButton) reserve(m.BarPad.Right, margin.Right, corners.TopRight);
                    }
                }

                ResolveRail(state, options, m);
                if (options._ShowNewTabButton)
                {
                    m.NewTabIconSize = options.NewTabButton.IconSize.Or(Sp(Theme::Spacing::L));
                    if (options.NewTabButton.Padding) m.NewTabPad = *options.NewTabButton.Padding;
                    else if (isVertical) m.NewTabPad = m.RenderCollapsed ? Padding(insets.Top) : Padding(insets.Top, insets.Top, insets.Top, insets.Left);
                    else
                    {
                        const auto icon = Renderer::MeasureIcon(options.NewTabButton.Icon, m.NewTabIconSize);
                        m.NewTabPad = SquareIconPadding(icon.Natural.Width, icon.LineBox.Height, insets.Top);
                    }
                }
                return m;
            }

            Element& OpenBar(const Options& options, const BarMetrics& m)
            {
                const bool isVertical = m.TabAxis.Vertical;
                const Padding barPad(isVertical && m.ShowCoverStrip ? m.BarPad.Top : 0, m.BarPad.Right, m.DetachedHorizontal() ? 0 : m.BarPad.Bottom, m.BarPad.Left);

                ElementOptions o;
                o.Padding(barPad).Gap(m.Gap).Layer(Layer::Raised);
                if (isVertical)
                {
                    o.Column().Width(SizePixels(m.RailWidth)).Height(SizeFill()).Overflow(Overflow::Visible);
                }
                else
                {
                    o.Row().Width(SizeFill()).AlignItems(AlignItems::Center).Overflow(Overflow::Hidden)
                        .Height(options.Bar.Height ? SizePixels(*options.Bar.Height) : SizeFit())
                        .MinHeight(options.Bar.Height ? SizeFit() : SizePixels((u16)(m.BarPad.Top + m.BarPad.Bottom + m.TabHeight)));
                }
                o.Style.BackgroundColor = options.Bar.BackgroundColor;
                o.Behavior.MouseClickable = options._BarRightClickable && options.Behavior.MouseClickable.Or(true);
                o.Behavior.ArrowNav = options.Behavior.ArrowNav.Or(isVertical ? ArrowNav::Vertical : ArrowNav::Horizontal);

                return BeginContainer(S("__tabs_bar"), o);
            }

            Element& OpenList(const BarMetrics& m)
            {
                const Padding listPad(m.TabAxis.Vertical && m.ShowCoverStrip ? 0 : m.BarPad.Top, 0, m.DetachedHorizontal() ? m.BarPad.Bottom : 0, 0);
                ElementOptions o;
                o.Padding(listPad).Gap(m.Gap).Overflow(Overflow::Auto).HideScrollbar();
                if (m.TabAxis.Vertical)
                    o.Column().AlignItems(AlignItems::Start).Width(SizeFill()).Height(SizePixels(0)).FlexGrow(1);
                else
                    o.Row().Height(SizeFit()).AlignSelf(m.ShowCoverStrip ? AlignSelf::End : AlignSelf::Center).FlexGrow(0);
                return BeginContainer(S("__tabs_scroll"), o);
            }

            void BuildNewTabDivider(const Options& options, const BarBuild& bar)
            {
                if (!options._ShowNewTabDivider || !bar.Count || bar.ActiveIndex == (i32)bar.Count - 1) return;

                const BarMetrics& m = bar.Metrics;
                const u16 margin = options.Tab.Margin.Or(Margin{}).Right;
                u16 tabInset = (u16)((margin == MarginAuto ? 0 : margin) + m.TabPad.Right);
                if (options._ShowCloseButtons && IsClosable(bar.Tabs[bar.Count - 1]))
                    tabInset = (u16)(tabInset + c_controlBorderWidth + m.ClosePad.Right);
                const u16 glyphInset = (u16)(c_controlBorderWidth + m.NewTabPad.Left);
                const Margin centring(0, tabInset > glyphInset ? (u16)(tabInset - glyphInset) : 0,
                                      0, glyphInset > tabInset ? (u16)(glyphInset - tabInset) : 0);
                Divider(S("__tabs_newtab_divider"), DividerOptions{}.Vertical().Height(SizePixels(m.TabContentMinHeight)).Margin(centring));
            }

            Element* BuildNewTabArea(State* state)
            {
                const Options& options = state->Frame.Style;
                if (!options._ShowNewTabButton) return nullptr;
                BarBuild& bar = *state->Frame.Bar;
                const BarMetrics& m = bar.Metrics;
                Button::Options o = Button::Options{}.Ghost().Padding(m.NewTabPad).FlexShrink(0)
                    .BorderRadius(options.NewTabButton.BorderRadius.Or(BorderRadius(m.BorderRadius)))
                    .FontColor(options.NewTabButton.IconColor.Or(Theme::GetColor(Theme::ColorToken::Text)))
                    .FontSize(m.NewTabIconSize);
                ApplyInteraction(o, options, true);
                if (m.TabAxis.Vertical)
                {
                    const bool collapsed = m.RenderCollapsed;
                    o.Margin(collapsed ? Margin{} : Margin(0, Sp(Theme::Spacing::XS), 0, 0))
                        .Border(Border{ 0 }).Width(collapsed ? SizeFit() : SizeFill())
                        .AlignSelf(collapsed ? AlignSelf::Center : AlignSelf::Auto)
                        .JustifyContent(collapsed ? JustifyContent::Center : JustifyContent::Start);
                }
                else
                {
                    BeginContainer(S("__tabs_newtab_group"), ElementOptions{}
                        .Width(SizeFit()).Height(SizePixels(m.TabHeight)).Row().AlignItems(AlignItems::Center)
                        .AlignSelf(AlignSelf::End).Gap(m.Gap).FlexShrink(0));
                    BuildNewTabDivider(options, bar);
                    o.AlignSelf(AlignSelf::Center);
                }

                const auto button = Button::BuildIcon(S("__tabs_newtab"), options.NewTabButton.Icon, o);
                bar.Result.NewTabClicked = button.Activated();
                if (m.TabAxis.Vertical) return button.Box;

                Element* group = EndContainer().Box;
                Drag::AnimateNewTab(state, group);
                return group;
            }

            void ResolveGeometry(State* state, const Element* newTab)
            {
                BarGeometry& geometry = state->Frame.Bar->Result.Geometry;
                geometry.BarID = state->BarElementID;
                geometry.ListID = state->ListElementID;
                geometry.Bar = GetElement(geometry.BarID)->Geometry.BorderRect;
                Element* list = GetElement(geometry.ListID);
                geometry.List = list->Geometry.BorderRect;
                const Axis axis = state->Frame.Bar->Metrics.TabAxis;
                i32 end = axis.MainStart(geometry.List);
                for (Element* tab = FirstChildOf(list); tab; tab = NextSiblingOf(tab))
                {
                    end = max(end, axis.MainEnd(tab->Geometry.BorderRect));
                }
                end = min(end, axis.MainEnd(geometry.List));
                if (newTab) end = max(end, axis.MainEnd(newTab->Geometry.BorderRect));
                geometry.ContentEnd = end;
            }

            void RevealActiveTab(State* state)
            {
                const BarBuild& b = *state->Frame.Bar;
                if (!b.HasActive()) return;
                // Build sees the previous layout. Recheck after resize without undoing manual scrolling.
                const Size32 window = GetWindowSize();
                if (b.ActiveFresh || window.Width != state->Window.Width || window.Height != state->Window.Height)
                    RequestNextFrame(FrameReason::Layout);
                state->Window = window;
                const Axis axis = b.Metrics.TabAxis;
                const Rect32 view = GetElement(state->ListElementID)->Geometry.ContentRect;
                const i32 extent = axis.MainEnd(view) - axis.MainStart(view);
                if (!b.ActiveFresh && b.ActiveKey() == state->ActiveKey && extent == state->ViewportExtent) return;
                state->ViewportExtent = !b.ActiveFresh && ScrollIntoView(b.ActiveTab()->ID, state->ListElementID) ? extent : -1;
            }
        }

        namespace Shortcuts
        {
            constexpr i32 Step(const Item* tabs, u32 count, i32 activeIndex, i32 delta, bool wrap)
            {
                i32 index = activeIndex;
                if (index < 0) index = delta > 0 ? -1 : (i32)count;
                if (!tabs && index >= (i32)count) index = delta > 0 ? (i32)count - 1 : (i32)count;
                for (u32 n = 0; n < count; ++n)
                {
                    index += delta;
                    if (wrap) index = (index + (i32)count) % (i32)count;
                    else if (index < 0 || index >= (i32)count)
                    {
                        // The standalone API clamps; a bar reports no selection at the boundary.
                        return tabs ? -1 : index - delta;
                    }
                    if (!tabs || !tabs[index].Disabled) return index;
                }
                return -1;
            }

            constexpr i32 NumberedTabIndex(u32 count, u32 number)
            {
                const i32 target = number == Input::Builtins::SelectTabCount ? (i32)count - 1 : (i32)number - 1;
                return target < (i32)count ? target : -1;
            }

            static_assert(Step(nullptr, 3, 0, -1, true) == 2);
            static_assert(Step(nullptr, 3, 0, -1, false) == 0);
            static_assert(Step(nullptr, 3, 2, 1, true) == 0);
            static_assert(Step(nullptr, 3, 2, 1, false) == 2);
            static_assert(NumberedTabIndex(7, 8) == -1);
            static_assert(NumberedTabIndex(3, 9) == 2);

            bool ConsumeTabAction(Input::ActionHandle action)
            {
                for (Event* evt = nullptr; NextEvent(&evt);)
                {
                    if (evt->Action != action) continue;
                    ConsumeEvent(evt);
                    return true;
                }
                return false;
            }

            bool OwnsHotkeys(const Element* root)
            {
                if (!IsInActiveFocusScope(root)) return false;
                for (const Element* element = GetElement(GetKeyboardFocus().TargetID); element; element = LogicalParentOf(element))
                {
                    if (element->Is<Result>()) return element == root;
                }
                return true;
            }

            i32 Consume(const Item* tabs, u32 count, i32 activeIndex, HotKeys hotkeys)
            {
                if (count == 0 || !hotkeys._Enabled) return -1;

                if (ConsumeTabAction(Input::Builtins::PreviousTab)) return Step(tabs, count, activeIndex, -1, hotkeys._Wrap);
                if (ConsumeTabAction(Input::Builtins::NextTab)) return Step(tabs, count, activeIndex, 1, hotkeys._Wrap);

                for (u32 number = 1; number <= Input::Builtins::SelectTabCount; number++)
                {
                    const i32 target = NumberedTabIndex(count, number);
                    if (target < 0 || (tabs && tabs[target].Disabled)) continue;
                    if (ConsumeTabAction(Input::Builtins::SelectTab[number - 1])) return target;
                }
                return -1;
            }

            void Process(State* state)
            {
                const Options& options = state->Frame.Style;
                BarBuild& bar = *state->Frame.Bar;
                if (!options.HotKeys._Enabled || bar.Metrics.Disabled || state->Drag.Core.Active()) return;
                if (!OwnsHotkeys(state->Frame.Root)) return;

                BarResult& result = bar.Result;
                if (options._ShowNewTabButton && ConsumeTabAction(Input::Builtins::NewTab)) result.NewTabClicked = true;
                const i32 selected = Consume(bar.Tabs, bar.Count, bar.ActiveIndex, options.HotKeys);
                if (selected >= 0 && result.ClickedIndex < 0) result.ClickedIndex = selected;
                if (options._ShowCloseButtons && bar.HasActive() && IsClosable(bar.Tabs[bar.ActiveIndex])
                    && ConsumeTabAction(Input::Builtins::CloseTab) && result.ClosedIndex < 0)
                {
                    result.ClosedIndex = bar.ActiveIndex;
                }
            }
        }

        SString Initial(SString label)
        {
            const SChar* chars = SString_Cstr(label);
            const u32 length = SString_IsEmpty(label) ? 0 : SString_Length(label);
            u32 i = 0;
            while (i < length && SChar_IsSpaceAscii(chars[i])) ++i;
            if (i == length) return SString_Literal(GetArena(), S("?"));

            const u32 cluster = Emoji::MatchEmojiCluster(chars, length, i);
            if (cluster) return SString_Make(GetArena(), cluster + 1, chars + i, cluster);
            if (SChar_IsHighSurrogate(chars[i]) && i + 1 < length && SChar_IsLowSurrogate(chars[i + 1]))
                return SString_Make(GetArena(), 3, chars + i, 2);
            const SChar initial = SChar_ToUpperAscii(chars[i]);
            return SString_Make(GetArena(), 2, &initial, 1);
        }

        i32 FindTabIndexByStableID(const Item* tabs, u32 count, u32 stableID)
        {
            for (u32 i = 0; i < count; ++i) if (tabs[i].StableID == stableID) return (i32)i;
            return -1;
        }

        void UpdateSelection(State* state, const BarBuild& bar)
        {
            const Options& options = state->Frame.Style;
            const u32 previous = state->ActiveKey;
            const u32 seeded = state->SeededKey;
            state->ActiveKey = bar.ActiveKey();
            state->SeededKey = 0;
            if (!options._AnimateTransitions || bar.Snap) return;

            // A click can change the page this frame, before the caller supplies the new index.
            const i32 clicked = bar.Result.ClickedIndex;
            if (clicked >= 0 && clicked != bar.ActiveIndex)
            {
                SeedTransition(&state->Content, clicked > bar.ActiveIndex ? 1 : -1, options._Orientation);
                state->SeededKey = bar.Tabs[clicked].StableID;
            }
            else if (previous && state->ActiveKey && state->ActiveKey != previous && state->ActiveKey != seeded)
            {
                const i32 from = FindTabIndexByStableID(bar.Tabs, bar.Count, previous);
                SeedTransition(&state->Content, bar.ActiveIndex > from ? 1 : -1, options._Orientation);
            }
        }

        Result::Data& PublishRootData(State* state, const BarBuild& b)
        {
            auto& data = state->Frame.Root->DataAs<Result>();
            data.Count = b.Count;
            data.ActiveIndex = b.ActiveIndex;
            data.ActiveKey = b.ActiveKey();
            return data;
        }

        i32 TabStop(const BarBuild& bar)
        {
            if (bar.HasActive() && !bar.Tabs[bar.ActiveIndex].Disabled) return bar.ActiveIndex;
            for (u32 i = 0; i < bar.Count; ++i)
                if (!bar.Tabs[i].Disabled) return (i32)i;
            return -1;
        }

        void PublishActiveTab(State* state, const BarBuild& b)
        {
            const Element* active = b.ActiveTab();
            if (!active) return;
            auto& strip = state->Frame.Root->DataAs<Result>();
            strip.ActiveTabElementID = active->ID;
            strip.ActiveBgColor = active->Style.BackgroundColor;
            strip.ActiveCornerRadius = active->Style.BorderRadius;
            if (state->Drag.Core.SourceIndex == b.ActiveIndex) strip.HideT = b.HideT;
        }
    }

    HitTestResult HitTestBar(const State* state, Point32 point)
    {
        HitTestResult result = {};
        if (!state) return result;

        Layer top = Layer::Normal;
        i32 index = 0;
        for (Element* tab = FirstChildOf(GetElement(state->ListElementID)); tab; tab = NextSiblingOf(tab), ++index)
        {
            if (tab->Style.Layer < top || !PointHitsElement(tab, point)) continue;
            top = tab->Style.Layer;
            result.Index = index;
        }
        if (result.Index < 0) result.OnBar = PointHitsElement(GetElement(state->BarElementID), point);
        return result;
    }

    u16 DefaultBarHeight(Opt<ComponentSize> size)
    {
        const ControlMetrics metrics = GetControlMetrics(size);
        const Padding barPad = BarLayout::DefaultBarPadding(metrics.Padding, metrics.Gap, false);
        return (u16)(barPad.Top + barPad.Bottom + metrics.Height);
    }

    void SeedTransition(ContentTransition* transition, i32 direction, Orientation orientation)
    {
        if (!transition || direction == 0) return;
        transition->_Vertical = (orientation == Orientation::Vertical);

        transition->Distance = (direction > 0 ? 1.0f : -1.0f) * Sp(Theme::Spacing::M);
        Animation::From(&transition->Progress, 0.0f, 1.0f, Motion::Enter);
    }

    Element& BeginTransition(ContentTransition* transition, const SChar* id, const ElementOptions& options)
    {
        Element& container = BeginContainer(id, options);
        if (!transition) return container;

        const f32 progress = Animation::To(&transition->Progress, 1.0f, Motion::Enter);
        const f32 offset = transition->Distance * (1.0f - progress);

        ElementOptions wrapperOpts = ElementOptions{}.Width(SizeFill()).Height(SizeFill()).Opacity(progress);
        wrapperOpts.Layout.Direction = options.Layout.Direction;
        wrapperOpts.Layout.RowGap = options.Layout.RowGap;
        wrapperOpts.Layout.ColumnGap = options.Layout.ColumnGap;
        wrapperOpts.Layout.JustifyContent = options.Layout.JustifyContent;
        wrapperOpts.Layout.AlignItems = options.Layout.AlignItems;
        wrapperOpts.Layout.AlignContent = options.Layout.AlignContent;
        wrapperOpts.Layout.Wrap = options.Layout.Wrap;
        wrapperOpts.Layout.Reverse = options.Layout.Reverse;

        Element& wrapper = BeginContainer(S("__tabs_transition"), wrapperOpts);
        wrapper.VisualTransform = transition->_Vertical ? Transform32{ 0.0f, offset } : Transform32{ offset, 0.0f };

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
        return Shortcuts::Consume(nullptr, count, activeIndex, hotkeys);
    }

    State* MakeState() { return g_statePool.Alloc(); }

    void ReleaseState(State* state)
    {
        if (!state) return;
        CancelDrag(state->Drag.ElemID);
        g_statePool.Free(state);
    }

    Element& Begin(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!state || state->Frame.Root, S("Tabs: missing End"));
        const bool isVertical = (options._Orientation == Orientation::Vertical);

        // The outer box owns the surface. Only the bar's targets participate in navigation.
        ElementOptions rootOpts = options;
        rootOpts._Size = {};
        Internal::TakeFocusOptions(rootOpts.Behavior);
        rootOpts.Behavior.MouseClickable = {};
        rootOpts.Behavior.Hoverable = {};
        rootOpts.Behavior.Draggable = {};
        rootOpts.Behavior.ArrowNav = {};
        rootOpts.Layout.Width = options.Layout.Width.Or(SizeFill());
        rootOpts.Layout.Height = options.Layout.Height.Or(SizeFill());
        rootOpts.Layout.Direction = isVertical ? FlexDirection::Row : FlexDirection::Column;
        if (options._ShowCoverStrip && !rootOpts.Style.RenderForeground) rootOpts.Style.RenderForeground = Rendering::RenderCoverStrip;
        Element& root = BeginContainer<Result>(id, rootOpts);
        auto& data = root.DataAs<Result>();
        data = {};
        data.ShowCoverStrip = options._ShowCoverStrip;
        data.IsVertical = isVertical;
        data.Collapsed = options._Collapsed;
        data.ActiveBorderColor = options.Tab.ActiveBorderColor;
        state->Frame = { .Root = &root, .Style = options };
        if (root.Behavior.Disabled) state->Frame.Style.Behavior.Disabled = true;
        return root;
    }

    Element& BeginBar(State* state, const Item* tabs, u32 count, i32 activeIndex)
    {
        S_FAIL_IF(!state || !state->Frame.Root || GetCurrentParent() != state->Frame.Root || state->Frame.Bar,
            S("Tabs: BeginBar requires an open tab group"));
        const Options& options = state->Frame.Style;
        S_FAIL_IF(count && !tabs);
        BarBuild& b = *SArena_Push<BarBuild>(GetArena());
        state->Frame.Bar = &b;
        b.Tabs = tabs;
        b.Count = count;
        b.ActiveIndex = activeIndex;
        b.TabStop = TabStop(b);
        b.TabElements = count ? SArena_PushArrayRaw<Element*>(GetArena(), count) : nullptr;
        b.Metrics = BarLayout::ResolveMetrics(state, options);
        Result::Data& root = PublishRootData(state, b);
        Element& bar = BarLayout::OpenBar(options, b.Metrics);
        state->BarElementID = bar.ID;
        if (b.Metrics.ShowCoverStrip) root.BarElementID = bar.ID;
        Drag::Prepare(state);
        state->ListElementID = BarLayout::OpenList(b.Metrics).ID;
        return bar;
    }

    Element& BeginItem(State* state, u32 index)
    {
        S_FAIL_IF(!state || !state->Frame.Bar, S("Tabs: BeginItem without BeginBar"));
        BarBuild& b = *state->Frame.Bar;
        S_FAIL_IF(GetCurrentParent()->ID != state->ListElementID || b.Body || index != b.Next || index >= b.Count, S("Tabs: emit each tab once in order"));
        const Item& item = b.Tabs[index];
        S_FAIL_IF(!item.StableID, S("Tabs::Item::StableID must be non-zero"));
        Element& tabElement = BarLayout::OpenTab(state, index);
        auto& data = tabElement.DataAs<ItemResult>();
        if (b.Context.Active) b.ActiveFresh = !data.Built;
        data.Built = true;
        data.Label = CopyFrameString(item.Label);
        data.Key = item.StableID;
        data.Selected = b.Context.Active;
        data.Closable = IsClosable(item);
        data.Disabled = b.Context.Disabled;
        data.Pinned = item.Pinned;
        data.Reorderable = !data.Disabled && b.ReorderAllowed;
        data.TearOut = !data.Disabled && b.TearOutAllowed;
        b.TabElements[index] = &tabElement;
        return tabElement;
    }

    const ItemContext& GetItemContext(const State* state)
    {
        S_FAIL_IF(!state || !state->Frame.Bar || !state->Frame.Bar->Body, S("Tabs: no active item"));
        return state->Frame.Bar->Context;
    }

    ItemResult EndItem(State* state)
    {
        const ItemContext& context = GetItemContext(state);
        BarBuild& b = *state->Frame.Bar;
        S_FAIL_IF(GetCurrentParent() != b.Body, S("Tabs: unclosed item content"));
        const Options& options = state->Frame.Style;
        const u32 index = b.Next;
        const Item& item = b.Tabs[index];
        if (!context.IconOnly) EndContainer();
        const bool close = !context.IconOnly && BarLayout::BuildCloseButton(options, b.Metrics, item);
        const ItemResult tab = MakeResult<ItemResult>(EndContainer());
        b.Body = nullptr;
        ++b.Next;
        if (context.Disabled) return tab;

        const bool remove = options._ShowCloseButtons && tab.Keyboard.HasDelete();
        if (IsClosable(item) && (close || remove || (options._CloseOnMiddleClick && tab.MouseClicked(::Input::PointerButton::Middle))))
        {
            b.Result.ClosedIndex = (i32)index;
            CancelDrag(state->Drag.ElemID);
            state->Drag = {};
        }
        if (b.DragAllowed() && tab.DragStarted()) Drag::Begin(state, index);
        if (tab.Activated()) b.Result.ClickedIndex = (i32)index;
        if (tab.MouseClicked(::Input::PointerButton::Right)) b.Result.RightClickedIndex = (i32)index;
        return tab;
    }

    ItemResult BuildItem(State* state, u32 index)
    {
        BeginItem(state, index);
        const BarBuild& b = *state->Frame.Bar;
        const Item& item = b.Tabs[index];
        const ItemContext& ctx = b.Context;
        if (item.Icon)
            Icon(S("__icon"), item.Icon, IconOptions{}.FontColor(ctx.IconColor).FontSize(ctx.IconSize).FlexShrink(ctx.IconOnly ? 1 : 0));
        if (!ctx.IconOnly)
        {
            Text(S("__label"), item.Label, TextOptions{}.Height(SizeFit())
                .TextOverflow(state->Frame.Style.Tab.TextOverflow.Or(Renderer::TextOverflow::Ellipsis))
                .FontColor(ctx.TextColor).TextWrap(TextWrap::NoWrap));
        }
        else if (!item.Icon)
        {
            Text(S("__glyph"), Initial(item.Label), TextOptions{}.Width(SizeFit()).Height(SizeFit())
                .FontSize(ctx.IconSize).FontColor(ctx.IconColor).TextWrap(TextWrap::NoWrap));
        }
        return EndItem(state);
    }

    BarResult BuildBar(State* state, const Item* tabs, u32 count, i32 activeIndex)
    {
        BeginBar(state, tabs, count, activeIndex);
        for (u32 i = 0; i < count; ++i) BuildItem(state, i);
        return EndBar(state);
    }

    BarResult EndBar(State* state)
    {
        S_FAIL_IF(!state || !state->Frame.Bar, S("Tabs: EndBar without BeginBar"));
        BarBuild& b = *state->Frame.Bar;
        S_FAIL_IF(b.Body || b.Next != b.Count || GetCurrentParent()->ID != state->ListElementID, S("Tabs: incomplete bar"));
        const Options& options = state->Frame.Style;
        if (b.Metrics.ShowCoverStrip) PublishActiveTab(state, b);
        Drag::Finish(state);
        BarLayout::RevealActiveTab(state);
        EndContainer();
        const Element* newTab = BarLayout::BuildNewTabArea(state);

        ElementResult barResult = EndContainer();
        state->BarWasMouseOver = b.Metrics.TabAxis.Vertical && barResult.MouseOver();
        if (options._BarRightClickable) b.Result.BarRightClicked = barResult.MouseClicked(::Input::PointerButton::Right);
        Shortcuts::Process(state);
        BarLayout::ResolveGeometry(state, newTab);
        UpdateSelection(state, b);

        state->Frame.Bar = nullptr;
        return b.Result;
    }

    bool HasReservedHotkeyEvent()
    {
        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            for (const auto action : Input::Builtins::TabActions)
                if (evt->Action == action) return true;
        }
        return false;
    }

    Result End(State* state)
    {
        S_FAIL_IF(!state || !state->Frame.Root, S("Tabs: End without Begin"));
        S_FAIL_IF(state->Frame.Bar, S("Tabs: missing EndBar"));
        S_FAIL_IF(state->Frame.ContentBody, S("Tabs: missing EndContent"));
        S_FAIL_IF(GetCurrentParent() != state->Frame.Root, S("Tabs: out-of-order End"));

        state->Frame = {};

        return MakeResult<Result>(EndContainer());
    }

    Element& BeginContent(State* state, const SChar* id, const ElementOptions& options)
    {
        S_FAIL_IF(!state || !state->Frame.Root || GetCurrentParent() != state->Frame.Root || state->Frame.Bar || state->Frame.ContentBody,
            S("Tabs: BeginContent requires an open tab group"));
        const Options& style = state->Frame.Style;
        ElementOptions defaults = Chrome::Panel().Width(SizeFill()).Height(SizeFill()).Overflow(Overflow::Hidden)
            .Margin(style.Content.Margin.Or(Margin{})).BorderRadius(BarLayout::ContentCorners(style))
            .BackgroundColor(Theme::GetColor(Theme::ColorToken::Background));
        Element& page = BeginTransition(style._AnimateTransitions ? &state->Content : nullptr, id, options.WithDefaults(defaults));
        state->Frame.ContentBody = GetCurrentParent();
        return page;
    }

    ElementResult EndContent(State* state)
    {
        S_FAIL_IF(!state || !state->Frame.ContentBody, S("Tabs: EndContent without BeginContent"));
        S_FAIL_IF(GetCurrentParent() != state->Frame.ContentBody, S("Tabs: unclosed or out-of-order content"));
        state->Frame.ContentBody = nullptr;
        return EndTransition(&state->Content);
    }
}
