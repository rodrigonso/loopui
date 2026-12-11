#include "loopui/pch.h"
#include "harness/automation/automation.h"
#include "harness/common.h"
#include "harness/live_frame.h"
#include "harness/platform.h"
#include "harness/protocol.h"
#include "loopui/core/crash_internal.h"
#include "loopui/core/json.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/types/arena_internal.h"
#include "loopui/core/time.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/host/app.h"
#include "loopui/platform/event_queue/event_queue_internal.h"
#include "loopui/host/host_internal.h"

namespace Harness
{
    namespace
    {
        using Platform::Result;

        struct LaunchOptions
        {
            Size32 Size = {};
            f32 Scale = 0;
            bool Light = false;
            bool ReducedMotion = false;
            Time::DateTime Clock = {};
        };

        struct Server
        {
            Host::Config App = {};
            SChar DataDirectory[FileSystem::MaxPathLength] = {};
            SChar ImageDirectory[FileSystem::MaxPathLength] = {};
#if defined(LOOPUI_HOT_RELOAD)
            SChar HotDirectory[FileSystem::MaxPathLength] = {};
            SChar HotSourcePath[FileSystem::MaxPathLength] = {};
            Platform::Library HotModule = {};
            void* HotModuleBase = nullptr;
            u64 HotModuleSize = 0;
            u32 HotGeneration = 0;
            u32 HotArenaWatermark = 0;
#endif
            LaunchOptions Launch = {};
            int ExitCode = 0;

            Host::Offscreen::Instance* Host = nullptr;
            Automation::Engine* Engine = nullptr;
            LiveFrame::Publisher Live = {};
            const SChar* LivePrefix = nullptr;
            SArena* ReplyArena = nullptr;
            char Line[65536] = {};
        };

        void OnAutomationFrame(void* user)
        {
            auto* server = static_cast<Server*>(user);
            if (server->Live.IsOpen()) server->Live.Publish(server->Host, false);
        }

        void PublishLatestFrame(Server* server)
        {
            if (!server->Live.IsOpen() || !server->Host) return;
            const u32 current = Host::Offscreen::GetLastOutput(server->Host).Frame;
            if (current && current != server->Live.LastPublishedFrame()) server->Live.Publish(server->Host, true);
        }

#if defined(LOOPUI_HOT_RELOAD)
        using GetAppConfigFn = void (*)(Host::Config* out);

        bool DefaultHotModulePath(SChar* out, u32 capacity)
        {
            SChar exe[FileSystem::MaxPathLength];
            if (!Platform::ExecutablePath(exe, FileSystem::MaxPathLength)) return false;
            u32 len = SStr_Length(exe);
            u32 sep = len;
            while (sep > 0 && exe[sep - 1] != u'\\' && exe[sep - 1] != u'/') --sep;
            if (!sep) return false;
            exe[sep - 1] = 0;
            const SChar* file = exe + sep;
#if S_PLATFORM_WINDOWS
            u32 stemLen = SStr_Length(file);
            if (stemLen > 4 && !SStr_CompareIgnoreCaseAscii(file + stemLen - 4, S(".exe"))) stemLen -= 4;
            SChar stem[256];
            if (stemLen >= 256) return false;
            SStr_CopyRaw(stem, file, stemLen);
            stem[stemLen] = 0;
            return SStr_Format(out, capacity, S("%s\\%s_module.dll"), exe, stem) < capacity;
#else
            return SStr_Format(out, capacity, S("%s/lib%s_module.dylib"), exe, file) < capacity;
#endif
        }

        constexpr const char* c_unloadedHotModule =
            "an unloaded hot-reload module. A background thread, timer, callback, or pointer from before reload outlived "
            "App::Shutdown(). Stop and join all app threads and unregister external callbacks in App::Shutdown().";

