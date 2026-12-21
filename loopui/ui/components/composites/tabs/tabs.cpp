#include "loopui/pch.h"
#include "loopui/core/emoji_internal.h"
#include "loopui/core/utils.h"
#include "loopui/ui/components/composites/tabs/tabs.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/id_table.h"
#include "loopui/ui/components/internal/reorder_core.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/divider.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/settings.h"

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
            f32 StateMs = 0.0f;

            Padding BarPad;
            Padding TabPad;
            Padding ClosePad;

            u16 Gap = 0;
            u16 LabelGap = 0;
            u16 OverflowFadeWidth = 0;
            u16 ActionSize = 0;
            u16 BorderRadius = 0;
            u16 MinTabWidth = 0;
            u16 ShrinkTabWidth = 0;
            u16 MaxLabelWidth = 0;
            u16 TabHeight = 0;
            u16 TabIconSize = 0;
            u16 CloseIconSize = 0;

            u16 RailWidth = 0;
            f32 RailLabelOpacity = 1.0f;
            u8 RenderCollapsed : 1 = false;
        };

        struct TabSlot
        {
            u32 Key = 0;
            SString Label = {};
            ElementID ID = {};
            u64 ExitStart = 0;
            u16 Width = 0;
            f32 InitialPresence = 0.0f;
            f32 Opacity = 1.0f;
            Color Fill = {};
            Color TextColor = {};
            Icons::Icon Icon = {};
            Color IconColor = {};
            bool IconOnly = false;
            bool ShowClose = false;
        };

        struct BarBuild
        {
            const Item* Tabs = nullptr;
            u32 Count = 0;
            i32 ActiveIndex = -1;
            Element** TabElements = nullptr;
            ReorderCore::Item* DragItems = nullptr;
            f32 HideT = 0.0f;
            f32 DropShift = 0.0f;
            u8 Snap : 1 = false;
            u8 ActiveFresh : 1 = false;
            u8 ReorderAllowed : 1 = false;
            u8 TearOutAllowed : 1 = false;
            u8 AnimateItems : 1 = false;
            u8 Reflowing : 1 = false;
            i32 TailSpace = 0;
            TabSlot* Slot = nullptr;
            TabSlot* SlotEnd = nullptr;

            BarMetrics Metrics = {};
            BarResult Result = {};
            ItemContext Context = {};
            i32 TabStop = -1;
            u32 Next = 0;
            Element* Body = nullptr;

            bool HasActive() const { return ActiveIndex >= 0 && (u32)ActiveIndex < Count; }
            bool HasInactive() const { return Count > (HasActive() ? 1u : 0u); }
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
            f32 DropShift = 0.0f;
            Animation::Float HideAnim = {};
        };

        DragMachine Drag = {};
        u32 LiftKey = 0;
        Animation::Float Lift = {};

        struct CloseRun
        {
            u32 Count = 0;
            u32 Index = 0;
            u32 NextKey = 0;
            u16 Width = 0;
            i32 Reserve = 0;
            Animation::Float Release = {};
        } Closing;

        u32 ActiveKey = 0;
        u32 SeededKey = 0;
        i32 ViewportExtent = 0;
        Size32 Window = {};

        Animation::Float CollapseAnim = {};
        Animation::Float NewTabOffsetAnim = {};

        SArena* SlotArena = nullptr;
        TabSlot* Slots = nullptr;
        u32 SlotCount = 0;
        u32 SlotFrame = 0;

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
        void DestroyState(State* state) { SArena_Release(state->SlotArena); }
        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::Tabs::State");

        const Element* NearestTabGroup(const Element* element)
        {
            while (element && !element->Is<Result>()) element = VisualParentOf(element);
            return element;
        }

        bool CanBeginRegion(const State* state)
        {
            return state && state->Frame.Root && !state->Frame.Bar && !state->Frame.ContentBody
                && NearestTabGroup(GetCurrentParent()) == state->Frame.Root;
        }

        namespace Rendering
        {
            Color OutlineColor() { return Chrome::EdgeColor(Chrome::Edge::Quiet); }

            const Result::Data& StripData(const Element* target)
            {
                const Element* owner = NearestTabGroup(VisualParentOf(target));
                S_FAIL_IF(!owner, S("Tabs: target outside tab group"));
                return owner->DataAs<Result>();
            }

            const Element* CloseButton(const Element* tab)
            {
                const Element* child = LastChildOf(tab);
                return child && child->Is<Button::IconResult>() ? child : nullptr;
            }

            void RenderEmptyButton(Element* button)
            {
                const BorderRadius cr = button->Style.BorderRadius;
                Renderer::DrawBorder(button->Geometry.BorderRect, Theme::GetColor(Theme::ColorToken::Surface), OutlineColor(), 1, 1, 1, 1,
                    cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft);
            }

            void DrawTabState(const Element* target, i16 inset)
            {
                const auto& behavior = target->Behavior;
                if (!behavior.Hoverable || behavior.Disabled) return;
                f32 hover = 0.0f;
                if (!behavior.SuppressHoverOverlay)
                {
                    hover = target->State.SampleHotT();
                    if (const Element* close = CloseButton(target)) hover = min(1.0f, hover + close->State.EngagedT());
                }
                const f32 pressed = behavior.SuppressPressedOverlay ? 0.0f : target->State.SampleActiveT();
                if (hover <= 0.0f && pressed <= 0.0f) return;

                const Rect32 box = target->Geometry.BorderRect;
                const Rect32 fill{ box.Left + inset, box.Top + inset, box.Right - inset, box.Bottom - inset };
                BorderRadius corners = target->Style.BorderRadius;
                if (inset) corners = Internal::InsetCorners(corners, Border(inset));
                Chrome::DrawStateOverlays(fill, corners, target->Style.BackgroundColor, hover, pressed);
            }

            f32 SeparatorOpacity(const Element* target)
            {
                if (target->Behavior.Selected || target->Style.Layer == Layer::Drag || target->VisualTransform.TranslateX != 0.0f) return 0.0f;
                const Element* close = CloseButton(target);
                const f32 engaged = target->State.EngagedT() + (close ? close->State.EngagedT() : 0.0f);
                return max(0.0f, 1.0f - max(engaged, target->State.SampleFocusT())) * target->Style.Opacity;
            }

            void DrawSeparator(Rect32 box, const Element* left, const Element* right)
            {
                const f32 opacity = min(SeparatorOpacity(left), SeparatorOpacity(right));
                if (opacity > 0.0f) Renderer::FillRect(box, Theme::GetColor(Theme::ColorToken::BorderStrong).ScaleAlpha(0.7f * opacity));
            }

            void RenderTabBackground(Element* element)
            {
                DefaultRenderBackground(element);
                if (!element->DataAs<ItemResult>().IsLifted) return;
                const BorderRadius cr = element->Style.BorderRadius;
                Renderer::FillRect(element->Geometry.BorderRect, Theme::GetColor(Theme::ColorToken::Hover),
                    cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft);
            }

            void RenderTabForeground(Element* element)
            {
                const auto& strip = StripData(element);
                const Rect32 box = element->Geometry.BorderRect;
                const i16 border = strip.ShowCoverStrip ? 0 : 1;
                if (element->Behavior.Selected)
                {
                    if (!border) return;
                    const BorderRadius cr = element->Style.BorderRadius;
                    Renderer::DrawBorder(box, {}, strip.ActiveBorderColor.Or(OutlineColor()), border, border, border, border,
                        cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft);
                    return;
                }

                DrawTabState(element, border);
                if (!strip.ShowInactiveTabDividers) return;
                const Element* next = NextSiblingOf(element);
                if (!next || !next->Is<ItemResult>()) return;
                const i32 x = (box.Right + next->Geometry.BorderRect.Left) / 2;
                const i32 y = (box.Top + box.Bottom - strip.ActionSize) / 2;
                DrawSeparator({ x, y, x + 1, y + strip.ActionSize }, element, next);
            }

            constexpr i32 c_coverStripOverlapPx = 1;

            struct CoverStripGeom
            {
                Axis TabAxis{ Orientation::Horizontal };
                f32 MainStart = 0;
                f32 MainEnd = 0;
                f32 BodyStart = 0;
                f32 BodyEnd = 0;
                f32 PageEdge = 0;
                f32 Radius = 0;
                bool StartShoulder = false;
                bool EndShoulder = false;

                f32 Baseline() const { return PageEdge + c_coverStripOverlapPx; }
            };

            Rect32 InRootSpace(Rect32 r, const Element* element, const Element* root)
            {
                const i32 dx = element->Geometry.CumulativeScrollTransform.TranslateX - root->Geometry.CumulativeScrollTransform.TranslateX;
                const i32 dy = element->Geometry.CumulativeScrollTransform.TranslateY - root->Geometry.CumulativeScrollTransform.TranslateY;
                return { r.Left - dx, r.Top - dy, r.Right - dx, r.Bottom - dy };
            }

            void RenderNewTabDivider(Element* divider)
            {
                const Element* list = PrevSiblingOf(VisualParentOf(divider));
                const Rect32 view = list->Geometry.ContentRect;
                for (const Element* tab = LastChildOf(list); tab; tab = PrevSiblingOf(tab))
                {
                    const Rect32 box = InRootSpace(VisualBorder(tab), tab, list);
                    if (box.Left >= view.Right || box.Right <= view.Left) continue;
                    if (tab->Is<ItemResult>()) DrawSeparator(divider->Geometry.BorderRect, tab, NextSiblingOf(divider));
                    break;
                }
            }

            struct OverflowFade
            {
                u16 Left = 0;
                u16 Right = 0;
            };

            OverflowFade ListFade(const Element* list, i32 width)
            {
                if (!width || !list->Geometry.OverflowSize.Width) return {};
                const i32 left = list->Scroll.Transform.TranslateX;
                const i32 right = (i32)list->Geometry.OverflowSize.Width - left;
                return { (u16)min(width, max(0, left)), (u16)min(width, max(0, right)) };
            }

            // Bracket the list's children only. The fixed new-tab button is a sibling.
            void BeginListFade(Element* list)
            {
                if (!list->Geometry.OverflowSize.Width) return;
                const auto fade = ListFade(list, StripData(list).OverflowFadeWidth);
                Renderer::PushFadeClipRect(list->Geometry.ContentRect, fade.Left, fade.Right);
            }

            void EndListFade(Element* list)
            {
                if (list->Geometry.OverflowSize.Width) Renderer::PopClipRect();
            }

            Rect32 MainAxisClip(const Element* tab, const Element* root, const CoverStripGeom& g, OverflowFade fade)
            {
                const Rect32 clip = InRootSpace(tab->Geometry.ClipRect, tab, root);
                const Rect32 box = root->Geometry.BorderRect;
                i32 start = g.TabAxis.MainStart(clip);
                i32 end = g.TabAxis.MainEnd(clip);
                // Only a visible tab edge can extend its shoulder past the scroll viewport.
                const i32 reach = (i32)g.Radius + 1;
                if (!fade.Left && g.MainStart >= start) start -= reach;
                if (!fade.Right && g.MainEnd <= end) end += reach;
                return g.TabAxis.Vertical ? Rect32{ box.Left, start, box.Right, end } : Rect32{ start, box.Top, end, box.Bottom };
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
                    .BodyStart = (f32)axis.CrossStart(tr),
                    .BodyEnd = (f32)axis.CrossEnd(tr),
                    .PageEdge = (f32)(axis.Vertical ? tr.Right : barRect.Bottom),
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
                const f32 far = g.BodyStart, near = g.PageEdge;
                const f32 r = g.Radius, base = g.Baseline();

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
                    // Only the selected tab bridges the gap between the row and the page.
                    t.LineTo(s, g.BodyEnd);
                    t.LineTo(e, g.BodyEnd);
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
                const i32 crossLo = (i32)floorf(min(g.BodyStart, g.Baseline())) - 1;
                const i32 crossHi = (i32)ceilf(max(g.BodyStart, g.Baseline())) + 1;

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
                const Color borderColor = rd->ActiveBorderColor.Or(OutlineColor());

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
                const auto fade = ListFade(VisualParentOf(tab), rd->OverflowFadeWidth);
                Renderer::PushFadeClipRect(MainAxisClip(tab, element, g, fade), fade.Left, fade.Right);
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
                else if (drag.Core.DropIndex >= 0 && drag.Core.DropIndex < bar.Count &&
                    bar.Tabs[drag.Core.DropIndex].StableID == drag.Core.SourceKey)
                    bar.DropShift = drag.DropShift;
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
                bar.HideT = Animation::To(&drag.HideAnim, drag.Outside ? 1.0f : 0.0f, bar.Metrics.StateMs);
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
                state->LiftKey = bar.Tabs[index].StableID;
                Animation::From(&state->Lift, 0.0f, 1.0f, state->Frame.Style._AnimateTransitions ? Motion::Hover : 0.0f);
            }

            void UpdateLift(State* state)
            {
                if (!state->LiftKey) return;
                const f32 target = state->Drag.Core.Active() ? 1.0f : 0.0f;
                Animation::To(&state->Lift, target, state->Frame.Bar->Metrics.StateMs);
                if (state->Lift.Value == 0.0f && state->Lift.Finished) state->LiftKey = 0;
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
                    const auto& source = bar.DragItems[result.ReorderFromIndex];
                    const auto& anchor = bar.DragItems[result.ReorderToIndex];
                    state->Drag.DropShift = anchor.Start - source.Start + (move.After ? anchor.Extent - source.Extent : 0.0f);
                }
                else
                {
                    state->Drag = {};
                }
                UI::RequestNextFrame(UI::FrameReason::Input);
            }

            void AnimateTabs(const State& state, const BarBuild& bar)
            {
                const auto& drag = state.Drag;
                const bool arranged = drag.Core.Arranged();
                const auto arrangement = ReorderCore::Arrange(drag.Core, bar.DragModel());
                for (u32 i = 0; i < bar.Count; ++i)
                {
                    Element* tab = bar.TabElements[i];
                    auto& anim = tab->DataAs<ItemResult>().OffsetAnim;
                    if (bar.Snap)
                    {
                        // The committed model already moved the source. Ease only the
                        // distance left between its release position and its new slot.
                        const bool landing = bar.Tabs[i].StableID == state.LiftKey;
                        Animation::Snap(&anim, landing ? anim.Value - bar.DropShift : 0.0f);
                        tab->State.HotT = tab->State.ActiveT = 0.0f;
                        tab->State.HotSettling = tab->State.ActiveSettling = false;
                    }
                    if (!arranged && (!anim.Initialized || (anim.Finished && anim.Target == 0.0f)))
                        continue;
                    f32 offset = ReorderCore::DisplacementAt(arrangement, i);
                    if (arranged && drag.Outside && i > drag.Core.SourceIndex) offset = -(f32)(drag.TabMainSize + bar.Metrics.Gap);
                    const bool source = i == drag.Core.SourceIndex;
                    const f32 animated = Animation::To(&anim, offset, source ? 0.0f : bar.Metrics.StateMs);
                    tab->VisualTransform = bar.Metrics.TabAxis.MainTranslate(animated);
                    if (arranged) tab->Behavior.SuppressHoverOverlay = tab->Behavior.SuppressPressedOverlay = true;
                }
            }

            void AnimateNewTab(State* state, Element* group)
            {
                const BarBuild& bar = *state->Frame.Bar;
                const State::DragMachine& drag = state->Drag;
                const bool closing = drag.Core.Arranged() && drag.Outside;
                if (bar.Snap || bar.Reflowing) Animation::Snap(&state->NewTabOffsetAnim, 0.0f);
                const f32 offset = closing ? -(f32)(drag.TabMainSize + bar.Metrics.Gap) : 0.0f;
                const f32 animated = Animation::To(&state->NewTabOffsetAnim, offset, bar.Metrics.StateMs);
                group->VisualTransform = bar.Metrics.TabAxis.MainTranslate(animated);
            }

            void Finish(State* state)
            {
                BarBuild& bar = *state->Frame.Bar;
                if (state->Drag.Core.Active()) Process(state, bar);
                AnimateTabs(*state, bar);
            }
        }

        namespace Reflow
        {
            void HoldCloseTarget(State* state, u32 index, const Element& tab)
            {
                const BarBuild& bar = *state->Frame.Bar;
                if (bar.Metrics.TabAxis.Vertical || index + 1 >= bar.Count || !IsClosable(bar.Tabs[index + 1])) return;
                const Rect32 box = tab.Geometry.BorderRect;
                const i32 width = box.Right - box.Left;
                const Element* list = VisualParentOf(&tab);
                // A scrolled strip also needs room behind the last tab, or layout
                // clamps the scroll offset and moves every remaining close button.
                const i32 scroll = list->Scroll.Transform.TranslateX;
                if (width <= 0 || (!scroll && !state->Closing.NextKey && width == bar.Metrics.MinTabWidth)) return;
                const i32 spare = (i32)list->Geometry.OverflowSize.Width - scroll;
                const i32 reserve = scroll > 0 ? max(0, state->Closing.Reserve + width + bar.Metrics.Gap - spare) : 0;
                state->Closing = { bar.Count - 1, index, bar.Tabs[index + 1].StableID, (u16)width, reserve };
                Animation::Snap(&state->Closing.Release, 0.0f);
            }

            void UpdateCloseRun(State* state, BarBuild& bar, const Element& strip)
            {
                auto& run = state->Closing;
                if (!run.NextKey) return;
                const Options& options = state->Frame.Style;
                BarMetrics& m = bar.Metrics;
                if (m.TabAxis.Vertical || m.Disabled || !options._ShowCloseButtons || bar.Count != run.Count ||
                    bar.Tabs[run.Index].StableID != run.NextKey || !IsClosable(bar.Tabs[run.Index]) ||
                    (state->Window.Width && state->Window.Width != GetWindowSize().Width))
                {
                    run = {};
                    return;
                }

                if (!state->Drag.Core.Active() && (!PointHitsElement(&strip, GetMousePosition()) || run.Release.Target == 1.0f))
                {
                    Animation::To(&run.Release, 1.0f, options._AnimateTransitions ? Motion::Expand : 0.0f);
                    if (run.Release.Finished)
                    {
                        run = {};
                        return;
                    }
                }
                const u16 width = (u16)roundf(run.Width + (m.MinTabWidth - run.Width) * run.Release.Value);
                m.MinTabWidth = max(m.ShrinkTabWidth, min(m.MinTabWidth, width));
                bar.TailSpace = (i32)roundf(run.Reserve * (1.0f - run.Release.Value));
            }

            bool Matches(const State& state, const BarBuild& bar)
            {
                u32 item = 0;
                for (u32 i = 0; i < state.SlotCount; ++i)
                {
                    const auto& slot = state.Slots[i];
                    if (slot.ExitStart)
                    {
                        if (!bar.AnimateItems || Animation::Progress(slot.ExitStart, Motion::Exit) >= 1.0f) return false;
                        continue;
                    }
                    if (item == bar.Count || slot.Key != bar.Tabs[item].StableID ||
                        SStr_Compare(SString_Cstr(slot.Label), SString_Cstr(bar.Tabs[item].Label)) != 0) return false;
                    ++item;
                }
                return item == bar.Count;
            }

            // Leave each exit after its surviving left neighbour, even if new tabs
            // were inserted in the same frame. Reopening reverses an unfinished exit.
            void Rebuild(State* state, const BarBuild& bar)
            {
                const u32 oldCount = bar.AnimateItems ? state->SlotCount : 0;
                TabSlot* slots = SArena_PushArrayRaw<TabSlot>(GetArena(), (size_t)bar.Count + oldCount);
                IdTable live = IdTableIn(GetArena());
                if (oldCount)
                    for (u32 i = 0; i < bar.Count; ++i) IdTableSet(&live, bar.Tabs[i].StableID, 1);
                u32 count = 0, item = 0;
                auto appendItem = [&]() -> TabSlot& {
                    const Item& tab = bar.Tabs[item++];
                    return slots[count++] = { .Key = tab.StableID, .Label = tab.Label };
                };
                for (u32 i = 0; i < oldCount; ++i)
                {
                    TabSlot slot = state->Slots[i];
                    if (IdTableGet(&live, slot.Key))
                    {
                        while (item < bar.Count)
                        {
                            TabSlot& next = appendItem();
                            if (next.Key != slot.Key) continue;
                            if (slot.ExitStart)
                            {
                                const f32 remaining = 1.0f - Animation::Progress(slot.ExitStart, Motion::Exit);
                                next.InitialPresence = remaining * remaining;
                            }
                            break;
                        }
                        continue;
                    }
                    if (!slot.ExitStart)
                    {
                        const Element* tab = GetElement(slot.ID);
                        if (!tab || tab->Style.Layer == Layer::Drag) continue;
                        const Rect32 box = tab->Geometry.BorderRect;
                        if (box.Right <= box.Left) continue;
                        slot.Width = (u16)(box.Right - box.Left);
                        slot.Fill = tab->Style.BackgroundColor;
                        slot.Opacity = tab->Style.Opacity;
                        slot.ExitStart = GetFrameTimeUs();
                    }
                    if (Animation::Progress(slot.ExitStart, Motion::Exit) >= 1.0f) continue;
                    slot.Label = CopyFrameString(slot.Label);
                    slots[count++] = slot;
                }
                while (item < bar.Count) appendItem();

                if (!state->SlotArena) state->SlotArena = SArena_Create({ .Name = "tab motion" });
                else SArena_Reset(state->SlotArena);
                state->SlotCount = count;
                state->Slots = SArena_PushCopy<TabSlot>(state->SlotArena, slots, count);
                for (u32 i = 0; i < count; ++i)
                {
                    TabSlot& slot = state->Slots[i];
                    slot.Label = SString_FromCStr(state->SlotArena, SString_Cstr(slot.Label));
                }
            }

            void Prepare(State* state, BarBuild& bar)
            {
                if (bar.Metrics.TabAxis.Vertical || !state->Frame.Style._AnimateTransitions || Settings::IsMotionReduced())
                {
                    state->SlotFrame = state->SlotCount = 0;
                    return;
                }
                const u32 frame = GetCurrentFrame();
                bar.AnimateItems = state->SlotFrame && state->SlotFrame + 1 == frame && !bar.Snap && !state->Drag.Core.Arranged();
                state->SlotFrame = frame;
                if (!Matches(*state, bar)) Rebuild(state, bar);
                if (!state->SlotCount) return;
                bar.Slot = state->Slots;
                bar.SlotEnd = bar.Slot + state->SlotCount;
            }

            // Copy visual values while the item's children are still valid. Never retain
            // application-owned images, glyph references or custom content across frames.
            void Capture(BarBuild& bar, const Element* tab)
            {
                if (!bar.Slot) return;
                TabSlot& slot = *bar.Slot++;
                slot.ID = tab->ID;
                slot.TextColor = bar.Context.TextColor;
                slot.IconOnly = bar.Context.IconOnly;
                slot.ShowClose = Rendering::CloseButton(tab) != nullptr;
                const Element* body = slot.IconOnly ? tab : FirstChildOf(tab);
                const Element* icon = FirstChildOf(body);
                slot.Icon = {};
                if (icon && icon->Is<IconResult>())
                {
                    const auto& data = icon->DataAs<IconResult>();
                    if (data.Icon.Type == Icons::Icon::Kind::Catalog) slot.Icon = data.Icon;
                    slot.IconColor = data.IconColor;
                }
            }

            void EmitExits(BarBuild& bar)
            {
                const BarMetrics& m = bar.Metrics;
                while (bar.Slot != bar.SlotEnd && bar.Slot->ExitStart)
                {
                    const auto& slot = *bar.Slot++;
                    const f32 remaining = 1.0f - Animation::Progress(slot.ExitStart, Motion::Exit);
                    const u16 width = (u16)roundf(slot.Width * remaining * remaining);
                    bar.TailSpace -= width + m.Gap;
                    bar.Reflowing = true;
                    BeginContainer(KeyedID(S("__tabs_exit"), slot.Key), ElementOptions{}
                        .Width(SizePixels(width)).Height(SizePixels(m.TabHeight)).FlexShrink(0).Overflow(Overflow::Hidden)
                        .Opacity(slot.Opacity * remaining).BackgroundColor(slot.Fill).BorderRadius(m.BorderRadius));
                    BeginContainer(S("__body"), ElementOptions{}.Row().Width(SizePixels(slot.Width)).Height(SizeFill())
                        .Padding(slot.IconOnly ? Padding(0) : m.TabPad).Gap(m.LabelGap).AlignItems(AlignItems::Center)
                        .JustifyContent(slot.IconOnly ? JustifyContent::Center : JustifyContent::Start));
                    if (slot.Icon) Icon(S("__icon"), slot.Icon, IconOptions{}.FontSize(m.TabIconSize).FontColor(slot.IconColor));
                    if (!slot.IconOnly) Text(S("__title"), slot.Label, TextOptions{}.Width(SizePixels(0)).FlexGrow(1)
                        .TextWrap(TextWrap::NoWrap).TextOverflow(Renderer::TextOverflow::Ellipsis).FontColor(slot.TextColor));
                    if (slot.ShowClose) Icon(S("__dismiss"), IconId::Close, IconOptions{}.FontSize(m.CloseIconSize)
                        .FontColor(Theme::GetColor(Theme::ColorToken::TextMuted)));
                    EndContainer();
                    EndContainer();
                }
            }

            void Enter(BarBuild& bar, Element& tab, bool iconOnly, bool fitLabel)
            {
                auto& data = tab.DataAs<ItemResult>();
                if (!bar.AnimateItems)
                {
                    Animation::Snap(&data.Presence, 1.0f);
                    return;
                }
                if (!data.Built) Animation::Snap(&data.Presence, bar.Slot->InitialPresence);
                const f32 t = Animation::To(&data.Presence, 1.0f, Motion::Expand);
                if (t >= 1.0f) return;

                bar.Reflowing = true;
                const BarMetrics& m = bar.Metrics;
                const u16 width = iconOnly ? m.TabHeight : fitLabel ? m.MaxLabelWidth : m.MinTabWidth;
                const Size extent = SizePixels((u16)roundf(t * width));
                if (fitLabel) tab.Layout.MaxWidth = extent;
                else tab.Layout.Width = extent;
                tab.Layout.MinWidth = SizePixels((u16)roundf(t * min(width, m.ShrinkTabWidth)));
                tab.Style.Opacity *= t;
            }
        }

        namespace BarLayout
        {
            constexpr u16 c_minTabWidthDesign = 140;
            constexpr u16 c_shrinkTabWidthDesign = 96;
            constexpr u16 c_maxLabelWidthDesign = 144;
            constexpr u16 c_railWidthDesign = 180;
            constexpr u64 c_hoverExpandUs = 200000;
            constexpr u64 c_hoverCollapseUs = 300000;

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
                const u64 delay = state->BarWasMouseOver ? c_hoverExpandUs : c_hoverCollapseUs;
                if (elapsed >= delay)
                {
                    state->HoverExpandActive = state->BarWasMouseOver;
                    state->HoverChangeSinceUs = 0;
                }
                else
                {
                    UI::RequestFrameAfter(delay - elapsed);
                }
            }

            void ResolveRail(State* state, const Options& options, BarMetrics& m)
            {
                UpdateRailHover(state, options);
                if (!m.TabAxis.Vertical) return;

                const u16 expanded = options.Bar.VerticalWidth.Or(Sp(c_railWidthDesign));
                const u16 collapsed = options.Bar.CollapsedWidth.Or((u16)(m.TabHeight + m.BarPad.Left + m.BarPad.Right));
                const bool wantCollapsed = options._Collapsed && !state->HoverExpandActive;
                const f32 width = Animation::To(&state->CollapseAnim, (f32)(wantCollapsed ? collapsed : expanded),
                    options._AnimateTransitions ? Motion::Expand : 0.0f, Animation::Easing::EaseInOut);
                m.RailWidth = (u16)width;
                if (expanded > collapsed)
                {
                    const f32 progress = (width - collapsed) / (expanded - collapsed);
                    m.RenderCollapsed = progress <= 0.5f;
                    m.RailLabelOpacity = min(1.0f, max(0.0f, 2.0f * progress - 1.0f));
                }
            }

            BorderRadius ContentCorners(const Options& options)
            {
                return options.Content.BorderRadius.Or(BorderRadius(PanelCornerRadius(options._Size)));
            }

            BorderRadius ResolveTabCornerRadius(const Options& options, const BarMetrics& m, bool isActive)
            {
                if (isActive && options.Tab.ActiveCornerRadius) return *options.Tab.ActiveCornerRadius;
                const BorderRadius radius = options.Tab.BorderRadius.Or(BorderRadius(m.BorderRadius));
                if (!isActive || !m.ShowCoverStrip) return radius;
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
                const bool lifted = state->LiftKey == item.StableID;
                const bool iconOnly = m.RenderCollapsed || (!vertical && item.Pinned && item.Icon);
                const bool fitLabel = !vertical && item.Pinned && !iconOnly;
                const bool disabled = m.Disabled || item.Disabled;

                Padding pad = m.TabPad;
                if (vertical && !iconOnly && item.Icon)
                {
                    const auto tw = Renderer::MeasureIcon(item.Icon, m.TabIconSize);
                    if (m.TabHeight > tw.Natural.Width) pad.Left = SquareIconInset(m.TabHeight, tw.Natural.Width);
                }
                Color bg = active ? options.Tab.ActiveBackgroundColor.Or(Theme::GetColor(Theme::ColorToken::Surface)) : options.Tab.BackgroundColor.Or(Color{});
                const bool needsLiftFill = lifted && bg.A < 255;
                if (needsLiftFill) bg = options.Bar.BackgroundColor.Or(Theme::GetColor(Theme::ColorToken::Surface));
                const Size width = iconOnly ? SizePixels(m.TabHeight) : vertical ? SizeFill() : fitLabel ? SizeFit() : SizePixels(m.MinTabWidth);
                ElementOptions o = Chrome::Control()
                    .Margin(options.Tab.Margin.Or(Margin{})).Row().Gap(0).AlignItems(AlignItems::Center)
                    .RenderBackground(Rendering::RenderTabBackground).RenderForeground(Rendering::RenderTabForeground)
                    .BackgroundColor(bg)
                    .BorderRadius(ResolveTabCornerRadius(options, m, active))
                    .Layer(lifted ? Layer::Drag : active ? Layer::Raised : Layer::Normal)
                    .Selected(active).SkipTabOrder((i32)index != b.TabStop || disabled)
                    .Disabled(item.Disabled && !m.Disabled)
                    .Padding(iconOnly ? Padding(0) : pad).Width(width)
                    .Height(iconOnly ? SizePixels(m.TabHeight) : SizeFit())
                    .MinWidth(vertical || item.Pinned ? SizeFit() : SizePixels(m.ShrinkTabWidth))
                    .MinHeight(iconOnly ? SizeFit() : SizePixels(m.TabHeight))
                    .FlexShrink(vertical || item.Pinned ? 0 : 1)
                    .Overflow(vertical ? Overflow::Visible : Overflow::Hidden)
                    .JustifyContent(iconOnly ? JustifyContent::Center : JustifyContent::SpaceBetween);
                if (b.DragAllowed() && !item.Disabled) o.Draggable(DragMode::Threshold);
                if (lifted) o.Opacity(1.0f - b.HideT);
                if (lifted && options._ShowDragShadow)
                {
                    const f32 opacity = 0.5f * state->Lift.Value;
                    auto shadow = Theme::Shadow(Theme::Elevation::Raised);
                    shadow.Key.ShadowColor = shadow.Key.ShadowColor.ScaleAlpha(opacity);
                    shadow.Ambient.ShadowColor = shadow.Ambient.ShadowColor.ScaleAlpha(opacity);
                    o.BoxShadow(shadow);
                }
                ApplyInteraction(o, options, true);

                Element& tab = BeginContainer<ItemResult>(KeyedID(S("__tabs_item"), item.StableID), o);
                Reflow::Enter(b, tab, iconOnly, fitLabel);
                auto& data = tab.DataAs<ItemResult>();
                data.IsLifted = needsLiftFill;
                const f32 selection = Animation::To(&data.Selection, active ? 1.0f : 0.0f, m.StateMs);
                const Color normal = options.Tab.TextColor.Or(Theme::GetColor(Theme::ColorToken::TextSecondary));
                const Color selected = options.Tab.ActiveTextColor.Or(Theme::GetColor(Theme::ColorToken::Text));
                const Color label = Color::Lerp(normal, selected, selection);
                const Color icon = Color::Lerp(options.Tab.IconColor.Or(normal),
                    options.Tab.ActiveIconColor.Or(options.Tab.IconColor.Or(selected)), selection);
                b.Context = { iconOnly ? label : label.ScaleAlpha(m.RailLabelOpacity), icon, m.TabIconSize, active, disabled, iconOnly };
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

            Button::IconResult BuildAction(const SChar* id, Icons::Icon icon, const Button::Options& options, bool animate)
            {
                const auto button = Button::BuildIcon(id, icon, options);
                if (animate && !Settings::IsMotionReduced() && !button.Box->Behavior.SuppressPressedOverlay)
                {
                    auto& transform = FirstChildOf(button.Box)->VisualTransform;
                    transform.ScaleX = transform.ScaleY = 1.0f - 0.08f * button.Box->State.SampleActiveT();
                }
                return button;
            }

            bool BuildCloseButton(const Options& options, const BarMetrics& m, const Item& item)
            {
                if (!options._ShowCloseButtons || !IsClosable(item)) return false;

                Button::Options closeOpts = Button::Options{}.Ghost()
                    .Padding(m.ClosePad).Margin(Margin(0, 0, 0, m.TabPad.Right))
                    .BorderRadius(options.CloseButton.BorderRadius.Or(BorderRadius(Theme::CornerRadius(2))))
                    .FlexShrink(0).AlignSelf(AlignSelf::Center)
                    .FontColor(options.CloseButton.IconColor.Or(Theme::GetColor(Theme::ColorToken::TextMuted)))
                    .FontSize(m.CloseIconSize);
                ApplyInteraction(closeOpts, options, false);
                const auto close = BuildAction(S("__tabs_close"), IconId::Close, closeOpts, options._AnimateTransitions);
                close.Box->Style.Opacity *= m.RailLabelOpacity;
                return close.Activated();
            }

            void FitBarHeight(BarMetrics& m, u16 barHeight, u16 contentHeight, bool hasCustomBarPad)
            {
                Padding& bar = m.BarPad;
                Padding& tab = m.TabPad;
                i32 room = barHeight;
                if (hasCustomBarPad) room -= bar.Bottom + (m.ShowCoverStrip ? 0 : bar.Top);

                if (room < m.TabHeight)
                {
                    const u16 slack = (u16)max(0, room - contentHeight);
                    tab.Top = (u16)(slack / 2);
                    tab.Bottom = (u16)(slack - tab.Top);
                    m.TabHeight = (u16)(contentHeight + slack);
                }

                const u16 freeV = (u16)max(0, room - m.TabHeight);
                if (hasCustomBarPad)
                {
                    if (m.ShowCoverStrip) bar.Top = freeV;
                    return;
                }
                const u16 half = (u16)(freeV / 2);
                bar.Bottom = m.ShowCoverStrip ? min(bar.Bottom, half) : (u16)(freeV - half);
                bar.Top = (u16)(freeV - bar.Bottom);
            }

            Padding DefaultBarPadding(const ControlMetrics& metrics, bool isVertical, bool showCoverStrip)
            {
                const Padding& insets = metrics.Padding;
                if (isVertical) return Padding((u16)(insets.Top + metrics.Gap), showCoverStrip ? 0 : Sp(Theme::Spacing::S), insets.Top, insets.Left);
                const u16 side = (u16)(insets.Left + metrics.Gap);
                return Padding(insets.Top, side, showCoverStrip ? insets.Top : Sp(Theme::Spacing::S), side);
            }

            BarMetrics ResolveMetrics(State* state, const Options& options)
            {
                const bool isVertical = (options._Orientation == Orientation::Vertical);
                const ComponentSize size = EffectiveComponentSize(options._Size);
                const ControlMetrics metrics = GetControlMetrics(size);
                const Padding insets = metrics.Padding;

                BarMetrics m;
                m.TabAxis = Axis(options._Orientation);
                m.StateMs = options._AnimateTransitions ? Motion::State : 0.0f;
                m.Disabled = options.Behavior.Disabled.Or(false);
                m.ShowCoverStrip = options._ShowCoverStrip;

                m.Gap = options.Bar.Gap.Or(isVertical ? metrics.Gap : insets.Top);
                if (!isVertical) m.OverflowFadeWidth = options.Bar.OverflowFadeWidth.Or(options._ShowNewTabButton ? Sp(Theme::Spacing::XL) : 0);
                m.LabelGap = metrics.Gap;
                const DesignMetrics& design = c_sizeMetrics[(u32)size];
                m.ActionSize = Sp((u16)(Theme::Spacing::L + design.V));
                m.BorderRadius = metrics.CornerRadius;
                m.MinTabWidth = options.Tab.HorizontalMinWidth.Or(Sp(c_minTabWidthDesign));
                m.ShrinkTabWidth = min(m.MinTabWidth, options.Tab.HorizontalShrinkWidth.Or(Sp(c_shrinkTabWidthDesign)));
                m.MaxLabelWidth = options.Tab.MaxLabelWidth.Or(Sp(c_maxLabelWidthDesign));
                m.TabIconSize = options.Tab.IconSize.Or((u16)Theme::FontSize());

                const u16 contentHeight = (u16)(metrics.Height - insets.Top - insets.Bottom);
                const auto barPadding = options.Bar.Padding.Or(options.Layout.Padding);
                m.BarPad = barPadding.Or(DefaultBarPadding(metrics, isVertical, m.ShowCoverStrip));
                m.TabPad = options.Tab.Padding.Or(insets);
                m.TabHeight = (u16)(contentHeight + m.TabPad.Top + m.TabPad.Bottom);
                if (!isVertical && options.Bar.Height)
                    FitBarHeight(m, *options.Bar.Height, contentHeight, (bool)barPadding);

                if (options._ShowCloseButtons)
                {
                    m.CloseIconSize = options.CloseButton.IconSize.Or(Em(Theme::Type::Caption));
                    const auto icon = Renderer::MeasureIcon(IconId::Close, m.CloseIconSize);
                    m.ClosePad = options.CloseButton.Padding.Or(FitAffixPadding(icon.Natural.Width, icon.LineBox.Height, insets.Top, contentHeight));
                    if (!options.Tab.Padding)
                    {
                        const u16 closeBox = (u16)(icon.LineBox.Height + m.ClosePad.Top + m.ClosePad.Bottom + c_controlBorderFrame);
                        const u16 slack = contentHeight > closeBox ? (u16)((contentHeight - closeBox) / 2u) : 0;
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
                return m;
            }

            Element& OpenBar(const Options& options, const BarMetrics& m)
            {
                const bool isVertical = m.TabAxis.Vertical;
                Padding barPad = m.BarPad;
                if (isVertical && !m.ShowCoverStrip) barPad.Top = 0;

                ElementOptions o;
                o.Padding(barPad).Layer(Layer::Raised);
                if (isVertical)
                {
                    o.Column().Gap(m.Gap).Width(SizePixels(m.RailWidth)).Height(SizeFill()).Overflow(Overflow::Visible);
                }
                else
                {
                    o.Row().Width(SizeFill()).AlignItems(m.ShowCoverStrip ? AlignItems::End : AlignItems::Center).Overflow(Overflow::Hidden)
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
                ElementOptions o;
                o.Gap(m.Gap).Overflow(Overflow::Auto).HideScrollbar();
                if (m.TabAxis.Vertical)
                    o.Column().Padding(Padding(m.ShowCoverStrip ? 0 : m.BarPad.Top, 0, 0, 0))
                        .AlignItems(AlignItems::Start).Width(SizeFill()).Height(SizePixels(0)).FlexGrow(1);
                else
                    o.Row().Height(SizeFit()).FlexGrow(0);
                if (m.OverflowFadeWidth) o.RenderBackground(Rendering::BeginListFade).RenderForeground(Rendering::EndListFade);
                return BeginContainer(S("__tabs_scroll"), o);
            }

            Element* BuildNewTabArea(State* state)
            {
                const Options& options = state->Frame.Style;
                if (!options._ShowNewTabButton) return nullptr;
                BarBuild& bar = *state->Frame.Bar;
                const BarMetrics& m = bar.Metrics;
                const auto& buttonStyle = options.NewTabButton;
                const u16 iconSize = buttonStyle.IconSize.Or(m.ActionSize);
                Button::Options o = Button::Options{}.Ghost().FlexShrink(0)
                    .BorderRadius(buttonStyle.BorderRadius.Or(BorderRadius(m.BorderRadius)))
                    .FontColor(buttonStyle.IconColor.Or(Theme::GetColor(Theme::ColorToken::TextSecondary)))
                    .FontSize(iconSize);
                if (!bar.Count) o.RenderBackground(Rendering::RenderEmptyButton);
                const bool expandedRail = m.TabAxis.Vertical && !m.RenderCollapsed;
                if (buttonStyle.Padding) o.Padding(*buttonStyle.Padding);
                else if (expandedRail)
                {
                    const auto icon = Renderer::MeasureIcon(buttonStyle.Icon, iconSize);
                    o.Padding(Padding(0, 0, 0, SquareIconInset(m.TabHeight, icon.Natural.Width))).Height(SizePixels(m.TabHeight));
                }
                else o.Padding(Padding(0)).Width(SizePixels(m.TabHeight)).Height(SizePixels(m.TabHeight));
                ApplyInteraction(o, options, true);
                if (m.TabAxis.Vertical)
                {
                    o.Border(Border{ 0 });
                    if (expandedRail) o.Width(SizeFill()).JustifyContent(JustifyContent::Start);
                    else o.AlignSelf(AlignSelf::Center);
                }
                else
                {
                    const bool divider = options._ShowNewTabDivider && bar.HasInactive();
                    const u16 gap = bar.Count || bar.Reflowing ? m.Gap : 0;
                    const u16 before = divider ? (u16)(gap / 2) : gap;
                    BeginContainer(S("__tabs_newtab_group"), ElementOptions{}
                        .Width(SizeFit()).Height(SizePixels(m.TabHeight)).Row().AlignItems(AlignItems::Center)
                        .Margin(Margin(0, 0, 0, before)).Gap((u16)(gap - before)).FlexShrink(0));
                    // Keep the scroll extent stable; only the paint depends on the visible neighbor.
                    if (divider)
                    {
                        MakeElement<DividerResult>(S("__tabs_newtab_divider"), ElementOptions{}
                            .Width(SizePixels(1)).Height(SizePixels(m.ActionSize)).FlexShrink(0)
                            .RenderBackground(Rendering::RenderNewTabDivider));
                    }
                }

                const auto button = BuildAction(S("__tabs_newtab"), buttonStyle.Icon, o, options._AnimateTransitions);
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
                    if (tab->Is<ItemResult>()) end = max(end, axis.MainEnd(tab->Geometry.BorderRect));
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
                // The successor is moving into the visible slot. Revealing its old
                // position now would scroll the close button away from the pointer.
                if (state->Closing.NextKey == b.ActiveKey() && state->Closing.Release.Target == 0.0f)
                {
                    state->ViewportExtent = -1;
                    return;
                }
                if (!b.ActiveFresh && b.ActiveKey() == state->ActiveKey && extent == state->ViewportExtent) return;
                const bool revealed = !b.ActiveFresh && ScrollIntoView(b.ActiveTab()->ID, state->ListElementID);
                state->ViewportExtent = revealed && !b.Reflowing ? extent : -1;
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

        f32 PageDuration(const ContentOptions& content)
        {
            if (content.Transition == PageTransition::None) return 0.0f;
            return content.DurationMs.Or(content.Transition == PageTransition::Fade ? Motion::Fade : Motion::Enter);
        }

        void StartPageMotion(ContentTransition& transition, i32 direction, Orientation orientation, f32 durationMs)
        {
            transition._Vertical = orientation == Orientation::Vertical;
            transition.Distance = (f32)direction * Sp(Theme::Spacing::XS);
            // A second selection inherits the remaining motion instead of flashing back to the start.
            if (!transition.Progress.Finished)
            {
                Animation::To(&transition.Progress, 1.0f, durationMs);
                if (!transition.Progress.Finished) return;
            }
            Animation::From(&transition.Progress, 0.0f, 1.0f, durationMs);
        }

        Element& OpenPage(ContentTransition* transition, const SChar* id, const ElementOptions& options, const ContentOptions& content)
        {
            Element& container = BeginContainer(id, options);
            if (!transition) return container;

            // Keep the same parent for page controls when the transition mode changes.
            ElementOptions body = ElementOptions{}.Width(SizeFill()).Height(SizeFill());
            body.Layout.Direction = options.Layout.Direction;
            body.Layout.RowGap = options.Layout.RowGap;
            body.Layout.ColumnGap = options.Layout.ColumnGap;
            body.Layout.JustifyContent = options.Layout.JustifyContent;
            body.Layout.AlignItems = options.Layout.AlignItems;
            body.Layout.AlignContent = options.Layout.AlignContent;
            body.Layout.Wrap = options.Layout.Wrap;
            body.Layout.Reverse = options.Layout.Reverse;

            f32 offset = 0.0f;
            if (content.Transition != PageTransition::None)
            {
                const f32 remaining = 1.0f - Animation::To(&transition->Progress, 1.0f, PageDuration(content));
                const bool slide = content.Transition == PageTransition::SlideFade;
                body.Opacity(1.0f - (slide ? 0.3f : 0.4f) * remaining);
                if (slide) offset = transition->Distance * remaining;
            }

            Element& wrapper = BeginContainer(S("__tabs_transition"), body);
            wrapper.VisualTransform = transition->_Vertical ? Transform32{ 0.0f, offset } : Transform32{ offset, 0.0f };
            transition->_WrapperOpen = true;
            return container;
        }

        void UpdateSelection(State* state, const BarBuild& bar)
        {
            const Options& options = state->Frame.Style;
            const u32 previous = state->ActiveKey;
            const u32 seeded = state->SeededKey;
            state->ActiveKey = bar.ActiveKey();
            state->SeededKey = 0;
            const f32 durationMs = PageDuration(options.Content);
            if (!options._AnimateTransitions || durationMs <= 0.0f || bar.Snap || !state->ActiveKey)
            {
                if (!state->Content.Progress.Finished) Animation::Snap(&state->Content.Progress, 1.0f);
                return;
            }

            // A click can change the page this frame, before the caller supplies the new index.
            const i32 clicked = bar.Result.ClickedIndex;
            const bool requested = clicked >= 0 && clicked != bar.ActiveIndex;
            const bool changed = previous && state->ActiveKey != previous && state->ActiveKey != seeded;
            if (!requested && !changed) return;
            if (requested) state->SeededKey = bar.Tabs[clicked].StableID;

            i32 direction = 0;
            if (options.Content.Transition == PageTransition::SlideFade)
            {
                const i32 from = requested ? bar.ActiveIndex : FindTabIndexByStableID(bar.Tabs, bar.Count, previous);
                const i32 to = requested ? clicked : bar.ActiveIndex;
                if (from >= 0) direction = to > from ? 1 : -1;
            }
            StartPageMotion(state->Content, direction, options._Orientation, durationMs);
        }

        Result::Data& PublishRootData(State* state, const BarBuild& b)
        {
            auto& data = state->Frame.Root->DataAs<Result>();
            data.Count = b.Count;
            data.ActiveIndex = b.ActiveIndex;
            data.ActiveKey = b.ActiveKey();
            data.ActionSize = b.Metrics.ActionSize;
            data.OverflowFadeWidth = b.Metrics.OverflowFadeWidth;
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
            strip.HideT = state->Drag.Core.SourceIndex == b.ActiveIndex ? b.HideT : 1.0f - active->DataAs<ItemResult>().Presence.Value;
        }
    }

    HitTestResult HitTestBar(const State* state, Point32 point)
    {
        HitTestResult result = {};
        if (!state) return result;

        Layer top = Layer::Normal;
        i32 index = -1;
        for (Element* tab = FirstChildOf(GetElement(state->ListElementID)); tab; tab = NextSiblingOf(tab))
        {
            if (!tab->Is<ItemResult>()) continue;
            ++index;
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
        const Padding barPad = BarLayout::DefaultBarPadding(metrics, false, true);
        return (u16)(barPad.Top + barPad.Bottom + metrics.Height);
    }

    void SeedTransition(ContentTransition* transition, i32 direction, Orientation orientation)
    {
        if (!transition || direction == 0) return;
        StartPageMotion(*transition, direction > 0 ? 1 : -1, orientation, Motion::Enter);
    }

    Element& BeginTransition(ContentTransition* transition, const SChar* id, const ElementOptions& options)
    {
        return OpenPage(transition, id, options, { .Transition = PageTransition::SlideFade });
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
        data.ShowInactiveTabDividers = !isVertical && options._ShowInactiveTabDividers;
        data.IsVertical = isVertical;
        data.Collapsed = options._Collapsed;
        data.ActiveBorderColor = options.Tab.ActiveBorderColor;
        state->Frame = { .Root = &root, .Style = options };
        if (root.Behavior.Disabled) state->Frame.Style.Behavior.Disabled = true;
        return root;
    }

    Element& BeginBar(State* state, const Item* tabs, u32 count, i32 activeIndex)
    {
        S_FAIL_IF(!CanBeginRegion(state), S("Tabs: BeginBar requires an open tab group"));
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
        Drag::UpdateLift(state);
        Reflow::UpdateCloseRun(state, b, bar);
        Reflow::Prepare(state, b);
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
        Reflow::EmitExits(b);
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
        Reflow::Capture(b, tab.Box);
        b.Body = nullptr;
        ++b.Next;
        if (context.Disabled) return tab;

        const bool remove = options._ShowCloseButtons && tab.Keyboard.HasDelete();
        if (IsClosable(item) && (close || remove || (options._CloseOnMiddleClick && tab.MouseClicked(::Input::PointerButton::Middle))))
        {
            b.Result.ClosedIndex = (i32)index;
            if (close) Reflow::HoldCloseTarget(state, index, *tab.Box);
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
        Reflow::EmitExits(b);
        if (b.TailSpace > b.Metrics.Gap)
        {
            const u16 width = (u16)min(b.TailSpace - b.Metrics.Gap, (i32)UINT16_MAX);
            MakeElement(S("__tabs_tail"), ElementOptions{}.Width(SizePixels(width)).FlexShrink(0));
        }
        PublishActiveTab(state, b);
        Drag::Finish(state);
        BarLayout::RevealActiveTab(state);
        EndContainer();
        const Element* newTab = BarLayout::BuildNewTabArea(state);

        ElementResult barResult = EndContainer();
        state->BarWasMouseOver = b.Metrics.TabAxis.Vertical && barResult.MouseOver();
        if (options._BarRightClickable) b.Result.BarRightClicked = barResult.MouseClicked(::Input::PointerButton::Right);
        Shortcuts::Process(state);
        // The caller removes the tab after EndBar, so reflow needs another frame.
        if (b.Result.ClosedIndex >= 0) RequestNextFrame(FrameReason::Layout);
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
        S_FAIL_IF(!CanBeginRegion(state), S("Tabs: BeginContent requires an open tab group"));
        const Options& style = state->Frame.Style;
        ElementOptions defaults = Chrome::Panel().Width(SizeFill()).Height(SizeFill()).Overflow(Overflow::Hidden)
            .Margin(style.Content.Margin.Or(Margin{})).BorderRadius(BarLayout::ContentCorners(style));
        Element& page = OpenPage(style._AnimateTransitions ? &state->Content : nullptr, id, options.WithDefaults(defaults), style.Content);
        auto& strip = state->Frame.Root->DataAs<Result>();
        if (options.Style.BackgroundColor && !style.Tab.ActiveBackgroundColor)
        {
            Element* active = GetElement(strip.ActiveTabElementID);
            if (active && (active->Style.Layer != Layer::Drag || page.Style.BackgroundColor.A == 255))
                strip.ActiveBgColor = active->Style.BackgroundColor = page.Style.BackgroundColor;
        }
        if (!style.Tab.ActiveBorderColor) strip.ActiveBorderColor = page.Style.BorderColor;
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
