#include "loopui/pch.h"
#include "loopui/platform/renderer/internal/draw_list.h"

namespace Renderer
{
    namespace
    {
        constexpr u32 c_initialRetainedTextureCapacity = 128;
        constexpr u32 c_initialCommandCapacity = 128;

        template <typename T> void ShrinkDrawArray(SArray<T>* array, u32 minimumCapacity)
        {
            const u32 capacity = DrawBufferCapacity(array->Capacity, array->Count, minimumCapacity, true);
            if (capacity < array->Capacity) SArray_ShrinkOwned(array, capacity);
        }

        void ShrinkDrawList()
        {
            DrawList& dl = g_frameState->DrawList;
            ShrinkDrawArray(&dl.Instances, c_initialDrawInstanceCapacity);
            ShrinkDrawArray(&dl.Clips, c_initialClipCapacity);
            ShrinkDrawArray(&dl.ShaderSlots, c_initialShaderSlotCapacity);
            ShrinkDrawArray(&dl.PathVertices, c_initialPathVertexCapacity);
            ShrinkDrawArray(&dl.PathIndices, c_initialPathIndexCapacity);
            ShrinkDrawArray(&dl.Commands, c_initialCommandCapacity);
            ShrinkDrawArray(&dl.RetainedTextures, c_initialRetainedTextureCapacity);
        }

        void DrawListInit()
        {
            DrawList& dl = g_frameState->DrawList;
            dl.Instances = SArray_MakeOwned<DrawInstance>(c_initialDrawInstanceCapacity, "draw list");
            dl.Clips = SArray_MakeOwned<ClipData>(c_initialClipCapacity, "draw list");
            dl.PathVertices = SArray_MakeOwned<PathInternal::MeshVertex>(c_initialPathVertexCapacity, "draw list");
            dl.PathIndices = SArray_MakeOwned<u32>(c_initialPathIndexCapacity, "draw list");
            dl.Commands = SArray_MakeOwned<DrawCommand>(c_initialCommandCapacity, "draw list");
            dl.RetainedTextures = SArray_MakeOwned<TextureHandle>(c_initialRetainedTextureCapacity, "draw list");
        }

        void DrawListReset(Size32 viewportSize)
        {
            DrawList& dl = g_frameState->DrawList;
            ReleaseRetainedTextures();
            if (g_frameState->ShrinkTriggered) ShrinkDrawList();

            SArray_Clear(&dl.Instances);
            SArray_Clear(&dl.Clips);
            SArray_Clear(&dl.ShaderSlots);
            SArray_Clear(&dl.PathVertices);
            SArray_Clear(&dl.PathIndices);
            SArray_Clear(&dl.Commands);

            const Rect32 viewport = { 0, 0, (i32)viewportSize.Width, (i32)viewportSize.Height };
            ClipData* root = SArray_PushEmpty(&dl.Clips);
            root->Right = (f32)viewport.Right;
            root->Bottom = (f32)viewport.Bottom;
            dl.ClipStack[0] = { viewport, 0, 0 };
            dl.ClipDepth = 1;
            dl.ClipOverflow = 0;
            dl.Antialiasing = TextAntialiasing::Grayscale;
            dl.OpaqueFill = {};
        }

        u32 PushRectClip(DrawList& dl, Rect32f rect, u32 mask)
        {
            const u32 index = dl.Clips.Count;
            ClipData* clip = SArray_PushEmpty(&dl.Clips);
            clip->Left = rect.Left;
            clip->Top = rect.Top;
            clip->Right = rect.Right;
            clip->Bottom = rect.Bottom;
            clip->Mask = mask;
            return index;
        }

        bool InsideCorner(f32 dx, f32 dy, f32 radius)
        {
            if (dx >= radius || dy >= radius) return true;
            // Stay inside the curve, not just its bounding box. The nearest pixel center
            // is half a pixel farther in on both axes, beyond the antialiasing fringe.
            dx = radius - dx;
            dy = radius - dy;
            return dx * dx + dy * dy <= radius * radius;
        }

        bool RoundedRectContains(Rect32f bounds, const f32 (&radii)[4], Rect32f rect)
        {
            if (rect.Left < bounds.Left || rect.Top < bounds.Top || rect.Right > bounds.Right || rect.Bottom > bounds.Bottom) return false;
            const f32 left = rect.Left - bounds.Left, right = bounds.Right - rect.Right;
            const f32 top = rect.Top - bounds.Top, bottom = bounds.Bottom - rect.Bottom;
            return InsideCorner(left, top, radii[0]) && InsideCorner(right, top, radii[1])
                && InsideCorner(right, bottom, radii[2]) && InsideCorner(left, bottom, radii[3]);
        }