        bool LoadHotModule(const SChar* sourcePath, const SChar* hotDir, u32 generation, Platform::Library* outLib, void** outBase,
            u64* outSize, Host::Config* outConfig)
        {
            if (!sourcePath || !sourcePath[0] || !hotDir || !hotDir[0]) return false;
            FileSystem::MakeDirectory(hotDir);
            SChar copyPath[FileSystem::MaxPathLength];
#if S_PLATFORM_WINDOWS
            if (SStr_Format(copyPath, FileSystem::MaxPathLength, S("%s\\hot.%u.dll"), hotDir, generation) >= FileSystem::MaxPathLength)
                return false;
#else
            if (SStr_Format(copyPath, FileSystem::MaxPathLength, S("%s/hot.%u.dylib"), hotDir, generation) >= FileSystem::MaxPathLength)
                return false;
#endif
            if (!Platform::CopyFileTo(sourcePath, copyPath)) return false;
            Platform::Library lib = {};
            if (!Platform::OpenLibrary(copyPath, &lib)) return false;
            auto getConfig = reinterpret_cast<GetAppConfigFn>(Platform::FindSymbol(lib, "LoopUI_GetAppConfig"));
            if (!getConfig)
            {
                Platform::CloseLibrary(&lib);
                return false;
            }
            void* base = nullptr;
            u64 size = 0;
            if (Platform::LibraryRange(lib, reinterpret_cast<void*>(getConfig), &base, &size))
            {
                Crash::ForgetOverlappingRegions(base, size);
            }
            if (outBase) *outBase = base;
            if (outSize) *outSize = size;
            *outLib = lib;
            *outConfig = {};
            getConfig(outConfig);
            return true;
        }
#endif

        bool Closing(Server* server)
        {
            return !server->Host || !Host::Offscreen::GetContext(server->Host)
                || Host::Offscreen::GetLastOutput(server->Host).ShutdownRequested;
        }

        void RequestShutdown(void*) { Host::RequestShutdown(); }

        void Quit(Server* server)
        {
            if (Closing(server)) return;
            EventQueue::Call(Host::Offscreen::GetEvents(server->Host), RequestShutdown, nullptr);
            Host::Offscreen::Step(server->Host, Automation::DefaultFrameDeltaUs);
        }

        Json::Value Failure(SArena* arena, const SChar* code)
        {
            auto error = Json::MakeObject(arena, 1);
            Json::ObjectSet(arena, &error, S("code"), Json::MakeString(arena, code));
            auto reply = Json::MakeObject(arena, 2);
            Json::ObjectSet(arena, &reply, S("ok"), Json::MakeBool(false));
            Json::ObjectSet(arena, &reply, S("error"), error);
            return reply;
        }

