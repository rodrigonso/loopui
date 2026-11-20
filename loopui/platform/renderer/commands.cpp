// The public draw commands, and the shape emission they are built from.
//
// The rounded-rect and rounded-border split paths are why this file is larger than
// the API it exposes. A rounded shape can be a single SDF-evaluated quad, but a large
// one is much cheaper to fill as a few sharp rects plus four corner quads, so the
// emitters split shapes above a size threshold and fall back to the single quad for
// small ones, or when the geometry has no room for the split.
//
// Every decomposition here is pixel-disjoint, which is what lets it hold for a
// translucent colour or under an opacity layer: blending the pieces separately gives
// the same result as blending one quad. Overlap them and it stops being true.

#include "loopui/pch.h"

#include "loopui/platform/renderer/draw_list.h"
#include "loopui/platform/renderer/image_cache.h"
#include "loopui/platform/renderer/renderer.h"

namespace Renderer
{
    namespace
    {
        // Per-edge border widths in logical pixels, clamped to >= 0 by DrawBorder.
        struct Widths
        {
            i16 L, T, R, B;

            bool Uniform() const { return L == T && T == R && R == B; }
            bool Any() const { return L > 0 || T > 0 || R > 0 || B > 0; }
        };

        // Logical-to-physical scale for lengths that are not the rect's own geometry:
        // corner radii, stroke and border widths. TransformRect handles the rect.
        //
        // fabsf because a flip makes M11 negative, and sdRoundedBox is not defined for
        // a negative radius -- the corner turns inside out instead of mirroring.
        f32 PhysicalLengthScale() { return g_frameState->DpiScale * fabsf(g_frameState->CurrentTransform.M11); }

        // Snapping implies a unit scale, so the two branches agree there. Under a scale
        // the thickness has to track the same factor the radii do.
        f32 PhysicalThickness(f32 logicalThickness)
        {
            return ShouldSnapToPixelGrid() ? SnapThickness(logicalThickness, g_frameState->DpiScale)
                                           : logicalThickness * PhysicalLengthScale();
        }

        f32 PhysicalBorderWidth(i16 logicalWidth) { return logicalWidth > 0 ? PhysicalThickness((f32)logicalWidth) : 0.0f; }

        // A logical offset from an already-transformed physical origin. Snapping implies
        // a unit linear transform, so the offset survives it and only the translation
        // has to have gone through TransformRect.
        f32 EdgeOffset(f32 physicalOrigin, i32 logicalOffset, f32 dpi, bool snap)
        {
            f32 edge = physicalOrigin + (f32)logicalOffset * dpi;
            return snap ? SnapPhysical(edge) : edge;
        }

        void WriteRect(DrawInstance* inst, f32 x, f32 y, f32 w, f32 h, Color color, ShadingType type, Corners radii)
        {
            f32 scale = PhysicalLengthScale();
            inst->PosX = x;
            inst->PosY = y;
            inst->SizeW = w;
            inst->SizeH = h;
            inst->TexX = inst->TexY = inst->TexW = inst->TexH = 0;
            inst->Color = PackPremulColor(color, g_frameState->CurrentOpacity);
            inst->Color2 = 0;

            const f32 limit = 0.5f * min(w, h);
            inst->CornerRadii[0] = min((f32)radii.TopLeft * scale, limit);
            inst->CornerRadii[1] = min((f32)radii.TopRight * scale, limit);
            inst->CornerRadii[2] = min((f32)radii.BottomRight * scale, limit);
            inst->CornerRadii[3] = min((f32)radii.BottomLeft * scale, limit);
            inst->BorderThickness = 0;
            inst->Flags = (u32)type;
        }

        // Transform, snap and cull the geometry, then push and fill an instance.
        // Callers set only what makes their shading type different.
        DrawInstance* EmitRect(f32 x, f32 y, f32 w, f32 h, Color color, ShadingType type, Corners radii = {}, TextureHandle texture = nullptr)
        {
            PreparedPhysicalRect phys;
            if (!PreparePhysicalRectForDraw(x, y, w, h, &phys)) return nullptr;

            DrawInstance* inst = DrawListPushQuad(texture);
            WriteRect(inst, phys.X, phys.Y, phys.W, phys.H, color, type, radii);
            return inst;
        }

