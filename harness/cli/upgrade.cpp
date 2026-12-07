#include "loopui/pch.h"
#include "harness/cli/cli.h"

namespace Harness::Cli
{
    namespace
    {
        bool UpgradeApp(const SChar* requested)
        {
            Project project;
            if (!FindProject(&project))
            {
                Detail(S("message"), Text(S("No loopui.json found in this directory or any parent. Run upgrade inside a LoopUI app.")));
                return FailTransport(S("no_project"));
            }

            const SChar* tag = nullptr;
            if (requested)
            {
                SChar* named = (SChar*)SArena_Alloc(&g_arena, ((size_t)SStr_Length(requested) + 2) * sizeof(SChar), alignof(SChar));
                named[0] = u'v';
                SStr_Copy(named + 1, SStr_Length(requested) + 1, StripLeadingV(requested));
                tag = named;
            }
            else if (!FetchLatestRelease(&tag))
            {
                return false;
            }

            const SChar* targetVersion = StripLeadingV(tag);
            SChar sdkDir[c_maxPath] = {}, sha256[65] = {};
            bool alreadyInstalled = false;
            if (!InstallSdk(targetVersion, nullptr, sdkDir, sha256, &alreadyInstalled)) return false;

            const bool changed = SStr_Compare(project.SdkVersion, targetVersion) != 0
                || SStr_CompareIgnoreCaseAscii(project.SdkSha256, sha256) != 0 || project.SdkPath[0] != 0;

            if (changed)
            {
                auto root = Object();
                Set(&root, S("app"), Text(project.App));
                auto sdk = Object();
                Set(&sdk, S("version"), Text(targetVersion));
                if (sha256[0]) Set(&sdk, S("sha256"), Text(sha256));
                Set(&root, S("sdk"), sdk);

                u32 length = 0;
                const char* bytes = Protocol::Encode(&g_arena, root, &length, true);
                if (!FileSystem::WriteEntireFileAtomic(project.File, bytes, length))
                {
                    Detail(S("file"), Text(project.File));
                    Detail(S("message"), Text(S("Could not write loopui.json.")));
                    return FailTransport(S("write_failed"));
                }
            }

            auto from = Object();
            if (project.SdkVersion[0]) Set(&from, S("version"), Text(project.SdkVersion));
            if (project.SdkSha256[0]) Set(&from, S("sha256"), Text(project.SdkSha256));
            if (project.SdkPath[0]) Set(&from, S("path"), Text(project.SdkPath));

            auto to = Object();
            Set(&to, S("version"), Text(targetVersion));
            if (sha256[0]) Set(&to, S("sha256"), Text(sha256));
            Set(&to, S("path"), Text(sdkDir));

            g_result = Object();
            Set(&g_result, S("app"), Text(project.App));
            Set(&g_result, S("root"), Text(project.Root));
            Set(&g_result, S("cliVersion"), Text(c_version));
            Set(&g_result, S("from"), from);
            Set(&g_result, S("to"), to);
            Set(&g_result, S("changed"), Json::MakeBool(changed));
            SChar link[512];
            SStr_Format(link, S("https://github.com/%s/blob/%s/CHANGELOG.md"), c_repo, tag);
            Set(&g_result, S("changelog"), Text(link));
            if (CompareSemver(c_version, targetVersion) < 0)
            {
                auto warnings = Json::MakeArray(&g_arena, 1);
                SChar msg[512];
                SStr_Format(msg,
                    S("The installed loopui CLI is v%s, which is older than SDK v%s (`upgrade` updates the project SDK only). Update the CLI with: %s"),
                    c_version, targetVersion, CliUpgradeCommand());
                Json::ArrayPush(&g_arena, &warnings, Text(msg));
                Set(&g_result, S("warnings"), warnings);
            }
            if (changed)
                Set(&g_result, S("next"), Text(S("Run `loopui test` to rebuild with the new SDK and verify your tests. Commit loopui.json when they pass.")));
            return true;
        }
    }

    int Upgrade(const Platform::Arguments& arguments)
    {
        Reset();
        bool valid = Parse(arguments, 0, 0, 1);
        if (valid && g_positionalCount && !ValidVersionString(g_positionals[0]))
        {
            Detail(S("version"), Text(g_positionals[0]));
            valid = Invalid(S("A version is a release's number, such as 0.2.0 or v0.2.0."));
        }
        if (!valid) return Usage();
        UpgradeApp(g_positionalCount ? g_positionals[0] : nullptr);
        return Emit(0);
    }
}