        Json::Value Respond(Server* server, const Json::Value* message)
        {
            SArena* arena = server->ReplyArena;
            const auto* args = Json::IsObject(message) ? Json::Get(message, S("args")) : nullptr;
            const auto* quit = Json::IsObject(message) ? Json::Get(message, S("quit")) : nullptr;
            if (quit && Json::IsBool(quit) && quit->BoolValue && message->ObjectValue.Count == 1)
            {
                Quit(server);
                auto reply = Json::MakeObject(arena, 1);
                Json::ObjectSet(arena, &reply, S("ok"), Json::MakeBool(true));
                return reply;
            }
            const auto* reload = Json::IsObject(message) ? Json::Get(message, S("reload")) : nullptr;
            if (reload && message->ObjectValue.Count == 1 && (Json::IsString(reload) || (Json::IsBool(reload) && reload->BoolValue)))
            {
                const SChar* requestedPath = Json::IsString(reload) ? Json::AsString(reload) : S("");
#if !defined(LOOPUI_HOT_RELOAD)
                if (requestedPath[0]) return Failure(arena, S("reload_failed"));
#endif
                if (server->Engine) { Automation::Destroy(server->Engine); server->Engine = nullptr; }
#if defined(LOOPUI_HOT_RELOAD)
                const SChar* sourcePath = requestedPath[0] ? requestedPath : server->HotSourcePath;
                if (requestedPath[0]) SStr_Copy(server->HotSourcePath, requestedPath);

                Host::Offscreen::DestroyApp(server->Host, server->HotModuleBase, server->HotModuleSize);
                Image::Internal::ReleaseOwnedBy(nullptr);
                SArena_CheckModuleReleased(server->HotModuleBase, server->HotModuleSize, server->HotArenaWatermark);
                if (server->HotModuleBase && server->HotModuleSize)
                    Crash::NoteRegion(server->HotModuleBase, server->HotModuleSize, c_unloadedHotModule);
                Platform::CloseLibrary(&server->HotModule);
                server->HotModuleBase = nullptr;
                server->HotModuleSize = 0;

                if (!LoadHotModule(sourcePath, server->HotDirectory, ++server->HotGeneration, &server->HotModule, &server->HotModuleBase,
                        &server->HotModuleSize, &server->App))
                {
                    server->ExitCode = 2;
                    return Failure(arena, S("reload_failed"));
                }
                server->HotArenaWatermark = SArena_LastCreatedId();
                constexpr bool moduleReloaded = true;
#else
                Host::Offscreen::DestroyApp(server->Host);
                Image::Internal::ReleaseOwnedBy(nullptr);
                server->App = Host::MakeAppConfig();
                constexpr bool moduleReloaded = false;
#endif
                Host::Offscreen::CreateApp(server->Host, &server->App, server->DataDirectory);
                server->Engine = Automation::Create({ server->Host, server->ImageDirectory, OnAutomationFrame, server });
                if (server->Live.IsOpen()) server->Live.Publish(server->Host, true);

                auto result = Json::MakeObject(arena, 2);
                Json::ObjectSet(arena, &result, S("reloaded"), Json::MakeBool(true));
                Json::ObjectSet(arena, &result, S("moduleReloaded"), Json::MakeBool(moduleReloaded));
                auto reply = Json::MakeObject(arena, 3);
                Json::ObjectSet(arena, &reply, S("ok"), Json::MakeBool(true));
                Json::ObjectSet(arena, &reply, S("frame"), Json::MakeNumber(Host::Offscreen::GetLastOutput(server->Host).Frame));
                Json::ObjectSet(arena, &reply, S("result"), result);
                return reply;
            }
            if (!args || !Json::IsArray(args) || message->ObjectValue.Count != 1) return Failure(arena, S("unknown_message"));
            const u32 count = args->ArrayValue.Count;
            auto** words = SArena_PushArrayRaw<const SChar*>(arena, (size_t)count + 1);
            for (u32 i = 0; i < count; ++i)
            {
                const auto* word = &args->ArrayValue.Items[i];
                if (!Json::IsString(word)) return Failure(arena, S("unknown_message"));
                words[i] = Json::AsString(word);
            }
            Crash::NoteCommand(words, count);
            const Json::Value& reply = Automation::Execute(server->Engine, words, count);
            PublishLatestFrame(server);
            return reply;
        }

        bool Send(Server* server, Platform::Connection connection, const Json::Value& value)
        {
            return Protocol::Send(server->ReplyArena, connection, value, 5000) == Result::Success;
        }

        void Reply(Server* server, Platform::Connection connection, const char* bytes, u32 length)
        {
            SArena* arena = server->ReplyArena;
            SArena_Reset(arena);
            Json::Value message;
            const bool parsed = Protocol::Decode(arena, bytes, length, &message);
            Send(server, connection, parsed ? Respond(server, &message) : Failure(arena, S("invalid_json")));
        }

        void Converse(Server* server, Platform::Connection connection)
        {
            SArena* arena = server->ReplyArena;
            SArena_Reset(arena);
            auto hello = Json::MakeObject(arena, 3);
            Json::ObjectSet(arena, &hello, S("protocolVersion"), Json::MakeNumber(Protocol::Version));
            Json::ObjectSet(arena, &hello, S("pid"), Json::MakeNumber((f64)Platform::CurrentProcessID()));
            Json::ObjectSet(arena, &hello, S("frame"), Json::MakeNumber(Host::Offscreen::GetLastOutput(server->Host).Frame));
            if (!Send(server, connection, hello)) return;
            u32 length = 0;
            u64 closingSinceUs = 0;
            for (;;)
            {
                if (auto* end = (char*)memchr(server->Line, '\n', length))
                {
                    const u32 consumed = (u32)(end - server->Line) + 1;
                    Reply(server, connection, server->Line, consumed - 1);
                    memmove(server->Line, server->Line + consumed, length - consumed);
                    length -= consumed;
                    continue;
                }
                if (length == sizeof(server->Line))
                {
                    Send(server, connection, Failure(arena, S("message_too_large")));
                    return;
                }
                if (Closing(server))
                {
                    const u64 now = Time::GetTickCountUs();
                    if (!closingSinceUs) closingSinceUs = now;
                    else if (now - closingSinceUs > 5000000) return;
                }
                u32 count = 0;
                const auto read = Platform::ReadSome(connection, server->Line + length, sizeof(server->Line) - length, &count, 100);
                if (read == Result::Timeout)
                {
                    PublishLatestFrame(server);
                    continue;
                }
                if (read != Result::Success) return;
                length += count;
            }
        }

