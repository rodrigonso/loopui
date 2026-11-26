#pragma once

#include "loopui/core/types/schar.h"
#include "loopui/ui/theme.h"

struct SArena;

namespace Runtime
{
    struct Config
    {
        const SChar* AppName = LOOPUI_S("App");
        const SChar* AppDataDirectory = nullptr;
        const SChar* LogName = nullptr;

        UI::Theme::AppCatalog Themes = {};

        void (*Initialize)(SArena* permanentArena, SArena* frameArena, const SChar* appDataDirectory) = nullptr;
        void (*Begin)() = nullptr;
        void (*Build)() = nullptr;
        void (*End)() = nullptr;
        void (*Shutdown)() = nullptr;
    };
}

namespace App
{
    void Configure(Runtime::Config& config);
    void Initialize(SArena* permanentArena, SArena* frameArena, const SChar* appDataDirectory);
    void Begin();
    void Build();
    void End();
    void Shutdown();
}

namespace Runtime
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
