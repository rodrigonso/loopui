#pragma once
#include "loopui/platform/windowing/windowing_internal.h"

namespace Windowing::Internal
{
    struct SurfaceFrame
    {
        void* Surface = nullptr;
        Physical::Size Size = {};
        Color Background = {};
        FrameToken Token = {};
    };

    ResizeSync CheckResizeSync(Handle window, const SurfaceFrame& frame);
    void RetryBackdrop(u32 token);
    void PresentSurface(Handle window, SurfaceFrame frame, ResizeSync sync);
    void WaitForDisplayPacing(f32 estimatedWorkMs);
    void NoteFrameCommitted();
    void SheetBegan();
    void SheetEnded();
}