        DrawInstance* EmitRect(Rect32 position, Color color, ShadingType type, Corners radii = {})
        {
            return EmitRect((f32)position.Left, (f32)position.Top, (f32)(position.Right - position.Left),
                (f32)(position.Bottom - position.Top), color, type, radii);
        }

        // Already-physical geometry, for the sharp border path, which snaps the whole
        // box before subdividing it so the strips land on the snapped edges.
        void EmitPhysicalFillRect(f32 x, f32 y, f32 w, f32 h, Color color)
        {
            if (w <= 0.0f || h <= 0.0f) return;
            if (!PhysicalRectIntersectsCurrentClip(x, y, w, h)) return;

            DrawInstance* inst = DrawListPushQuad();
            WriteRect(inst, x, y, w, h, color, ShadingType::SolidRect, {});
            inst->Flags |= LoopUIDrawFlagNoSDF;
        }

        DrawInstance* EmitFillRect(Rect32 position, Color color, Corners radii)
        {
            DrawInstance* inst = EmitRect(position, color, ShadingType::SolidRect, radii);
            if (inst && (radii.TopLeft | radii.TopRight | radii.BottomRight | radii.BottomLeft) == 0)
            {
                inst->Flags |= LoopUIDrawFlagNoSDF;
            }
            return inst;
        }

        DrawInstance* EmitStrokedRect(Rect32 position, Color color, i16 strokeWidth, Corners radii)
        {
            DrawInstance* inst = EmitRect(position, color, ShadingType::StrokedRect, radii);
            if (inst) inst->BorderThickness = PhysicalThickness((f32)strokeWidth);
            return inst;
        }

        // The four widths ride in the Tex slots; see LoopUIShadingTypeAsymmetricBorder.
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

        // Strips never carry rounded corners, so this skips the TryFillRoundedRectSplit
        // recursion the public FillRect would do.
        void EmitStrip(Rect32 position, Color color)
        {
            if (position.Right <= position.Left || position.Bottom <= position.Top) return;
            EmitFillRect(position, color, {});
        }

        // Top and bottom span the full width and own the corners; left and right fill
        // what is left between them. Overlapping strips would be invisible at full
        // alpha but blend each shared corner twice.
        //
        //   +--------------------+
        //   |        top         |
        //   +---+------------+---+
        //   | L |            | R |
        //   +---+------------+---+
        //   |       bottom       |
        //   +--------------------+
        void DrawBorderSharp(Rect32 position, Color color, Widths widths)
        {
            if (!ShouldSnapToPixelGrid())
            {
                // Under a scale the border animates with the element; keep the
                // faithful fractional geometry.
                const i32 innerTop = position.Top + widths.T;
                const i32 innerBottom = position.Bottom - widths.B;
                EmitStrip({ position.Left, position.Top, position.Right, innerTop }, color);
                EmitStrip({ position.Left, innerBottom, position.Right, position.Bottom }, color);
                EmitStrip({ position.Left, innerTop, position.Left + widths.L, innerBottom }, color);
                EmitStrip({ position.Right - widths.R, innerTop, position.Right, innerBottom }, color);
                return;
            }

            f32 txX, txY, txW, txH;
            TransformRect((f32)position.Left, (f32)position.Top, (f32)(position.Right - position.Left),
                (f32)(position.Bottom - position.Top), g_frameState->CurrentTransform, txX, txY, txW, txH);

            // Snapping implies a unit scale, so the effective scale is just DPI.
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
            i32 width = position.Right - position.Left;
            i32 height = position.Bottom - position.Top;
            if (width <= 0 || height <= 0) return false;
            if ((radii.TopLeft | radii.TopRight | radii.BottomRight | radii.BottomLeft) == 0) return false;

            // Every split needs room for a positive inner strip on each side, or the
            // decomposition produces zero-sized or overlapping pieces.
            if ((i32)radii.TopLeft * 2 + (i32)radii.TopRight * 2 >= width) return false;
            if ((i32)radii.BottomLeft * 2 + (i32)radii.BottomRight * 2 >= width) return false;
            if ((i32)radii.TopLeft * 2 + (i32)radii.BottomLeft * 2 >= height) return false;
            if ((i32)radii.TopRight * 2 + (i32)radii.BottomRight * 2 >= height) return false;

            // Below this the split costs more than it saves. Its 5-9 pieces are each emitted,
            // clipped, compacted and uploaded on the CPU every frame, while one SDF quad over a
            // control-sized area is a negligible amount of fragment work. Panels, cards and
            // dialogs still split, where the SDF across the whole area would be real fill rate.
            constexpr i64 c_minRoundedSplitArea = 256 * 256;
            return (i64)width * (i64)height >= c_minRoundedSplitArea;
        }

