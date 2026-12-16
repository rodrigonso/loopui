#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include "loopui/core/time.h"

namespace Harness::Cli
{
    namespace
    {
        struct Step
        {
            Platform::Arguments Arguments = {};
            u32 Line = 0;
            const SChar* Source = nullptr;
        };
        struct Check
        {
            const SChar* File;
            const Step* Command;
        };
        struct TestCase
        {
            const SChar* Name = nullptr;
            const SChar* File = nullptr;
            Step Header = {};
            LaunchOptions Launch = {};
            const Step* Setup = nullptr;
            u32 SetupCount = 0;
            const Step* Body = nullptr;
            u32 BodyCount = 0;
        };

        template <typename T> T* Append(T** items, u32* count, u32* capacity)
        {
            if (*count == *capacity)
            {
                *capacity = *capacity ? *capacity * 2 : 16;
                auto* grown = SArena_PushArrayRaw<T>(g_scriptArena, *capacity);
                if (*count) memcpy(grown, *items, (size_t)*count * sizeof(T));
                *items = grown;
            }
            return &(*items)[(*count)++];
        }

        const SChar* Keep(const SChar* text) { return Copy(g_scriptArena, text, SStr_Length(text)); }
        Json::Value Keep(const Json::Value& value)
        {
            const SChar* text = Json::Serialize(g_arena, value, false);
            return Json::Parse(g_scriptArena, text, SStr_Length(text));
        }

        bool InvalidTest(const SChar* file, u32 line, const SChar* message)
        {
            if (message) Detail(S("message"), Text(message));
            Detail(S("file"), Text(file));
            Detail(S("line"), Json::MakeNumber(line));
            return FailTransport(S("invalid_test"));
        }

        bool ParseTestLine(const SChar* file, TestCase* test)
        {
            const Platform::Arguments& arguments = test->Header.Arguments;
            const u32 line = test->Header.Line;
            if (arguments.Count < 3 || !arguments.Values[2][0] || (arguments.Values[2][0] == u'-' && arguments.Values[2][1] == u'-'))
                return InvalidTest(file, line, S("A test line names its test: test \"name\"."));
            test->Name = arguments.Values[2];
            LaunchOptions& launch = test->Launch;
            for (u32 i = 3; i < arguments.Count; ++i)
            {
                const SChar* option = arguments.Values[i];
                if (Is(option, S("--reduced-motion")))
                {
                    launch.ReducedMotion = true;
                    continue;
                }
                const bool size = Is(option, S("--size")), scale = Is(option, S("--scale")), theme = Is(option, S("--theme"));
                const bool clock = Is(option, S("--clock"));
                if (!size && !scale && !theme && !clock)
                    return InvalidTest(file, line,
                        S("A test line takes only --size WxH, --scale N, --theme light|dark, --clock TIME and --reduced-motion."));
                const SChar* value = ++i < arguments.Count ? arguments.Values[i] : nullptr;
                bool light = false;
                Time::DateTime time;
                if (size && !(value && Automation::ParseSize(value, &launch.Size))) return InvalidTest(file, line, c_sizeMessage);
                if (scale && !(value && Automation::ParseScale(value, &launch.Scale))) return InvalidTest(file, line, Automation::c_scaleMessage);
                if (clock)
                {
                    if (!value || !Automation::ParseClock(value, &time)) return InvalidTest(file, line, Automation::c_clockMessage);
                    launch.Clock = value;
                }
                if (theme)
                {
                    if (!value || !Automation::ParseTheme(value, &light)) return InvalidTest(file, line, Automation::c_themeMessage);
                    launch.Theme = light ? ThemeChoice::Light : ThemeChoice::Dark;
                }
            }
            return true;
        }

