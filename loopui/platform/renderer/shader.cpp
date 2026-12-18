#include "loopui/pch.h"
#include "loopui/core/perf_internal.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/renderer/shader.h"
#include "loopui/platform/renderer/internal/image_cache.h"
#include "loopui/platform/renderer/internal/shader.h"

namespace Renderer
{
    ShaderInput ShaderInput::AtScale(f32 scale) const
    {
        S_FAIL_IF(Type == Kind::Image, S("Image handles cannot be rescaled as shader inputs"));
        if (Type == Kind::Pass) return Pass.AtScale(scale);
        return ShaderInput(ShaderOutput{ scale, Capture.Format });
    }

    ShaderInput ShaderInput::WithFormat(ShaderFormat format) const
    {
        S_FAIL_IF(Type == Kind::Image, S("Image handles cannot be reformatted as shader inputs"));
        if (Type == Kind::Pass) return Pass.WithFormat(format);
        return ShaderInput(ShaderOutput{ Capture.Scale, format });
    }

    struct Internal::ShaderNode
    {
        ShaderProgram Code;
        const void* Params;
        u32 ParamBytes;
        const ShaderInput* Inputs;
        u32 InputCount;
        SizedShaderBuilder Build = nullptr;

        const ShaderNode* Resolve(const DrawInstance& quad, Opt<GlyphContrast>* contrast) const
        {
            if (!Build) return this;
            const f32 dpi = g_frameState->DpiScale;
            const auto shader = Build(Params, quad.SizeW / dpi, quad.SizeH / dpi, contrast);
            S_FAIL_IF(!shader || shader.Frame != g_frameState->FrameCounter || shader.Animated || shader.Node->Build,
                S("A size-dependent shader must resolve to a static shader in the current frame"));
            return shader.Node;
        }
    };

    Internal::BackdropScope* Internal::PushBackdropScope(BackdropScope& scope)
    {
        auto& active = g_frameState->DrawList.Backdrop;
        auto* previous = active;
        active = scope.Source ? &scope : nullptr;
        return previous;
    }

    void Internal::PopBackdropScope(BackdropScope* previous)
    {
        auto& active = g_frameState->DrawList.Backdrop;
        if (active) active->Source->Busy = false;
        active = previous;
    }

    SArena* Internal::ShaderArena()
    {
        S_FAIL_IF(!g_frameState || !g_frameState->Recording, S("Create shaders during the frame that draws them"));
        return g_frameState->FrameArena;
    }

    Shader Internal::MakeSizedShader(SizedShaderBuilder build, const void* frameData)
    {
        auto* node = SArena_Push<ShaderNode>(ShaderArena());
        node->Params = frameData;
        node->Build = build;
        return { node, g_frameState->FrameCounter };
    }

    Shader Internal::MakeShader(ShaderProgram program, const void* params, u32 bytes, const ShaderInput* inputs, u32 count)
    {
        auto* arena = ShaderArena();
        S_FAIL_IF(!program.Data || !program.Size || (bytes && !params) || (count && !inputs));
        S_FAIL_IF(bytes % sizeof(LoopUIShaderSlot) || bytes > ShaderPass::c_maxParamSlots * sizeof(LoopUIShaderSlot),
            S("Invalid per-instance shader uniform size"));
        S_FAIL_IF(count > ShaderPass::c_maxInputs, S("Too many shader texture inputs"));
        bool animated = program.Animated;
        for (u32 i = 0; i < count; ++i)
        {
            const auto& input = inputs[i];
            if (input.Type == ShaderInput::Kind::Pass)
            {
                S_FAIL_IF(!input.Pass, S("Missing shader texture input"));
                S_FAIL_IF(input.Pass.Frame != g_frameState->FrameCounter, S("Shader inputs cannot outlive their frame"));
                animated |= input.Pass.Animated;
            }
            else if (input.Type == ShaderInput::Kind::Image)
                S_FAIL_IF(!Image::IsValid(input.Texture), S("Missing shader texture input"));
        }
        const auto* values = bytes ? SArena_PushCopy(arena, static_cast<const u8*>(params), bytes) : nullptr;
        const auto* textures = count ? SArena_PushCopy(arena, inputs, count) : nullptr;
        const auto* node = SArena_Push<ShaderNode>(arena, ShaderNode{ program, values, bytes, textures, count });
        return { node, g_frameState->FrameCounter, animated };
    }

