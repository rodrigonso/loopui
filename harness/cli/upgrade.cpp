#include "loopui/pch.h"
#include "harness/cli/cli.h"

namespace Harness::Cli
{
    namespace
    {
        bool ValidVersion(const SChar* version)
        {
            const u32 length = SStr_Length(version);
            if (!length || length > 64) return false;
            for (u32 i = 0; i < length; ++i)
            {
                const SChar c = version[i];
                const bool allowed = (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || c == u'.' || c == u'-';
                if (!allowed || (!i && c == u'-')) return false;
            }
            return true;
        }

        const SChar* NewestRelease(const SChar* tags)
        {
            for (SChar* line = Copy(&g_arena, tags, SStr_Length(tags)); *line;)
            {
                SChar* end = line;
                while (*end && *end != u'\n') ++end;
                const bool last = !*end;
                *end = 0;
                if (end > line && end[-1] == u'\r') end[-1] = 0;
                if (IsReleaseTag(line)) return line;
                if (last) break;
                line = end + 1;
            }
            return S("");
        }

        void Normalize(SChar* path)
        {
            for (; *path; ++path)
                if (*path == u'\\') *path = u'/';
        }

        const SChar* SubmodulePath(const SChar* app, const SChar* root)
        {
            SChar* appPath = Copy(&g_arena, app, SStr_Length(app));
            SChar* rootPath = Copy(&g_arena, root, SStr_Length(root));
            Normalize(appPath);
            Normalize(rootPath);
            const u32 length = SStr_Length(appPath);
            if (StartsWith(rootPath, appPath) && rootPath[length] == u'/' && rootPath[length + 1]) return rootPath + length + 1;
            return rootPath;
        }

        Json::Value Pin(const SChar* commit, const SChar* release)
        {
            auto pin = Object();
            if (release[0]) Set(&pin, S("release"), Text(release));
            Set(&pin, S("commit"), Text(commit));
            return pin;
        }

        bool ChangelogLink(const SChar* root, const SChar* tag, SChar* link, u32 capacity)
        {
            const SChar* url = S("");
            const SChar* remote[] = { S("-C"), root, S("remote"), S("get-url"), S("origin") };
            if (Git(remote, &url) || !StartsWith(url, S("https://github.com/"))) return false;
            SChar* base = Copy(&g_arena, url, SStr_Length(url));
            if (EndsWith(base, S(".git"))) base[SStr_Length(base) - 4] = 0;
            return SStr_Format(link, capacity, S("%s/blob/%s/CHANGELOG.md"), base, tag) < capacity - 1;
        }

        bool UpgradeApp(const SChar* requested)
        {
            const Manifest manifest = LoadManifest();
            SChar root[c_maxPath];
            if (!manifest.Root[0] || !Platform::FullPath(manifest.Root, root, c_maxPath))
            {
                Detail(S("message"), Text(S("loopui-apps.json names no LoopUI checkout. Build the app with tools/build first.")));
                return FailTransport(S("loopui_missing"));
            }

            const SChar* app = S("");
            const SChar* superproject[] = { S("-C"), root, S("rev-parse"), S("--show-superproject-working-tree") };
            if (!RequireGit(superproject, &app, S("LoopUI must be a git checkout."))) return false;
            if (!app[0])
            {
                Detail(S("path"), Text(root));
                Detail(S("message"), Text(S("This LoopUI is not a submodule of an app. Run upgrade with the loopui CLI an app's build made.")));
                return FailTransport(S("not_a_submodule"));
            }

            const SChar* output = S("");
            const SChar* status[] = { S("-C"), root, S("status"), S("--porcelain") };
            if (!RequireGit(status, &output, S("Could not read the state of LoopUI's checkout."))) return false;
            if (output[0])
            {
                Detail(S("path"), Text(root));
                Detail(S("message"), Text(S("LoopUI's checkout in the app has changes of its own. Commit or discard them first.")));
                return FailTransport(S("loopui_modified"));
            }

            const SChar* fetch[] = { S("-C"), root, S("fetch"), S("-q"), S("--tags"), S("--force"), S("origin") };
            if (!RequireGit(fetch, &output, S("Could not fetch LoopUI's releases from its origin."))) return false;

            const SChar* tag = S("");
            if (requested)
            {
                SChar* named = (SChar*)SArena_Alloc(&g_arena, ((size_t)SStr_Length(requested) + 2) * sizeof(SChar), alignof(SChar));
                named[0] = u'v';
                SStr_Copy(named + 1, SStr_Length(requested) + 1, requested[0] == u'v' ? requested + 1 : requested);
                tag = named;
            }
            else
            {
                const SChar* list[] = { S("-C"), root, S("tag"), S("--list"), S("v*"), S("--sort=-v:refname") };
                if (!RequireGit(list, &output, S("Could not list LoopUI's releases."))) return false;
                tag = NewestRelease(output);
                if (!tag[0])
                {
                    Detail(S("message"), Text(S("LoopUI has no releases yet: no vX.Y.Z tag.")));
                    return FailTransport(S("no_release"));
                }
            }

            SChar reference[128];
            SStr_Format(reference, S("refs/tags/%s^{commit}"), tag);
            const SChar* target = S("");
            const SChar* resolve[] = { S("-C"), root, S("rev-parse"), S("-q"), S("--verify"), reference };
            if (Git(resolve, &target) || !target[0])
            {
                Detail(S("release"), Text(tag));
                Detail(S("message"), Text(S("LoopUI has no release with that version.")));
                return FailTransport(S("unknown_release"));
            }

            const SChar* current = S("");
            const SChar* head[] = { S("-C"), root, S("rev-parse"), S("HEAD") };
            if (!RequireGit(head, &current, S("Could not read LoopUI's commit."))) return false;
            const SChar* currentRelease = ReleaseTagAt(root, current);
            const bool changed = SStr_Compare(current, target) != 0;

            if (changed)
            {
                const SChar* checkout[] = { S("-C"), root, S("checkout"), S("-q"), S("--detach"), tag };
                if (!RequireGit(checkout, &output, S("Could not check out the release in LoopUI's checkout."))) return false;
                const SChar* stage[] = { S("-C"), app, S("add"), S("--"), SubmodulePath(app, root) };
                if (!RequireGit(stage, &output, S("Could not stage the new LoopUI commit in the app."))) return false;
            }

            g_result = Object();
            Set(&g_result, S("app"), Text(app));
            Set(&g_result, S("from"), Pin(current, currentRelease));
            Set(&g_result, S("to"), Pin(target, tag));
            Set(&g_result, S("changed"), Json::MakeBool(changed));
            SChar link[1024];
            if (ChangelogLink(root, tag, link, 1024)) Set(&g_result, S("changelog"), Text(link));
            if (changed)
                Set(&g_result, S("next"),
                    Text(S("Build LoopUI, the loopui CLI and the app again and run the tests: tools/build.ps1 -Test, or tools/build.sh --test. "
                           "Commit extern/loopui when they pass.")));
            return true;
        }
    }

    int Upgrade(const Platform::Arguments& arguments)
    {
        Reset();
        bool valid = Parse(arguments, 0, 0, 1);
        if (valid && g_positionalCount && !ValidVersion(g_positionals[0]))
        {
            Detail(S("version"), Text(g_positionals[0]));
            valid = Invalid(S("A version is a release's number, such as 0.2.0 or v0.2.0."));
        }
        if (!valid) return Usage();
        UpgradeApp(g_positionalCount ? g_positionals[0] : nullptr);
        return Emit(0);
    }
}
