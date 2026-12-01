#include "loopui/pch.h"
#include "loopui/platform/renderer/draw_list.h"
#include "loopui/platform/renderer/shader_internal.h"

namespace Renderer
{
    namespace
    {
        constexpr u32 c_initialMaterialPassCapacity = 16;
        constexpr u32 c_initialCustomShaderPassCapacity = 16;
        constexpr u32 c_initialRetainedTextureCapacity = 128;
        constexpr u32 c_initialCommandCapacity = 128;

        template <typename T> void ShrinkDrawArray(SArray<T>* array, u32 minimumCapacity)
        {
            if (ShouldResize1D(array->Capacity, array->Count, true, true) != ResizeAction::Shrink) return;
            SArray_ShrinkOwned(array, ShrinkCapacity(array->Count, minimumCapacity));
        }

        void ShrinkDrawList()
        {
            DrawList& dl = g_frameState->DrawList;
            ShrinkDrawArray(&dl.Instances, c_initialDrawInstanceCapacity);
            ShrinkDrawArray(&dl.Clips, c_initialClipCapacity);
            ShrinkDrawArray(&dl.PathVertices, c_initialPathVertexCapacity);
            ShrinkDrawArray(&dl.PathIndices, c_initialPathIndexCapacity);
            ShrinkDrawArray(&dl.MaterialPasses, c_initialMaterialPassCapacity);
            ShrinkDrawArray(&dl.CustomShaderPasses, c_initialCustomShaderPassCapacity);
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
            dl.CustomShaderPasses = SArray_MakeOwned<CustomShaderPassData>(c_initialCustomShaderPassCapacity, "draw list");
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
            SArray_Clear(&dl.CustomShaderPasses);
            SArray_Clear(&dl.Commands);

            const Rect32 viewport = { 0, 0, (i32)viewportSize.Width, (i32)viewportSize.Height };
            ClipData* root = SArray_PushEmpty(&dl.Clips);
            root->Right = (f32)viewport.Right;
            root->Bottom = (f32)viewport.Bottom;
            dl.ClipStack[0] = { viewport, 0 };
            dl.ClipDepth = 1;
            dl.ClipOverflow = 0;
        }

        u32 PushRectClip(DrawList& dl, f32 left, f32 top, f32 right, f32 bottom)
        {
            const u32 parentMask = dl.Clips.Data[dl.ClipStack[dl.ClipDepth - 1].ClipIndex].Mask;
            const u32 index = dl.Clips.Count;
            ClipData* clip = SArray_PushEmpty(&dl.Clips);
            clip->Left = left;
            clip->Top = top;
            clip->Right = right;
            clip->Bottom = bottom;
            clip->Mask = parentMask;
            return index;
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

        ClipEntry entry = { inner, current.ClipIndex };
        if (rounded)
        {
            const u32 parentMask = dl.Clips.Data[current.ClipIndex].Mask;
            entry.ClipIndex = PushRectClip(dl, (f32)inner.Left, (f32)inner.Top, (f32)inner.Right, (f32)inner.Bottom);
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
            entry.ClipIndex = PushRectClip(dl, (f32)inner.Left, (f32)inner.Top, (f32)inner.Right, (f32)inner.Bottom);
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

    u32 DrawListNarrowClip(f32 left, f32 top, f32 right, f32 bottom)
    {
        return PushRectClip(g_frameState->DrawList, left, top, right, bottom);
    }

    void DrawListAppendPath(u32 firstVertex, u32 indexCount)
    {
        if (indexCount == 0) return;

        DrawList& dl = g_frameState->DrawList;
        const u32 clipIndex = dl.ClipStack[dl.ClipDepth - 1].ClipIndex;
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
        SArray_Push(&dl.Commands, DrawCommand{ DrawCommandKind::Paths, start, indexCount });
    }

    DrawInstance* DrawListPushMaterial(const MaterialPassData& pass)
    {
        DrawList& dl = g_frameState->DrawList;
        SArray_Push(&dl.Commands, DrawCommand{ DrawCommandKind::Material, dl.MaterialPasses.Count, 1 });
        MaterialPassData* stored = SArray_Push(&dl.MaterialPasses, pass);
        stored->InstanceIndex = dl.Instances.Count;

        DrawInstance* inst = SArray_PushEmpty(&dl.Instances);
        inst->Flags = LoopUIShadingTypeCompositeBackdrop;
        inst->ClipIndex = dl.ClipStack[dl.ClipDepth - 1].ClipIndex;
        return inst;
    }

    DrawInstance* DrawListPushCustomShader(const CustomShaderPassData& pass)
    {
        DrawList& dl = g_frameState->DrawList;
        SArray_Push(&dl.Commands, DrawCommand{ DrawCommandKind::CustomShader, dl.CustomShaderPasses.Count, 1 });
        CustomShaderPassData* stored = SArray_Push(&dl.CustomShaderPasses, pass);
        stored->InstanceIndex = dl.Instances.Count;

        for (u32 i = 0; i < LoopUIShaderMaxTextures; i++)
        {
            if (stored->Textures[i])
            {
                *SArray_PushEmpty(&dl.RetainedTextures) = Backend::RetainTexture(stored->Textures[i]);
            }
        }

        DrawInstance* inst = SArray_PushEmpty(&dl.Instances);
        inst->ClipIndex = dl.ClipStack[dl.ClipDepth - 1].ClipIndex;
        return inst;
    }

    u32 GrowBufferCapacity(u32 currentCapacity, u32 initialCapacity, u32 requiredCapacity)
    {
        u32 result = currentCapacity > 0 ? currentCapacity : initialCapacity;
        while (result < requiredCapacity)
        {
            if (result > UINT32_MAX / 2) return requiredCapacity;
            result *= 2;
        }
        return result;
    }

    namespace Internal
    {
        void InitializeFrameState(SArena* permanentArena)
        {
            g_frameState = SArena_PushAndZeroStruct(permanentArena, FrameState);
            g_frameState->PermanentArena = permanentArena;
            g_frameState->FrameArena = SArena_Create({ .Name = "draw frame", .Trim = SArenaTrim::Adaptive });
            g_frameState->PathScratchArena = SArena_Create({ .Name = "path scratch", .Trim = SArenaTrim::Adaptive });
            g_frameState->DpiScale = 1.0f;
            g_frameState->CurrentTransform = Matrix3x2{};
            g_frameState->CurrentOpacity = 1.0f;
            DrawListInit();
        }

        void DiscardRecordedFrame()
        {
            if (!g_frameState) return;
            ReleaseRetainedTextures();
            ReleaseDeferredShaders();
            SArena_Reset(g_frameState->PathScratchArena);
        }

        void ShutdownFrameState()
        {
            if (!g_frameState) return;
            ReleaseRetainedTextures();
            ReleaseDeferredShaders();
            DrawList& dl = g_frameState->DrawList;
            SArray_ReleaseOwned(&dl.Instances);
            SArray_ReleaseOwned(&dl.Clips);
            SArray_ReleaseOwned(&dl.PathVertices);
            SArray_ReleaseOwned(&dl.PathIndices);
            SArray_ReleaseOwned(&dl.MaterialPasses);
            SArray_ReleaseOwned(&dl.CustomShaderPasses);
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
            g_frameState->CurrentFrameSize = viewportSize;
            UpdateShrinkTracker(viewportSize.Width, viewportSize.Height);

            DrawListReset(viewportSize);
            g_frameState->TransformDepth = 0;
            g_frameState->CurrentTransform = Matrix3x2{};
            g_frameState->OpacityDepth = 0;
            g_frameState->CurrentOpacity = 1.0f;
        }
    }
}
