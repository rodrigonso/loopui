#pragma once

#include "loopui/core/types/schar.h"
#include "loopui/ui/theme.h"

struct SArena;

namespace Runtime
{
    // An application: who it is and the callbacks a host drives. Every host runs the same
    // description, so an app written once runs in a window, headless, or under automation.
    struct Config
    {
        const SChar* AppName = S("App");
        // Where the app keeps its data. Null resolves the platform's app-data directory from
        // AppName. An offscreen host ignores this and uses the directory it is given.
        const SChar* AppDataDirectory = nullptr;
        // Log file prefix; defaults to AppName. Lets a second process of the same app share its
        // app data directory without interleaving logs.
        const SChar* LogName = nullptr;

        UI::Theme::AppCatalog Themes = {};

        // appDataDirectory is null when the host keeps nothing, as an offscreen host given no
        // directory does.
        void (*Initialize)(SArena* permanentArena, SArena* frameArena, const SChar* appDataDirectory) = nullptr;
        // Each frame, after input is dispatched and before UI is built.
        void (*Begin)() = nullptr;
        void (*Build)() = nullptr;
        // Each frame, once it has been laid out and rendered. The frame stays readable until the
        // next one begins.
        void (*End)() = nullptr;
        void (*Shutdown)() = nullptr;
    };
}

// The application contract. An app implements these and links an entry point, which turns
// them into a Runtime::Config and hands it to a host.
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
