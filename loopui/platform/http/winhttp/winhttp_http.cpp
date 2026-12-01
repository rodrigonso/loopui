#include "loopui/pch_platform.h"

#include <winhttp.h>

#include "loopui/platform/http/http.h"
#include "loopui/platform/http/http_internal.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/runtime/runtime.h"

namespace Http
{
    namespace
    {
        constexpr u32 c_maxRequestSlots = 8;

        constexpr u64 c_maxResponseBodyBytes = Internal::c_maxResponseBodyBytes;

        struct WinHTTPDwordOption
        {
            DWORD Option;
            DWORD Value;
        };

        // A request fails once it goes 15 seconds without progress, at any stage: resolving,
        // connecting, sending, waiting for the answer or receiving it. This matches NSURLSession's one
        // idle timeout on macOS. A transfer that keeps making progress has no limit.
        constexpr WinHTTPDwordOption c_sessionOptions[] = {
            { WINHTTP_OPTION_MAX_CONNS_PER_1_0_SERVER, c_maxRequestSlots },
            { WINHTTP_OPTION_MAX_CONNS_PER_SERVER, c_maxRequestSlots },
            { WINHTTP_OPTION_SEND_TIMEOUT, 15000 },
            { WINHTTP_OPTION_RECEIVE_TIMEOUT, 15000 },
            { WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, 15000 },
            { WINHTTP_OPTION_CONNECT_TIMEOUT, 15000 },
            { WINHTTP_OPTION_RESOLVE_TIMEOUT, 15000 },
            { WINHTTP_OPTION_DECOMPRESSION, WINHTTP_DECOMPRESSION_FLAG_ALL },
            { WINHTTP_OPTION_IPV6_FAST_FALLBACK, TRUE },
        };

        // Windows credentials go only to intranet hosts, WinHTTP's own default; LOW would send them to
        // any server that asks, which could then capture the user's NTLM hash.
        constexpr WinHTTPDwordOption c_requestOptions[] = {
            { WINHTTP_OPTION_AUTOLOGON_POLICY, WINHTTP_AUTOLOGON_SECURITY_LEVEL_MEDIUM },
        };

        struct Entry
        {
            Response Public;
            SArena Arena;
            ParseFn ParseCallback;
            ResponseFn ResponseCallback;
            Runtime::EventQueue::Queue* Completions;

            HINTERNET ConnectionHandle;
            HINTERNET RequestHandle;
            u32 CallbackDepth;
            bool CloseRequested;
            bool RequestHandleClosed;

            volatile LONG CompletionPosted;
            bool EventQueued;
            bool Abandoned;
            bool Parsing;
            SChar* Url;
        };

        struct HTTPSystem
        {
            SArena Arena;
            HINTERNET Session;
            SChar UserAgent[128];
            Entry Entries[c_maxRequestSlots];
            u32 NextRequestId;
            u32 EntriesInUse;
            RTL_SRWLOCK Lock;
            CONDITION_VARIABLE ParseDone;
        };

        struct CrackedUrl
        {
            URL_COMPONENTS Components;
            bool Secure;
        };

        HTTPSystem* g_httpSystem = nullptr;

        // Outside the system's memory, which Shutdown frees once nothing can reach it: WinHTTP
        // handles not yet closed (each ends with a HANDLE_CLOSING callback) and continuations
        // submitted to the thread pool. What drops the last one touches only these.
        volatile LONG g_shuttingDown = 0;
        volatile LONG g_outstanding = 0;
        HANDLE g_drained = nullptr;

        bool IsShuttingDown() { return !g_httpSystem || ::InterlockedCompareExchange(&g_shuttingDown, 0, 0) != 0; }

        void HoldOutstanding() { ::InterlockedIncrement(&g_outstanding); }

        void DropOutstanding()
        {
            if (::InterlockedDecrement(&g_outstanding) == 0 && ::InterlockedCompareExchange(&g_shuttingDown, 0, 0) != 0)
            {
                ::SetEvent(g_drained);
            }
        }

        bool IsHeaderNameCharacter(SChar c)
        {
            return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'!' || c == u'#' || c == u'$'
                   || c == u'%' || c == u'&' || c == u'\'' || c == u'*' || c == u'+' || c == u'-' || c == u'.' || c == u'^' || c == u'_'
                   || c == u'`' || c == u'|' || c == u'~';
        }

