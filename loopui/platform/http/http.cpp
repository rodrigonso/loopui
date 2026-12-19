#include "loopui/pch_platform.h"

#include "loopui/platform/http/http_internal.h"

namespace Http
{
    namespace
    {
        struct HTTPSystem
        {
            SArena* Arena;
            Internal::Slot Slots[Internal::c_maxRequestSlots];
            SChar UserAgent[160];
            u32 NextRequestId;
            SLock Lock;
            SEvent ParseDone;
        };

        HTTPSystem* g_httpSystem = nullptr;
        u32 g_shuttingDown = 0;
        Dispatch::Target g_target = {};
        const Internal::Transport* g_transport = nullptr;

        bool IsHeaderNameCharacter(SChar c)
        {
            return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'!' || c == u'#' || c == u'$'
                   || c == u'%' || c == u'&' || c == u'\'' || c == u'*' || c == u'+' || c == u'-' || c == u'.' || c == u'^' || c == u'_'
                   || c == u'`' || c == u'|' || c == u'~';
        }

        bool PrepareRequest(const Request& request, Internal::PreparedRequest* prepared)
        {
            const SChar* verb = Internal::MethodName(request.Method);
            if (!verb || !request.Url || !request.Url[0]) return false;
            if (request.HeaderCount > 0 && !request.Headers) return false;
            if (request.BodyLengthBytes > 0 && !request.Body) return false;
            if (request.Method == Method::Get && request.BodyLengthBytes > 0) return false;
            if (request.PreallocateResponseBytes > Internal::c_maxResponseBodyBytes) return false;

            const u64 requestBytes = ((u64)SStr_Length(request.Url) + 1) * sizeof(SChar) + request.BodyLengthBytes;
            if (requestBytes > Internal::c_maxRequestBytes) return false;

            u64 headerChars = 0;
            for (u32 i = 0; i < request.HeaderCount; i++)
            {
                const Header& header = request.Headers[i];
                if (!header.Name || !header.Value || header.Name[0] == u'\0') return false;

                const SChar* name = header.Name;
                const SChar* value = header.Value;
                for (; *name; ++name) if (!IsHeaderNameCharacter(*name)) return false;
                for (; *value; ++value) if (*value == u'\r' || *value == u'\n') return false;
                headerChars += (name - header.Name) + (value - header.Value) + 4; // ": " and CRLF
                if (headerChars > (Internal::c_maxRequestBytes - requestBytes) / sizeof(SChar)) return false;
            }

            if (!Backend::ValidateUrl(request.Url)) return false;
            *prepared = { verb, request.Headers, request.HeaderCount, (u32)headerChars,
                request.Body, request.BodyLengthBytes, request.PreallocateResponseBytes };
            return true;
        }

        Internal::Slot* FindSlotByResponseLocked(Response* response)
        {
            for (auto& slot : g_httpSystem->Slots)
                if (slot.Public.Id && &slot.Public == response) return &slot;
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

        Internal::Slot* AcquireSlot(const Request& request)
        {
            HTTPSystem* system = g_httpSystem;
            if (Internal::IsShuttingDown()) return nullptr;

            SLockAcquire(&system->Lock);
            for (u32 i = 0; i < Internal::c_maxRequestSlots; i++)
            {
                Internal::Slot* slot = &system->Slots[i];
                if (slot->Public.Id != InvalidRequestId) continue;
                if (Internal::IsShuttingDown()) break;

                if (!slot->Arena)
                {
                    slot->Arena = SArena_Create({ .Name = "http request",
                        .Reserve = Internal::c_requestArenaReserveBytes,
                        .Trim = SArenaTrim::Decommit });
                }

                slot->Index = i;
                slot->Public.Id = NextRequestIdLocked(system);
                slot->Public.Arena = slot->Arena;
                slot->Public.UserData = request.UserData;
                slot->Completions = g_target;
                slot->RequestMethod = request.Method;
                slot->ParseCallback = request.ParseCallback;
                slot->ResponseCallback = request.ResponseCallback;
                slot->Url = SArena_PushCopy(slot->Arena, request.Url, (size_t)SStr_Length(request.Url) + 1);
                SLockRelease(&system->Lock);
                return slot;
            }

            SLockRelease(&system->Lock);
            return nullptr;
        }

        void ReleaseSlot(Internal::Slot* slot)
        {
            HTTPSystem* system = g_httpSystem;
            SLockAcquire(&system->Lock);
            const auto detached = Backend::DetachSlotLocked(slot->Index);
            SArena* arena = slot->Arena;
            SArena_Reset(arena);
            *slot = {};
            slot->Arena = arena;
            SLockRelease(&system->Lock);
            Backend::DestroyDetached(detached);
        }

        void Complete(void* data)
        {
            const RequestId requestId((u32)(uintptr_t)data);
            HTTPSystem* system = g_httpSystem;
            if (!system) return;

            SLockAcquire(&system->Lock);
            auto* slot = Internal::FindSlotByIdLocked(requestId);
            if (!slot || slot->State != Internal::Stage::Queued)
            {
                SLockRelease(&system->Lock);
                return;
            }
            slot->State = Internal::Stage::Finishing;
            SLockRelease(&system->Lock);

            if (!Internal::IsShuttingDown())
            {
                if (g_transport && g_transport->Completed) g_transport->Completed(g_transport->User, slot->Public);
                if (slot->ResponseCallback) slot->ResponseCallback(&slot->Public);
            }
            ReleaseSlot(slot);
        }
    }

