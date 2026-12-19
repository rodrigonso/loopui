#pragma once
#include "loopui/platform/http/http_internal.h"
#include "loopui/runtime/event_queue.h"

namespace Http
{
    void Initialize(const SChar* appName);
    void BeginShutdown();
    void Shutdown();
}

namespace Http::Internal
{
    const SChar* MethodName(Method method);
    void CancelQueue(EventQueue::Queue* queue);
    void Drain(EventQueue::Queue* queue);

    struct Reply
    {
        u32 StatusCode = 0;
        Http::Error Error = Http::Error::None;
        const Header* Headers = nullptr;
        u32 HeaderCount = 0;
        const void* Body = nullptr;
        u64 BodyLengthBytes = 0;
    };

    struct Activity
    {
        RequestId Id;
        Method Verb;
        const SChar* Url;
        bool AwaitingReply;
    };

    u32 Snapshot(EventQueue::Queue* queue, Activity (&requests)[c_maxRequestSlots]);
    bool Deliver(RequestId id, const Reply& response);
}
