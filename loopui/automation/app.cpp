#include "loopui/pch.h"
#include "loopui/automation/app_internal.h"
#include "loopui/automation/automation_internal.h"
#include "loopui/automation/command_internal.h"
#include "loopui/automation/common_internal.h"
#include "loopui/automation/live_frame_internal.h"
#include "loopui/core/crash_internal.h"
#include "loopui/core/json.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/types/arena_internal.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/core/time.h"
#include "loopui/platform/crash/crash_internal.h"
#include "loopui/platform/desktop/desktop.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/filesystem/filesystem_internal.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/ipc/ipc_internal.h"
#include "loopui/platform/module/module_internal.h"
#include "loopui/platform/event_queue/event_queue_internal.h"
#include "loopui/host/host.h"
#include "loopui/host/host_internal.h"
#include <stdio.h>

namespace Automation
{
    bool WindowDirectory(SChar* path, u32 capacity)
    {
        SChar home[FileSystem::MaxPathLength];
        return FileSystem::ResolveAppDataDirectory(S("LoopUI"), home, FileSystem::MaxPathLength)
            && FileSystem::JoinPath(home, S("windows"), path, capacity) && FileSystem::MakeDirectory(path);
    }

    namespace
    {
        using Ipc::Result;

        struct HotModule
        {
            SChar Directory[FileSystem::MaxPathLength] = {};
            SChar SourcePath[FileSystem::MaxPathLength] = {};
            Module::Library Library = {};
            void* Base = nullptr;
            u64 Size = 0;
            u32 Generation = 0;
            u32 ArenaWatermark = 0;
        };

        enum class Request : u32 { None, Hello, Line, TooLarge };

        using MakeConfigFn = Host::Config (*)();

        struct WindowGrant
        {
            SChar Key[65] = {};
            SChar Executable[FileSystem::MaxPathLength] = {};
            Host::AutomationDriver Driver = {};

            bool Active(Host::Instance* host) const
            {
                return Key[0] && Driver.Active(Host::AutomationGeneration(host), Time::GetTickCountUs());
            }
            void Renew() { Driver.ExpiresUs = Time::GetTickCountUs() + 600000000; }
            bool Matches(const SChar* path, const Json::Value& key) const
            {
                if (key.StringValue.Length != 64 || !Is(Executable, path)) return false;
                u32 difference = 0;
                for (u32 i = 0; i < 64; ++i) difference |= Key[i] ^ key.StringValue.Chars[i];
                return difference == 0;
            }
            bool Issue(const SChar* path, u64 generation)
            {
                u8 random[32];
                if (!Ipc::RandomBytes(random, sizeof(random))) return false;
                constexpr const SChar* digits = S("0123456789abcdef");
                for (u32 i = 0; i < sizeof(random); ++i)
                {
                    Key[i * 2] = digits[random[i] >> 4];
                    Key[i * 2 + 1] = digits[random[i] & 15];
                }
                SStr_Copy(Executable, path);
                Driver.Generation = generation;
                return true;
            }
        };

        struct Server
        {
            MakeConfigFn MakeConfig = nullptr;
            Host::Config App = {};
            SChar DataDirectory[FileSystem::MaxPathLength] = {};
            SChar ImageDirectory[FileSystem::MaxPathLength] = {};
            HotModule Module = {};
            Host::OffscreenDesc Offscreen = {};
            bool Offline = false;
            bool Preflight = false;
            bool Attached = false;
            SChar InstanceId[48] = {};
            SChar Registration[FileSystem::MaxPathLength] = {};
            u64 PeerId = 0;
            SChar ClientPath[FileSystem::MaxPathLength] = {};
            WindowGrant Grant = {};
            Desktop::RequestId Prompt = {};
            bool Allowed = false;
            int ExitCode = 0;

            Host::Instance* Host = nullptr;
            Automation::Engine* Engine = nullptr;
            LiveFrame::Publisher Live = {};
            const SChar* LivePrefix = nullptr;
            SArena* ReplyArena = nullptr;

