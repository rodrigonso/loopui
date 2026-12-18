#include "loopui/pch_platform.h"

#include <winhttp.h>

#include "loopui/platform/http/http_internal.h"

namespace Http
{
    namespace
    {
        struct WinHTTPDwordOption
        {
            DWORD Option;
            DWORD Value;
        };

        // A request fails once it goes 15 seconds without progress, at any stage: resolving,
        // connecting, sending, waiting for the answer or receiving it. This matches NSURLSession's one
        // idle timeout on macOS. A transfer that keeps making progress has no limit.
        constexpr WinHTTPDwordOption c_sessionOptions[] = {
            { WINHTTP_OPTION_MAX_CONNS_PER_1_0_SERVER, Internal::c_maxRequestSlots },
            { WINHTTP_OPTION_MAX_CONNS_PER_SERVER, Internal::c_maxRequestSlots },
            { WINHTTP_OPTION_SEND_TIMEOUT, Internal::c_timeoutMs },
            { WINHTTP_OPTION_RECEIVE_TIMEOUT, Internal::c_timeoutMs },
            { WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, Internal::c_timeoutMs },
            { WINHTTP_OPTION_CONNECT_TIMEOUT, Internal::c_timeoutMs },
            { WINHTTP_OPTION_RESOLVE_TIMEOUT, Internal::c_timeoutMs },
            { WINHTTP_OPTION_DECOMPRESSION, WINHTTP_DECOMPRESSION_FLAG_ALL },
            { WINHTTP_OPTION_IPV6_FAST_FALLBACK, TRUE },
        };

        // Windows credentials go only to intranet hosts, WinHTTP's own default; LOW would send them to
        // any server that asks, which could then capture the user's NTLM hash.
        constexpr WinHTTPDwordOption c_requestOptions[] = {
            { WINHTTP_OPTION_AUTOLOGON_POLICY, WINHTTP_AUTOLOGON_SECURITY_LEVEL_MEDIUM },
        };

        struct NativeSlot
        {
            HINTERNET ConnectionHandle;
            HINTERNET RequestHandle;
            u32 CallbackDepth;
            bool CloseRequested;
            bool RequestHandleClosed;
        };

        struct CrackedUrl
        {
            URL_COMPONENTS Components;
            bool Secure;
        };

        HINTERNET g_session = nullptr;
        NativeSlot g_native[Internal::c_maxRequestSlots] = {};

        // WinHTTP handles not yet closed (each ends with a HANDLE_CLOSING callback) and continuations
        // submitted to the thread pool. What drops the last one touches only these.
        volatile LONG g_outstanding = 0;
        HANDLE g_drained = nullptr;

        void HoldOutstanding() { ::InterlockedIncrement(&g_outstanding); }

        void DropOutstanding()
        {
            if (::InterlockedDecrement(&g_outstanding) == 0 && Internal::IsShuttingDown() && g_drained)
            {
                ::SetEvent(g_drained);
            }
        }

        bool CrackUrl(const SChar* url, CrackedUrl* outUrl)
        {
            URL_COMPONENTS components = {};
            components.dwStructSize = sizeof(components);
            components.dwSchemeLength = (DWORD)-1;
            components.dwHostNameLength = (DWORD)-1;
            components.dwUserNameLength = (DWORD)-1;
            components.dwPasswordLength = (DWORD)-1;
            components.dwUrlPathLength = (DWORD)-1;
            components.dwExtraInfoLength = (DWORD)-1;

            if (!::WinHttpCrackUrl(ToWide(url), 0, 0, &components)) return false;

            const bool secure = components.nScheme == INTERNET_SCHEME_HTTPS;
            const bool supportedScheme = secure || components.nScheme == INTERNET_SCHEME_HTTP;

            if (!supportedScheme || !components.lpszHostName || components.dwHostNameLength == 0 || components.dwUserNameLength != 0
                || components.dwPasswordLength != 0)
            {
                return false;
            }

            outUrl->Components = components;
            outUrl->Secure = secure;
            return true;
        }

