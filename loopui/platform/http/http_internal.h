#pragma once
#include "loopui/platform/http/http.h"
#include "loopui/core/types/synchronization.h"

namespace Http::Internal
{
    inline constexpr u32 c_maxRequestSlots = 8;
    inline constexpr u32 c_timeoutMs = 15000;
    inline constexpr u32 c_drainTimeoutMs = 2000;

    inline constexpr size_t c_requestArenaReserveBytes = 4ull * 1024 * 1024 * 1024;

    inline constexpr size_t c_maxResponseBodyBytes = 32ull * 1024 * 1024;

    inline constexpr size_t c_maxRequestBytes = 32ull * 1024 * 1024;

    inline constexpr const SChar* c_credentialHeaders[] = { LOOPUI_S("Authorization"), LOOPUI_S("Cookie"), LOOPUI_S("Proxy-Authorization") };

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

    bool Shutdown();
}
