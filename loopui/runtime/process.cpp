#include "loopui/pch.h"
#include "loopui/runtime/process.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/http/http.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/image/image_internal.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/tasks/tasks.h"
#include "loopui/ui/ui.h"

namespace Runtime
{
    namespace
    {
        struct ProcessState
        {
            SArena Arena = {};
            bool Graphics = false;
            bool ShutdownBegun = false;
        };
        ProcessState* g_process = nullptr;
    }

    void InitializeProcess(const ProcessDesc& desc)
    {
        S_FAIL_IF(g_process, S("The process is already initialized"));
        SArena arena = SArena_Make();
        g_process = SArena_PushAndZeroStruct(&arena, ProcessState);
        g_process->Arena = arena;
        g_process->Graphics = desc.Graphics;

        // First, so that a failure in anything below is reported.
        Crash::Install(desc.LogName ? desc.LogName : desc.AppName, desc.LogDirectory);
        Log::Initialize(desc.LogName ? desc.LogName : desc.AppName, desc.LogDirectory);
        Tasks::Initialize(&g_process->Arena);
        Http::Initialize(&g_process->Arena, desc.AppName);
        Image::Initialize(&g_process->Arena);
        if (desc.Graphics) Renderer::Initialize(&g_process->Arena);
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
            // Text the contexts shared still holds shaping from the renderer's text system.
            UI::Internal::ShutdownProcess();
            Renderer::Shutdown();
        }
        Tasks::Shutdown();
        Log::Shutdown();
        SArena arena = g_process->Arena;
        g_process = nullptr;
        SArena_Release(&arena);
    }
}
