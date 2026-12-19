#pragma once
#include "loopui/platform/http/http.h"
#include "loopui/core/types/synchronization.h"

namespace Http::Internal
{
    inline constexpr u32 c_maxRequestSlots = 8;
    inline constexpr u32 c_timeoutMs = 15000;
    inline constexpr u32 c_drainTimeoutMs = 2000;

    // A request's arena holds its copied request, its response body and whatever the parse
    // callback allocates, such as the body decoded to UTF-16 and parsed. Reserving is only
    // address space, committed as it's used, so it is generous: running out is fatal.
    inline constexpr size_t c_requestArenaReserveBytes = 4ull * 1024 * 1024 * 1024;

    inline constexpr size_t c_maxResponseBodyBytes = 32ull * 1024 * 1024;

    // The URL, headers and body a request copies; past this, Start returns InvalidRequestId.
    inline constexpr size_t c_maxRequestBytes = 32ull * 1024 * 1024;

    // Valid only during Start. Each native API retains or copies what it needs.
    struct PreparedRequest
    {
        const SChar* Verb;
        const Header* Headers;
        u32 HeaderCount;
        u32 HeaderChars;
        const void* Body;
        u32 BodyLengthBytes;
        u32 PreallocateResponseBytes;

        void ReserveResponse(SArena* arena) const;
    };

    struct Slot
    {
        Response Public;
        SArena* Arena;
        const SChar* Url;
        u32 Index;
        Header* ResponseHeaders;
        u32 ResponseHeaderCount;
        const char* ErrorDescription;
        bool Claimed;

        bool Pending() const { return Public.Id && !Claimed; }
        const SChar* FindResponseHeader(const SChar* name) const;
    };

    struct Session
    {
        SLock Lock;
        u32 ShuttingDown;
        Slot* Transfers[c_maxRequestSlots];
        void (*Continue)(RequestId id);
    };

    void SetSession(Session* session);
    SLock* SystemLock();
    bool IsShuttingDown();
    Slot* SlotAt(u32 index);
    Slot* FindSlotByIdLocked(RequestId requestId);

    void SetHttpStatusLocked(Slot* slot, u32 statusCode);
    bool ClaimCompletionLocked(Slot* slot, Error error = Error::None, const SChar* domain = nullptr, i64 nativeCode = 0);
    void RunContinuation(RequestId requestId);
}

namespace Http::Backend
{
    struct CancelOp
    {
        void* Handle = nullptr;
        RequestId Id = InvalidRequestId;
    };

    struct DetachedNative
    {
        void* A = nullptr;
        void* B = nullptr;
    };

    void Initialize();
    bool ValidateUrl(const SChar* url);
    void EnsureSessionLocked(const SChar* userAgent);
    void Start(Internal::Slot* slot, const Internal::PreparedRequest& request);
    void QueueContinuation(RequestId requestId);

    CancelOp PrepareCancelLocked(Internal::Slot* slot);
    void FinishCancel(CancelOp op);

    DetachedNative DetachSlotLocked(u32 slotIndex);
    void DestroyDetached(DetachedNative detached);

    const SChar* GetResponseHeader(Internal::Slot* slot, const SChar* name);

    // Cancels active native requests, waits up to c_drainTimeoutMs for callbacks to finish, and
    // destroys the native session. Returns false if callbacks failed to drain and system memory
    // must be left in place until process exit.
    bool Shutdown();
}
