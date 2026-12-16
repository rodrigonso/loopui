#include "loopui/pch.h"
#include "loopui/platform/renderer/internal/draw_list.h"
#include "loopui/platform/renderer/internal/shader.h"

namespace Renderer
{
    namespace
    {
        constexpr u32 c_initialMaterialPassCapacity = 16;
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
            ShrinkDrawArray(&dl.PathVertices, c_initialPathVertexCapacity);
            ShrinkDrawArray(&dl.PathIndices, c_initialPathIndexCapacity);
            ShrinkDrawArray(&dl.MaterialPasses, c_initialMaterialPassCapacity);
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
            dl.MaterialPasses = SArray_MakeOwned<MaterialPassData>(c_initialMaterialPassCapacity, "draw list");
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
            SArray_Clear(&dl.PathVertices);
            SArray_Clear(&dl.PathIndices);
            SArray_Clear(&dl.MaterialPasses);
            SArray_Clear(&dl.Commands);

            const Rect32 viewport = { 0, 0, (i32)viewportSize.Width, (i32)viewportSize.Height };
            ClipData* root = SArray_PushEmpty(&dl.Clips);
            root->Right = (f32)viewport.Right;
            root->Bottom = (f32)viewport.Bottom;
            dl.ClipStack[0] = { viewport, 0, 0 };
            dl.ClipDepth = 1;
            dl.ClipOverflow = 0;
        }

        u32 PushRectClip(DrawList& dl, f32 left, f32 top, f32 right, f32 bottom, u32 mask)
        {
            const u32 index = dl.Clips.Count;
            ClipData* clip = SArray_PushEmpty(&dl.Clips);
            clip->Left = left;
            clip->Top = top;
            clip->Right = right;
            clip->Bottom = bottom;
            clip->Mask = mask;
            return index;
        }

