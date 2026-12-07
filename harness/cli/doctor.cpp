#include "loopui/pch.h"
#include "harness/cli/cli.h"

namespace Harness::Cli
{
    namespace
    {
        const SChar* FirstLine(const SChar* text)
        {
            if (!text || !text[0]) return S("");
            u32 len = 0;
            while (text[len] && text[len] != u'\n' && text[len] != u'\r') ++len;
            return Copy(&g_arena, text, len);
        }

        Json::Value ProbeTool(const SChar* const* args, u32 count, const SChar* missingHint, Json::Value* issues)
        {
            const SChar* output = S("");
            const int code = RunCommand(args, count, &output, 15000);
            auto entry = Object();
            const bool ok = code == 0;
            Set(&entry, S("ok"), Json::MakeBool(ok));
            if (ok && output[0]) Set(&entry, S("version"), Text(FirstLine(output)));
            if (!ok && missingHint) Json::ArrayPush(&g_arena, issues, Text(missingHint));
            return entry;
        }
    }

    int Doctor(const Platform::Arguments& arguments)
    {
        Reset();
        if (!Parse(arguments, 0, 0, 0)) return Usage();

        auto tools = Object();
        auto issues = Json::MakeArray(&g_arena, 8);

        {
            const SChar* a[] = { S("git"), S("--version") };
            Set(&tools, S("git"), ProbeTool(a, 2, S("git not found on PATH (optional, needed for `loopui new` git init)."), &issues));
        }
        {
            const SChar* a[] = { S("curl"), S("--version") };
            Set(&tools, S("curl"), ProbeTool(a, 2, S("curl not found on PATH (needed to download SDKs)."), &issues));
        }
        {
            const SChar* a[] = { S("tar"), S("--version") };
            Set(&tools, S("tar"), ProbeTool(a, 2, S("tar not found on PATH (needed to extract SDKs)."), &issues));
        }

#if defined(_WIN32)
        // Check clang-cl via PATH or default LLVM install location.
        {
            const SChar* clangArgs[] = { S("clang-cl"), S("--version") };
            const SChar* out = S("");
            int code = RunCommand(clangArgs, 2, &out, 15000);
            if (code != 0)
            {
                const SChar* fallback[] = { S("C:\\Program Files\\LLVM\\bin\\clang-cl.exe"), S("--version") };
                code = RunCommand(fallback, 2, &out, 15000);
            }
            auto entry = Object();
            Set(&entry, S("ok"), Json::MakeBool(code == 0));
            if (code == 0 && out[0]) Set(&entry, S("version"), Text(FirstLine(out)));
            else Json::ArrayPush(&g_arena, &issues, Text(S("LLVM clang-cl not found. Install LLVM (https://releases.llvm.org/) or set LOOPUI_LLVM_ROOT.")));
            Set(&tools, S("clangCl"), entry);
        }
        {
            const SChar* a[] = { S("cmake"), S("--version") };
            const SChar* out = S("");
            int code = RunCommand(a, 2, &out, 15000);
            if (code != 0)
            {
                const SChar* ps[] = { S("powershell"), S("-NoProfile"), S("-Command"),
                    S("$p = Get-ChildItem \"$env:ProgramFiles\\Microsoft Visual Studio\\*\\*\\Common7\\IDE\\CommonExtensions\\Microsoft\\CMake\\CMake\\bin\\cmake.exe\" -ErrorAction SilentlyContinue | Select-Object -First 1; if ($p) { & $p.FullName --version } else { exit 1 }") };
                code = RunCommand(ps, 4, &out, 15000);
            }
            auto entry = Object();
            Set(&entry, S("ok"), Json::MakeBool(code == 0));
            if (code == 0 && out[0]) Set(&entry, S("version"), Text(FirstLine(out)));
            else Json::ArrayPush(&g_arena, &issues, Text(S("CMake 3.25+ not found. Install CMake or Visual Studio CMake tools.")));
            Set(&tools, S("cmake"), entry);
        }
        {
            const SChar* a[] = { S("ninja"), S("--version") };
            const SChar* out = S("");
            int code = RunCommand(a, 2, &out, 15000);
            if (code != 0)
            {
                const SChar* ps[] = { S("powershell"), S("-NoProfile"), S("-Command"),
                    S("$p = Get-ChildItem \"$env:ProgramFiles\\Microsoft Visual Studio\\*\\*\\Common7\\IDE\\CommonExtensions\\Microsoft\\CMake\\Ninja\\ninja.exe\" -ErrorAction SilentlyContinue | Select-Object -First 1; if ($p) { & $p.FullName --version } else { exit 1 }") };
                code = RunCommand(ps, 4, &out, 15000);
            }
            auto entry = Object();
            Set(&entry, S("ok"), Json::MakeBool(code == 0));
            if (code == 0 && out[0]) Set(&entry, S("version"), Text(FirstLine(out)));
            else Json::ArrayPush(&g_arena, &issues, Text(S("Ninja not found. Install Ninja or Visual Studio CMake tools.")));
            Set(&tools, S("ninja"), entry);
        }
#else
        {
            const SChar* a[] = { S("cmake"), S("--version") };
            Set(&tools, S("cmake"), ProbeTool(a, 2, S("CMake 3.25+ not found on PATH."), &issues));
        }
        {
            const SChar* a[] = { S("ninja"), S("--version") };
            Set(&tools, S("ninja"), ProbeTool(a, 2, S("Ninja not found on PATH."), &issues));
        }
        {
            const SChar* a[] = { S("xcrun"), S("--find"), S("metal") };
            Set(&tools, S("xcodeMetal"), ProbeTool(a, 3, S("Xcode Metal toolchain not found (`xcrun --find metal`). Install Xcode."), &issues));
        }
#endif

        SChar home[c_maxPath] = {}, sdkBase[c_maxPath] = {};
        Platform::HomeDirectory(home, c_maxPath);
        auto sdks = Json::MakeArray(&g_arena, 8);
        if (home[0] && FileSystem::JoinPath(home, S("sdk"), sdkBase, c_maxPath))
        {
            const SChar** dirs = nullptr;
            u32 count = 0;
            if (Platform::ListSubdirectories(sdkBase, &g_arena, &dirs, &count))
            {
                for (u32 i = 0; i < count; ++i)
                    if (dirs[i][0] != u'.') Json::ArrayPush(&g_arena, &sdks, Text(dirs[i]));
            }
        }

        g_result = Object();
        Set(&g_result, S("cliVersion"), Text(c_version));
        Set(&g_result, S("home"), Text(home));
        Set(&g_result, S("tools"), tools);
        Set(&g_result, S("sdks"), sdks);
        Set(&g_result, S("issues"), issues);
        Set(&g_result, S("healthy"), Json::MakeBool(issues.ArrayValue.Count == 0));

        Project project;
        if (FindProject(&project))
        {
            auto proj = Object();
            Set(&proj, S("root"), Text(project.Root));
            if (project.App[0]) Set(&proj, S("app"), Text(project.App));
            if (project.SdkVersion[0]) Set(&proj, S("sdkVersion"), Text(project.SdkVersion));
            if (project.SdkPath[0]) Set(&proj, S("sdkPath"), Text(project.SdkPath));
            Set(&g_result, S("project"), proj);
            if (project.SdkVersion[0] && CompareSemver(c_version, project.SdkVersion) < 0)
            {
                auto warnings = Json::MakeArray(&g_arena, 1);
                SChar msg[512];
                SStr_Format(msg,
                    S("The installed loopui CLI is v%s, which is older than this project's SDK v%s. Update the CLI with: %s"),
                    c_version, project.SdkVersion, CliUpgradeCommand());
                Json::ArrayPush(&g_arena, &warnings, Text(msg));
                Set(&g_result, S("warnings"), warnings);
            }
        }
        return Emit(0);
    }
}
