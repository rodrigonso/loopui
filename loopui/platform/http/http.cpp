#include "loopui/pch_platform.h"
#include "loopui/platform/http/http_internal.h"

namespace Http::Internal
{
    static Session* g_session = nullptr;

    void SetSession(Session* session) { g_session = session; }
    SLock* SystemLock() { return &g_session->Lock; }
    bool IsShuttingDown() { return !g_session || SAtomicLoad(&g_session->ShuttingDown) != 0; }
    Slot* SlotAt(u32 index) { return g_session->Transfers[index]; }

    Slot* FindSlotByIdLocked(RequestId id)
    {
        if (!id) return nullptr;
        for (auto* slot : g_session->Transfers)
            if (slot->Public.Id == id) return slot;
        return nullptr;
    }

    void RunContinuation(RequestId id, const char* description) { g_session->Continue(id, description); }

    void PreparedRequest::ReserveResponse(SArena* arena) const
    {
        if (!PreallocateResponseBytes) return;
        SArena_BeginWrite(arena, PreallocateResponseBytes);
        SArena_EndWrite(arena, 0);
    }

    const SChar* Slot::FindResponseHeader(const SChar* name) const
    {
        for (u32 i = 0; i < ResponseHeaderCount; ++i)
            if (!SStr_CompareIgnoreCaseAscii(ResponseHeaders[i].Name, name)) return ResponseHeaders[i].Value;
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
        slot->Claimed = true;
        if (SArena_IsWriting(slot->Arena)) SArena_EndWrite(slot->Arena, 0);
        return true;
    }
}
