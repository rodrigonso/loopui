#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sstring.h"

// Asynchronous HTTP capability.
//
// Start copies the request data it needs and returns an id immediately. ParseFn runs on a
// worker thread to turn the raw response into app data, then ResponseFn runs in a frame of the
// runtime context that started the request, which is current when Start is called. LoopUI owns
// the Response and releases it after ResponseFn returns. A context that is destroyed drops its
// requests: neither callback runs for them again.
//
// A response body is at most 32 MB: a larger one completes with Error::InvalidResponse. Start
// refuses a request whose PreallocateResponseBytes is larger than that.

namespace Runtime::EventQueue
{
    struct Queue;
}

namespace Http
{
    using RequestId = u32;
    inline constexpr RequestId InvalidRequestId = 0;

    struct Response;

    // Worker thread: read Body, query response headers, and store app data in Parsed using Arena.
    typedef void (*ParseFn)(Response* response);

    // The starting context's frame: read Parsed and update app state.
    typedef void (*ResponseFn)(Response* response);

    enum class Method : u8
    {
        Get,
        Post,
    };

    enum class Error : u8
    {
        None,
        Transport,
        InvalidResponse,
        HttpStatus,
        Cancelled,
    };

    struct Header
    {
        const SChar* Name;
        const SChar* Value;
    };

    struct PlatformError
    {
        const SChar* Domain = nullptr;
        i64 Code = 0;
    };

    struct ParsedResult
    {
        void* Data;
        u32 DataLengthBytes;
        u32 ItemCount;
        u32 TotalCount; // Total results available (for pagination; 0 if unknown)
    };

    struct Response
    {
        RequestId Id = InvalidRequestId;
        Http::Error Error = Http::Error::None;
        u32 StatusCode = 0;
        PlatformError Platform = {};

        const u8* Body = nullptr;
        u64 BodyLengthBytes = 0;

        // Valid until ResponseFn returns. ParseFn may allocate app-owned response data here.
        SArena* Arena = nullptr;
        ParsedResult Parsed = {};

        bool Succeeded() const { return Error == Http::Error::None && StatusCode >= 200 && StatusCode < 300; }
    };

    struct Request
    {
        Http::Method Method = Http::Method::Get;
        const SChar* Url = nullptr;
        const Header* Headers = nullptr;
        u32 HeaderCount = 0;
        const void* Body = nullptr;
        u32 BodyLengthBytes = 0;
        u32 PreallocateResponseBytes = 0;
        ParseFn ParseCallback = nullptr;
        ResponseFn ResponseCallback = nullptr;
    };

    void Initialize(SArena* permanentArena, const SChar* appName);
    void Shutdown();

    // Returns InvalidRequestId when the request cannot be accepted, in which case no callback
    // fires. During normal runtime, every accepted request completes exactly once, including
    // cancellation and native setup failures. Shutdown suppresses outstanding callbacks.
    RequestId Start(const Request& request);

    // A no-op for an invalid, unknown, or already-completed id. Unless completion had already
    // begun, ResponseFn still fires in a frame with Error::Cancelled.
    void Cancel(RequestId requestId);

    // Returns the first matching response-header value using case-insensitive name matching.
    // The returned string belongs to response->Arena and is valid until ResponseFn returns.
    // Returns null when the header is absent or the response has no native headers.
    const SChar* GetResponseHeader(Response* response, const SChar* name);

    // Requests started from the context that owns queue whose ResponseFn has not run.
    u32 InFlight(Runtime::EventQueue::Queue* queue);

    namespace Internal
    {
        // For the runtime, as the context that owns queue is destroyed: cancels its requests and
        // drops their callbacks, so nothing touches the queue again.
        void ReleaseQueue(Runtime::EventQueue::Queue* queue);
    }
}
