#include "tests/ui/support.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/runtime/http_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"

namespace UiTests
{
    namespace
    {
        void Show(const SChar* id, const SChar* text) { UI::Text(id, SString_FromCStr(UI::GetArena(), text[0] ? text : S("-"))); }

        bool Pressed(const SChar* id, const SChar* label)
        {
            return UI::Button::Build(id, SString_FromCStr(UI::GetArena(), label)).Activated();
        }

        struct HttpApp
        {
            struct State
            {
                Http::RequestId Pending = {};
                u32 Status = 0;
                u32 Responses = 0;
                bool Failed = false;
                SChar Body[256] = {};
                SChar Tag[64] = {};
            };
            static inline State* g = nullptr;

            static void Initialize(SArena* permanentArena, SArena*, const SChar*) { g = SArena_Push<State>(permanentArena); }

            static void Respond(Http::Response* response)
            {
                ++g->Responses;
                g->Pending = {};
                g->Status = response->StatusCode;
                g->Failed = !response->Succeeded();
                const u32 length = (u32)(response->BodyLengthBytes < 255 ? response->BodyLengthBytes : 255);
                g->Body[SStr_FromUtf8((const char*)response->Body, length, g->Body, 255)] = 0;
                const SChar* tag = Http::GetResponseHeader(response, S("etag"));
                SStr_Copy(g->Tag, 64, tag ? tag : S(""));
            }

            static void Start(Http::Method method, const SChar* url)
            {
                static const char c_body[] = "{}";
                Http::Request request = {};
                request.Method = method;
                request.Url = url;
                request.ResponseCallback = Respond;
                if (method != Http::Method::Get)
                {
                    request.Body = c_body;
                    request.BodyLengthBytes = 2;
                }
                g->Pending = Http::Start(request);
            }

            static void Build()
            {
                UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Gap(UI::Sp(8)));
                if (Pressed(S("fetch"), S("Fetch"))) Start(Http::Method::Get, S("https://api.example.test/items?page=1"));
                if (Pressed(S("save"), S("Save"))) Start(Http::Method::Post, S("https://api.example.test/save"));
                if (Pressed(S("cancel"), S("Cancel"))) Http::Cancel(g->Pending);
                Show(S("state"), g->Pending ? S("loading") : g->Failed ? S("failed") : S("idle"));
                ShowNumber(S("status"), g->Status);
                ShowNumber(S("responses"), g->Responses);
                Show(S("body"), g->Body);
                Show(S("tag"), g->Tag);
                UI::EndContainer();
            }
        };

        struct FilesApp
        {
            static const SChar* Documents(const SChar* name)
            {
                SArena* arena = UI::GetArena();
                return FileSystem::JoinPath(arena, FileSystem::GetDirectory(arena, FileSystem::Directory::Documents), name);
            }

