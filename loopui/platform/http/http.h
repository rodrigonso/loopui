#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sstring.h"

namespace Http
{
    struct RequestId
    {
        u32 Value = 0;

        constexpr RequestId() = default;
        constexpr explicit RequestId(u32 value) : Value(value) {}
        constexpr bool IsValid() const { return Value != 0; }
        constexpr explicit operator bool() const { return Value != 0; }
        constexpr bool operator==(RequestId other) const { return Value == other.Value; }
        constexpr bool operator!=(RequestId other) const { return Value != other.Value; }
    };
    static_assert(sizeof(RequestId) == 4);
    inline constexpr RequestId InvalidRequestId = {};

    struct Response;

    typedef void (*ParseFn)(Response* response);

    typedef void (*ResponseFn)(Response* response);

    enum class Method : u8
    {
        Get,
        Post,
        Put,
        Patch,
        Delete,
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
        u32 TotalCount;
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
        void* UserData = nullptr;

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
        void* UserData = nullptr;
    };

    RequestId Start(const Request& request);

    void Cancel(RequestId requestId);

    // Returns a response header's value, matching the name case-insensitively. A header the server sent
    // more than once comes back as its values joined with ", " (RFC 9110), the same on every platform;
    // Set-Cookie, whose values hold commas, can't be split back reliably.
    // The returned string belongs to response->Arena and is valid until ResponseFn returns.
    // Returns null when the header is absent or the response has no native headers.
    const SChar* GetResponseHeader(Response* response, const SChar* name);
}
