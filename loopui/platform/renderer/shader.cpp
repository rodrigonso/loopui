#include "loopui/pch.h"
#include "loopui/platform/renderer/shader_internal.h"

#include "loopui/platform/logging/logger.h"
#include "loopui/platform/renderer/draw_list.h"
#include "loopui/platform/renderer/image_cache.h"
#include "loopui/platform/renderer/material.h"
#include "loopui/platform/renderer/renderer.h"

#include <string.h>

namespace Renderer
{
    static_assert(c_shaderMaxParams == LoopUIShaderMaxParams);
    static_assert(c_shaderMaxTextures == LoopUIShaderMaxTextures);

    namespace
    {
        struct ShaderSlot
        {
            ShaderBackendHandle Backend = nullptr;
            void* OwnerContext = nullptr;
            u32 Generation = 0;
            u8 InUse : 1 = false;
            u8 Active : 1 = false;
            u8 PendingDestroy : 1 = false;
            u8 UsesBackdrop : 1 = false;
        };

        struct ShaderRegistryState
        {
            ShaderSlot Slots[c_maxCustomShaders] = {};
            void* CurrentContext = nullptr;
        };

        static_assert(std::is_trivially_destructible_v<ShaderRegistryState>);

        ShaderRegistryState* g_shaders = nullptr;

        u32 NextGeneration(u32 current)
        {
            u32 next = current + 1;
            return next == 0 ? 1 : next;
        }

        bool IsFrameRecording() { return g_frameState && Backend::CanCaptureBackdrop(); }

        void ReleaseSlotBackend(ShaderSlot* slot)
        {
            if (slot->Backend) Backend::DestroyCustomShader(&slot->Backend);
            slot->OwnerContext = nullptr;
            slot->InUse = false;
            slot->Active = false;
            slot->PendingDestroy = false;
            slot->UsesBackdrop = false;
        }

        void DestroySlot(ShaderSlot* slot)
        {
            slot->Generation = NextGeneration(slot->Generation);
            slot->Active = false;
            slot->OwnerContext = nullptr;
            if (IsFrameRecording())
            {
                slot->PendingDestroy = true;
            }
            else
            {
                ReleaseSlotBackend(slot);
            }
        }

        ShaderSlot* LookupActive(ShaderHandle handle)
        {
            if (!g_shaders || !IsValid(handle) || handle.Index >= c_maxCustomShaders) return nullptr;
            ShaderSlot* slot = &g_shaders->Slots[handle.Index];
            if (!slot->Active || slot->Generation != handle.Generation || !slot->Backend) return nullptr;
            return slot;
        }
    }

    void InitializeShaderResources(SArena* permanentArena)
    {
        g_shaders = SArena_PushAndZeroStruct(permanentArena, ShaderRegistryState);
    }

    void ReleaseShaderResources()
    {
        if (!g_shaders) return;
        for (u32 i = 0; i < c_maxCustomShaders; i++)
        {
            ReleaseSlotBackend(&g_shaders->Slots[i]);
        }
        g_shaders = nullptr;
    }

    void OnShaderDeviceLoss()
    {
        if (!g_shaders) return;
        for (u32 i = 0; i < c_maxCustomShaders; i++)
        {
            ShaderSlot* slot = &g_shaders->Slots[i];
            if (slot->PendingDestroy)
            {
                ReleaseSlotBackend(slot);
            }
            else if (slot->Backend)
            {
                Backend::OnCustomShaderDeviceLoss(slot->Backend);
            }
        }
    }

    void ReleaseDeferredShaders()
    {
        if (!g_shaders) return;
        for (u32 i = 0; i < c_maxCustomShaders; i++)
        {
            ShaderSlot* slot = &g_shaders->Slots[i];
            if (slot->PendingDestroy)
            {
                ReleaseSlotBackend(slot);
            }
        }
    }

    void Internal::BindShaderContext(void* ownerContext)
    {
        if (g_shaders) g_shaders->CurrentContext = ownerContext;
    }

    void Internal::ReleaseShadersOwnedBy(void* ownerContext)
    {
        if (!g_shaders || !ownerContext) return;
        for (u32 i = 0; i < c_maxCustomShaders; i++)
        {
            ShaderSlot* slot = &g_shaders->Slots[i];
            if (slot->Active && slot->OwnerContext == ownerContext)
            {
                DestroySlot(slot);
            }
        }
    }

    ShaderCreateResult CreateShader(const ShaderDesc& desc, SArena* errorArena)
    {
        ShaderCreateResult result = {};
        if (!g_shaders)
        {
            result.Error = ShaderError::NotInitialized;
            return result;
        }

        u32 freeIndex = c_maxCustomShaders;
        for (u32 i = 0; i < c_maxCustomShaders; i++)
        {
            if (!g_shaders->Slots[i].InUse)
            {
                freeIndex = i;
                break;
            }
        }
        if (freeIndex >= c_maxCustomShaders)
        {
            result.Error = ShaderError::CapacityExceeded;
            Log::Error("Renderer: custom shader capacity (%u) exceeded", c_maxCustomShaders);
            return result;
        }

        ShaderError backendError = ShaderError::None;
        SString backendMessage = {};
        ShaderBackendHandle backend = Backend::CreateCustomShader(desc, errorArena, &backendError, &backendMessage);
        if (!backend)
        {
            result.Error = backendError != ShaderError::None ? backendError : ShaderError::CompileFailed;
            result.Message = backendMessage;
            return result;
        }

        ShaderSlot* slot = &g_shaders->Slots[freeIndex];
        slot->Generation = NextGeneration(slot->Generation);
        slot->Backend = backend;
        slot->OwnerContext = g_shaders->CurrentContext;
        slot->InUse = true;
        slot->Active = true;
        slot->PendingDestroy = false;
        slot->UsesBackdrop = desc.UsesBackdrop;

        result.Shader = { freeIndex, slot->Generation };
        result.Error = ShaderError::None;
        return result;
    }