        bool LoadTests(const SChar* file, TestCase** tests, u32* count, u32* capacity,
            Check** checks, u32* checkCount, u32* checkCapacity)
        {
            ScriptLines lines;
            if (!ReadScript(file, &lines.Chars, &lines.Length))
            {
                Detail(S("file"), Text(file));
                Detail(S("message"), Text(S("Could not read test file.")));
                return FailTransport(S("io_failed"));
            }
            SChar directory[c_maxPath];
            ParentDirectory(file, directory);
            u32 maxSteps = 1;
            for (u32 i = 0; i < lines.Length; ++i) maxSteps += lines.Chars[i] == u'\n';
            auto* steps = SArena_PushArrayRaw<Step>(g_scriptArena, maxSteps);
            u32 stepCount = 0, setupCount = 0;
            const u32 first = *count;
            while (lines.Next())
            {
                Step step;
                step.Line = lines.Number;
                step.Source = lines.Line;
                if (!Tokenize(lines.Line, lines.LineLength, &step.Arguments)) return InvalidTest(file, step.Line, S("A quote is not closed."));
                if (step.Arguments.Count < 2) continue;
                if (Is(step.Arguments.Values[1], S("test")))
                {
                    if (*count == first) setupCount = stepCount;
                    TestCase* test = Append(tests, count, capacity);
                    *test = TestCase();
                    test->File = file;
                    test->Header = step;
                    test->Body = steps + stepCount;
                    if (!ParseTestLine(file, test)) return false;
                    continue;
                }
                const SChar* name = step.Arguments.Values[1];
                if (Standalone(name)) return InvalidTest(file, step.Line, c_standaloneMessage);
                if (Is(name, S("start")) || Is(name, S("stop"))) return InvalidTest(file, step.Line, S("Tests cannot start or stop apps."));
                if (!IsSessionCommand(name))
                {
                    if (!PreparePaths(g_scriptArena, step.Arguments, directory)) return InvalidTest(file, step.Line, nullptr);
                    *Append(checks, checkCount, checkCapacity) = { file, steps + stepCount };
                }
                steps[stepCount++] = step;
                if (*count > first) ++(*tests)[*count - 1].BodyCount;
            }
            if (*count == first)
            {
                const SChar* base = LastComponent(file);
                u32 length = SStr_Length(base), dot = length;
                while (dot && base[dot - 1] != u'.') --dot;
                if (dot > 1) length = dot - 1;
                const SChar* name = Copy(g_scriptArena, base, length);
                auto** words = SArena_PushArrayRaw<const SChar*>(g_scriptArena, 3);
                words[0] = S("loopui");
                words[1] = S("test");
                words[2] = name;
                TestCase* test = Append(tests, count, capacity);
                *test = TestCase();
                test->Name = name;
                test->File = file;
                test->Header.Arguments = { 3, words };
                test->Body = steps;
                test->BodyCount = stepCount;
                return true;
            }
            for (u32 i = first; i < *count; ++i)
            {
                (*tests)[i].Setup = steps;
                (*tests)[i].SetupCount = setupCount;
            }
            return true;
        }

        bool FindTestFiles(const SChar* const* paths, u32 pathCount, const SChar* appDirectory, const SChar*** files, u32* count)
        {
            u32 capacity = 0;
            SChar defaultDirectory[c_maxPath] = {};
            const SChar* defaults[] = { defaultDirectory };
            if (!pathCount)
            {
                SChar full[c_maxPath];
                if (Platform::FullPath(appDirectory, full, c_maxPath)) FileSystem::JoinPath(full, S("tests"), defaultDirectory, c_maxPath);
                paths = defaults;
                pathCount = 1;
            }
            for (u32 p = 0; p < pathCount; ++p)
            {
                SChar full[c_maxPath];
                const bool given = paths != defaults;
                if (!FullDirectoryPath(paths[p], full))
                {
                    if (!given) break;
                    Detail(S("path"), Text(paths[p]));
                    return Invalid(S("A test path is not a valid path."));
                }
                const SChar** listed = nullptr;
                u32 listedCount = 0;
                if (!Platform::ListFiles(full, S(".test"), false, g_scriptArena, &listed, &listedCount))
                {
                    if (given) *Append(files, count, &capacity) = Keep(full);
                    continue;
                }
                for (u32 i = 1; i < listedCount; ++i)
                    for (u32 j = i; j && SStr_Compare(listed[j - 1], listed[j]) > 0; --j)
                    {
                        const SChar* swap = listed[j];
                        listed[j] = listed[j - 1];
                        listed[j - 1] = swap;
                    }
                for (u32 i = 0; i < listedCount; ++i) *Append(files, count, &capacity) = listed[i];
            }
            if (*count) return true;
            Detail(S("message"), Text(S("No .test files were found.")));
            if (paths == defaults) Detail(S("directory"), Text(defaultDirectory));
            return FailTransport(S("no_tests"));
        }

