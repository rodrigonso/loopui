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

    inline bool Expect(bool condition, const char* what, int line = 0)
    {
        ++g_checks;
        if (condition) return true;
        ++g_failures;
        if (line) printf("FAIL %s:%d: %s\n", g_currentCase, line, what);
        else if (g_currentCase[0]) printf("FAIL %s: %s\n", g_currentCase, what);
        else printf("FAIL %s\n", what);
        return false;
    }

    inline const SChar* Wide(SArena* arena, const char* text)
    {
        const u32 length = (u32)strlen(text);
        auto* wide = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
        wide[SStr_FromUtf8(text, length, wide, length)] = 0;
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
            SChar name[96];
            SStr_Format(name, S("loopui-test-%s-%llu"), tag, (unsigned long long)SCurrentProcessId());
            const SArenaTemp scratch = SArena_BeginScratch();
            const SChar* temp = FileSystem::GetDirectory(scratch.Arena, FileSystem::Directory::Temporary);
            Ready = temp && FileSystem::JoinPath(temp, name, Path, FileSystem::MaxPathLength)
                && (!FileSystem::Exists(Path) || Harness::Platform::RemoveTree(Path)) && FileSystem::MakeDirectory(Path);
            SArena_EndScratch(scratch);
        }

        ~TempDir()
        {
            if (Path[0]) Harness::Platform::RemoveTree(Path);
        }

        TempDir(const TempDir&) = delete;
        TempDir& operator=(const TempDir&) = delete;

        bool Join(const SChar* child, SChar* outPath, u32 capacity) const { return FileSystem::JoinPath(Path, child, outPath, capacity); }
    };

    template <size_t N>
    bool RunChild(const SChar* const (&args)[N], const SChar* output, int* exitCode)
    {
        namespace Platform = Harness::Platform;
        Platform::Process process = {};
        if (!Expect(Platform::Launch(args, N, output, &process), "launch child process")) return false;
        const bool exited = Platform::WaitForExit(process, 60000, exitCode) == Platform::Result::Success;
        if (!exited) Platform::Terminate(process);
        Platform::Release(&process);
        return Expect(exited, "child process exited within 60 seconds");
    }

    struct Case
    {
        const char* Name;
        void (*Run)();
        const char* Suite = nullptr;
    };

    inline bool ReadOption(int argc, char** argv, const char* option, const char*& value)
    {
        for (int i = 1; i < argc; ++i)
        {
            if (strcmp(argv[i], option)) continue;
            if (++i == argc || !argv[i][0] || !strncmp(argv[i], "--", 2))
            {
                fprintf(stderr, "%s requires a value\n", option);
                return false;
            }
            value = argv[i];
        }
        return true;
    }

    struct Runner
    {
        const char* Filter;
        u32 Ran = 0;
        u32 Failed = 0;

        void Run(const char* name, auto test, const char* alias = nullptr)
        {
            if (!MatchesFilter(name, Filter) && !(alias && MatchesFilter(alias, Filter))) return;
            ++Ran;
            g_currentCase = name;
            const u32 before = g_failures;
            const auto start = std::chrono::steady_clock::now();
            test();
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
            const bool passed = g_failures == before;
            if (!passed) ++Failed;
            printf("%s %s (%lld ms)\n", passed ? "pass" : "FAIL", name, (long long)ms);
            g_currentCase = "";
        }

        int Result() const
        {
            if (!Ran)
            {
                fprintf(stderr, "No tests matched --only '%s'\n", Filter ? Filter : "");
                return 1;
            }
            printf("%u of %u tests failed (%u checks)\n", Failed, Ran, g_checks);
            return Failed ? 1 : 0;
        }
    };

    template <size_t N>
    int RunCases(const Case (&cases)[N], const char* filter)
    {
        Runner runner{ filter };
        for (const Case& test : cases) runner.Run(test.Name, test.Run, test.Suite);
        return runner.Result();
    }
}
