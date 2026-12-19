#include "loopui/pch_platform.h"
#include "loopui/platform/clipboard/clipboard_internal.h"
#include "loopui/runtime/clipboard_internal.h"

namespace Clipboard
{
    static thread_local Internal::Context* g_context = nullptr;

    void Internal::Bind(Context* context) { g_context = context; }

    void Internal::Shutdown()
    {
        if (g_context && g_context->Storage) SArena_Release(g_context->Storage);
        Bind(nullptr);
    }

    bool SetText(const SChar* text, u32 length)
    {
        if (!g_context || !text || !length) return false;
        if (g_context->Window) return Internal::Write(g_context->Window, text, length);

        auto& local = *g_context;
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
        if (!g_context || !arena) return nullptr;
        if (g_context->Window) return Internal::Read(arena, outLength);
        if (outLength) *outLength = g_context->Length;
        return g_context->Text ? SArena_PushCopy(arena, g_context->Text, (size_t)g_context->Length + 1) : nullptr;
    }
}