        int RunTest(const TestCase& test, const SChar* app, const SChar* executable, const Check* checks, u32 checkCount)
        {
            const u64 started = Time::GetTickCountUs();
            bool ok = true;
            int code = 0;
            const Step* failedStep = nullptr;
            Json::Value error = Json::MakeNull();
            auto fail = [&](const Step* step)
            {
                ok = false;
                code = ExitCode();
                failedStep = step;
                error = Keep(ErrorObject());
            };
            Reset();
            SChar dataDirectory[c_maxPath] = {};
            if (!TempPath(g_session.Name, S(""), dataDirectory)) FailTransport(S("launch_failed"));
            else if (LoadSession())
            {
                LaunchOptions launch = test.Launch;
                launch.Offline = true;
                launch.Preflight = checkCount != 0;
                if (StartApp(app, executable, dataDirectory, launch) && launch.Preflight)
                {
                    for (u32 i = 0; i < checkCount; ++i)
                    {
                        const SArenaTemp command = SArena_BeginTemp(g_arena);
                        if (CheckCommand(&checks[i].Command->Arguments))
                        {
                            SArena_EndTemp(command);
                            continue;
                        }
                        if (Is(g_error, S("invalid_arguments")))
                        {
                            g_error = S("invalid_test");
                            Detail(S("file"), Text(checks[i].File));
                            Detail(S("line"), Json::MakeNumber(checks[i].Command->Line));
                        }
                        g_details = Keep(g_details);
                        StopApp();
                        CleanupSession(g_session.Name);
                        Platform::RemoveTree(dataDirectory);
                        return -1;
                    }
                    CheckCommand(nullptr);
                }
            }
            Record(test.Header.Arguments, g_session.Name);
            if (g_error) fail(&test.Header);
            for (u32 i = 0; ok && i < test.SetupCount + test.BodyCount; ++i)
            {
                const Step& step = i < test.SetupCount ? test.Setup[i] : test.Body[i - test.SetupCount];
                Perform(step.Arguments, true, true);
                if (g_error) fail(&step);
            }
            const SChar* screenshot = nullptr;
            if (!ok && g_connected)
            {
                const SChar* words[] = { S("loopui"), S("screenshot") };
                Perform({ 2, words }, true);
                if (!g_error) screenshot = Keep(StringField(&g_result, S("path")));
            }
            Reset();
            if (LoadSession()) g_result = StopApp();
            const auto* exitCode = Field(&g_result, S("exitCode"));
            const bool forced = Field(&g_result, S("forced")) != nullptr;
            if (ok && (forced || !exitCode || exitCode->NumberValue != 0))
            {
                if (exitCode) Detail(S("exitCode"), *exitCode);
                if (forced) Detail(S("forced"), Json::MakeBool(true));
                Detail(S("message"), Text(S("The app did not quit cleanly when the test ended.")));
                Diagnose(20);
                Fail(S("unclean_exit"));
                fail(nullptr);
            }
            const SChar* stop[] = { S("loopui"), S("stop") };
            Record({ 2, stop }, g_session.Name);
            if (ok) Platform::RemoveTree(dataDirectory);

            auto report = Object();
            Set(&report, S("ok"), Json::MakeBool(ok));
            Set(&report, S("test"), Text(test.Name));
            Set(&report, S("file"), Text(test.File));
            Set(&report, S("ms"), Json::MakeNumber((f64)((Time::GetTickCountUs() - started) / 1000)));
            if (!ok)
            {
                if (failedStep && failedStep->Line) Set(&report, S("line"), Json::MakeNumber(failedStep->Line));
                if (failedStep && failedStep->Source) Set(&report, S("command"), Text(failedStep->Source));
                Set(&report, S("error"), error);
                if (screenshot) Set(&report, S("screenshot"), Text(screenshot));
                if (dataDirectory[0] && FileSystem::Exists(dataDirectory)) Set(&report, S("dataDir"), Text(dataDirectory));
            }
            u32 length = 0;
            const char* text = Json::ToUtf8(g_arena, report, &length, false);
            Platform::WriteOutput(text, length);
            return code;
        }
    }