        bool RectAvoidsRoundedMask(const DrawList& dl, u32 mask, f32 qx0, f32 qy0, f32 qx1, f32 qy1)
        {
            for (u32 m = mask; m != 0;)
            {
                const ClipData& c = dl.Clips.Data[m];
                const f32 cL = c.CenterX - c.HalfW;
                const f32 cT = c.CenterY - c.HalfH;
                const f32 cR = c.CenterX + c.HalfW;
                const f32 cB = c.CenterY + c.HalfH;
                if (qx0 < ceilf(cL) || qy0 < ceilf(cT) || qx1 > floorf(cR) || qy1 > floorf(cB)) return false;
                if (c.Radii[0] > 0.0f && qx0 < cL + c.Radii[0] + 0.5f && qy0 < cT + c.Radii[0] + 0.5f) return false;
                if (c.Radii[1] > 0.0f && qx1 > cR - c.Radii[1] - 0.5f && qy0 < cT + c.Radii[1] + 0.5f) return false;
                if (c.Radii[2] > 0.0f && qx1 > cR - c.Radii[2] - 0.5f && qy1 > cB - c.Radii[2] - 0.5f) return false;
                if (c.Radii[3] > 0.0f && qx0 < cL + c.Radii[3] + 0.5f && qy1 > cB - c.Radii[3] - 0.5f) return false;
                m = c.ParentMask;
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

    void ReleaseRetainedTextures()
    {
        DrawList& dl = g_frameState->DrawList;
        for (u32 i = 0; i < dl.RetainedTextures.Count; i++)
        {
            Backend::ReleaseTexture(&dl.RetainedTextures.Data[i]);
        }
        SArray_Clear(&dl.RetainedTextures);
    }

    void DrawListPushClip(Rect32f rect, const f32 radii[4])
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

        const f32 halfW = (rect.Right - rect.Left) * 0.5f;
        const f32 halfH = (rect.Bottom - rect.Top) * 0.5f;
        const f32 maxRadius = fmaxf(0.0f, fminf(halfW, halfH));
        f32 clamped[4] = {};
        bool rounded = false;
        for (u32 i = 0; radii && i < 4; i++)
        {
            clamped[i] = fminf(fmaxf(radii[i], 0.0f), maxRadius);
            rounded |= clamped[i] > 0.0f;
        }

        const u32 parentMask = dl.Clips.Data[current.ClipIndex].Mask;
        ClipEntry entry = current;
        entry.ScissorRect = inner;
        if (rounded)
        {
            entry.ClipIndex = PushRectClip(dl, (f32)inner.Left, (f32)inner.Top, (f32)inner.Right, (f32)inner.Bottom, parentMask);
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
            entry.ClipIndex = PushRectClip(dl, (f32)inner.Left, (f32)inner.Top, (f32)inner.Right, (f32)inner.Bottom, parentMask);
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

        const f32 qx0 = fmaxf(fminf(x, x + w), (f32)entry.ScissorRect.Left);
        const f32 qy0 = fmaxf(fminf(y, y + h), (f32)entry.ScissorRect.Top);
        const f32 qx1 = fminf(fmaxf(x, x + w), (f32)entry.ScissorRect.Right);
        const f32 qy1 = fminf(fmaxf(y, y + h), (f32)entry.ScissorRect.Bottom);
        if (!RectAvoidsRoundedMask(dl, mask, qx0, qy0, qx1, qy1)) return entry.ClipIndex;

        if (entry.UnmaskedClipIndex == UINT32_MAX)
        {
            entry.UnmaskedClipIndex = PushRectClip(dl, (f32)entry.ScissorRect.Left, (f32)entry.ScissorRect.Top,
                (f32)entry.ScissorRect.Right, (f32)entry.ScissorRect.Bottom, 0);
        }
        return entry.UnmaskedClipIndex;
    }

    u32 DrawListNarrowClip(f32 left, f32 top, f32 right, f32 bottom)
    {
        DrawList& dl = g_frameState->DrawList;
        const u32 parentMask = dl.Clips.Data[dl.ClipStack[dl.ClipDepth - 1].ClipIndex].Mask;
        const u32 mask = (parentMask != 0 && RectAvoidsRoundedMask(dl, parentMask, left, top, right, bottom)) ? 0 : parentMask;
        return PushRectClip(dl, left, top, right, bottom, mask);
    }

    void DrawListAppendPath(u32 firstVertex, u32 indexCount)
    {
        if (indexCount == 0) return;

        DrawList& dl = g_frameState->DrawList;
        u32 clipIndex = dl.ClipStack[dl.ClipDepth - 1].ClipIndex;
        if (dl.Clips.Data[clipIndex].Mask != 0 && firstVertex < dl.PathVertices.Count)
        {
            f32 minX = dl.PathVertices.Data[firstVertex].X;
            f32 minY = dl.PathVertices.Data[firstVertex].Y;
            f32 maxX = minX;
            f32 maxY = minY;
            for (u32 i = firstVertex + 1; i < dl.PathVertices.Count; i++)
            {
                const PathInternal::MeshVertex& v = dl.PathVertices.Data[i];
                if (v.X < minX) minX = v.X;
                if (v.Y < minY) minY = v.Y;
                if (v.X > maxX) maxX = v.X;
                if (v.Y > maxY) maxY = v.Y;
            }
            clipIndex = DrawListResolveClip(minX, minY, maxX - minX, maxY - minY);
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

    DrawInstance* DrawListPushMaterial(const MaterialPassData& pass)
    {
        DrawList& dl = g_frameState->DrawList;
        SArray_Push(&dl.Commands, DrawCommand{ .Kind = DrawCommandKind::Material, .Start = dl.MaterialPasses.Count, .Count = 1, .Texture = nullptr });
        MaterialPassData* stored = SArray_Push(&dl.MaterialPasses, pass);
        stored->InstanceIndex = dl.Instances.Count;

        DrawInstance* inst = SArray_PushEmpty(&dl.Instances);
        inst->Flags = LoopUIShadingTypeCompositeBackdrop;
        inst->ClipIndex = dl.ClipStack[dl.ClipDepth - 1].ClipIndex;
        return inst;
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
            SArray_ReleaseOwned(&dl.PathVertices);
            SArray_ReleaseOwned(&dl.PathIndices);
            SArray_ReleaseOwned(&dl.MaterialPasses);
            SArray_ReleaseOwned(&dl.Commands);
            SArray_ReleaseOwned(&dl.RetainedTextures);
            SArena_Release(g_frameState->PathScratchArena);
            SArena_Release(g_frameState->FrameArena);
            g_frameState = nullptr;
        }

        void BeginRecording(Size32 viewportSize)
        {
            SArena_Reset(g_frameState->FrameArena);
            g_frameState->FrameCounter++;
            TrimShaderResources();
            g_frameState->CurrentFrameSize = viewportSize;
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
