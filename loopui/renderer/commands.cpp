#include "loopui/pch_platform.h"

#include <utility>

#include "loopui/renderer/internal/draw_list.h"
#include "loopui/renderer/renderer_internal.h"

namespace Renderer
{
    bool Internal::TracksOpaqueFills()
    {
        return g_frameState->DrawList.Antialiasing == TextAntialiasing::Adaptive;
    }

    void Internal::PushOpaqueFillScope(OpaqueFillRange& previous)
    {
        auto& fill = g_frameState->DrawList.OpaqueFill;
        previous = fill;
        fill = { previous.Count ? &previous : previous.Parent, 0, 0 };
    }

    void Internal::PopOpaqueFillScope(const OpaqueFillRange& previous)
    {
        g_frameState->DrawList.OpaqueFill = previous;
    }

    Rect32f Internal::CurrentClipBounds()
    {
        const Rect32 clip = DrawListCurrentClip().ScissorRect;
        const Matrix3x2& m = g_frameState->CurrentTransform;
        const f32 dpi = g_frameState->DpiScale;
        if (m.M11 == 0.0f || m.M22 == 0.0f) return {};
        const f32 left = (clip.Left / dpi - m.M31) / m.M11, right = (clip.Right / dpi - m.M31) / m.M11;
        const f32 top = (clip.Top / dpi - m.M32) / m.M22, bottom = (clip.Bottom / dpi - m.M32) / m.M22;
        return { min(left, right), min(top, bottom), max(left, right), max(top, bottom) };
    }

    namespace
    {
        struct Widths
        {
            i16 L, T, R, B;

            bool Uniform() const { return L == T && T == R && R == B; }
            bool Any() const { return L > 0 || T > 0 || R > 0 || B > 0; }
        };

        Rect32f PhysicalClipRect(Rect32 rect, bool snap)
        {
            const f32 dpi = g_frameState->DpiScale;
            f32 x, y, w, h;
            TransformRect((f32)rect.Left, (f32)rect.Top, (f32)(rect.Right - rect.Left), (f32)(rect.Bottom - rect.Top),
                g_frameState->CurrentTransform, x, y, w, h);
            const Rect32f bounds = { x * dpi, y * dpi, (x + w) * dpi, (y + h) * dpi };
            if (!snap || !ShouldSnapToPixelGrid()) return bounds;
            return { SnapPhysical(bounds.Left), SnapPhysical(bounds.Top), SnapPhysical(bounds.Right), SnapPhysical(bounds.Bottom) };
        }

        f32 PhysicalThickness(f32 logicalThickness)
        {
            return ShouldSnapToPixelGrid() ? SnapThickness(logicalThickness, g_frameState->DpiScale)
                                           : logicalThickness * PhysicalLengthScale();
        }

        f32 PhysicalBorderWidth(i16 logicalWidth) { return logicalWidth > 0 ? PhysicalThickness((f32)logicalWidth) : 0.0f; }

        f32 EdgeOffset(f32 physicalOrigin, i32 logicalOffset, f32 dpi)
        {
            return SnapPhysical(physicalOrigin + (f32)logicalOffset * dpi);
        }

        DrawInstance* PushPhysicalQuad(f32 x, f32 y, f32 w, f32 h, Color color, u32 clip, QuadMode mode)
        {
            DrawInstance* inst = DrawListPushQuad(nullptr, clip, mode);
            inst->PosX = x;
            inst->PosY = y;
            inst->SizeW = w;
            inst->SizeH = h;
            inst->Color = PackPremulColor(color, g_frameState->CurrentOpacity);
            return inst;
        }

        DrawInstance* EmitQuad(f32 x, f32 y, f32 w, f32 h, Color color, bool snap, QuadMode mode = QuadMode::Standard)
        {
            const f32 pad = snap ? 0.0f : 1.0f;
            PreparedPhysicalRect phys;
            if (!PreparePhysicalRectForDraw(x, y, w, h, &phys, snap, pad)) return nullptr;

            const u32 clip = DrawListResolveClip(phys.X - pad, phys.Y - pad, phys.W + 2.0f * pad, phys.H + 2.0f * pad);
            DrawInstance* inst = PushPhysicalQuad(phys.X, phys.Y, phys.W, phys.H, color, clip, mode);
            if (!snap) inst->Flags = LoopUIDrawFlagExpandAA;
            return inst;
        }

