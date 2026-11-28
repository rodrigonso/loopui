#pragma once

#include "loopui/pch.h"
#include "harness/platform.h"
#include "loopui/platform/filesystem/filesystem.h"
#include <chrono>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace LoopTest
{
    inline u32 g_checks = 0;
    inline u32 g_failures = 0;
    inline const char* g_currentCase = "";

    inline void Expect(bool condition, const char* what)
    {
        ++g_checks;
        if (condition) return;
        ++g_failures;
        if (g_currentCase && g_currentCase[0]) printf("FAIL %s: %s\n", g_currentCase, what);
        else printf("FAIL %s\n", what);
    }

    inline void Check(bool condition, const char* expr, int line)
    {
        ++g_checks;
        if (condition) return;
        ++g_failures;
        printf("FAIL %s:%d: %s\n", g_currentCase, line, expr);
    }

    inline const SChar* Wide(SArena* arena, const char* text)
    {
        const u32 length = (u32)strlen(text);
        const u32 units = SStr_FromUtf8(text, length, nullptr, 0);
        auto* wide = (SChar*)SArena_Alloc(arena, ((size_t)units + 1) * sizeof(SChar), alignof(SChar));
        SStr_FromUtf8(text, length, wide, units);
        wide[units] = 0;
        return wide;
    }

    inline bool MatchesFilter(const char* name, const char* filter)
    {
        if (!filter || !*filter) return true;
        const size_t filterLen = strlen(filter);
        for (const char* p = name; *p; ++p)
        {
            size_t i = 0;
            while (i < filterLen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)filter[i])) ++i;
            if (i == filterLen) return true;
        }
        return false;
    }

    struct TempDir
    {
        SChar Path[FileSystem::MaxPathLength] = {};
        bool Ready = false;

        explicit TempDir(const SChar* tag)
        {
            SChar temp[FileSystem::MaxPathLength], name[96];
            SStr_Format(name, S("loopui-test-%s-%llu"), tag, (unsigned long long)Harness::Platform::CurrentProcessID());
            Ready = Harness::Platform::TempDirectory(temp, FileSystem::MaxPathLength)
                && FileSystem::JoinPath(temp, name, Path, FileSystem::MaxPathLength)
                && (!FileSystem::Exists(Path) || Harness::Platform::RemoveTree(Path)) && FileSystem::MakeDirectory(Path);
        }

        ~TempDir()
        {
            if (Path[0]) Harness::Platform::RemoveTree(Path);
        }

        TempDir(const TempDir&) = delete;
        TempDir& operator=(const TempDir&) = delete;

        bool Reset() const
        {
            if (!Path[0]) return false;
            Harness::Platform::RemoveTree(Path);
            return FileSystem::MakeDirectory(Path);
        }

        bool Join(const SChar* child, SChar* outPath, u32 capacity) const { return FileSystem::JoinPath(Path, child, outPath, capacity); }
    };

    struct Case
    {
        const char* Name;
        void (*Run)();
    };

    inline int RunCases(const Case* cases, u32 count, const char* filter = nullptr)
    {
        u32 ran = 0;
        u32 failed = 0;
        for (u32 i = 0; i < count; ++i)
        {
            if (!MatchesFilter(cases[i].Name, filter)) continue;
            ++ran;
            g_currentCase = cases[i].Name;
            const u32 before = g_failures;
            const auto start = std::chrono::steady_clock::now();
            cases[i].Run();
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
            const bool passed = g_failures == before;
            if (!passed) ++failed;
            printf("%s %s (%lld ms)\n", passed ? "pass" : "FAIL", cases[i].Name, (long long)ms);
        }
        g_currentCase = "";
        printf("%u of %u tests failed (%u checks)\n", failed, ran, g_checks);
        return failed ? 1 : 0;
    }
}
