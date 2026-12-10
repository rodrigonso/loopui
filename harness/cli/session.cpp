#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include "loopui/core/time.h"

namespace Harness::Cli
{
    namespace
    {
        constexpr u32 c_replyTimeoutMs = 30000;

        SArena* g_replyArena = nullptr;
        Platform::Connection g_connection = {};

        SArena* ReplyArena()
        {
            if (!g_replyArena) g_replyArena = SArena_Create();
            return g_replyArena;
        }

        Json::Value SessionInfo(bool withSession)
        {
            auto info = Object();
            if (withSession) Set(&info, S("session"), Text(g_session.Name));
            Set(&info, S("app"), Text(g_session.App));
            Set(&info, S("executable"), Text(g_session.Executable));
            Set(&info, S("pid"), Json::MakeNumber((f64)g_session.Pid));
            Set(&info, S("endpoint"), Text(g_session.Endpoint));
            Set(&info, S("dataDir"), Text(g_session.DataDirectory));
            Set(&info, S("console"), Json::MakeBool(g_session.Console));
            Set(&info, S("view"), Json::MakeBool(g_session.View));
            const LaunchOptions& launch = g_session.Launch;
            Set(&info, S("reducedMotion"), Json::MakeBool(launch.ReducedMotion));
            if (launch.Size.Width)
            {
                auto size = Object();
                Set(&size, S("width"), Json::MakeNumber(launch.Size.Width));
                Set(&size, S("height"), Json::MakeNumber(launch.Size.Height));
                Set(&info, S("size"), size);
            }
            if (launch.Scale) Set(&info, S("scale"), Json::MakeNumber(launch.Scale));
            if (launch.Theme != ThemeChoice::Unset) Set(&info, S("theme"), Text(launch.Theme == ThemeChoice::Light ? S("light") : S("dark")));
            if (launch.Clock) Set(&info, S("clock"), Text(launch.Clock));
            return info;
        }

        bool SaveSession()
        {
            u32 length = 0;
            const char* bytes = Protocol::Encode(g_arena, SessionInfo(false), &length, true);
            g_session.Exists = true;
            return FileSystem::WriteEntireFileAtomic(g_session.File, bytes, length) || FailTransport(S("session_failed"));
        }

        bool Exited()
        {
            Platform::Process process;
            int code = 0;
            if (Platform::FindProcess(g_session.Pid, &process))
            {
                if (Platform::WaitForExit(process, 2000, &code) == Result::Success) Detail(S("exitCode"), Json::MakeNumber(code));
                Platform::Release(&process);
            }
            Diagnose(20);
            return FailTransport(S("app_exited"));
        }

        u32 Remaining(u64 deadlineUs)
        {
            const u64 now = Time::GetTickCountUs();
            return now >= deadlineUs ? 0 : (u32)((deadlineUs - now + 999) / 1000);
        }

        bool Lost(Result result)
        {
            Disconnect();
            return result == Result::Timeout ? FailTransport(S("timeout")) : Exited();
        }

        bool ReadLine(SArena* arena, const char** line, u32* length, u32 timeoutMs)
        {
            constexpr u32 c_maxReplyBytes = 32u * 1024u * 1024u;
            const u64 deadline = Time::GetTickCountUs() + (u64)timeoutMs * 1000;
            char* start = nullptr;
            u32 total = 0;
            for (;;)
            {
                static char s_buffer[65536];
                u32 count = 0;
                const u32 remaining = Remaining(deadline);
                const auto read = remaining ? Platform::ReadSome(g_connection, s_buffer, sizeof(s_buffer), &count, remaining)
                                            : Result::Timeout;
                if (read != Result::Success) return Lost(read);
                if (count > c_maxReplyBytes - total)
                {
                    Disconnect();
                    return FailTransport(S("reply_too_large"));
                }
                auto* chunk = SArena_PushArrayRaw<char>(arena, count);
                if (!start) start = chunk;
                memcpy(chunk, s_buffer, count);
                total += count;
                if (memchr(s_buffer, '\n', count)) break;
            }
            while (total && (start[total - 1] == '\n' || start[total - 1] == '\r')) --total;
            *line = start;
            *length = total;
            return true;
        }