        bool RectAvoidsRoundedMask(const DrawList& dl, u32 mask, Rect32f rect)
        {
            rect = { floorf(rect.Left), floorf(rect.Top), ceilf(rect.Right), ceilf(rect.Bottom) };
            for (u32 m = mask; m != 0;)
            {
                const ClipData& c = dl.Clips.Data[m];
                const Rect32f bounds = { c.CenterX - c.HalfW, c.CenterY - c.HalfH, c.CenterX + c.HalfW, c.CenterY + c.HalfH };
                if (!RoundedRectContains(bounds, c.Radii, rect)) return false;
                m = c.ParentMask;
            }
            return true;
        }

        Rect32f PathBounds(const PathInternal::MeshVertex* vertices, u32 count, const u32* indices = nullptr)
        {
            const auto& first = vertices[indices ? indices[0] : 0];
            Rect32f bounds = { first.X, first.Y, first.X, first.Y };
            for (u32 i = 1; i < count; ++i)
            {
                const auto& v = vertices[indices ? indices[i] : i];
                bounds.Left = min(bounds.Left, v.X);
                bounds.Top = min(bounds.Top, v.Y);
                bounds.Right = max(bounds.Right, v.X);
                bounds.Bottom = max(bounds.Bottom, v.Y);
            }
            return bounds;
        }

        Rect32f QuadBounds(const DrawList& dl, const DrawInstance& quad)
        {
            const auto& clip = dl.Clips.Data[quad.ClipIndex];
            const f32 pad = (quad.Flags & LoopUIDrawFlagExpandAA) ? 1.0f : 0.0f;
            const f32 right = quad.PosX + quad.SizeW;
            const f32 bottom = quad.PosY + quad.SizeH;
            return {
                max(clip.Left, min(quad.PosX, right) - pad),
                max(clip.Top, min(quad.PosY, bottom) - pad),
                min(clip.Right, max(quad.PosX, right) + pad),
                min(clip.Bottom, max(quad.PosY, bottom) + pad),
            };
        }

        bool CanCross(const DrawList& dl, const DrawInstance& quad, u32 first)
        {
            if (first == dl.Commands.Count) return true;
            // Rounding the moving quad out to pixel edges also covers fractional edges of the other draws.
            const auto b = QuadBounds(dl, quad);
            const Rect32f pixels = { floorf(b.Left), floorf(b.Top), ceilf(b.Right), ceilf(b.Bottom) };
            const auto overlaps = [&](Rect32f other)
            {
                return pixels.Left < other.Right && pixels.Right > other.Left && pixels.Top < other.Bottom && pixels.Bottom > other.Top;
            };
            for (u32 i = first; i < dl.Commands.Count; ++i)
            {
                const auto& cmd = dl.Commands.Data[i];
                if (cmd.Kind == DrawCommandKind::Paths)
                {
                    if (overlaps(PathBounds(dl.PathVertices.Data, cmd.Count, dl.PathIndices.Data + cmd.Start))) return false;
                    continue;
                }
                for (u32 j = 0; j < cmd.Count; ++j)
                    if (overlaps(QuadBounds(dl, dl.Instances.Data[cmd.Start + j]))) return false;
            }
            return true;
        }

        void UpdateShrinkTracker(u32 frameWidth, u32 frameHeight)
        {
            FrameState* fs = g_frameState;
            fs->ShrinkTriggered = false;
            fs->ShrinkReset = false;

            if (frameWidth > fs->ShrinkMaxWidth || frameHeight > fs->ShrinkMaxHeight)
            {
                fs->ShrinkMaxWidth = max(frameWidth, fs->ShrinkMaxWidth);
                fs->ShrinkMaxHeight = max(frameHeight, fs->ShrinkMaxHeight);
                fs->ShrinkStableFrames = 0;
                fs->ShrinkReset = true;
                return;
            }

            fs->ShrinkStableFrames++;
            if (fs->ShrinkStableFrames >= FrameState::c_shrinkCooldownFrames)
            {
                fs->ShrinkTriggered = true;
                fs->ShrinkMaxWidth = frameWidth;
                fs->ShrinkMaxHeight = frameHeight;
                fs->ShrinkStableFrames = 0;
            }
        }
    }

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

