#include "loopui/pch_platform.h"
#include "loopui/runtime/context_internal.h"

EventQueue::Queue* EventQueue::Current()
{
    auto* context = Runtime::Current();
    return context ? context->Events : nullptr;
}

namespace Runtime
{
    static thread_local Context* g_current = nullptr;
    static SLock g_statusLock;
    static ShutdownStatus g_status = {};

    void NoteShutdown(const char* phase, u32 id)
    {
        SLockAcquire(&g_statusLock);
        g_status = { phase, id };
        SLockRelease(&g_statusLock);
    }

    ShutdownStatus ReadShutdownStatus()
    {
        SLockAcquire(&g_statusLock);
        const auto status = g_status;
        SLockRelease(&g_statusLock);
        return status;
    }

    Context* Current() { return g_current; }

    void Bind(Context* context)
    {
        if (context == g_current) return;
        g_current = context;
        FileSystem::Internal::Bind(context ? context->Hooks.Files : FileSystem::Internal::Hooks{});
    }

    void SetServices(Context& context, const Services& hooks)
    {
        context.Hooks = hooks;
        if (g_current == &context) FileSystem::Internal::Bind(hooks.Files);
    }
}