            SThread Transport = {};
            SEvent Wake = {};
            SEvent Replied = {};
            u32 Pending = 0;
            u32 TransportConnected = 0;
            u32 Closing = 0;
            u32 Stopping = 0;
            u32 Failed = 0;
            u32 RequestLength = 0;
            const char* Reply = nullptr;
            u32 ReplyLength = 0;
            char Line[MaxRequestBytes] = {};
        };

        void Report(const char* message)
        {
            fputs(message, stderr);
            fflush(stderr);
        }

        void OnAutomationFrame(void* user)
        {
            auto* server = static_cast<Server*>(user);
            if (server->Live.IsOpen()) server->Live.Publish(server->Host, false);
        }

        Automation::Engine* CreateEngine(Server* server)
        {
            return Automation::Create({ .Host = server->Host,
                .ImageDirectory = server->ImageDirectory,
                .OnFrame = OnAutomationFrame,
                .OnFrameUser = server,
                .DataDirectory = server->DataDirectory,
                .Offline = server->Offline,
                .App = &server->App });
        }

        void PublishLatestFrame(Server* server)
        {
            if (!server->Live.IsOpen() || !server->Host) return;
            const u32 current = Host::GetLastOutput(server->Host).Frame;
            if (current && current != server->Live.LastPublishedFrame()) server->Live.Publish(server->Host, true);
        }

        using GetAppConfigFn = void (*)(Host::Config* out);