    void DestroyShader(ShaderHandle* shader)
    {
        if (!shader) return;
        ShaderHandle handle = *shader;
        *shader = {};

        ShaderSlot* slot = LookupActive(handle);
        if (!slot) return;
        DestroySlot(slot);
    }

    void DrawShader(Rect32 rect, ShaderHandle shader, const ShaderParams& params, u16 crTL, u16 crTR, u16 crBR, u16 crBL)
    {
        if (!g_frameState) return;
        ShaderSlot* slot = LookupActive(shader);
        if (!slot) return;
        if (g_frameState->CurrentOpacity <= 0.0f) return;

        const f32 logicalW = (f32)(rect.Right - rect.Left);
        const f32 logicalH = (f32)(rect.Bottom - rect.Top);
        if (logicalW <= 0.0f || logicalH <= 0.0f) return;

        PreparedPhysicalRect phys = {};
        if (!PreparePhysicalRectForDraw((f32)rect.Left, (f32)rect.Top, logicalW, logicalH, &phys)) return;

        CustomShaderPassData pass = {};
        pass.Shader = slot->Backend;
        pass.UsesBackdrop = slot->UsesBackdrop && Backend::CanCaptureBackdrop();

        const Size32 vp = g_frameState->CurrentFrameSize;
        f32 backdropOriginX = 0.0f;
        f32 backdropOriginY = 0.0f;
        f32 backdropExtentW = 1.0f;
        f32 backdropExtentH = 1.0f;
        if (pass.UsesBackdrop)
        {
            const i32 srcLeft = max(0, (i32)floorf(phys.X));
            const i32 srcTop = max(0, (i32)floorf(phys.Y));
            const i32 srcRight = min((i32)vp.Width, (i32)ceilf(phys.X + phys.W));
            const i32 srcBottom = min((i32)vp.Height, (i32)ceilf(phys.Y + phys.H));
            if (srcRight > srcLeft && srcBottom > srcTop)
            {
                pass.SrcX = (u32)srcLeft;
                pass.SrcY = (u32)srcTop;
                pass.SrcW = (u32)(srcRight - srcLeft);
                pass.SrcH = (u32)(srcBottom - srcTop);
                backdropOriginX = phys.X - (f32)srcLeft;
                backdropOriginY = phys.Y - (f32)srcTop;
                backdropExtentW = (f32)pass.SrcW;
                backdropExtentH = (f32)pass.SrcH;
            }
            else
            {
                pass.UsesBackdrop = false;
            }
        }

        for (u32 i = 0; i < c_shaderMaxTextures; i++)
        {
            if (Image::IsValid(params.Textures[i]))
            {
                pass.Textures[i] = GetImageTexture(params.Textures[i], nullptr);
            }
        }

        pass.Uniforms.ViewportW = (f32)vp.Width;
        pass.Uniforms.ViewportH = (f32)vp.Height;
        pass.Uniforms.Time = params.Time;
        pass.Uniforms.Scale = g_frameState->DpiScale;
        pass.Uniforms.BackdropOriginX = backdropOriginX;
        pass.Uniforms.BackdropOriginY = backdropOriginY;
        pass.Uniforms.BackdropExtentW = backdropExtentW;
        pass.Uniforms.BackdropExtentH = backdropExtentH;
        pass.Uniforms.Opacity = g_frameState->CurrentOpacity;
        for (u32 i = 0; i < c_shaderMaxParams; i++)
        {
            pass.Uniforms.Params[i][0] = params.Values[i].X;
            pass.Uniforms.Params[i][1] = params.Values[i].Y;
            pass.Uniforms.Params[i][2] = params.Values[i].Z;
            pass.Uniforms.Params[i][3] = params.Values[i].W;
        }

        DrawInstance* inst = DrawListPushCustomShader(pass);
        inst->PosX = phys.X;
        inst->PosY = phys.Y;
        inst->SizeW = phys.W;
        inst->SizeH = phys.H;
        inst->TexX = 0.0f;
        inst->TexY = 0.0f;
        inst->TexW = 1.0f;
        inst->TexH = 1.0f;
        inst->Color = PackPremulColor(Color(255, 255, 255, 255), g_frameState->CurrentOpacity);
        inst->Color2 = 0;

        const f32 crScale = g_frameState->DpiScale * fabsf(g_frameState->CurrentTransform.M11);
        const f32 limit = 0.5f * min(phys.W, phys.H);
        inst->CornerRadii[0] = min((f32)crTL * crScale, limit);
        inst->CornerRadii[1] = min((f32)crTR * crScale, limit);
        inst->CornerRadii[2] = min((f32)crBR * crScale, limit);
        inst->CornerRadii[3] = min((f32)crBL * crScale, limit);
        inst->BorderThickness = 0.0f;
        inst->Flags = ((crTL | crTR | crBR | crBL) == 0) ? LoopUIDrawFlagNoSDF : 0u;
    }
}
