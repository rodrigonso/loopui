#include "loopui/pch.h"
#include "loopui/core/perf_internal.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/renderer/shader.h"
#include "loopui/platform/renderer/internal/image_cache.h"
#include "loopui/platform/renderer/internal/shader.h"

namespace GPU::Internal
{
    struct Node
    {
        Program Code;
        const u8* Params;
        u32 ParamBytes;
        const Input* Inputs;
        u32 InputCount;
    };

    Shader MakeShader(Program program, const void* params, u32 bytes, const Input* inputs, u32 count)
    {
        auto* frame = Renderer::g_frameState;
        S_FAIL_IF(!frame || !frame->Recording, S("Create shaders during the frame that draws them"));
        S_FAIL_IF(!program.Data || !program.Size || (bytes && !params) || (count && !inputs));
        S_FAIL_IF(bytes >= Renderer::ShaderPass::c_uniformCapacity - sizeof(LoopUIShaderUniforms),
            S("Shader uniforms exceed the Metal inline buffer limit"));
        S_FAIL_IF(count > Renderer::ShaderPass::c_maxInputs, S("Too many shader texture inputs"));
        bool animated = program.Animated;
        for (u32 i = 0; i < count; ++i)
        {
            const auto& input = inputs[i];
            S_FAIL_IF(!input.Attached && !Image::IsValid(input.Texture) && !input.Pass, S("Missing shader texture input"));
            S_FAIL_IF(input.Pass && input.Pass.Frame != frame->FrameCounter, S("Shader inputs cannot outlive their frame"));
            animated |= input.Pass.Animated;
        }
        auto* arena = frame->FrameArena;
        const auto* values = bytes ? SArena_PushCopy(arena, static_cast<const u8*>(params), bytes) : nullptr;
        const auto* textures = count ? SArena_PushCopy(arena, inputs, count) : nullptr;
        const auto* node = SArena_Push<Node>(arena, Node{ program, values, bytes, textures, count });
        return { node, frame->FrameCounter, animated };
    }
}

namespace Renderer
{
    namespace
    {
        struct Pipeline
        {
            u64 Key;
            void* Handle;
            u32 Frame;
        };

        SArray<Pipeline> g_pipelines;
        SArray<ShaderSurface*> g_surfaces;

        ShaderSurface* AcquireSurface(const DrawInstance& quad, f32 scale)
        {
            const u32 limit = Backend::MaxImageTextureDimension();
            const f32 width = quad.SizeW * scale, height = quad.SizeH * scale;
            S_FAIL_IF(width > limit || height > limit, S("Shader surface exceeds the device texture limit"));
            const Size32 size = { (u32)ceilf(fmaxf(width, 1)), (u32)ceilf(fmaxf(height, 1)) };

            if (!g_surfaces.Arena) g_surfaces = SArray_Make<ShaderSurface*>(g_frameState->PermanentArena, 4);
            ShaderSurface* available = nullptr;
            for (u32 i = 0; i < g_surfaces.Count; ++i)
            {
                auto* surface = g_surfaces.Data[i];
                if (surface->Busy) continue;
                if (surface->Texture && surface->Size.Width == size.Width && surface->Size.Height == size.Height)
                {
                    available = surface;
                    break;
                }
                if (!surface->Texture) available = surface;
            }
            if (!available)
            {
                available = SArena_Push<ShaderSurface>(g_frameState->PermanentArena);
                SArray_Push(&g_surfaces, available);
            }
            available->Frame = g_frameState->FrameCounter;
            available->Busy = true;
            available->Size = size;
            if (!available->Texture)
            {
                Backend::CreateShaderSurface(*available);
                Perf::ShaderSurfaceCreated(available->ByteSize());
            }
            else Perf::Count(Perf::Counter::ShaderSurfaceReuses);
            return available;
        }

        void ReleaseSurface(ShaderSurface& surface)
        {
            if (!surface.Texture) return;
            Perf::ShaderSurfaceReleased(surface.ByteSize());
            Backend::ReleaseShaderSurface(surface);
        }

        struct Step
        {
            const GPU::Internal::Node* Node = nullptr;
            f32 Scale = 1;
            u32 Uses = 0;
            Step* Dependencies[ShaderPass::c_maxInputs] = {};
            ShaderPass Pass = {};

            void BindInputs()
            {
                for (u32 i = 0; i < Pass.InputCount; ++i)
                {
                    Step* dep = Dependencies[i];
                    // The pool owns pass outputs through submission; only external images need a reference.
                    if (!dep)
                    {
                        DrawListRetainTexture(g_frameState->DrawList, Pass.Inputs[i]);
                        continue;
                    }
                    Pass.Inputs[i] = dep->Pass.Output->Texture;
                    if (--dep->Uses == 0) dep->Pass.Output->Busy = false;
                }
            }

