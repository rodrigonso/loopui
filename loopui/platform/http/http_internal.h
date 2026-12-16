#pragma once
#include "loopui/platform/http/http.h"
#include "loopui/core/types/synchronization.h"

namespace EventQueue
{
    struct Queue;
}

namespace Http
{
    void Initialize(const SChar* appName);
    // Cancels every request and waits, at most a couple of seconds, until the platform can no
    // longer call back, then frees what HTTP holds. Responses that were waiting are dropped.
    void Shutdown();
    u32 InFlight(EventQueue::Queue* queue, bool includeHeld = true);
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

    struct Slot
    {
        Response Public;
        SArena* Arena;
        ParseFn ParseCallback;
        ResponseFn ResponseCallback;
        EventQueue::Queue* Completions;
        SChar* Url;
        void* RequestBody;
        u32 RequestBodyLength;
        u32 Index;

        bool Intercepted;
        Method RequestMethod;
        Header* ResponseHeaders;
        u32 ResponseHeaderCount;

        u32 CompletionClaimed;
        u32 EventPosted; // 0 = not posted, 1 = queued on EventQueue, 2 = completed or abandoned
        u32 Abandoned;
        u32 Parsing;
    };

    const SChar* MethodName(Method method);
    const SChar* ErrorName(Error error);
    void LogFailure(const Response& response, const SChar* url, const char* nativeDescription = nullptr);

    SLock* SystemLock();
    bool IsShuttingDown();
    Slot* Slots();
    Slot* FindSlotByIdLocked(RequestId requestId);

    SChar* CopyString(SArena* arena, const SChar* source, u32 length);
    SChar* CopySChar(SArena* arena, const SChar* source);
    Header* CopyHeaders(SArena* arena, const Header* headers, u32 count);

    void SetHttpStatusLocked(Slot* slot, u32 statusCode);
    bool ClaimCompletionLocked(Slot* slot, bool setError = false, Error error = Error::None, const SChar* domain = nullptr,
        i64 nativeCode = 0);
    void RunContinuation(RequestId requestId, const char* nativeErrorDescription = nullptr);
    void ReleaseSlot(Slot* slot);
    void ReleaseQueue(EventQueue::Queue* queue);

    struct Scripted
    {
        u32 StatusCode = 0;
        Http::Error Error = Http::Error::None;
        const Header* Headers = nullptr;
        u32 HeaderCount = 0;
        const void* Body = nullptr;
        u64 BodyLengthBytes = 0;
    };

    enum class Route : u8 { Live, Respond, Hold };

    // Lets the automation engine answer a context's requests. Both run on the context's frame thread.
    struct Interceptor
    {
        void* User = nullptr;
        Route (*Intercept)(void* user, RequestId id, const Request& request, Scripted* response) = nullptr;
        void (*Completed)(void* user, const Response& response) = nullptr;
    };

    struct HeldRequest
    {
        RequestId Id;
        Method Verb;
        const SChar* Url;
    };
    u32 HeldRequests(EventQueue::Queue* queue, HeldRequest (&held)[c_maxRequestSlots]);
    void Bind(const Interceptor* interceptor);
    // Answers a held request.
    bool Deliver(RequestId id, const Scripted& response);
}

namespace Http::Backend
{
    struct CancelOp
    {
        void* Handle = nullptr;
        RequestId Id = InvalidRequestId;
        bool FinishNow = false;
    };

    struct DetachedNative
    {
        void* A = nullptr;
        void* B = nullptr;
    };

    void Initialize();
    bool ValidateUrl(const SChar* url);
    bool EnsureSession(const SChar* appName);
    void Start(Internal::Slot* slot, const Request& request);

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
