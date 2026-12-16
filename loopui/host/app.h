#pragma once

#include "loopui/core/types/schar.h"
#include "loopui/platform/input/input.h"
#include "loopui/ui/frame.h"

struct SArena;

namespace Host
{
    enum class AutomationMode : u8 { Off, Launch, Attach };

    struct AutomationClient
    {
        u64 ProcessId = 0;
        const SChar* Executable = nullptr;
    };

    enum class AutomationActionKind : u8
    {
        None,
        Click, Hover, Drag, Type, Key, Scroll, ScrollIntoView, Magnify,
        Query, Screenshot, Ink, Wait, Assert, Perf, Preferences, Clock, HttpRequests, FileChanges,
    };

    // Read only the union member matching Kind. Observations and ScrollIntoView have no payload.
    struct AutomationAction
    {
        AutomationActionKind Kind = AutomationActionKind::None;
        UI::ElementID Target = {};
        u16 Modifiers = 0;
        union
        {
            struct { Point32 Position; Input::PointerButton Button; u32 Count; } Click;
            struct { Point32 Position; } Hover;
            struct { Point32 From; Point32 To; } Drag;
            struct { u32 CharacterCount; } Type;
            Input::Key Key = {};
            Input::ScrollDelta Scroll;
            Input::MagnifyDelta Magnify;
        };
    };

    struct Config
    {
        const SChar* AppName = LOOPUI_S("App");
        const SChar* AppDataDirectory = nullptr;
        const SChar* LogName = nullptr;
        const SChar* AppIconResource = nullptr;
        const u8* AppIconPng = nullptr;
        u32 AppIconPngSize = 0;
        AutomationMode Automation = AutomationMode::Off;

        void (*Initialize)(SArena* permanentArena, SArena* frameArena, const SChar* appDataDirectory) = nullptr;
        void (*Begin)() = nullptr;
        void (*Build)() = nullptr;
        void (*End)() = nullptr;
        bool (*Authorize)(const AutomationClient& client) = nullptr;
        void (*Driven)(bool driven) = nullptr;
        // Live commands only, on the frame thread. A reported action can still be interrupted.
        void (*OnAutomationAction)(const AutomationAction& action) = nullptr;
        // Overrides native close requests. Call Host::RequestShutdown() to confirm, now or later.
        void (*CloseRequested)() = nullptr;
        void (*Shutdown)() = nullptr;
    };
}

namespace App
{
    void Configure(Host::Config& config);
    void Initialize(SArena* permanentArena, SArena* frameArena, const SChar* appDataDirectory);
    void Begin();
    void Build();
    void End();
    void Shutdown();
}

namespace Host
{
    inline Config MakeAppConfig()
    {
        Config config = {};
        App::Configure(config);
        config.Initialize = App::Initialize;
        config.Begin = App::Begin;
        config.Build = App::Build;
        config.End = App::End;
        config.Shutdown = App::Shutdown;
        return config;
    }
}