        bool ValidateRequest(const Request& request)
        {
            if (!request.Url || request.Url[0] == u'\0') return false;
            if (!Internal::MethodName(request.Method)) return false;
            if (request.HeaderCount > 0 && !request.Headers) return false;
            if (request.BodyLengthBytes > 0 && !request.Body) return false;
            if (request.Method == Method::Get && request.BodyLengthBytes > 0) return false;
            if (request.PreallocateResponseBytes > c_maxResponseBodyBytes) return false;

            u64 requestBytes = ((u64)SStr_Length(request.Url) + 1) * sizeof(SChar) + request.BodyLengthBytes;
            for (u32 i = 0; i < request.HeaderCount; i++)
            {
                const Header& header = request.Headers[i];
                if (!header.Name || !header.Value || header.Name[0] == u'\0') return false;
                requestBytes += ((u64)SStr_Length(header.Name) + SStr_Length(header.Value) + 4) * sizeof(SChar);
            }
            if (requestBytes > Internal::c_maxRequestBytes) return false;

            for (u32 i = 0; i < request.HeaderCount; i++)
            {
                const Header& header = request.Headers[i];
                if (!header.Name || !header.Value || header.Name[0] == u'\0') return false;

                for (const SChar* p = header.Name; *p; p++)
                {
                    if (!IsHeaderNameCharacter(*p)) return false;
                }

                for (const SChar* p = header.Value; *p; p++)
                {
                    if (*p == u'\r' || *p == u'\n') return false;
                }
            }

            return true;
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

        SChar* CopyString(SArena* arena, const SChar* source, u32 length)
        {
            SChar* copy = (SChar*)SArena_Alloc(arena, ((size_t)length + 1) * sizeof(SChar), alignof(SChar));
            S_FAIL_IF(copy == nullptr);
            SStr_CopyCounted(copy, length + 1, source, length);
            return copy;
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
            SChar* path = (SChar*)SArena_Alloc(arena, ((size_t)totalLength + 1) * sizeof(SChar), alignof(SChar));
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

        SChar* BuildRequestHeaders(SArena* arena, const Header* headers, u32 headerCount, DWORD* outLength)
        {
            if (headerCount == 0)
            {
                *outLength = 0;
                return nullptr;
            }

            u64 totalLength = 0;
            for (u32 i = 0; i < headerCount; i++)
            {
                totalLength += SStr_Length(headers[i].Name);
                totalLength += 2;
                totalLength += SStr_Length(headers[i].Value);
                totalLength += 2;
            }
            S_FAIL_IF(totalLength > UINT32_MAX);

            SChar* block = (SChar*)SArena_Alloc(arena, ((size_t)totalLength + 1) * sizeof(SChar), alignof(SChar));
            S_FAIL_IF(block == nullptr);

            u32 offset = 0;
            for (u32 i = 0; i < headerCount; i++)
            {
                const u32 nameLength = SStr_Length(headers[i].Name);
                const u32 valueLength = SStr_Length(headers[i].Value);
                SStr_CopyRaw(block + offset, headers[i].Name, nameLength);
                offset += nameLength;
                block[offset++] = u':';
                block[offset++] = u' ';
                SStr_CopyRaw(block + offset, headers[i].Value, valueLength);
                offset += valueLength;
                block[offset++] = u'\r';
                block[offset++] = u'\n';
            }
            block[offset] = u'\0';
            *outLength = offset;
            return block;
        }

        Entry* FindEntryForId_LockHeld(RequestId requestId)
        {
            HTTPSystem* system = g_httpSystem;
            for (u32 i = 0; i < c_maxRequestSlots; i++)
            {
                if (system->Entries[i].Public.Id == requestId)
                {
                    return &system->Entries[i];
                }
            }
            return nullptr;
        }

        Entry* FindEntryForResponse_LockHeld(Response* response)
        {
            HTTPSystem* system = g_httpSystem;
            for (u32 i = 0; i < c_maxRequestSlots; i++)
            {
                Entry* entry = &system->Entries[i];
                if (entry->Public.Id != InvalidRequestId && &entry->Public == response)
                {
                    return entry;
                }
            }
            return nullptr;
        }

        Entry* FindEntryForRequestHandle_LockHeld(HINTERNET requestHandle)
        {
            HTTPSystem* system = g_httpSystem;
            for (u32 i = 0; i < c_maxRequestSlots; i++)
            {
                if (system->Entries[i].Public.Id != InvalidRequestId && system->Entries[i].RequestHandle == requestHandle)
                {
                    return &system->Entries[i];
                }
            }
            return nullptr;
        }

        Entry* AcquireEntryForCallback(RequestId requestId, HINTERNET requestHandle)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system) return nullptr;
            ::AcquireSRWLockExclusive(&system->Lock);
            Entry* entry = FindEntryForId_LockHeld(requestId);
            if (!entry || entry->RequestHandle != requestHandle || entry->RequestHandleClosed || entry->CloseRequested
                || entry->CompletionPosted != 0)
            {
                entry = nullptr;
            }
            else
            {
                entry->CallbackDepth++;
            }
            ::ReleaseSRWLockExclusive(&system->Lock);
            return entry;
        }