    bool DrawListIsOpaque(Rect32f rect)
    {
        const auto& dl = g_frameState->DrawList;
        for (const auto* fill = &dl.OpaqueFill; fill; fill = fill->Parent)
        {
            for (u32 i = 0; i < fill->Count; ++i)
            {
                const auto& quad = dl.Instances.Data[fill->Start + i];
                const auto& clip = dl.Clips.Data[quad.ClipIndex];
                if (rect.Left < clip.Left || rect.Top < clip.Top || rect.Right > clip.Right || rect.Bottom > clip.Bottom) continue;
                const Rect32f bounds = { quad.PosX, quad.PosY, quad.PosX + quad.SizeW, quad.PosY + quad.SizeH };
                if (RoundedRectContains(bounds, quad.CornerRadii, rect) && (!clip.Mask || RectAvoidsRoundedMask(dl, clip.Mask, rect))) return true;
            }
        }
        return false;
    }

    void DrawListResolveRunAntialiasing(u32 start)
    {
        auto& instances = g_frameState->DrawList.Instances;
        const Rect32f clip = PhysicalBounds(DrawListCurrentClip().ScissorRect);
        Rect32f ink = { clip.Right, clip.Bottom, clip.Left, clip.Top };
        for (u32 i = start; i < instances.Count; ++i)
        {
            const auto& glyph = instances.Data[i];
            if (glyph.Flags != (u32)ShadingType::GlyphClearType) continue;
            ink.Left = min(ink.Left, glyph.PosX);
            ink.Top = min(ink.Top, glyph.PosY);
            ink.Right = max(ink.Right, glyph.PosX + glyph.SizeW);
            ink.Bottom = max(ink.Bottom, glyph.PosY + glyph.SizeH);
        }

        const Rect32f visible = { max(ink.Left, clip.Left), max(ink.Top, clip.Top), min(ink.Right, clip.Right), min(ink.Bottom, clip.Bottom) };
        if (visible.Left >= visible.Right || visible.Top >= visible.Bottom || DrawListIsOpaque(visible)) return;

        for (u32 i = start; i < instances.Count; ++i)
        {
            auto& glyph = instances.Data[i];
            if (glyph.Flags == (u32)ShadingType::GlyphClearType) glyph.Flags = (u32)ShadingType::GlyphGrayscale;
        }
    }

    void ReleaseRetainedTextures()
    {
        DrawList& dl = g_frameState->DrawList;
        for (u32 i = 0; i < dl.RetainedTextures.Count; i++)
        {
            Backend::ReleaseTexture(&dl.RetainedTextures.Data[i]);
        }
        SArray_Clear(&dl.RetainedTextures);
    }

    void DrawListPushClip(Rect32f rect, Corners radii)
    {
        DrawList& dl = g_frameState->DrawList;
        if (dl.ClipDepth >= c_maxClipDepth)
        {
            dl.ClipOverflow++;
            return;
        }

        const ClipEntry& current = dl.ClipStack[dl.ClipDepth - 1];
        const Rect32 outer = current.ScissorRect;
        Rect32 inner = { max((i32)floorf(rect.Left), outer.Left), max((i32)floorf(rect.Top), outer.Top),
            min((i32)ceilf(rect.Right), outer.Right), min((i32)ceilf(rect.Bottom), outer.Bottom) };
        if (inner.Left >= inner.Right) inner.Right = inner.Left;
        if (inner.Top >= inner.Bottom) inner.Bottom = inner.Top;

        const f32 width = rect.Right - rect.Left;
        const f32 height = rect.Bottom - rect.Top;
        f32 clamped[4] = {};

        const u32 parentMask = dl.Clips.Data[current.ClipIndex].Mask;
        ClipEntry entry = current;
        entry.ScissorRect = inner;
        if (PhysicalCornerRadii(clamped, radii, width, height))
        {
            const f32 halfW = width * 0.5f;
            const f32 halfH = height * 0.5f;
            entry.ClipIndex = PushRectClip(dl, PhysicalBounds(inner), parentMask);
            entry.UnmaskedClipIndex = UINT32_MAX;
            ClipData& clip = dl.Clips.Data[entry.ClipIndex];
            clip.CenterX = rect.Left + halfW;
            clip.CenterY = rect.Top + halfH;
            clip.HalfW = halfW;
            clip.HalfH = halfH;
            memcpy(clip.Radii, clamped, sizeof(clip.Radii));
            clip.Mask = entry.ClipIndex;
            clip.ParentMask = parentMask;
        }
        else if (memcmp(&inner, &outer, sizeof(Rect32)) != 0)
        {
            entry.ClipIndex = PushRectClip(dl, PhysicalBounds(inner), parentMask);
            entry.UnmaskedClipIndex = parentMask == 0 ? entry.ClipIndex : UINT32_MAX;
        }
        dl.ClipStack[dl.ClipDepth++] = entry;
    }

