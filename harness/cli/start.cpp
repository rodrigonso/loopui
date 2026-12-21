#include "loopui/pch.h"
#include "harness/cli/cli.h"

namespace Harness::Cli
{
    namespace
    {
        struct StartOptions
        {
            const SChar* App = nullptr;
            const SChar* Script = nullptr;
            const SChar* DataDirectory = nullptr;
            bool Restart = false;
            BuildOptions Build = {};
            LaunchOptions Launch = {};
        };

        void ClearError()
        {
            g_error = nullptr;
            g_transport = false;
            g_details = Json::MakeNull();
        }

        bool InheritSessionLaunch(const SChar* executable, const StartOptions& options, const SChar** dataDirectory,
            LaunchOptions* launch)
        {
            const bool same = g_session.Exists() && Is(g_session.Executable, executable);
            *dataDirectory = options.DataDirectory ? options.DataDirectory
                : same && g_session.DataDirectory[0] ? g_session.DataDirectory : nullptr;
            // What the command line doesn't set, the same app keeps from its last start.
            *launch = options.Launch;
            if (same) launch->Inherit(g_session.Launch);
            return same;
        }

        bool LaunchUnchanged(const StartOptions& options, const LaunchOptions& launch)
        {
            return (!options.DataDirectory || Is(options.DataDirectory, g_session.DataDirectory)) && launch == g_session.Launch;
        }

        bool ParseStartOptions(StartOptions* options)
        {
            *options = {};
            if (!ParseBuildOptions(&options->Build)) return false;
            if (const SChar* error = options->Launch.Parse(g_values)) return Invalid(error);
            options->App = g_positionalCount ? g_positionals[0] : nullptr;
            options->Script = g_values[OScript];
            options->DataDirectory = g_values[ODataDir];
            options->Restart = Has(ORestart);
            if (Has(OScript) && Is(g_values[OScript], S("-")))
                return Invalid(S("--script takes a file."));
            if (options->App && IsPath(options->App))
            {
                if (options->Restart || options->Build.HasConfig || options->Build.HasArch || options->Build.Sdk)
                    return Invalid(S("Starting an executable path does not build, so build options cannot be used."));
            }
            return true;
        }

        void RunStart(const StartOptions& options)
        {
            SChar executable[c_maxPath];
            const SChar* app = options.App;
            const SChar* name = nullptr;
            const SChar* hotModule = nullptr;
            const SChar* hotLibrary = nullptr;
            const BuildOptions& build = options.Build;

            if (!LoadSession()) return;
            if (g_session.Attached())
            {
                Invalid(S("Detach from the window before starting an offscreen session."));
                return;
            }

            // Raw executable path: verify staleness and launch directly without building.
            if (app && IsPath(app))
            {
                if (ResolveBuiltApp(LoadManifest(), app, executable, &name))
                    StartApp(name, executable, options.DataDirectory, options.Launch);
                return;
            }

            Project project;
            FindProject(&project);

            if (!app)
            {
                if (g_session.Exists() && g_session.App[0])
                {
                    if (project.Found && project.App[0])
                    {
                        const bool known = !SStr_CompareIgnoreCaseAscii(g_session.App, project.App)
                            || HasManifestApp(LoadManifest(project, build), g_session.App);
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

            // --no-build: resolve from the existing manifest, check staleness, and launch.
            if (build.NoBuild)
            {
                if (!ResolveBuiltApp(LoadManifest(project, build), app, executable, &name)) return;
                const SChar* dataDirectory = nullptr;
                LaunchOptions launch = {};
                InheritSessionLaunch(executable, options, &dataDirectory, &launch);
                StartApp(name, executable, dataDirectory, launch);
                return;
            }

            // Default: build (or hot-reload if running and only app sources changed) and launch.
            Manifest manifest;
            BuildTiming timing;
            bool prebuilt = false;
            if (project.Found)
            {
                SChar sdkDir[c_maxPath];
                if (!ResolveProjectBuild(project, build, sdkDir, &manifest)) return;
                if (!HasManifestApp(manifest, app))
                {
                    if (!StopApp()) return;
                    g_frame = 0;
                    if (!BuildWithScript(project.Root, sdkDir, build, app, &timing)) return;
                    prebuilt = true;
                    manifest = LoadManifest(project, build);
                }
            }
            else manifest = LoadManifest(project, build);

            if (!FindApp(manifest, app, prebuilt, executable, &name, nullptr, &hotModule, &hotLibrary)
                || !CheckProtocol(manifest.ProtocolVersion))
            {
                if (prebuilt) DiscardBuildOutput();
                return;
            }

            const SChar* projectRoot = project.Found ? project.Root : nullptr;
            const SChar* dataDirectory = nullptr;
            LaunchOptions launch = {};
            const bool same = InheritSessionLaunch(executable, options, &dataDirectory, &launch);

            const bool canHotReload = !prebuilt && !options.Restart && !build.IsRelease && same
                && hotModule && hotModule[0] && hotLibrary && hotLibrary[0]
                && LaunchUnchanged(options, launch) && g_session.Pid && ProcessAlive(g_session.Pid)
                && !FrameworkChanged(manifest, executable);

            bool ready = false;
            if (canHotReload)
            {
                if (Build(manifest, hotModule, &timing, projectRoot))
                {
                    timing.MarkCurrent(hotLibrary);
                    timing.MarkCurrent(executable);
                    ready = ReloadApp(hotLibrary);
                    if (!ready)
                    {
                        ClearError();
                        if (!StopApp()) return;
                        g_frame = 0;
                        ready = StartApp(name, executable, dataDirectory, launch);
                    }
                }
            }
            else
            {
                if (!prebuilt)
                {
                    if (!StopApp()) return;
                    g_frame = 0;
                }
                if (prebuilt || Build(manifest, name, &timing, projectRoot))
                {
                    timing.MarkCurrent(executable);
                    ready = StartApp(name, executable, dataDirectory, launch);
                }
            }

            if (ready)
            {
                Set(&g_result, S("buildMs"), Json::MakeNumber(timing.ElapsedMs));
                AddCompilerWarnings(&g_result);
            }
            else DiscardBuildOutput();
        }
    }

    void StartInScript()
    {
        StartOptions options;
        if (ParseStartOptions(&options)) RunStart(options);
    }

    int StartCmd(const Platform::Arguments& arguments)
    {
        Reset();
        const u32 allowed = Bit(ONoBuild) | Bit(ORestart) | Bit(OScript) | Bit(ODataDir)
            | c_buildOptions | c_launchOptions;
        StartOptions options;
        if (!Parse(arguments, allowed, 0, 1) || !ParseStartOptions(&options)) return Usage();
        RunStart(options);
        Record(arguments, g_session.Name);
        int code = Emit(0);
        if (!code && options.Script) code = RunLines(options.Script, false);
        Disconnect();
        return code;
    }
}