            void SetUniforms(const DrawInstance& quad, const ShaderContext& context)
            {
                const f32 width = Pass.Output ? (f32)Pass.Output->Size.Width : quad.SizeW;
                const f32 height = Pass.Output ? (f32)Pass.Output->Size.Height : quad.SizeH;
                const f32 dpi = g_frameState->DpiScale;
                const LoopUIShaderUniforms uniforms = {
                    width, height,
                    (context.PointerX * dpi - quad.PosX) * (width / quad.SizeW),
                    (context.PointerY * dpi - quad.PosY) * (height / quad.SizeH),
                    context.Time, context.Delta, dpi * Scale, context.Hover
                };
                Pass.UniformBytes = sizeof(uniforms) + Node->ParamBytes;
                auto* values = SArena_PushArrayRaw<u8>(g_frameState->FrameArena, Pass.UniformBytes);
                memcpy(values, &uniforms, sizeof(uniforms));
                if (Node->ParamBytes) memcpy(values + sizeof(uniforms), Node->Params, Node->ParamBytes);
                Pass.Uniforms = values;
            }
        };

        struct Plan
        {
            SArray<Step*> Steps = SArray_Make<Step*>(g_frameState->FrameArena, 4);
            TextureHandle DirectImage = nullptr;
            Step* Snapshot = nullptr;

            Step* Visit(GPU::Shader shader, u32 depth)
            {
                S_FAIL_IF(depth >= 64, S("Shader chain exceeds 64 levels"));
                S_FAIL_IF(!isfinite(shader.ResolutionScale) || shader.ResolutionScale <= 0, S("Invalid shader resolution scale"));
                const auto* node = shader.Node;
                for (u32 i = 0; i < Steps.Count; ++i)
                {
                    auto* other = Steps.Data[i];
                    if (other->Node == node && other->Scale == shader.ResolutionScale) return other;
                }

                auto* step = SArena_Push<Step>(g_frameState->FrameArena);
                step->Node = node;
                step->Scale = shader.ResolutionScale;
                step->Pass.Program = &node->Code;
                step->Pass.InputCount = node->InputCount;
                for (u32 i = 0; i < node->InputCount; ++i)
                {
                    const auto& input = node->Inputs[i];
                    if (input.Attached && !DirectImage)
                    {
                        if (!Snapshot) Snapshot = SArena_Push<Step>(g_frameState->FrameArena);
                        step->Dependencies[i] = Snapshot;
                    }
                    else if (input.Pass)
                    {
                        step->Dependencies[i] = Visit(input.Pass, depth + 1);
                        if (!step->Dependencies[i]) return nullptr;
                    }
                    else
                    {
                        step->Pass.Inputs[i] = input.Attached ? DirectImage : GetImageTexture(input.Texture);
                        if (!step->Pass.Inputs[i]) return nullptr;
                        continue;
                    }
                    ++step->Dependencies[i]->Uses;
                }
                SArray_Push(&Steps, step);
                return step;
            }
        };

        void Emit(const ShaderPass& pass, DrawInstance quad)
        {
            auto& dl = g_frameState->DrawList;
            if (pass.Output)
            {
                // Reuse the frame's vertex projection and root clip with the scratch target's viewport.
                quad.PosX = quad.PosY = 0;
                quad.SizeW = (f32)g_frameState->CurrentFrameSize.Width;
                quad.SizeH = (f32)g_frameState->CurrentFrameSize.Height;
                quad.ClipIndex = 0;
                quad.Color = 0xffffffff;
            }
            SArray_Push(&dl.Commands, DrawCommand{ .Kind = DrawCommandKind::Shader, .Start = dl.Instances.Count, .Count = 1, .Pass = &pass });
            SArray_Push(&dl.Instances, quad);
        }

        void SnapshotSource(ShaderPass& blit, DrawInstance quad, TextureHandle image, bool backdrop)
        {
            blit.Output = AcquireSurface(quad, 1);
            blit.Backdrop = backdrop;
            if (backdrop)
            {
                const Size32 extent = Backend::BackdropSize();
                quad.Flags = LoopUIShadingTypeTextured | LoopUIDrawFlagImageLinear;
                quad.TexX = quad.PosX / extent.Width;
                quad.TexY = quad.PosY / extent.Height;
                quad.TexW = quad.SizeW / extent.Width;
                quad.TexH = quad.SizeH / extent.Height;
            }
            else
            {
                blit.Inputs[0] = DrawListRetainTexture(g_frameState->DrawList, image);
                blit.InputCount = 1;
            }
            Emit(blit, quad);
        }

