#pragma once
#include "loopui/platform/windowing/windowing_internal.h"

namespace Windowing::Internal
{
    enum class ResizeSync : u8
    {
        None,
        Stale,
        Matching,
    };

    struct SurfaceFrame
    {
        void* Surface = nullptr;
        Size32 Size = {};
        Color Background = {};
        u32 BackdropToken = 0;
    };

    ResizeSync CheckResizeSync(Handle window, Size32 renderedSize);
    void RetryBackdrop(u32 token);
    void PresentSurface(Handle window, SurfaceFrame frame, ResizeSync sync);
    void WaitForDisplayPacing(f32 estimatedWorkMs);
    void NoteFrameCommitted();
    void SheetBegan();
    void SheetEnded();
}
