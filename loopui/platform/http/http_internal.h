#pragma once
#include "loopui/platform/http/http.h"
#include "loopui/core/types/synchronization.h"

#include "loopui/platform/dispatch/dispatch_internal.h"

namespace Http
{
    void Initialize(const SChar* appName);
    // Cancels every request and waits, at most a couple of seconds, until the platform can no
    // longer call back, then frees what HTTP holds. Responses that were waiting are dropped.
    void Shutdown();
}

// Shared portable HTTP core (implemented in http.cpp) and the thin backend hooks implemented by
// winhttp_http.cpp and nsurlsession_http.mm.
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

    // Protected by SystemLock. A target can go away at any stage, including during parsing.
    enum class Stage : u8 { Pending, Claimed, Parsing, Queued, Finishing };

    struct Slot
    {
        Response Public;
        SArena* Arena;
        ParseFn ParseCallback;
        ResponseFn ResponseCallback;
        Dispatch::Target Completions;
        const SChar* Url;
        u32 Index;

        bool Native;
        Method RequestMethod;
        Header* ResponseHeaders;
        u32 ResponseHeaderCount;

        Stage State;
        bool Abandoned;

        bool Pending() const { return Public.Id && State == Stage::Pending; }
        bool AwaitingReply() const { return !Native && Pending() && !Abandoned; }
        const SChar* FindResponseHeader(const SChar* name) const;
    };

    const SChar* MethodName(Method method);
    const SChar* ErrorName(Error error);

    SLock* SystemLock();
    bool IsShuttingDown();
    Slot* Slots();
    Slot* FindSlotByIdLocked(RequestId requestId);

    void SetHttpStatusLocked(Slot* slot, u32 statusCode);
    bool ClaimCompletionLocked(Slot* slot, Error error = Error::None, const SChar* domain = nullptr, i64 nativeCode = 0);
    void RunContinuation(RequestId requestId, const char* nativeErrorDescription = nullptr);
    void ReleaseTarget(Dispatch::Target target);

    struct Reply
    {
        u32 StatusCode = 0;
        Http::Error Error = Http::Error::None;
        const Header* Headers = nullptr;
        u32 HeaderCount = 0;
        const void* Body = nullptr;
        u64 BodyLengthBytes = 0;
    };

    struct Transport
    {
        void* User = nullptr;
        // Return false to use the native transport, or true to deliver a reply now or later.
        bool (*Send)(void* user, RequestId id, const Request& request) = nullptr;
        void (*Completed)(void* user, const Response& response) = nullptr;
    };

    struct Activity
    {
        RequestId Id;
        Method Verb;
        const SChar* Url;
        bool AwaitingReply;
    };
    // On the frame thread. URLs are borrowed until the target next drains completions.
    u32 Snapshot(Dispatch::Target target, Activity (&requests)[c_maxRequestSlots]);
    void Bind(Dispatch::Target target, const Transport* transport);
    bool Deliver(RequestId id, const Reply& response);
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
