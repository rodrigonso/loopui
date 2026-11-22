#include "loopui/pch.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/tabs/tabs.h"
#include "loopui/ui/components/tabs/tabs_internal.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI::Tabs
{
    namespace
    {
        constexpr i32 kCoverStripOverlapPx = 1;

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
            return InRootSpace(axis.ShiftMain(tab->Geometry.BorderRect, axis.Main({ tab->VisualTransform.TranslateX, tab->VisualTransform.TranslateY })), tab, root);
        }

        Rect32 MainAxisClip(const Element* tab, const Element* root, Axis axis)
        {
            const Rect32 clip = InRootSpace(tab->Geometry.ClipRect, tab, root);
            const Rect32 box = root->Geometry.BorderRect;
            return axis.Vertical ? Rect32{ box.Left, clip.Top - 1, box.Right, clip.Bottom + 1 } : Rect32{ clip.Left - 1, box.Top, clip.Right + 1, box.Bottom };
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
            out->Baseline = (f32)(axis.CrossEnd(tr) + kCoverStripOverlapPx);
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

            trace( false, Renderer::PathStyle{}.Fill(rd->ActiveBgColor.ScaleAlpha(alpha)));
            trace( true, Renderer::PathStyle{}.Stroke(borderColor.ScaleAlpha(alpha), 1.0f).AlignStrokeToPixelGrid());
        }

    }

    Result::Data* StripDataOf(ElementID rootID)
    {
        Element* root = GetElement(rootID);
        return root && root->Is<Result>() ? &root->DataAs<Result>() : nullptr;
    }

    BorderRadius CoverStripCornerRadius(BorderRadius radius, Axis axis)
    {
        return axis.Vertical ? BorderRadius(radius.TopLeft, 0, 0, radius.BottomLeft) : BorderRadius(radius.TopLeft, radius.TopRight, 0, 0);
    }

    void RenderCoverStrip(Element* element)
    {
        DefaultRenderForeground(element);

        auto* rd = &element->DataAs<Result>();
        if (!rd->ShowCoverStrip) return;
        if (rd->HideT >= 1.0f) return;

        CoverStripGeom g;
        if (!ResolveCoverStripGeom(element, rd, &g)) return;

        Renderer::PushClipRect(MainAxisClip(GetElement(rd->ActiveTabElementID), element, g.TabAxis));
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
}
