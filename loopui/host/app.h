#pragma once

#include "loopui/core/types/schar.h"
#include "loopui/platform/input/input.h"
#include "loopui/ui/frame.h"

struct SArena;

namespace Host
{
    enum class AutomationMode : u8 { Off, Launch, Attach };

    enum class AutomationActionKind : u8
    {
        None,
        Click, Hover, Drag, Type, Key, Scroll, ScrollIntoView, Magnify,
        Query, Screenshot, Ink, Wait, Assert, Perf, Preferences, Clock, HttpRequests, FileChanges,
    };

    struct AutomationAction
    {
        AutomationActionKind Kind = AutomationActionKind::None;
        UI::ElementID Target = {};
        u16 Modifiers = 0;
        union
        {
            struct { Physical::Point Position; Input::PointerButton Button; u32 Count; } Click;
            struct { Physical::Point Position; } Hover;
            struct { Physical::Point From; Physical::Point To; } Drag;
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
        void (*Driven)(bool driven) = nullptr;
        void (*OnAutomationAction)(const AutomationAction& action) = nullptr;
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
