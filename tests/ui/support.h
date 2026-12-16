#pragma once

#include "tests/test_common.h"
#include "loopui/automation/automation_internal.h"
#include "loopui/host/host_internal.h"
#include <initializer_list>

namespace UiTests
{

    struct Session
    {
        Host::Config App = {};
        Host::Instance* Host = nullptr;
        Automation::Engine* Engine = nullptr;
        Host::AutomationDriver Driver = {};
    };

    extern u64 g_seed;

    void Print(const Json::Value& value);
    using LoopTest::Expect;
    const Json::Value& Do(Automation::Engine* engine, const SChar* line, int sourceLine);
    const Json::Value& Fails(Automation::Engine* engine, const SChar* line, const SChar* code, int sourceLine);
    u32 QueryCount(Automation::Engine* engine, const SChar* line);
    Session* OpenApp(const Host::Config& app, Size32 size = { 640, 480 }, bool reducedMotion = true,
        const SChar* dataDirectory = nullptr, const SChar* imageDirectory = nullptr);
    void Close(Session* session);
    Input::KeyChord Primary(SChar c);
    bool IsText(const Json::Value* value, const SChar* text);
    const Json::Value* ErrorDetail(const Json::Value& reply, const SChar* key);
    bool Contains(const SChar* text, const SChar* part);
    u64 QueryNumber(Automation::Engine* engine, const SChar* line, std::initializer_list<const SChar*> path);
    u64 QueryBorderDim(Automation::Engine* engine, const SChar* selector, const SChar* dim);
    bool FrameBoxesEqual(Automation::Engine* engine, const Image::Pixels& frame, const SChar* aId, const SChar* bId);
    bool RenderedBoxesEqual(Session* app, const SChar* aId, const SChar* bId);
    void DragBurst(Session* app, const SChar* id, i32 dx, i32 dy, bool returnToOrigin = false);

    template <typename Base>
    struct AutomationActionsApp : Base
    {
        static inline Host::AutomationAction Last = {};
        static inline u64 LastAtUs = 0;
        static inline u32 Count = 0;

        static void OnAutomationAction(const Host::AutomationAction& action)
        {
            Last = action;
            LastAtUs = UI::GetFrameTimeUs();
            ++Count;
        }
    };

    template <typename App>
    Host::Config ConfigFor()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        if constexpr (requires { App::Initialize; }) config.Initialize = App::Initialize;
        if constexpr (requires { App::Begin; }) config.Begin = App::Begin;
        config.Build = App::Build;
        if constexpr (requires { App::End; }) config.End = App::End;
        if constexpr (requires { App::OnAutomationAction; }) config.OnAutomationAction = App::OnAutomationAction;
        if constexpr (requires { App::Shutdown; }) config.Shutdown = App::Shutdown;
        return config;
    }

    template <typename App>
    Session* OpenFor(Size32 size = { 640, 480 }, bool reducedMotion = true)
    {
        return OpenApp(ConfigFor<App>(), size, reducedMotion);
    }

    template <typename App>
    Session* OpenFor(const LoopTest::TempDir& directory)
    {
        return OpenApp(ConfigFor<App>(), { 640, 480 }, true, directory.Path);
    }

    // Start the app before attaching the engine, keeping the offscreen host's virtual clock.
    template <typename App>
    Session* OpenAttachedFor(void (*onFrame)(void*) = nullptr, void* user = nullptr)
    {
        auto* session = new Session();
        session->App = ConfigFor<App>();
        session->Host = Host::CreateOffscreen({ .App = &session->App, .ReducedMotion = true });
        session->Driver.ExpiresUs = UINT64_MAX;
        session->Engine = Automation::Create({ .Host = session->Host, .OnFrame = onFrame, .OnFrameUser = user, .Driver = &session->Driver });
        return session;
    }
}

#define CHECK(expression) Expect((expression), #expression, __LINE__)
#define DO(engine, line) Do(engine, S(line), __LINE__)
#define FAILS(engine, line, code) Fails(engine, S(line), S(code), __LINE__)
