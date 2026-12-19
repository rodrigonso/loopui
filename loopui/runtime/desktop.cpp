#include "loopui/pch_platform.h"
#include "loopui/runtime/desktop_internal.h"
#include "loopui/runtime/event_queue_internal.h"

namespace Desktop::Internal
{
    static u32 g_sequence = 0;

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

    void PresentNext()
    {
        auto& desktop = Runtime::Current()->Desktop;
        Pending* r = desktop.First;
        if (!r || r->ShowWork.Run) return;
        if (SAtomicLoad(&r->Cancelled))
        {
            SAtomicStore(&r->Done, 1);
            return r->Events.Wake();
        }
        ++r->References;
        r->ShowWork = { [](void* data)
        {
            auto* request = static_cast<Pending*>(data);
            if (SAtomicLoad(&request->Cancelled)) Complete(request, Status::Cancelled);
            else Present(request);
        }, r };
        if (!desktop.Post(r->Owner, &r->ShowWork)) Complete(r, Status::Failed);
    }

    static RequestId Submit(Options options, Callback callback, void* user)
    {
        auto* context = Runtime::Current();
        if (!context || EventQueue::IsClosing(context->Events) || context->Desktop.Count >= 16) return {};
        auto& desktop = context->Desktop;
        SArena* arena = SArena_Create({ .Name = "desktop request", .Reserve = options.Multiple ? MultipleReserve : RequestReserve });
        if (!CopyOptions(arena, options))
        {
            SArena_Release(arena);
            return {};
        }
        Pending* r = SArena_Push<Pending>(arena);
        r->Arena = arena;
        r->Input = options;
        r->Output.Id = { (u64)SAtomicFetchAdd(&g_sequence, 1) + 1 };
        r->Output.UserData = user;
        r->CallbackFn = callback;
        r->Owner = context->Window;
        r->Events = EventQueue::Target(context->Events);
        if (desktop.Last) desktop.Last->Next = r;
        else desktop.First = r;
        desktop.Last = r;
        ++desktop.Count;
        return r->Output.Id;
    }

    static void DismissOnOwner(void* data)
    {
        auto* request = static_cast<Pending*>(data);
        if (request->Dialog) Dismiss(request);
        Release(request);
    }

    static bool Stop(Pending* r, bool abandon)
    {
        SLockAcquire(&r->Lock);
        if (abandon) r->Events = {};
        bool cancel = !SAtomicLoad(&r->Done) && !SAtomicLoad(&r->Cancelled);
        if (cancel && r->ShowWork.Run)
        {
            r->CancelWork = { DismissOnOwner, r };
            cancel = Runtime::Current()->Desktop.Post(r->Owner, &r->CancelWork);
            if (cancel) ++r->References;
        }
        if (cancel || abandon) SAtomicStore(&r->Cancelled, 1);
        SLockRelease(&r->Lock);
        return cancel;
    }

    void Shutdown()
    {
        auto& desktop = Runtime::Current()->Desktop;
        Pending* r = desktop.First;
        if (r) Stop(r, true);
        desktop.First = desktop.Last = nullptr;
        desktop.Count = 0;
        while (r)
        {
            Pending* next = r->Next;
            Release(r);
            r = next;
        }
    }

    void Dispatch()
    {
        auto* context = Runtime::Current();
        auto& desktop = context->Desktop;
        Pending* r = desktop.First;
        if (!r || (r->Owner.IsValid() && !SAtomicLoad(&r->Done))) return;
        desktop.First = r->Next;
        if (!desktop.First) desktop.Last = nullptr;
        --desktop.Count;
        if (SAtomicLoad(&r->Cancelled))
            r->Output = { .Id = r->Output.Id, .Outcome = Status::Cancelled, .UserData = r->Output.UserData };
        else if (!r->Owner.IsValid())
        {
            r->Output.Outcome = Status::Unsupported;
            const auto& hooks = context->Hooks;
            if (hooks.Desktop) hooks.Desktop(hooks.DesktopUser, r->Input, r->Arena, &r->Output);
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
        auto* context = Runtime::Current();
        if (!context || EventQueue::IsClosing(context->Events)) return false;
        for (auto* r = context->Desktop.First; r; r = r->Next)
            if (r->Output.Id.Value == id.Value) return Internal::Stop(r, false);
        return false;
    }
}
