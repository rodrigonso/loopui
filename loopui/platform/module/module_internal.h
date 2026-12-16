#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

namespace Module
{
    struct Library { void* Value = nullptr; };

    bool Open(const SChar* path, Library* library);
    void* FindSymbol(Library library, const char* name);
    bool GetRange(Library library, void* knownSymbol, void** outBase, u64* outSize);
    void Close(Library* library);

    bool ExecutablePath(SChar* out, u32 capacity);
}