        struct CornerClip
        {
            f32 Left, Top, Right, Bottom;
        };

        // Intersect an already-physical corner region with the parent scissor. Split out
        // because the rounded border builds its corner regions from the same physical
        // numbers its strips use, rather than from snapping a logical rect on its own.
        bool ClipCornerToScissor(CornerClip* clip)
        {
            const DrawList& dl = g_frameState->DrawList;
            const ClipEntry& curClip = dl.ClipStack[dl.ClipDepth - 1];
            clip->Left = max(clip->Left, (f32)curClip.ScissorRect.Left);
            clip->Top = max(clip->Top, (f32)curClip.ScissorRect.Top);
            clip->Right = min(clip->Right, (f32)curClip.ScissorRect.Right);
            clip->Bottom = min(clip->Bottom, (f32)curClip.ScissorRect.Bottom);
            return clip->Left < clip->Right && clip->Top < clip->Bottom;
        }

        bool ComputeCornerClip(Rect32 cornerLogical, CornerClip* out)
        {
            f32 cx, cy, cw, ch;
            TransformRect((f32)cornerLogical.Left, (f32)cornerLogical.Top, (f32)(cornerLogical.Right - cornerLogical.Left),
                (f32)(cornerLogical.Bottom - cornerLogical.Top), g_frameState->CurrentTransform, cx, cy, cw, ch);
            f32 dpi = g_frameState->DpiScale;
            f32 clipL = cx * dpi;
            f32 clipT = cy * dpi;
            f32 clipR = (cx + cw) * dpi;
            f32 clipB = (cy + ch) * dpi;

            if (ShouldSnapToPixelGrid())
            {
                clipL = SnapPhysical(clipL);
                clipT = SnapPhysical(clipT);
                clipR = SnapPhysical(clipR);
                clipB = SnapPhysical(clipB);
            }

            *out = { clipL, clipT, clipR, clipB };
            return ClipCornerToScissor(out);
        }

        void ApplyCornerClip(DrawInstance* inst, const CornerClip& clip)
        {
            inst->ClipIndex = DrawListNarrowClip(clip.Left, clip.Top, clip.Right, clip.Bottom);
        }

        void EmitFillRectWithCornerClip(Rect32 position, Color color, Rect32 cornerLogical, Corners radii)
        {
            CornerClip clip;
            if (!ComputeCornerClip(cornerLogical, &clip)) return;

            DrawInstance* inst = EmitFillRect(position, color, radii);
            if (!inst) return;
            ApplyCornerClip(inst, clip);
        }

        //   +---+--------+---+
        //   |TL |  top   |TR |   corner band (height = maxTop)
        //   +---+--------+---+
        //   |                |   center band (full width, flat)
        //   +---+--------+---+
        //   |BL | bottom |BR |   corner band (height = maxBot)
        //   +---+--------+---+
        //
        // The corner quads stay SDF but each is clipped to its r x r outside region,
        // ~r^2 px instead of (2r)^2. Every inner strip is a flat fill on the NoSDF
        // fast path. The 2r x 2r quad geometry is what sdRoundedBox needs to see
        // halfSize == r at the outside corner; the clip kills the inner three
        // quarters.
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
            // Residual below the smaller of TL/TR, so the band is covered when the
            // two radii differ.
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

        // Stroke the whole border rect but confine the instance to one corner.
        // Stroking a rect local to the corner instead would leave that rect's own
        // straight inner edges visible inside the clip.
        //
        // A uniform width is the outer SDF offset inward, which StrokedRect gets in
        // one evaluation; only a genuine taper between two widths needs the ellipse.
        // Skipping the corner when neither edge meeting it was asked for is what lets
        // Border(0, 0, 1, 0) come out as a rule with two rounded ends rather than a box.
        void EmitBorderCorner(Rect32 borderRect, const CornerClip& clip, Color color, Widths widths, Corners radii, bool present)
        {
            if (!present) return;

            CornerClip clipped = clip;
            if (!ClipCornerToScissor(&clipped)) return;

            DrawInstance* inst = widths.Uniform() ? EmitStrokedRect(borderRect, color, widths.L, radii)
                                                  : EmitAsymmetricBorderRect(borderRect, color, widths, radii);
            if (!inst) return;
            ApplyCornerClip(inst, clipped);
        }