    void DrawListPopClip()
    {
        DrawList& dl = g_frameState->DrawList;
        if (dl.ClipOverflow > 0)
        {
            dl.ClipOverflow--;
            return;
        }
        if (dl.ClipDepth > 1) dl.ClipDepth--;
    }

    u32 DrawListResolveRoundedClip(f32 x, f32 y, f32 w, f32 h)
    {
        DrawList& dl = g_frameState->DrawList;
        ClipEntry& entry = dl.ClipStack[dl.ClipDepth - 1];
        const u32 mask = dl.Clips.Data[entry.ClipIndex].Mask;

        const Rect32f scissor = PhysicalBounds(entry.ScissorRect);
        const Rect32f visible = { fmaxf(fminf(x, x + w), scissor.Left), fmaxf(fminf(y, y + h), scissor.Top),
            fminf(fmaxf(x, x + w), scissor.Right), fminf(fmaxf(y, y + h), scissor.Bottom) };
        if (!RectAvoidsRoundedMask(dl, mask, visible)) return entry.ClipIndex;

        if (entry.UnmaskedClipIndex == UINT32_MAX) entry.UnmaskedClipIndex = PushRectClip(dl, scissor, 0);
        return entry.UnmaskedClipIndex;
    }

    u32 DrawListNarrowClip(Rect32f rect)
    {
        DrawList& dl = g_frameState->DrawList;
        const u32 parentMask = dl.Clips.Data[dl.ClipStack[dl.ClipDepth - 1].ClipIndex].Mask;
        const u32 mask = (parentMask != 0 && RectAvoidsRoundedMask(dl, parentMask, rect)) ? 0 : parentMask;
        return PushRectClip(dl, rect, mask);
    }

    bool DrawListTryBatchShader(const ShaderPass& pass, const DrawInstance& quad)
    {
        auto& dl = g_frameState->DrawList;
        // Bound both the search and the amount of instance data moved per draw.
        u32 budget = 256;
        for (u32 i = dl.Commands.Count; i-- > 0;)
        {
            auto& cmd = dl.Commands.Data[i];
            const auto* previous = cmd.Kind == DrawCommandKind::Shader ? cmd.Pass : nullptr;
            if (previous && !previous->Batchable) break;
            if (previous && previous->Matches(pass))
            {
                if (!CanCross(dl, quad, i + 1)) return false;
                for (u32 j = i + 1; j < dl.Commands.Count; ++j)
                    if (dl.Commands.Data[j].Kind != DrawCommandKind::Paths) ++dl.Commands.Data[j].Start;

                const u32 insert = cmd.Start + cmd.Count;
                if (insert < dl.Instances.Count)
                {
                    // Active ClearType scopes reference the same instances as the shifted commands.
                    for (auto* fill = &dl.OpaqueFill; fill; fill = fill->Parent)
                    {
                        if (!fill->Count) continue;
                        if (fill->Start < insert) break;
                        ++fill->Start;
                    }
                }
                SArray_Push(&dl.Instances, quad);
                SArray_Shift(&dl.Instances, dl.Instances.Count - 1, insert);
                ++cmd.Count;
                return true;
            }
            if (cmd.Count > budget) break;
            budget -= cmd.Count;
        }
        return false;
    }

