#include "loopui/pch_platform.h"
#include "loopui/platform/desktop/desktop_internal.h"

namespace Desktop::Internal
{
    static thread_local Context* g_context = nullptr;
    static u32 g_sequence = 0;

    void Bind(Context* context) { g_context = context; }

    // Strings and pointer tables share the input budget. Leave space for the native
    // filter patterns (which repeat the extensions) and the returned paths.
    static bool Copy(SArena* arena, const SChar*& text)
    {
        if (!text) return true;
        if (arena->Used >= MaxInputBytes) return false;
        const size_t capacity = (MaxInputBytes - arena->Used) / sizeof(SChar);
        size_t length = 0;
        while (length < capacity && text[length]) ++length;
        if (length == capacity) return false;
        text = SArena_PushCopy(arena, text, length + 1);
        return true;
    }

    SChar* AllocatePath(SArena* arena, size_t length)
    {
        if (!length || length >= (arena->Reserved - arena->Used) / sizeof(SChar)) return nullptr;
        auto* path = SArena_PushArrayRaw<SChar>(arena, length + 1);
        path[length] = 0;
        return path;
    }

    static bool ValidExtension(const SChar* value)
    {
        if (!value || !*value) return false;
        for (; *value; ++value)
            if (*value <= 32 || *value == '*' || *value == '?' || *value == ';' || *value == '/' || *value == '\\' || *value == '.')
                return false;
        return true;
    }

    static bool CopyOptions(SArena* arena, Options& o)
    {
        if (!Copy(arena, o.Title) || !Copy(arena, o.Directory) || !Copy(arena, o.Name) || !Copy(arena, o.Target)
            || !Copy(arena, o.Extension) || (o.Extension && !ValidExtension(o.Extension))) return false;
        if (o.FilterCount)
        {
            if (!o.Filters || o.FilterCount > 128) return false;
            auto* filters = SArena_PushCopy(arena, o.Filters, o.FilterCount);
            o.Filters = filters;
            for (u32 i = 0; i < o.FilterCount; ++i)
            {
                auto& filter = filters[i];
                if (!filter.Name || !filter.Extensions || !filter.ExtensionCount || filter.ExtensionCount > 128) return false;
                if (!Copy(arena, filter.Name)) return false;
                auto** extensions = SArena_PushCopy(arena, filter.Extensions, filter.ExtensionCount);
                filter.Extensions = extensions;
                for (u32 j = 0; j < filter.ExtensionCount; ++j)
                {
                    if (!Copy(arena, extensions[j]) || !ValidExtension(extensions[j])) return false;
                }
            }
        }
        if (o.Op != Operation::Message) return true;
        auto& m = o.Message;
        if (!m.Message || m.ButtonCount > 32 || (m.ButtonCount && (!m.Buttons || m.DefaultButton >= m.ButtonCount))) return false;
        if (!Copy(arena, m.Title) || !Copy(arena, m.Message) || !Copy(arena, m.Detail)) return false;
        if (!m.ButtonCount) return true;
        auto* buttons = SArena_PushCopy(arena, m.Buttons, m.ButtonCount);
        m.Buttons = buttons;
        for (u32 i = 0; i < m.ButtonCount; ++i)
        {
            if (!buttons[i].Label || !Copy(arena, buttons[i].Label)) return false;
        }
        return true;
    }

    // One reference for the frame-side queue and one for each outstanding native work item.
    // The presentation reference stays alive through the sheet completion block on macOS.
    static void Release(Request* r)
    {
        SLockAcquire(&r->Lock);
        const bool last = --r->References == 0;
        SLockRelease(&r->Lock);
        if (last) SArena_Release(r->Arena);
    }

    void Complete(Request* r, Status status, u32 error)
    {
        SLockAcquire(&r->Lock);
        r->Output.Outcome = status;
        r->Output.NativeError = error;
        SAtomicStore(&r->Done, 1);
        if (r->Events) EventQueue::Wake(r->Events);
        SLockRelease(&r->Lock);
        Release(r);
    }

    // The window host calls this after presenting a frame, including the first show.
    // Only the queue head can be native-owned. Offscreen requests never cross threads.
    void PresentNext()
    {
        Request* r = g_context->First;
        if (!r || r->ShowWork.Run) return;
        if (SAtomicLoad(&r->Cancelled))
        {
            SAtomicStore(&r->Done, 1);
            return EventQueue::Wake(r->Events);
        }
        ++r->References;
        r->ShowWork = { [](void* data)
        {
            auto* request = (Request*)data;
            if (SAtomicLoad(&request->Cancelled)) Complete(request, Status::Cancelled);
            else Present(request);
        }, r };
        if (!g_context->Post(r->Owner, &r->ShowWork)) Complete(r, Status::Failed);
    }

    static RequestId Submit(Options options, Callback callback, void* user)
    {
        Context* c = g_context;
        if (!c || c->Count >= 16) return {};
        SArena* arena = SArena_Create({ .Name = "desktop request", .Reserve = options.Multiple ? MultipleReserve : RequestReserve });
        if (!CopyOptions(arena, options))
        {
            SArena_Release(arena);
            return {};
        }
        Request* r = SArena_Push<Request>(arena);
        r->Arena = arena;
        r->Input = options;
        r->Output.Id = { (u64)SAtomicFetchAdd(&g_sequence, 1) + 1 };
        r->Output.UserData = user;
        r->CallbackFn = callback;
        r->Owner = c->Window;
        r->Events = c->Events;
        if (c->Last) c->Last->Next = r;
        else c->First = r;
        c->Last = r;
        ++c->Count;
        return r->Output.Id;
    }