        DrawInstance* EmitRect(Rect32 position, Color color, ShadingType type, Corners radii)
        {
            DrawInstance* inst = EmitQuad((f32)position.Left, (f32)position.Top, (f32)(position.Right - position.Left),
                (f32)(position.Bottom - position.Top), color, ShouldSnapToPixelGrid());
            if (!inst) return nullptr;

            PhysicalCornerRadii(inst->CornerRadii, radii, inst->SizeW, inst->SizeH);
            inst->Flags |= (u32)type;
            return inst;
        }

        constexpr i64 c_minSplitArea = 256 * 256;

        QuadMode FillMode(f32 x, f32 y, f32 w, f32 h, Color color, const ClipData& clip)
        {
            if (w * h < c_minSplitArea || clip.Mask || g_frameState->CurrentOpacity < 1.0f) return QuadMode::Standard;
            if (color.A == 255) return QuadMode::Opaque;

            const Size32 viewport = g_frameState->CurrentFrameSize;
            const f32 viewportArea = (f32)viewport.Width * (f32)viewport.Height;
            const f32 visibleW = min(x + w, clip.Right) - max(x, clip.Left);
            const f32 visibleH = min(y + h, clip.Bottom) - max(y, clip.Top);
            return visibleW * visibleH >= max((f32)c_minSplitArea, viewportArea / 8.0f) ? QuadMode::FlatAlpha : QuadMode::Standard;
        }

        void PushPhysicalFillRect(f32 x, f32 y, f32 w, f32 h, Color color, u32 clip)
        {
            const QuadMode mode = FillMode(x, y, w, h, color, g_frameState->DrawList.Clips.Data[clip]);
            DrawInstance* inst = PushPhysicalQuad(x, y, w, h, color, clip, mode);
            inst->Flags = (u32)ShadingType::SolidRect | LoopUIDrawFlagNoSDF;
        }

        void EmitPhysicalFillRect(f32 x, f32 y, f32 w, f32 h, Color color)
        {
            if (w <= 0.0f || h <= 0.0f) return;
            if (!PhysicalRectIntersectsCurrentClip(x, y, w, h)) return;

            const u32 clip = DrawListResolveClip(x, y, w, h);
            const DrawList& dl = g_frameState->DrawList;
            const u32 mask = dl.Clips.Data[clip].Mask;
            if (mask != 0 && w * h >= c_minSplitArea)
            {
                const ClipData& c = dl.Clips.Data[mask];
                const f32 cT = c.CenterY - c.HalfH;
                const f32 cB = c.CenterY + c.HalfH;
                const f32 topR = max(c.Radii[0], c.Radii[1]);
                const f32 botR = max(c.Radii[2], c.Radii[3]);
                const f32 y0 = y;
                const f32 y1 = y + h;
                const f32 splitTop = topR > 0.0f ? min(y1, max(y0, ceilf(cT + topR + 0.5f))) : y0;
                const f32 splitBot = botR > 0.0f ? max(splitTop, min(y1, floorf(cB - botR - 0.5f))) : y1;
                const f32 midH = splitBot - splitTop;
                if (midH >= 64.0f && midH < h)
                {
                    auto EmitStripPhysical = [&](f32 sy, f32 sh)
                    {
                        if (sh <= 0.0f || !PhysicalRectIntersectsCurrentClip(x, sy, w, sh)) return;
                        PushPhysicalFillRect(x, sy, w, sh, color, DrawListResolveClip(x, sy, w, sh));
                    };
                    EmitStripPhysical(y0, splitTop - y0);
                    EmitStripPhysical(splitTop, midH);
                    EmitStripPhysical(splitBot, y1 - splitBot);
                    return;
                }
            }

            PushPhysicalFillRect(x, y, w, h, color, clip);
        }

        void EmitFillRect(Rect32 position, Color color, Corners radii)
        {
            if (ShouldSnapToPixelGrid() && (radii.TopLeft | radii.TopRight | radii.BottomRight | radii.BottomLeft) == 0)
            {
                PreparedPhysicalRect phys;
                if (PreparePhysicalRectForDraw((f32)position.Left, (f32)position.Top, (f32)(position.Right - position.Left),
                        (f32)(position.Bottom - position.Top), &phys, true))
                {
                    EmitPhysicalFillRect(phys.X, phys.Y, phys.W, phys.H, color);
                }
                return;
            }
            EmitRect(position, color, ShadingType::SolidRect, radii);
        }

