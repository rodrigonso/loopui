#include "loopui/pch.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/tabs/tabs.h"
#include "loopui/ui/components/tabs/tabs_internal.h"
#include "loopui/platform/renderer/renderer.h"

// Cover strip — the "folder" effect that fuses the active tab into the content.
//
// The active tab bleeds one pixel past the bar's content-facing edge and two concave
// shoulders flare off its near corners to meet the content edge. Drawn from the tabs ROOT
// above both the bar and the content, which is what hides the
// content's border across the tab's footprint.
//
// Both orientations are the SAME shape in (main, cross) space, so the outline is traced
// once and only the final point mapping knows about the axis.

namespace UI::Tabs
{
    namespace
    {
        // Bleed into the content area, hiding the seam at the tab's near edge.
        constexpr i32 kCoverStripOverlapPx = 1;

        //   main  runs along the bar (x horizontal, y vertical)
        //   cross runs toward the content (y horizontal, x vertical)
        struct CoverStripGeom
        {
            Axis TabAxis{ Orientation::Horizontal };
            f32 MainStart = 0; // leading main edge of the tab
            f32 MainEnd = 0;   // trailing main edge
            f32 CrossFar = 0;  // edge away from the content
            f32 CrossNear = 0; // edge meeting the content
            f32 Baseline = 0;  // content edge, incl. the overlap
            f32 Radius = 0;    // corner radius (max of the tab's four corners)
            bool StartShoulder = false;
            bool EndShoulder = false;
        };

        // Reorder moves tabs with a main-axis VisualTransform, which the strip must apply
        // itself: drawn from the root, it misses the tab's own transform stack.
        Rect32 DraggedRect(const Element* tab, Axis axis)
        {
            return axis.ShiftMain(tab->Geometry.BorderRect,
                axis.Main({ tab->VisualTransform.TranslateX, tab->VisualTransform.TranslateY }));
        }

        // False when there is nothing to draw. Shoulders are dropped where they would
        // spill past the bar bounds, leaving a square corner instead.
        bool ResolveCoverStripGeom(const Result::Data* rd, CoverStripGeom* out)
        {
            Element* bar = GetElement(rd->BarElementID);
            Element* tab = GetElement(rd->ActiveTabElementID);
            if (!bar || !tab || !tab->Internal.Visible) return false;

            const Axis axis(rd->IsVertical ? Orientation::Vertical : Orientation::Horizontal);
            const Rect32 tr = DraggedRect(tab, axis);
            const Rect32 barRect = bar->Geometry.BorderRect;

            const CornerRadius cr = rd->ActiveCornerRadius;
            const i32 r = max(cr.TopLeft, max(cr.TopRight, max(cr.BottomRight, cr.BottomLeft)));

            out->TabAxis = axis;
            out->MainStart = (f32)axis.MainStart(tr);
            out->MainEnd = (f32)axis.MainEnd(tr);
            out->CrossFar = (f32)axis.CrossStart(tr);
            out->CrossNear = (f32)axis.CrossEnd(tr);
            out->Baseline = (f32)(axis.CrossEnd(tr) + kCoverStripOverlapPx);
            out->Radius = (f32)r;
            out->StartShoulder = (axis.MainStart(tr) - r) >= axis.MainStart(barRect);
            out->EndShoulder = (axis.MainEnd(tr) + r) <= axis.MainEnd(barRect);
            return true;
        }

        // Traces in (main, cross) space, mapping to screen x/y on the way out. Every arc is
        // a quarter circle, so AppendArc's shortest-sweep normalisation picks the right
        // direction under either mapping.
        struct OutlineTracer
        {
            Renderer::PathBuilder* Path;
            Axis TabAxis;

            f32 X(f32 main, f32 cross) const { return TabAxis.Vertical ? cross : main; }
            f32 Y(f32 main, f32 cross) const { return TabAxis.Vertical ? main : cross; }

            void MoveTo(f32 main, f32 cross) const { Path->MoveTo(X(main, cross), Y(main, cross)); }
            void LineTo(f32 main, f32 cross) const { Path->LineTo(X(main, cross), Y(main, cross)); }

            // Arc from the current point to (main, cross), centred on the pair.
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

