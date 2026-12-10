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

        struct DevOptions
        {
            const SChar* App = nullptr;
            const SChar* Script = nullptr;
            const SChar* DataDirectory = nullptr;
            bool Console = false;
            bool View = false;
            bool Restart = false;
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

        bool LaunchUnchanged(const DevOptions& options, const LaunchOptions& launch, bool console)
        {
            const LaunchOptions& kept = g_session.Launch;
            return (!options.DataDirectory || Is(options.DataDirectory, g_session.DataDirectory))
                && console == g_session.Console
                && launch.Size.Width == kept.Size.Width && launch.Size.Height == kept.Size.Height
                && launch.Scale == kept.Scale
                && launch.Theme == kept.Theme
                && (launch.Clock == kept.Clock || (launch.Clock && kept.Clock && Is(launch.Clock, kept.Clock)))
                && launch.ReducedMotion == kept.ReducedMotion;
        }

        int DevCycle(const Platform::Arguments& arguments, const DevOptions& options, Sources* sources)
        {
            Reset();
            SChar executable[c_maxPath];
            const SChar* app = options.App;
            const SChar* name = nullptr;
            const SChar* directory = S("");
            const SChar* hotModule = nullptr;
            const SChar* hotLibrary = nullptr;
            Project project;
            FindProject(&project);
            bool ok = LoadSession();
            if (ok && !app)
            {
                if (g_session.Exists && g_session.App[0])
                {
                    if (project.Found && project.App[0])
                    {
                        const bool known = !SStr_CompareIgnoreCaseAscii(g_session.App, project.App)
                            || HasManifestApp(LoadManifest(S("Debug")), g_session.App);
                        app = known ? g_session.App : project.App;
                    }
                    else
                    {
                        app = g_session.App;
                    }
                }
                else if (project.Found && project.App[0]) app = project.App;
                else ok = Invalid(S("Name the app to build: this session has not run one."));
            }
            if (ok && IsPath(app)) ok = Invalid(S("dev builds an app, so it takes the app's name rather than a path."));
            Manifest manifest;
            u32 elapsedMs = 0;
            bool prebuilt = false;
            bool foundApp = false;
            if (ok && project.Found)
            {
                SChar sdkDir[c_maxPath], sdkVer[64], sdkSha[65];
                ok = ResolveSdk(&project, nullptr, true, sdkDir, sdkVer, sdkSha);
                if (ok)
                {
                    manifest = LoadManifest(S("Debug"));
                    bool manifestReady = SamePath(manifest.Root, sdkDir)
                        && Json::IsArray(&manifest.Build) && manifest.Build.ArrayValue.Count > 0;
                    if (manifestReady)
                    {
                        if (FindApp(manifest, app, true, executable, &name, &directory, &hotModule, &hotLibrary))
                        {
                            if (hotModule && hotModule[0] && hotLibrary && hotLibrary[0])
                                foundApp = true;
                        }
                        else
                        {
                            g_error = nullptr;
                            g_transport = false;
                            g_details = {};
                        }
                    }
                    if (!foundApp)
                    {
                        StopApp();
                        g_frame = 0;
                        const u64 buildStarted = Platform::FileTimeNow();
                        ok = BuildProject(project, nullptr, S("Debug"), nullptr, false, true, app, false, false, &elapsedMs);
                        prebuilt = ok;
                        if (ok)
                        {
                            manifest = LoadManifest(S("Debug"));
                            foundApp = FindApp(manifest, app, true, executable, &name, &directory, &hotModule, &hotLibrary);
                            if (foundApp && Platform::ModifiedTime(executable) < buildStarted)
                                Platform::SetModifiedTime(executable, buildStarted);
                        }
                    }
                }
            }
            else if (ok)
            {
                manifest = LoadManifest();
                foundApp = FindApp(manifest, app, false, executable, &name, &directory, &hotModule, &hotLibrary);
            }
            if (ok && foundApp)
            {
                if (sources)
                {
                    FindSources(manifest, directory, sources);
                    sources->Built = Scan(*sources).Stamp;
                }
                const bool same = g_session.Exists && Is(g_session.Executable, executable);
                const SChar* dataDirectory = options.DataDirectory ? options.DataDirectory
                    : same && g_session.DataDirectory[0] ? g_session.DataDirectory : nullptr;
                // What the command line doesn't set, the same app keeps from its last start.
                LaunchOptions launch = options.Launch;
                const LaunchOptions& kept = g_session.Launch;
                if (same)
                {
                    if (!launch.Size.Width) launch.Size = kept.Size;
                    if (!launch.Scale) launch.Scale = kept.Scale;
                    if (launch.Theme == ThemeChoice::Unset) launch.Theme = kept.Theme;
                    if (!launch.Clock) launch.Clock = kept.Clock;
                    launch.ReducedMotion = launch.ReducedMotion || kept.ReducedMotion;
                }
                const bool console = options.Console || (same && g_session.Console);
                const bool view = options.View || (same && g_session.View);
                g_openConsole = console;
                g_openView = view;

                const bool canHotReload = !prebuilt && !options.Restart && same
                    && hotModule && hotModule[0] && hotLibrary && hotLibrary[0]
                    && LaunchUnchanged(options, launch, console) && g_session.Pid && ProcessAlive(g_session.Pid)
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
                            g_error = nullptr;
                            g_transport = false;
                            g_details = {};
                            StopApp();
                            g_frame = 0;
                            ready = StartApp(name, executable, dataDirectory, console, view, launch);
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
                    if (built) ready = StartApp(name, executable, dataDirectory, console, view, launch);
                }

                if (ready)
                {
                    Set(&g_result, S("buildMs"), Json::MakeNumber(elapsedMs));
                    AddCompilerWarnings(&g_result);
                }
            }
            Record(arguments, g_session.Name);
            if (g_openConsole) OpenConsole(g_session.Name);
            if (g_openView) OpenView(g_session.Name);
            int code = Emit(0);
            if (!code && options.Script) code = RunLines(options.Script, false);
            return code;
        }
    }

    int Dev(const Platform::Arguments& arguments)
    {
        Reset();
        DevOptions options;
        bool valid = Parse(arguments, Bit(OSession) | Bit(ORestart) | Bit(OScript) | Bit(OWatch) | Bit(ODataDir) | Bit(OConsole) | Bit(OView) | c_launchOptions, 0, 1);
        if (valid) valid = ParseLaunchOptions(&options.Launch);
        if (valid && Has(OScript) && Is(g_values[OScript], S("-")))
            valid = Invalid(S("--script takes a file: dev runs the script after every build."));
        if (!valid) return Usage();
        // The command line outlives each cycle; what a cycle parses or loads does not.
        options.App = g_positionalCount ? g_positionals[0] : nullptr;
        options.Script = g_values[OScript];
        options.DataDirectory = g_values[ODataDir];
        options.Console = Has(OConsole);
        options.View = Has(OView);
        options.Restart = Has(ORestart);
        const bool watch = Has(OWatch);
        static Sources s_sources;
        for (;;)
        {
            const int code = DevCycle(arguments, options, watch ? &s_sources : nullptr);
            Disconnect();
            if (!watch || !s_sources.Count) return code;
            Platform::WriteError("Watching the sources: a change builds and restarts the app. Press Ctrl+C to stop.\n");
            AwaitChange(s_sources);
        }
    }
}
