#include "loopui/pch_platform.h"

#include "loopui/platform/http/http_internal.h"
#include "loopui/platform/event_queue/event_queue_internal.h"

namespace Http
{
    namespace
    {
        struct HTTPSystem
        {
            SArena* Arena;
            Internal::Slot Slots[Internal::c_maxRequestSlots];
            SChar AppName[128];
            u32 NextRequestId;
            u32 SlotsInUse;
            SLock Lock;
            SEvent ParseDone;
        };

        HTTPSystem* g_httpSystem = nullptr;
        u32 g_shuttingDown = 0;
        const Internal::Interceptor* g_interceptor = nullptr;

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
            if (request.PreallocateResponseBytes > Internal::c_maxResponseBodyBytes) return false;

            u64 requestBytes = ((u64)SStr_Length(request.Url) + 1) * sizeof(SChar) + request.BodyLengthBytes;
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

                const u64 headerBytes = ((u64)SStr_Length(header.Name) + SStr_Length(header.Value) + 4) * sizeof(SChar);
                if (headerBytes > Internal::c_maxRequestBytes - requestBytes) return false;
                requestBytes += headerBytes;
            }

            return true;
        }

        Internal::Slot* FindSlotByResponseLocked(Response* response)
        {
            HTTPSystem* system = g_httpSystem;
            for (u32 i = 0; i < Internal::c_maxRequestSlots; i++)
            {
                Internal::Slot* slot = &system->Slots[i];
                if (slot->Public.Id != InvalidRequestId && &slot->Public == response)
                {
                    return slot;
                }
            }
            return nullptr;
        }

        RequestId NextRequestIdLocked(HTTPSystem* system)
        {
            for (;;)
            {
                const u32 raw = system->NextRequestId++;
                if (system->NextRequestId == 0) system->NextRequestId = 1;
                const RequestId id(raw);
                if (id.IsValid() && !Internal::FindSlotByIdLocked(id)) return id;
            }
        }

        Internal::Slot* AcquireSlot()
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || Internal::IsShuttingDown()) return nullptr;

            SLockAcquire(&system->Lock);
            if (system->SlotsInUse >= Internal::c_maxRequestSlots || Internal::IsShuttingDown())
            {
                SLockRelease(&system->Lock);
                return nullptr;
            }

            for (u32 i = 0; i < Internal::c_maxRequestSlots; i++)
            {
                Internal::Slot* slot = &system->Slots[i];
                if (slot->Public.Id != InvalidRequestId) continue;

                SArena* preservedArena = slot->Arena;
                memset(slot, 0, sizeof(*slot));
                slot->Arena = preservedArena;
                slot->Index = i;
                if (!slot->Arena)
                {
                    slot->Arena = SArena_Create({ .Name = "http request",
                        .Reserve = Internal::c_requestArenaReserveBytes,
                        .Trim = SArenaTrim::Decommit });
                }

                slot->Public.Id = NextRequestIdLocked(system);
                slot->Public.Arena = slot->Arena;
                system->SlotsInUse++;
                SLockRelease(&system->Lock);
                return slot;
            }

            SLockRelease(&system->Lock);
            return nullptr;
        }

        void Complete(void* data)
        {
            const RequestId requestId((u32)(uintptr_t)data);
            HTTPSystem* system = g_httpSystem;
            if (!system) return;

            Internal::Slot* slot = nullptr;
            ResponseFn responseCallback = nullptr;
            bool invokeCallback = false;

            SLockAcquire(&system->Lock);
            slot = Internal::FindSlotByIdLocked(requestId);
            if (slot && slot->CompletionClaimed != 0 && slot->EventPosted == 1)
            {
                slot->EventPosted = 2;
                responseCallback = slot->ResponseCallback;
                invokeCallback = !Internal::IsShuttingDown();
            }
            else
            {
                slot = nullptr;
            }
            SLockRelease(&system->Lock);
            if (!slot) return;

            if (invokeCallback && g_interceptor && g_interceptor->Completed) g_interceptor->Completed(g_interceptor->User, slot->Public);
            if (invokeCallback && responseCallback)
            {
                responseCallback(&slot->Public);
            }

            Internal::ReleaseSlot(slot);
        }
    }

    namespace Internal
    {
        const SChar* MethodName(Method method)
        {
            switch (method)
            {
            case Method::Get: return LOOPUI_S("GET");
            case Method::Post: return LOOPUI_S("POST");
            case Method::Put: return LOOPUI_S("PUT");
            case Method::Patch: return LOOPUI_S("PATCH");
            case Method::Delete: return LOOPUI_S("DELETE");
            }
            return nullptr;
        }

        const SChar* ErrorName(Error error)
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
        void LogFailure(const Response& response, const SChar* url, const char* nativeDescription)
        {
            if (response.Error == Error::None || response.Error == Error::Cancelled) return;

            SChar shown[256] = {};
            u32 length = 0;
            for (const SChar* c = url ? url : LOOPUI_S("(unknown)"); *c && *c != u'?' && *c != u'#' && length + 1 < 256; c++)
                shown[length++] = *c;
            shown[length] = 0;

            if (response.Error == Error::HttpStatus)
            {
                Log::Info(LOOPUI_S("HTTP %u from %s"), response.StatusCode, shown);
                return;
            }

            if (response.Platform.Domain && response.Platform.Code != 0)
            {
                Log::Warn(LOOPUI_S("HTTP request to %s failed: %s (%s %lld%hs%hs)"), shown, ErrorName(response.Error),
                    response.Platform.Domain, (long long)response.Platform.Code, nativeDescription ? ", " : "",
                    nativeDescription ? nativeDescription : "");
                return;
            }
            Log::Warn(LOOPUI_S("HTTP request to %s failed: %s"), shown, ErrorName(response.Error));
        }

        SLock* SystemLock() { return g_httpSystem ? &g_httpSystem->Lock : nullptr; }

        bool IsShuttingDown() { return !g_httpSystem || SAtomicLoad(&g_shuttingDown) != 0; }

        Slot* Slots() { return g_httpSystem ? g_httpSystem->Slots : nullptr; }

        Slot* FindSlotByIdLocked(RequestId requestId)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || !requestId.IsValid()) return nullptr;
            for (u32 i = 0; i < c_maxRequestSlots; i++)
            {
                if (system->Slots[i].Public.Id == requestId) return &system->Slots[i];
            }
            return nullptr;
        }

        SChar* CopyString(SArena* arena, const SChar* source, u32 length)
        {
            SChar* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
            S_FAIL_IF(copy == nullptr);
            SStr_CopyCounted(copy, length + 1, source, length);
            return copy;
        }

        SChar* CopySChar(SArena* arena, const SChar* source)
        {
            const u32 length = SStr_Length(source);
            S_FAIL_IF(length == UINT32_MAX);
            return CopyString(arena, source, length);
        }

        void SetHttpStatusLocked(Slot* slot, u32 statusCode)
        {
            if (slot->Public.Id != InvalidRequestId && slot->CompletionClaimed == 0)
            {
                slot->Public.StatusCode = statusCode;
                if (statusCode < 200 || statusCode >= 300)
                {
                    slot->Public.Error = Error::HttpStatus;
                }
            }
        }

        bool ClaimCompletionLocked(Slot* slot, bool setError, Error error, const SChar* domain, i64 nativeCode)
        {
            if (slot->Public.Id == InvalidRequestId || slot->CompletionClaimed != 0) return false;
            if (setError && slot->Public.Error != Error::Cancelled)
            {
                slot->Public.Error = error;
                slot->Public.Platform.Domain = nativeCode != 0 ? domain : nullptr;
                slot->Public.Platform.Code = nativeCode;
            }
            slot->CompletionClaimed = 1;
            // A read that ended in an error or a cancel leaves its write open; nothing more comes.
            if (SArena_IsWriting(slot->Arena)) SArena_EndWrite(slot->Arena, 0);
            return true;
        }

        void RunContinuation(RequestId requestId, const char* nativeErrorDescription)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || IsShuttingDown()) return;

            ParseFn parseCallback = nullptr;
            Slot* slot = nullptr;
            bool logFailure = false;

            SLockAcquire(&system->Lock);
            slot = FindSlotByIdLocked(requestId);
            if (slot && slot->CompletionClaimed != 0 && slot->EventPosted == 0 && slot->Abandoned == 0)
            {
                logFailure = slot->Public.Error != Error::None;
                parseCallback = slot->ParseCallback;
                if (parseCallback) slot->Parsing = 1;
            }
            SLockRelease(&system->Lock);
            if (!slot || IsShuttingDown()) return;

            if (logFailure) LogFailure(slot->Public, slot->Url, nativeErrorDescription);

            if (parseCallback)
            {
                parseCallback(&slot->Public);
                SLockAcquire(&system->Lock);
                slot = FindSlotByIdLocked(requestId);
                if (slot) slot->Parsing = 0;
                SLockRelease(&system->Lock);
                SEventSignal(&system->ParseDone);
            }
            if (IsShuttingDown()) return;

            bool release = false;
            SLockAcquire(&system->Lock);
            slot = FindSlotByIdLocked(requestId);
            if (slot && slot->CompletionClaimed != 0 && slot->EventPosted == 0 && !IsShuttingDown())
            {
                if (slot->Abandoned != 0) release = true;
                else
                {
                    slot->EventPosted = 1;
                    EventQueue::Call(slot->Completions, Complete, (void*)(uintptr_t)requestId.Value);
                }
            }
            SLockRelease(&system->Lock);

            if (release) ReleaseSlot(slot);
        }

        void ReleaseSlot(Slot* slot)
        {
            HTTPSystem* system = g_httpSystem;
            SLockAcquire(&system->Lock);
            const Backend::DetachedNative detached = Backend::DetachSlotLocked(slot->Index);
            slot->Public.Id = InvalidRequestId;
            SArena_Reset(slot->Arena);
            if (system->SlotsInUse > 0) system->SlotsInUse--;
            SLockRelease(&system->Lock);

            Backend::DestroyDetached(detached);
        }

        void Bind(const Interceptor* interceptor) { g_interceptor = interceptor; }

        Header* CopyHeaders(SArena* arena, const Header* headers, u32 count)
        {
            Header* copies = count ? SArena_PushArrayRaw<Header>(arena, count) : nullptr;
            for (u32 i = 0; i < count; i++) copies[i] = { CopySChar(arena, headers[i].Name), CopySChar(arena, headers[i].Value) };
            return copies;
        }

        bool Deliver(RequestId id, const Scripted& response)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || IsShuttingDown() || response.BodyLengthBytes > c_maxResponseBodyBytes) return false;
            SLockAcquire(&system->Lock);
            Slot* slot = FindSlotByIdLocked(id);
            const bool held = slot && slot->Intercepted && slot->CompletionClaimed == 0;
            if (held)
            {
                if (response.BodyLengthBytes)
                {
                    void* body = SArena_AllocRaw(slot->Arena, (size_t)response.BodyLengthBytes, alignof(u8));
                    memcpy(body, response.Body, (size_t)response.BodyLengthBytes);
                    slot->Public.Body = (const u8*)body;
                    slot->Public.BodyLengthBytes = response.BodyLengthBytes;
                }
                slot->ResponseHeaders = CopyHeaders(slot->Arena, response.Headers, response.HeaderCount);
                slot->ResponseHeaderCount = response.HeaderCount;
                if (response.Error != Error::None) ClaimCompletionLocked(slot, true, response.Error);
                else
                {
                    SetHttpStatusLocked(slot, response.StatusCode);
                    ClaimCompletionLocked(slot);
                }
            }
            SLockRelease(&system->Lock);
            if (held) RunContinuation(id);
            return held;
        }

        bool Resume(RequestId id)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || IsShuttingDown()) return false;
            SLockAcquire(&system->Lock);
            Slot* slot = FindSlotByIdLocked(id);
            const bool held = slot && slot->Intercepted && slot->CompletionClaimed == 0;
            SLockRelease(&system->Lock);
            if (!held) return false;
            if (!Backend::EnsureSession(system->AppName)) return Deliver(id, { .Error = Error::Transport });

            Request request = {};
            request.Method = slot->RequestMethod;
            request.Url = slot->Url;
            request.Headers = slot->RequestHeaders;
            request.HeaderCount = slot->RequestHeaderCount;
            request.Body = slot->RequestBody;
            request.BodyLengthBytes = slot->RequestBodyLength;
            request.PreallocateResponseBytes = slot->PreallocateResponseBytes;
            request.ParseCallback = slot->ParseCallback;
            request.ResponseCallback = slot->ResponseCallback;
            request.UserData = slot->Public.UserData;
            SLockAcquire(&system->Lock);
            slot->Intercepted = 0;
            SLockRelease(&system->Lock);
            Backend::Start(slot, request);
            return true;
        }

        void ReleaseQueue(EventQueue::Queue* queue)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || IsShuttingDown()) return;

            Slot* queued[c_maxRequestSlots] = {};
            Backend::CancelOp cancels[c_maxRequestSlots] = {};
            u32 queuedCount = 0;
            u32 cancelCount = 0;

            SLockAcquire(&system->Lock);
            for (Slot& slot : system->Slots)
            {
                if (slot.Public.Id == InvalidRequestId || slot.Completions != queue) continue;
                slot.Abandoned = 1;
                if (slot.EventPosted == 1)
                {
                    slot.EventPosted = 2;
                    queued[queuedCount++] = &slot;
                }
                else if (slot.CompletionClaimed == 0 && slot.Intercepted)
                {
                    slot.CompletionClaimed = 1;
                    slot.EventPosted = 2;
                    queued[queuedCount++] = &slot;
                }
                else if (slot.CompletionClaimed == 0)
                {
                    cancels[cancelCount++] = Backend::PrepareCancelLocked(&slot);
                }
            }
            SLockRelease(&system->Lock);

            for (u32 i = 0; i < cancelCount; i++) Backend::FinishCancel(cancels[i]);
            for (u32 i = 0; i < queuedCount; i++) ReleaseSlot(queued[i]);

            for (;;)
            {
                bool parsing = false;
                SLockAcquire(&system->Lock);
                for (const Slot& slot : system->Slots)
                {
                    if (slot.Public.Id != InvalidRequestId && slot.Completions == queue && slot.Parsing != 0)
                    {
                        parsing = true;
                        break;
                    }
                }
                SLockRelease(&system->Lock);
                if (!parsing) break;
                SEventWaitFor(&system->ParseDone, 1);
            }
        }
    }

    void Initialize(const SChar* appName)
    {
        S_FAIL_IF(g_httpSystem, S("HTTP is already initialized"));
        SArena* arena = SArena_Create({ .Name = "http", .Reserve = 64ull << 20 });
        HTTPSystem* system = SArena_Push<HTTPSystem>(arena);
        system->Arena = arena;
        system->NextRequestId = 1;
        SStr_Copy(system->AppName, appName && appName[0] ? appName : S("LoopUI"));
        SAtomicStore(&g_shuttingDown, 0);
        g_httpSystem = system;
        Backend::Initialize();
    }

    RequestId Start(const Request& request)
    {
        if (!ValidateRequest(request) || !Backend::ValidateUrl(request.Url))
        {
            return InvalidRequestId;
        }

        EventQueue::Queue* completions = EventQueue::Current();
        S_FAIL_IF(!completions, S("Requests are started from a context's frame thread"));
        const Internal::Interceptor* interceptor = g_interceptor && g_interceptor->Intercept ? g_interceptor : nullptr;
        if (!g_httpSystem || (!interceptor && !Backend::EnsureSession(g_httpSystem->AppName))) return InvalidRequestId;

        Internal::Slot* slot = AcquireSlot();
        if (!slot) return InvalidRequestId;
        const RequestId requestId = slot->Public.Id;

        slot->Completions = completions;
        slot->Public.UserData = request.UserData;
        slot->ParseCallback = request.ParseCallback;
        slot->ResponseCallback = request.ResponseCallback;
        slot->Url = Internal::CopySChar(slot->Arena, request.Url);

        if (request.BodyLengthBytes > 0)
        {
            slot->RequestBody = SArena_AllocRaw(slot->Arena, request.BodyLengthBytes, alignof(byte));
            S_FAIL_IF(slot->RequestBody == nullptr);
            memcpy(slot->RequestBody, request.Body, request.BodyLengthBytes);
            slot->RequestBodyLength = request.BodyLengthBytes;
        }

        if (request.PreallocateResponseBytes > 0)
        {
            SArena_BeginWrite(slot->Arena, request.PreallocateResponseBytes);
            SArena_EndWrite(slot->Arena, 0);
        }

        if (interceptor)
        {
            Internal::Scripted response;
            const Internal::Route route = interceptor->Intercept(interceptor->User, requestId, request, &response);
            if (route != Internal::Route::Live)
            {
                slot->Intercepted = 1;
                slot->RequestMethod = request.Method;
                slot->RequestHeaders = Internal::CopyHeaders(slot->Arena, request.Headers, request.HeaderCount);
                slot->RequestHeaderCount = request.HeaderCount;
                slot->PreallocateResponseBytes = request.PreallocateResponseBytes;
                if (route == Internal::Route::Respond) Internal::Deliver(requestId, response);
                return requestId;
            }
            if (!Backend::EnsureSession(g_httpSystem->AppName))
            {
                Internal::ReleaseSlot(slot);
                return InvalidRequestId;
            }
        }

        Backend::Start(slot, request);
        return requestId;
    }

    void Cancel(RequestId requestId)
    {
        if (requestId == InvalidRequestId) return;

        HTTPSystem* system = g_httpSystem;
        if (!system || Internal::IsShuttingDown()) return;

        Backend::CancelOp op = {};
        bool held = false;
        SLockAcquire(&system->Lock);
        Internal::Slot* slot = Internal::FindSlotByIdLocked(requestId);
        if (slot && slot->CompletionClaimed == 0 && slot->Intercepted)
        {
            held = true;
            slot->Public.Error = Error::Cancelled;
            Internal::ClaimCompletionLocked(slot);
        }
        else if (slot && slot->CompletionClaimed == 0)
        {
            op = Backend::PrepareCancelLocked(slot);
        }
        SLockRelease(&system->Lock);

        if (held) Internal::RunContinuation(requestId);
        else Backend::FinishCancel(op);
    }

    const SChar* GetResponseHeader(Response* response, const SChar* name)
    {
        if (!response || !name || name[0] == u'\0') return nullptr;

        HTTPSystem* system = g_httpSystem;
        if (!system) return nullptr;

        SLockAcquire(&system->Lock);
        Internal::Slot* slot = FindSlotByResponseLocked(response);
        SLockRelease(&system->Lock);
        if (!slot) return nullptr;
        if (!slot->Intercepted) return Backend::GetResponseHeader(slot, name);

        const SChar* joined = nullptr;
        for (u32 i = 0; i < slot->ResponseHeaderCount; i++)
        {
            const Header& header = slot->ResponseHeaders[i];
            if (SStr_CompareIgnoreCaseAscii(header.Name, name) != 0) continue;
            if (!joined) joined = header.Value;
            else
            {
                const u32 length = SStr_Length(joined) + SStr_Length(header.Value) + 3;
                SChar* both = SArena_PushArrayRaw<SChar>(slot->Arena, length);
                SStr_Format(both, length, S("%s, %s"), joined, header.Value);
                joined = both;
            }
        }
        return joined;
    }

    u32 InFlight(EventQueue::Queue* queue)
    {
        HTTPSystem* system = g_httpSystem;
        if (!system) return 0;
        u32 count = 0;
        SLockAcquire(&system->Lock);
        for (const Internal::Slot& slot : system->Slots)
        {
            if (slot.Public.Id != InvalidRequestId && slot.Completions == queue) count++;
        }
        SLockRelease(&system->Lock);
        return count;
    }

    void Shutdown()
    {
        HTTPSystem* system = g_httpSystem;
        if (!system || SAtomicExchange(&g_shuttingDown, 1) != 0) return;

        if (!Backend::Shutdown())
        {
            Log::Warn(S("HTTP: requests were still running at shutdown; their memory is left in place"));
            return;
        }

        for (Internal::Slot& slot : system->Slots) SArena_Release(slot.Arena);
        g_httpSystem = nullptr;
        SArena* arena = system->Arena;
        SArena_Release(arena);
    }
}
