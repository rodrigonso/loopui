#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include "loopui/core/time.h"

namespace Harness::Cli
{
    namespace
    {
        constexpr u32 c_replyTimeoutMs = 30000;
        constexpr u32 c_terminateTimeoutMs = 30000;

        SArena* g_replyArena = nullptr;
        Ipc::Connection g_connection = {};

        SArena* ReplyArena()
        {
            if (!g_replyArena) g_replyArena = SArena_Create();
            return g_replyArena;
        }

        struct SessionScope
        {
            SChar Home[c_maxPath] = {};
            SChar Key[20] = {};
            SChar Root[c_maxPath] = {};
            bool FromProject = false;
        };

        bool ResolveScope(SessionScope* out, SArena* scratch = nullptr)
        {
            *out = {};
            Project project;
            if (FindProject(&project, scratch))
            {
                SStr_Copy(out->Home, c_maxPath, project.Root);
                out->FromProject = true;
            }
            else
            {
                SChar self[c_maxPath];
                if (!Module::ExecutablePath(self, c_maxPath)) return false;
                ParentDirectory(self, out->Home);
            }
            SChar normalized[c_maxPath] = {};
            SStr_Copy(normalized, c_maxPath, out->Home);
            for (SChar* c = normalized; *c; ++c) *c = *c == u'\\' ? u'/' : SChar_ToLowerAscii(*c);
            SStr_Format(out->Key, 20, S("%016llx"), (unsigned long long)Hash64Chars(normalized, SStr_Length(normalized)));
            SChar directory[c_maxPath];
            return FileSystem::ResolveAppDataDirectory(S("LoopUI"), directory, c_maxPath)
                && FileSystem::JoinPath(directory, S("sessions"), out->Root, c_maxPath);
        }

        bool ReadSessionJson(SArena* arena, const SChar* path, Json::Value* out)
        {
            byte* data = nullptr;
            u64 size = 0;
            return FileSystem::ReadEntireFile(path, arena, &data, &size, 1 << 20)
                && Json::FromUtf8(arena, (const char*)data, (u32)size, out)
                && Json::IsObject(out);
        }

        bool SessionBefore(const ActiveSession& a, const ActiveSession& b)
        {
            if (a.CurrentScope != b.CurrentScope) return a.CurrentScope;
            const i32 appCmp = SStr_CompareIgnoreCaseAscii(a.App, b.App);
            if (appCmp != 0) return appCmp < 0;
            const i32 nameCmp = SStr_CompareIgnoreCaseAscii(a.Name, b.Name);
            if (nameCmp != 0) return nameCmp < 0;
            return SStr_CompareIgnoreCaseAscii(a.Scope, b.Scope) < 0;
        }

        Json::Value Discover(const SChar* filter = nullptr)
        {
            auto windows = Json::MakeArray(g_arena, 4);
            SChar directory[c_maxPath];
            const SChar** files = nullptr;
            u32 count = 0;
            if (!Automation::WindowDirectory(directory, c_maxPath)
                || !Platform::ListFiles(directory, S(".json"), false, g_arena, &files, &count)) return windows;
            for (u32 i = 0; i < count; ++i)
            {
                Json::Value entry;
                if (!ReadSessionJson(g_arena, files[i], &entry)) continue;
                const SChar* app = StringField(&entry, S("app"));
                const SChar* instance = StringField(&entry, S("instance"));
                const u32 pid = Json::AsUInt(Field(&entry, S("pid")));
                if (!pid || pid > INT32_MAX || !app[0] || !instance[0] || (filter && SStr_CompareIgnoreCaseAscii(app, filter))) continue;
                SChar name[48];
                Automation::WindowRegistrationName(name, pid);
                if (!Is(name, LastComponent(files[i])) || !ProcessAlive(pid)) continue;
                auto item = Object();
                Set(&item, S("app"), Text(app));
                Set(&item, S("pid"), Json::MakeNumber(pid));
                Set(&item, S("instance"), Text(instance));
                Json::ArrayPush(g_arena, &windows, item);
            }
            return windows;
        }

