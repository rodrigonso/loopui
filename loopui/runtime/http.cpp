#include "loopui/pch_platform.h"
#include "loopui/runtime/http_internal.h"
#include "loopui/runtime/context_internal.h"
#include "loopui/runtime/event_queue_internal.h"

namespace Http
{
    namespace
    {
        enum class Stage : u8 { Receiving, Parsing, Queued, Finishing };

        struct RequestSlot : Internal::Slot
        {
            ParseFn ParseCallback;
            ResponseFn ResponseCallback;
            EventQueue::Queue* Completions;
            Method RequestMethod;
            Stage State;
            bool Native;
            bool Abandoned;

            bool AwaitingReply() const { return !Native && Pending() && !Abandoned; }
        };

        struct HTTPSystem : Internal::Session
        {
            SArena* Arena;
            RequestSlot Slots[Internal::c_maxRequestSlots];
            SChar UserAgent[160];
            u32 NextRequestId;
            SEvent ParseDone;
        };

        HTTPSystem* g_httpSystem = nullptr;

        RequestSlot* FindRequestLocked(RequestId id)
        {
            return static_cast<RequestSlot*>(Internal::FindSlotByIdLocked(id));
        }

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
                headerChars += (name - header.Name) + (value - header.Value) + 4;
                if (headerChars > (Internal::c_maxRequestBytes - requestBytes) / sizeof(SChar)) return false;
            }

