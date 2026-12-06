#pragma once
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/windowing/windowing_internal.h"

namespace Renderer
{
    struct FramePixels
    {
        u32 Width = 0;
        u32 Height = 0;
        u32 Stride = 0;
        u8* Pixels = nullptr;
    };

    struct Target;

    void Initialize(SArena* permanentArena);
    void Shutdown();

    Target* CreateWindowTarget(Windowing::Handle window);
    Target* CreateTextureTarget();
    void DestroyTarget(Target* target);

    void WaitForTarget(Target* target);
    void BeginFrame(Target* target, Size32 size, f32 scale, Color clearColor);
    bool EndFrame();
    void CancelFrame();

    FramePixels ReadTarget(Target* target, Rect32 region, SArena* arena);

    struct FrameTimings
    {
        f32 GpuMs = 0.0f;
        f32 WaitMs = 0.0f;
    };
    FrameTimings GetFrameTimings();
    void SetGpuTimingEnabled(bool enabled);

    void InvalidateTextRenderingParameters();

    FontMetrics StrutMetrics(u16 fontSize);
    bool DrawImageIcon(Icons::Icon icon, Rect32 rect, Color color, u16 fontSize, TextAlign align);
    bool MeasureImageIcon(Icons::Icon icon, u16 fontSize, InlineMetrics* outMetrics);
}