    Size32 ShaderSurface::FitSize(f32 width, f32 height, u32 limit, ShaderOutput& output)
    {
        constexpr u64 maxBytes = 128 * 1024 * 1024;
        const auto surfaceAt = [&](f32 scale)
        {
            ShaderSurface surface{ .Format = output.Format };
            surface.Size.Width = (u32)fminf((f32)limit, ceilf(fmaxf(width * scale, 1)));
            surface.Size.Height = (u32)fminf((f32)limit, ceilf(fmaxf(height * scale, 1)));
            return surface;
        };

        output.Scale = fminf(output.Scale, (f32)limit / fmaxf(width, height));
        const auto requested = surfaceAt(output.Scale);
        if (requested.ByteSize() <= maxBytes) return requested.Size;

        f32 low = 0, high = output.Scale;
        for (;;)
        {
            const f32 mid = low + (high - low) * 0.5f;
            if (mid == low || mid == high) break;
            if (surfaceAt(mid).ByteSize() <= maxBytes) low = mid;
            else high = mid;
        }
        output.Scale = low;
        return surfaceAt(low).Size;
    }

    namespace
    {
        struct Pipeline
        {
            u64 Key;
            void* Handle;
            u32 Frame;
            ShaderFormat Format;
        };

        SArray<Pipeline> g_pipelines;
        SArray<ShaderSurface*> g_surfaces;

