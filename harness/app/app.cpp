#include "loopui/pch.h"
#include "harness/automation/automation.h"
#include "harness/common.h"
#include "harness/platform.h"
#include "harness/protocol.h"
#include "loopui/core/json.h"
#include "loopui/core/perf.h"
#include "loopui/core/time.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/runtime/app.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/runtime/hosts.h"
#include "loopui/runtime/offscreen_host.h"
#include "loopui/runtime/process.h"

// The app side of the harness. Launched by the loopui CLI, an app runs in an offscreen host with
// an automation engine, and answers the CLI's commands over a local endpoint. Launched any other
// way, it runs in a window like any app.
//
// After the hello (harness/protocol.h), every line the client sends gets exactly one line back:
//   { "args": ["click", "save", "--wait"] }  runs a command and replies as Automation::Execute does
//   { "quit": true }                          asks the app to quit, and replies { "ok": true }
// A line that is not one of these gets { "ok": false, "error": { "code": "..." } }.
namespace Harness
{
    namespace
    {
        using Platform::Result;

        struct Server
        {
            Runtime::Config App = {};
            SChar DataDirectory[FileSystem::MaxPathLength] = {};
            SChar ImageDirectory[FileSystem::MaxPathLength] = {};
            Size32 Size = {};
            bool ReducedMotion = false;
            int ExitCode = 0;

            Runtime::Offscreen::Host* Host = nullptr;
            Automation::Engine* Engine = nullptr;
            SArena ReplyArena = {};
            char Line[65536] = {};
        };

        bool Closing(Server* server)
        {
            return Runtime::Offscreen::GetLastOutput(server->Host).ShutdownRequested;
        }

        void RequestShutdown(void*) { Runtime::RequestShutdown(); }

        // Asks the app to quit the way its own close button would, and runs the frame that sees it.
        void Quit(Server* server)
        {
            if (Closing(server)) return;
            Runtime::EventQueue::Call(Runtime::Offscreen::GetEvents(server->Host), RequestShutdown, nullptr);
            Runtime::Offscreen::Step(server->Host, Automation::DefaultFrameDeltaUs);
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
            SArena* arena = &server->ReplyArena;
            const auto* args = Json::IsObject(message) ? Json::Get(message, S("args")) : nullptr;
            const auto* quit = Json::IsObject(message) ? Json::Get(message, S("quit")) : nullptr;
            if (quit && Json::IsBool(quit) && quit->BoolValue && message->ObjectValue.Count == 1)
            {
                Quit(server);
                auto reply = Json::MakeObject(arena, 1);
                Json::ObjectSet(arena, &reply, S("ok"), Json::MakeBool(true));
                return reply;
            }
            if (!args || !Json::IsArray(args) || message->ObjectValue.Count != 1) return Failure(arena, S("unknown_message"));
            const u32 count = args->ArrayValue.Count;
            auto** words = (const SChar**)SArena_Alloc(arena, ((size_t)count + 1) * sizeof(SChar*), alignof(SChar*));
            for (u32 i = 0; i < count; ++i)
            {
                const auto* word = &args->ArrayValue.Items[i];
                if (!Json::IsString(word)) return Failure(arena, S("unknown_message"));
                words[i] = Json::AsString(word);
            }
            // A crash while the command runs, or in the frames after it, says which it was.
            Crash::NoteCommand(words, count);
            return Automation::Execute(server->Engine, words, count);
        }

        bool Send(Server* server, Platform::Connection connection, const Json::Value& value)
        {
            return Protocol::Send(&server->ReplyArena, connection, value, 5000) == Result::Success;
        }

        void Reply(Server* server, Platform::Connection connection, const char* bytes, u32 length)
        {
            SArena* arena = &server->ReplyArena;
            SArena_Reset(arena);
            Json::Value message;
            const bool parsed = Protocol::Decode(arena, bytes, length, &message);
            Send(server, connection, parsed ? Respond(server, &message) : Failure(arena, S("invalid_json")));
        }

        // One client at a time; every line it sends gets exactly one line back.
        void Converse(Server* server, Platform::Connection connection)
        {
            SArena* arena = &server->ReplyArena;
            SArena_Reset(arena);
            auto hello = Json::MakeObject(arena, 3);
            Json::ObjectSet(arena, &hello, S("protocolVersion"), Json::MakeNumber(Protocol::Version));
            Json::ObjectSet(arena, &hello, S("pid"), Json::MakeNumber((f64)Platform::CurrentProcessID()));
            Json::ObjectSet(arena, &hello, S("frame"), Json::MakeNumber(Runtime::Offscreen::GetLastOutput(server->Host).Frame));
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
                // Disconnecting first would discard a reply the client has not read, so a closing
                // app waits briefly for the client to hang up.
                if (Closing(server))
                {
                    const u64 now = Time::GetTickCountUs();
                    if (!closingSinceUs) closingSinceUs = now;
                    else if (now - closingSinceUs > 5000000) return;
                }
                u32 count = 0;
                const auto read = Platform::ReadSome(connection, server->Line + length, sizeof(server->Line) - length, &count, 100);
                if (read != Result::Success && read != Result::Timeout) return;
                length += count;
            }
        }

