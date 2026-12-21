#include "loopui/pch_platform.h"
#include "loopui/platform/clipboard/clipboard_internal.h"
#include "loopui/runtime/clipboard.h"
#include "loopui/runtime/clipboard_internal.h"
#include "loopui/runtime/context_internal.h"

namespace Clipboard
{
    void Internal::Shutdown()
    {
        auto& local = Runtime::Current()->Clipboard;
        SArena_Release(local.Storage);
        local = {};
    }

    bool SetText(const SChar* text, u32 length)
    {
        auto* context = Runtime::Current();
        if (!context || context->Headless || !text || !length) return false;
        if (context->Window.IsValid()) return Internal::Write(context->Window.Value, text, length);

        auto& local = context->Clipboard;
        if (!local.Storage) local.Storage = SArena_Create({ .Name = "clipboard", .Trim = SArenaTrim::Decommit });
        SArena_Reset(local.Storage);
        local.Text = SArena_PushArrayRaw<SChar>(local.Storage, (size_t)length + 1);
        SStr_CopyRaw(local.Text, text, length);
        local.Text[length] = 0;
        local.Length = length;
        return true;
    }

    SChar* GetText(SArena* arena, u32* outLength)
    {
        if (outLength) *outLength = 0;
        auto* context = Runtime::Current();
        if (!context || context->Headless || !arena) return nullptr;
        if (context->Window.IsValid()) return Internal::Read(arena, outLength);
        const auto& local = context->Clipboard;
        if (outLength) *outLength = local.Length;
        return local.Text ? SArena_PushCopy(arena, local.Text, (size_t)local.Length + 1) : nullptr;
    }
}