    namespace Internal
    {
        void PreparedRequest::ReserveResponse(SArena* arena) const
        {
            if (!PreallocateResponseBytes) return;
            SArena_BeginWrite(arena, PreallocateResponseBytes);
            SArena_EndWrite(arena, 0);
        }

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
        static void LogFailure(const Response& response, const SChar* url, const char* nativeDescription)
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
            for (Slot& slot : system->Slots)
                if (slot.Public.Id == requestId) return &slot;
            return nullptr;
        }

        void SetHttpStatusLocked(Slot* slot, u32 statusCode)
        {
            if (!slot->Pending() || slot->Public.Error == Error::Cancelled) return;
            slot->Public.StatusCode = statusCode;
            if (statusCode < 200 || statusCode >= 300) slot->Public.Error = Error::HttpStatus;
        }

        bool ClaimCompletionLocked(Slot* slot, Error error, const SChar* domain, i64 nativeCode)
        {
            if (!slot->Pending()) return false;
            if (error != Error::None && slot->Public.Error != Error::Cancelled)
            {
                slot->Public.Error = error;
                slot->Public.Platform.Domain = nativeCode != 0 ? domain : nullptr;
                slot->Public.Platform.Code = nativeCode;
            }
            slot->State = Stage::Claimed;
            // A read that ended in an error or a cancel leaves its write open; nothing more comes.
            if (SArena_IsWriting(slot->Arena)) SArena_EndWrite(slot->Arena, 0);
            return true;
        }

        void RunContinuation(RequestId requestId, const char* nativeErrorDescription)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || IsShuttingDown()) return;

            SLockAcquire(&system->Lock);
            Slot* slot = FindSlotByIdLocked(requestId);
            if (!slot || slot->State != Stage::Claimed || IsShuttingDown())
            {
                SLockRelease(&system->Lock);
                return;
            }

            if (!slot->Abandoned && (slot->ParseCallback || slot->Public.Error != Error::None))
            {
                // ReleaseTarget waits for this stage before the app can free its callback data.
                slot->State = Stage::Parsing;
                SLockRelease(&system->Lock);
                LogFailure(slot->Public, slot->Url, nativeErrorDescription);
                if (slot->ParseCallback) slot->ParseCallback(&slot->Public);
                SLockAcquire(&system->Lock);
                SEventSignal(&system->ParseDone);
            }

