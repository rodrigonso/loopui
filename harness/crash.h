#pragma once
#include "loopui/core/json.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Harness
{
    struct CrashSources
    {
        const SChar* App = nullptr;
        const SChar* const* Framework = nullptr;
        u32 FrameworkCount = 0;
        const SChar* Root = nullptr;
    };

    bool ReadCrash(SArena* arena, const SChar* path, const CrashSources& sources, Json::Value* crash);
}
