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
            LaunchOptions Launch = {};
        };

        int DevCycle(const Platform::Arguments& arguments, const DevOptions& options, Sources* sources)
        {
            Reset();
            SChar executable[c_maxPath];
            const SChar* app = options.App;
            const SChar* name = nullptr;
            const SChar* directory = S("");
            Project project;
            FindProject(&project);
            bool ok = LoadSession();
            if (ok && !app)
            {
                if (g_session.Exists && g_session.App[0]) app = g_session.App;
                else if (project.Found && project.App[0]) app = project.App;
                else ok = Invalid(S("Name the app to build: this session has not run one."));
            }
            if (ok && IsPath(app)) ok = Invalid(S("dev builds an app, so it takes the app's name rather than a path."));
            Manifest manifest;
            u32 elapsedMs = 0;
            bool prebuilt = false;
            if (ok && project.Found)
            {
                // Always build via BuildProject so loopui.json SDK changes take effect immediately.
                StopApp();
                g_frame = 0;
                const u64 buildStarted = Platform::FileTimeNow();
                ok = BuildProject(project, nullptr, S("Debug"), nullptr, false, app, false, false, &elapsedMs);
                prebuilt = ok;
                if (ok)
                {
                    manifest = LoadManifest();
                    if (FindApp(manifest, app, true, executable, &name, &directory) && Platform::ModifiedTime(executable) < buildStarted)
                        Platform::SetModifiedTime(executable, buildStarted);
                }
            }
            else if (ok)
            {
                manifest = LoadManifest();
            }
            if (ok && (prebuilt || FindApp(manifest, app, false, executable, &name, &directory)))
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
                g_openConsole = console;
                if (!prebuilt)
                {
                    StopApp();
                    g_frame = 0;
                }
                const bool built = prebuilt || Build(manifest, name, executable, &elapsedMs);
                if (built && StartApp(name, executable, dataDirectory, console, launch))
                {
                    Set(&g_result, S("buildMs"), Json::MakeNumber(elapsedMs));
                    AddCompilerWarnings(&g_result);
                }
            }
            Record(arguments, g_session.Name);
            if (g_openConsole) OpenConsole(g_session.Name);
            int code = Emit(0);
            if (!code && options.Script) code = RunLines(options.Script, false);
            return code;
        }
    }

    int Dev(const Platform::Arguments& arguments)
    {
        Reset();
        DevOptions options;
        bool valid = Parse(arguments, Bit(OSession) | Bit(OScript) | Bit(OWatch) | Bit(ODataDir) | Bit(OConsole) | c_launchOptions, 0, 1);
        if (valid) valid = ParseLaunchOptions(&options.Launch);
        if (valid && Has(OScript) && Is(g_values[OScript], S("-")))
            valid = Invalid(S("--script takes a file: dev runs the script after every build."));
        if (!valid) return Usage();
        // The command line outlives each cycle; what a cycle parses or loads does not.
        options.App = g_positionalCount ? g_positionals[0] : nullptr;
        options.Script = g_values[OScript];
        options.DataDirectory = g_values[ODataDir];
        options.Console = Has(OConsole);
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