    static void DismissOnOwner(void* data)
    {
        auto* request = (Request*)data;
        if (request->Dialog) Dismiss(request);
        Release(request);
    }

    static bool Stop(Request* r, bool abandon)
    {
        // Post is asynchronous. Hold the completion lock until the native queue has
        // accepted ownership; a failed post must leave the request retryable.
        SLockAcquire(&r->Lock);
        if (abandon) r->Events = nullptr;
        bool cancel = !SAtomicLoad(&r->Done) && !SAtomicLoad(&r->Cancelled);
        if (cancel && r->ShowWork.Run)
        {
            r->CancelWork = { DismissOnOwner, r };
            cancel = g_context->Post(r->Owner, &r->CancelWork);
            if (cancel) ++r->References;
        }
        if (cancel || abandon) SAtomicStore(&r->Cancelled, 1);
        SLockRelease(&r->Lock);
        return cancel;
    }

    void Shutdown()
    {
        Request* r = g_context->First;
        if (r) Stop(r, true);
        Bind(nullptr);
        while (r)
        {
            Request* next = r->Next;
            Release(r);
            r = next;
        }
    }

    // One delivery per frame, before draining EventQueue. A callback may submit more work,
    // but even an immediate offscreen answer must never re-enter the app in the same frame.
    void Dispatch()
    {
        Context& c = *g_context;
        Request* r = c.First;
        if (!r || (r->Owner.IsValid() && !SAtomicLoad(&r->Done))) return;
        c.First = r->Next;
        if (!c.First) c.Last = nullptr;
        --c.Count;
        if (SAtomicLoad(&r->Cancelled))
            r->Output = { .Id = r->Output.Id, .Outcome = Status::Cancelled, .UserData = r->Output.UserData };
        else if (!r->Owner.IsValid())
        {
            r->Output.Outcome = Status::Unsupported;
            if (c.Respond) c.Respond(c.User, r->Input, r->Arena, &r->Output);
        }
        const auto& message = r->Input.Message;
        if (r->Output.Accepted() && r->Output.ButtonIndex < message.ButtonCount
            && message.Buttons[r->Output.ButtonIndex].Role == ButtonRole::Cancel) r->Output.Outcome = Status::Cancelled;
        if (r->CallbackFn) r->CallbackFn(r->Output);
        Release(r);
    }
}

namespace Desktop
{
    using Internal::Operation;
    using Internal::Submit;

    RequestId OpenFile(const OpenFileOptions& o, Callback fn, void* user)
    {
        return Submit({ .Op = Operation::OpenFile, .Title = o.Title, .Directory = o.InitialDirectory, .Filters = o.Filters,
            .FilterCount = o.FilterCount, .Multiple = o.Multiple, .AllowOtherTypes = o.AllowOtherTypes }, fn, user);
    }

    RequestId SaveFile(const SaveFileOptions& o, Callback fn, void* user)
    {
        return Submit({ .Op = Operation::SaveFile, .Title = o.Title, .Directory = o.InitialDirectory, .Name = o.SuggestedName,
            .Extension = o.DefaultExtension, .Filters = o.Filters, .FilterCount = o.FilterCount, .AllowOtherTypes = o.AllowOtherTypes }, fn, user);
    }

    RequestId PickFolder(const PickFolderOptions& o, Callback fn, void* user)
    {
        return Submit({ .Op = Operation::PickFolder, .Title = o.Title, .Directory = o.InitialDirectory, .Multiple = o.Multiple }, fn, user);
    }

    RequestId ShowMessage(const MessageOptions& o, Callback fn, void* user)
    {
        return Submit({ .Op = Operation::Message, .Message = o }, fn, user);
    }

    RequestId OpenUrl(const SChar* url, Callback fn, void* user)
    {
        if (!url || !((*url >= 'A' && *url <= 'Z') || (*url >= 'a' && *url <= 'z'))) return {};
        const SChar* p = url;
        while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '+' || *p == '-' || *p == '.') ++p;
        if (p - url < 2 || *p != ':' || !p[1]) return {};
        return Submit({ .Op = Operation::OpenUrl, .Target = url }, fn, user);
    }

    RequestId OpenPath(const SChar* path, Callback fn, void* user)
    {
        if (!path || !*path) return {};
        return Submit({ .Op = Operation::OpenPath, .Target = path }, fn, user);
    }

    RequestId RevealPath(const SChar* path, Callback fn, void* user)
    {
        if (!path || !*path) return {};
        return Submit({ .Op = Operation::RevealPath, .Target = path }, fn, user);
    }

    bool Cancel(RequestId id)
    {
        if (!Internal::g_context) return false;
        for (auto* r = Internal::g_context->First; r; r = r->Next)
            if (r->Output.Id.Value == id.Value) return Internal::Stop(r, false);
        return false;
    }
}