            static void Build()
            {
                UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Gap(UI::Sp(8)));
                if (Pressed(S("write"), S("Write"))) FileSystem::WriteEntireFileAtomic(Documents(S("note.txt")), "note", 4);
                if (Pressed(S("remove"), S("Remove"))) FileSystem::RemoveFile(Documents(S("note.txt")));
                Show(S("seed"), FileSystem::Exists(Documents(S("seed.txt"))) ? S("yes") : S("no"));
                UI::EndContainer();
            }
        };

        const Json::Value* Item(const Json::Value& reply, u32 index, const SChar* field)
        {
            const Json::Value* result = Automation::Result(reply);
            if (!CHECK(Json::IsArray(result) && index < result->ArrayValue.Count)) return nullptr;
            return Json::Get(&result->ArrayValue.Items[index], field);
        }

        bool HasCount(const Json::Value& reply, u32 count)
        {
            const auto* result = Automation::Result(reply);
            return Json::IsArray(result) && result->ArrayValue.Count == count;
        }
    }

    void Harness_Initialization_UsesSessionServices()
    {
        const LoopTest::TempDir directory(S("startup"));
        CHECK(directory.Ready);
        auto config = ConfigFor<HttpApp>();
        config.Initialize = [](SArena* permanent, SArena* frame, const SChar* data)
        {
            HttpApp::Initialize(permanent, frame, data);
            HttpApp::Start(Http::Method::Get, S("https://api.example.test/startup"));
            CHECK(FileSystem::WriteEntireFileAtomic(FileSystem::JoinPath(frame, data, S("init.txt")), "x", 1));
        };
        Session* app = OpenApp(config, { 640, 480 }, true, directory.Path);
        DO(app->Engine, "wait responses.text == 1");
        CHECK(IsText(Item(DO(app->Engine, "http requests --count 1"), 0, S("served")), S("offline")));
        CHECK(IsText(Item(DO(app->Engine, "files changes"), 0, S("path")), S("init.txt")));
        Close(app);
    }

    void Harness_FullHistory_HoldsAndReleasesRequests()
    {
        Session* app = OpenFor<HttpApp>();
        DO(app->Engine, "http route * --status 201");
        for (u32 batch = 0; batch < 128; ++batch)
        {
            for (u32 i = 0; i < 8; ++i) HttpApp::Start(Http::Method::Get, S("https://api.example.test/history"));
            Host::Step(app->Host, 16667);
        }
        DO(app->Engine, "http hold *");
        DO(app->Engine, "click fetch --wait");
        DO(app->Engine, "assert state.text == loading");
        const auto& history = DO(app->Engine, "http requests --count 1024 --reset");
        CHECK(Json::AsUInt(Json::Get(Json::Get(&history, S("hint")), S("dropped"))) == 1);
        DO(app->Engine, "http requests --count 1");
        DO(app->Engine, "http release --wait");
        DO(app->Engine, "assert responses.text == 1025");
        DO(app->Engine, "assert status.text == 201");
        Close(app);
    }

    void Harness_HttpRoute_AnswersWithScriptedResponse()
    {
        Session* app = OpenFor<HttpApp>();
        DO(app->Engine, "http route https://api.example.test/items* --json '{\"items\":[1]}' --headers '{\"ETag\":\"v2\"}' --times 1");
        DO(app->Engine, "click fetch");
        DO(app->Engine, "wait responses.text == 1");
        DO(app->Engine, "assert status.text == 200");
        DO(app->Engine, "assert body.text contains items");
        DO(app->Engine, "assert tag.text == v2");
        const auto& first = DO(app->Engine, "http requests --count 1");
        CHECK(IsText(Item(first, 0, S("served")), S("route")));
        CHECK(IsText(Item(first, 0, S("method")), S("GET")));
        FAILS(app->Engine, "http requests --count 2", "assertion_failed");

        DO(app->Engine, "click fetch");
        DO(app->Engine, "wait responses.text == 2");
        DO(app->Engine, "assert state.text == failed");
        const Json::Value& second = DO(app->Engine, "http requests --url *page=1 --reset");
        CHECK(IsText(Item(second, 1, S("served")), S("offline")));
        CHECK(IsText(Item(second, 1, S("error")), S("transport")));
        DO(app->Engine, "http requests --count 0");
        Close(app);
    }

    void Harness_ScriptedHttp_ParsesOffFrameThread()
    {
        Session* app = OpenFor<HttpApp>();
        DO(app->Engine, "http route * --status 201");
        u64 parserThread = 0;
        Http::Request request = { .Url = S("https://api.example.test/parse"), .UserData = &parserThread };
        request.ParseCallback = [](Http::Response* response)
        {
            *static_cast<u64*>(response->UserData) = SCurrentThreadId();
        };
        request.ResponseCallback = [](Http::Response* response)
        {
            auto& thread = *static_cast<u64*>(response->UserData);
            CHECK(thread && thread != SCurrentThreadId() && EventQueue::Current());
            thread = 0;
            HttpApp::Respond(response);
        };
        CHECK(Http::Start(request).IsValid());
        DO(app->Engine, "wait responses.text == 1");
        DO(app->Engine, "assert status.text == 201");

        DO(app->Engine, "http hold *");
        const auto held = Http::Start(request);
        CHECK(held.IsValid());
        Http::Cancel(held);
        DO(app->Engine, "wait responses.text == 2");
        CHECK(IsText(Item(DO(app->Engine, "http requests"), 1, S("error")), S("cancelled")));
        Close(app);
    }

    void Harness_HttpFail_MatchesMethod()
    {
        Session* app = OpenFor<HttpApp>();
        DO(app->Engine, "http route https://api.example.test/* --status 201");
        DO(app->Engine, "http fail https://api.example.test/save --method post");
        DO(app->Engine, "click save");
        DO(app->Engine, "wait responses.text == 1");
        DO(app->Engine, "assert state.text == failed");
        DO(app->Engine, "click fetch");
        DO(app->Engine, "wait responses.text == 2");
        DO(app->Engine, "assert status.text == 201");
        FAILS(app->Engine, "http route https://api.example.test/* --status 99", "invalid_arguments");
        FAILS(app->Engine, "http fail https://api.example.test/* --json '{}'", "invalid_arguments");
        FAILS(app->Engine, "http route https://api.example.test/* --json '{'", "invalid_arguments");
        const Json::Value& live = DO(app->Engine, "http live");
        CHECK(Json::AsBool(Json::Get(Automation::Result(live), S("offline"))) == false);
        Close(app);
    }

    void Harness_HttpHold_KeepsRequestPendingUntilReleased()
    {
        Session* app = OpenFor<HttpApp>();
        DO(app->Engine, "http route https://api.example.test/items* --json '[]'");
        DO(app->Engine, "http hold https://api.example.test/*");
        const Json::Value& clicked = DO(app->Engine, "click fetch --wait");
        CHECK(Json::AsBool(Json::Get(Automation::Result(clicked), S("settled"))));
        DO(app->Engine, "assert state.text == loading");
        const Json::Value& held = DO(app->Engine, "http requests");
        CHECK(Json::AsBool(Item(held, 0, S("held"))));
        CHECK(IsText(Item(held, 0, S("served")), S("hold")));
        const Json::Value& released = DO(app->Engine, "http release --wait");
        CHECK(Json::AsUInt(Json::Get(Automation::Result(released), S("released"))) == 1);
        DO(app->Engine, "assert state.text == idle");
        DO(app->Engine, "assert status.text == 200");
        FAILS(app->Engine, "http release 999", "unknown_request");

        DO(app->Engine, "click fetch --wait");
        DO(app->Engine, "click cancel");
        DO(app->Engine, "wait responses.text == 2");
        const Json::Value& cancelled = DO(app->Engine, "http requests");
        CHECK(IsText(Item(cancelled, 1, S("error")), S("cancelled")));
        CHECK(Item(cancelled, 1, S("held")) == nullptr);

        DO(app->Engine, "http live");
        DO(app->Engine, "http hold https://api.example.test/save");
        DO(app->Engine, "click save --wait");
        DO(app->Engine, "http release --wait");
        DO(app->Engine, "assert state.text == failed");
        const Json::Value& unanswered = DO(app->Engine, "http requests --url *save");
        CHECK(IsText(Item(unanswered, 0, S("error")), S("transport")));
        Close(app);
    }

    void Harness_HttpTargetReleased_DropsQueuedAndHeldRepliesBeforeReuse()
    {
        Session* app = OpenFor<HttpApp>();
        DO(app->Engine, "http hold *");
        const auto start = []()
        {
            HttpApp::Start(Http::Method::Get, S("https://api.example.test/held"));
            return HttpApp::g->Pending;
        };
        const auto queued = start();
        const auto held = start();
        CHECK(Http::Internal::Deliver(queued, { .StatusCode = 201 }));
        auto* queue = Host::GetEvents(app->Host);
        Http::Internal::CancelQueue(queue);
        Http::Internal::Drain(queue);
        CHECK(!Http::Internal::Deliver(held, { .StatusCode = 202 }));
        const auto replacement = start();
        CHECK(Http::Internal::Deliver(replacement, { .StatusCode = 203 }));
        Http::Cancel(replacement);
        CHECK(!Http::Internal::Deliver(replacement, { .StatusCode = 204 }));
        Host::Step(app->Host, 16667);
        CHECK(HttpApp::g->Responses == 1 && HttpApp::g->Status == 203);
        Close(app);
    }

    void Harness_FilesSandbox_RecordsAppChanges()
    {
        const LoopTest::TempDir directory(S("files"));
        CHECK(directory.Ready);
        SChar seed[FileSystem::MaxPathLength], command[FileSystem::MaxPathLength + 64];
        CHECK(directory.Join(S("seed source.txt"), seed, FileSystem::MaxPathLength));
        CHECK(FileSystem::WriteEntireFileAtomic(seed, "seed", 4));
        Session* app = OpenApp(ConfigFor<FilesApp>(), { 640, 480 }, true, directory.Path, directory.Path);

        DO(app->Engine, "assert seed.text == no");
        SStr_Format(command, S("files put folders/Documents/seed.txt --from '%s'"), seed);
        Do(app->Engine, command, __LINE__);
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert seed.text == yes");
        DO(app->Engine, "screenshot");
        CHECK(HasCount(DO(app->Engine, "files changes"), 0));
        FAILS(app->Engine, "files put ../outside.txt --from seed.txt", "invalid_arguments");

        DO(app->Engine, "click write");
        DO(app->Engine, "click remove");
        const Json::Value& changes = DO(app->Engine, "files changes --reset");
        CHECK(IsText(Item(changes, 0, S("change")), S("write")));
        CHECK(IsText(Item(changes, 0, S("path")), S("folders/Documents/note.txt")));
        CHECK(IsText(Item(changes, 1, S("change")), S("delete")));
        CHECK(HasCount(DO(app->Engine, "files changes"), 0));

        Close(app);
    }

    void Harness_FileHistoryOverflow_ReportsDroppedChangesUntilReset()
    {
        const LoopTest::TempDir directory(S("file-history"));
        SChar path[FileSystem::MaxPathLength];
        if (!CHECK(directory.Ready && directory.Join(S("note.txt"), path, FileSystem::MaxPathLength))) return;
        Session* app = OpenFor<FilesApp>(directory);
        for (u32 i = 0; i < 1025; ++i)
        {
            auto file = FileSystem::CreateForWrite(path);
            if (!CHECK(file.IsValid())) break;
            FileSystem::Close(&file);
        }
        const auto& history = DO(app->Engine, "files changes --reset");
        CHECK(HasCount(history, 1024));
        CHECK(Json::AsUInt(Json::Get(Json::Get(&history, S("hint")), S("dropped"))) == 1);
        const auto& cleared = DO(app->Engine, "files changes");
        CHECK(!Json::Get(&cleared, S("hint")));
        Close(app);
    }
}