        Entry* AcquireEntry()
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || IsShuttingDown()) return nullptr;

            ::AcquireSRWLockExclusive(&system->Lock);
            if (system->EntriesInUse >= c_maxRequestSlots || ::InterlockedCompareExchange(&g_shuttingDown, 0, 0) != 0)
            {
                ::ReleaseSRWLockExclusive(&system->Lock);
                return nullptr;
            }

            for (u32 i = 0; i < c_maxRequestSlots; i++)
            {
                Entry* entry = &system->Entries[i];
                if (entry->Public.Id != InvalidRequestId) continue;

                SArena preservedArena = entry->Arena;
                ZeroMemory(entry, sizeof(*entry));
                entry->Arena = preservedArena;
                if (!entry->Arena.Base)
                {
                    entry->Arena = SArena_MakeWithReserve(Internal::c_requestArenaReserveBytes, "http request");
                }

                RequestId requestId = system->NextRequestId++;
                if (requestId == InvalidRequestId)
                {
                    requestId = system->NextRequestId++;
                }

                entry->Public.Id = requestId;
                entry->Public.Arena = &entry->Arena;
                system->EntriesInUse++;
                ::ReleaseSRWLockExclusive(&system->Lock);
                return entry;
            }

            ::ReleaseSRWLockExclusive(&system->Lock);
            return nullptr;
        }

        bool IsCompletionPosted(Entry* entry) { return ::InterlockedCompareExchange(&entry->CompletionPosted, 0, 0) != 0; }

        const char* WindowsErrorDescription(u32 code)
        {
            switch (code)
            {
            case 12001:
                return "Out of handles";
            case 12002:
                return "Timeout";
            case 12005:
                return "Invalid URL";
            case 12007:
                return "Name not resolved (DNS failure)";
            case 12009:
                return "Invalid option";
            case 12029:
                return "Cannot connect";
            case 12030:
                return "Connection aborted";
            case 12031:
                return "Connection reset";
            case 12032:
                return "Force retry";
            case 12037:
                return "Secure cert date invalid";
            case 12038:
                return "Secure cert CN invalid";
            case 12044:
                return "Client auth cert needed";
            case 12045:
                return "Invalid CA";
            case 12057:
                return "Secure channel error";
            case 12152:
                return "Invalid server response";
            case 12169:
                return "Invalid certificate";
            case 12175:
                return "Secure failure (TLS/SSL error)";
            default:
                return nullptr;
            }
        }

        void LogFailure(Entry* entry)
        {
            if (IsShuttingDown()) return;
            const u32 code = (u32)entry->Public.Platform.Code;
            Internal::LogFailure(entry->Public, entry->Url, code != 0 ? WindowsErrorDescription(code) : nullptr);
        }

        void Complete(void* data);
        void ReleaseEntry(Entry* entry);

        void CALLBACK WinHTTPContinuation(PTP_CALLBACK_INSTANCE, PVOID context)
        {
            Entry* entry = (Entry*)context;
            HTTPSystem* system = g_httpSystem;
            if (!system || IsShuttingDown())
            {
                DropOutstanding();
                return;
            }

            ParseFn parseCallback = nullptr;
            ::AcquireSRWLockExclusive(&system->Lock);
            if (!entry->Abandoned && !IsShuttingDown() && entry->ParseCallback)
            {
                parseCallback = entry->ParseCallback;
                entry->Parsing = true;
            }
            ::ReleaseSRWLockExclusive(&system->Lock);

            if (parseCallback)
            {
                parseCallback(&entry->Public);
            }

            ::AcquireSRWLockExclusive(&system->Lock);
            if (parseCallback)
            {
                entry->Parsing = false;
                ::WakeAllConditionVariable(&system->ParseDone);
            }
            const bool abandoned = entry->Abandoned;
            if (!abandoned && !IsShuttingDown())
            {
                Runtime::EventQueue::Call(entry->Completions, Complete, (void*)(uintptr_t)entry->Public.Id);
                entry->EventQueued = true;
            }
            ::ReleaseSRWLockExclusive(&system->Lock);
            if (abandoned) ReleaseEntry(entry);
            DropOutstanding();
        }

        void QueueClaimedCompletion(Entry* entry)
        {
            if (entry->Public.Error != Error::None)
            {
                LogFailure(entry);
            }
            if (IsShuttingDown()) return;

            HoldOutstanding();
            if (!::TrySubmitThreadpoolCallback(WinHTTPContinuation, entry, nullptr))
            {
                S_FAIL_IF(true);
            }
        }

        HINTERNET TakeRequestHandleForClose_LockHeld(Entry* entry)
        {
            if (!entry->RequestHandle || entry->RequestHandleClosed || entry->CallbackDepth != 0) return nullptr;
            entry->RequestHandleClosed = true;
            return entry->RequestHandle;
        }

        bool ClaimCompletion_LockHeld(Entry* entry, bool setError, Error error = Error::None, u32 nativeCode = 0)
        {
            if (entry->Public.Id == InvalidRequestId || entry->CompletionPosted != 0) return false;
            if (setError && entry->Public.Error != Error::Cancelled)
            {
                entry->Public.Error = error;
                entry->Public.Platform.Domain = nativeCode != 0 ? S("win32") : nullptr;
                entry->Public.Platform.Code = (i64)nativeCode;
            }
            ::InterlockedExchange(&entry->CompletionPosted, 1);
            // A read that ended in an error or a cancel leaves its write open; nothing more comes.
            if (SArena_IsWriting(&entry->Arena)) SArena_EndWrite(&entry->Arena, 0);
            return true;
        }

        bool ClaimCompletion(Entry* entry, bool setError, Error error = Error::None, u32 nativeCode = 0, bool deferQueue = false)
        {
            HTTPSystem* system = g_httpSystem;
            ::AcquireSRWLockExclusive(&system->Lock);
            const bool claimed = ClaimCompletion_LockHeld(entry, setError, error, nativeCode);
            ::ReleaseSRWLockExclusive(&system->Lock);

            if (claimed && !deferQueue)
            {
                QueueClaimedCompletion(entry);
            }
            return claimed;
        }

        void SetHttpStatus(Entry* entry, u32 statusCode)
        {
            HTTPSystem* system = g_httpSystem;
            ::AcquireSRWLockExclusive(&system->Lock);
            if (entry->Public.Id != InvalidRequestId && entry->CompletionPosted == 0)
            {
                entry->Public.StatusCode = statusCode;
                if (statusCode < 200 || statusCode >= 300)
                {
                    entry->Public.Error = Error::HttpStatus;
                }
            }
            ::ReleaseSRWLockExclusive(&system->Lock);
        }

        void ReleaseEntry(Entry* entry)
        {
            HTTPSystem* system = g_httpSystem;
            HINTERNET requestHandle = nullptr;
            HINTERNET connectionHandle = nullptr;

            ::AcquireSRWLockExclusive(&system->Lock);
            requestHandle = entry->RequestHandleClosed ? nullptr : entry->RequestHandle;
            connectionHandle = entry->ConnectionHandle;
            entry->Public.Id = InvalidRequestId;
            entry->RequestHandle = nullptr;
            entry->ConnectionHandle = nullptr;
            entry->CallbackDepth = 0;
            entry->CloseRequested = false;
            entry->RequestHandleClosed = true;
            SArena_ResetAndDecommit(&entry->Arena);
            if (system->EntriesInUse > 0) system->EntriesInUse--;
            ::ReleaseSRWLockExclusive(&system->Lock);

            if (requestHandle) ::WinHttpCloseHandle(requestHandle);
            if (connectionHandle) ::WinHttpCloseHandle(connectionHandle);
        }

        bool OnSendRequestComplete(Entry* entry, HINTERNET requestHandle)
        {
            if (IsCompletionPosted(entry)) return false;
            if (!::WinHttpReceiveResponse(requestHandle, nullptr))
            {
                return ClaimCompletion(entry, true, Error::Transport, ::GetLastError(), true);
            }
            return false;
        }

        bool OnHeadersAvailable(Entry* entry, HINTERNET requestHandle)
        {
            if (IsCompletionPosted(entry)) return false;

            DWORD statusCode = 0;
            DWORD size = sizeof(statusCode);
            if (!::WinHttpQueryHeaders(requestHandle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &size, WINHTTP_NO_HEADER_INDEX))
            {
                return ClaimCompletion(entry, true, Error::InvalidResponse, ::GetLastError(), true);
            }

            SetHttpStatus(entry, statusCode);
            if (IsCompletionPosted(entry)) return false;

            if (!::WinHttpQueryDataAvailable(requestHandle, nullptr))
            {
                return ClaimCompletion(entry, true, Error::Transport, ::GetLastError(), true);
            }
            return false;
        }

        bool OnDataAvailable(Entry* entry, HINTERNET requestHandle, const DWORD* availableBytes)
        {
            if (IsCompletionPosted(entry)) return false;
            if (!availableBytes)
            {
                return ClaimCompletion(entry, true, Error::InvalidResponse, 0, true);
            }

            const DWORD bytesAvailable = *availableBytes;
            if (bytesAvailable == 0)
            {
                return ClaimCompletion(entry, false, Error::None, 0, true);
            }

            const u64 bodyRoom = c_maxResponseBodyBytes - entry->Public.BodyLengthBytes;
            if (bytesAvailable > bodyRoom)
            {
                return ClaimCompletion(entry, true, Error::InvalidResponse, ERROR_FILE_TOO_LARGE, true);
            }

            const SArenaTail tail = SArena_BeginWrite(&entry->Arena, bytesAvailable);
            const u64 room = tail.Available < bodyRoom ? tail.Available : bodyRoom;
            const DWORD readBytes = room < 0xFFFFFFFFu ? (DWORD)room : 0xFFFFFFFFu;

            if (!::WinHttpReadData(requestHandle, tail.Data, readBytes, nullptr))
            {
                return ClaimCompletion(entry, true, Error::Transport, ::GetLastError(), true);
            }
            return false;
        }

        bool OnReadComplete(Entry* entry, HINTERNET requestHandle, u32 bytesRead)
        {
            if (IsCompletionPosted(entry)) return false;
            if (bytesRead == 0)
            {
                return ClaimCompletion(entry, false, Error::None, 0, true);
            }

            if (!entry->Public.Body)
            {
                entry->Public.Body = (u8*)entry->Arena.Base + entry->Arena.Used;
            }
            entry->Public.BodyLengthBytes += bytesRead;
            SArena_EndWrite(&entry->Arena, bytesRead);

            if (!::WinHttpQueryDataAvailable(requestHandle, nullptr))
            {
                return ClaimCompletion(entry, true, Error::Transport, ::GetLastError(), true);
            }
            return false;
        }

        bool OnRequestError(Entry* entry, const WINHTTP_ASYNC_RESULT* result)
        {
            const u32 nativeCode = result ? result->dwError : 0;
            return ClaimCompletion(entry, true, Error::Transport, nativeCode, true);
        }

        void OnHandleClosing(HINTERNET handle)
        {
            HTTPSystem* system = g_httpSystem;
            Entry* entryToComplete = nullptr;
            Entry* entryToRelease = nullptr;

            if (system && !IsShuttingDown())
            {
                ::AcquireSRWLockExclusive(&system->Lock);
                Entry* entry = FindEntryForRequestHandle_LockHeld(handle);
                if (entry)
                {
                    entry->RequestHandle = nullptr;
                    entry->RequestHandleClosed = true;
                    if ((entry->Abandoned || entry->CloseRequested || entry->Public.Error == Error::Cancelled)
                        && ClaimCompletion_LockHeld(entry, true, Error::Cancelled))
                    {
                        if (entry->Abandoned) entryToRelease = entry;
                        else entryToComplete = entry;
                    }
                }
                ::ReleaseSRWLockExclusive(&system->Lock);
            }

            if (entryToRelease) ReleaseEntry(entryToRelease);
            else if (entryToComplete) QueueClaimedCompletion(entryToComplete);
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

            const RequestId requestId = (RequestId)context;
            Entry* entry = AcquireEntryForCallback(requestId, requestHandle);
            if (!entry) return;

            bool claimedCompletion = false;
            switch (status)
            {
            case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
                claimedCompletion = OnSendRequestComplete(entry, requestHandle);
                break;
            case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
                claimedCompletion = OnHeadersAvailable(entry, requestHandle);
                break;
            case WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE:
                claimedCompletion = OnDataAvailable(entry, requestHandle, (const DWORD*)statusInformation);
                break;
            case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
                claimedCompletion = OnReadComplete(entry, requestHandle, statusInformationLength);
                break;
            case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
                claimedCompletion = OnRequestError(entry, (const WINHTTP_ASYNC_RESULT*)statusInformation);
                break;
            }

            HTTPSystem* system = g_httpSystem;
            ::AcquireSRWLockExclusive(&system->Lock);
            if (entry->CallbackDepth > 0) entry->CallbackDepth--;
            HINTERNET handleToClose = entry->CloseRequested ? TakeRequestHandleForClose_LockHeld(entry) : nullptr;
            ::ReleaseSRWLockExclusive(&system->Lock);

            if (handleToClose) ::WinHttpCloseHandle(handleToClose);
            if (claimedCompletion) QueueClaimedCompletion(entry);
        }
        bool EnsureSession()
        {
            if (IsShuttingDown()) return false;
            HTTPSystem* system = g_httpSystem;
            ::AcquireSRWLockExclusive(&system->Lock);
            if (!system->Session && !IsShuttingDown())
            {
                g_drained = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
                S_FAIL_IF(!g_drained);

                // The system's proxy settings, including PAC and WPAD, as macOS's NSURLSession follows them.
                HINTERNET session = ::WinHttpOpen(ToWide(system->UserAgent), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                    WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
                S_FAIL_IF(session == nullptr);

                for (u32 i = 0; i < ARRAYSIZE(c_sessionOptions); i++)
                {
                    S_FAIL_IF(!::WinHttpSetOption(session, c_sessionOptions[i].Option, (void*)&c_sessionOptions[i].Value,
                        sizeof(c_sessionOptions[i].Value)));
                }

                WINHTTP_STATUS_CALLBACK previous =
                    ::WinHttpSetStatusCallback(session, WinHTTPCallback, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0);
                S_FAIL_IF(previous == WINHTTP_INVALID_STATUS_CALLBACK);
                system->Session = session;
            }
            const bool ready = system->Session != nullptr && !IsShuttingDown();
            ::ReleaseSRWLockExclusive(&system->Lock);
            return ready;
        }
    }

    void Initialize(const SChar* appName)
    {
        S_FAIL_IF(g_httpSystem, S("HTTP is already initialized"));
        SArena arena = SArena_MakeSmall("http");
        HTTPSystem* system = SArena_PushAndZeroStruct(&arena, HTTPSystem);
        system->Arena = arena;
        system->NextRequestId = 1;
        ::InitializeConditionVariable(&system->ParseDone);
        SStr_Format(system->UserAgent, S("%s/1.0"), appName && appName[0] ? appName : S("LoopUI"));
        g_shuttingDown = 0;
        g_outstanding = 0;
        g_drained = nullptr;
        g_httpSystem = system;
    }

    RequestId Start(const Request& request)
    {
        CrackedUrl crackedUrl = {};
        if (!ValidateRequest(request) || !CrackUrl(request.Url, &crackedUrl))
        {
            return InvalidRequestId;
        }

        Runtime::EventQueue::Queue* completions = Runtime::EventQueue::Current();
        S_FAIL_IF(!completions, S("Requests are started from a context's frame thread"));
        if (!EnsureSession()) return InvalidRequestId;
        Entry* entry = AcquireEntry();
        if (!entry) return InvalidRequestId;
        const RequestId requestId = entry->Public.Id;

        entry->Completions = completions;
        entry->Public.UserData = request.UserData;
        entry->ParseCallback = request.ParseCallback;
        entry->ResponseCallback = request.ResponseCallback;
        entry->Url = CopyString(&entry->Arena, request.Url, SStr_Length(request.Url));

        SChar* host = CopyString(&entry->Arena, (const SChar*)crackedUrl.Components.lpszHostName, crackedUrl.Components.dwHostNameLength);
        SChar* path = BuildRequestPath(&entry->Arena, crackedUrl.Components);

        DWORD headerLength = 0;
        SChar* headers = BuildRequestHeaders(&entry->Arena, request.Headers, request.HeaderCount, &headerLength);

        void* requestBody = nullptr;
        if (request.BodyLengthBytes > 0)
        {
            requestBody = SArena_Alloc(&entry->Arena, request.BodyLengthBytes, alignof(byte));
            S_FAIL_IF(requestBody == nullptr);
            memcpy(requestBody, request.Body, request.BodyLengthBytes);
        }

        if (request.PreallocateResponseBytes > 0)
        {
            SArena_BeginWrite(&entry->Arena, request.PreallocateResponseBytes);
            SArena_EndWrite(&entry->Arena, 0);
        }

        HoldOutstanding();
        entry->ConnectionHandle = ::WinHttpConnect(g_httpSystem->Session, ToWide(host), crackedUrl.Components.nPort, 0);
        if (!entry->ConnectionHandle)
        {
            DropOutstanding();
            ClaimCompletion(entry, true, Error::Transport, ::GetLastError());
            return requestId;
        }

        const SChar* method = Internal::MethodName(request.Method);
        const DWORD requestFlags = crackedUrl.Secure ? WINHTTP_FLAG_SECURE : 0;
        HoldOutstanding();
        entry->RequestHandle = ::WinHttpOpenRequest(entry->ConnectionHandle, ToWide(method), ToWide(path), nullptr, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES, requestFlags);
        if (!entry->RequestHandle)
        {
            DropOutstanding();
            ClaimCompletion(entry, true, Error::Transport, ::GetLastError());
            return requestId;
        }

        for (u32 i = 0; i < ARRAYSIZE(c_requestOptions); i++)
        {
            if (!::WinHttpSetOption(entry->RequestHandle, c_requestOptions[i].Option, (void*)&c_requestOptions[i].Value,
                    sizeof(c_requestOptions[i].Value)))
            {
                ClaimCompletion(entry, true, Error::Transport, ::GetLastError());
                return requestId;
            }
        }

        const BOOL sent = ::WinHttpSendRequest(entry->RequestHandle, headers ? ToWide(headers) : WINHTTP_NO_ADDITIONAL_HEADERS,
            headerLength, requestBody, request.BodyLengthBytes, request.BodyLengthBytes, (DWORD_PTR)requestId);
        if (!sent)
        {
            ClaimCompletion(entry, true, Error::Transport, ::GetLastError());
        }

        return requestId;
    }

    void Cancel(RequestId requestId)
    {
        if (requestId == InvalidRequestId) return;

        HTTPSystem* system = g_httpSystem;
        if (!system) return;

        HINTERNET requestHandle = nullptr;
        Entry* claimNow = nullptr;
        ::AcquireSRWLockExclusive(&system->Lock);
        Entry* entry = FindEntryForId_LockHeld(requestId);
        if (entry && entry->CompletionPosted == 0)
        {
            entry->Public.Error = Error::Cancelled;
            entry->Public.Platform = {};
            entry->CloseRequested = true;
            requestHandle = TakeRequestHandleForClose_LockHeld(entry);
            // No request handle to produce HANDLE_CLOSING: complete cancellation directly.
            if (!requestHandle && !entry->RequestHandleClosed && !entry->RequestHandle) claimNow = entry;
        }
        ::ReleaseSRWLockExclusive(&system->Lock);

        if (requestHandle)
        {
            ::WinHttpCloseHandle(requestHandle);
        }
        else if (claimNow)
        {
            ClaimCompletion(claimNow, true, Error::Cancelled);
        }
    }

    const SChar* GetResponseHeader(Response* response, const SChar* name)
    {
        if (!response || !name || name[0] == u'\0') return nullptr;

        HTTPSystem* system = g_httpSystem;
        if (!system) return nullptr;

        HINTERNET requestHandle = nullptr;
        ::AcquireSRWLockShared(&system->Lock);
        Entry* entry = FindEntryForResponse_LockHeld(response);
        if (entry && !entry->RequestHandleClosed)
        {
            requestHandle = entry->RequestHandle;
        }
        ::ReleaseSRWLockShared(&system->Lock);
        if (!entry || !requestHandle) return nullptr;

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

            SChar* value = (SChar*)SArena_Alloc(response->Arena, byteCount, alignof(SChar));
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
                SChar* joined = (SChar*)SArena_Alloc(response->Arena, ((size_t)combinedLength + 2 + valueLength + 1) * sizeof(SChar), alignof(SChar));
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

    namespace
    {
        void Complete(void* data)
        {
            const RequestId requestId = (RequestId)(uintptr_t)data;
            HTTPSystem* system = g_httpSystem;
            if (!system) return;

            ::AcquireSRWLockShared(&system->Lock);
            Entry* entry = FindEntryForId_LockHeld(requestId);
            ::ReleaseSRWLockShared(&system->Lock);
            if (!entry || !IsCompletionPosted(entry)) return;

            if (entry->ResponseCallback)
            {
                entry->ResponseCallback(&entry->Public);
            }
            ReleaseEntry(entry);
        }
    }

    void Shutdown()
    {
        HTTPSystem* system = g_httpSystem;
        if (!system || ::InterlockedCompareExchange(&g_shuttingDown, 1, 0) != 0) return;

        // Closing a handle cancels what it is doing; its HANDLE_CLOSING callback comes last.
        HINTERNET handles[c_maxRequestSlots * 2] = {};
        u32 handleCount = 0;
        ::AcquireSRWLockExclusive(&system->Lock);
        HINTERNET session = system->Session;
        if (session)
        {
            for (Entry& entry : system->Entries)
            {
                if (entry.Public.Id == InvalidRequestId) continue;
                entry.CloseRequested = true;
                if (HINTERNET req = TakeRequestHandleForClose_LockHeld(&entry)) handles[handleCount++] = req;
                if (entry.ConnectionHandle)
                {
                    handles[handleCount++] = entry.ConnectionHandle;
                    entry.ConnectionHandle = nullptr;
                }
            }
        }
        ::ReleaseSRWLockExclusive(&system->Lock);

        if (session)
        {
            for (u32 i = 0; i < handleCount; i++) ::WinHttpCloseHandle(handles[i]);

            // Freeing the system before WinHTTP and the thread pool are done with it would crash in
            // their callbacks. If they never finish, its memory is left for the process's exit.
            constexpr DWORD c_drainTimeoutMs = 2000;
            if (::InterlockedCompareExchange(&g_outstanding, 0, 0) != 0 && ::WaitForSingleObject(g_drained, c_drainTimeoutMs) != WAIT_OBJECT_0)
            {
                Log::Warn(S("HTTP: requests were still running at shutdown; their memory is left in place"));
                return;
            }

            ::WinHttpSetStatusCallback(session, nullptr, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0);
            ::WinHttpCloseHandle(session);
            for (Entry& entry : system->Entries) SArena_Release(&entry.Arena);
            ::CloseHandle(g_drained);
            g_drained = nullptr;
        }

        g_httpSystem = nullptr;
        SArena arena = system->Arena;
        SArena_Release(&arena);
    }

    u32 InFlight(Runtime::EventQueue::Queue* queue)
    {
        HTTPSystem* system = g_httpSystem;
        if (!system) return 0;
        u32 count = 0;
        ::AcquireSRWLockShared(&system->Lock);
        for (const Entry& entry : system->Entries)
        {
            if (entry.Public.Id != InvalidRequestId && entry.Completions == queue) count++;
        }
        ::ReleaseSRWLockShared(&system->Lock);
        return count;
    }

    void Internal::ReleaseQueue(Runtime::EventQueue::Queue* queue)
    {
        HTTPSystem* system = g_httpSystem;
        if (!system || IsShuttingDown()) return;

        Entry* queued[c_maxRequestSlots] = {};
        HINTERNET handles[c_maxRequestSlots] = {};
        u32 queuedCount = 0, handleCount = 0;
        ::AcquireSRWLockExclusive(&system->Lock);
        for (Entry& entry : system->Entries)
        {
            if (entry.Public.Id == InvalidRequestId || entry.Completions != queue) continue;
            entry.Abandoned = true;
            if (entry.EventQueued) queued[queuedCount++] = &entry;
            else if (entry.CompletionPosted == 0)
            {
                entry.Public.Error = Error::Cancelled;
                entry.CloseRequested = true;
                if (HINTERNET req = TakeRequestHandleForClose_LockHeld(&entry)) handles[handleCount++] = req;
            }
        }
        ::ReleaseSRWLockExclusive(&system->Lock);

        for (u32 i = 0; i < handleCount; i++) ::WinHttpCloseHandle(handles[i]);
        for (u32 i = 0; i < queuedCount; i++) ReleaseEntry(queued[i]);

        ::AcquireSRWLockExclusive(&system->Lock);
        for (;;)
        {
            bool parsing = false;
            for (const Entry& entry : system->Entries)
            {
                if (entry.Public.Id != InvalidRequestId && entry.Completions == queue && entry.Parsing)
                {
                    parsing = true;
                    break;
                }
            }
            if (!parsing) break;
            ::SleepConditionVariableSRW(&system->ParseDone, &system->Lock, INFINITE, 0);
        }
        ::ReleaseSRWLockExclusive(&system->Lock);
    }
}
