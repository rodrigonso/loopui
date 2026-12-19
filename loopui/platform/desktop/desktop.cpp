#include "loopui/pch_platform.h"
#include "loopui/platform/desktop/desktop_internal.h"

namespace Desktop::Internal
{
    SChar* AllocatePath(SArena* arena, size_t length)
    {
        if (!length || length >= (arena->Reserved - arena->Used) / sizeof(SChar)) return nullptr;
        auto* path = SArena_PushArrayRaw<SChar>(arena, length + 1);
        path[length] = 0;
        return path;
    }

    void Release(Request* r)
    {
        SLockAcquire(&r->Lock);
        const bool last = --r->References == 0;
        SLockRelease(&r->Lock);
        if (last) SArena_Release(r->Arena);
    }

    void Complete(Request* r, Status status, u32 error)
    {
        SLockAcquire(&r->Lock);
        r->Output.Outcome = status;
        r->Output.NativeError = error;
        SAtomicStore(&r->Done, 1);
        r->Events.Wake();
        SLockRelease(&r->Lock);
        Release(r);
    }
}