        DrawInstance* EmitStrokedRect(Rect32 position, Color color, i16 strokeWidth, Corners radii)
        {
            DrawInstance* inst = EmitRect(position, color, ShadingType::StrokedRect, radii);
            if (inst) inst->BorderThickness = PhysicalThickness((f32)strokeWidth);
            return inst;
        }

        DrawInstance* EmitAsymmetricBorderRect(Rect32 position, Color color, Widths widths, Corners radii)
        {
            DrawInstance* inst = EmitRect(position, color, ShadingType::AsymmetricBorder, radii);
            if (!inst) return nullptr;
            inst->TexX = PhysicalBorderWidth(widths.L);
            inst->TexY = PhysicalBorderWidth(widths.T);
            inst->TexW = PhysicalBorderWidth(widths.R);
            inst->TexH = PhysicalBorderWidth(widths.B);
            return inst;
        }

        DrawInstance* EmitBorderRect(Rect32 position, Color color, Widths widths, Corners radii)
        {
            return widths.Uniform() ? EmitStrokedRect(position, color, widths.L, radii)
                                    : EmitAsymmetricBorderRect(position, color, widths, radii);
        }

        void EmitStrip(Rect32 position, Color color)
        {
            if (position.Right <= position.Left || position.Bottom <= position.Top) return;
            EmitFillRect(position, color, {});
        }

        void DrawBorderSharp(Rect32 position, Color color, Widths widths)
        {
            f32 txX, txY, txW, txH;
            TransformRect((f32)position.Left, (f32)position.Top, (f32)(position.Right - position.Left),
                (f32)(position.Bottom - position.Top), g_frameState->CurrentTransform, txX, txY, txW, txH);

            f32 dpi = g_frameState->DpiScale;
            f32 boxL = SnapPhysical(txX * dpi);
            f32 boxT = SnapPhysical(txY * dpi);
            f32 boxR = SnapPhysical((txX + txW) * dpi);
            f32 boxB = SnapPhysical((txY + txH) * dpi);

            f32 topH = PhysicalBorderWidth(widths.T);
            f32 bottomH = PhysicalBorderWidth(widths.B);
            f32 leftW = PhysicalBorderWidth(widths.L);
            f32 rightW = PhysicalBorderWidth(widths.R);

            f32 innerT = boxT + topH;
            f32 innerB = boxB - bottomH;

            EmitPhysicalFillRect(boxL, boxT, boxR - boxL, topH, color);
            EmitPhysicalFillRect(boxL, innerB, boxR - boxL, bottomH, color);
            EmitPhysicalFillRect(boxL, innerT, leftW, innerB - innerT, color);
            EmitPhysicalFillRect(boxR - rightW, innerT, rightW, innerB - innerT, color);
        }

        bool CanSplitRoundedRect(Rect32 position, Corners radii)
        {
            if (!ShouldSnapToPixelGrid()) return false;
            i32 width = position.Right - position.Left;
            i32 height = position.Bottom - position.Top;
            if (width <= 0 || height <= 0) return false;
            if ((radii.TopLeft | radii.TopRight | radii.BottomRight | radii.BottomLeft) == 0) return false;

            if ((i32)radii.TopLeft * 2 + (i32)radii.TopRight * 2 >= width) return false;
            if ((i32)radii.BottomLeft * 2 + (i32)radii.BottomRight * 2 >= width) return false;
            if ((i32)radii.TopLeft * 2 + (i32)radii.BottomLeft * 2 >= height) return false;
            if ((i32)radii.TopRight * 2 + (i32)radii.BottomRight * 2 >= height) return false;

            return (i64)width * (i64)height >= c_minSplitArea;
        }

        bool ClipToScissor(Rect32f* clip)
        {
            const Rect32 scissor = DrawListCurrentClip().ScissorRect;
            clip->Left = max(clip->Left, (f32)scissor.Left);
            clip->Top = max(clip->Top, (f32)scissor.Top);
            clip->Right = min(clip->Right, (f32)scissor.Right);
            clip->Bottom = min(clip->Bottom, (f32)scissor.Bottom);
            return clip->Left < clip->Right && clip->Top < clip->Bottom;
        }

        bool ComputeCornerClip(Rect32 cornerLogical, Rect32f* out)
        {
            f32 cx, cy, cw, ch;
            TransformRect((f32)cornerLogical.Left, (f32)cornerLogical.Top, (f32)(cornerLogical.Right - cornerLogical.Left),
                (f32)(cornerLogical.Bottom - cornerLogical.Top), g_frameState->CurrentTransform, cx, cy, cw, ch);
            f32 dpi = g_frameState->DpiScale;
            *out = { SnapPhysical(cx * dpi), SnapPhysical(cy * dpi), SnapPhysical((cx + cw) * dpi), SnapPhysical((cy + ch) * dpi) };
            return ClipToScissor(out);
        }

