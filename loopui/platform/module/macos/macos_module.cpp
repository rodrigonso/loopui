#include "loopui/pch_platform.h"
#include "loopui/macos.h"
#include "loopui/platform/module/module_internal.h"
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

namespace Module
{
    bool Open(const SChar* path, Library* library)
    {
        if (!path || !library) return false;
        library->Value = nullptr;
        char utf8[PATH_MAX];
        if (!MacOS::ToUtf8(path, utf8, sizeof(utf8))) return false;
        void* handle = dlopen(utf8, RTLD_NOW | RTLD_LOCAL);
        if (!handle) return false;
        library->Value = handle;
        return true;
    }

    void* FindSymbol(Library library, const char* name)
    {
        return (library.Value && name) ? dlsym(library.Value, name) : nullptr;
    }

    bool GetRange(Library library, void* knownSymbol, void** outBase, u64* outSize)
    {
        if (!library.Value || !knownSymbol || !outBase || !outSize) return false;
        Dl_info info = {};
        if (!dladdr(knownSymbol, &info) || !info.dli_fbase) return false;
        const auto* header = static_cast<const mach_header_64*>(info.dli_fbase);
        if (header->magic != MH_MAGIC_64) return false;
        const u8* cursor = reinterpret_cast<const u8*>(header + 1);
        u64 textVmAddr = 0;
        u64 maxEnd = 0;
        bool hasText = false;
        for (u32 i = 0; i < header->ncmds; ++i)
        {
            const auto* cmd = reinterpret_cast<const load_command*>(cursor);
            if (cmd->cmd == LC_SEGMENT_64)
            {
                const auto* seg = reinterpret_cast<const segment_command_64*>(cmd);
                if (seg->vmsize > 0)
                {
                    if (!hasText && !strcmp(seg->segname, "__TEXT"))
                    {
                        textVmAddr = seg->vmaddr;
                        hasText = true;
                    }
                    const u64 segEnd = seg->vmaddr + seg->vmsize;
                    if (segEnd > maxEnd) maxEnd = segEnd;
                }
            }
            cursor += cmd->cmdsize;
        }
        if (!hasText || maxEnd <= textVmAddr) return false;
        *outBase = info.dli_fbase;
        *outSize = maxEnd - textVmAddr;
        return true;
    }

    void Close(Library* library)
    {
        if (!library || !library->Value) return;
        dlclose(library->Value);
        library->Value = nullptr;
    }

    bool ExecutablePath(SChar* out, u32 capacity)
    {
        char executable[PATH_MAX] = {};
        char canonical[PATH_MAX] = {};
        u32 size = sizeof(executable);
        if (_NSGetExecutablePath(executable, &size)) return false;
        return MacOS::FromUtf8(realpath(executable, canonical) ? canonical : executable, out, capacity);
    }
}
