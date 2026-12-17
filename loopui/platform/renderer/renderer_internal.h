#pragma once
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/windowing/windowing_internal.h"

namespace Renderer
{
    struct Target;
    enum class AlphaMode : u8 { Opaque, Premultiplied };

    struct FrameBackground
    {
        Color Clear = {};
        AlphaMode Alpha = AlphaMode::Opaque;
    };

    namespace Internal
    {
        struct OpaqueFillRange
        {
            const OpaqueFillRange* Parent;
            u32 Start;
            u32 Count;
        };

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