        void DrawSurface(GPU::Shader shader, Rect32 rect, const ShaderContext& context, bool backdrop)
        {
            const Rect32f destination = { (f32)rect.Left, (f32)rect.Top, (f32)rect.Right, (f32)rect.Bottom };
            DrawInstance quad = {};
            if (!PrepareSurfaceQuad(quad, destination, Color(255, 255, 255))) return;
            RecordShader(shader, quad, context, nullptr, backdrop);
        }
    }

    void DrawShader(GPU::Shader shader, Rect32 rect, const ShaderContext& context) { DrawSurface(shader, rect, context, false); }
    void DrawBackdropShader(GPU::Shader shader, Rect32 rect, const ShaderContext& context) { DrawSurface(shader, rect, context, true); }

    void RecordShader(GPU::Shader shader, const DrawInstance& quad, const ShaderContext& context, TextureHandle image, bool backdrop)
    {
        S_FAIL_IF(!shader || !g_frameState->Recording || shader.Frame != g_frameState->FrameCounter, S("Shader must be built in the current frame"));
        // Metal can discard a frame when no presentation surface was acquired.
        if (backdrop && !Backend::CanCaptureBackdrop()) return;
        Plan plan = {};
        if (image && (quad.Flags & LoopUIDrawFlagImageLinear) && quad.TexX == 0 && quad.TexY == 0 && quad.TexW == 1 && quad.TexH == 1)
            plan.DirectImage = image;
        Step* last = plan.Visit(shader, 0);
        if (!last) return;
        S_FAIL_IF(plan.Snapshot && !image && !backdrop, S("UI::Shader has no attached source; supply an image or shader input"));
        if (plan.Snapshot) SnapshotSource(plan.Snapshot->Pass, quad, image, backdrop);

        DrawInstance output = quad;
        output.TexX = output.TexY = 0;
        output.TexW = output.TexH = 1;
        for (u32 i = 0; i < plan.Steps.Count; ++i)
        {
            auto* step = plan.Steps.Data[i];
            if (step != last || step->Scale != 1) step->Pass.Output = AcquireSurface(quad, step->Scale);
            step->BindInputs();
            step->SetUniforms(quad, context);
            Emit(step->Pass, output);
        }
        if (last->Pass.Output)
        {
            auto* blit = SArena_Push<ShaderPass>(g_frameState->FrameArena);
            blit->Inputs[0] = last->Pass.Output->Texture;
            blit->InputCount = 1;
            output.Flags = LoopUIShadingTypeTextured | LoopUIDrawFlagImageLinear;
            Emit(*blit, output);
            last->Pass.Output->Busy = false;
        }
    }

    void* GetShaderPipeline(const GPU::Internal::Program& program)
    {
        if (!g_pipelines.Arena) g_pipelines = SArray_Make<Pipeline>(g_frameState->PermanentArena, 4);
        for (u32 i = 0; i < g_pipelines.Count; ++i)
        {
            auto& p = g_pipelines.Data[i];
            if (p.Key != program.Key) continue;
            p.Frame = g_frameState->FrameCounter;
            return p.Handle;
        }
        auto* handle = Backend::CreateShaderPipeline(program);
        Perf::Count(Perf::Counter::ShaderPipelineCreates);
        SArray_Push(&g_pipelines, Pipeline{ program.Key, handle, g_frameState->FrameCounter });
        return handle;
    }

    void TrimShaderResources()
    {
        const u32 frame = g_frameState->FrameCounter;
        for (u32 i = 0; i < g_surfaces.Count; ++i)
        {
            auto& surface = *g_surfaces.Data[i];
            if (frame - surface.Frame > 1) ReleaseSurface(surface);
        }
        for (u32 i = g_pipelines.Count; i-- > 0;)
        {
            auto& p = g_pipelines.Data[i];
            if (frame - p.Frame <= FrameState::c_shrinkCooldownFrames) continue;
            Backend::ReleaseShaderPipeline(p.Handle);
            SArray_RemoveAt(&g_pipelines, i);
        }
    }

    void ClearShaderResources()
    {
        for (u32 i = 0; i < g_surfaces.Count; ++i) ReleaseSurface(*g_surfaces.Data[i]);
        for (u32 i = 0; i < g_pipelines.Count; ++i) Backend::ReleaseShaderPipeline(g_pipelines.Data[i].Handle);
        g_surfaces = {};
        g_pipelines = {};
    }
}