        // Four flat strips at their own widths plus four corner patches, all
        // pixel-disjoint.
        //
        //   +---+------------+---+
        //   |TL |    top     |TR |
        //   +---+------------+---+
        //   | L |            | R |
        //   +---+------------+---+
        //   |BL |   bottom   |BR |
        //   +---+------------+---+
        //
        // Each corner square's side clears both widths meeting it as well as the
        // radius. A width thicker than the radius would otherwise let two strips
        // reach into the same corner.
        //
        // Everything below is decided in physical pixels, once, and every boundary two
        // pieces meet on is read from the same variable by both of them. Laying the
        // strips out logically and letting each one snap its own edges does not work:
        // snap(inner) - snap(outer) depends on where the strip sits, so at 150% a 1px
        // border would measure 2 physical pixels along one edge and 1 along the next, and
        // neither would match the corner arcs, whose width comes from SnapThickness.
        // DrawBorderSharp snaps its box before subdividing for the same reason.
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
            const bool snap = ShouldSnapToPixelGrid();
            const f32 originX = txX * dpi, originY = txY * dpi;
            const f32 spanX = txW * dpi, spanY = txH * dpi;

            const f32 x0 = snap ? SnapPhysical(originX) : originX;
            const f32 y0 = snap ? SnapPhysical(originY) : originY;
            const f32 x1 = snap ? SnapPhysical(originX + spanX) : originX + spanX;
            const f32 y1 = snap ? SnapPhysical(originY + spanY) : originY + spanY;

            const f32 leftW = PhysicalBorderWidth(widths.L);
            const f32 topH = PhysicalBorderWidth(widths.T);
            const f32 rightW = PhysicalBorderWidth(widths.R);
            const f32 bottomH = PhysicalBorderWidth(widths.B);

            // A corner band is the snapped radius square, but never smaller than the
            // strokes meeting it. Snapping the band and the thickness independently can
            // put the thickness outside a band that only just contained it logically,
            // and two pieces would then share a pixel -- invisible at full alpha, a
            // double blend for anything translucent.
            const f32 bandTLx = max(EdgeOffset(originX, cTL, dpi, snap), x0 + leftW);
            const f32 bandTLy = max(EdgeOffset(originY, cTL, dpi, snap), y0 + topH);
            const f32 bandTRx = min(EdgeOffset(originX, R - L - cTR, dpi, snap), x1 - rightW);
            const f32 bandTRy = max(EdgeOffset(originY, cTR, dpi, snap), y0 + topH);
            const f32 bandBRx = min(EdgeOffset(originX, R - L - cBR, dpi, snap), x1 - rightW);
            const f32 bandBRy = min(EdgeOffset(originY, B - T - cBR, dpi, snap), y1 - bottomH);
            const f32 bandBLx = max(EdgeOffset(originX, cBL, dpi, snap), x0 + leftW);
            const f32 bandBLy = min(EdgeOffset(originY, B - T - cBL, dpi, snap), y1 - bottomH);

            // Rounding can still close the gap the logical checks above left open.
            // Falling back keeps the guarantee rather than emitting overlapping pieces.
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

        void DrawBorderRounded(Rect32 position, Color color, Widths widths, Corners radii)
        {
            if (TryDrawRoundedBorderSplit(position, color, widths, radii)) return;

            // Too small to decompose. One quad over the whole element still draws the
            // requested edges; it just pays the SDF across all of it.
            if (widths.Uniform()) EmitStrokedRect(position, color, widths.L, radii);
            else EmitAsymmetricBorderRect(position, color, widths, radii);
        }

    } // namespace

    void DrawImage(Image::Handle image, Rect32f destination, Image::Sampling sampling, Color tint)
    {
        Image::Info info = {};
        if (!Image::GetInfo(image, &info)) return;

        DrawImage(image, destination, { 0.0f, 0.0f, (f32)info.Width, (f32)info.Height }, sampling, tint);
    }