        ShaderSurface* AcquireSurface(Size32 size, ShaderFormat format)
        {
            if (!g_surfaces.Arena) g_surfaces = SArray_Make<ShaderSurface*>(g_frameState->PermanentArena, 4);
            ShaderSurface* available = nullptr;
            for (u32 i = 0; i < g_surfaces.Count; ++i)
            {
                auto* surface = g_surfaces.Data[i];
                if (surface->Busy) continue;
                if (surface->Texture && surface->Matches(size, format))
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
            if (!available->Texture)
            {
                available->Size = size;
                available->Format = format;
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
            const Internal::ShaderNode* Source;
            const Internal::ShaderNode* Node;
            ShaderOutput Output;
            u32 Uses = 0;
            Step* Dependencies[ShaderPass::c_maxInputs] = {};
            ShaderPass Pass = {};

            Step(const Internal::ShaderNode* source, ShaderOutput output, const Internal::ShaderNode* node = nullptr)
                : Source(source), Node(node), Output(output)
            {
                S_FAIL_IF(!isfinite(output.Scale) || output.Scale <= 0, S("Invalid shader resolution scale"));
                S_FAIL_IF(output.Format >= ShaderFormat::Count, S("Invalid shader texture format"));
            }

            void BindInputs()
            {
                for (u32 i = 0; i < Pass.InputCount; ++i)
                {
                    Step* dep = Dependencies[i];
                    if (!dep)
                    {
                        DrawListRetainTexture(g_frameState->DrawList, Pass.Inputs[i]);
                        continue;
                    }
                    Pass.Inputs[i] = dep->Pass.Output->Texture;
                    if (--dep->Uses == 0) dep->Pass.Output->Busy = false;
                }
            }

            void SetUniforms(DrawInstance& quad, const ShaderContext& context)
            {
                const f32 width = Pass.Output ? (f32)Pass.Output->Size.Width : quad.SizeW;
                const f32 height = Pass.Output ? (f32)Pass.Output->Size.Height : quad.SizeH;
                const f32 dpi = g_frameState->DpiScale;
                const LoopUIShaderUniforms uniforms = {
                    width, height,
                    (context.PointerX * dpi - quad.PosX) * (width / quad.SizeW),
                    (context.PointerY * dpi - quad.PosY) * (height / quad.SizeH),
                    context.Time, context.Delta, dpi * Output.Scale, context.Hover
                };
                auto& slots = g_frameState->DrawList.ShaderSlots;
                constexpr u32 contextSlots = sizeof(uniforms) / sizeof(LoopUIShaderSlot);
                Pass.UniformSlots = contextSlots + Node->ParamBytes / sizeof(LoopUIShaderSlot);
                S_FAIL_IF(Pass.UniformSlots > UINT32_MAX - slots.Count);
                if (!slots.OwnedArena) slots = DrawArray<LoopUIShaderSlot>(256, "shader slots");
                SArray_Reserve(&slots, slots.Count + Pass.UniformSlots);
                quad.ShaderOffset = slots.Count;
                auto* values = slots.Data + slots.Count;
                memcpy(values, &uniforms, sizeof(uniforms));
                if (Node->ParamBytes) memcpy(values + contextSlots, Node->Params, Node->ParamBytes);
                slots.Count += Pass.UniformSlots;
            }
        };

        struct Plan
        {
            static constexpr u32 c_inlineSteps = 4;
            Step* InlineSteps[c_inlineSteps];
            SArray<Step*> Steps = { InlineSteps, 0, c_inlineSteps, g_frameState->FrameArena, nullptr };
            const DrawInstance& Quad;
            TextureHandle Image;
            bool Backdrop;
            bool DirectImage;

            Plan(const DrawInstance& quad, TextureHandle image, bool backdrop) : Quad(quad), Image(image), Backdrop(backdrop)
            {
                DirectImage = image && (quad.Flags & LoopUIDrawFlagImageLinear)
                    && quad.TexX == 0 && quad.TexY == 0 && quad.TexW == 1 && quad.TexH == 1;
            }

            Step* Find(const Internal::ShaderNode* node, ShaderOutput output) const
            {
                for (u32 i = 0; i < Steps.Count; ++i)
                {
                    auto* other = Steps.Data[i];
                    if (other->Source == node && other->Output == output) return other;
                }
                return nullptr;
            }

            Step* Capture(ShaderOutput output)
            {
                S_FAIL_IF(!Image && !Backdrop, S("UI::Shader has no attached source; supply an image or shader input"));
                if (auto* existing = Find(nullptr, output)) return existing;
                auto* step = SArena_Push<Step>(g_frameState->FrameArena, nullptr, output);
                step->Pass.Backdrop = Backdrop;
                if (Image)
                {
                    step->Pass.Inputs[0] = Image;
                    step->Pass.InputCount = 1;
                }
                SArray_Push(&Steps, step);
                return step;
            }

            bool ResolveInput(Step& step, u32 index, u32 depth)
            {
                const auto& input = step.Node->Inputs[index];
                auto& texture = step.Pass.Inputs[index];
                auto& dependency = step.Dependencies[index];
                switch (input.Type)
                {
                case ShaderInput::Kind::Image:
                    texture = GetImageTexture(input.Texture);
                    return texture != nullptr;
                case ShaderInput::Kind::Source:
                    if (DirectImage && input.Capture == ShaderOutput{})
                    {
                        texture = Image;
                        return true;
                    }
                    dependency = Capture(input.Capture);
                    break;
                case ShaderInput::Kind::Pass:
                    dependency = Visit(input.Pass, depth + 1);
                    break;
                }
                if (!dependency) return false;
                ++dependency->Uses;
                return true;
            }

            Step* Visit(Shader shader, u32 depth, Opt<Internal::GlyphContrast>* contrast = nullptr)
            {
                S_FAIL_IF(depth >= 64, S("Shader chain exceeds 64 levels"));
                const auto output = shader.Output();
                if (auto* existing = Find(shader.Node, output)) return existing;
                const auto* node = shader.Node->Resolve(Quad, contrast);
                auto* step = SArena_Push<Step>(g_frameState->FrameArena, shader.Node, output, node);
                step->Pass.Program = &node->Code;
                step->Pass.InputCount = node->InputCount;
                for (u32 i = 0; i < node->InputCount; ++i)
                    if (!ResolveInput(*step, i, depth)) return nullptr;
                SArray_Push(&Steps, step);
                return step;
            }
        };

        void Emit(const ShaderPass& pass, DrawInstance quad)
        {
            auto& dl = g_frameState->DrawList;
            if (pass.Output)
            {
                quad.PosX = quad.PosY = 0;
                quad.SizeW = (f32)g_frameState->CurrentFrameSize.Width;
                quad.SizeH = (f32)g_frameState->CurrentFrameSize.Height;
                quad.ClipIndex = 0;
                quad.Color = 0xffffffff;
            }
            SArray_Push(&dl.Commands, DrawCommand{ .Kind = DrawCommandKind::Shader, .Start = dl.Instances.Count, .Count = 1, .Pass = &pass });
            SArray_Push(&dl.Instances, quad);
        }

        void PrepareBackdropQuad(DrawInstance& quad, Size32 extent, const Step& step)
        {
            const auto frame = g_frameState->CurrentFrameSize;
            const auto capture = step.Pass.Output->Size;
            quad.Flags = LoopUIShadingTypeBackdrop;
            if (step.Output.Scale < 0.5f) quad.Flags |= LoopUIDrawFlagDownsample;
            quad.TexX = quad.PosX / extent.Width;
            quad.TexY = quad.PosY / extent.Height;
            quad.TexW = quad.SizeW / capture.Width / extent.Width;
            quad.TexH = quad.SizeH / capture.Height / extent.Height;

            auto& bounds = quad.CornerRadii;
            bounds[0] = (fmaxf(floorf(quad.PosX), 0) + 0.5f) / extent.Width;
            bounds[1] = (fmaxf(floorf(quad.PosY), 0) + 0.5f) / extent.Height;
            bounds[2] = (fminf(ceilf(quad.PosX + quad.SizeW), (f32)frame.Width) - 0.5f) / extent.Width;
            bounds[3] = (fminf(ceilf(quad.PosY + quad.SizeH), (f32)frame.Height) - 0.5f) / extent.Height;
        }

        void DrawSurface(Shader shader, Rect32 rect, const ShaderContext& context, bool backdrop, Internal::BackdropScope* scope = nullptr)
        {
            const Rect32f destination = { (f32)rect.Left, (f32)rect.Top, (f32)rect.Right, (f32)rect.Bottom };
            DrawInstance quad = {};
            if (!PrepareSurfaceQuad(quad, destination, Color(255, 255, 255), backdrop && ShouldSnapToPixelGrid())) return;
            RecordShader(shader, quad, context, nullptr, backdrop, scope);
        }
    }

    void DrawShader(Shader shader, Rect32 rect, const ShaderContext& context) { DrawSurface(shader, rect, context, false); }
    void DrawBackdropShader(Shader shader, Rect32 rect, const ShaderContext& context) { DrawSurface(shader, rect, context, true); }

    void Internal::DrawScopedBackdrop(Shader shader, Rect32 rect, const ShaderContext& context, BackdropScope* scope)
    {
        DrawSurface(shader, rect, context, true, scope);
    }

    void RecordShader(Shader shader, const DrawInstance& quad, const ShaderContext& context, TextureHandle image, bool backdrop,
        Internal::BackdropScope* scope)
    {
        S_FAIL_IF(!shader || !g_frameState->Recording || shader.Frame != g_frameState->FrameCounter, S("Shader must be built in the current frame"));
        const Size32 extent = backdrop ? Backend::BackdropSize() : Size32{};
        if (backdrop && !extent.Width) return;
        Plan plan(quad, image, backdrop);
        Opt<Internal::GlyphContrast> contrast;
        Step* last = plan.Visit(shader, 0, scope ? &contrast : nullptr);
        if (!last) return;
        Step* inkSource = nullptr;
        if (contrast)
        {
            const auto& source = contrast->Source;
            if (source.Type == ShaderInput::Kind::Pass) inkSource = plan.Find(source.Pass.Node, source.Pass.Output());
            else if (source.Type == ShaderInput::Kind::Source) inkSource = plan.Find(nullptr, source.Capture);
            S_FAIL_IF(!inkSource, S("Glyph contrast must use an existing backdrop input"));
            ++inkSource->Uses;
            scope->Threshold = contrast->Threshold;
            scope->Invert = contrast->Invert;
        }
        last->Pass.Batchable = !backdrop && plan.Steps.Count == 1 && last->Output.Scale == 1;

        DrawInstance output = quad;
        output.Flags |= LoopUIDrawFlagUnitUV;
        output.TexX = quad.PosX;
        output.TexY = quad.PosY;
        output.TexW = quad.SizeW;
        output.TexH = quad.SizeH;
        PhysicalCornerRadii(output.CornerRadii, context.CornerRadii, quad.SizeW, quad.SizeH);
        u32 textureLimit = 0;
        for (u32 i = 0; i < plan.Steps.Count; ++i)
        {
            auto* step = plan.Steps.Data[i];
            if (step != last || step->Output.Scale != 1)
            {
                if (!textureLimit) textureLimit = Backend::MaxImageTextureDimension();
                if (step->Output.Format == ShaderFormat::RGB10A2 && !g_frameState->SupportsRGB10A2)
                    step->Output.Format = ShaderFormat::RGBA16Float;
                const auto size = ShaderSurface::FitSize(quad.SizeW, quad.SizeH, textureLimit, step->Output);
                step->Pass.Output = AcquireSurface(size, step->Output.Format);
            }
            auto instance = step->Node ? output : quad;
            if (step->Node) step->SetUniforms(instance, context);
            else if (step->Pass.Backdrop) PrepareBackdropQuad(instance, extent, *step);
            // A direct batch already retains its input textures for the frame.
            if (step->Pass.Batchable && DrawListTryBatchShader(step->Pass, instance)) continue;
            step->BindInputs();
            Emit(step->Pass, instance);
        }
        if (inkSource) scope->Source = inkSource->Pass.Output;
        if (last->Pass.Output)
        {
            auto* blit = SArena_Push<ShaderPass>(g_frameState->FrameArena);
            blit->Inputs[0] = last->Pass.Output->Texture;
            blit->InputCount = 1;
            output.TexX = output.TexY = 0;
            output.TexW = output.TexH = 1;
            output.Flags = LoopUIShadingTypeTextured | LoopUIDrawFlagImageLinear;
            Emit(*blit, output);
            last->Pass.Output->Busy = false;
        }
    }

    void* GetShaderPipeline(const Internal::ShaderProgram& program, ShaderFormat format)
    {
        if (!g_pipelines.Arena) g_pipelines = SArray_Make<Pipeline>(g_frameState->PermanentArena, 4);
        for (u32 i = 0; i < g_pipelines.Count; ++i)
        {
            auto& p = g_pipelines.Data[i];
            if (p.Key != program.Key || p.Format != format) continue;
            p.Frame = g_frameState->FrameCounter;
            return p.Handle;
        }
        auto* handle = Backend::CreateShaderPipeline(program, format);
        Perf::Count(Perf::Counter::ShaderPipelineCreates);
        SArray_Push(&g_pipelines, Pipeline{ program.Key, handle, g_frameState->FrameCounter, format });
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