        bool FailNotRunning()
        {
            Detail(S("session"), Text(g_session.Name));
            SessionScope scope;
            if (ResolveScope(&scope))
            {
                Detail(S("scope"), Text(scope.Home));
                Detail(S("scopeKind"), Text(scope.FromProject ? S("project") : S("cli")));
            }

            bool otherScope = false, sameScopeOtherName = false;
            ActiveSession found[5];
            const u32 count = ListActiveSessions(g_arena, found, 5);
            if (count > 0)
            {
                auto active = Json::MakeArray(g_arena, count);
                for (u32 i = 0; i < count; ++i)
                {
                    auto item = Object();
                    Set(&item, S("session"), Text(found[i].Name));
                    if (found[i].App[0]) Set(&item, S("app"), Text(found[i].App));
                    Set(&item, S("pid"), Json::MakeNumber((f64)found[i].Pid));
                    if (found[i].Scope[0]) Set(&item, S("scope"), Text(found[i].Scope));
                    Json::ArrayPush(g_arena, &active, item);
                    (found[i].CurrentScope ? sameScopeOtherName : otherScope) = true;
                }
                Detail(S("activeSessions"), active);
            }

            const SChar* hint = sameScopeOtherName
                ? S("No app is running in this session; another --session is active in this scope.")
                : otherScope
                ? S("Sessions are scoped to the project directory (loopui.json) or CLI directory. Active sessions exist in other scopes; run from that directory or start one here.")
                : S("Sessions are scoped to the project directory (loopui.json) or CLI directory. Start an app with 'loopui start', or run from where it was started.");
            Detail(S("hint"), Text(hint));
            return FailTransport(S("not_running"));
        }

        Json::Value SessionInfo()
        {
            auto info = Object();
            SessionScope scope;
            if (ResolveScope(&scope)) Set(&info, S("scope"), Text(scope.Home));
            Set(&info, S("app"), Text(g_session.App));
            Set(&info, S("executable"), Text(g_session.Executable));
            Set(&info, S("pid"), Json::MakeNumber((f64)g_session.Pid));
            Set(&info, S("endpoint"), Text(g_session.Endpoint));
            Set(&info, S("dataDir"), Text(g_session.DataDirectory));
            if (g_session.Attached())
            {
                Set(&info, S("attached"), Json::MakeBool(true));
                Set(&info, S("instance"), Text(g_session.WindowInstance));
            }
            return info;
        }

        Json::Value Running()
        {
            auto info = SessionInfo();
            Set(&info, S("session"), Text(g_session.Name));
            Set(&info, S("running"), Json::MakeBool(true));
            if (g_session.Attached()) return info;
            using L = LaunchOptions;
            const auto& launch = g_session.Launch;
            const auto& desc = launch.Settings();
            Set(&info, S("reducedMotion"), Json::MakeBool(desc.ReducedMotion));
            Set(&info, S("time"), Text(launch.Stepped() ? S("stepped") : S("live")));
            if (launch.Argument(L::Size))
            {
                auto size = Object();
                Set(&size, S("width"), Json::MakeNumber(desc.Size.Width));
                Set(&size, S("height"), Json::MakeNumber(desc.Size.Height));
                Set(&info, S("size"), size);
            }
            if (launch.Argument(L::Scale)) Set(&info, S("scale"), Json::MakeNumber(desc.Scale));
            if (launch.Argument(L::Theme)) Set(&info, S("theme"), Text(launch.Argument(L::Theme)));
            if (launch.Argument(L::Clock)) Set(&info, S("clock"), Text(launch.Argument(L::Clock)));
            return info;
        }

        bool SaveSession()
        {
            if (!SessionFile(g_session.Name, S(".json"), g_session.File)) return FailTransport(S("session_failed"));
            auto record = SessionInfo();
            if (g_session.Attached()) Set(&record, S("grant"), Text(g_session.Grant));
            else
            {
                auto settings = Object();
                for (u32 i = 0; i < LaunchOptions::Count; ++i)
                    if (const auto* value = g_session.Launch.Argument(i)) Set(&settings, LaunchOptions::Fields[i].Name, Text(value));
                Set(&record, S("launch"), settings);
                Set(&record, S("startedMs"), Json::MakeNumber((f64)g_session.StartedMs));
            }
            u32 length = 0;
            const char* bytes = Json::ToUtf8(g_arena, record, &length, true);
            return FileSystem::WriteEntireFileAtomic(g_session.File, bytes, length) || FailTransport(S("session_failed"));
        }

