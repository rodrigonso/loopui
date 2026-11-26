#include "loopui/pch.h"
#include "loopui/core/types/synchronization.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#if !defined(__clang__) && !defined(__GNUC__)
#error "LoopUI requires compiler-provided atomic builtins."
#endif

static_assert(__atomic_always_lock_free(sizeof(u32), nullptr), "u32 atomics must be lock-free");

u32 SAtomicLoad(const u32* value) { return __atomic_load_n(value, __ATOMIC_SEQ_CST); }

void SAtomicStore(u32* value, u32 desired) { __atomic_store_n(value, desired, __ATOMIC_SEQ_CST); }

u32 SAtomicExchange(u32* value, u32 desired) { return __atomic_exchange_n(value, desired, __ATOMIC_SEQ_CST); }

bool SAtomicCompareExchange(u32* value, u32 expected, u32 desired)
{
    return __atomic_compare_exchange_n(value, &expected, desired, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

u32 SAtomicFetchAdd(u32* value, u32 addend) { return __atomic_fetch_add(value, addend, __ATOMIC_SEQ_CST); }

namespace
{
    static_assert(std::atomic_ref<u32>::is_always_lock_free, "SLock and SEvent require lock-free u32 atomics");
    static_assert(alignof(SLock) >= std::atomic_ref<u32>::required_alignment, "SLock's state word is under-aligned for atomic_ref");
    static_assert(alignof(SEvent) >= std::atomic_ref<u32>::required_alignment, "SEvent's state word is under-aligned for atomic_ref");

    constexpr u32 c_unlocked = 0;
    constexpr u32 c_locked = 1;
    constexpr u32 c_lockedContended = 2;

    constexpr u32 c_unsignaled = 0;
    constexpr u32 c_signaled = 1;

    std::mutex g_timedEventMutex;
    std::condition_variable g_timedEventCondition;
    std::atomic<u32> g_timedWaiters{ 0 };

    bool ConsumeEventSignal(std::atomic_ref<u32>& state)
    {
        u32 expected = c_signaled;
        return state.compare_exchange_strong(expected, c_unsignaled, std::memory_order_seq_cst, std::memory_order_seq_cst);
    }
}

void SLockAcquire(SLock* lock)
{
    std::atomic_ref<u32> state(lock->Opaque);

    u32 expected = c_unlocked;
    if (state.compare_exchange_strong(expected, c_locked, std::memory_order_acquire, std::memory_order_relaxed))
    {
        return;
    }

    while (state.exchange(c_lockedContended, std::memory_order_acquire) != c_unlocked)
    {
        state.wait(c_lockedContended, std::memory_order_relaxed);
    }
}

void SLockRelease(SLock* lock)
{
    std::atomic_ref<u32> state(lock->Opaque);
    if (state.exchange(c_unlocked, std::memory_order_release) == c_lockedContended) state.notify_one();
}

void SEventSignal(SEvent* event)
{
    std::atomic_ref<u32> state(event->Opaque);
    state.store(c_signaled, std::memory_order_seq_cst);
    state.notify_one();
    if (g_timedWaiters.load(std::memory_order_seq_cst) != 0)
    {
        std::lock_guard lock(g_timedEventMutex);
        g_timedEventCondition.notify_all();
    }
}

void SEventWait(SEvent* event)
{
    std::atomic_ref<u32> state(event->Opaque);
    for (;;)
    {
        if (ConsumeEventSignal(state)) return;

        state.wait(c_unsignaled, std::memory_order_relaxed);
    }
}

bool SEventWaitFor(SEvent* event, u32 timeoutMs)
{
    std::atomic_ref<u32> state(event->Opaque);
    if (ConsumeEventSignal(state)) return true;

    std::unique_lock lock(g_timedEventMutex);
    g_timedWaiters.fetch_add(1, std::memory_order_seq_cst);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);

    bool signaled = false;
    for (;;)
    {
        if (ConsumeEventSignal(state))
        {
            signaled = true;
            break;
        }
        if (g_timedEventCondition.wait_until(lock, deadline) == std::cv_status::timeout)
        {
            signaled = ConsumeEventSignal(state);
            break;
        }
    }
    g_timedWaiters.fetch_sub(1, std::memory_order_relaxed);
    return signaled;
}

u64 SCurrentThreadId()
{
    thread_local u64 tls_id = 0;
    if (!tls_id) tls_id = (u64)std::hash<std::thread::id>{}(std::this_thread::get_id());
    return tls_id;
}
