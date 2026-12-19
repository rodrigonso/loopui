#include "loopui/pch_platform.h"
#include "loopui/platform/tasks/dispatch_internal.h"
#include "loopui/core/types/synchronization.h"

namespace Tasks::Backend
{
    namespace
    {
        struct Win32Item
        {
            u32 Index;
            u32 Generation;
            void* Handle;
            bool IsTimer;
        };

        struct Win32Slot
        {
            Win32Item Timer;
            Win32Item Work;
        };

        FireFn g_fire = nullptr;
        Win32Slot* g_slots = nullptr;
        u32 g_maxEntries = 0;

        FILETIME RelativeFileTime(u32 delayMs)
        {
            LARGE_INTEGER li;
            li.QuadPart = -(LONGLONG)delayMs * 10000LL;
            FILETIME ft;
            ft.dwLowDateTime = li.LowPart;
            ft.dwHighDateTime = (DWORD)li.HighPart;
            return ft;
        }

        void CALLBACK TimerCallback(PTP_CALLBACK_INSTANCE, PVOID context, PTP_TIMER)
        {
            const Win32Item* item = (const Win32Item*)context;
            g_fire(item->Index, SAtomicLoad(&item->Generation));
        }

        void CALLBACK WorkCallback(PTP_CALLBACK_INSTANCE, PVOID context, PTP_WORK)
        {
            const Win32Item* item = (const Win32Item*)context;
            g_fire(item->Index, SAtomicLoad(&item->Generation));
        }
    }

    void Initialize(SArena* permanentArena, u32 maxEntries, FireFn fire)
    {
        g_fire = fire;
        g_slots = SArena_PushArray<Win32Slot>(permanentArena, maxEntries);
        g_maxEntries = maxEntries;
        for (u32 i = 0; i < maxEntries; i++)
        {
            g_slots[i].Timer.Index = i;
            g_slots[i].Timer.IsTimer = true;
            g_slots[i].Work.Index = i;
            g_slots[i].Work.IsTimer = false;
        }
    }

    void Shutdown()
    {
        if (!g_slots) return;
        for (u32 i = 0; i < g_maxEntries; i++)
        {
            if (PTP_TIMER timer = (PTP_TIMER)g_slots[i].Timer.Handle)
            {
                ::SetThreadpoolTimer(timer, nullptr, 0, 0);
                ::WaitForThreadpoolTimerCallbacks(timer, TRUE);
                ::CloseThreadpoolTimer(timer);
                g_slots[i].Timer.Handle = nullptr;
            }
            if (PTP_WORK work = (PTP_WORK)g_slots[i].Work.Handle)
            {
                ::WaitForThreadpoolWorkCallbacks(work, TRUE);
                ::CloseThreadpoolWork(work);
                g_slots[i].Work.Handle = nullptr;
            }
        }
        g_slots = nullptr;
        g_maxEntries = 0;
    }

    void* Schedule(u32 index, u32 generation, u32 delayMs)
    {
        if (!g_slots || index >= g_maxEntries) return nullptr;
        Win32Slot* slot = &g_slots[index];
        if (delayMs == 0)
        {
            if (!slot->Work.Handle)
            {
                slot->Work.Handle = ::CreateThreadpoolWork(WorkCallback, &slot->Work, nullptr);
                if (!slot->Work.Handle) return nullptr;
            }
            SAtomicStore(&slot->Work.Generation, generation);
            ::SubmitThreadpoolWork((PTP_WORK)slot->Work.Handle);
            return &slot->Work;
        }

        if (!slot->Timer.Handle)
        {
            slot->Timer.Handle = ::CreateThreadpoolTimer(TimerCallback, &slot->Timer, nullptr);
            if (!slot->Timer.Handle) return nullptr;
        }
        SAtomicStore(&slot->Timer.Generation, generation);
        FILETIME ft = RelativeFileTime(delayMs);
        ::SetThreadpoolTimer((PTP_TIMER)slot->Timer.Handle, &ft, 0, 0);
        return &slot->Timer;
    }

    void* Retain(void* native) { return native; }
    void Release(void*) {}

    void Disarm(void* native)
    {
        const Win32Item* item = (const Win32Item*)native;
        if (item && item->IsTimer && item->Handle)
        {
            ::SetThreadpoolTimer((PTP_TIMER)item->Handle, nullptr, 0, 0);
        }
    }

    void Wait(void* native)
    {
        const Win32Item* item = (const Win32Item*)native;
        if (!item || !item->Handle) return;
        if (item->IsTimer) ::WaitForThreadpoolTimerCallbacks((PTP_TIMER)item->Handle, TRUE);
        else ::WaitForThreadpoolWorkCallbacks((PTP_WORK)item->Handle, TRUE);
    }
}