        void EmitFillRectWithCornerClip(Rect32 position, Color color, Rect32 cornerLogical, Corners radii)
        {
            Rect32f clip;
            if (!ComputeCornerClip(cornerLogical, &clip)) return;

            DrawInstance* inst = EmitRect(position, color, ShadingType::SolidRect, radii);
            if (!inst) return;
            inst->ClipIndex = DrawListNarrowClip(clip);
        }

        bool TryFillRoundedRectSplit(Rect32 position, Color color, Corners radii)
        {
            if (!CanSplitRoundedRect(position, radii)) return false;

            const i32 L = position.Left, T = position.Top;
            const i32 R = position.Right, B = position.Bottom;
            const i32 tl = radii.TopLeft, tr = radii.TopRight;
            const i32 br = radii.BottomRight, bl = radii.BottomLeft;
            const i32 maxTop = max(tl, tr);
            const i32 maxBot = max(bl, br);

            EmitStrip({ L, T + maxTop, R, B - maxBot }, color);

            EmitStrip({ L + tl, T, R - tr, T + maxTop }, color);
            if (tl < maxTop) EmitStrip({ L, T + tl, L + tl, T + maxTop }, color);
            if (tr < maxTop) EmitStrip({ R - tr, T + tr, R, T + maxTop }, color);

            EmitStrip({ L + bl, B - maxBot, R - br, B }, color);
            if (bl < maxBot) EmitStrip({ L, B - maxBot, L + bl, B - bl }, color);
            if (br < maxBot) EmitStrip({ R - br, B - maxBot, R, B - br }, color);

            if (tl > 0)
                EmitFillRectWithCornerClip({ L, T, L + tl * 2, T + tl * 2 }, color, { L, T, L + tl, T + tl }, { radii.TopLeft, 0, 0, 0 });
            if (tr > 0)
                EmitFillRectWithCornerClip({ R - tr * 2, T, R, T + tr * 2 }, color, { R - tr, T, R, T + tr }, { 0, radii.TopRight, 0, 0 });
            if (br > 0)
                EmitFillRectWithCornerClip({ R - br * 2, B - br * 2, R, B }, color, { R - br, B - br, R, B },
                    { 0, 0, radii.BottomRight, 0 });
            if (bl > 0)
                EmitFillRectWithCornerClip({ L, B - bl * 2, L + bl * 2, B }, color, { L, B - bl, L + bl, B },
                    { 0, 0, 0, radii.BottomLeft });

            return true;
        }

        void EmitBorderCorner(Rect32 borderRect, Rect32f clip, Color color, Widths widths, Corners radii, bool present)
        {
            if (!present || !ClipToScissor(&clip)) return;

            DrawInstance* inst = EmitBorderRect(borderRect, color, widths, radii);
            if (!inst) return;
            inst->ClipIndex = DrawListNarrowClip(clip);
        }

