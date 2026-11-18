#include "loopui/pch.h"
#include "harness/cli/cli.h"

// dev: the edit loop. Builds the app, starts it again with the data it had and runs a script.
namespace Harness::Cli
{
    namespace
    {
        // Returns once a source file has changed since the last build started, and the changes have stopped.
        void AwaitChange(const Sources& sources)
        {
            u64 stamp = sources.Built;
            while (stamp == sources.Built)
            {
                Platform::Pause(250);
                stamp = Scan(sources).Stamp;
            }
            // An editor or a checkout writes several files in a row.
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
            // Null for the app the session last ran.
            const SChar* App = nullptr;
            const SChar* Script = nullptr;
            const SChar* DataDirectory = nullptr;
            Size32 Size = {};
            bool Console = false;
            bool ReducedMotion = false;
        };

        // Stops the session's app, builds it, starts it again and runs the script. Returns the exit code.
        int DevCycle(const Platform::Arguments& arguments, const DevOptions& options, Sources* sources)
        {
            Reset();
            SChar executable[c_maxPath];
            const SChar* app = options.App;
            const SChar* name = nullptr;
            const SChar* directory = S("");
            bool ok = LoadSession();
            if (ok && !app)
            {
                if (g_session.Exists && g_session.App[0]) app = g_session.App;
                else ok = Invalid(S("Name the app to build: this session has not run one."));
            }
            if (ok && IsPath(app)) ok = Invalid(S("dev builds an app, so it takes the app's name rather than a path."));
            const Manifest manifest = LoadManifest();
            if (ok && FindApp(manifest, app, false, executable, &name, &directory))
            {
                FindSources(manifest, directory, sources);
                sources->Built = Scan(*sources).Stamp;
                // The app keeps what its session gave it, unless told otherwise.
                const bool same = g_session.Exists && Is(g_session.Executable, executable);
                const SChar* dataDirectory = options.DataDirectory ? options.DataDirectory
                    : same && g_session.DataDirectory[0] ? g_session.DataDirectory : nullptr;
                const Size32 size = options.Size.Width || !same ? options.Size : g_session.Size;
                const bool console = options.Console || (same && g_session.Console);
                const bool reducedMotion = options.ReducedMotion || (same && g_session.ReducedMotion);
                g_openConsole = console;
                // A running app keeps its executable from being replaced.
                StopApp();
                // The frame a result carries is the new app's, not the one stopping the old app saw.
                g_frame = 0;
                u32 elapsedMs = 0;
                if (Build(manifest, name, executable, &elapsedMs) && StartApp(name, executable, dataDirectory, console, size, reducedMotion))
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

    // Brings the session's app up to date with its source: builds it, starts it again with the
    // data it had and runs a script, which puts the app back where the work is. With --watch it
    // does so again whenever a source file changes, until the person stops it.
    int Dev(const Platform::Arguments& arguments)
    {
        Reset();
        DevOptions options;
        bool valid = Parse(arguments,
            Bit(OSession) | Bit(OScript) | Bit(OWatch) | Bit(ODataDir) | Bit(OSize) | Bit(OConsole) | Bit(OReducedMotion), 0, 1);
        if (valid && Has(OSize) && !Automation::ParseSize(g_values[OSize], &options.Size)) valid = Invalid(c_sizeMessage);
        if (valid && Has(OScript) && Is(g_values[OScript], S("-")))
            valid = Invalid(S("--script takes a file: dev runs the script after every build."));
        if (!valid) return Usage();
        // The command line outlives each cycle; what a cycle parses or loads does not.
        options.App = g_positionalCount ? g_positionals[0] : nullptr;
        options.Script = g_values[OScript];
        options.DataDirectory = g_values[ODataDir];
        options.Console = Has(OConsole);
        options.ReducedMotion = Has(OReducedMotion);
        const bool watch = Has(OWatch);
        static Sources s_sources;
        for (;;)
        {
            const int code = DevCycle(arguments, options, &s_sources);
            // The app takes one client at a time, and other commands drive it between builds.
            Disconnect();
            if (!watch || !s_sources.Count) return code;
            Platform::WriteError("Watching the sources: a change builds and restarts the app. Press Ctrl+C to stop.\n");
            AwaitChange(s_sources);
        }
    }
}