        bool Exited()
        {
            Platform::Process process;
            int code = 0;
            if (Platform::FindProcess(g_session.Pid, &process) == Result::Success)
            {
                if (Platform::WaitForExit(process, 2000, &code) == Result::Success) Detail(S("exitCode"), Json::MakeNumber(code));
                Platform::Release(&process);
            }
            if (!g_session.Attached()) Diagnose(20);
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
                const auto read = remaining ? Ipc::ReadSome(g_connection, s_buffer, sizeof(s_buffer), &count, remaining)
                                            : Result::Timeout;
                if (read != Result::Success) return Lost(read);
                if (count > c_maxReplyBytes - total)
                {
                    Disconnect();
                    Detail(S("message"), Text(S("The app's reply exceeded the maximum size.")));
                    return FailTransport(S("protocol_error"));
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

        bool Exchange(const Json::Value& message, Json::Value* reply, u32 timeoutMs = c_replyTimeoutMs)
        {
            if (!g_connected) return FailNotRunning();
            SArena* replyArena = ReplyArena();
            SArena_Reset(replyArena);
            u32 messageLength = 0;
            const char* bytes = Json::ToUtf8(replyArena, message, &messageLength, false);
            const auto written = Ipc::Write(g_connection, bytes, messageLength, c_replyTimeoutMs);
            if (written != Result::Success) return Lost(written);
            const char* line = nullptr;
            u32 length = 0;
            if (!ReadLine(replyArena, &line, &length, timeoutMs)) return false;
            return (Json::FromUtf8(replyArena, line, length, reply) && Json::IsObject(reply)) || FailTransport(S("protocol_error"));
        }

        enum class WindowRequest { Resume, Attach, Detach };

        bool Authorize(const Json::Value& hello, WindowRequest request)
        {
            const auto* instance = StringField(&hello, S("instance"));
            if (!instance[0] || !Json::AsBool(Field(&hello, S("authorization")))) return FailTransport(S("protocol_mismatch"));
            if (Ipc::PeerId(g_connection) != g_session.Pid || Json::AsNumber(Field(&hello, S("pid"))) != (f64)g_session.Pid
                || (g_session.WindowInstance[0] && !Is(instance, g_session.WindowInstance))) return FailTransport(S("window_changed"));
            g_session.WindowInstance = Text(instance).StringValue.Chars;
            g_session.App = Text(StringField(&hello, S("app"))).StringValue.Chars;
            auto message = Object();
            if (request == WindowRequest::Attach) Set(&message, S("attach"), Json::MakeBool(true));
            else Set(&message, request == WindowRequest::Detach ? S("detach") : S("resume"), Text(g_session.Grant));
            Json::Value reply;
            if (!Exchange(message, &reply, request == WindowRequest::Attach ? 65000 : c_replyTimeoutMs)) return false;
            if (!Json::AsBool(Field(&reply, S("ok"))))
            {
                const SChar* error = StringField(Field(&reply, S("error")), S("code"));
                return FailTransport(error[0] ? Text(error).StringValue.Chars : S("protocol_error"));
            }
            if (request == WindowRequest::Attach)
            {
                const SChar* grant = StringField(&reply, S("grant"));
                if (SStr_Length(grant) != 64) return FailTransport(S("protocol_error"));
                g_session.Grant = Text(grant).StringValue.Chars;
            }
            g_frame = Json::AsUInt(Field(&reply, S("frame")));
            return true;
        }

        bool Connect(const SChar* endpoint, u32 timeoutMs, u32 helloTimeoutMs = c_replyTimeoutMs,
            WindowRequest request = WindowRequest::Resume)
        {
            if (Ipc::Connect(endpoint, &g_connection, timeoutMs) != Result::Success) return false;
            g_connected = true;
            const char* line = nullptr;
            u32 length = 0;
            SArena* replyArena = ReplyArena();
            SArena_Reset(replyArena);
            if (!ReadLine(replyArena, &line, &length, helloTimeoutMs)) return false;
            Json::Value hello;
            const bool parsed = Json::FromUtf8(replyArena, line, length, &hello);
            const auto* version = parsed ? Field(&hello, S("protocolVersion")) : nullptr;
            const bool compatible = version ? CheckProtocol(version) : FailTransport(S("protocol_error"));
            if (!compatible)
            {
                Disconnect();
                return false;
            }
            if (request == WindowRequest::Attach || g_session.Attached())
            {
                if (Authorize(hello, request)) return true;
                Disconnect();
                return false;
            }
            if (Ipc::PeerId(g_connection) != g_session.Pid || Json::AsNumber(Field(&hello, S("pid"))) != (f64)g_session.Pid)
                return FailTransport(S("session_changed"));
            const auto* frame = Field(&hello, S("frame"));
            if (!frame || !Json::IsNumber(frame) || Field(&hello, S("instance"))) return FailTransport(S("protocol_error"));
            g_frame = (u32)frame->NumberValue;
            return true;
        }

        bool Attach()
        {
            if (!g_session.Exists() && !LoadSession()) return false;
            if (g_connected) return true;
            if (!g_session.Exists() || !g_session.Pid) return FailNotRunning();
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
                const auto* hint = Field(&reply, S("hint"));
                g_hint = hint ? *hint : Json::MakeNull();
                return true;
            }
            const auto* error = Field(&reply, S("error"));
            const auto* code = Field(error, S("code"));
            if (!String(code)) return FailTransport(S("protocol_error"));
            DetailError(error);
            const SChar* name = Text(Json::AsString(code)).StringValue.Chars;
            return Json::AsBool(Field(&reply, S("fatal"))) ? FailTransport(name) : Fail(name);
        }

    }