    void DrawImage(Image::Handle image, Rect32f destination, Rect32f source, Image::Sampling sampling, Color tint)
    {
        Image::Info info = {};
        TextureHandle texture = GetImageTexture(image, &info);
        if (!texture || info.Width == 0 || info.Height == 0) return;

        source.Left = fmaxf(0.0f, fminf(source.Left, (f32)info.Width));
        source.Top = fmaxf(0.0f, fminf(source.Top, (f32)info.Height));
        source.Right = fmaxf(0.0f, fminf(source.Right, (f32)info.Width));
        source.Bottom = fmaxf(0.0f, fminf(source.Bottom, (f32)info.Height));
        if (source.Right <= source.Left || source.Bottom <= source.Top) return;

        f32 destinationWidth = destination.Right - destination.Left;
        f32 destinationHeight = destination.Bottom - destination.Top;
        if (destinationWidth == 0.0f || destinationHeight == 0.0f) return;

        DrawInstance* inst = EmitRect(destination.Left, destination.Top, destinationWidth, destinationHeight, tint, ShadingType::Textured,
            {}, texture);
        if (!inst) return;
        inst->TexX = source.Left / (f32)info.Width;
        inst->TexY = source.Top / (f32)info.Height;
        inst->TexW = (source.Right - source.Left) / (f32)info.Width;
        inst->TexH = (source.Bottom - source.Top) / (f32)info.Height;
        if (sampling == Image::Sampling::Linear)
        {
            inst->Flags |= LoopUIDrawFlagImageLinear;
        }
    }

    void FillRect(Rect32 position, Color color, u16 crTL, u16 crTR, u16 crBR, u16 crBL)
    {
        if (color.A == 0) return;
        Corners radii{ crTL, crTR, crBR, crBL };
        if (TryFillRoundedRectSplit(position, color, radii)) return;
        EmitFillRect(position, color, radii);
    }

    void FillEllipse(f32 centerX, f32 centerY, f32 radiusX, f32 radiusY, Color color)
    {
        if (color.A == 0) return;
        EmitRect(centerX - radiusX, centerY - radiusY, radiusX * 2.0f, radiusY * 2.0f, color, ShadingType::Ellipse);
    }

    void DrawEllipse(f32 centerX, f32 centerY, f32 radiusX, f32 radiusY, Color color, f32 strokeWidth)
    {
        if (color.A == 0) return;
        DrawInstance* inst =
            EmitRect(centerX - radiusX, centerY - radiusY, radiusX * 2.0f, radiusY * 2.0f, color, ShadingType::StrokedEllipse);
        if (inst) inst->BorderThickness = strokeWidth * PhysicalLengthScale();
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

        // A negative width is an absent edge, not a thin one. Clamping at the entry
        // point is what stops the sharp and rounded paths disagreeing about which
        // edges were asked for.
        Widths widths{ (i16)max((i32)bL, 0), (i16)max((i32)bT, 0), (i16)max((i32)bR, 0), (i16)max((i32)bB, 0) };
        if (!widths.Any()) return;

        Corners radii{ crTL, crTR, crBR, crBL };
        if ((crTL | crTR | crBR | crBL) == 0) DrawBorderSharp(rect, borderColor, widths);
        else DrawBorderRounded(rect, borderColor, widths, radii);
    }

    void EmitShadowInstance(f32 x, f32 y, f32 w, f32 h, u32 color, const f32 radii[4], f32 sigma, f32 shapeCenterX, f32 shapeCenterY,
        f32 shapeHalfW, f32 shapeHalfH, bool useGlobalShape)
    {
        if (w <= 0.0f || h <= 0.0f) return;
        if (!PhysicalRectIntersectsCurrentClip(x, y, w, h)) return;

        DrawInstance* inst = DrawListPushQuad();

        inst->PosX = x;
        inst->PosY = y;
        inst->SizeW = w;
        inst->SizeH = h;
        inst->TexX = useGlobalShape ? shapeCenterX : 0.0f;
        inst->TexY = useGlobalShape ? shapeCenterY : 0.0f;
        inst->TexW = useGlobalShape ? shapeHalfW : 0.0f;
        inst->TexH = useGlobalShape ? shapeHalfH : 0.0f;
        inst->Color = color;
        inst->Color2 = 0;
        memcpy(inst->CornerRadii, radii, sizeof(inst->CornerRadii));
        inst->BorderThickness = sigma;
        inst->Flags = (u32)ShadingType::Shadow | (useGlobalShape ? LoopUIDrawFlagShadowGlobal : 0);
    }

