#pragma once
#include "loopui/platform/http/http.h"

// What both HTTP backends share: their limits and how a failure is logged.
namespace Http::Internal
{
    // A request's arena holds its copied request, its response body and whatever the parse
    // callback allocates, such as the body decoded to UTF-16 and parsed. Reserving is only
    // address space, committed as it's used, so it is generous: running out is fatal.
    inline constexpr size_t c_requestArenaReserveBytes = 4ull * 1024 * 1024 * 1024;

    inline constexpr size_t c_maxResponseBodyBytes = 32ull * 1024 * 1024;

    // The URL, headers and body a request copies; past this, Start returns InvalidRequestId.
    inline constexpr size_t c_maxRequestBytes = 32ull * 1024 * 1024;

    inline bool IsValidMethod(Method method)
    {
        return method == Method::Get || method == Method::Post || method == Method::Put || method == Method::Patch || method == Method::Delete;
    }

    inline const SChar* MethodName(Method method)
    {
        switch (method)
        {
        case Method::Get: return LOOPUI_S("GET");
        case Method::Post: return LOOPUI_S("POST");
        case Method::Put: return LOOPUI_S("PUT");
        case Method::Patch: return LOOPUI_S("PATCH");
        case Method::Delete: return LOOPUI_S("DELETE");
        }
        return LOOPUI_S("GET");
    }

    inline const SChar* ErrorName(Error error)
    {
        switch (error)
        {
        case Error::None: return LOOPUI_S("None");
        case Error::Transport: return LOOPUI_S("Transport");
        case Error::InvalidResponse: return LOOPUI_S("InvalidResponse");
        case Error::HttpStatus: return LOOPUI_S("HttpStatus");
        case Error::Cancelled: return LOOPUI_S("Cancelled");
        }
        return LOOPUI_S("Unknown");
    }

    // Logs a failed request by its URL up to the query or fragment, which often carry keys and
    // tokens, and never logs the body. A server's error status is the app's to judge, so it is
    // only Info; a request that got no usable answer is a warning.
    inline void LogFailure(const Response& response, const SChar* url, const char* nativeDescription = nullptr)
    {
        if (response.Error == Error::None || response.Error == Error::Cancelled) return;

        SChar shown[256] = {};
        u32 length = 0;
        for (const SChar* c = url ? url : LOOPUI_S("(unknown)"); *c && *c != u'?' && *c != u'#' && length + 1 < 256; c++) shown[length++] = *c;
        shown[length] = 0;

        if (response.Error == Error::HttpStatus)
        {
            Log::Info(LOOPUI_S("HTTP %u from %s"), response.StatusCode, shown);
            return;
        }

        if (response.Platform.Domain && response.Platform.Code != 0)
        {
            Log::Warn(LOOPUI_S("HTTP request to %s failed: %s (%s %lld%hs%hs)"), shown, ErrorName(response.Error), response.Platform.Domain,
                (long long)response.Platform.Code, nativeDescription ? ", " : "", nativeDescription ? nativeDescription : "");
            return;
        }
        Log::Warn(LOOPUI_S("HTTP request to %s failed: %s"), shown, ErrorName(response.Error));
    }
}
