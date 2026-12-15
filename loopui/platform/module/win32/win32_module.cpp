#include "loopui/pch_platform.h"
#include "loopui/platform/module/module_internal.h"

namespace Module
{
    bool Open(const SChar* path, Library* library)
    {
        if (!path || !library) return false;
        library->Value = nullptr;
        HMODULE module = ::LoadLibraryW((LPCWSTR)path);
        if (!module) return false;
        library->Value = module;
        return true;
    }

    void* FindSymbol(Library library, const char* name)
    {
        if (!library.Value || !name) return nullptr;
        return reinterpret_cast<void*>(::GetProcAddress(static_cast<HMODULE>(library.Value), name));
    }

    bool GetRange(Library library, void*, void** outBase, u64* outSize)
    {
        if (!library.Value || !outBase || !outSize) return false;
        const auto* base = static_cast<const u8*>(library.Value);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE || !nt->OptionalHeader.SizeOfImage) return false;
        *outBase = library.Value;
        *outSize = nt->OptionalHeader.SizeOfImage;
        return true;
    }

    void Close(Library* library)
    {
        if (!library || !library->Value) return;
        ::FreeLibrary(static_cast<HMODULE>(library->Value));
        library->Value = nullptr;
    }

    bool ExecutablePath(SChar* out, u32 capacity)
    {
        const DWORD length = GetModuleFileNameW(nullptr, (LPWSTR)out, capacity);
        return length && length < capacity;
    }
}