        int Serve(Server* server)
        {
            Host::Offscreen::Desc desc = {};
            desc.App = &server->App;
            desc.AppDataDirectory = server->DataDirectory;
            if (server->Launch.Size.Width) desc.Size = server->Launch.Size;
            if (server->Launch.Scale) desc.Scale = server->Launch.Scale;
            desc.SystemDark = !server->Launch.Light;
            desc.ReducedMotion = server->Launch.ReducedMotion;
            desc.Clock = server->Launch.Clock;
            if (server->LivePrefix && server->LivePrefix[0]) server->Live.Open(server->LivePrefix);
#if defined(LOOPUI_HOT_RELOAD)
            server->HotArenaWatermark = SArena_LastCreatedId();
#endif
            server->Host = Host::Offscreen::Create(desc);

            server->Engine = Automation::Create({ server->Host, server->ImageDirectory, OnAutomationFrame, server });
            PublishLatestFrame(server);

            while (!Closing(server))
            {
                Platform::Connection connection;
                const auto accepted = Platform::Accept(&connection, 10);
                if (accepted == Result::Waiting)
                {
                    PublishLatestFrame(server);
                    continue;
                }
                if (accepted != Result::Success)
                {
                    Platform::WriteError("The harness endpoint failed.\n");
                    server->ExitCode = 2;
                    break;
                }
                Converse(server, connection);
                Platform::Close(&connection);
            }

            Host::BeginProcessShutdown();
            server->Live.Close();
            if (server->Engine) Automation::Destroy(server->Engine);
            if (server->Host) Host::Offscreen::Destroy(server->Host);
            return server->ExitCode;
        }

        int RunHarness(const SChar* endpoint, const SChar* dataDirectory, const SChar* livePrefix, const LaunchOptions& launch)
        {
            SArena* arena = SArena_Create();
            Server* server = SArena_Push<Server>(arena);
            server->Launch = launch;
            server->LivePrefix = livePrefix;
            if (!Platform::FullPath(dataDirectory, server->DataDirectory, FileSystem::MaxPathLength)
                || !FileSystem::MakeDirectory(server->DataDirectory)
                || !FileSystem::JoinPath(server->DataDirectory, S("screenshots"), server->ImageDirectory, FileSystem::MaxPathLength))
            {
                Platform::WriteError("The harness data directory is invalid.\n");
                SArena_Release(arena);
                return 2;
            }
#if defined(LOOPUI_HOT_RELOAD)
            SChar defaultModule[FileSystem::MaxPathLength];
            if (!FileSystem::JoinPath(server->DataDirectory, S("hot"), server->HotDirectory, FileSystem::MaxPathLength))
            {
                Platform::WriteError("The hot-reload directory path is invalid.\n");
                SArena_Release(arena);
                return 2;
            }
            Platform::RemoveTree(server->HotDirectory);
            if (!DefaultHotModulePath(defaultModule, FileSystem::MaxPathLength)
                || !LoadHotModule(defaultModule, server->HotDirectory, ++server->HotGeneration, &server->HotModule,
                    &server->HotModuleBase, &server->HotModuleSize, &server->App))
            {
                Platform::WriteError("Could not load the app hot-reload module.\n");
                SArena_Release(arena);
                return 2;
            }
            SStr_Copy(server->HotSourcePath, defaultModule);
#else
            server->App = Host::MakeAppConfig();
#endif
            const Result listening = Platform::Listen(endpoint);
            if (listening != Result::Success)
            {
                Platform::WriteError(listening == Result::AlreadyExists ? "The harness endpoint is already in use.\n"
                                                                        : "Could not create the harness endpoint.\n");
#if defined(LOOPUI_HOT_RELOAD)
                Platform::CloseLibrary(&server->HotModule);
#endif
                SArena_Release(arena);
                return 2;
            }
            server->ReplyArena = SArena_Create();
            Perf::ExcludeArena(server->ReplyArena);

            Host::InitializeProcess({ server->App.AppName, server->App.LogName, server->DataDirectory, true });
            const int result = Serve(server);
            Host::ShutdownProcess();

            Platform::StopListening();
            Perf::IncludeArena(server->ReplyArena);
            SArena_Release(server->ReplyArena);
#if defined(LOOPUI_HOT_RELOAD)
            Platform::CloseLibrary(&server->HotModule);
#endif
            SArena_Release(arena);
            return result;
        }
    }

