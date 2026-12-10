#include "loopui/pch.h"
#include "harness/cli/cli.h"

namespace Harness::Cli
{
    namespace
    {
        void AwaitChange(const Sources& sources)
        {
            u64 stamp = sources.Built;
            while (stamp == sources.Built)
            {
                Platform::Pause(250);
                stamp = Scan(sources).Stamp;
            }
            for (;;)
            {
                Platform::Pause(150);
                const u64 next = Scan(sources).Stamp;
                if (next == stamp) return;
                stamp = next;
            }
        }

        struct StartOptions
        {
            const SChar* App = nullptr;
            const SChar* Script = nullptr;
            const SChar* DataDirectory = nullptr;
            bool View = false;
            bool Restart = false;
            BuildOptions Build = {};
            LaunchOptions Launch = {};
        };

        bool SamePath(const SChar* a, const SChar* b)
        {
            if (!a || !b || !a[0] || !b[0]) return false;
            u32 lenA = SStr_Length(a);
            u32 lenB = SStr_Length(b);
            while (lenA > 1 && (a[lenA - 1] == u'/' || a[lenA - 1] == u'\\')) --lenA;
            while (lenB > 1 && (b[lenB - 1] == u'/' || b[lenB - 1] == u'\\')) --lenB;
            if (lenA != lenB) return false;
            for (u32 i = 0; i < lenA; ++i)
            {
                SChar ca = a[i] == u'\\' ? u'/' : a[i];
                SChar cb = b[i] == u'\\' ? u'/' : b[i];
#if S_PLATFORM_WINDOWS
                ca = SChar_ToLowerAscii(ca);
                cb = SChar_ToLowerAscii(cb);
#endif
                if (ca != cb) return false;
            }
            return true;
        }

        void ClearError()
        {
            g_error = nullptr;
            g_transport = false;
            g_details = Json::MakeNull();
        }

        bool InheritSessionLaunch(const SChar* executable, const StartOptions& options, const SChar** dataDirectory,
            LaunchOptions* launch, bool* view)
        {
            const bool same = g_session.Exists && Is(g_session.Executable, executable);
            *dataDirectory = options.DataDirectory ? options.DataDirectory
                : same && g_session.DataDirectory[0] ? g_session.DataDirectory : nullptr;
            // What the command line doesn't set, the same app keeps from its last start.
            *launch = options.Launch;
            if (same)
            {
                const LaunchOptions& kept = g_session.Launch;
                if (!launch->Size.Width) launch->Size = kept.Size;
                if (!launch->Scale) launch->Scale = kept.Scale;
                if (launch->Theme == ThemeChoice::Unset) launch->Theme = kept.Theme;
                if (!launch->Clock) launch->Clock = kept.Clock;
                launch->ReducedMotion = launch->ReducedMotion || kept.ReducedMotion;
            }
            *view = options.View || (same && g_session.View);
            g_openView = *view;
            return same;
        }

        bool LaunchUnchanged(const StartOptions& options, const LaunchOptions& launch)
        {
            const LaunchOptions& kept = g_session.Launch;
            return (!options.DataDirectory || Is(options.DataDirectory, g_session.DataDirectory))
                && launch.Size.Width == kept.Size.Width && launch.Size.Height == kept.Size.Height
                && launch.Scale == kept.Scale
                && launch.Theme == kept.Theme
                && (launch.Clock == kept.Clock || (launch.Clock && kept.Clock && Is(launch.Clock, kept.Clock)))
                && launch.ReducedMotion == kept.ReducedMotion;
        }