        // The one outline both the stroke and the fill are traced from. includeBody joins
        // the two shoulders around the tab's far edge for the full folder silhouette (the
        // border stroke), or straight across its near edge for just the overlap band (the
        // fill — the tab paints its own body, and filling here would cover the label).
        void TraceCoverStrip(Renderer::PathBuilder* path, const CoverStripGeom& g, bool includeBody)
        {
            const OutlineTracer t{ path, g.TabAxis };
            const f32 s = g.MainStart, e = g.MainEnd;
            const f32 far = g.CrossFar, near = g.CrossNear;
            const f32 r = g.Radius, base = g.Baseline;

            // Concave arc from the content edge up into the tab's near corner.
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

            // Trailing shoulder, mirroring the leading one.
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

        // Everything the strip can put ink on, padded for the stroke's half-width and the
        // shoulders' flare.
        Rect32 StripBounds(const CoverStripGeom& g)
        {
            const i32 mainLo = (i32)floorf(g.MainStart - g.Radius) - 1;
            const i32 mainHi = (i32)ceilf(g.MainEnd + g.Radius) + 1;
            const i32 crossLo = (i32)floorf(min(g.CrossFar, g.Baseline)) - 1;
            const i32 crossHi = (i32)ceilf(max(g.CrossFar, g.Baseline)) + 1;

            return g.TabAxis.Vertical ? Rect32{ crossLo, mainLo, crossHi, mainHi } : Rect32{ mainLo, crossLo, mainHi, crossHi };
        }

        // area minus hole, as up to four disjoint rects. Clips are integral and
        // pixel-snapped, so drawing the path once per part covers each pixel exactly once
        // and leaves no seam along the cuts.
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
            // Fades with the active tab when it is being torn out of the bar.
            const f32 alpha = 1.0f - rd->HideT;
            const Color borderColor = rd->ActiveBorderColor.Or(Chrome::EdgeColor(Chrome::Edge::Quiet));

            auto trace = [&](bool includeBody, Renderer::PathStyle style)
            {
                Renderer::PathBuilder path(GetArena(), 10);
                TraceCoverStrip(&path, g, includeBody);
                Renderer::DrawPath(path.View(), style);
            };

            trace(/*includeBody*/ false, Renderer::PathStyle{}.Fill(rd->ActiveBgColor.ScaleAlpha(alpha)));
            trace(/*includeBody*/ true, Renderer::PathStyle{}.Stroke(borderColor.ScaleAlpha(alpha), 1.0f).AlignStrokeToPixelGrid());
        }

    } // namespace

    Result::Data* StripDataOf(ElementID rootID)
    {
        Element* root = GetElement(rootID);
        return root && root->Is<Result>() ? &root->DataAs<Result>() : nullptr;
    }

    CornerRadius CoverStripCornerRadius(CornerRadius radius, Axis axis)
    {
        return axis.Vertical ? CornerRadius(radius.TopLeft, 0, 0, radius.BottomLeft) : CornerRadius(radius.TopLeft, radius.TopRight, 0, 0);
    }

    // A foreground runs after the element's children and after its own clip is popped, so
    // drawing from the root puts the strip above both the bar and the content. Drawing
    // from the bar instead only works while the bar out-ranks the content, and Layer
    // orders siblings only, so any container the caller wraps the bar in would break it.
    void RenderCoverStrip(Element* element)
    {
        DefaultRenderForeground(element);

        auto* rd = &element->DataAs<Result>();
        if (!rd->ShowCoverStrip) return;
        if (rd->HideT >= 1.0f) return;

        CoverStripGeom g;
        if (!ResolveCoverStripGeom(rd, &g)) return;

        // A lifted tab should float above the strip, but foregrounds run after every
        // descendant, which puts the strip unconditionally on top. The only way underneath
        // is to cut the tab's footprint out of the bounds.
        Element* lifted = GetElement(rd->LiftedTabElementID);
        if (!lifted)
        {
            DrawStrip(rd, g);
            return;
        }

        Rect32 parts[4];
        const u32 partCount = SubtractRect(StripBounds(g), DraggedRect(lifted, g.TabAxis), parts);
        for (u32 i = 0; i < partCount; i++)
        {
            Renderer::PushClipRect(parts[i]);
            DrawStrip(rd, g);
            Renderer::PopClipRect();
        }
    }
}