        bool TryDrawRoundedBorderSplit(Rect32 position, Color color, Widths widths, Corners radii)
        {
            if (!CanSplitRoundedRect(position, radii)) return false;

            const i32 L = position.Left, T = position.Top;
            const i32 R = position.Right, B = position.Bottom;

            const i32 cTL = max((i32)radii.TopLeft, max((i32)widths.L, (i32)widths.T));
            const i32 cTR = max((i32)radii.TopRight, max((i32)widths.R, (i32)widths.T));
            const i32 cBR = max((i32)radii.BottomRight, max((i32)widths.R, (i32)widths.B));
            const i32 cBL = max((i32)radii.BottomLeft, max((i32)widths.L, (i32)widths.B));
            if (cTL + cTR >= R - L || cBL + cBR >= R - L) return false;
            if (cTL + cBL >= B - T || cTR + cBR >= B - T) return false;

            f32 txX, txY, txW, txH;
            TransformRect((f32)L, (f32)T, (f32)(R - L), (f32)(B - T), g_frameState->CurrentTransform, txX, txY, txW, txH);

            const f32 dpi = g_frameState->DpiScale;
            const f32 originX = txX * dpi, originY = txY * dpi;
            const f32 spanX = txW * dpi, spanY = txH * dpi;

            const f32 x0 = SnapPhysical(originX);
            const f32 y0 = SnapPhysical(originY);
            const f32 x1 = SnapPhysical(originX + spanX);
            const f32 y1 = SnapPhysical(originY + spanY);

            const f32 leftW = PhysicalBorderWidth(widths.L);
            const f32 topH = PhysicalBorderWidth(widths.T);
            const f32 rightW = PhysicalBorderWidth(widths.R);
            const f32 bottomH = PhysicalBorderWidth(widths.B);

            const f32 bandTLx = max(EdgeOffset(originX, cTL, dpi), x0 + leftW);
            const f32 bandTLy = max(EdgeOffset(originY, cTL, dpi), y0 + topH);
            const f32 bandTRx = min(EdgeOffset(originX, R - L - cTR, dpi), x1 - rightW);
            const f32 bandTRy = max(EdgeOffset(originY, cTR, dpi), y0 + topH);
            const f32 bandBRx = min(EdgeOffset(originX, R - L - cBR, dpi), x1 - rightW);
            const f32 bandBRy = min(EdgeOffset(originY, B - T - cBR, dpi), y1 - bottomH);
            const f32 bandBLx = max(EdgeOffset(originX, cBL, dpi), x0 + leftW);
            const f32 bandBLy = min(EdgeOffset(originY, B - T - cBL, dpi), y1 - bottomH);

            if (bandTLx >= bandTRx || bandBLx >= bandBRx) return false;
            if (bandTLy >= bandBLy || bandTRy >= bandBRy) return false;

            EmitPhysicalFillRect(bandTLx, y0, bandTRx - bandTLx, topH, color);
            EmitPhysicalFillRect(bandBLx, y1 - bottomH, bandBRx - bandBLx, bottomH, color);
            EmitPhysicalFillRect(x0, bandTLy, leftW, bandBLy - bandTLy, color);
            EmitPhysicalFillRect(x1 - rightW, bandTRy, rightW, bandBRy - bandTRy, color);

            EmitBorderCorner(position, { x0, y0, bandTLx, bandTLy }, color, widths, radii, widths.L > 0 || widths.T > 0);
            EmitBorderCorner(position, { bandTRx, y0, x1, bandTRy }, color, widths, radii, widths.R > 0 || widths.T > 0);
            EmitBorderCorner(position, { bandBRx, bandBRy, x1, y1 }, color, widths, radii, widths.R > 0 || widths.B > 0);
            EmitBorderCorner(position, { x0, bandBLy, bandBLx, y1 }, color, widths, radii, widths.L > 0 || widths.B > 0);

            return true;
        }
    }

    void FillRect(Rect32 position, Color color, u16 crTL, u16 crTR, u16 crBR, u16 crBL)
    {
        if (color.A == 0) return;
        Corners radii{ crTL, crTR, crBR, crBL };
        const u32 start = g_frameState->DrawList.Instances.Count;
        if (!TryFillRoundedRectSplit(position, color, radii)) EmitFillRect(position, color, radii);
        DrawListRecordFill(start);
    }

    void FillEllipse(f32 centerX, f32 centerY, f32 radiusX, f32 radiusY, Color color)
    {
        if (color.A == 0) return;
        DrawInstance* inst = EmitQuad(centerX - radiusX, centerY - radiusY, radiusX * 2.0f, radiusY * 2.0f, color, false);
        if (inst) inst->Flags |= (u32)ShadingType::Ellipse;
    }

    void DrawEllipse(f32 centerX, f32 centerY, f32 radiusX, f32 radiusY, Color color, f32 strokeWidth)
    {
        if (color.A == 0) return;
        DrawInstance* inst = EmitQuad(centerX - radiusX, centerY - radiusY, radiusX * 2.0f, radiusY * 2.0f, color, false);
        if (!inst) return;
        inst->Flags |= (u32)ShadingType::StrokedEllipse;
        inst->BorderThickness = strokeWidth * PhysicalLengthScale();
    }

