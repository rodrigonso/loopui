#include "loopui/pch_platform.h"
#include "loopui/platform/clipboard/clipboard_internal.h"

namespace
{
    bool Open(HWND owner)
    {
        constexpr u32 attempts = 5;
        for (u32 i = 0; i < attempts; ++i)
        {
            if (i) ::Sleep(10);
            if (::OpenClipboard(owner)) return true;
        }
        return false;
    }
}

bool Clipboard::Internal::Write(void* window, const SChar* text, u32 length)
{
    if (!Open((HWND)window)) return false;

    HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, ((SIZE_T)length + 1) * sizeof(SChar));
    SChar* dest = memory ? (SChar*)::GlobalLock(memory) : nullptr;
    if (!dest)
    {
        if (memory) ::GlobalFree(memory);
        ::CloseClipboard();
        return false;
    }

    memcpy(dest, text, (SIZE_T)length * sizeof(SChar));
    dest[length] = L'\0';
    ::GlobalUnlock(memory);

    const bool ok = ::EmptyClipboard() && ::SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
    if (!ok) ::GlobalFree(memory);
    ::CloseClipboard();
    return ok;
}

SChar* Clipboard::Internal::Read(SArena* arena, u32* outLength)
{
    if (!Open(nullptr)) return nullptr;

    HANDLE data = ::GetClipboardData(CF_UNICODETEXT);
    const SChar* clipboardText = data ? (const SChar*)::GlobalLock(data) : nullptr;
    SChar* result = nullptr;
    if (clipboardText)
    {
        const size_t capacity = ::GlobalSize(data) / sizeof(SChar);
        u32 length = 0;
        while (length < capacity && length < UINT32_MAX && clipboardText[length]) ++length;
        if (length && length < capacity && length < UINT32_MAX)
        {
            result = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
            SStr_CopyRaw(result, clipboardText, length);
            result[length] = L'\0';
            if (outLength) *outLength = length;
        }
        ::GlobalUnlock(data);
    }
    ::CloseClipboard();
    return result;
}