        SChar* BuildRequestPath(SArena* arena, const URL_COMPONENTS& components)
        {
            const u32 pathLength = components.dwUrlPathLength;
            u32 extraLength = components.dwExtraInfoLength;
            for (u32 i = 0; i < extraLength; i++)
            {
                if (components.lpszExtraInfo[i] == L'#')
                {
                    extraLength = i;
                    break;
                }
            }
            const u32 effectivePathLength = pathLength > 0 ? pathLength : 1;
            S_FAIL_IF(effectivePathLength > UINT32_MAX - extraLength);

            const u32 totalLength = effectivePathLength + extraLength;
            SChar* path = SArena_PushArrayRaw<SChar>(arena, (size_t)totalLength + 1);
            S_FAIL_IF(path == nullptr);

            u32 offset = 0;
            if (pathLength > 0)
            {
                SStr_CopyRaw(path, (const SChar*)components.lpszUrlPath, pathLength);
                offset = pathLength;
            }
            else
            {
                path[offset++] = u'/';
            }

            if (extraLength > 0)
            {
                SStr_CopyRaw(path + offset, (const SChar*)components.lpszExtraInfo, extraLength);
                offset += extraLength;
            }
            path[offset] = u'\0';
            return path;
        }

        SChar* BuildRequestHeaders(SArena* arena, const Internal::PreparedRequest& request)
        {
            if (!request.HeaderCount) return nullptr;
            SChar* block = SArena_PushArrayRaw<SChar>(arena, request.HeaderChars + 1);
            SChar* out = block;
            for (u32 i = 0; i < request.HeaderCount; i++)
            {
                const Header& header = request.Headers[i];
                for (const SChar* p = header.Name; *p; ++p) *out++ = *p;
                *out++ = u':';
                *out++ = u' ';
                for (const SChar* p = header.Value; *p; ++p) *out++ = *p;
                *out++ = u'\r';
                *out++ = u'\n';
            }
            *out = 0;
            return block;
        }

        const char* WindowsErrorDescription(u32 code)
        {
            switch (code)
            {
            case 12001: return "Out of handles";
            case 12002: return "Timeout";
            case 12005: return "Invalid URL";
            case 12007: return "Name not resolved (DNS failure)";
            case 12009: return "Invalid option";
            case 12029: return "Cannot connect";
            case 12030: return "Connection aborted";
            case 12031: return "Connection reset";
            case 12032: return "Force retry";
            case 12037: return "Secure cert date invalid";
            case 12038: return "Secure cert CN invalid";
            case 12044: return "Client auth cert needed";
            case 12045: return "Invalid CA";
            case 12057: return "Secure channel error";
            case 12152: return "Invalid server response";
            case 12169: return "Invalid certificate";
            case 12175: return "Secure failure (TLS/SSL error)";
            default: return nullptr;
            }
        }

        Internal::Slot* FindSlotForRequestHandleLocked(HINTERNET requestHandle)
        {
            Internal::Slot* slots = Internal::Slots();
            if (!slots) return nullptr;
            for (u32 i = 0; i < Internal::c_maxRequestSlots; i++)
            {
                if (slots[i].Public.Id != InvalidRequestId && g_native[i].RequestHandle == requestHandle)
                {
                    return &slots[i];
                }
            }
            return nullptr;
        }

        Internal::Slot* AcquireSlotForCallback(RequestId requestId, HINTERNET requestHandle)
        {
            SLock* lock = Internal::SystemLock();
            if (!lock) return nullptr;
            SLockAcquire(lock);
            Internal::Slot* slot = Internal::FindSlotByIdLocked(requestId);
            if (!slot)
            {
                SLockRelease(lock);
                return nullptr;
            }
            NativeSlot& native = g_native[slot->Index];
            if (native.RequestHandle != requestHandle || native.RequestHandleClosed || native.CloseRequested
                || !slot->Pending())
            {
                slot = nullptr;
            }
            else
            {
                native.CallbackDepth++;
            }
            SLockRelease(lock);
            return slot;
        }