    void DrawRingArc(f32 centerX, f32 centerY, f32 radius, f32 strokeWidth, f32 startRadians, f32 sweepRadians, Color color, Color track)
    {
        if (radius <= 0.0f || strokeWidth <= 0.0f || (color.A == 0 && track.A == 0)) return;
        const f32 outer = radius + strokeWidth * 0.5f;
        DrawInstance* inst = EmitQuad(centerX - outer, centerY - outer, outer * 2.0f, outer * 2.0f, color, false, QuadMode::Ring);
        if (!inst) return;

        const f32 middle = startRadians + sweepRadians * 0.5f;
        const f32 halfSweep = min(fabsf(sweepRadians) * 0.5f, PI);
        inst->TexX = cosf(middle);
        inst->TexY = sinf(middle);
        inst->TexW = cosf(halfSweep);
        inst->TexH = sinf(halfSweep);
        inst->BorderThickness = strokeWidth * PhysicalLengthScale();
        inst->Color2 = PackPremulColor(track, g_frameState->CurrentOpacity);
    }

    void DrawRect(Rect32 position, Color color, i16 strokeWidth, u16 crTL, u16 crTR, u16 crBR, u16 crBL)
    {
        if (color.A == 0) return;
        EmitStrokedRect(position, color, strokeWidth, { crTL, crTR, crBR, crBL });
    }

    void DrawBorder(Rect32 rect, Color fill, Color borderColor, i16 bL, i16 bT, i16 bR, i16 bB, u16 crTL, u16 crTR, u16 crBR, u16 crBL)
    {
        if (fill.A > 0) FillRect(rect, fill, crTL, crTR, crBR, crBL);
        if (borderColor.A == 0) return;

        Widths widths{ (i16)max((i32)bL, 0), (i16)max((i32)bT, 0), (i16)max((i32)bR, 0), (i16)max((i32)bB, 0) };
        if (!widths.Any()) return;

        Corners radii{ crTL, crTR, crBR, crBL };
        if (ShouldSnapToPixelGrid() && (crTL | crTR | crBR | crBL) == 0) DrawBorderSharp(rect, borderColor, widths);
        else if (!TryDrawRoundedBorderSplit(rect, borderColor, widths, radii)) EmitBorderRect(rect, borderColor, widths, radii);
    }