    Session g_session;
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

    namespace
    {
        bool SessionScopeDirectory(SChar* out, bool create)
        {
            SessionScope scope;
            if (!ResolveScope(&scope) || !FileSystem::JoinPath(scope.Root, scope.Key, out, c_maxPath)) return false;
            return !create || (FileSystem::MakeDirectory(scope.Root) && FileSystem::MakeDirectory(out));
        }

        void RemoveSessionExtension(const SChar* scopeDir, const SChar* name, const SChar* extension)
        {
            SChar file[64] = {}, path[c_maxPath] = {};
            SStr_Format(file, S("%s%s"), name, extension);
            if (FileSystem::JoinPath(scopeDir, file, path, c_maxPath)) FileSystem::RemoveFile(path);
        }

        void CleanupLiveFiles(const SChar* scopeDir, const SChar* name, bool removeControl)
        {
            if (removeControl) RemoveSessionExtension(scopeDir, name, S(".live"));

            SChar matchPrefix[64] = {};
            if (SStr_Format(matchPrefix, 64, S("%s."), name) >= 64) return;

            const SArenaTemp scratch = SArena_BeginScratch();
            const SChar** files = nullptr;
            u32 count = 0;
            if (Platform::ListFiles(scopeDir, S(".frame"), false, scratch.Arena, &files, &count))
            {
                for (u32 i = 0; i < count; ++i)
                    if (StartsWith(LastComponent(files[i]), matchPrefix)) FileSystem::RemoveFile(files[i]);
            }
            SArena_EndScratch(scratch);
        }
    }

    bool SessionFile(const SChar* name, const SChar* extension, SChar* path, bool create)
    {
        SChar own[c_maxPath] = {}, file[64] = {};
        SStr_Format(file, S("%s%s"), name, extension);
        return SessionScopeDirectory(own, create) && FileSystem::JoinPath(own, file, path, c_maxPath);
    }

    void CleanupSession(const SChar* name)
    {
        SChar scopeDir[c_maxPath] = {};
        if (!name || !name[0] || !SessionScopeDirectory(scopeDir, false)) return;
        CleanupLiveFiles(scopeDir, name, true);
        RemoveSessionExtension(scopeDir, name, S(".json"));
        RemoveSessionExtension(scopeDir, name, S(".log"));
        RemoveSessionExtension(scopeDir, name, S(".build.txt"));
        Platform::RemoveEmptyDirectory(scopeDir);
    }

