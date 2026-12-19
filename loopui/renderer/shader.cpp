#include "loopui/pch_platform.h"
#include "loopui/core/perf_internal.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/renderer/shader_internal.h"
#include "loopui/renderer/internal/image_cache.h"
#include "loopui/renderer/internal/shader.h"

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

        const ShaderNode* Resolve(const DrawInstance& quad, GlyphContrast* contrast) const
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
        if (active && !active->Frame) active->Source->Busy = false;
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

        // The contrast decision stays on the GPU. Extend the frame budget only when
        // the recorded backdrop changes, without reading pixels back or polling at rest.
        struct BackdropSignature
        {
            u32 Instances = 0, Clips = 0, Vertices = 0, Indices = 0, Commands = 0;
            u64 Hash = 0;

            u64 Update()
            {
                if (!Commands) Hash = Hash64Bytes(g_frameState->ClearColor, sizeof(g_frameState->ClearColor));
                const auto& dl = g_frameState->DrawList;
                const auto append = [&](const auto& array, u32& start) {
                    if (start < array.Count)
                        Hash = Hash64Bytes(array.Data + start, (array.Count - start) * sizeof(*array.Data), Hash);
                    start = array.Count;
                };
                append(dl.Instances, Instances);
                append(dl.Clips, Clips);
                append(dl.PathVertices, Vertices);
                append(dl.PathIndices, Indices);
                for (; Commands < dl.Commands.Count; ++Commands)
                {
                    const auto& cmd = dl.Commands.Data[Commands];
                    if (cmd.Kind == DrawCommandKind::Quads && !cmd.AdaptiveGlyphs)
                        Hash = Hash64Value((uintptr_t)cmd.Texture, Hash);
                    if (cmd.Kind != DrawCommandKind::Shader) continue;
                    // Only external image identities matter, not recycled pass textures.
                    for (u32 i = 0; i < cmd.Pass->InputCount; ++i)
                        if (cmd.Pass->ImageInputs & (1u << i)) Hash = Hash64Value((uintptr_t)cmd.Pass->Inputs[i], Hash);
                    if (!cmd.Pass->Program || cmd.Pass->Feedback) continue;
                    Hash = Hash64Value(cmd.Pass->Program->Key, Hash);
                    for (u32 i = 0; i < cmd.Count; ++i)
                    {
                        const auto offset = dl.Instances.Data[cmd.Start + i].ShaderOffset;
                        Hash = Hash64Bytes(dl.ShaderSlots.Data + offset, cmd.Pass->UniformSlots * sizeof(LoopUIShaderSlot), Hash);
                    }
                }
                return Hash;
            }
        };
        BackdropSignature g_backdrop;

        struct InkHistory
        {
            Internal::BackdropFrame* Frame;
            u64 Element;
            ShaderSurface* Surface = nullptr;
            u64 Signature = 0;
            f32 Remaining = 0;

            void BindPrevious(ShaderPass& pass) const
            {
                // On first paint the shader samples only the backdrop.
                if (!Surface) return;
                pass.Inputs[1] = Surface->Texture;
                Surface->Frame = g_frameState->FrameCounter;
                Surface->Busy = false;
            }

            void Store(ShaderSurface* output, f32 threshold)
            {
                // Skip hashing during continuous motion. Recheck once the scene can settle.
                const u64 signature = Frame->FramePending ? 0 : Hash64Bytes(&threshold, sizeof(threshold), g_backdrop.Update());
                Remaining = Surface && Signature != signature ? 1.0f : fmaxf(0, Remaining - Frame->Advance);
                Frame->Animating |= Remaining > 0;
                Surface = output;
                Signature = signature;
            }
        };
        SArray<InkHistory> g_ink;

        InkHistory* FindInk(const Internal::BackdropScope& scope)
        {
            for (u32 i = 0; i < g_ink.Count; ++i)
                if (g_ink.Data[i].Frame == scope.Frame && g_ink.Data[i].Element == scope.Element)
                    return &g_ink.Data[i];
            return nullptr;
        }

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
                        Pass.ImageInputs |= (u8)(1u << i);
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

            Step* RetainContrast(const ShaderInput& source, bool feedback)
            {
                Step* step = nullptr;
                if (source.Type == ShaderInput::Kind::Pass) step = Find(source.Pass.Node, source.Pass.Output());
                else if (source.Type == ShaderInput::Kind::Source) step = Find(nullptr, source.Capture);
                S_FAIL_IF(!step, S("Glyph contrast must use an existing backdrop input"));
                S_FAIL_IF(feedback && step->Pass.InputCount != 2, S("Expected backdrop and history inputs"));
                step->Pass.Feedback = feedback;
                ++step->Uses;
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

            Step* Visit(Shader shader, u32 depth, Internal::GlyphContrast* contrast = nullptr)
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
        Internal::GlyphContrast contrast = {};
        auto* frame = scope ? scope->Frame : nullptr;
        auto* history = frame && shader.Node->Build ? FindInk(*scope) : nullptr;
        if (frame) contrast.Advance = history ? frame->Advance : -1;
        Step* last = plan.Visit(shader, 0, scope ? &contrast : nullptr);
        if (!last) return;
        Step* inkSource = contrast.Source ? plan.RetainContrast(*contrast.Source, frame != nullptr) : nullptr;
        if (inkSource && frame && !history)
        {
            if (!g_ink.Arena) g_ink = SArray_Make<InkHistory>(g_frameState->PermanentArena, 4);
            history = SArray_Push(&g_ink, InkHistory{ frame, scope->Element });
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
                const auto size = step->Pass.Feedback ? Size32{ 1, 1 } : ShaderSurface::FitSize(quad.SizeW, quad.SizeH, textureLimit, step->Output);
                step->Pass.Output = AcquireSurface(size, step->Output.Format);
            }
            auto instance = step->Node ? output : quad;
            if (step->Node) step->SetUniforms(instance, context);
            else if (step->Pass.Backdrop) PrepareBackdropQuad(instance, extent, *step);
            // A direct batch already retains its input textures for the frame.
            if (step->Pass.Batchable && DrawListTryBatchShader(step->Pass, instance)) continue;
            step->BindInputs();
            if (step->Pass.Feedback) history->BindPrevious(step->Pass);
            Emit(step->Pass, instance);
        }
        if (inkSource)
        {
            scope->Source = inkSource->Pass.Output;
            scope->Threshold = contrast.SampleThreshold();
            if (history) history->Store(scope->Source, contrast.Threshold);
        }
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

    void Internal::TrimBackdropHistory(const BackdropFrame& frame, bool releaseAll)
    {
        for (u32 i = g_ink.Count; i-- > 0;)
        {
            auto& ink = g_ink.Data[i];
            if (ink.Frame != &frame || (!releaseAll && ink.Surface->Frame == g_frameState->FrameCounter)) continue;
            ink.Surface->Busy = false;
            SArray_SwapRemove(&g_ink, i);
        }
    }

    void TrimShaderResources()
    {
        g_backdrop = {};
        const u32 frame = g_frameState->FrameCounter;
        for (u32 i = 0; i < g_surfaces.Count; ++i)
        {
            auto& surface = *g_surfaces.Data[i];
            if (!surface.Busy && frame - surface.Frame > 1) ReleaseSurface(surface);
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
        g_ink = {};
        g_pipelines = {};
    }
}