        bool ParseStartOptions(StartOptions* options, bool allowLoop)
        {
            *options = {};
            if (!ParseBuildOptions(&options->Build) || !ParseLaunchOptions(&options->Launch)) return false;
            options->App = g_positionalCount ? g_positionals[0] : nullptr;
            options->Script = allowLoop ? g_values[OScript] : nullptr;
            options->DataDirectory = g_values[ODataDir];
            options->View = Has(OView);
            options->Restart = Has(ORestart);
            if (allowLoop && Has(OScript) && Is(g_values[OScript], S("-")))
                return Invalid(S("--script takes a file: start runs the script after every build."));
            if (allowLoop && Has(OWatch) && options->Build.NoBuild)
                return Invalid(S("--watch cannot be used with --no-build."));
            if (options->App && IsPath(options->App))
            {
                if ((allowLoop && Has(OWatch)) || options->Restart || options->Build.HasConfig || options->Build.HasArch
                    || options->Build.ReleaseHarness || options->Build.Sdk)
                    return Invalid(S("Starting an executable path does not build, so build options cannot be used."));
            }
            return true;
        }

        void RunStart(const StartOptions& options, Sources* sources)
        {
            SChar executable[c_maxPath];
            const SChar* app = options.App;
            const SChar* name = nullptr;
            const SChar* hotModule = nullptr;
            const SChar* hotLibrary = nullptr;
            const BuildOptions& build = options.Build;

            if (!LoadSession()) return;

            // Raw executable path: verify staleness and launch directly without building.
            if (app && IsPath(app))
            {
                g_openView = options.View;
                if (ResolveApp(app, executable, &name) && CheckBuilt(executable))
                    StartApp(name, executable, options.DataDirectory, options.View, options.Launch);
                return;
            }

            Project project;
            FindProject(&project);
            const SChar* manifestConfig = build.HasConfig ? build.Config : (project.Found ? S("Debug") : nullptr);
            const SChar* manifestArch = build.HasArch ? build.Arch : nullptr;

            if (!app)
            {
                if (g_session.Exists && g_session.App[0])
                {
                    if (project.Found && project.App[0])
                    {
                        const bool known = !SStr_CompareIgnoreCaseAscii(g_session.App, project.App)
                            || HasManifestApp(LoadManifest(manifestConfig, manifestArch), g_session.App);
                        app = known ? g_session.App : project.App;
                    }
                    else app = g_session.App;
                }
                else if (project.Found && project.App[0]) app = project.App;
                else
                {
                    Invalid(S("Name the app to start: this session has not run one and no loopui.json was found."));
                    return;
                }
            }

            if (build.IsRelease && !build.NoBuild && project.Found && !build.ReleaseHarness)
            {
                Invalid(S("Release builds leave the harness out by default. Pass --release-harness with --config Release to build and "
                          "start a harness-enabled Release binary, or --no-build to start an existing one."));
                return;
            }

            // --no-build: resolve from the existing manifest, check staleness, and launch.
            if (build.NoBuild)
            {
                const Manifest manifest = LoadManifest(manifestConfig, manifestArch);
                if (!FindApp(manifest, app, true, executable, &name, nullptr) || !CheckBuilt(executable, &manifest)) return;
                const SChar* dataDirectory = nullptr;
                LaunchOptions launch = {};
                bool view = false;
                InheritSessionLaunch(executable, options, &dataDirectory, &launch, &view);
                StartApp(name, executable, dataDirectory, view, launch);
                return;
            }

            // Default: build (or hot-reload if running and only app sources changed) and launch.
            Manifest manifest;
            u32 elapsedMs = 0;
            bool prebuilt = false;
            bool foundApp = false;
            bool ok = true;
            if (project.Found)
            {
                SChar sdkDir[c_maxPath], sdkVer[64], sdkSha[65];
                ok = ResolveSdk(&project, build.Sdk, true, sdkDir, sdkVer, sdkSha);
                if (ok)
                {
                    manifest = LoadManifest(build.Config, build.Arch);
                    const bool manifestReady = SamePath(manifest.Root, sdkDir)
                        && Json::IsArray(&manifest.Build) && manifest.Build.ArrayValue.Count > 0;
                    if (manifestReady && !build.IsRelease)
                    {
                        if (FindApp(manifest, app, true, executable, &name, nullptr, &hotModule, &hotLibrary))
                        {
                            if (hotModule && hotModule[0] && hotLibrary && hotLibrary[0])
                                foundApp = true;
                        }
                        else ClearError();
                    }
                    if (!foundApp)
                    {
                        StopApp();
                        g_frame = 0;
                        const u64 buildStarted = Platform::FileTimeNow();
                        ok = BuildProject(project, build.Sdk, build.Config, build.Arch, build.ReleaseHarness, !build.IsRelease, app, false,
                            false, &elapsedMs);
                        prebuilt = ok;
                        if (ok)
                        {
                            manifest = LoadManifest(build.Config, build.Arch);
                            foundApp = FindApp(manifest, app, true, executable, &name, nullptr, &hotModule, &hotLibrary);
                            if (foundApp && Platform::ModifiedTime(executable) < buildStarted)
                                Platform::SetModifiedTime(executable, buildStarted);
                        }
                    }
                }
            }
            else
            {
                manifest = LoadManifest(manifestConfig, manifestArch);
                foundApp = FindApp(manifest, app, false, executable, &name, nullptr, &hotModule, &hotLibrary);
            }

            if (!ok || !foundApp) return;

            if (sources)
            {
                FindSources(manifest, name, sources);
                sources->Built = Scan(*sources).Stamp;
            }
            const SChar* dataDirectory = nullptr;
            LaunchOptions launch = {};
            bool view = false;
            const bool same = InheritSessionLaunch(executable, options, &dataDirectory, &launch, &view);

            const bool canHotReload = !prebuilt && !options.Restart && !build.IsRelease && same
                && hotModule && hotModule[0] && hotLibrary && hotLibrary[0]
                && LaunchUnchanged(options, launch) && g_session.Pid && ProcessAlive(g_session.Pid)
                && !FrameworkChanged(manifest, executable);

            bool ready = false;
            if (canHotReload)
            {
                const u64 buildStarted = Platform::FileTimeNow();
                if (Build(manifest, hotModule, hotLibrary, &elapsedMs))
                {
                    if (Platform::ModifiedTime(executable) < buildStarted)
                        Platform::SetModifiedTime(executable, buildStarted);
                    ready = ReloadApp(hotLibrary);
                    if (!ready)
                    {
                        ClearError();
                        StopApp();
                        g_frame = 0;
                        ready = StartApp(name, executable, dataDirectory, view, launch);
                    }
                }
            }
            else
            {
                if (!prebuilt)
                {
                    StopApp();
                    g_frame = 0;
                }
                const bool built = prebuilt || Build(manifest, name, executable, &elapsedMs);
                if (built) ready = StartApp(name, executable, dataDirectory, view, launch);
            }

            if (ready)
            {
                Set(&g_result, S("buildMs"), Json::MakeNumber(elapsedMs));
                AddCompilerWarnings(&g_result);
            }
        }
    }

    void StartInScript()
    {
        StartOptions options;
        if (ParseStartOptions(&options, false)) RunStart(options, nullptr);
    }

    int StartCmd(const Platform::Arguments& arguments)
    {
        Reset();
        const u32 allowed = Bit(ONoBuild) | Bit(ORestart) | Bit(OScript) | Bit(OWatch) | Bit(ODataDir) | Bit(OView)
            | c_buildOptions | c_launchOptions;
        StartOptions options;
        if (!Parse(arguments, allowed, 0, 1) || !ParseStartOptions(&options, true)) return Usage();
        const bool watch = Has(OWatch);
        static Sources s_sources;
        for (;;)
        {
            Reset();
            RunStart(options, watch ? &s_sources : nullptr);
            Record(arguments, g_session.Name);
            if (g_openView) OpenView(g_session.Name);
            int code = Emit(0);
            if (!code && options.Script) code = RunLines(options.Script, false);
            Disconnect();
            if (!watch || !s_sources.Count) return code;
            Platform::WriteError("Watching the sources: a change builds and restarts the app. Press Ctrl+C to stop.\n");
            AwaitChange(s_sources);
        }
    }
}