        HINTERNET TakeRequestHandleForCloseLocked(NativeSlot* native)
        {
            if (!native->RequestHandle || native->RequestHandleClosed || native->CallbackDepth != 0) return nullptr;
            native->RequestHandleClosed = true;
            return native->RequestHandle;
        }

        void CALLBACK WinHTTPContinuation(PTP_CALLBACK_INSTANCE, PVOID context)
        {
            const RequestId requestId((u32)(uintptr_t)context);
            if (!Internal::IsShuttingDown())
            {
                u32 errorCode = 0;
                SLock* lock = Internal::SystemLock();
                SLockAcquire(lock);
                if (Internal::Slot* slot = Internal::FindSlotByIdLocked(requestId))
                {
                    errorCode = (u32)slot->Public.Platform.Code;
                }
                SLockRelease(lock);
                Internal::RunContinuation(requestId, errorCode != 0 ? WindowsErrorDescription(errorCode) : nullptr);
            }
            DropOutstanding();
        }

        void QueueContinuation(RequestId requestId)
        {
            if (Internal::IsShuttingDown()) return;
            HoldOutstanding();
            if (!::TrySubmitThreadpoolCallback(WinHTTPContinuation, (void*)(uintptr_t)requestId.Value, nullptr))
            {
                S_FAIL_IF(true);
            }
        }

        void ClaimCompletion(Internal::Slot* slot, Error error = Error::None, u32 nativeCode = 0)
        {
            SLock* lock = Internal::SystemLock();
            SLockAcquire(lock);
            const RequestId requestId = slot->Public.Id;
            const bool claimed = Internal::ClaimCompletionLocked(slot, error, S("win32"), nativeCode);
            const bool queue = claimed && !g_native[slot->Index].CallbackDepth;
            SLockRelease(lock);
            if (queue) QueueContinuation(requestId);
        }

        void OnSendRequestComplete(Internal::Slot* slot, HINTERNET requestHandle)
        {
            if (!::WinHttpReceiveResponse(requestHandle, nullptr))
                ClaimCompletion(slot, Error::Transport, ::GetLastError());
        }

        void OnHeadersAvailable(Internal::Slot* slot, HINTERNET requestHandle)
        {
            DWORD statusCode = 0;
            DWORD size = sizeof(statusCode);
            if (!::WinHttpQueryHeaders(requestHandle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &size, WINHTTP_NO_HEADER_INDEX))
            {
                return ClaimCompletion(slot, Error::InvalidResponse, ::GetLastError());
            }

            SLock* lock = Internal::SystemLock();
            SLockAcquire(lock);
            Internal::SetHttpStatusLocked(slot, statusCode);
            SLockRelease(lock);

            if (!::WinHttpQueryDataAvailable(requestHandle, nullptr))
                ClaimCompletion(slot, Error::Transport, ::GetLastError());
        }

        void OnDataAvailable(Internal::Slot* slot, HINTERNET requestHandle, const DWORD* availableBytes)
        {
            if (!availableBytes) return ClaimCompletion(slot, Error::InvalidResponse);

            const DWORD bytesAvailable = *availableBytes;
            if (!bytesAvailable) return ClaimCompletion(slot);

            const u64 bodyRoom = Internal::c_maxResponseBodyBytes - slot->Public.BodyLengthBytes;
            if (bytesAvailable > bodyRoom) return ClaimCompletion(slot, Error::InvalidResponse, ERROR_FILE_TOO_LARGE);

            const SArenaTail tail = SArena_BeginWrite(slot->Arena, bytesAvailable);
            const u64 room = tail.Available < bodyRoom ? tail.Available : bodyRoom;
            const DWORD readBytes = room < 0xFFFFFFFFu ? (DWORD)room : 0xFFFFFFFFu;

            if (!::WinHttpReadData(requestHandle, tail.Data, readBytes, nullptr))
                ClaimCompletion(slot, Error::Transport, ::GetLastError());
        }