    u32 ListActiveSessions(SArena* scratch, ActiveSession* out, u32 capacity)
    {
        if (!scratch || !out || !capacity) return 0;
        SessionScope scope;
        if (!ResolveScope(&scope, scratch)) return 0;
        const SChar** dirs = nullptr;
        u32 dirCount = 0;
        if (!Platform::ListSubdirectories(scope.Root, scratch, &dirs, &dirCount) || !dirCount) return 0;

        u32 count = 0;
        for (u32 d = 0; d < dirCount; ++d)
        {
            const bool isCurrent = !SStr_CompareIgnoreCaseAscii(dirs[d], scope.Key);
            SChar scopeDir[c_maxPath];
            const SChar** files = nullptr;
            u32 fileCount = 0;
            if (!FileSystem::JoinPath(scope.Root, dirs[d], scopeDir, c_maxPath)
                || !Platform::ListFiles(scopeDir, S(".json"), false, scratch, &files, &fileCount))
                continue;
            for (u32 f = 0; f < fileCount; ++f)
            {
                Json::Value value;
                if (!ReadSessionJson(scratch, files[f], &value) || Field(&value, S("instance"))) continue;
                const u64 pid = (u64)Json::AsNumber(Field(&value, S("pid")));
                if (!pid || !ProcessAlive(pid)) continue;

                const SChar* base = LastComponent(files[f]);
                const u32 baseLen = SStr_Length(base);
                const u32 stemLen = baseLen > 5 ? baseLen - 5 : baseLen;
                ActiveSession entry = {};
                SStr_CopyCounted(entry.Name, 64, base, stemLen);
                SStr_Copy(entry.App, StringField(&value, S("app")));
                SStr_Copy(entry.Scope, StringField(&value, S("scope")));
                if (!FileSystem::JoinPath(scopeDir, entry.Name, entry.Prefix, c_maxPath)) continue;
                entry.Pid = pid;
                entry.CurrentScope = isCurrent;

                u32 pos = count < capacity ? count++ : capacity;
                if (pos == capacity && !SessionBefore(entry, out[capacity - 1])) continue;
                if (pos == capacity) pos = capacity - 1;
                while (pos > 0 && SessionBefore(entry, out[pos - 1]))
                {
                    out[pos] = out[pos - 1];
                    --pos;
                }
                out[pos] = entry;
            }
        }
        return count;
    }

    bool LoadSession()
    {
        if (!SessionFile(g_session.Name, S(".json"), g_session.File, false)) return FailTransport(S("session_failed"));
        Json::Value value;
        if (!ReadSessionJson(g_arena, g_session.File, &value))
            return !FileSystem::Exists(g_session.File) || FailTransport(S("session_failed"));
        const auto* pid = Field(&value, S("pid"));
        g_session.Owner = Json::AsBool(Field(&value, S("attached"))) ? Ownership::Attached : Ownership::Launched;
        g_session.App = StringField(&value, S("app"));
        g_session.Executable = StringField(&value, S("executable"));
        g_session.Endpoint = StringField(&value, S("endpoint"));
        g_session.DataDirectory = StringField(&value, S("dataDir"));
        g_session.Pid = Json::AsUInt(pid);
        g_session.StartedMs = (u64)Json::AsNumber(Field(&value, S("startedMs")));
        g_session.WindowInstance = StringField(&value, S("instance"));
        g_session.Grant = StringField(&value, S("grant"));
        SChar endpoint[Ipc::MaxEndpointLength];
        Automation::WindowEndpoint(endpoint, g_session.Pid);
        if (g_session.Attached())
            return (g_session.WindowInstance[0] && Is(endpoint, g_session.Endpoint) && SStr_Length(g_session.Grant) == 64)
                || FailTransport(S("session_failed"));
        if (g_session.WindowInstance[0] || g_session.Grant[0] || Is(endpoint, g_session.Endpoint)) return FailTransport(S("session_failed"));
        const auto* settings = Field(&value, S("launch"));
        const SChar* values[LaunchOptions::Count] = {};
        for (u32 i = 0; i < LaunchOptions::Count; ++i)
        {
            const auto* setting = Field(settings, LaunchOptions::Fields[i].Name);
            if (setting && !String(setting)) return FailTransport(S("session_failed"));
            if (setting) values[i] = Json::AsString(setting);
        }
        return !g_session.Launch.Parse(values) || FailTransport(S("session_failed"));
    }

