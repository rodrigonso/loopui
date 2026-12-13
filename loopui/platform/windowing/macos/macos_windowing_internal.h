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

    ResizeSync CheckResizeSync(Handle window, Size32 renderedSize);
    void PresentSurface(Handle window, void* ioSurface, Size32 size, Color clearColor);
    bool PresentResizeSurface(Handle window, void* ioSurface, Size32 size, Color clearColor);
    void WaitForDisplayPacing(f32 estimatedWorkMs);
    void NoteFrameCommitted();
    void SheetBegan();
    void SheetEnded();
}