        void OnReadComplete(Internal::Slot* slot, HINTERNET requestHandle, u32 bytesRead)
        {
            if (!bytesRead) return ClaimCompletion(slot);

            if (!slot->Public.Body)
            {
                slot->Public.Body = (u8*)slot->Arena->Base + slot->Arena->Used;
            }
            slot->Public.BodyLengthBytes += bytesRead;
            SArena_EndWrite(slot->Arena, bytesRead);

            if (!::WinHttpQueryDataAvailable(requestHandle, nullptr))
                ClaimCompletion(slot, Error::Transport, ::GetLastError());
        }

        void OnHandleClosing(HINTERNET handle)
        {
            RequestId requestIdToComplete = InvalidRequestId;

            if (!Internal::IsShuttingDown())
            {
                SLock* lock = Internal::SystemLock();
                SLockAcquire(lock);
                Internal::Slot* slot = FindSlotForRequestHandleLocked(handle);
                if (slot)
                {
                    NativeSlot& native = g_native[slot->Index];
                    native.RequestHandle = nullptr;
                    native.RequestHandleClosed = true;
                    if (native.CloseRequested && Internal::ClaimCompletionLocked(slot, Error::Cancelled))
                        requestIdToComplete = slot->Public.Id;
                }
                SLockRelease(lock);
            }

            if (requestIdToComplete) QueueContinuation(requestIdToComplete);
            DropOutstanding();
        }

        void CALLBACK WinHTTPCallback(HINTERNET requestHandle, DWORD_PTR context, DWORD status, LPVOID statusInformation,
            DWORD statusInformationLength)
        {
            // The last callback a connection or request handle gets; the session's own has been removed.
            if (status == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING)
            {
                OnHandleClosing(requestHandle);
                return;
            }

            const RequestId requestId((u32)context);
            Internal::Slot* slot = AcquireSlotForCallback(requestId, requestHandle);
            if (!slot) return;

            switch (status)
            {
            case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
                OnSendRequestComplete(slot, requestHandle);
                break;
            case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
                OnHeadersAvailable(slot, requestHandle);
                break;
            case WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE:
                OnDataAvailable(slot, requestHandle, (const DWORD*)statusInformation);
                break;
            case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
                OnReadComplete(slot, requestHandle, statusInformationLength);
                break;
            case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
            {
                const auto* result = (const WINHTTP_ASYNC_RESULT*)statusInformation;
                ClaimCompletion(slot, Error::Transport, result ? result->dwError : 0);
                break;
            }
            }

            SLock* lock = Internal::SystemLock();
            SLockAcquire(lock);
            NativeSlot& native = g_native[slot->Index];
            // A nested callback can finish the request. Only the last callback may hand the slot back.
            --native.CallbackDepth;
            const bool queue = !native.CallbackDepth && slot->State == Internal::Stage::Claimed;
            HINTERNET handleToClose = native.CloseRequested ? TakeRequestHandleForCloseLocked(&native) : nullptr;
            SLockRelease(lock);

            if (handleToClose) ::WinHttpCloseHandle(handleToClose);
            if (queue) QueueContinuation(requestId);
        }
    }

    namespace Backend
    {
        void Initialize()
        {
            g_session = nullptr;
            memset(g_native, 0, sizeof(g_native));
            g_outstanding = 0;
            g_drained = nullptr;
        }

        bool ValidateUrl(const SChar* url)
        {
            CrackedUrl cracked = {};
            return CrackUrl(url, &cracked);
        }

