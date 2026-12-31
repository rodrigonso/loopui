#pragma once
#include "loopui/renderer/renderer.h"
#include "loopui/renderer/types_internal.h"
#include "loopui/platform/windowing/windowing_internal.h"

namespace Renderer
{
    struct Target;

    namespace Internal
    {
        void DrawScopedBackdrop(Shader shader, Physical::Rect rect, const ShaderContext& context, BackdropScope* scope);
        BackdropScope* PushBackdropScope(BackdropScope& scope);
        void PopBackdropScope(BackdropScope* previous);
        void TrimBackdropHistory(const BackdropFrame& frame, bool releaseAll = false);
        bool TracksOpaqueFills();
        void PushOpaqueFillScope(OpaqueFillRange& previous);
        void PopOpaqueFillScope(const OpaqueFillRange& previous);
        Physical::RectF CurrentClipBounds();
    }

    void Initialize(SArena* permanentArena);
    void Shutdown();

    Target* CreateTarget(Windowing::Handle window = {});
    void DestroyTarget(Target* target);

    void WaitForTarget(Target* target);
    void BeginFrame(Target* target, Physical::Size size, f32 scale, FrameBackground background);
    bool EndFrame(Windowing::FrameToken token = {});
    void CancelFrame();

    namespace Backend
    {
        void Initialize(SArena* permanentArena);
        void Drain();
        void Shutdown();
        bool Prepare(Target* target, Physical::Size size, FrameBackground background);
        bool Submit(Windowing::FrameToken token);
        void Discard();
    }

    Image::Pixels ReadTarget(Target* target, Physical::Rect region, SArena* arena);

    struct FrameTimings
    {
        f32 GpuMs = 0.0f;
        f32 WaitMs = 0.0f;
    };
    FrameTimings GetFrameTimings();
    f32 GetFrameScale();
    void SetGpuTimingEnabled(bool enabled);

    void InvalidateTextRenderingParameters();

    void PushSurfaceClip(Physical::Rect rect, Physical::Corners radii, bool snap);
    bool SetPixelSnapping(bool enabled);
}
