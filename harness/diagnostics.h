#pragma once
#include "loopui/core/json.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Harness
{
    struct BuildDiagnostics
    {
        Json::Value Errors;
        Json::Value Warnings;
        u32 ErrorCount = 0;
        u32 WarningCount = 0;
    };

    BuildDiagnostics ReadDiagnostics(SArena* arena, const char* output, u32 length, const SChar* root, u32 shown);
}