        bool DefaultHotModulePath(SChar* out, u32 capacity)
        {
            SChar exe[FileSystem::MaxPathLength];
            if (!Module::ExecutablePath(exe, FileSystem::MaxPathLength)) return false;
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

        bool LoadHotModule(HotModule* module, const SChar* sourcePath, u32 generation, Host::Config* outConfig)
        {
            if (!sourcePath || !sourcePath[0] || !module->Directory[0]) return false;
            FileSystem::MakeDirectory(module->Directory);
            SChar copyPath[FileSystem::MaxPathLength];
#if S_PLATFORM_WINDOWS
            if (SStr_Format(copyPath, FileSystem::MaxPathLength, S("%s\\hot.%u.dll"), module->Directory, generation)
                >= FileSystem::MaxPathLength)
                return false;
#else
            if (SStr_Format(copyPath, FileSystem::MaxPathLength, S("%s/hot.%u.dylib"), module->Directory, generation)
                >= FileSystem::MaxPathLength)
                return false;
#endif
            if (!FileSystem::Internal::CopyFileTo(sourcePath, copyPath)) return false;
            Module::Library library = {};
            if (!Module::Open(copyPath, &library)) return false;
            auto getConfig = reinterpret_cast<GetAppConfigFn>(Module::FindSymbol(library, "LoopUI_GetAppConfig"));
            if (!getConfig)
            {
                Module::Close(&library);
                return false;
            }
            module->Base = nullptr;
            module->Size = 0;
            if (Module::GetRange(library, reinterpret_cast<void*>(getConfig), &module->Base, &module->Size))
                Crash::ForgetOverlappingRegions(module->Base, module->Size);
            module->Library = library;
            *outConfig = {};
            getConfig(outConfig);
            return true;
        }

        bool Closing(Server* server)
        {
            return !server->Preflight && (!server->Host || !Host::GetContext(server->Host) || Host::GetLastOutput(server->Host).ShutdownRequested);
        }

        void RequestShutdown(void*) { Host::RequestShutdown(); }

        void Quit(Server* server)
        {
            if (Closing(server)) return;
            EventQueue::Call(Host::GetEvents(server->Host), RequestShutdown, nullptr);
            Host::Step(server->Host, DefaultFrameDeltaUs);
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

        Json::Value Reload(Server* server, const SChar* requestedPath)
        {
            SArena* arena = server->ReplyArena;
            const bool hot = !server->MakeConfig;
            if (!hot && requestedPath[0]) return Failure(arena, S("reload_failed"));
            Automation::Destroy(server->Engine, server->Module.Base, server->Module.Size);
            server->Engine = nullptr;
            Image::Internal::ReleaseOwnedBy(nullptr);
            if (hot)
            {
                HotModule* module = &server->Module;
                if (requestedPath[0]) SStr_Copy(module->SourcePath, requestedPath);

                SArena_CheckModuleReleased(module->Base, module->Size, module->ArenaWatermark);
                if (module->Base && module->Size) Crash::NoteRegion(module->Base, module->Size, c_unloadedHotModule);
                Module::Close(&module->Library);
                module->Base = nullptr;
                module->Size = 0;

                if (!LoadHotModule(module, module->SourcePath, ++module->Generation, &server->App))
                {
                    server->ExitCode = 2;
                    return Failure(arena, S("reload_failed"));
                }
                module->ArenaWatermark = SArena_LastCreatedId();
            }
            else
            {
                server->App = server->MakeConfig();
            }
            if (server->App.Automation == Host::AutomationMode::Off)
            {
                server->ExitCode = DisabledExitCode;
                return Failure(arena, S("automation_disabled"));
            }
            server->Engine = CreateEngine(server);
            if (server->Live.IsOpen()) server->Live.Publish(server->Host, true);

            auto result = Json::MakeObject(arena, 2);
            Json::ObjectSet(arena, &result, S("reloaded"), Json::MakeBool(true));
            Json::ObjectSet(arena, &result, S("moduleReloaded"), Json::MakeBool(hot));
            auto reply = Json::MakeObject(arena, 3);
            Json::ObjectSet(arena, &reply, S("ok"), Json::MakeBool(true));
            Json::ObjectSet(arena, &reply, S("frame"), Json::MakeNumber(Host::GetLastOutput(server->Host).Frame));
            Json::ObjectSet(arena, &reply, S("result"), result);
            return reply;
        }

        void SetDriven(Server* server, bool driven)
        {
            auto& driver = server->Grant.Driver;
            if (driver.Connected == driven) return;
            if (!server->Engine)
                server->Engine = Automation::Create({ .Host = server->Host, .ImageDirectory = server->ImageDirectory, .Driver = &driver });
            else Automation::SetConnected(server->Engine, driven);
            if (server->App.Driven) server->App.Driven(driven);
        }

        void EndGrant(Server* server)
        {
            SetDriven(server, false);
            if (server->Engine) Automation::Destroy(server->Engine);
            server->Engine = nullptr;
            server->Grant = {};
        }

        bool Ask(Server* server, u64 generation)
        {
            const Host::AutomationClient client = { server->PeerId, server->ClientPath };
            if (server->App.Authorize) return server->App.Authorize(client);
            const Desktop::MessageButton buttons[] = { { S("Deny"), Desktop::ButtonRole::Cancel }, { S("Allow") } };
            SChar detail[FileSystem::MaxPathLength + 256];
            SStr_Format(detail, S("This program can read the UI, take screenshots and perform actions with your data. "
                "Access ends on detach, revocation, or 10 minutes of inactivity.\n\n%s\nProcess %llu"),
                client.Executable, (unsigned long long)client.ProcessId);
            server->Allowed = false;
            server->Prompt = Desktop::ShowMessage({ .Title = S("LoopUI automation"),
                .Message = S("Allow this program to control this window?"), .Detail = detail, .Kind = Desktop::MessageKind::Warning,
                .Buttons = buttons, .ButtonCount = 2 }, [](const Desktop::Result& result)
            {
                auto* owner = static_cast<Server*>(result.UserData);
                if (owner->Prompt.Value != result.Id.Value) return;
                owner->Prompt = {};
                owner->Allowed = result.Accepted() && result.ButtonIndex == 1;
            }, server);
            const u64 deadline = Time::GetTickCountUs() + 60000000;
            while (server->Prompt.IsValid() && !Closing(server) && Time::GetTickCountUs() < deadline
                && Host::AutomationGeneration(server->Host) == generation)
                Host::Step(server->Host, 100000);
            if (server->Prompt.IsValid())
            {
                Desktop::Cancel(server->Prompt);
                server->Prompt = {};
            }
            return server->Allowed;
        }

        Json::Value Authenticate(Server* server, const Json::Value* message)
        {
            SArena* arena = server->ReplyArena;
            const auto* attach = Field(message, S("attach"));
            const auto* resume = Field(message, S("resume"));
            const auto* detach = Field(message, S("detach"));
            if (!Json::IsObject(message) || message->ObjectValue.Count != 1 || !server->PeerId || !server->ClientPath[0])
                return Failure(arena, S("authorization_required"));
            auto reply = Json::MakeObject(arena, 3);
            if (attach && Json::IsBool(attach) && attach->BoolValue)
            {
                const u64 generation = Host::AutomationGeneration(server->Host);
                if (!Ask(server, generation) || Closing(server) || generation != Host::AutomationGeneration(server->Host))
                    return Failure(arena, S("authorization_denied"));
                EndGrant(server);
                if (!server->Grant.Issue(server->ClientPath, generation)) return Failure(arena, S("authorization_denied"));
                Json::ObjectSet(arena, &reply, S("grant"), Json::MakeString(arena, server->Grant.Key));
            }
            else
            {
                const auto* key = detach ? detach : resume;
                if (!String(key)) return Failure(arena, S("authorization_required"));
                if (!server->Grant.Active(server->Host) || !server->Grant.Matches(server->ClientPath, *key))
                    return Failure(arena, S("authorization_expired"));
            }
            if (detach) EndGrant(server);
            else
            {
                server->Grant.Renew();
                SetDriven(server, true);
            }
            Json::ObjectSet(arena, &reply, S("ok"), Json::MakeBool(true));
            Json::ObjectSet(arena, &reply, S("frame"), Json::MakeNumber(Host::GetLastOutput(server->Host).Frame));
            return reply;
        }

        const SChar** ReadWords(SArena* arena, const Json::Value* args)
        {
            if (!Json::IsArray(args)) return nullptr;
            const u32 count = args->ArrayValue.Count;
            auto** words = SArena_PushArrayRaw<const SChar*>(arena, (size_t)count + 1);
            for (u32 i = 0; i < count; ++i)
            {
                const auto* word = &args->ArrayValue.Items[i];
                if (!Json::IsString(word)) return nullptr;
                words[i] = Json::AsString(word);
            }
            return words;
        }

        Json::Value CheckCommands(SArena* arena, const Json::Value& batch)
        {
            for (u32 i = 0; i < batch.ArrayValue.Count; ++i)
            {
                const SArenaTemp temp = SArena_BeginTemp(arena);
                const auto* args = &batch.ArrayValue.Items[i];
                const auto* words = ReadWords(arena, args);
                if (!words) return Failure(arena, S("unknown_message"));
                Command command;
                Json::Value error;
                if (!Parse(arena, words, args->ArrayValue.Count, &command, &error))
                {
                    auto reply = Json::MakeObject(arena, 4);
                    Json::ObjectSet(arena, &reply, S("ok"), Json::MakeBool(false));
                    Json::ObjectSet(arena, &reply, S("error"), error);
                    Json::ObjectSet(arena, &reply, S("index"), Json::MakeNumber(i));
                    Json::ObjectSet(arena, &reply, S("fatal"), Json::MakeBool(true));
                    return reply;
                }
                SArena_EndTemp(temp);
            }
            auto reply = Json::MakeObject(arena, 1);
            Json::ObjectSet(arena, &reply, S("ok"), Json::MakeBool(true));
            return reply;
        }

        Json::Value Respond(Server* server, const Json::Value* message)
        {
            SArena* arena = server->ReplyArena;
            if (server->Attached)
            {
                if (!server->Grant.Driver.Connected) return Authenticate(server, message);
                if (!server->Grant.Active(server->Host)) return Failure(arena, S("authorization_expired"));
                server->Grant.Renew();
            }
            if (server->Preflight && Json::IsArray(message)) return CheckCommands(arena, *message);
            if (server->Preflight && Json::AsBool(Field(message, S("begin"))) && message->ObjectValue.Count == 1)
            {
                server->Preflight = false;
                server->Engine = CreateEngine(server);
                PublishLatestFrame(server);
                auto ready = Json::MakeObject(arena, 2);
                Json::ObjectSet(arena, &ready, S("ok"), Json::MakeBool(true));
                Json::ObjectSet(arena, &ready, S("frame"), Json::MakeNumber(Host::GetLastOutput(server->Host).Frame));
                return ready;
            }
            const auto* quit = Json::IsObject(message) ? Json::Get(message, S("quit")) : nullptr;
            if (quit && Json::IsBool(quit) && quit->BoolValue && message->ObjectValue.Count == 1)
            {
                if (server->Attached) return Failure(arena, S("attach_unsupported"));
                if (server->Preflight) server->Preflight = false;
                else Quit(server);
                auto reply = Json::MakeObject(arena, 1);
                Json::ObjectSet(arena, &reply, S("ok"), Json::MakeBool(true));
                return reply;
            }
            const auto* reload = Json::IsObject(message) ? Json::Get(message, S("reload")) : nullptr;
            if (reload && message->ObjectValue.Count == 1 && (Json::IsString(reload) || (Json::IsBool(reload) && reload->BoolValue)))
            {
                if (server->Attached) return Failure(arena, S("attach_unsupported"));
                if (server->Preflight || !server->Engine) return Failure(arena, S("unknown_message"));
                return Reload(server, Json::IsString(reload) ? Json::AsString(reload) : S(""));
            }
            const auto* args = Field(message, S("args"));
            if (server->Preflight || !args || message->ObjectValue.Count != 1) return Failure(arena, S("unknown_message"));
            const auto* words = ReadWords(arena, args);
            if (!words) return Failure(arena, S("unknown_message"));
            const u32 count = args->ArrayValue.Count;
            if (!server->Engine) return Failure(arena, S("app_closed"));
            if (!server->Attached) Crash::NoteCommand(words, count);
            const Json::Value& reply = Automation::Execute(server->Engine, words, count);
            PublishLatestFrame(server);
            return reply;
        }

        Json::Value Hello(Server* server)
        {
            SArena* arena = server->ReplyArena;
            auto hello = Json::MakeObject(arena, 3);
            Json::ObjectSet(arena, &hello, S("protocolVersion"), Json::MakeNumber(ProtocolVersion));
            Json::ObjectSet(arena, &hello, S("pid"), Json::MakeNumber((f64)SCurrentProcessId()));
            if (!server->Attached)
                Json::ObjectSet(arena, &hello, S("frame"), Json::MakeNumber(Host::GetLastOutput(server->Host).Frame));
            else
            {
                Json::ObjectSet(arena, &hello, S("authorization"), Json::MakeBool(true));
                Json::ObjectSet(arena, &hello, S("instance"), Json::MakeString(arena, server->InstanceId));
                Json::ObjectSet(arena, &hello, S("app"), Json::MakeString(arena, server->App.AppName));
            }
            return hello;
        }

        void Answer(Server* server, Request request)
        {
            SArena* arena = server->ReplyArena;
            SArena_Reset(arena);
            Json::Value reply;
            if (request == Request::Hello)
            {
                if (server->Attached) SetDriven(server, false);
                reply = Hello(server);
            }
            else if (request == Request::TooLarge) reply = Failure(arena, S("message_too_large"));
            else
            {
                Json::Value message;
                const bool parsed = Json::FromUtf8(arena, server->Line, server->RequestLength, &message);
                reply = parsed ? Respond(server, &message) : Failure(arena, S("invalid_json"));
            }
            server->Reply = Json::ToUtf8(arena, reply, &server->ReplyLength, false);
            SAtomicStore(&server->Closing, Closing(server));
        }

        void Wake(Server* server)
        {
            if (server->Attached) EventQueue::Wake(Host::GetEvents(server->Host));
            else SEventSignal(&server->Wake);
        }

        bool Exchange(Server* server, Ipc::Connection connection, Request request, u32 length)
        {
            server->RequestLength = length;
            SAtomicStore(&server->Pending, (u32)request);
            Wake(server);
            while (SAtomicLoad(&server->Pending))
            {
                if (SAtomicLoad(&server->Stopping)) return false;
                SEventWaitFor(&server->Replied, 50);
            }
            return Ipc::Write(connection, server->Reply, server->ReplyLength, 5000) == Result::Success;
        }

        void Converse(Server* server, Ipc::Connection connection)
        {
            if (server->Attached)
            {
                server->PeerId = Ipc::PeerId(connection);
                if (!server->PeerId || !Ipc::PeerExecutable(server->PeerId, server->ClientPath, FileSystem::MaxPathLength)) return;
            }
            if (!Exchange(server, connection, Request::Hello, 0)) return;
            u32 length = 0;
            u64 closingSinceUs = 0;
            u64 idleSince = Time::GetTickCountUs();
            while (!SAtomicLoad(&server->Stopping))
            {
                if (auto* end = (char*)memchr(server->Line, '\n', length))
                {
                    const u32 consumed = (u32)(end - server->Line) + 1;
                    if (!Exchange(server, connection, Request::Line, consumed - 1)) return;
                    idleSince = Time::GetTickCountUs();
                    memmove(server->Line, server->Line + consumed, length - consumed);
                    length -= consumed;
                    continue;
                }
                if (length == sizeof(server->Line))
                {
                    Exchange(server, connection, Request::TooLarge, 0);
                    return;
                }
                if (SAtomicLoad(&server->Closing))
                {
                    const u64 now = Time::GetTickCountUs();
                    if (!closingSinceUs) closingSinceUs = now;
                    else if (now - closingSinceUs > 5000000) return;
                }
                if (server->Attached && Time::GetTickCountUs() - idleSince > 10000000) return;
                u32 count = 0;
                const auto read = Ipc::ReadSome(connection, server->Line + length, sizeof(server->Line) - length, &count, 100);
                if (read == Result::Timeout) continue;
                if (read != Result::Success) return;
                length += count;
            }
        }

        void TransportMain(void* user)
        {
            auto* server = static_cast<Server*>(user);
            Crash::PrepareThread();
            while (!SAtomicLoad(&server->Stopping))
            {
                Ipc::Connection connection;
                const auto accepted = Ipc::Accept(&connection, server->Attached ? 100 : 10);
                if (accepted == Result::Waiting) continue;
                if (accepted != Result::Success)
                {
                    SAtomicStore(&server->Failed, 1);
                    break;
                }
                SAtomicStore(&server->TransportConnected, 1);
                Converse(server, connection);
                Ipc::Close(&connection);
                SAtomicStore(&server->TransportConnected, 0);
                Wake(server);
            }
            Wake(server);
        }

        void StopTransport(Server* server)
        {
            SAtomicStore(&server->Stopping, 1);
            SEventSignal(&server->Replied);
            SThreadJoin(&server->Transport);
            Ipc::StopListening();
        }

        bool ProcessRequest(Server* server)
        {
            const auto request = (Request)SAtomicLoad(&server->Pending);
            if (request == Request::None) return false;
            Answer(server, request);
            SAtomicStore(&server->Pending, 0);
            SEventSignal(&server->Replied);
            return true;
        }

        int Serve(Server* server)
        {
            if (server->LivePrefix && server->LivePrefix[0]) server->Live.Open(server->LivePrefix);
            server->Module.ArenaWatermark = SArena_LastCreatedId();
            server->Host = Host::CreateOffscreen(server->Offscreen);

            if (!server->Preflight) server->Engine = CreateEngine(server);
            PublishLatestFrame(server);
            SAtomicStore(&server->Closing, Closing(server));

            SThreadStart(&server->Transport, TransportMain, server);
            for (;;)
            {
                if (ProcessRequest(server)) continue;
                if (SAtomicLoad(&server->Failed))
                {
                    Report("The harness endpoint failed.\n");
                    server->ExitCode = 2;
                    break;
                }
                if (Closing(server) && !SAtomicLoad(&server->TransportConnected)) break;
                PublishLatestFrame(server);
                if (server->Live.IsOpen()) SEventWaitFor(&server->Wake, 10);
                else SEventWait(&server->Wake);
            }
            StopTransport(server);
            Host::BeginProcessShutdown();
            server->Live.Close();
            if (server->Engine) Automation::Destroy(server->Engine);
            if (server->Host) Host::Destroy(server->Host);
            return server->ExitCode;
        }

        int RunHarness(MakeConfigFn makeConfig, const SChar* endpoint, const SChar* dataDirectory, const SChar* livePrefix,
            const Host::OffscreenDesc& offscreen, bool offline, bool preflight)
        {
            SArena* arena = SArena_Create();
            Server* server = SArena_Push<Server>(arena);
            server->Offscreen = offscreen;
            server->Offline = offline;
            server->Preflight = preflight;
            server->LivePrefix = livePrefix;
            server->MakeConfig = makeConfig;
            if (SStr_Copy(server->DataDirectory, FileSystem::MaxPathLength, dataDirectory) >= FileSystem::MaxPathLength
                || !FileSystem::MakeDirectory(server->DataDirectory)
                || !FileSystem::JoinPath(server->DataDirectory, S("screenshots"), server->ImageDirectory, FileSystem::MaxPathLength)
                || !FileSystem::JoinPath(server->DataDirectory, S("hot"), server->Module.Directory, FileSystem::MaxPathLength))
            {
                Report("The harness data directory is invalid.\n");
                SArena_Release(arena);
                return 2;
            }
            if (makeConfig) server->App = makeConfig();
            else if (!DefaultHotModulePath(server->Module.SourcePath, FileSystem::MaxPathLength)
                || !LoadHotModule(&server->Module, server->Module.SourcePath, ++server->Module.Generation, &server->App))
            {
                Report("Could not load the app hot-reload module.\n");
                SArena_Release(arena);
                return 2;
            }
            int result = DisabledExitCode;
            if (server->App.Automation == Host::AutomationMode::Off)
                Report("This app does not allow automation. Set config.Automation = Host::AutomationMode::Launch in App::Configure.\n");
            else if (const Result listening = Ipc::Listen(endpoint); listening != Result::Success)
            {
                Report(listening == Result::AlreadyExists ? "The harness endpoint is already in use.\n"
                                                           : "Could not create the harness endpoint.\n");
                result = 2;
            }
            else
            {
                server->ReplyArena = SArena_Create();
                Perf::ExcludeArena(server->ReplyArena);

                Host::InitializeProcess({ server->App.AppName, server->App.LogName, server->DataDirectory, true });
                result = Serve(server);
                Host::ShutdownProcess();

                Perf::IncludeArena(server->ReplyArena);
                SArena_Release(server->ReplyArena);
            }
            Module::Close(&server->Module.Library);
            SArena_Release(arena);
            return result;
        }

        bool RegisterWindow(Server* server)
        {
            SChar directory[FileSystem::MaxPathLength], name[48];
            WindowRegistrationName(name, SCurrentProcessId());
            if (!WindowDirectory(directory, FileSystem::MaxPathLength)
                || !FileSystem::JoinPath(directory, name, server->Registration, FileSystem::MaxPathLength)) return false;
            u32 size = 0;
            const char* bytes = Json::ToUtf8(server->ReplyArena, Hello(server), &size, false);
            return FileSystem::WriteEntireFileAtomic(server->Registration, bytes, size);
        }

        void AttachStarted(void* user, Host::Instance* instance)
        {
            auto* server = static_cast<Server*>(user);
            server->Host = instance;
            if (!RegisterWindow(server))
            {
                server->Registration[0] = 0;
                Log::Warn(S("Automation: could not register this window for discovery. Use 'loopui attach %llu' instead."),
                    (unsigned long long)SCurrentProcessId());
            }
            SThreadStart(&server->Transport, TransportMain, server);
        }

        void AttachStopping(void* user)
        {
            auto* server = static_cast<Server*>(user);
            if (SAtomicLoad(&server->Stopping)) return;
            StopTransport(server);
            EndGrant(server);
            if (server->Registration[0] && !FileSystem::RemoveFile(server->Registration))
                Log::Warn(S("Automation: could not remove window registration '%s'."), server->Registration);
            if (SAtomicLoad(&server->Failed))
                Log::Error(S("Automation: the window listener failed. Live automation is disabled for this window."));
        }

        void AttachBetween(void* user)
        {
            auto* server = static_cast<Server*>(user);
            if (SAtomicLoad(&server->Failed)) return AttachStopping(user);
            if (server->Grant.Key[0] && !server->Grant.Active(server->Host)) EndGrant(server);
            else if (!SAtomicLoad(&server->TransportConnected)) SetDriven(server, false);
            ProcessRequest(server);
        }
    }

    int RunAttachable(const Host::Config& config)
    {
        SArena* arena = SArena_Create();
        Server* server = SArena_Push<Server>(arena);
        server->App = config;
        server->Attached = true;
        SChar endpoint[Ipc::MaxEndpointLength];
        WindowEndpoint(endpoint, SCurrentProcessId());
        SStr_Format(server->InstanceId, S("%llu-%llu"), (unsigned long long)SCurrentProcessId(), (unsigned long long)Time::GetHighResTicks());
        const SChar* temporary = FileSystem::GetDirectory(arena, FileSystem::Directory::Temporary);
        if (temporary) FileSystem::JoinPath(temporary, endpoint, server->ImageDirectory, FileSystem::MaxPathLength);
        if (Ipc::Listen(endpoint) != Result::Success)
        {
            SArena_Release(arena);
            Report("The app could not open its automation endpoint, so it runs without one.\n");
            return Host::RunWindow(config);
        }
        server->ReplyArena = SArena_Create();
        Perf::ExcludeArena(server->ReplyArena);
        const Host::WindowHooks hooks = { server, AttachStarted, AttachBetween, AttachStopping };
        const int result = Host::RunWindow(server->App, hooks);
        // Window startup can fail before the transport thread is started.
        if (!SAtomicLoad(&server->Stopping)) Ipc::StopListening();
        Perf::IncludeArena(server->ReplyArena);
        SArena_Release(server->ReplyArena);
        SArena_Release(arena);
        return result;
    }

    int RunHotWindow(int (*run)(const Host::Config&))
    {
        HotModule module = {};
        SArena* arena = SArena_Create();
        const SChar* temporary = FileSystem::GetDirectory(arena, FileSystem::Directory::Temporary);
        const bool located = temporary && DefaultHotModulePath(module.SourcePath, FileSystem::MaxPathLength)
            && FileSystem::JoinPath(temporary, S("loopui-hot-window"), module.Directory, FileSystem::MaxPathLength);
        SArena_Release(arena);
        Host::Config config = {};
        if (!located || !LoadHotModule(&module, module.SourcePath, (u32)SCurrentProcessId(), &config))
        {
            Report("Could not load the app hot-reload module.\n");
            return 2;
        }
        const int result = run(config);
        Module::Close(&module.Library);
        return result;
    }

    int RunOffscreen(MakeConfigFn makeConfig, u32 count, const SChar* const* arguments)
    {
        using L = LaunchOptions;
        constexpr OptionInfo options[] = { L::Fields[L::Size], L::Fields[L::Scale], L::Fields[L::Theme], L::Fields[L::Clock],
            L::Fields[L::ReducedMotion], { S("--data-dir"), true }, { S("--live-frame"), true },
            { S("--offline"), false }, { S("--preflight"), false } };
        enum : u32 { Data = L::Count, Live, Offline, Preflight, Count };
        static_assert(Count == sizeof(options) / sizeof(options[0]));
        const SChar* values[Count] = {};
        ArgumentSlots slots = { values };
        if (count && ReadArguments(arguments + 1, count - 1, options, Count, UINT64_MAX, 0, 0, &slots) && values[Data])
        {
            LaunchOptions launch;
            if (!launch.Parse(values))
                return RunHarness(makeConfig, arguments[0], values[Data], values[Live], launch.Settings(), values[Offline], values[Preflight]);
        }
        Report("usage: App --harness ENDPOINT --data-dir DIRECTORY [--live-frame PREFIX] [--size WxH] [--scale N] "
               "[--theme light|dark] [--clock YYYY-MM-DDTHH:MM] [--reduced-motion] [--offline]\n");
        return 2;
    }
}