        // Drives the app until it quits.
        int Serve(Server* server)
        {
            Runtime::Offscreen::HostDesc desc = {};
            desc.App = &server->App;
            desc.AppDataDirectory = server->DataDirectory;
            if (server->Size.Width) desc.Size = server->Size;
            desc.ReducedMotion = server->ReducedMotion;
            server->Host = Runtime::Offscreen::Create(desc);

            server->Engine = Automation::Create({ server->Host, server->ImageDirectory });

            while (!Closing(server))
            {
                Platform::Connection connection;
                const auto accepted = Platform::Accept(&connection, 10);
                if (accepted == Result::Waiting) continue;
                if (accepted != Result::Success)
                {
                    Platform::WriteError("The harness endpoint failed.\n");
                    server->ExitCode = 2;
                    break;
                }
                Converse(server, connection);
                Platform::Close(&connection);
            }

            // Background callbacks stop before the app shuts down; process exit abandons the work.
            Runtime::BeginProcessShutdown();
            Automation::Destroy(server->Engine);
            Runtime::Offscreen::Destroy(server->Host);
            return server->ExitCode;
        }

        int RunHarness(const SChar* endpoint, const SChar* dataDirectory, Size32 size, bool reducedMotion)
        {
            SArena arena = SArena_Make();
            Server* server = SArena_PushAndZeroStruct(&arena, Server);
            *server = {};
            server->App = Runtime::MakeAppConfig();
            server->Size = size;
            server->ReducedMotion = reducedMotion;
            if (!Platform::FullPath(dataDirectory, server->DataDirectory, FileSystem::MaxPathLength)
                || !FileSystem::MakeDirectory(server->DataDirectory)
                || !FileSystem::JoinPath(server->DataDirectory, S("screenshots"), server->ImageDirectory, FileSystem::MaxPathLength))
            {
                Platform::WriteError("The harness data directory is invalid.\n");
                SArena_Release(&arena);
                return 2;
            }
            // Claim the endpoint before the app initializes, so a duplicate touches nothing.
            const Result listening = Platform::Listen(endpoint);
            if (listening != Result::Success)
            {
                Platform::WriteError(listening == Result::AlreadyExists ? "The harness endpoint is already in use.\n"
                                                                        : "Could not create the harness endpoint.\n");
                SArena_Release(&arena);
                return 2;
            }
            server->ReplyArena = SArena_Make();
            // Replies are the harness's memory, not the app's.
            Perf::ExcludeArena(&server->ReplyArena);

            Runtime::InitializeProcess({ server->App.AppName, server->App.LogName, server->DataDirectory, true });
            const int result = Serve(server);
            Runtime::ShutdownProcess();

            Platform::StopListening();
            Perf::IncludeArena(&server->ReplyArena);
            SArena_Release(&server->ReplyArena);
            SArena_Release(&arena);
            return result;
        }
    }

    // Launched by the loopui CLI as: App --harness ENDPOINT --data-dir DIRECTORY [--size WxH] [--reduced-motion]
    int Main(int argc, char** argv)
    {
        SArena arena = SArena_MakeSmall();
        const auto arguments = Platform::ReadArguments(&arena, argc, argv);
        int result;
        if (arguments.Count < 2 || !Is(arguments.Values[1], S("--harness")))
            result = Runtime::RunWindow(Runtime::MakeAppConfig());
        else
        {
            const SChar* endpoint = nullptr;
            const SChar* directory = nullptr;
            Size32 size = {};
            bool reducedMotion = false;
            bool valid = arguments.Count > 2;
            if (valid) endpoint = arguments.Values[2];
            for (u32 i = 3; valid && i < arguments.Count; ++i)
            {
                if (Is(arguments.Values[i], S("--data-dir")) && !directory && i + 1 < arguments.Count)
                    directory = arguments.Values[++i];
                else if (Is(arguments.Values[i], S("--size")) && !size.Width && i + 1 < arguments.Count)
                    valid = Automation::ParseSize(arguments.Values[++i], &size);
                else if (Is(arguments.Values[i], S("--reduced-motion")) && !reducedMotion)
                    reducedMotion = true;
                else valid = false;
            }
            if (valid && directory && directory[0]) result = RunHarness(endpoint, directory, size, reducedMotion);
            else
            {
                Platform::WriteError("usage: App --harness ENDPOINT --data-dir DIRECTORY [--size WxH] [--reduced-motion]\n");
                result = 2;
            }
        }
        SArena_Release(&arena);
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