        void EnsureSessionLocked(const SChar* userAgent)
        {
            if (g_session) return;
            g_drained = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
            S_FAIL_IF(!g_drained);

            // The system's proxy settings, including PAC and WPAD, as macOS's NSURLSession follows them.
            g_session = ::WinHttpOpen(ToWide(userAgent), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
            S_FAIL_IF(!g_session);

            for (const auto& option : c_sessionOptions)
                S_FAIL_IF(!::WinHttpSetOption(g_session, option.Option, (void*)&option.Value, sizeof(option.Value)));
            const auto previous = ::WinHttpSetStatusCallback(g_session, WinHTTPCallback, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0);
            S_FAIL_IF(previous == WINHTTP_INVALID_STATUS_CALLBACK);
        }

        void Start(Internal::Slot* slot, const Internal::PreparedRequest& request)
        {
            NativeSlot& native = g_native[slot->Index];
            native = {};

            CrackedUrl crackedUrl = {};
            if (!CrackUrl(slot->Url, &crackedUrl))
            {
                ClaimCompletion(slot, Error::Transport, ERROR_WINHTTP_INVALID_URL);
                return;
            }

            const u32 hostLength = crackedUrl.Components.dwHostNameLength;
            SChar* host = SArena_PushArrayRaw<SChar>(slot->Arena, hostLength + 1);
            SStr_CopyCounted(host, hostLength + 1, (const SChar*)crackedUrl.Components.lpszHostName, hostLength);
            SChar* path = BuildRequestPath(slot->Arena, crackedUrl.Components);
            SChar* headers = BuildRequestHeaders(slot->Arena, request);
            byte* body = request.BodyLengthBytes ? SArena_PushCopy(slot->Arena, (const byte*)request.Body, request.BodyLengthBytes) : nullptr;
            request.ReserveResponse(slot->Arena);

            HoldOutstanding();
            native.ConnectionHandle = ::WinHttpConnect(g_session, ToWide(host), crackedUrl.Components.nPort, 0);
            if (!native.ConnectionHandle)
            {
                const DWORD error = ::GetLastError();
                DropOutstanding();
                ClaimCompletion(slot, Error::Transport, error);
                return;
            }

            const DWORD requestFlags = crackedUrl.Secure ? WINHTTP_FLAG_SECURE : 0;
            HoldOutstanding();
            native.RequestHandle = ::WinHttpOpenRequest(native.ConnectionHandle, ToWide(request.Verb), ToWide(path), nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, requestFlags);
            if (!native.RequestHandle)
            {
                const DWORD error = ::GetLastError();
                DropOutstanding();
                ClaimCompletion(slot, Error::Transport, error);
                return;
            }

            for (const auto& option : c_requestOptions)
            {
                if (!::WinHttpSetOption(native.RequestHandle, option.Option, (void*)&option.Value, sizeof(option.Value)))
                    return ClaimCompletion(slot, Error::Transport, ::GetLastError());
            }

            const BOOL sent = ::WinHttpSendRequest(native.RequestHandle, headers ? ToWide(headers) : WINHTTP_NO_ADDITIONAL_HEADERS,
                request.HeaderChars, body, request.BodyLengthBytes, request.BodyLengthBytes, (DWORD_PTR)slot->Public.Id.Value);
            if (!sent) ClaimCompletion(slot, Error::Transport, ::GetLastError());
        }

        CancelOp PrepareCancelLocked(Internal::Slot* slot)
        {
            CancelOp op = {};
            NativeSlot& native = g_native[slot->Index];
            native.CloseRequested = true;

            if (HINTERNET requestHandle = TakeRequestHandleForCloseLocked(&native))
            {
                op.Handle = requestHandle;
            }
            else if (!native.RequestHandleClosed && !native.RequestHandle)
            {
                // No request handle to produce HANDLE_CLOSING: complete cancellation directly.
                Internal::ClaimCompletionLocked(slot);
                op.Id = slot->Public.Id;
            }
            return op;
        }

        void FinishCancel(CancelOp op)
        {
            if (op.Handle) ::WinHttpCloseHandle((HINTERNET)op.Handle);
            if (op.Id) QueueContinuation(op.Id);
        }

        DetachedNative DetachSlotLocked(u32 slotIndex)
        {
            NativeSlot& native = g_native[slotIndex];
            DetachedNative detached = {
                native.RequestHandleClosed ? nullptr : native.RequestHandle,
                native.ConnectionHandle,
            };
            native = {};
            native.RequestHandleClosed = true;
            return detached;
        }

        void DestroyDetached(DetachedNative detached)
        {
            if (detached.A) ::WinHttpCloseHandle((HINTERNET)detached.A);
            if (detached.B) ::WinHttpCloseHandle((HINTERNET)detached.B);
        }

        const SChar* GetResponseHeader(Internal::Slot* slot, const SChar* name)
        {
            HINTERNET requestHandle = nullptr;
            SLock* lock = Internal::SystemLock();
            SLockAcquire(lock);
            NativeSlot& native = g_native[slot->Index];
            if (slot->Public.Id != InvalidRequestId && !native.RequestHandleClosed)
            {
                requestHandle = native.RequestHandle;
            }
            SLockRelease(lock);
            if (!requestHandle) return nullptr;

            // A header the server sent more than once comes back as its values joined with ", ", the
            // combination RFC 9110 defines and the one Foundation makes on macOS.
            SChar* combined = nullptr;
            u32 combinedLength = 0;
            for (DWORD index = 0;;)
            {
                DWORD byteCount = 0;
                DWORD queryIndex = index;
                ::WinHttpQueryHeaders(requestHandle, WINHTTP_QUERY_CUSTOM, ToWide(name), WINHTTP_NO_OUTPUT_BUFFER, &byteCount, &queryIndex);
                if (::GetLastError() != ERROR_INSUFFICIENT_BUFFER || byteCount < sizeof(SChar)) break;

                SChar* value = (SChar*)SArena_AllocRaw(slot->Public.Arena, byteCount, alignof(SChar));
                queryIndex = index;
                if (!::WinHttpQueryHeaders(requestHandle, WINHTTP_QUERY_CUSTOM, ToWide(name), value, &byteCount, &queryIndex)) break;
                const u32 valueLength = byteCount / sizeof(SChar);

                if (!combined)
                {
                    combined = value;
                    combinedLength = valueLength;
                }
                else
                {
                    SChar* joined = SArena_PushArrayRaw<SChar>(slot->Public.Arena, (size_t)combinedLength + 2 + valueLength + 1);
                    SStr_CopyRaw(joined, combined, combinedLength);
                    joined[combinedLength] = u',';
                    joined[combinedLength + 1] = u' ';
                    SStr_CopyRaw(joined + combinedLength + 2, value, valueLength);
                    combinedLength += 2 + valueLength;
                    joined[combinedLength] = 0;
                    combined = joined;
                }
                if (queryIndex <= index) break;
                index = queryIndex;
            }
            return combined;
        }

        bool Shutdown()
        {
            // Closing a handle cancels what it is doing; its HANDLE_CLOSING callback comes last.
            HINTERNET handles[Internal::c_maxRequestSlots * 2] = {};
            u32 handleCount = 0;

            SLock* lock = Internal::SystemLock();
            SLockAcquire(lock);
            HINTERNET session = g_session;
            if (session)
            {
                Internal::Slot* slots = Internal::Slots();
                for (u32 i = 0; i < Internal::c_maxRequestSlots; i++)
                {
                    if (slots[i].Public.Id == InvalidRequestId) continue;
                    NativeSlot& native = g_native[i];
                    native.CloseRequested = true;
                    if (HINTERNET req = TakeRequestHandleForCloseLocked(&native)) handles[handleCount++] = req;
                    if (native.ConnectionHandle)
                    {
                        handles[handleCount++] = native.ConnectionHandle;
                        native.ConnectionHandle = nullptr;
                    }
                }
            }
            SLockRelease(lock);

            if (!session) return true;

            for (u32 i = 0; i < handleCount; i++) ::WinHttpCloseHandle(handles[i]);

            // Freeing the system before WinHTTP and the thread pool are done with it would crash in
            // their callbacks. If they never finish, its memory is left for the process's exit.
            if (::InterlockedCompareExchange(&g_outstanding, 0, 0) != 0
                && ::WaitForSingleObject(g_drained, Internal::c_drainTimeoutMs) != WAIT_OBJECT_0)
            {
                return false;
            }

            ::WinHttpSetStatusCallback(session, nullptr, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0);
            ::WinHttpCloseHandle(session);
            g_session = nullptr;
            ::CloseHandle(g_drained);
            g_drained = nullptr;
            return true;
        }
    }
}