            const bool release = slot->Abandoned || IsShuttingDown();
            slot->State = release ? Stage::Finishing : Stage::Queued;
            if (!release)
            {
                slot->Completions.Call(Complete, (void*)(uintptr_t)requestId.Value);
            }
            SLockRelease(&system->Lock);
            if (release) ReleaseSlot(slot);
        }

        void Bind(Dispatch::Target target, const Transport* transport)
        {
            g_target = target;
            g_transport = transport;
        }

        static Header* CopyHeaders(SArena* arena, const Header* headers, u32 count)
        {
            Header* copies = count ? SArena_PushArrayRaw<Header>(arena, count) : nullptr;
            for (u32 i = 0; i < count; i++)
            {
                const Header& header = headers[i];
                copies[i] = { SArena_PushCopy(arena, header.Name, (size_t)SStr_Length(header.Name) + 1),
                    SArena_PushCopy(arena, header.Value, (size_t)SStr_Length(header.Value) + 1) };
            }
            return copies;
        }

        bool Deliver(RequestId id, const Reply& response)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || IsShuttingDown() || response.BodyLengthBytes > c_maxResponseBodyBytes) return false;
            SLockAcquire(&system->Lock);
            Slot* slot = FindSlotByIdLocked(id);
            const bool pending = slot && slot->AwaitingReply();
            if (pending)
            {
                if (response.BodyLengthBytes)
                {
                    slot->Public.Body = SArena_PushCopy(slot->Arena, (const u8*)response.Body, response.BodyLengthBytes);
                    slot->Public.BodyLengthBytes = response.BodyLengthBytes;
                }
                slot->ResponseHeaders = CopyHeaders(slot->Arena, response.Headers, response.HeaderCount);
                slot->ResponseHeaderCount = response.HeaderCount;
                if (response.Error == Error::None) SetHttpStatusLocked(slot, response.StatusCode);
                ClaimCompletionLocked(slot, response.Error);
            }
            SLockRelease(&system->Lock);
            if (pending) RunContinuation(id);
            return pending;
        }

        static Backend::CancelOp CancelNativeLocked(Slot* slot)
        {
            slot->Public.Error = Error::Cancelled;
            slot->Public.Platform = {};
            return Backend::PrepareCancelLocked(slot);
        }

        void ReleaseTarget(Dispatch::Target target)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || IsShuttingDown()) return;

            Slot* release[c_maxRequestSlots] = {};
            Backend::CancelOp cancels[c_maxRequestSlots] = {};
            u32 releaseCount = 0;
            u32 cancelCount = 0;
            bool parsing = false;

            SLockAcquire(&system->Lock);
            for (Slot& slot : system->Slots)
            {
                if (!slot.Public.Id || slot.Completions.User != target.User) continue;
                if (slot.State == Stage::Parsing) parsing = true;
                if (slot.Abandoned) continue;
                slot.Abandoned = true;
                if (slot.State == Stage::Queued || (slot.Pending() && !slot.Native))
                {
                    slot.State = Stage::Finishing;
                    release[releaseCount++] = &slot;
                }
                else if (slot.Pending()) cancels[cancelCount++] = CancelNativeLocked(&slot);
            }
            SLockRelease(&system->Lock);

            for (u32 i = 0; i < cancelCount; i++) Backend::FinishCancel(cancels[i]);
            for (u32 i = 0; i < releaseCount; i++) ReleaseSlot(release[i]);

            while (parsing)
            {
                SEventWait(&system->ParseDone);
                parsing = false;
                SLockAcquire(&system->Lock);
                for (const Slot& slot : system->Slots)
                {
                    if (slot.Completions.User == target.User && slot.State == Stage::Parsing)
                    {
                        parsing = true;
                        break;
                    }
                }
                SLockRelease(&system->Lock);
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
        SChar name[128];
        SStr_Copy(name, appName && appName[0] ? appName : S("LoopUI"));
        SStr_Format(system->UserAgent, S("%s/1.0"), name);
        SAtomicStore(&g_shuttingDown, 0);
        g_httpSystem = system;
        Backend::Initialize();
    }

    RequestId Start(const Request& request)
    {
        Internal::PreparedRequest prepared;
        if (!PrepareRequest(request, &prepared)) return InvalidRequestId;

        S_FAIL_IF(!g_target.Post, S("Requests are started from a context's frame thread"));

        Internal::Slot* slot = AcquireSlot(request);
        if (!slot) return InvalidRequestId;
        const RequestId requestId = slot->Public.Id;

        if (g_transport && g_transport->Send && g_transport->Send(g_transport->User, requestId, request)) return requestId;
        if (Internal::IsShuttingDown()) return InvalidRequestId;
        SLockAcquire(&g_httpSystem->Lock);
        Backend::EnsureSessionLocked(g_httpSystem->UserAgent);
        slot->Native = true;
        SLockRelease(&g_httpSystem->Lock);
        Backend::Start(slot, prepared);
        return requestId;
    }

    void Cancel(RequestId requestId)
    {
        if (requestId == InvalidRequestId) return;

        HTTPSystem* system = g_httpSystem;
        if (!system || Internal::IsShuttingDown()) return;

        Backend::CancelOp op = {};
        SLockAcquire(&system->Lock);
        Internal::Slot* slot = Internal::FindSlotByIdLocked(requestId);
        if (!slot || !slot->Pending() || slot->Abandoned || slot->Public.Error == Error::Cancelled)
        {
            SLockRelease(&system->Lock);
            return;
        }
        const bool native = slot->Native;
        if (native) op = Internal::CancelNativeLocked(slot);
        else Internal::ClaimCompletionLocked(slot, Error::Cancelled);
        SLockRelease(&system->Lock);

        if (native) Backend::FinishCancel(op);
        else Internal::RunContinuation(requestId);
    }

    const SChar* Internal::Slot::FindResponseHeader(const SChar* name) const
    {
        for (u32 i = 0; i < ResponseHeaderCount; ++i)
            if (!SStr_CompareIgnoreCaseAscii(ResponseHeaders[i].Name, name)) return ResponseHeaders[i].Value;
        return nullptr;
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
        return slot->Native ? Backend::GetResponseHeader(slot, name) : slot->FindResponseHeader(name);
    }

    u32 Internal::Snapshot(Dispatch::Target target, Activity (&requests)[c_maxRequestSlots])
    {
        HTTPSystem* system = g_httpSystem;
        if (!system) return 0;
        u32 count = 0;
        SLockAcquire(&system->Lock);
        for (const Slot& slot : system->Slots)
            if (slot.Public.Id && slot.Completions.User == target.User && !slot.Abandoned)
                requests[count++] = { slot.Public.Id, slot.RequestMethod, slot.Url, slot.AwaitingReply() };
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
