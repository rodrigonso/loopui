#include "loopui/pch_core.h"
#include "loopui/core/types/synchronization.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>

#if defined(__APPLE__)
#include <pthread.h>
#include <unistd.h>
#elif defined(_WIN32)
extern "C" __declspec(dllimport) unsigned long __stdcall GetCurrentThreadId(void);
extern "C" __declspec(dllimport) unsigned long __stdcall GetCurrentProcessId(void);
#endif

static_assert(std::atomic_ref<u32>::is_always_lock_free, "u32 atomics must be lock-free");

u32 SAtomicLoad(const u32* value) { return std::atomic_ref<u32>(*const_cast<u32*>(value)).load(std::memory_order_seq_cst); }

void SAtomicStore(u32* value, u32 desired) { std::atomic_ref<u32>(*value).store(desired, std::memory_order_seq_cst); }

u32 SAtomicExchange(u32* value, u32 desired) { return std::atomic_ref<u32>(*value).exchange(desired, std::memory_order_seq_cst); }

bool SAtomicCompareExchange(u32* value, u32 expected, u32 desired)
{
    return std::atomic_ref<u32>(*value).compare_exchange_strong(expected, desired, std::memory_order_seq_cst, std::memory_order_seq_cst);
}

u32 SAtomicFetchAdd(u32* value, u32 addend) { return std::atomic_ref<u32>(*value).fetch_add(addend, std::memory_order_seq_cst); }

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
#if defined(__APPLE__)
    return (u64)(uintptr_t)pthread_self();
#elif defined(_WIN32)
    return (u64)GetCurrentThreadId();
#else
    thread_local u64 tls_id = 0;
    if (!tls_id) tls_id = (u64)std::hash<std::thread::id>{}(std::this_thread::get_id());
    return tls_id;
#endif
}

u64 SCurrentProcessId()
{
#if defined(_WIN32)
    return (u64)GetCurrentProcessId();
#else
    return (u64)getpid();
#endif
}

static_assert(sizeof(std::thread) <= sizeof(SThread) && alignof(std::thread) <= alignof(SThread), "SThread cannot hold a std::thread");

void SThreadStart(SThread* thread, void (*main)(void* user), void* user) { new (thread->Opaque) std::thread(main, user); }

void SThreadJoin(SThread* thread)
{
    auto* native = std::launder(reinterpret_cast<std::thread*>(thread->Opaque));
    native->join();
    native->~thread();
    *thread = {};
}

void SThreadSleep(u32 milliseconds) { std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds)); }