    void DrawShadow(Rect32 rect, const ShadowStyle& desc, u16 crTL, u16 crTR, u16 crBR, u16 crBL, bool casterFillsCore)
    {
        if (desc.ShadowColor.A == 0) return;

        const f32 dpi = g_frameState->DpiScale;
        const f32 sigma = max(desc.BlurRadius * 0.5f, 0.5f) * dpi;
        const f32 expand = sigma * LoopUIShadowSigmaWindow;
        const f32 spreadPx = desc.Spread * dpi;
        const f32 offsetX = desc.OffsetX * dpi;
        const f32 offsetY = desc.OffsetY * dpi;

        f32 txX, txY, txW, txH;
        TransformRect((f32)rect.Left, (f32)rect.Top, (f32)(rect.Right - rect.Left), (f32)(rect.Bottom - rect.Top),
            g_frameState->CurrentTransform, txX, txY, txW, txH);

        const f32 physX = txX * dpi;
        const f32 physY = txY * dpi;
        const f32 physW = txW * dpi;
        const f32 physH = txH * dpi;

        const f32 quadX = physX + offsetX - spreadPx - expand;
        const f32 quadY = physY + offsetY - spreadPx - expand;
        const f32 quadW = physW + spreadPx * 2.0f + expand * 2.0f;
        const f32 quadH = physH + spreadPx * 2.0f + expand * 2.0f;
        if (quadW <= 0.0f || quadH <= 0.0f) return;

        const f32 shadowRight = quadX + quadW;
        const f32 shadowBottom = quadY + quadH;
        Rect32f visible{ floorf(quadX), floorf(quadY), ceilf(shadowRight), ceilf(shadowBottom) };
        if (!ClipToScissor(&visible)) return;

        f32 casterX = physX;
        f32 casterY = physY;
        f32 casterW = physW;
        f32 casterH = physH;
        if (ShouldSnapToPixelGrid())
        {
            const f32 left = SnapPhysical(casterX);
            const f32 top = SnapPhysical(casterY);
            casterX = left;
            casterY = top;
            casterW = SnapPhysical(physX + physW) - left;
            casterH = SnapPhysical(physY + physH) - top;
        }

        f32 radii[4];
        PhysicalCornerRadii(radii, { crTL, crTR, crBR, crBL }, casterW, casterH);
        auto pushShadow = [&](f32 x, f32 y, f32 w, f32 h, u32 clip)
        {
            DrawInstance* inst = PushPhysicalQuad(x, y, w, h, desc.ShadowColor, clip, QuadMode::Standard);
            memcpy(inst->CornerRadii, radii, sizeof(inst->CornerRadii));
            inst->BorderThickness = sigma;
            inst->Flags = (u32)ShadingType::Shadow;
            return inst;
        };

        const bool opaqueCaster = casterFillsCore && g_frameState->CurrentOpacity >= 1.0f;
        if (!opaqueCaster && casterW > 0.0f && casterH > 0.0f)
        {
            auto emitCutout = [&](u32 clip)
            {
                DrawInstance* inst = pushShadow(quadX, quadY, quadW, quadH, clip);
                inst->Flags |= LoopUIDrawFlagShadowCutout;
                inst->TexX = casterX + casterW * 0.5f;
                inst->TexY = casterY + casterH * 0.5f;
                inst->TexW = casterW * 0.5f;
                inst->TexH = casterH * 0.5f;
            };

            constexpr f32 c_minCutoutArea = 256 * 128;
            const f32 left = max(visible.Left, ceilf(casterX + max(1.0f, max(radii[0], radii[3]))));
            const f32 right = min(visible.Right, floorf(casterX + casterW - max(1.0f, max(radii[1], radii[2]))));
            const f32 top = max(visible.Top, ceilf(casterY + 1.0f));
            const f32 bottom = min(visible.Bottom, floorf(casterY + casterH - 1.0f));
            if (right <= left || bottom <= top || (right - left) * (bottom - top) < c_minCutoutArea)
            {
                emitCutout(DrawListResolveClip(quadX, quadY, quadW, quadH));
                return;
            }

            auto emitStrip = [&](f32 x0, f32 y0, f32 x1, f32 y1)
            {
                if (x0 < x1 && y0 < y1) emitCutout(DrawListNarrowClip({ x0, y0, x1, y1 }));
            };
            emitStrip(visible.Left, visible.Top, visible.Right, top);
            emitStrip(visible.Left, bottom, visible.Right, visible.Bottom);
            emitStrip(visible.Left, top, left, bottom);
            emitStrip(right, top, visible.Right, bottom);
            return;
        }

        const f32 coveredLeft = max(quadX, physX + max(radii[0], radii[3]));
        const f32 coveredTop = max(quadY, physY + max(radii[0], radii[1]));
        const f32 coveredRight = min(shadowRight, physX + physW - max(radii[1], radii[2]));
        const f32 coveredBottom = min(shadowBottom, physY + physH - max(radii[2], radii[3]));
        const f32 coveredW = coveredRight - coveredLeft;
        const f32 coveredH = coveredBottom - coveredTop;
        constexpr f32 c_minOpaqueShadowArea = 500000.0f;
        if (opaqueCaster && quadW * quadH >= c_minOpaqueShadowArea && coveredW > 0.0f && coveredH > 0.0f)
        {
            auto emitStrip = [&](f32 x, f32 y, f32 w, f32 h)
            {
                if (w <= 0.0f || h <= 0.0f || !PhysicalRectIntersectsCurrentClip(x, y, w, h)) return;
                DrawInstance* inst = pushShadow(x, y, w, h, DrawListResolveClip(x, y, w, h));
                inst->Flags |= LoopUIDrawFlagShadowGlobal;
                inst->TexX = physX + physW * 0.5f + offsetX;
                inst->TexY = physY + physH * 0.5f + offsetY;
                inst->TexW = physW * 0.5f + spreadPx;
                inst->TexH = physH * 0.5f + spreadPx;
            };
            emitStrip(quadX, quadY, quadW, coveredTop - quadY);
            emitStrip(quadX, coveredBottom, quadW, shadowBottom - coveredBottom);
            emitStrip(quadX, coveredTop, coveredLeft - quadX, coveredH);
            emitStrip(coveredRight, coveredTop, shadowRight - coveredRight, coveredH);
            return;
        }

        pushShadow(quadX, quadY, quadW, quadH, DrawListResolveClip(quadX, quadY, quadW, quadH));
    }

    void FillGradient(Rect32 rect, const GradientStyle& gradient, u16 crTL, u16 crTR, u16 crBR, u16 crBL)
    {
        if (gradient.StartColor.A == 0 && gradient.EndColor.A == 0) return;

        DrawInstance* inst = EmitRect(rect, gradient.StartColor, ShadingType::LinearGradient, { crTL, crTR, crBR, crBL });
        if (!inst) return;
        inst->Color2 = PackPremulColor(gradient.EndColor, g_frameState->CurrentOpacity);
        inst->BorderThickness = gradient.AngleDegrees * 3.14159265f / 180.0f;
    }