    void DrawShadow(Rect32 rect, const ShadowStyle& desc, u16 crTL, u16 crTR, u16 crBR, u16 crBL, bool casterFillsCore)
    {
        if (desc.ShadowColor.A == 0) return;

        f32 dpi = g_frameState->DpiScale;
        f32 sigma = max(desc.BlurRadius * 0.5f, 0.5f) * dpi;
        f32 expand = sigma * LoopUIShadowSigmaWindow;
        f32 spreadPx = desc.Spread * dpi;
        f32 offsetX = desc.OffsetX * dpi;
        f32 offsetY = desc.OffsetY * dpi;

        f32 elemW = (f32)(rect.Right - rect.Left);
        f32 elemH = (f32)(rect.Bottom - rect.Top);

        f32 txX, txY, txW, txH;
        TransformRect((f32)rect.Left, (f32)rect.Top, elemW, elemH, g_frameState->CurrentTransform, txX, txY, txW, txH);

        // Expanded shadow quad (covers the full blur halo)
        f32 quadX = txX * dpi + offsetX - spreadPx - expand;
        f32 quadY = txY * dpi + offsetY - spreadPx - expand;
        f32 quadW = txW * dpi + spreadPx * 2.0f + expand * 2.0f;
        f32 quadH = txH * dpi + spreadPx * 2.0f + expand * 2.0f;

        if (quadW <= 0.0f || quadH <= 0.0f) return;

        f32 crScale = PhysicalLengthScale();
        f32 radii[4] = { (f32)crTL * crScale, (f32)crTR * crScale, (f32)crBR * crScale, (f32)crBL * crScale };
        u32 color = PackPremulColor(desc.ShadowColor, g_frameState->CurrentOpacity);

        f32 shadowRight = quadX + quadW;
        f32 shadowBottom = quadY + quadH;
        f32 coveredLeft = max(quadX, txX * dpi + max(radii[0], radii[3]));
        f32 coveredTop = max(quadY, txY * dpi + max(radii[0], radii[1]));
        f32 coveredRight = min(shadowRight, (txX + txW) * dpi - max(radii[1], radii[2]));
        f32 coveredBottom = min(shadowBottom, (txY + txH) * dpi - max(radii[2], radii[3]));
        f32 coveredW = coveredRight - coveredLeft;
        f32 coveredH = coveredBottom - coveredTop;
        f32 shadowMPix = (quadW * quadH) / 1000000.0f;

        // Dropping the core is a fill-rate win only if something actually paints over it. That
        // is the caster's promise (casterFillsCore) plus two things it cannot know: an ancestor
        // opacity layer makes even an opaque fill translucent, and the radii above have to
        // describe the shape that gets painted. Under-report either and the core is skipped
        // while nothing covers it, so the backdrop shows through — as bare corner wedges when
        // the radii are too small, or as a full rectangular hole when the caster is see-through.
        bool skipCoveredCore =
            casterFillsCore && g_frameState->CurrentOpacity >= 1.0f && shadowMPix >= 0.5f && coveredW > 0.0f && coveredH > 0.0f;

        if (skipCoveredCore)
        {
            f32 shapeCenterX = txX * dpi + (txW * dpi) * 0.5f + offsetX;
            f32 shapeCenterY = txY * dpi + (txH * dpi) * 0.5f + offsetY;
            f32 shapeHalfW = (txW * dpi) * 0.5f + spreadPx;
            f32 shapeHalfH = (txH * dpi) * 0.5f + spreadPx;

            EmitShadowInstance(quadX, quadY, quadW, coveredTop - quadY, color, radii, sigma, shapeCenterX, shapeCenterY, shapeHalfW,
                shapeHalfH, true);
            EmitShadowInstance(quadX, coveredBottom, quadW, shadowBottom - coveredBottom, color, radii, sigma, shapeCenterX, shapeCenterY,
                shapeHalfW, shapeHalfH, true);
            EmitShadowInstance(quadX, coveredTop, coveredLeft - quadX, coveredH, color, radii, sigma, shapeCenterX, shapeCenterY,
                shapeHalfW, shapeHalfH, true);
            EmitShadowInstance(coveredRight, coveredTop, shadowRight - coveredRight, coveredH, color, radii, sigma, shapeCenterX,
                shapeCenterY, shapeHalfW, shapeHalfH, true);
            return;
        }

        EmitShadowInstance(quadX, quadY, quadW, quadH, color, radii, sigma, 0.0f, 0.0f, 0.0f, 0.0f, false);
    }