        bool Exchange(const Json::Value& message, Json::Value* reply)
        {
            if (!g_connected) return FailTransport(S("not_running"));
            SArena* replyArena = ReplyArena();
            SArena_Reset(replyArena);
            const auto written = Protocol::Send(replyArena, g_connection, message, c_replyTimeoutMs);
            if (written != Result::Success) return Lost(written);
            const char* line = nullptr;
            u32 length = 0;
            if (!ReadLine(replyArena, &line, &length, c_replyTimeoutMs)) return false;
            return (Protocol::Decode(replyArena, line, length, reply) && Json::IsObject(reply)) || FailTransport(S("protocol_error"));
        }

        bool Connect(const SChar* endpoint, u32 timeoutMs, u32 helloTimeoutMs = c_replyTimeoutMs)
        {
            const auto connected = Platform::Connect(endpoint, &g_connection, timeoutMs);
            if (connected != Result::Success) return false;
            g_connected = true;
            const char* line = nullptr;
            u32 length = 0;
            SArena* replyArena = ReplyArena();
            SArena_Reset(replyArena);
            if (!ReadLine(replyArena, &line, &length, helloTimeoutMs)) return false;
            Json::Value hello;
            const bool parsed = Protocol::Decode(replyArena, line, length, &hello);
            const auto* version = parsed ? Field(&hello, S("protocolVersion")) : nullptr;
            const auto* frame = parsed ? Field(&hello, S("frame")) : nullptr;
            if (!version || !Json::IsNumber(version) || !frame || !Json::IsNumber(frame)) return FailTransport(S("protocol_error"));
            if (version->NumberValue != Protocol::Version)
            {
                Detail(S("appVersion"), Json::MakeNumber(version->NumberValue));
                Detail(S("cliVersion"), Json::MakeNumber(Protocol::Version));
                return FailTransport(S("protocol_mismatch"));
            }
            g_frame = (u32)frame->NumberValue;
            return true;
        }

        bool Attach()
        {
            if (!LoadSession()) return false;
            if (g_connected) return true;
            if (!g_session.Exists || !g_session.Pid) return FailTransport(S("not_running"));
            if (Connect(g_session.Endpoint, c_replyTimeoutMs)) return true;
            if (g_error) return false;
            return ProcessAlive(g_session.Pid) ? FailTransport(S("not_responding")) : Exited();
        }

        bool Absorb(const Json::Value& reply)
        {
            const auto* frame = Field(&reply, S("frame"));
            if (frame && Json::IsNumber(frame)) g_frame = (u32)frame->NumberValue;
            const auto* ok = Field(&reply, S("ok"));
            if (ok && Json::AsBool(ok))
            {
                const auto* result = Field(&reply, S("result"));
                g_result = result ? *result : Json::MakeNull();
                return true;
            }
            const auto* error = Field(&reply, S("error"));
            const auto* code = Field(error, S("code"));
            if (!String(code)) return FailTransport(S("protocol_error"));
            DetailError(error);
            const SChar* name = Text(Json::AsString(code)).StringValue.Chars;
            return Automation::IsFatal(name) ? FailTransport(name) : Fail(name);
        }

        Json::Value Running()
        {
            auto info = SessionInfo(true);
            Set(&info, S("running"), Json::MakeBool(true));
            return info;
        }
    }

    Session g_session;
    bool g_openConsole = false;
    bool g_openView = false;
    bool g_connected = false;

