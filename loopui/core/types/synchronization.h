#pragma once
#include "loopui/core/types/basictypes.h"

// Portable synchronization primitives — no backend to implement. Blocking uses C++20 atomic
// waiting, with a condition variable only where a timeout is required, so waiters sleep rather
// than spin.
//
// Every type here is an aggregate meaning "unlocked"/"unsignaled" when zeroed, so it can live
// in the memset-zeroed arena structs used throughout the framework. That rules out the
// standard library's mutex and semaphore types, which are neither copyable nor movable —
// SArena embeds an SLock by value and is returned by value from SArena_Make().

// Sequentially consistent. These guard coarse flags and counters, not hot loops. Taking a
// `u32*` rather than wrapping the value keeps the enclosing structs POD.
u32 SAtomicLoad(const u32* value);
void SAtomicStore(u32* value, u32 desired);
u32 SAtomicExchange(u32* value, u32 desired);
bool SAtomicCompareExchange(u32* value, u32 expected, u32 desired); // true if it swapped
u32 SAtomicFetchAdd(u32* value, u32 addend);                        // returns the prior value

// Non-recursive, exclusive only.
struct SLock
{
    u32 Opaque = 0;
};

void SLockAcquire(SLock* lock);
void SLockRelease(SLock* lock);

// Auto-reset event: SEventWait consumes the signal, so a signal sent before the wait is not
// lost and one signal releases exactly one waiter. No handle, so nothing to create or destroy
// and creation cannot fail.
//
// Passed by pointer, never by value — a copy would give waiter and signaller separate state.
struct SEvent
{
    u32 Opaque = 0;
};

void SEventSignal(SEvent* event);
void SEventWait(SEvent* event);
bool SEventWaitFor(SEvent* event, u32 timeoutMs);

u64 SCurrentThreadId();
