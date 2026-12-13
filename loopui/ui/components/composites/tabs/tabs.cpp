#include "loopui/pch.h"
#include "loopui/ui/components/composites/tabs/tabs.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/internal/reorder_core.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/divider.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI::Tabs
{
    struct State
    {
        struct DragMachine
        {
            ReorderCore::State Core = {};
            ElementID ElemID = {};
            u8 Outside : 1 = false;
            i16 TabMainSize = 0;
            AnimFloat HideAnim = {};
        };

        DragMachine Drag;

        u32 RevealedActiveStableID;

        AnimFloat CollapseAnim;
        AnimFloat NewTabOffsetAnim;

        u8 BarWasMouseOver : 1;
        u8 HoverExpandActive : 1;
        u64 HoverChangeSinceUs;

        ContentTransition Content;

        u32 ContentActiveStableID;
        u32 ContentSeededStableID;

        struct BuildFrame
        {
            ElementID RootID = {};
            Options Style = {};

            // Items are borrowed only between BeginBar and EndBar, not through BeginContent.
            struct BarFrame
            {
                const Item* Tabs = nullptr;
                u32 Count = 0;
                i32 ActiveIndex = -1;
                u32 DragKey = 0;
                bool Snap = false;
                BarResult Result = {};
            } Bar = {};
        } Frame = {};

        // HitTestBar can run outside Begin/End.
        ElementID BarElementID = {};
        ElementID ListElementID = {};
        ElementID NewTabElementID = {};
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

    Json::Value TabResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("key"), data.Key ? Json::MakeNumber(data.Key) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("selected"), Json::MakeBool(data.Selected));
        Json::ObjectSet(arena, &value, S("closable"), Json::MakeBool(data.Closable));
        Json::ObjectSet(arena, &value, S("disabled"), Json::MakeBool(data.Disabled));
        Json::ObjectSet(arena, &value, S("pinned"), Json::MakeBool(data.Pinned));
        return value;
    }

    namespace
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

            constexpr Transform32 MainTranslate(f32 v) const { return Vertical ? Transform32{ 0.0f, v } : Transform32{ v, 0.0f }; }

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
            ElementID ID = {};
            u8 Clicked : 1 = false;
            u8 RightClicked : 1 = false;
            u8 MiddleClicked : 1 = false;
            u8 CloseClicked : 1 = false;
            u8 RemoveKey : 1 = false;
            u8 DragStarted : 1 = false;
            u8 DragEnded : 1 = false;
            u8 Fresh : 1 = false;
        };

        constexpr i32 c_coverStripOverlapPx = 1;
        constexpr u16 c_minTabWidthDesign = 140;
        constexpr u16 c_shrinkTabWidthDesign = 96;
        constexpr u16 c_maxLabelWidthDesign = 144;
        constexpr u16 c_railWidthDesign = 180;
        constexpr u64 c_hoverHoldUs = 200000;
        constexpr u16 c_dragScrollSpeedDesign = 600;

        Color DefaultTabContentBackground() { return Theme::GetColor(Theme::ColorToken::Background); }

        BorderRadius CoverStripCornerRadius(BorderRadius radius, Axis axis)
        {
            return axis.Vertical ? BorderRadius(radius.TopLeft, 0, 0, radius.BottomLeft) : BorderRadius(radius.TopLeft, radius.TopRight, 0, 0);
        }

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

        Rect32 DraggedRect(const Element* tab, const Element* root, Axis axis)
        {
            const f32 offset = axis.Vertical ? tab->VisualTransform.TranslateY : tab->VisualTransform.TranslateX;
            return InRootSpace(axis.ShiftMain(tab->Geometry.BorderRect, (i32)roundf(offset)), tab, root);
        }

        Rect32 MainAxisClip(const Element* tab, const Element* root, Axis axis, i32 shoulder)
        {
            const Rect32 clip = InRootSpace(tab->Geometry.ClipRect, tab, root);
            const Rect32 box = root->Geometry.BorderRect;
            const i32 reach = shoulder + 1;
            return axis.Vertical ? Rect32{ box.Left, clip.Top - reach, box.Right, clip.Bottom + reach } : Rect32{ clip.Left - reach, box.Top, clip.Right + reach, box.Bottom };
        }

        bool ResolveCoverStripGeom(const Element* root, const Result::Data* rd, CoverStripGeom* out)
        {
            Element* bar = GetElement(rd->BarElementID);
            Element* tab = GetElement(rd->ActiveTabElementID);
            if (!bar || !tab || !tab->Internal.Visible) return false;

            const Axis axis(rd->IsVertical ? Orientation::Vertical : Orientation::Horizontal);
            const Rect32 tr = DraggedRect(tab, root, axis);
            const Rect32 barRect = InRootSpace(bar->Geometry.BorderRect, bar, root);

            const BorderRadius cr = rd->ActiveCornerRadius;
            const i32 r = max(cr.TopLeft, max(cr.TopRight, max(cr.BottomRight, cr.BottomLeft)));

            out->TabAxis = axis;
            out->MainStart = (f32)axis.MainStart(tr);
            out->MainEnd = (f32)axis.MainEnd(tr);
            out->CrossFar = (f32)axis.CrossStart(tr);
            out->CrossNear = (f32)axis.CrossEnd(tr);
            out->Baseline = (f32)(axis.CrossEnd(tr) + c_coverStripOverlapPx);
            out->Radius = (f32)r;
            out->StartShoulder = (axis.MainStart(tr) - r) >= axis.MainStart(barRect);
            out->EndShoulder = (axis.MainEnd(tr) + r) <= axis.MainEnd(barRect);
            return true;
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
            if (hole.Left <= area.Left && hole.Top <= area.Top && hole.Right >= area.Right && hole.Bottom >= area.Bottom)
            {
                return 0;
            }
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

            auto* rd = &element->DataAs<Result>();
            if (!rd->ShowCoverStrip) return;
            if (rd->HideT >= 1.0f) return;

            CoverStripGeom g;
            if (!ResolveCoverStripGeom(element, rd, &g)) return;

            Renderer::PushClipRect(MainAxisClip(GetElement(rd->ActiveTabElementID), element, g.TabAxis, (i32)g.Radius));
            Element* lifted = GetElement(rd->LiftedTabElementID);
            if (!lifted)
            {
                DrawStrip(rd, g);
            }
            else
            {
                Rect32 parts[4];
                const u32 partCount = SubtractRect(StripBounds(g), DraggedRect(lifted, element, g.TabAxis), parts);
                for (u32 i = 0; i < partCount; i++)
                {
                    Renderer::PushClipRect(parts[i]);
                    DrawStrip(rd, g);
                    Renderer::PopClipRect();
                }
            }
            Renderer::PopClipRect();
        }

        void RailUpdateHoverExpand(State* state, const Options& options, bool isVertical)
        {
            if (!isVertical || !options._Collapsed || !options._AutoExpandOnHover)
            {
                state->HoverChangeSinceUs = 0;
                state->HoverExpandActive = 0;
                return;
            }

            const bool cursorOverBar = state->BarWasMouseOver != 0;
            const bool isExpanded = state->HoverExpandActive != 0;

            if (cursorOverBar == isExpanded)
            {
                state->HoverChangeSinceUs = 0;
                return;
            }

            const u64 now = UI::GetFrameTimeUs();
            if (!state->HoverChangeSinceUs) state->HoverChangeSinceUs = now;
            const u64 elapsed = now - state->HoverChangeSinceUs;
            if (elapsed >= c_hoverHoldUs)
            {
                state->HoverExpandActive = cursorOverBar ? 1 : 0;
                state->HoverChangeSinceUs = 0;
            }
            else
            {
                UI::RequestFrameAfter(c_hoverHoldUs - elapsed);
            }
        }

        void RailResolveWidth(State* state, const Options& options, bool isVertical, u16 expandedWidth, u16 collapsedWidth, BarMetrics* out)
        {
            if (!isVertical)
            {
                out->RailWidth = expandedWidth;
                out->RenderCollapsed = false;
                return;
            }

            const bool wantCollapsed = options._Collapsed && !state->HoverExpandActive;
            f32 width = Animate(&state->CollapseAnim, (f32)(wantCollapsed ? collapsedWidth : expandedWidth), Motion::Expand);
            out->RailWidth = (u16)width;

            f32 collapseT = 0.0f;
            if (expandedWidth > collapsedWidth)
            {
                collapseT = min(max(((f32)expandedWidth - width) / (f32)(expandedWidth - collapsedWidth), 0.0f), 1.0f);
            }
            out->RenderCollapsed = (collapseT >= 0.5f);
        }

        u16 CoverStripLeadingInset(const Options& options, u16 tabRadius, ComponentSize size)
        {
            Margin contentMargin = options.Content.Margin.Or(Margin{});
            u16 contentRadius = options.Content.BorderRadius ? (u16)max(options.Content.BorderRadius->TopLeft, options.Content.BorderRadius->BottomLeft) : ControlCornerRadius(size);
            return (u16)(contentMargin.Left + contentRadius + tabRadius);
        }

        BorderRadius ResolveTabCornerRadius(const Options& options, const BarMetrics& m, bool isActive)
        {
            const u16 r = m.BorderRadius;
            const bool isVertical = m.TabAxis.Vertical;

            BorderRadius fallback;
            if (!m.ShowCoverStrip || (isVertical && !isActive)) fallback = BorderRadius(r);
            else if (isVertical) fallback = BorderRadius(r, 0, 0, r);
            else fallback = BorderRadius(r, r, 0, 0);

            if (!isActive) return options.Tab.BorderRadius.Or(fallback);
            if (options.Tab.ActiveCornerRadius) return *options.Tab.ActiveCornerRadius;
            if (options.Tab.BorderRadius)
            {
                return m.ShowCoverStrip ? CoverStripCornerRadius(*options.Tab.BorderRadius, m.TabAxis) : *options.Tab.BorderRadius;
            }
            return fallback;
        }

        void RenderTabBackground(Element* element)
        {
            auto* rd = &element->DataAs<TabResult>();

            const BorderRadius cr = element->Style.BorderRadius;
            auto fill = [&](Color color)
            { Renderer::FillRect(element->Geometry.BorderRect, color, cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft); };

            fill(element->Style.BackgroundColor);

            if (rd->IsLifted) fill(Theme::GetColor(Theme::ColorToken::Hover));
        }

        Color ResolveTabBackground(const Options& options, bool isActive, bool isLifted, TabResult::Data* rd)
        {
            Color bg = isActive ? options.Tab.ActiveBackgroundColor.Or(DefaultTabContentBackground()) : options.Tab.BackgroundColor.Or(Color{});

            if (isLifted && bg.A < 255)
            {
                rd->IsLifted = true;
                return options.Bar.BackgroundColor.Or(Theme::GetColor(Theme::ColorToken::Surface));
            }
            return bg;
        }

        bool IsClosable(const Item& item) { return item.Closable && !item.Pinned && !item.Disabled; }

        bool IsCompactPinned(const BarMetrics& m, const Item& item) { return !m.TabAxis.Vertical && item.Pinned && (bool)item.Icon; }

        ElementOptions ResolveTabElementOptions(const Options& options, const BarMetrics& m, const Item& item, bool isActive, bool isTabStop, bool isLifted, Color tabBg, BorderRadius radius)
        {
            const bool isVertical = m.TabAxis.Vertical;
            const bool collapsed = m.RenderCollapsed;
            const bool compactPinned = IsCompactPinned(m, item);
            const bool iconOnly = collapsed || compactPinned;
            const bool itemDisabled = m.Disabled || item.Disabled;

            Padding pad = m.TabPad;
            if (isVertical && !collapsed && item.Icon)
            {
                Renderer::InlineMetrics tw = Renderer::MeasureIcon(item.Icon, m.TabIconSize);
                if (m.TabHeight > tw.Natural.Width) pad.Left = SquareIconInset(m.TabHeight, tw.Natural.Width);
            }

            const Size tabWidth = iconOnly    ? SizePixels(m.TabHeight)
                                  : isVertical ? SizeFill()
                                  : item.Pinned ? SizeFit()
                                                : SizePixels(m.MinTabWidth);
            const Size tabMinWidth = iconOnly || isVertical || item.Pinned ? SizeFit() : SizePixels(m.ShrinkTabWidth);

            return ElementOptions{}
                .Margin(options.Tab.Margin.Or(Margin{}))
                .FlexDirection(FlexDirection::Row)
                .AlignItems(AlignItems::Center)
                .RenderBackground(RenderTabBackground)
                .BackgroundColor(tabBg)
                .BorderRadius(radius)
                .Layer(isLifted   ? Layer::Drag
                       : isActive ? Layer::Raised
                                  : Layer::Normal)
                .Clickable(!itemDisabled)
                .Hoverable(!itemDisabled)
                .Selected(isActive)
                .SuppressHoverOverlay(isActive || itemDisabled)
                .SuppressPressedOverlay(isActive || itemDisabled)
                .Draggable(!itemDisabled && (options._AllowReorder || options._AllowTearOut))
                .KeyboardFocusable(!itemDisabled && options.Behavior.KeyboardFocusable.Or(true))
                .SkipTabOrder(!isTabStop || itemDisabled)
                .Disabled(itemDisabled)
                .Padding(iconOnly ? Padding(0) : pad)
                .Width(tabWidth)
                .Height(iconOnly ? SizePixels(m.TabHeight) : SizeFit())
                .MinWidth(tabMinWidth)
                .MinHeight(iconOnly ? SizeFit() : SizePixels(m.TabHeight))
                .FlexShrink((isVertical || item.Pinned) ? (u8)0 : (u8)1)
                .Overflow(isVertical ? Overflow::Visible : Overflow::Hidden)
                .JustifyContent(iconOnly ? JustifyContent::Center : JustifyContent::SpaceBetween);
        }

        void BuildCollapsedTabBody(const Item& item, const BarMetrics& m, Color iconColor)
        {
            if (item.Icon)
            {
                Icon(S("__icon"), item.Icon, IconOptions{}.FontColor(iconColor).FontSize(m.TabIconSize));
                return;
            }

            const SChar* labelChars = SString_Cstr(item.Label);
            u32 labelLen = SString_IsEmpty(item.Label) ? 0 : SString_Length(item.Label);
            SChar firstChar = u'?';
            for (u32 c = 0; c < labelLen; c++)
            {
                if (!SChar_IsSpaceAscii(labelChars[c]))
                {
                    firstChar = (SChar)SChar_ToUpperAscii(labelChars[c]);
                    break;
                }
            }
            SChar glyph[2] = { firstChar, u'\0' };
            Text(S("__glyph"), SString_Make(GetArena(), 2, glyph, 1), TextOptions{}.Width(SizeFit()).Height(SizeFit()).FontSize(m.TabIconSize).FontColor(iconColor).TextWrap(TextWrap::NoWrap));
        }

        void BuildExpandedTabBody(const Options& options, const BarMetrics& m, const Item& item, Color labelColor, Color iconColor, TabBuildResult* out)
        {
            const bool hasIcon = (bool)item.Icon;

            BeginContainer(S("__tabs_lbl"), ElementOptions{}
                                                .Width(SizePixels(0))
                                                .Height(SizeFit())
                                                .MaxWidth(SizePixels(m.MaxLabelWidth))
                                                .FlexGrow(1)
                                                .FlexDirection(FlexDirection::Row)
                                                .AlignItems(AlignItems::Center)
                                                .Gap(hasIcon ? m.LabelGap : (u16)0)
                                                .Overflow(Overflow::Hidden));
            {
                if (hasIcon)
                {
                    Icon(S("__icon"), item.Icon, IconOptions{}.FontColor(iconColor).FontSize(m.TabIconSize).FlexShrink(0));
                }
                Text(S("__label"), item.Label, TextOptions{}
                                     .Height(SizeFit())
                                     .TextOverflow(options.Tab.TextOverflow.Or(Renderer::TextOverflow::Ellipsis))
                                     .FontColor(labelColor).TextWrap(TextWrap::NoWrap));
            }
            EndContainer();

            if (!options._ShowCloseButtons || !IsClosable(item)) return;

            UI::ButtonOptions closeOpts =
                UI::ButtonOptions{}
                    .Ghost()
                    .Padding(m.ClosePad)
                    .Margin(Margin(0, 0, 0, m.TabPad.Right))
                    .BorderRadius(options.CloseButton.BorderRadius.Or(BorderRadius(Sp(Theme::Spacing::XXS))))
                    .FlexShrink(0)
                    .AlignSelf(AlignSelf::Center)
                    .FontColor(options.CloseButton.IconColor.Or(Theme::GetColor(Theme::ColorToken::Text)))
                    .FontSize(m.CloseIconSize)
                    .KeyboardFocusable(false)
                    .Disabled(m.Disabled);
            out->CloseClicked = IconButton(S("__tabs_close"), IconId::Close, closeOpts).Activated();
        }

        void FitTabsToPinnedHeight(u16 barHeight, u16 contentMinHeight, bool attached, bool hasCustomBarPad, Padding* barPad, Padding* tabPad)
        {
            const u16 reservedV = attached ? barPad->Bottom : (hasCustomBarPad ? (u16)(barPad->Top + barPad->Bottom) : (u16)0);
            const u16 room = barHeight > reservedV ? (u16)(barHeight - reservedV) : 0;

            if (room < (u16)(contentMinHeight + tabPad->Top + tabPad->Bottom))
            {
                u16 slack = room > contentMinHeight ? (u16)(room - contentMinHeight) : 0;
                tabPad->Top = (u16)(slack / 2);
                tabPad->Bottom = (u16)(slack - tabPad->Top);
            }

            const u16 tabHeight = (u16)(contentMinHeight + tabPad->Top + tabPad->Bottom);
            if (attached)
            {
                barPad->Top = room > tabHeight ? (u16)(room - tabHeight) : 0;
            }
            else if (!hasCustomBarPad)
            {
                const u16 freeV = barHeight > tabHeight ? (u16)(barHeight - tabHeight) : 0;
                barPad->Top = (u16)(freeV / 2);
                barPad->Bottom = (u16)(freeV - barPad->Top);
            }
        }

        Padding DefaultBarPadding(const Padding& insets, u16 gap, bool isVertical, bool showCoverStrip = true)
        {
            if (isVertical) return Padding((u16)(insets.Top + gap), 0, insets.Top, insets.Left);
            return Padding(insets.Top, (u16)(insets.Left + gap), showCoverStrip ? (u16)0 : insets.Top, (u16)(insets.Left + gap));
        }

        BarMetrics ResolveBarMetrics(State* state, const Options& options)
        {
            const bool isVertical = (options._Orientation == Orientation::Vertical);
            const ComponentSize size = EffectiveComponentSize(options._Size);
            const ComponentMetrics spec = GetComponentMetrics(size);
            const Padding insets = spec.Insets;

            BarMetrics m;
            m.TabAxis = Axis(options._Orientation);
            m.Disabled = options.Behavior.Disabled.Or(false);
            m.ShowCoverStrip = options._ShowCoverStrip;
            m.ThemeInsets = insets;

            m.Gap = options.Bar.Gap.Or(spec.Gap);
            m.LabelGap = spec.Gap;
            m.BorderRadius = ControlCornerRadius(size);
            m.MinTabWidth = options.Tab.HorizontalMinWidth.Or(Sp(c_minTabWidthDesign));
            m.ShrinkTabWidth = min(m.MinTabWidth, options.Tab.HorizontalShrinkWidth.Or(Sp(c_shrinkTabWidthDesign)));
            m.MaxLabelWidth = options.Tab.MaxLabelWidth.Or(Sp(c_maxLabelWidthDesign));
            m.TabIconSize = options.Tab.IconSize.Or((u16)Theme::FontSize());
            m.CloseIconSize = options.CloseButton.IconSize.Or(Em(Theme::Type::Caption));
            m.NewTabIconSize = options.NewTabButton.IconSize.Or(Sp(Theme::Spacing::L));
            m.TabContentMinHeight = (u16)ComputeControlHeightNoPadding();

            const Renderer::InlineMetrics closeIcon = Renderer::MeasureIcon(IconId::Close, m.CloseIconSize);
            m.ClosePad = options.CloseButton.Padding.Or(FitAffixPadding(closeIcon.Natural.Width, closeIcon.LineBox.Height, insets.Top, m.TabContentMinHeight));
            const Renderer::InlineMetrics newTabIcon = Renderer::MeasureIcon(options.NewTabButton.Icon, m.NewTabIconSize);
            m.NewTabPad = options.NewTabButton.Padding.Or(SquareIconPadding(newTabIcon.Natural.Width, newTabIcon.LineBox.Height, insets.Top));

            const bool hasCustomBarPad = bool(options.Bar.Padding) || bool(options.Layout.Padding);
            m.BarPad = options.Bar.Padding.Or(options.Layout.Padding.Or(DefaultBarPadding(insets, m.Gap, isVertical, m.ShowCoverStrip)));
            m.TabPad = options.Tab.Padding.Or(insets);

            if (!isVertical)
            {
                if (m.ShowCoverStrip)
                {
                    u16 minLeading = CoverStripLeadingInset(options, m.BorderRadius, size);
                    if (m.BarPad.Left < minLeading) m.BarPad.Left = minLeading;
                }
                if (options.Bar.Height)
                {
                    FitTabsToPinnedHeight(*options.Bar.Height, m.TabContentMinHeight, m.ShowCoverStrip, hasCustomBarPad, &m.BarPad, &m.TabPad);
                }
            }

            if (options._ShowCloseButtons && !options.Tab.Padding)
            {
                u16 closeBox = (u16)(closeIcon.LineBox.Height + m.ClosePad.Top + m.ClosePad.Bottom + c_controlBorderFrame);
                u16 centringSlack = m.TabContentMinHeight > closeBox ? (u16)((m.TabContentMinHeight - closeBox) / 2u) : (u16)0;
                m.TabPad.Right = min(m.TabPad.Right, (u16)(m.TabPad.Top + centringSlack));
            }

            m.TabHeight = (u16)(m.TabContentMinHeight + m.TabPad.Top + m.TabPad.Bottom);

            RailUpdateHoverExpand(state, options, isVertical);
            RailResolveWidth(state, options, isVertical, options.Bar.VerticalWidth.Or(Sp(c_railWidthDesign)), options.Bar.CollapsedWidth.Or((u16)(m.TabHeight + m.BarPad.Left + m.BarPad.Right)), &m);

            return m;
        }

        bool IsDetachedHorizontal(const BarMetrics& m) { return !m.TabAxis.Vertical && !m.ShowCoverStrip; }

        Element& OpenBar(const Options& options, const BarMetrics& m)
        {
            const bool isVertical = m.TabAxis.Vertical;
            const Padding barPad = IsDetachedHorizontal(m)
                ? Padding(0, m.BarPad.Right, 0, m.BarPad.Left)
                : Padding(0, m.BarPad.Right, m.BarPad.Bottom, m.BarPad.Left);

            ElementOptions o = ElementOptions{}
                                   .Padding(barPad)
                                   .Gap(m.Gap)
                                   .Layer(Layer::Raised);

            o = isVertical ? o.Width(SizePixels(m.RailWidth)).Height(SizeFill()).FlexDirection(FlexDirection::Column).Overflow(Overflow::Visible)
                           : o.Width(SizeFill())
                                 .Height(options.Bar.Height ? SizePixels(*options.Bar.Height) : SizeFit())
                                 .MinHeight(options.Bar.Height ? SizeFit() : SizePixels((u16)(m.BarPad.Top + m.BarPad.Bottom + m.TabHeight)))
                                 .FlexDirection(FlexDirection::Row)
                                 .AlignItems(AlignItems::Center)
                                 .Overflow(Overflow::Hidden);

            o.Style.BackgroundColor = options.Bar.BackgroundColor;
            o.Style.Material = options.Bar.Material;
            o.Style.Opacity = 1.0f;

            if (options._BarRightClickable) o.Behavior.MouseClickable = true;

            o.Behavior.ArrowNav = isVertical ? ArrowNav::Vertical : ArrowNav::Horizontal;
            o.Behavior.Disabled = m.Disabled;

            return BeginContainer(S("__tabs_bar"), o);
        }

        Element& OpenList(const BarMetrics& m)
        {
            ElementOptions o =
                m.TabAxis.Vertical
                    ? ElementOptions{}.FlexDirection(FlexDirection::Column).AlignItems(AlignItems::Start).Overflow(Overflow::Auto).HideScrollbar().Width(SizeFill()).Height(SizePixels(0))
                    : ElementOptions{}.FlexDirection(FlexDirection::Row).Height(SizeFit()).AlignSelf(m.ShowCoverStrip ? AlignSelf::End : AlignSelf::Center).Overflow(Overflow::Auto).HideScrollbar();

            const Padding listPad = IsDetachedHorizontal(m)
                ? Padding(m.BarPad.Top, 0, m.BarPad.Bottom, 0)
                : Padding(m.BarPad.Top, 0, 0, 0);

            return BeginContainer(S("__tabs_scroll"), o.Padding(listPad).Gap(m.Gap).FlexGrow(m.TabAxis.Vertical ? 1 : 0));
        }

        TabBuildResult BuildTab(const Options& options, const BarMetrics& m, const Item& item, bool isActive, bool isTabStop, bool isLifted, f32 opacity)
        {
            TabResult::Data frame = {};

            TabBuildResult out;
            Color tabBg = ResolveTabBackground(options, isActive, isLifted, &frame);
            BorderRadius radius = ResolveTabCornerRadius(options, m, isActive);

            ElementOptions tabOpts = ResolveTabElementOptions(options, m, item, isActive, isTabStop, isLifted, tabBg, radius);
            const f32 effectiveOpacity = (!m.Disabled && item.Disabled) ? opacity * Theme::DisabledOpacity : opacity;
            if (effectiveOpacity < 1.0f) tabOpts.Style.Opacity = effectiveOpacity;

            Element& tabElement = BeginContainer<TabResult>(KeyedID(S("__tabs_item"), item.StableID), tabOpts);
            auto& data = tabElement.DataAs<TabResult>();
            out.Fresh = !data.Built;
            data.Built = true;
            data.Label = CopyFrameString(item.Label);
            data.Key = item.StableID;
            data.Selected = isActive;
            data.Closable = IsClosable(item);
            data.Disabled = m.Disabled || item.Disabled;
            data.Pinned = item.Pinned;
            data.IsLifted = frame.IsLifted;
            {
                Color labelColor = isActive ? options.Tab.ActiveTextColor.Or(Theme::GetColor(Theme::ColorToken::Text)) : options.Tab.TextColor.Or(Theme::GetColor(Theme::ColorToken::Text));
                Color iconColor = isActive ? options.Tab.ActiveIconColor.Or(options.Tab.IconColor.Or(labelColor)) : options.Tab.IconColor.Or(labelColor);

                if (m.RenderCollapsed || IsCompactPinned(m, item))
                {
                    BuildCollapsedTabBody(item, m, iconColor);
                }
                else
                {
                    BuildExpandedTabBody(options, m, item, labelColor, iconColor, &out);
                }
            }
            ElementResult res = EndContainer();

            out.ID = tabElement.ID;
            out.Clicked = !item.Disabled && res.Activated();
            out.RightClicked = !item.Disabled && res.MouseClicked(::Input::PointerButton::Right);
            out.MiddleClicked = !item.Disabled && res.MouseClicked(::Input::PointerButton::Middle);
            out.DragStarted = !item.Disabled && res.DragStarted();
            out.DragEnded = res.DragEnded();
            bool removeKey = false;
            if (options._ShowCloseButtons && IsClosable(item) && !m.Disabled)
                for (const KeyboardOp& op : TakeKeyboardInput(res.Box)) removeKey |= op.DeletePressed();
            out.RemoveKey = removeKey;
            return out;
        }

        ElementResult BuildNewTabButton(const Options& options, const BarMetrics& m)
        {
            UI::ButtonOptions o = UI::ButtonOptions{}
                                      .Ghost()
                                      .BorderRadius(options.NewTabButton.BorderRadius.Or(BorderRadius(m.BorderRadius)))
                                      .FontColor(options.NewTabButton.IconColor.Or(Theme::GetColor(Theme::ColorToken::Text)))
                                      .FontSize(m.NewTabIconSize)
                                      .FlexShrink(0)
                                      .KeyboardFocusable(options.Behavior.KeyboardFocusable.Or(true))
                                      .Disabled(m.Disabled);
            if (!m.TabAxis.Vertical)
            {
                o.Padding(m.NewTabPad).AlignSelf(AlignSelf::Center);
            }
            else
            {
                const bool collapsed = m.RenderCollapsed;
                const Padding inset = m.ThemeInsets;
                o.Padding(options.NewTabButton.Padding.Or(collapsed ? Padding(inset.Top) : Padding(inset.Top, inset.Top, inset.Top, inset.Left)))
                    .Margin(collapsed ? Margin{} : Margin(0, Sp(Theme::Spacing::XS), 0, 0))
                    .Border(Border{ 0 })
                    .Width(collapsed ? SizeFit() : SizeFill())
                    .AlignSelf(collapsed ? AlignSelf::Center : AlignSelf::Auto)
                    .JustifyContent(collapsed ? JustifyContent::Center : JustifyContent::Start);
            }
            return IconButton(S("__tabs_newtab"), options.NewTabButton.Icon, o);
        }

        Axis AxisOf(const State* state) { return Axis(state->Frame.Style._Orientation); }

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
            const bool outside = state->Frame.Style._AllowTearOut && PointerOutsideBar(state, state->Drag.Outside, pointer);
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
            State::DragMachine* drag = &state->Drag;
            drag->Outside = options._AllowTearOut && drag->Core.Active() && PointerOutsideBar(state, drag->Outside, GetDragState(drag->ElemID).Position);
            return Animate(&drag->HideAnim, drag->Outside ? 1.0f : 0.0f, Motion::State);
        }

        void EnsureDragModel(const Item* tabs, u32 count, DragFrame* frame)
        {
            if (frame->Model.Items || count == 0) return;
            auto* items = SArena_PushArrayRaw<ReorderCore::Item>(GetArena(), count);
            for (u32 i = 0; i < count; ++i) items[i] = { .Key = tabs[i].StableID };
            frame->Items = items;
            frame->Model = { items, count };
        }

        bool DragSync(State* state, const Item* tabs, u32 count, DragFrame* frame, bool dragAllowed)
        {
            State::DragMachine* drag = &state->Drag;
            const bool open = drag->Core.Active();
            if (!open && !drag->Core.Arranged())
            {
                frame->DragIndex = -1;
                return false;
            }
            EnsureDragModel(tabs, count, frame);

            const bool snap = ReorderCore::Sync(&drag->Core, frame->Model, dragAllowed);
            const DragState engine = GetDragState(drag->ElemID);
            if (open && (!engine.SourceID.IsValid() || engine.Cancelled)) ReorderCore::Cancel(&drag->Core);
            if (open && !drag->Core.Active())
            {
                CancelDrag(drag->ElemID);
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
            if (!drag->Core.Arranged()) *drag = {};
            frame->DragIndex = (i32)ReorderCore::Find(frame->Model, drag->Core.SourceKey);
            return snap;
        }

        void DragBegin(State* state, const Item* tabs, u32 count, DragFrame* frame, ElementID tabID, u32 index, u32 stableID)
        {
            state->Drag = {};
            Element* tab = GetElement(tabID);
            if (!tab) return;
            const Axis axis = AxisOf(state);
            const DragState engine = GetDragState(tabID);
            if (!engine.SourceID.IsValid() || engine.Cancelled) return;
            EnsureDragModel(tabs, count, frame);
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
            const f32 step = speed * UI::GetFrameDeltaMs() / 1000.0f;
            const f32 scrolled = axis.Vertical ? list->Scroll.TargetY : list->Scroll.TargetX;
            const i32 target = (i32)(scrolled + (step > 0.0f ? max(step, 1.0f) : min(step, -1.0f)));
            ScrollTo(listID, axis.Vertical ? ScrollOffset{ 0, target } : ScrollOffset{ target, 0 });
            UI::RequestNextFrame(UI::FrameReason::Animation);
        }

        void DragCommit(State* state, DragFrame* frame, BarResult* result)
        {
            if (!state->Drag.ElemID.IsValid() || !GetDragState(state->Drag.ElemID).Released) return;
            if (frame->Result.Dragging && frame->DragIndex >= 0) state->Frame.Bar.DragKey = (u32)frame->Model.Items[frame->DragIndex].Key;
            const auto& move = frame->Result.Reorder;
            if (move.Valid)
            {
                const i32 from = (i32)ReorderCore::Find(frame->Model, move.SourceKey);
                const i32 insertion = (i32)ReorderCore::Find(frame->Model, move.AnchorKey) + (move.After ? 1 : 0);
                const i32 to = insertion > from ? insertion - 1 : insertion;
                const auto& bar = state->Frame.Bar;
                const bool crossesPinned = from >= 0 && to >= 0 && (u32)from < bar.Count && (u32)to < bar.Count
                                           && bar.Tabs[from].Pinned != bar.Tabs[to].Pinned;
                if (!crossesPinned)
                {
                    result->TabsReordered = true;
                    result->ReorderFromIndex = from;
                    result->ReorderToIndex = to;
                }
                else
                {
                    state->Drag = {};
                    frame->DragIndex = -1;
                }
            }
            else
            {
                state->Drag = {};
                frame->DragIndex = -1;
            }
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        void DragAnimateTabs(State* state, const DragFrame& frame, const ElementID* tabElements, u32 count, u16 tabGap)
        {
            const Axis axis = AxisOf(state);
            const State::DragMachine& drag = state->Drag;
            const bool arranged = drag.Core.Arranged();
            auto* offsets = arranged && count > 0 ? SArena_PushArrayRaw<f32>(GetArena(), count) : nullptr;
            if (arranged) ReorderCore::Displacements(drag.Core, frame.Model, offsets);
            for (u32 i = 0; i < count; ++i)
            {
                Element* tab = GetElement(tabElements[i]);
                if (!tab) continue;
                auto* anim = &tab->DataAs<TabResult>();
                if (!arranged && (!anim->OffsetAnim.Initialized || (anim->OffsetAnim.Finished && anim->OffsetAnim.Value == 0.0f && anim->OffsetAnim.Target == 0.0f)))
                    continue;
                f32 offset = arranged ? offsets[i] : 0;
                if (arranged && drag.Outside && (i32)i > frame.DragIndex) offset = -(f32)(drag.TabMainSize + tabGap);
                const bool source = arranged && (i32)i == frame.DragIndex;
                const f32 animated = Animate(&anim->OffsetAnim, offset, source ? 0.0f : Motion::State);
                tab->VisualTransform = axis.MainTranslate(animated);
                if (arranged) tab->Behavior.SuppressHoverOverlay = tab->Behavior.SuppressPressedOverlay = true;
            }
        }

        void DragAnimateNewTab(State* state, const DragFrame& frame, Element* group, u16 tabGap, bool snap)
        {
            const State::DragMachine& drag = state->Drag;
            const bool closing = drag.Core.Arranged() && drag.Outside && frame.DragIndex >= 0;
            if (snap) Snap(&state->NewTabOffsetAnim, 0.0f);
            const f32 animated = Animate(&state->NewTabOffsetAnim, closing ? -(f32)(drag.TabMainSize + tabGap) : 0.0f, Motion::State);
            group->VisualTransform = AxisOf(state).MainTranslate(animated);
        }

        void DragSnapTabs(const ElementID* tabElements, u32 count)
        {
            for (u32 i = 0; i < count; ++i)
            {
                if (Element* tab = GetElement(tabElements[i]))
                {
                    Snap(&tab->DataAs<TabResult>().OffsetAnim, 0.0f);
                    tab->State.HotT = tab->State.ActiveT = 0.0f;
                    tab->State.HotSettling = tab->State.ActiveSettling = false;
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

        bool IsTabAction(Input::ActionHandle action)
        {
            return action.Value >= Input::Builtins::NewTab.Value
                && action.Value <= Input::Builtins::SelectTab[Input::Builtins::SelectTabCount - 1].Value;
        }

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

        bool IsTabRoot(const Element* element)
        {
            return element && element->Is<Result>();
        }

        bool OwnsTabHotKeys(Element* root)
        {
            if (!root || !IsInActiveFocusScope(root)) return false;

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

        i32 ConsumeHotkeysImpl(const Item* tabs, u32 count, i32 activeIndex, HotKeys hotkeys)
        {
            if (count == 0 || !hotkeys._Enabled) return -1;

            auto stepEnabled = [&](i32 delta) -> i32 {
                if (!tabs) return delta < 0 ? PreviousTabIndex(count, activeIndex, hotkeys._Wrap) : NextTabIndex(count, activeIndex, hotkeys._Wrap);
                i32 idx = activeIndex < 0 ? (delta > 0 ? -1 : (i32)count) : activeIndex;
                for (u32 n = 0; n < count; ++n)
                {
                    idx += delta;
                    if (hotkeys._Wrap) idx = (idx + (i32)count) % (i32)count;
                    else if (idx < 0 || idx >= (i32)count) return -1;
                    if (!tabs[idx].Disabled) return idx;
                }
                return -1;
            };

            if (ConsumeTabAction(Input::Builtins::PreviousTab)) return stepEnabled(-1);
            if (ConsumeTabAction(Input::Builtins::NextTab)) return stepEnabled(1);

            for (u32 number = 1; number <= Input::Builtins::SelectTabCount; number++)
            {
                const i32 target = NumberedTabIndex(count, number);
                if (target < 0 || (tabs && tabs[target].Disabled)) continue;
                if (ConsumeTabAction(Input::Builtins::SelectTab[number - 1])) return target;
            }
            return -1;
        }

        void ProcessTabHotKeys(State* state, const Options& options, BarResult* result)
        {
            if (!options.HotKeys._Enabled || options.Behavior.Disabled.Or(false) || state->Drag.Core.Active())
            {
                return;
            }

            if (!OwnsTabHotKeys(GetElement(state->Frame.RootID))) return;

            if (options._ShowNewTabButton && ConsumeTabAction(Input::Builtins::NewTab))
            {
                result->NewTabClicked = true;
            }

            const u32 count = state->Frame.Bar.Count;
            const i32 activeIndex = state->Frame.Bar.ActiveIndex;
            const Item* tabs = state->Frame.Bar.Tabs;
            if (count == 0) return;

            const i32 selected = ConsumeHotkeysImpl(tabs, count, activeIndex, options.HotKeys);
            if (selected >= 0 && result->ClickedIndex < 0) result->ClickedIndex = selected;

            if (options._ShowCloseButtons && activeIndex >= 0 && activeIndex < (i32)count && tabs && IsClosable(tabs[activeIndex]) && ConsumeTabAction(Input::Builtins::CloseTab) && result->ClosedIndex < 0)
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
            if (!state->Frame.Bar.DragKey) return;
            const DragState drag = GetDragState();
            if (!drag.SourceID.IsValid() || drag.Cancelled) return;

            if (drag.DragID.IsValid())
            {
                result->Drag.Active = true;
                result->Drag.OutsideBar = state->Drag.Outside;
                result->Drag.StableID = state->Frame.Bar.DragKey;
            }
            else if (drag.Released)
            {
                result->Drag.StableID = state->Frame.Bar.DragKey;
                result->Drag.EndedOutside = !PointHitsElement(GetElement(state->BarElementID), drag.Position);
            }
        }

        i32 FindTabIndexByStableID(const Item* tabs, u32 count, u32 stableID)
        {
            for (u32 i = 0; i < count; ++i) if (tabs[i].StableID == stableID) return (i32)i;
            return -1;
        }

        void SeedContentTransition(State* state, const Options& options, i32 clickedIndex)
        {
            const u32 seeded = state->ContentSeededStableID;
            state->ContentSeededStableID = 0;

            const Item* tabs = state->Frame.Bar.Tabs;
            const u32 count = state->Frame.Bar.Count;
            const i32 activeIndex = state->Frame.Bar.ActiveIndex;
            if (!options._AnimateTransitions || state->Frame.Bar.Snap || !tabs || count == 0) return;

            if (activeIndex >= 0 && (u32)activeIndex < count)
            {
                const u32 activeStableID = tabs[activeIndex].StableID;
                if (state->ContentActiveStableID && activeStableID != state->ContentActiveStableID && activeStableID != seeded)
                {
                    const i32 from = FindTabIndexByStableID(tabs, count, state->ContentActiveStableID);
                    SeedTransition(&state->Content, (from < 0 || activeIndex > from) ? 1 : -1, state->Frame.Style._Orientation);
                }
                state->ContentActiveStableID = activeStableID;
            }

            if (clickedIndex >= 0 && (u32)clickedIndex < count && clickedIndex != activeIndex)
            {
                SeedTransition(&state->Content, clickedIndex > activeIndex ? 1 : -1, state->Frame.Style._Orientation);
                state->ContentSeededStableID = tabs[clickedIndex].StableID;
            }
        }

        struct BarBuild
        {
            const Item* Tabs = nullptr;
            u32 Count = 0;
            i32 ActiveIndex = -1;
            ElementID* TabElements = nullptr;
            DragFrame Drag = {};
            f32 HideT = 0.0f;
            i32 ClickedIndex = -1;
            u8 Snap : 1 = false;
            u8 ClickEndedDrag : 1 = false;
            u8 ActiveFresh : 1 = false;

            bool HasActive() const { return ActiveIndex >= 0 && (u32)ActiveIndex < Count; }
            ElementID ActiveTab() const { return HasActive() ? TabElements[ActiveIndex] : ElementID{}; }
        };

        Result::Data& PublishRootData(State* state, const BarBuild& b)
        {
            auto& data = GetElement(state->Frame.RootID)->DataAs<Result>();
            data.Count = b.Count;
            data.ActiveIndex = b.ActiveIndex;
            data.ActiveKey = b.HasActive() ? b.Tabs[b.ActiveIndex].StableID : 0;
            return data;
        }

        void BuildTabs(State* state, const BarMetrics& m, BarBuild* b, Result::Data* strip, bool dragAllowed, BarResult* result)
        {
            const Options& options = state->Frame.Style;
            i32 tabStop = b->HasActive() && !b->Tabs[b->ActiveIndex].Disabled ? b->ActiveIndex : -1;
            if (tabStop < 0)
            {
                for (u32 i = 0; i < b->Count; ++i)
                {
                    if (!b->Tabs[i].Disabled)
                    {
                        tabStop = (i32)i;
                        break;
                    }
                }
            }
            for (u32 index = 0; index < b->Count; index++)
            {
                const Item& item = b->Tabs[index];
                S_FAIL_IF(item.StableID == 0, S("Tabs::Item::StableID must be non-zero"));
                const bool isActive = b->ActiveIndex == (i32)index;
                const bool isLifted = b->Drag.DragIndex == (i32)index && state->Drag.Core.Arranged();

                const TabBuildResult tab = BuildTab(options, m, item, isActive, (i32)index == tabStop, isLifted, isLifted ? 1.0f - b->HideT : 1.0f);
                b->TabElements[index] = tab.ID;
                if (isActive) b->ActiveFresh = tab.Fresh;
                if (strip && isLifted && !isActive && b->HideT < 1.0f) strip->LiftedTabElementID = tab.ID;

                if (IsClosable(item) && (tab.CloseClicked || tab.RemoveKey || (tab.MiddleClicked && options._CloseOnMiddleClick)))
                {
                    result->ClosedIndex = (i32)index;
                    CancelDrag(state->Drag.ElemID);
                    state->Drag = {};
                    b->Drag.DragIndex = -1;
                }
                if (dragAllowed && !item.Disabled && tab.DragStarted) DragBegin(state, b->Tabs, b->Count, &b->Drag, tab.ID, index, item.StableID);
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
            if (state->Drag.Core.Phase == ReorderCore::Phase::Dragging) state->Frame.Bar.DragKey = (u32)state->Drag.Core.SourceKey;
            if (b->Snap) DragSnapTabs(b->TabElements, b->Count);
            DragAnimateTabs(state, b->Drag, b->TabElements, b->Count, m.Gap);
        }

        void RevealActiveTab(State* state, const BarBuild& b, ElementID listID)
        {
            if (!b.HasActive()) return;
            const u32 key = b.Tabs[b.ActiveIndex].StableID;
            if (key == state->RevealedActiveStableID || (!b.ActiveFresh && ScrollIntoView(b.ActiveTab(), listID))) state->RevealedActiveStableID = key;
        }

        ElementResult BuildNewTabArea(State* state, const BarMetrics& m, const BarBuild& b)
        {
            const Options& options = state->Frame.Style;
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
                if (options._ShowCloseButtons && IsClosable(b.Tabs[b.Count - 1])) tabInset = (u16)(tabInset + c_controlBorderWidth + m.ClosePad.Right);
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

    u16 TabHeight(Opt<ComponentSize> size) { return (u16)ComputeControlHeight(EffectiveComponentSize(size)); }

    u16 DefaultBarHeight(Opt<ComponentSize> size)
    {
        const ComponentMetrics spec = GetComponentMetrics(EffectiveComponentSize(size));
        const Padding barPad = DefaultBarPadding(spec.Insets, spec.Gap, false);

        return (u16)(barPad.Top + barPad.Bottom + TabHeight(size));
    }

    void SeedTransition(ContentTransition* transition, i32 direction, Orientation orientation)
    {
        if (!transition || direction == 0) return;
        transition->_Vertical = (orientation == Orientation::Vertical);

        const f32 distance = (f32)((direction > 0 ? 1 : -1) * (i32)Sp(Theme::Spacing::M));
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
        return ConsumeHotkeysImpl(nullptr, count, activeIndex, hotkeys);
    }

    namespace
    {
        UI::Internal::StatePool<State> g_statePool("UI::Tabs::State");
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
        state->Frame = { .RootID = root.ID, .Style = options };
        return root;
    }

    Element& BeginBar(State* state, const Item* tabs, u32 count, i32 activeIndex)
    {
        const Options& options = state->Frame.Style;
        const bool enabled = !options.Behavior.Disabled.Or(false);
        const bool reorderAllowed = enabled && options._AllowReorder;
        const bool dragAllowed = enabled && (options._AllowReorder || options._AllowTearOut);

        auto& bar = state->Frame.Bar;
        bar = { .Tabs = tabs, .Count = count, .ActiveIndex = activeIndex };
        BarResult& result = bar.Result;
        BarBuild b = { tabs, count, activeIndex };
        b.TabElements = count > 0 ? SArena_PushArray<ElementID>(GetArena(), count) : nullptr;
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
        RevealActiveTab(state, b, listID);
        EndContainer();

        if (BuildNewTabArea(state, m, b).Activated()) result.NewTabClicked = true;

        bar.Snap = b.Snap;
        return *GetElement(barID);
    }

    BarResult EndBar(State* state)
    {
        const Options& options = state->Frame.Style;
        const bool isVertical = (options._Orientation == Orientation::Vertical);
        BarResult result = state->Frame.Bar.Result;

        ElementResult barResult = EndContainer();
        state->BarWasMouseOver = (isVertical && barResult.MouseOver()) ? 1 : 0;
        if (options._BarRightClickable) result.BarRightClicked = barResult.MouseClicked(::Input::PointerButton::Right);

        ProcessTabHotKeys(state, options, &result);

        ResolveBarGeometry(state, &result);
        ResolveBarDrag(state, &result);
        SeedContentTransition(state, options, result.ClickedIndex);

        state->Frame.Bar = {};
        return result;
    }

    HitTestResult HitTestBar(const State* state, Point32 point)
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
            if (IsTabAction(evt->Action)) return true;
        }
        return false;
    }

    Result End(State* state)
    {
        S_FAIL_IF(!state);
        S_FAIL_IF(!state->Frame.RootID.IsValid());

        state->Frame = {};

        return MakeResult<Result>(EndContainer());
    }

    Element& BeginContent(State* state, const SChar* id, const ElementOptions& options)
    {
        u16 ecr = ControlCornerRadius(EffectiveComponentSize(state->Frame.Style._Size));

        ElementOptions opts = options;
        opts.Layout.Width = options.Layout.Width.Or(SizeFill());
        opts.Layout.Height = options.Layout.Height.Or(SizeFill());
        opts.Layout.Border = options.Layout.Border.Or(Border{ 1 });
        opts.Layout.Overflow = options.Layout.Overflow.Or(Overflow::Hidden);
        opts.Layout.Margin = options.Layout.Margin.Or(state->Frame.Style.Content.Margin.Or(Margin{}));
        opts.Style.BackgroundColor = options.Style.BackgroundColor.Or(DefaultTabContentBackground());
        opts.Style.BorderRadius = options.Style.BorderRadius.Or(state->Frame.Style.Content.BorderRadius.Or(BorderRadius(ecr)));
        opts.Style.BorderColor = options.Style.BorderColor.Or(Chrome::EdgeColor(Chrome::Edge::Quiet));

        if (state->Frame.Style._AnimateTransitions)
        {
            return BeginTransition(&state->Content, id, opts);
        }
        return BeginContainer(id, opts);
    }

    ElementResult EndContent(State* state) { return EndTransition(&state->Content); }
}