    bool ValidSessionName(const SChar* name)
    {
        const u32 length = SStr_Length(name);
        if (!length || length > 32) return false;
        for (u32 i = 0; i < length; ++i)
        {
            const SChar c = name[i];
            if (!((c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'-' || c == u'_'))
                return false;
        }
        return true;
    }

    bool SessionFile(const SChar* name, const SChar* extension, SChar* path)
    {
        SChar home[c_maxPath] = {};
        Project project;
        if (FindProject(&project))
        {
            SStr_Copy(home, c_maxPath, project.Root);
        }
        else
        {
            SChar self[c_maxPath];
            if (!Platform::ExecutablePath(self, c_maxPath)) return false;
            ParentDirectory(self, home);
        }
        for (SChar* c = home; *c; ++c) *c = *c == u'\\' ? u'/' : SChar_ToLowerAscii(*c);
        SChar key[20];
        SStr_Format(key, S("%016llx"), (unsigned long long)Hash64Chars(home, SStr_Length(home)));
        SChar directory[c_maxPath], sessions[c_maxPath], own[c_maxPath], file[64];
        SStr_Format(file, S("%s%s"), name, extension);
        return FileSystem::ResolveAppDataDirectory(S("LoopUI"), directory, c_maxPath)
            && FileSystem::JoinPath(directory, S("sessions"), sessions, c_maxPath) && FileSystem::MakeDirectory(sessions)
            && FileSystem::JoinPath(sessions, key, own, c_maxPath) && FileSystem::MakeDirectory(own)
            && FileSystem::JoinPath(own, file, path, c_maxPath);
    }

    bool LoadSession()
    {
        if (!SessionFile(g_session.Name, S(".json"), g_session.File)) return FailTransport(S("session_failed"));
        byte* data = nullptr;
        u64 size = 0;
        if (!FileSystem::ReadEntireFile(g_session.File, g_arena, &data, &size, 1 << 20)) return true;
        Json::Value value;
        if (!Protocol::Decode(g_arena, (const char*)data, (u32)size, &value) || !Json::IsObject(&value)) return true;
        const auto* pid = Field(&value, S("pid"));
        const auto* console = Field(&value, S("console"));
        const auto* view = Field(&value, S("view"));
        const auto* reducedMotion = Field(&value, S("reducedMotion"));
        const auto* scale = Field(&value, S("scale"));
        const auto* dimensions = Field(&value, S("size"));
        const auto* width = Field(dimensions, S("width"));
        const auto* height = Field(dimensions, S("height"));
        g_session.Exists = true;
        g_session.App = StringField(&value, S("app"));
        g_session.Executable = StringField(&value, S("executable"));
        g_session.Endpoint = StringField(&value, S("endpoint"));
        g_session.DataDirectory = StringField(&value, S("dataDir"));
        g_session.Pid = (u64)Json::AsNumber(pid);
        g_session.Console = console && Json::AsBool(console);
        g_session.View = view && Json::AsBool(view);
        LaunchOptions& launch = g_session.Launch;
        launch.ReducedMotion = reducedMotion && Json::AsBool(reducedMotion);
        if (width && height) launch.Size = { Json::AsUInt(width), Json::AsUInt(height) };
        if (scale)
        {
            const f32 scaleValue = (f32)Json::AsNumber(scale);
            launch.Scale = scaleValue >= 1 && scaleValue <= 4 ? scaleValue : 0;
        }
        bool light = false;
        if (Automation::ParseTheme(StringField(&value, S("theme")), &light)) launch.Theme = light ? ThemeChoice::Light : ThemeChoice::Dark;
        Time::DateTime clock;
        const SChar* clockText = StringField(&value, S("clock"));
        if (Automation::ParseClock(clockText, &clock)) launch.Clock = clockText;
        return true;
    }

    bool ProcessAlive(u64 pid)
    {
        Platform::Process process;
        if (!pid || !Platform::FindProcess(pid, &process)) return false;
        int code = 0;
        const bool alive = Platform::WaitForExit(process, 0, &code) == Result::Timeout;
        Platform::Release(&process);
        return alive;
    }

    Json::Value Tail(const SChar* path, u32 count)
    {
        auto lines = Json::MakeArray(g_arena, count < 64 ? count : 64);
        char* bytes = nullptr;
        u32 length = 0;
        if (!Platform::ReadTail(path, 1 << 20, g_arena, &bytes, &length)) return lines;
        u32 end = length;
        if (end && bytes[end - 1] == '\n') --end;
        u32 start = end;
        for (u32 seen = 0; start > 0; --start)
            if (bytes[start - 1] == '\n' && ++seen == count) break;
        if (start == 0 && end >= 3 && (u8)bytes[0] == 0xEF && (u8)bytes[1] == 0xBB && (u8)bytes[2] == 0xBF) start = 3;
        while (start < end)
        {
            u32 stop = start;
            while (stop < end && bytes[stop] != '\n') ++stop;
            u32 trimmed = stop;
            if (trimmed > start && bytes[trimmed - 1] == '\r') --trimmed;
            Json::ArrayPush(g_arena, &lines, Text(bytes + start, trimmed - start));
            start = stop + 1;
        }
        return lines;
    }

    bool CrashReport(Json::Value* crash)
    {
        SChar report[c_maxPath];
        if (!Platform::NewestFile(g_session.DataDirectory, S(".crash.json"), report, c_maxPath)) return false;
        const Manifest manifest = LoadManifest();
        const SChar* framework[8] = {};
        CrashSources sources;
        sources.Framework = framework;
        sources.Root = manifest.Root;
        for (u32 i = 0; Json::IsArray(&manifest.Sources) && i < manifest.Sources.ArrayValue.Count && sources.FrameworkCount < 8; ++i)
            if (String(&manifest.Sources.ArrayValue.Items[i])) framework[sources.FrameworkCount++] = Json::AsString(&manifest.Sources.ArrayValue.Items[i]);
        for (u32 i = 0; Json::IsObject(&manifest.Apps) && i < manifest.Apps.ObjectValue.Count; ++i)
        {
            const auto& member = manifest.Apps.ObjectValue.Members[i];
            if (!SStr_CompareIgnoreCaseAscii(member.Key, g_session.App)) sources.App = StringField(&member.Value, S("sources"));
        }
        return ReadCrash(g_arena, report, sources, crash);
    }

    void Diagnose(u32 lines)
    {
        Json::Value crash;
        if (CrashReport(&crash)) Detail(S("crash"), crash);
        SChar log[c_maxPath], output[c_maxPath];
        if (Platform::NewestFile(g_session.DataDirectory, S(".log"), log, c_maxPath))
        {
            Detail(S("logPath"), Text(log));
            Detail(S("log"), Tail(log, lines));
        }
        if (FileSystem::JoinPath(g_session.DataDirectory, S("output.txt"), output, c_maxPath))
        {
            const auto tail = Tail(output, lines);
            if (tail.ArrayValue.Count) Detail(S("output"), tail);
        }
    }

    void Disconnect()
    {
        if (g_connected) Platform::Close(&g_connection);
        g_connected = false;
    }

    void DetailError(const Json::Value* error)
    {
        for (u32 i = 0; Json::IsObject(error) && i < error->ObjectValue.Count; ++i)
        {
            const auto& member = error->ObjectValue.Members[i];
            if (!Is(member.Key, S("code"))) Detail(member.Key, member.Value);
        }
    }

    Json::Value StopApp()
    {
        auto result = Object();
        Set(&result, S("running"), Json::MakeBool(false));
        if (!g_session.Exists || !g_session.Pid) return result;
        Disconnect();
        Platform::Process process;
        if (Platform::FindProcess(g_session.Pid, &process))
        {
            const SChar* error = g_error;
            const bool transport = g_transport;
            const Json::Value details = g_details;
            if (Connect(g_session.Endpoint, 2000, 5000))
            {
                auto quit = Object();
                Set(&quit, S("quit"), Json::MakeBool(true));
                Json::Value reply;
                Exchange(quit, &reply);
            }
            Disconnect();
            g_error = error;
            g_transport = transport;
            g_details = details;
            int code = 0;
            auto exited = Platform::WaitForExit(process, 10000, &code);
            if (exited != Result::Success)
            {
                Platform::Terminate(process);
                exited = Platform::WaitForExit(process, 5000, &code);
                Set(&result, S("forced"), Json::MakeBool(true));
            }
            if (exited == Result::Success) Set(&result, S("exitCode"), Json::MakeNumber(code));
            Platform::Release(&process);
        }
        g_session.Pid = 0;
        SaveSession();
        return result;
    }

    bool StartApp(const SChar* app, const SChar* executable, const SChar* dataDirectory, bool console, bool view, const LaunchOptions& launch)
    {
        StopApp();
        SChar directory[c_maxPath], endpoint[32], output[c_maxPath], livePrefix[c_maxPath], dimensions[32], scale[16];
        if (dataDirectory)
        {
            if (!Platform::FullPath(dataDirectory, directory, c_maxPath)) return Invalid(S("The data directory is not a valid path."));
        }
        else if (!TempPath(g_session.Name, S(""), directory)) return FailTransport(S("launch_failed"));
        if (!FileSystem::MakeDirectory(directory) || !FileSystem::JoinPath(directory, S("output.txt"), output, c_maxPath))
        {
            Detail(S("dataDir"), Text(directory));
            Detail(S("message"), Text(S("Could not create the data directory.")));
            return FailTransport(S("launch_failed"));
        }
        SStr_Format(endpoint, S("loopui-%016llx"), (unsigned long long)Random());
        const SChar* arguments[16] = { executable, S("--harness"), endpoint, S("--data-dir"), directory };
        u32 count = 5;
        if (SessionFile(g_session.Name, S(""), livePrefix))
        {
            arguments[count++] = S("--live-frame");
            arguments[count++] = livePrefix;
        }
        if (launch.Size.Width)
        {
            SStr_Format(dimensions, S("%ux%u"), launch.Size.Width, launch.Size.Height);
            arguments[count++] = S("--size");
            arguments[count++] = dimensions;
        }
        if (launch.Scale)
        {
            SStr_Format(scale, S("%.2f"), launch.Scale);
            arguments[count++] = S("--scale");
            arguments[count++] = scale;
        }
        if (launch.Theme != ThemeChoice::Unset)
        {
            arguments[count++] = S("--theme");
            arguments[count++] = launch.Theme == ThemeChoice::Light ? S("light") : S("dark");
        }
        if (launch.Clock)
        {
            arguments[count++] = S("--clock");
            arguments[count++] = launch.Clock;
        }
        if (launch.ReducedMotion) arguments[count++] = S("--reduced-motion");
        Platform::Process process;
        if (!Platform::Launch(arguments, count, output, &process))
        {
            Detail(S("executable"), Text(executable));
            return FailTransport(S("launch_failed"));
        }
        g_session.App = Text(app).StringValue.Chars;
        g_session.Executable = Text(executable).StringValue.Chars;
        g_session.Endpoint = Text(endpoint).StringValue.Chars;
        g_session.DataDirectory = Text(directory).StringValue.Chars;
        g_session.Pid = process.Id;
        g_session.Console = console;
        g_session.View = view;
        g_session.Launch = launch;
        bool ok = SaveSession();
        const u64 deadline = Time::GetTickCountUs() + (u64)c_replyTimeoutMs * 1000;
        u32 pauseMs = 2;
        while (ok && !Connect(endpoint, 250))
        {
            int code = 0;
            if (g_error) ok = false;
            else if (Platform::WaitForExit(process, 0, &code) == Result::Success)
            {
                Detail(S("exitCode"), Json::MakeNumber(code));
                Diagnose(20);
                ok = FailTransport(S("app_exited"));
            }
            else if (!Remaining(deadline)) ok = FailTransport(S("timeout"));
            else
            {
                Platform::Pause(pauseMs);
                pauseMs = pauseMs < 10 ? pauseMs * 2 : 20;
            }
        }
        if (!ok)
        {
            Disconnect();
            int code = 0;
            Platform::Terminate(process);
            Platform::WaitForExit(process, 5000, &code);
            g_session.Pid = 0;
            SaveSession();
        }
        Platform::Release(&process);
        if (ok) g_result = Running();
        return ok;
    }

    bool ReloadApp(const SChar* libraryPath)
    {
        if (!Attach()) return false;
        auto message = Object();
        Set(&message, S("reload"), libraryPath && libraryPath[0] ? Text(libraryPath) : Json::MakeBool(true));
        Json::Value reply;
        if (!Exchange(message, &reply) || !Absorb(reply)) return false;
        const Json::Value* moduleReloaded = Field(&g_result, S("moduleReloaded"));
        const bool swapped = moduleReloaded && Json::AsBool(moduleReloaded);
        g_result = Running();
        Set(&g_result, S("reloaded"), Json::MakeBool(true));
        Set(&g_result, S("moduleReloaded"), Json::MakeBool(swapped));
        return true;
    }

    bool ParseLaunchOptions(LaunchOptions* options)
    {
        bool light = false;
        if (Has(OSize) && !Automation::ParseSize(g_values[OSize], &options->Size)) return Invalid(c_sizeMessage);
        if (Has(OScale) && !Automation::ParseScale(g_values[OScale], &options->Scale)) return Invalid(Automation::c_scaleMessage);
        if (Has(OTheme))
        {
            if (!Automation::ParseTheme(g_values[OTheme], &light)) return Invalid(Automation::c_themeMessage);
            options->Theme = light ? ThemeChoice::Light : ThemeChoice::Dark;
        }
        Time::DateTime clock;
        if (Has(OClock))
        {
            if (!Automation::ParseClock(g_values[OClock], &clock)) return Invalid(Automation::c_clockMessage);
            options->Clock = g_values[OClock];
        }
        options->ReducedMotion = Has(OReducedMotion);
        return true;
    }

    void Start()
    {
        SChar executable[c_maxPath];
        const SChar* app = nullptr;
        const SChar* requested = g_positionalCount ? g_positionals[0] : nullptr;
        if (!requested)
        {
            Project project;
            if (FindProject(&project) && project.App[0]) requested = project.App;
            else
            {
                Invalid(S("Name the app to start, or run inside a project with loopui.json."));
                return;
            }
        }
        LaunchOptions launch;
        if (!ParseLaunchOptions(&launch)) return;
        g_openConsole = Has(OConsole);
        g_openView = Has(OView);
        if (LoadSession() && ResolveApp(requested, executable, &app) && CheckBuilt(executable))
            StartApp(app, executable, g_values[ODataDir], Has(OConsole), Has(OView), launch);
    }

    void Stop()
    {
        if (LoadSession()) g_result = StopApp();
    }

    void Reload()
    {
        if (LoadSession()) ReloadApp(nullptr);
    }

    void Status()
    {
        if (!LoadSession()) return;
        if (!g_session.Exists || !g_session.Pid)
        {
            g_result = Object();
            Set(&g_result, S("session"), Text(g_session.Name));
            Set(&g_result, S("running"), Json::MakeBool(false));
            return;
        }
        if (Attach()) g_result = Running();
    }

    void Logs()
    {
        i64 lines = 0;
        if (!OptionInteger(OTail, 1, 10000, 50, &lines, S("--tail takes a line count from 1 to 10000.")) || !LoadSession()) return;
        if (!g_session.Exists) { FailTransport(S("not_running")); return; }
        g_result = Object();
        SChar log[c_maxPath], output[c_maxPath];
        const bool found = Platform::NewestFile(g_session.DataDirectory, S(".log"), log, c_maxPath);
        Set(&g_result, S("logPath"), found ? Text(log) : Json::MakeNull());
        Set(&g_result, S("lines"), found ? Tail(log, (u32)lines) : Json::MakeArray(g_arena, 0));
        if (FileSystem::JoinPath(g_session.DataDirectory, S("output.txt"), output, c_maxPath))
            Set(&g_result, S("output"), Tail(output, (u32)lines));
        Json::Value crash;
        if (CrashReport(&crash)) Set(&g_result, S("crash"), crash);
    }

    void Forward(const Platform::Arguments& arguments, bool script)
    {
        auto** words = SArena_PushArrayRaw<const SChar*>(g_arena, arguments.Count);
        u32 count = 0;
        bool literal = false;
        for (u32 i = 1; i < arguments.Count; ++i)
        {
            const SChar* word = arguments.Values[i];
            words[count++] = word;
            if (literal || i == 1) continue;
            if (Is(word, S("--")))
            {
                literal = true;
                continue;
            }
            if (Is(word, S("--session")))
            {
                --count;
                if (script)
                {
                    Detail(S("option"), Text(word));
                    Invalid(S("This command does not take that option."));
                    return;
                }
                if (Has(OSession)) { Invalid(S("An option was given twice.")); return; }
                if (++i == arguments.Count || !arguments.Values[i][0]) { Invalid(S("The option needs a value.")); return; }
                if (!ValidSessionName(arguments.Values[i]))
                {
                    Invalid(S("A session name has up to 32 letters, digits, '-' or '_'."));
                    return;
                }
                g_values[OSession] = arguments.Values[i];
                g_session.Name = arguments.Values[i];
                continue;
            }
            if (!Automation::TakesValue(word) || i + 1 == arguments.Count) continue;
            const SChar* value = arguments.Values[++i];
            if (Automation::TakesPath(word) && value[0])
            {
                const SChar* paths = Automation::ResolvePaths(g_arena, word, value,
                    [](const SChar* path, SChar* absolute, u32 capacity, void*) { return Platform::FullPath(path, absolute, capacity); }, nullptr);
                if (!paths)
                {
                    Detail(S("option"), Text(word));
                    Invalid(S("The option's value is not a valid path."));
                    return;
                }
                value = paths;
            }
            words[count++] = value;
        }
        Automation::Command command;
        Json::Value error;
        if (!Automation::Parse(g_arena, words, count, &command, &error))
        {
            DetailError(&error);
            FailTransport(S("invalid_arguments"));
            return;
        }
        if (!Attach()) return;
        auto message = Object();
        auto args = Json::MakeArray(g_arena, count);
        for (u32 i = 0; i < count; ++i) Json::ArrayPush(g_arena, &args, Text(words[i]));
        Set(&message, S("args"), args);
        Json::Value reply;
        if (Exchange(message, &reply)) Absorb(reply);
    }
}