    int Main(int argc, char** argv)
    {
        SArena* arena = SArena_Create({ .Reserve = 1u << 20 });
        const auto arguments = Platform::ReadArguments(arena, argc, argv);
        int result;
        if (arguments.Count < 2 || !Is(arguments.Values[1], S("--harness")))
        {
#if defined(LOOPUI_HOT_RELOAD)
            SChar defaultModule[FileSystem::MaxPathLength];
            SChar tempDir[FileSystem::MaxPathLength];
            SChar hotDir[FileSystem::MaxPathLength];
            Platform::Library module = {};
            Host::Config config = {};
            if (DefaultHotModulePath(defaultModule, FileSystem::MaxPathLength)
                && Platform::TempDirectory(tempDir, FileSystem::MaxPathLength)
                && FileSystem::JoinPath(tempDir, S("loopui-hot-window"), hotDir, FileSystem::MaxPathLength)
                && LoadHotModule(defaultModule, hotDir, (u32)Platform::CurrentProcessID(), &module, nullptr, nullptr, &config))
            {
                result = Host::RunWindow(config);
                Platform::CloseLibrary(&module);
            }
            else
            {
                Platform::WriteError("Could not load the app hot-reload module.\n");
                result = 2;
            }
#else
            result = Host::RunWindow(Host::MakeAppConfig());
#endif
        }
        else
        {
            const SChar* endpoint = nullptr;
            const SChar* directory = nullptr;
            const SChar* livePrefix = nullptr;
            LaunchOptions launch = {};
            bool theme = false;
            bool valid = arguments.Count > 2;
            if (valid) endpoint = arguments.Values[2];
            for (u32 i = 3; valid && i < arguments.Count; ++i)
            {
                const SChar* argument = arguments.Values[i];
                const bool hasValue = i + 1 < arguments.Count;
                if (Is(argument, S("--data-dir")) && !directory && hasValue)
                    directory = arguments.Values[++i];
                else if (Is(argument, S("--live-frame")) && !livePrefix && hasValue)
                    livePrefix = arguments.Values[++i];
                else if (Is(argument, S("--size")) && !launch.Size.Width && hasValue)
                    valid = Automation::ParseSize(arguments.Values[++i], &launch.Size);
                else if (Is(argument, S("--scale")) && !launch.Scale && hasValue)
                    valid = Automation::ParseScale(arguments.Values[++i], &launch.Scale);
                else if (Is(argument, S("--theme")) && !theme && hasValue)
                    valid = theme = Automation::ParseTheme(arguments.Values[++i], &launch.Light);
                else if (Is(argument, S("--clock")) && !launch.Clock.Year && hasValue)
                    valid = Automation::ParseClock(arguments.Values[++i], &launch.Clock);
                else if (Is(argument, S("--reduced-motion")) && !launch.ReducedMotion)
                    launch.ReducedMotion = true;
                else valid = false;
            }
            if (valid && directory && directory[0]) result = RunHarness(endpoint, directory, livePrefix, launch);
            else
            {
                Platform::WriteError("usage: App --harness ENDPOINT --data-dir DIRECTORY [--live-frame PREFIX] [--size WxH] [--scale N] "
                                     "[--theme light|dark] [--clock YYYY-MM-DDTHH:MM] [--reduced-motion]\n");
                result = 2;
            }
        }
        SArena_Release(arena);
        return result;
    }
}

#if S_PLATFORM_WINDOWS

#include "loopui/win32.h"

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) { return Harness::Main(0, nullptr); }

#elif S_PLATFORM_MACOS

int main(int argc, char** argv) { return Harness::Main(argc, argv); }

#else
#error "The LoopUI harness needs a program entry point for this platform."
#endif