    bool ProcessAlive(u64 pid)
    {
        Platform::Process process;
        if (!pid || Platform::FindProcess(pid, &process) != Result::Success) return false;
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
        if (g_connected) Ipc::Close(&g_connection);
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

    bool StopApp()
    {
        g_result = Object();
        Set(&g_result, S("running"), Json::MakeBool(false));
        if (g_session.Owner != Ownership::Launched || !g_session.Pid) return true;
        Disconnect();
        Platform::Process process;
        const auto found = Platform::FindProcess(g_session.Pid, &process);
        if (found != Result::Success && found != Result::NotFound) return FailTransport(S("session_failed"));
        const u64 startedMs = found == Result::Success ? Platform::StartTimeMs(process) : 0;
        const bool identified = startedMs && startedMs == g_session.StartedMs;
        const bool reused = startedMs && g_session.StartedMs && !identified;
        if (reused) Platform::Release(&process);
        else if (found == Result::Success)
        {
            const SChar* error = g_error;
            const bool transport = g_transport;
            const Json::Value details = g_details;
            const bool connected = Connect(g_session.Endpoint, 5000, 5000);
            if (connected)
            {
                auto quit = Object();
                Set(&quit, S("quit"), Json::MakeBool(true));
                Json::Value reply;
                Exchange(quit, &reply);
            }
            Disconnect();
            int code = 0;
            auto exited = Platform::WaitForExit(process, connected ? 10000 : 0, &code);
            if ((connected || identified) && exited == Result::Timeout)
            {
                Platform::Terminate(process);
                exited = Platform::WaitForExit(process, c_terminateTimeoutMs, &code);
                Set(&g_result, S("forced"), Json::MakeBool(true));
            }
            Platform::Release(&process);
            if (exited != Result::Success)
            {
                Detail(S("pid"), Json::MakeNumber((f64)g_session.Pid));
                return FailTransport(exited == Result::Timeout ? S("not_responding") : S("session_failed"));
            }
            g_error = error;
            g_transport = transport;
            g_details = details;
            Set(&g_result, S("exitCode"), Json::MakeNumber(code));
        }
        SChar scopeDir[c_maxPath] = {};
        if (g_session.Name && g_session.Name[0] && SessionScopeDirectory(scopeDir, false))
            CleanupLiveFiles(scopeDir, g_session.Name, false);
        g_session.Pid = 0;
        return SaveSession();
    }

    bool StartApp(const SChar* app, const SChar* executable, const SChar* dataDirectory, const LaunchOptions& launch)
    {
        if (!StopApp()) return false;
        SChar directory[c_maxPath], endpoint[32], output[c_maxPath], livePrefix[c_maxPath];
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
        SChar scopeDirectory[c_maxPath] = {}, hotDirectory[c_maxPath];
        if (SessionScopeDirectory(scopeDirectory, false)) CleanupLiveFiles(scopeDirectory, g_session.Name, false);
        if (FileSystem::JoinPath(directory, S("hot"), hotDirectory, c_maxPath)) Platform::RemoveTree(hotDirectory);
        SStr_Format(endpoint, S("loopui-%016llx"), (unsigned long long)Random());
        const SChar* arguments[9 + 2 * LaunchOptions::Count] = { executable, S("--harness"), endpoint, S("--data-dir"), directory };
        u32 count = 5;
        if (SessionFile(g_session.Name, S(""), livePrefix))
        {
            arguments[count++] = S("--live-frame");
            arguments[count++] = livePrefix;
        }
        for (u32 i = 0; i < LaunchOptions::Count; ++i)
        {
            if (!launch.Argument(i)) continue;
            arguments[count++] = LaunchOptions::Fields[i].Name;
            if (LaunchOptions::Fields[i].TakesValue) arguments[count++] = launch.Argument(i);
        }
        if (launch.Offline) arguments[count++] = S("--offline");
        if (launch.Preflight) arguments[count++] = S("--preflight");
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
        g_session.StartedMs = Platform::StartTimeMs(process);
        g_session.Owner = Ownership::Launched;
        g_session.WindowInstance = g_session.Grant = S("");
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
                if (code == Automation::DisabledExitCode)
                {
                    Detail(S("executable"), Text(executable));
                    Detail(S("message"),
                        Text(S("This app does not allow automation. Set config.Automation = Host::AutomationMode::Launch in "
                               "App::Configure.")));
                    ok = FailTransport(S("automation_disabled"));
                }
                else
                {
                    Detail(S("exitCode"), Json::MakeNumber(code));
                    Diagnose(20);
                    ok = FailTransport(S("app_exited"));
                }
            }
            else if (!Remaining(deadline)) ok = FailTransport(S("timeout"));
            else
            {
                SThreadSleep(pauseMs);
                pauseMs = pauseMs < 10 ? pauseMs * 2 : 20;
            }
        }
        if (!ok)
        {
            Disconnect();
            int code = 0;
            Platform::Terminate(process);
            if (Platform::WaitForExit(process, c_terminateTimeoutMs, &code) == Result::Success) g_session.Pid = 0;
            else Detail(S("pid"), Json::MakeNumber((f64)g_session.Pid));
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

    void Stop()
    {
        if (!LoadSession()) return;
        if (g_session.Attached()) return Detach();
        if (!StopApp()) return;
        CleanupSession(g_session.Name);
        g_session.Owner = Ownership::None;
    }

    int Windows(const Platform::Arguments& arguments)
    {
        if (!Parse(arguments, 0, 0, 0)) return Usage();
        g_result = Discover();
        return Emit(0);
    }

    void AttachWindow()
    {
        if (!LoadSession()) return;
        const SChar* target = g_positionals[0];
        i64 id = 0;
        SChar executable[c_maxPath] = {}, output[c_maxPath], endpoint[Ipc::MaxEndpointLength];
        const SChar* name = S("");
        Platform::Process process = {};
        if (g_session.Pid && ProcessAlive(g_session.Pid))
        {
            Detail(S("message"), Text(S("This session is in use. Choose another --session, stop or detach first.")));
            FailTransport(S("session_busy"));
            return;
        }
        g_session.Owner = Ownership::Attached;
        g_session.WindowInstance = g_session.Grant = S("");
        if (!Automation::ParseInteger(target, 1, INT32_MAX, &id) && !IsPath(target))
        {
            const auto matches = Discover(target);
            if (matches.ArrayValue.Count > 1)
            {
                Detail(S("windows"), matches);
                FailTransport(S("ambiguous_window"));
                return;
            }
            if (matches.ArrayValue.Count == 1)
            {
                const auto* window = matches.ArrayValue.Items;
                id = Json::AsUInt(Field(window, S("pid")));
                g_session.WindowInstance = StringField(window, S("instance"));
            }
        }
        if (id) process.Id = (u64)id;
        else
        {
            if (!ResolveBuiltApp(LoadManifest(), target, executable, &name)) return;
            const SChar* arguments[] = { executable };
            if (!TempPath(g_session.Name, S("-output.txt"), output) || !Platform::Launch(arguments, 1, output, &process))
            {
                Detail(S("executable"), Text(executable));
                FailTransport(S("launch_failed"));
                return;
            }
        }
        g_session.Pid = process.Id;
        Automation::WindowEndpoint(endpoint, process.Id);
        const u64 deadline = Time::GetTickCountUs() + (id ? 2000000ull : 10000000ull);
        bool connected = false;
        while (!(connected = Connect(endpoint, 250, 5000, WindowRequest::Attach)) && !g_error && Remaining(deadline) && ProcessAlive(process.Id))
            SThreadSleep(20);
        Platform::Release(&process);
        if (!connected)
        {
            if (!g_error)
            {
                Detail(S("pid"), Json::MakeNumber((f64)g_session.Pid));
                Detail(S("message"), Text(S("No app with that process id lets a client attach: it must set config.Automation = Host::AutomationMode::Attach.")));
                FailTransport(S("not_attachable"));
            }
            return;
        }
        g_session.Executable = Text(executable).StringValue.Chars;
        g_session.Endpoint = Text(endpoint).StringValue.Chars;
        g_session.DataDirectory = S("");
        g_session.Launch = {};
        if (SaveSession()) g_result = Running();
    }

    void Detach()
    {
        if (!g_session.Exists() && !LoadSession()) return;
        Disconnect();
        if (g_session.Owner == Ownership::Launched && g_session.Pid)
        {
            Invalid(S("This session launched its app: stop it instead."));
            return;
        }
        if (g_session.Attached() && ProcessAlive(g_session.Pid))
        {
            const bool ended = Connect(g_session.Endpoint, 500, 2000, WindowRequest::Detach);
            Disconnect();
            if (!ended && !g_error)
            {
                FailTransport(S("not_responding"));
                return;
            }
            if (g_error && !Is(g_error, S("authorization_expired")) && !Is(g_error, S("window_changed"))) return;
            g_error = nullptr;
            g_transport = false;
        }
        CleanupSession(g_session.Name);
        g_session.Owner = Ownership::None;
        g_result = Object();
        Set(&g_result, S("attached"), Json::MakeBool(false));
    }

    void Reload()
    {
        if (LoadSession()) ReloadApp(nullptr);
    }

    void Status()
    {
        if (!LoadSession()) return;
        if (!g_session.Exists() || !g_session.Pid)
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
        if (!g_session.Exists()) { FailNotRunning(); return; }
        if (g_session.Attached()) { FailTransport(S("attach_unsupported")); return; }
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

    bool PreparePaths(SArena* arena, const Platform::Arguments& arguments, const SChar* directory)
    {
        for (u32 i = 2; i + 1 < arguments.Count; ++i)
        {
            const SChar* option = arguments.Values[i];
            if (Is(option, S("--"))) break;
            if (!Automation::TakesValue(option)) continue;
            const SChar* value = arguments.Values[++i];
            if (!Automation::TakesPath(option) || !value[0]) continue;
            auto resolve = [](const SChar* path, SChar* absolute, u32 capacity, void* user)
            {
                if (!user || path[0] == u'/' || path[0] == u'\\' || path[1] == u':') return Platform::FullPath(path, absolute, capacity);
                SChar joined[c_maxPath];
                return FileSystem::JoinPath((const SChar*)user, path, joined, c_maxPath) && Platform::FullPath(joined, absolute, capacity);
            };
            const SChar* paths = Automation::ResolvePaths(arena, option, value, resolve, (void*)directory);
            if (!paths)
            {
                Detail(S("option"), Text(option));
                return Invalid(S("The option's value is not a valid path."));
            }
            arguments.Values[i] = paths;
        }
        return true;
    }

    static Json::Value CommandArguments(const Platform::Arguments& arguments)
    {
        auto args = Json::MakeArray(g_arena, arguments.Count - 1);
        for (u32 i = 1; i < arguments.Count; ++i) Json::ArrayPush(g_arena, &args, Text(arguments.Values[i]));
        return args;
    }

    bool Preflight(const TestCommand* commands, u32 count)
    {
        for (u32 first = 0; first < count;)
        {
            const SArenaTemp temp = SArena_BeginTemp(g_arena);
            auto batch = Json::MakeArray(g_arena, 64);
            u64 bytes = 3;
            for (u32 i = first; i < count; ++i)
            {
                const auto& args = commands[i].Arguments;
                bytes += 3;
                for (u32 j = 1; j < args.Count; ++j) bytes += 3 + 6ull * SStr_Length(args.Values[j]);
                if (i != first && bytes > Automation::MaxRequestBytes) break;
                Json::ArrayPush(g_arena, &batch, CommandArguments(args));
            }
            Json::Value reply;
            if (!Exchange(batch, &reply)) return false;
            if (!Absorb(reply))
            {
                const u32 index = Json::AsUInt(Field(&reply, S("index")), UINT32_MAX);
                if (Is(g_error, S("invalid_arguments")) && index < batch.ArrayValue.Count)
                {
                    g_error = S("invalid_test");
                    Detail(S("file"), Text(commands[first + index].File));
                    Detail(S("line"), Json::MakeNumber(commands[first + index].Line));
                }
                return false;
            }
            first += batch.ArrayValue.Count;
            SArena_EndTemp(temp);
        }
        return true;
    }

    bool BeginTest()
    {
        auto message = Object();
        Set(&message, S("begin"), Json::MakeBool(true));
        Json::Value reply;
        return Exchange(message, &reply) && Absorb(reply);
    }

    void Forward(const Platform::Arguments& arguments, bool prepared)
    {
        if ((!prepared && !PreparePaths(g_arena, arguments, nullptr)) || !Attach()) return;
        auto message = Object();
        Set(&message, S("args"), CommandArguments(arguments));
        Automation::Command command;
        Json::Value error, reply;
        Automation::Parse(g_arena, arguments.Values + 1, arguments.Count - 1, &command, &error);
        if (Exchange(message, &reply, c_replyTimeoutMs + command.TimeoutMs)) Absorb(reply);
    }
}