    void DrawListAppendPath(u32 firstVertex, u32 indexCount)
    {
        if (indexCount == 0) return;

        DrawList& dl = g_frameState->DrawList;
        u32 clipIndex = dl.ClipStack[dl.ClipDepth - 1].ClipIndex;
        if (dl.Clips.Data[clipIndex].Mask != 0 && firstVertex < dl.PathVertices.Count)
        {
            const auto bounds = PathBounds(dl.PathVertices.Data + firstVertex, dl.PathVertices.Count - firstVertex);
            clipIndex = DrawListResolveClip(bounds.Left, bounds.Top, bounds.Right - bounds.Left, bounds.Bottom - bounds.Top);
        }
        for (u32 i = firstVertex; i < dl.PathVertices.Count; i++)
        {
            dl.PathVertices.Data[i].ClipIndex = clipIndex;
        }

        const u32 start = dl.PathIndices.Count - indexCount;
        DrawCommand* last = SArray_Last(&dl.Commands);
        if (last && last->Kind == DrawCommandKind::Paths && last->Start + last->Count == start)
        {
            last->Count += indexCount;
            return;
        }
        SArray_Push(&dl.Commands, DrawCommand{ .Kind = DrawCommandKind::Paths, .Start = start, .Count = indexCount, .Texture = nullptr });
    }

    u32 DrawBufferCapacity(u32 current, u32 required, u32 minimum, bool shrinkPending)
    {
        if (shrinkPending && current > (u64)required * 3) return LoopUI::Max(required * 2, minimum);
        u32 result = LoopUI::Max(current, minimum);
        if (!result) return required;
        while (result < required)
        {
            if (result > UINT32_MAX / 2) return required;
            result *= 2;
        }
        return result;
    }

    namespace Internal
    {
        const DrawList& CurrentDrawList() { return g_frameState->DrawList; }

        void InitializeFrameState(SArena* permanentArena)
        {
            g_frameState = SArena_Push<FrameState>(permanentArena);
            g_frameState->PermanentArena = permanentArena;
            g_frameState->FrameArena = SArena_Create({ .Name = "draw frame", .Trim = SArenaTrim::Adaptive });
            g_frameState->PathScratchArena = SArena_Create({ .Name = "path scratch", .Trim = SArenaTrim::Adaptive });
            g_frameState->DpiScale = 1.0f;
            g_frameState->CurrentTransform = Matrix3x2{};
            g_frameState->CurrentOpacity = 1.0f;
            g_frameState->CurrentPixelSnapping = true;
            DrawListInit();
        }

        void EndRecording()
        {
            if (!g_frameState) return;
            g_frameState->Recording = false;
            ReleaseRetainedTextures();
            SArena_Reset(g_frameState->PathScratchArena);
        }

        void ShutdownFrameState()
        {
            if (!g_frameState) return;
            ReleaseRetainedTextures();
            DrawList& dl = g_frameState->DrawList;
            SArray_ReleaseOwned(&dl.Instances);
            SArray_ReleaseOwned(&dl.Clips);
            SArray_ReleaseOwned(&dl.ShaderSlots);
            SArray_ReleaseOwned(&dl.PathVertices);
            SArray_ReleaseOwned(&dl.PathIndices);
            SArray_ReleaseOwned(&dl.Commands);
            SArray_ReleaseOwned(&dl.RetainedTextures);
            SArena_Release(g_frameState->PathScratchArena);
            SArena_Release(g_frameState->FrameArena);
            g_frameState = nullptr;
        }

        void BeginRecording(Size32 viewportSize, f32 scale, FrameBackground background)
        {
            SArena_Reset(g_frameState->FrameArena);
            g_frameState->FrameCounter++;
            g_frameState->CurrentFrameSize = viewportSize;
            g_frameState->DpiScale = scale > 0.0f ? scale : 1.0f;
            // Clears bypass blending, so store premultiplied RGB directly.
            const Color clear = background.Clear;
            const f32 a = background.Alpha == AlphaMode::Opaque ? 1.0f : clear.A / 255.0f;
            g_frameState->ClearColor[0] = clear.R / 255.0f * a;
            g_frameState->ClearColor[1] = clear.G / 255.0f * a;
            g_frameState->ClearColor[2] = clear.B / 255.0f * a;
            g_frameState->ClearColor[3] = a;
            UpdateShrinkTracker(viewportSize.Width, viewportSize.Height);

            DrawListReset(viewportSize);
            g_frameState->Recording = true;
            g_frameState->TransformDepth = 0;
            g_frameState->CurrentTransform = Matrix3x2{};
            g_frameState->OpacityDepth = 0;
            g_frameState->CurrentOpacity = 1.0f;
            g_frameState->CurrentPixelSnapping = true;
        }
    }
}
