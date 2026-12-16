#pragma once

#include "loopui/core/types/schar.h"

struct SArena;

namespace Host
{
    enum class AutomationMode : u8 { Off, Launch, Attach };

    struct AutomationClient
    {
        u64 ProcessId = 0;
        const SChar* Executable = nullptr;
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