    int Test(const Platform::Arguments& arguments)
    {
        Reset();
        SArena_Reset(g_scriptArena);
        const u32 allowed = Bit(OOnly) | Bit(ONoBuild) | c_buildOptions;
        BuildOptions buildOpts;
        if (!Parse(arguments, allowed, 0, c_maxPositionals) || !ParseBuildOptions(&buildOpts)) return Usage();
        if (!LoadSession()) return Emit(0);
        if (g_session.Attached())
        {
            Invalid(S("Detach from the window before testing in this session."));
            return Usage();
        }
        const u64 started = Time::GetTickCountUs();
        const SChar* only = g_values[OOnly];
        const bool build = !buildOpts.NoBuild;

        SChar executable[c_maxPath];
        const SChar* name = nullptr;
        const SChar* directory = S("");
        const SChar** files = nullptr;
        u32 fileCount = 0;
        TestCase* tests = nullptr;
        u32 testCount = 0, testCapacity = 0;
        u32 buildMs = 0;

        Project project;
        FindProject(&project);
        const SChar* appArg = nullptr;
        const SChar* const* fileArgs = nullptr;
        u32 fileArgCount = 0;
        if (g_positionalCount > 0)
        {
            appArg = g_positionals[0];
            fileArgs = g_positionals + 1;
            fileArgCount = g_positionalCount - 1;
        }
        else if (project.Found && project.App[0])
        {
            appArg = project.App;
        }
        else
        {
            Invalid(S("Name the app to test, or run inside a project with loopui.json."));
            return Usage();
        }

        Manifest manifest;
        const SChar* manifestConfig = buildOpts.HasConfig ? buildOpts.Config : (project.Found ? S("Debug") : nullptr);
        const SChar* manifestArch = buildOpts.HasArch ? buildOpts.Arch : nullptr;
        bool ok = !IsPath(appArg) || Invalid(S("test builds an app, so it takes the app's name rather than a path."));
        bool prebuilt = false;
        if (ok && build && project.Found)
        {
            // Always build via BuildProject so loopui.json SDK changes take effect immediately.
            if (LoadSession()) StopApp();
            const u64 buildStarted = Platform::FileTimeNow();
            ok = BuildProject(project, buildOpts.Sdk, buildOpts.Config, buildOpts.Arch, !buildOpts.IsRelease,
                appArg, false, false, &buildMs);
            prebuilt = ok;
            if (ok)
            {
                manifest = LoadManifest(buildOpts.Config, buildOpts.Arch);
                ok = FindApp(manifest, appArg, true, executable, &name, &directory);
                if (ok && Platform::ModifiedTime(executable) < buildStarted)
                    Platform::SetModifiedTime(executable, buildStarted);
            }
        }
        else if (ok)
        {
            manifest = LoadManifest(manifestConfig, manifestArch);
            ok = FindApp(manifest, appArg, !build, executable, &name, &directory);
        }
        ok = ok && FindTestFiles(fileArgs, fileArgCount, directory, &files, &fileCount);
        Check* checks = nullptr;
        u32 checkCount = 0, checkCapacity = 0;
        for (u32 i = 0; ok && i < fileCount; ++i)
            ok = LoadTests(files[i], &tests, &testCount, &testCapacity, &checks, &checkCount, &checkCapacity);
        if (ok && only)
        {
            u32 kept = 0;
            for (u32 i = 0; i < testCount; ++i)
                if (Contains(tests[i].Name, only)) tests[kept++] = tests[i];
            testCount = kept;
            if (!testCount)
            {
                Detail(S("message"), Text(S("No test's name contains the text --only gave.")));
                Detail(S("only"), Text(only));
                ok = FailTransport(S("no_tests"));
            }
        }
        if (ok && !prebuilt && LoadSession()) StopApp();
        if (ok && !prebuilt) ok = build ? Build(manifest, name, executable, &buildMs) : CheckBuilt(executable, &manifest);
        if (!ok)
        {
            Record(arguments, g_session.Name);
            return Emit(0);
        }
        const SChar* app = Keep(name);
        u32 passed = 0, failed = 0;
        int worst = 0;
        for (u32 i = 0; i < testCount; ++i)
        {
            const int code = RunTest(tests[i], app, executable, checks, checkCount);
            if (code < 0) return Emit(0);
            checkCount = 0;
            if (code) ++failed;
            else ++passed;
            if (code > worst) worst = code;
        }
        Reset();
        auto summary = Object();
        Set(&summary, S("passed"), Json::MakeNumber(passed));
        Set(&summary, S("failed"), Json::MakeNumber(failed));
        Set(&summary, S("ms"), Json::MakeNumber((f64)((Time::GetTickCountUs() - started) / 1000)));
        if (build)
        {
            Set(&summary, S("buildMs"), Json::MakeNumber(buildMs));
            AddCompilerWarnings(&summary);
        }
        if (failed)
        {
            g_details = summary;
            Fail(S("tests_failed"));
            Record(arguments, g_session.Name);
        }
        else
        {
            g_result = summary;
            CleanupSession(g_session.Name);
        }
        const int code = Emit(0);
        return worst > code ? worst : code;
    }
}
