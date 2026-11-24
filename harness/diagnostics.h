#pragma once
#include "loopui/core/json.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Harness
{
    struct BuildDiagnostics
    {
        // {"file","line","column","message"}, with "flag" (-Wunused-variable) or "code" (C4244, LNK2019)
        // when the tool gives one, "notes" the compiler added, and for a linker error without a
        // source line, "tool" and "detail". Each distinct diagnostic once, in the order printed.
        Json::Value Errors;
        Json::Value Warnings;
        u32 ErrorCount = 0;
        u32 WarningCount = 0;
    };

    // Reads the errors and warnings in a build's output: clang, clang-cl, MSVC and GCC
    // diagnostics, lld, ld and MSVC linker errors, and CMake errors. Paths under root become
    // relative to it, with forward slashes. Keeps up to `shown` of each kind; the counts count all.
    BuildDiagnostics ReadDiagnostics(SArena* arena, const char* output, u32 length, const SChar* root, u32 shown);
}
