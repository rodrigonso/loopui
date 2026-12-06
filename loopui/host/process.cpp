#include "loopui/pch.h"
#include "loopui/host/process.h"
#include "loopui/platform/crash/crash.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/http/http.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/tasks/tasks.h"
#include "loopui/ui/ui.h"

namespace Host
{
    namespace
    {
        struct ProcessState
        {
            SArena* Arena = nullptr;
            bool Graphics = false;
            bool ShutdownBegun = false;
        };
        ProcessState* g_process = nullptr;
    }

    void InitializeProcess(const ProcessDesc& desc)
    {
        S_FAIL_IF(g_process, S("The process is already initialized"));
        // Released last, after the check for arenas left live, so it isn't counted itself.
        SArena* arena = SArena_Create({ .Name = "process", .Flags = SArenaFlag::Untracked });
        g_process = SArena_Push<ProcessState>(arena);
        g_process->Arena = arena;
        g_process->Graphics = desc.Graphics;

        Crash::Install(desc.LogName ? desc.LogName : desc.AppName, desc.LogDirectory);
        Log::Initialize(desc.LogName ? desc.LogName : desc.AppName, desc.LogDirectory);
        Tasks::Initialize(arena);
        Http::Initialize(desc.AppName);
        Image::Initialize(arena);
        if (desc.Graphics) Renderer::Initialize(arena);
    }

    bool ResolveAppDataDirectory(const SChar* appName, const SChar* configured, SChar* outPath, u32 capacity)
    {
        if (!configured) return FileSystem::ResolveAppDataDirectory(appName, outPath, capacity);

        const u32 length = SStr_Length(configured);
        if (length == 0 || length >= capacity) return false;
        SStr_Copy(outPath, capacity, configured);
        return FileSystem::MakeDirectory(outPath);
    }

    void BeginProcessShutdown()
    {
        S_FAIL_IF(!g_process, S("The process is not initialized"));
        if (g_process->ShutdownBegun) return;
        g_process->ShutdownBegun = true;
        Tasks::BeginShutdown();
        Image::Internal::BeginShutdown();
        Http::Shutdown();
    }

    void ShutdownProcess()
    {
        BeginProcessShutdown();
        if (g_process->Graphics)
        {
            UI::Internal::ShutdownProcess();
            Renderer::Shutdown();
        }
        Tasks::Shutdown();
        Log::Shutdown();
        SArena* arena = g_process->Arena;
        g_process = nullptr;
        SArena_Release(arena);
    }
}
