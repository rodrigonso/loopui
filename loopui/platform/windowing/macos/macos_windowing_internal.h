#pragma once
#include "loopui/platform/windowing/windowing_internal.h"

namespace Windowing::Internal
{
    enum class ResizeSyncState : u8
    {
        None,
        Stale,
        Matching,
    };

    // Borrowed CAMetalLayer pointer. The NSWindow's content hierarchy owns it for
    // the lifetime of the handle.
    void* GetMetalLayer(Handle window);

    ResizeSyncState GetResizeSyncState(Size32 renderedSize);
    bool PresentResizeDrawableOnMainTransaction(void* retainedDrawable, Size32 renderedSize);
    bool IsDisplayPacingActive();
    void WaitForDisplayPacing(f32 estimatedWorkMs);
    void NoteFrameCommitted();
}
