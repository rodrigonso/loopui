#pragma once
#include "loopui/renderer/renderer.h"
#include "loopui/renderer/shader.h"
#include "loopui/renderer/types_internal.h"
#include "loopui/platform/windowing/windowing_internal.h"

namespace Renderer
{
    struct Target;

    namespace Internal
    {
        struct GlyphContrast
        {
            ShaderInput Source;
            f32 Threshold;
            bool Invert;
        };

        SArena* ShaderArena();
        using SizedShaderBuilder = Shader (*)(const void*, f32 width, f32 height, Opt<GlyphContrast>* contrast);
        Shader MakeSizedShader(SizedShaderBuilder build, const void* frameData);

        // Resolve a static pass graph at draw time, when the logical surface size is known.
        template <typename T>
        Shader MakeSizedShader(const T& build)
        {
            return MakeSizedShader([](const void* data, f32 width, f32 height, Opt<GlyphContrast>* contrast) {
                return (*static_cast<const T*>(data))(width, height, contrast);
            }, SArena_PushCopy(ShaderArena(), &build, 1));
        }

        void DrawScopedBackdrop(Shader shader, Rect32 rect, const ShaderContext& context, BackdropScope* scope);
        BackdropScope* PushBackdropScope(BackdropScope& scope);
        void PopBackdropScope(BackdropScope* previous);
        bool TracksOpaqueFills();
        void PushOpaqueFillScope(OpaqueFillRange& previous);
        void PopOpaqueFillScope(const OpaqueFillRange& previous);
    }

    void Initialize(SArena* permanentArena);
    void Shutdown();

    // Without a window, the target renders to an offscreen texture.
    Target* CreateTarget(Windowing::Handle window = {});
    void DestroyTarget(Target* target);

    void WaitForTarget(Target* target);
    void BeginFrame(Target* target, Size32 size, f32 scale, FrameBackground background);
    bool EndFrame(Windowing::FrameToken token = {});
    void CancelFrame();

    namespace Backend
    {
        void Initialize(SArena* permanentArena);
        void Drain();
        void Shutdown();
        bool Prepare(Target* target, Size32 size, FrameBackground background);
        bool Submit(Windowing::FrameToken token);
        void Discard();
    }

    Image::Pixels ReadTarget(Target* target, Rect32 region, SArena* arena);

    struct FrameTimings
    {
        f32 GpuMs = 0.0f;
        f32 WaitMs = 0.0f;
    };
    FrameTimings GetFrameTimings();
    f32 GetFrameScale();
    void SetGpuTimingEnabled(bool enabled);

    void InvalidateTextRenderingParameters();

    void PushSurfaceClip(Rect32 rect, Corners radii, bool snap);
    bool SetPixelSnapping(bool enabled);
}
