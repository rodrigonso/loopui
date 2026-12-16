#pragma once
#include "loopui/core/types/basictypes.h"

u32 SAtomicLoad(const u32* value);
void SAtomicStore(u32* value, u32 desired);
u32 SAtomicExchange(u32* value, u32 desired);
bool SAtomicCompareExchange(u32* value, u32 expected, u32 desired);
u32 SAtomicFetchAdd(u32* value, u32 addend);

struct SLock
{
    u32 Opaque = 0;
};

void SLockAcquire(SLock* lock);
void SLockRelease(SLock* lock);

struct SEvent
{
    u32 Opaque = 0;
};

void SEventSignal(SEvent* event);
void SEventWait(SEvent* event);
bool SEventWaitFor(SEvent* event, u32 timeoutMs);

u64 SCurrentThreadId();
u64 SCurrentProcessId();

struct SThread
{
    u64 Opaque[2] = {};
};

void SThreadStart(SThread* thread, void (*main)(void* user), void* user);
void SThreadJoin(SThread* thread);
void SThreadSleep(u32 milliseconds);