    void FillGradient(Rect32 rect, const GradientStyle& gradient, u16 crTL, u16 crTR, u16 crBR, u16 crBL)
    {
        if (gradient.StartColor.A == 0 && gradient.EndColor.A == 0) return;

        DrawInstance* inst = EmitRect(rect, gradient.StartColor, ShadingType::LinearGradient, { crTL, crTR, crBR, crBL });
        if (!inst) return;
        inst->Color2 = PackPremulColor(gradient.EndColor, g_frameState->CurrentOpacity);
        inst->BorderThickness = gradient.AngleDegrees * 3.14159265f / 180.0f;
    }

    void PushClipRect(Rect32 clipRect, u16 crTL, u16 crTR, u16 crBR, u16 crBL)
    {
        f32 dpi = g_frameState->DpiScale;
        f32 txX, txY, txW, txH;
        TransformRect((f32)clipRect.Left, (f32)clipRect.Top, (f32)(clipRect.Right - clipRect.Left), (f32)(clipRect.Bottom - clipRect.Top),
            g_frameState->CurrentTransform, txX, txY, txW, txH);

        Rect32 physRect;
        if (ShouldSnapToPixelGrid())
        {
            physRect = { (i32)SnapPhysical(txX * dpi), (i32)SnapPhysical(txY * dpi), (i32)SnapPhysical((txX + txW) * dpi),
                (i32)SnapPhysical((txY + txH) * dpi) };
        }
        else
        {
            physRect = { (i32)floorf(txX * dpi), (i32)floorf(txY * dpi), (i32)ceilf((txX + txW) * dpi), (i32)ceilf((txY + txH) * dpi) };
        }

        bool hasRadii = (crTL | crTR | crBR | crBL) != 0;
        f32 clipRadii[4] = {};
        if (hasRadii)
        {
            // Radii scale with the transform as well as the DPI, like every other length.
            const f32 scale = PhysicalLengthScale();
            clipRadii[0] = (f32)crTL * scale;
            clipRadii[1] = (f32)crTR * scale;
            clipRadii[2] = (f32)crBR * scale;
            clipRadii[3] = (f32)crBL * scale;
        }

        DrawListPushClip(physRect, clipRadii);
    }

    void PopClipRect() { DrawListPopClip(); }

    bool LogicalRectIntersectsCurrentClip(f32 x, f32 y, f32 w, f32 h)
    {
        if (w <= 0.0f || h <= 0.0f) return false;
        PreparedPhysicalRect prepared = {};
        return PreparePhysicalRectForDraw(x, y, w, h, &prepared);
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

    void SetDefaultFont(const SChar* fontFamily, u16 fontSize)
    {
        // A process that never draws has no renderer, and the contexts it runs still publish
        // their theme's font; there is nothing to set.
        if (!g_frameState) return;

        SChar family[MAX_FONT_FAMILY_NAME] = {};
        if (fontFamily && fontFamily[0] != u'\0') SStr_Copy(family, fontFamily);
        if (SStr_Compare(family, g_frameState->DefaultFontFamily) == 0 && fontSize == g_frameState->DefaultFontSize) return;

        SStr_Copy(g_frameState->DefaultFontFamily, family);
        g_frameState->DefaultFontSize = fontSize;
        g_frameState->DefaultFontGeneration++;
    }

    u32 GetDefaultFontGeneration() { return g_frameState ? g_frameState->DefaultFontGeneration : 0; }

    void DrawPath(PathView path, const PathStyle& style)
    {
        if (!path.Commands || path.CommandCount == 0) return;
        if (!style.FillColor.Set && !style.StrokeStyle.Set) return;

        DrawList& drawList = g_frameState->DrawList;
        SArena* scratchArena = &g_frameState->PathScratchArena;
        SArena_Reset(scratchArena);

        PathInternal::MeshWriter writer(&drawList.PathVertices, &drawList.PathIndices);
        if (!PathInternal::Tessellate(scratchArena, path, style, g_frameState->CurrentTransform, g_frameState->DpiScale,
                g_frameState->CurrentOpacity, DrawListCurrentClip().ScissorRect, &writer))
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