    void PushSurfaceClip(Rect32 clipRect, Corners radii, bool snap)
    {
        DrawListPushClip(PhysicalClipRect(clipRect, snap), radii);
    }

    void PushFadeClipRect(Rect32 clipRect, u16 fadeLeft, u16 fadeRight)
    {
        if (g_frameState->CurrentTransform.M11 < 0) std::swap(fadeLeft, fadeRight);
        DrawListPushClip(PhysicalClipRect(clipRect, true), {}, fadeLeft, fadeRight);
    }

    void PushClipRect(Rect32 clipRect, u16 crTL, u16 crTR, u16 crBR, u16 crBL)
    {
        PushSurfaceClip(clipRect, { crTL, crTR, crBR, crBL }, true);
    }

    void PopClipRect() { DrawListPopClip(); }

    bool LogicalRectIntersectsCurrentClip(f32 x, f32 y, f32 w, f32 h)
    {
        if (w <= 0.0f || h <= 0.0f) return false;
        const bool snap = ShouldSnapToPixelGrid();
        PreparedPhysicalRect prepared = {};
        return PreparePhysicalRectForDraw(x, y, w, h, &prepared, snap, snap ? 0.0f : 1.0f);
    }

    void PushOpacity(f32 opacity)
    {
        if (g_frameState->OpacityDepth < c_maxOpacityDepth)
        {
            g_frameState->OpacityStack[g_frameState->OpacityDepth++] = g_frameState->CurrentOpacity;
            g_frameState->CurrentOpacity *= opacity;
        }
    }

    void PopOpacity()
    {
        if (g_frameState->OpacityDepth > 0)
        {
            g_frameState->CurrentOpacity = g_frameState->OpacityStack[--g_frameState->OpacityDepth];
        }
    }

    void PushMatrix(Matrix3x2 matrix)
    {
        S_FAIL_IF(g_frameState->TransformDepth >= c_maxTransformDepth);
        g_frameState->TransformStack[g_frameState->TransformDepth] = g_frameState->CurrentTransform;
        g_frameState->TransformDepth++;
        g_frameState->CurrentTransform = matrix * g_frameState->CurrentTransform;
    }

    void PopMatrix()
    {
        S_FAIL_IF(g_frameState->TransformDepth == 0);
        g_frameState->TransformDepth--;
        g_frameState->CurrentTransform = g_frameState->TransformStack[g_frameState->TransformDepth];
    }

    f32 GetFrameScale()
    {
        S_FAIL_IF(!g_frameState || !g_frameState->Recording, S("Frame scale requires an active frame"));
        return g_frameState->DpiScale;
    }

    bool SetPixelSnapping(bool enabled)
    {
        const bool previous = g_frameState->CurrentPixelSnapping;
        g_frameState->CurrentPixelSnapping = enabled;
        return previous;
    }

    void SetDefaultFont(Font::Family fontFamily, u16 fontSize)
    {
        if (!g_frameState) return;

        if (!fontFamily) fontFamily = Font::SystemUI;
        if (g_frameState->DefaultFontFamily == fontFamily && g_frameState->DefaultFontSize == fontSize) return;
        g_frameState->DefaultFontFamily = fontFamily;
        g_frameState->DefaultFontSize = fontSize;
        g_frameState->DefaultFontGeneration++;
    }

    u32 GetDefaultFontGeneration() { return g_frameState ? g_frameState->DefaultFontGeneration : 0; }

    void DrawPath(PathView path, const PathStyle& style)
    {
        if (!path.Commands || path.CommandCount == 0) return;
        if (!style.FillColor.Set && !style.StrokeStyle.Set) return;

        DrawList& drawList = g_frameState->DrawList;
        SArena* scratchArena = g_frameState->PathScratchArena;
        SArena_Reset(scratchArena);

        PathInternal::MeshWriter writer(&drawList.PathVertices, &drawList.PathIndices);
        if (!PathInternal::Tessellate(scratchArena, path, style, g_frameState->CurrentTransform, g_frameState->DpiScale,
                g_frameState->CurrentOpacity, DrawListCurrentClip().ScissorRect, &writer, g_frameState->CurrentPixelSnapping))
        {
            writer.Rollback();
            return;
        }
        if (writer.WrittenVertexCount() == 0 || writer.WrittenIndexCount() == 0)
        {
            writer.Rollback();
            return;
        }

        DrawListAppendPath(writer.VertexStart, writer.WrittenIndexCount());
    }
}