            if (!Backend::ValidateUrl(request.Url)) return false;
            *prepared = { verb, request.Headers, request.HeaderCount, (u32)headerChars,
                request.Body, request.BodyLengthBytes, request.PreallocateResponseBytes };
            return true;
        }

        RequestSlot* FindSlotByResponseLocked(Response* response)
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

        RequestSlot* AcquireSlot(const Request& request, EventQueue::Queue* queue)
        {
            HTTPSystem* system = g_httpSystem;
            if (Internal::IsShuttingDown()) return nullptr;

            SLockAcquire(&system->Lock);
            for (u32 i = 0; i < Internal::c_maxRequestSlots; i++)
            {
                RequestSlot* slot = &system->Slots[i];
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
                slot->Completions = queue;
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

        void ReleaseSlot(RequestSlot* slot)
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
            auto* slot = FindRequestLocked(requestId);
            if (!slot || slot->State != Stage::Queued)
            {
                SLockRelease(&system->Lock);
                return;
            }
            slot->State = Stage::Finishing;
            SLockRelease(&system->Lock);

            if (!Internal::IsShuttingDown())
            {
                const auto& transport = Runtime::Current()->Hooks.Http;
                if (transport.Completed) transport.Completed(transport.User, slot->Public);
                if (slot->ResponseCallback) slot->ResponseCallback(&slot->Public);
            }
            ReleaseSlot(slot);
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

        static const SChar* ErrorName(Error error)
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

        static void LogFailure(const Slot& slot)
        {
            const Response& response = slot.Public;
            if (response.Error == Error::None || response.Error == Error::Cancelled) return;

            SChar shown[256] = {};
            u32 length = 0;
            for (const SChar* c = slot.Url; *c && *c != u'?' && *c != u'#' && length + 1 < 256; c++)
                shown[length++] = *c;

            if (response.Error == Error::HttpStatus)
            {
                Log::Info(LOOPUI_S("HTTP %u from %s"), response.StatusCode, shown);
                return;
            }

            if (response.Platform.Domain && response.Platform.Code != 0)
            {
                Log::Warn(LOOPUI_S("HTTP request to %s failed: %s (%s %lld%hs%hs)"), shown, ErrorName(response.Error),
                    response.Platform.Domain, (long long)response.Platform.Code, slot.ErrorDescription ? ", " : "",
                    slot.ErrorDescription ? slot.ErrorDescription : "");
                return;
            }
            Log::Warn(LOOPUI_S("HTTP request to %s failed: %s"), shown, ErrorName(response.Error));
        }

        static void ContinueRequest(RequestId requestId)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system || IsShuttingDown()) return;

            SLockAcquire(&system->Lock);
            auto* slot = FindRequestLocked(requestId);
            if (!slot || !slot->Claimed || slot->State != Stage::Receiving || IsShuttingDown())
            {
                SLockRelease(&system->Lock);
                return;
            }

            if (!slot->Abandoned && (slot->ParseCallback || slot->Public.Error != Error::None))
            {
                slot->State = Stage::Parsing;
                SLockRelease(&system->Lock);
                LogFailure(*slot);
                if (slot->ParseCallback) slot->ParseCallback(&slot->Public);
                SLockAcquire(&system->Lock);
                SEventSignal(&system->ParseDone);
            }

            const bool release = slot->Abandoned || IsShuttingDown();
            slot->State = release ? Stage::Finishing : Stage::Queued;
            if (!release) EventQueue::Call(slot->Completions, Complete, (void*)(uintptr_t)requestId.Value);
            SLockRelease(&system->Lock);
            if (release) ReleaseSlot(slot);
        }

        static void ContinueScripted(RequestId id, bool parse)
        {
            if (parse) Backend::QueueContinuation(id);
            else ContinueRequest(id);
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
            auto* slot = FindRequestLocked(id);
            if (!slot || !slot->AwaitingReply())
            {
                SLockRelease(&system->Lock);
                return false;
            }
            if (response.BodyLengthBytes)
            {
                slot->Public.Body = SArena_PushCopy(slot->Arena, (const u8*)response.Body, response.BodyLengthBytes);
                slot->Public.BodyLengthBytes = response.BodyLengthBytes;
            }
            slot->ResponseHeaders = CopyHeaders(slot->Arena, response.Headers, response.HeaderCount);
            slot->ResponseHeaderCount = response.HeaderCount;
            if (response.Error == Error::None) SetHttpStatusLocked(slot, response.StatusCode);
            ClaimCompletionLocked(slot, response.Error);
            const bool parse = slot->ParseCallback != nullptr;
            SLockRelease(&system->Lock);
            ContinueScripted(id, parse);
            return true;
        }

        static Backend::CancelOp CancelNativeLocked(Slot* slot)
        {
            slot->Public.Error = Error::Cancelled;
            slot->Public.Platform = {};
            return Backend::PrepareCancelLocked(slot);
        }

        void Drain(EventQueue::Queue* queue)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system) return;
            for (;;)
            {
                RequestId parsing;
                SLockAcquire(&system->Lock);
                for (const auto& slot : system->Slots)
                {
                    if (slot.State == Stage::Parsing && (!queue || slot.Completions == queue))
                    {
                        parsing = slot.Public.Id;
                        break;
                    }
                }
                SLockRelease(&system->Lock);
                if (!parsing) return;
                Runtime::NoteShutdown("HTTP parser", parsing.Value);
                SEventWait(&system->ParseDone);
            }
        }

        void CancelQueue(EventQueue::Queue* queue)
        {
            HTTPSystem* system = g_httpSystem;
            if (!system) return;
            Runtime::NoteShutdown("cancelling HTTP requests");

            RequestSlot* release[c_maxRequestSlots] = {};
            Backend::CancelOp cancels[c_maxRequestSlots] = {};
            u32 releaseCount = 0;
            u32 cancelCount = 0;

            SLockAcquire(&system->Lock);
            for (auto& slot : system->Slots)
            {
                if (!slot.Public.Id || (queue && slot.Completions != queue) || slot.Abandoned) continue;
                slot.Abandoned = true;
                if (slot.State == Stage::Queued || (!slot.Native && slot.State == Stage::Receiving))
                {
                    slot.State = Stage::Finishing;
                    release[releaseCount++] = &slot;
                }
                else if (slot.Pending()) cancels[cancelCount++] = CancelNativeLocked(&slot);
            }
            SLockRelease(&system->Lock);

            for (u32 i = 0; i < cancelCount; i++) Backend::FinishCancel(cancels[i]);
            for (u32 i = 0; i < releaseCount; i++) ReleaseSlot(release[i]);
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
        for (u32 i = 0; i < Internal::c_maxRequestSlots; ++i) system->Transfers[i] = &system->Slots[i];
        system->Continue = Internal::ContinueRequest;
        g_httpSystem = system;
        Internal::SetSession(system);
        Backend::Initialize();
    }

    RequestId Start(const Request& request)
    {
        auto* context = Runtime::Current();
        S_FAIL_IF(!context || !context->Events, S("Requests are started from a context's frame thread"));
        if (EventQueue::IsClosing(context->Events)) return InvalidRequestId;
        Internal::PreparedRequest prepared;
        if (!PrepareRequest(request, &prepared)) return InvalidRequestId;

        auto* slot = AcquireSlot(request, context->Events);
        if (!slot) return InvalidRequestId;
        const RequestId requestId = slot->Public.Id;

        const auto& transport = context->Hooks.Http;
        if (transport.Send && transport.Send(transport.User, requestId, request)) return requestId;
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
        auto* slot = FindRequestLocked(requestId);
        if (!slot || !slot->Pending() || slot->Abandoned || slot->Public.Error == Error::Cancelled)
        {
            SLockRelease(&system->Lock);
            return;
        }
        const bool native = slot->Native;
        const bool parse = slot->ParseCallback != nullptr;
        if (native) op = Internal::CancelNativeLocked(slot);
        else Internal::ClaimCompletionLocked(slot, Error::Cancelled);
        SLockRelease(&system->Lock);

        if (native) Backend::FinishCancel(op);
        else Internal::ContinueScripted(requestId, parse);
    }

    const SChar* GetResponseHeader(Response* response, const SChar* name)
    {
        if (!response || !name || name[0] == u'\0') return nullptr;

        HTTPSystem* system = g_httpSystem;
        if (!system) return nullptr;

        SLockAcquire(&system->Lock);
        auto* slot = FindSlotByResponseLocked(response);
        SLockRelease(&system->Lock);
        if (!slot) return nullptr;
        return slot->Native ? Backend::GetResponseHeader(slot, name) : slot->FindResponseHeader(name);
    }

    u32 Internal::Snapshot(EventQueue::Queue* queue, Activity (&requests)[c_maxRequestSlots])
    {
        HTTPSystem* system = g_httpSystem;
        if (!system) return 0;
        u32 count = 0;
        SLockAcquire(&system->Lock);
        for (const auto& slot : system->Slots)
            if (slot.Public.Id && slot.Completions == queue && !slot.Abandoned)
                requests[count++] = { slot.Public.Id, slot.RequestMethod, slot.Url, slot.AwaitingReply() };
        SLockRelease(&system->Lock);
        return count;
    }

    void BeginShutdown()
    {
        HTTPSystem* system = g_httpSystem;
        if (system && !SAtomicExchange(&system->ShuttingDown, 1)) Internal::CancelQueue(nullptr);
    }

    void Shutdown()
    {
        HTTPSystem* system = g_httpSystem;
        if (!system) return;
        BeginShutdown();

        Internal::Drain(nullptr);
        Runtime::NoteShutdown("HTTP transport");
        if (!Backend::Shutdown())
        {
            Log::Warn(S("HTTP: requests were still running at shutdown; their memory is left in place"));
            return;
        }

        Internal::SetSession(nullptr);
        for (auto& slot : system->Slots) SArena_Release(slot.Arena);
        g_httpSystem = nullptr;
        SArena* arena = system->Arena;
        SArena_Release(arena);
    }
}
