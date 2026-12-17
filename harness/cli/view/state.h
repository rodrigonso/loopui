#pragma once

#include "harness/cli/cli.h"
#include "harness/cli/studio.h"
#include "harness/cli/view/activity.h"
#include "loopui/automation/live_frame_internal.h"
#include "loopui/platform/event_queue/event_queue.h"
#include <atomic>
#include <mutex>
#include <thread>

namespace Harness::Cli::ViewApp
{
    constexpr u32 c_maxSessions = 32;
    constexpr f32 c_minZoom = 0.25f;
    constexpr f32 c_maxZoom = 8.0f;

    struct ViewerState
    {
        std::mutex Lock;
        Automation::LiveFrame::Subscriber Subscriber = {};
        u32 SwitchGeneration = 0;
        SArena* PixelArena = nullptr;
        SArena* ScratchArena = nullptr;

        bool Attached = false;
        SChar SessionName[64] = {};
        SChar LivePrefix[c_maxPath] = {};
        SChar LogPath[c_maxPath] = {};
        SChar SessionFilePath[c_maxPath] = {};

        ActiveSession Sessions[c_maxSessions] = {};
        u32 SessionCount = 0;
        ActiveSession ScannedSessions[c_maxSessions] = {};
        u32 ScannedSessionCount = 0;
        bool SessionsUpdated = false;
        u32 MetaGeneration = 0;
        SChar MetaAppName[128] = {};
        u64 MetaAppPid = 0;
        bool MetaAppAlive = false;
        u64 MetaLastAliveUs = 0;
        bool MetaUpdated = false;
        UI::DropdownMenu::State* SessionMenu = nullptr;
        Image::Handle Logo = {};
        Studio::SidePanel Activity;

        Image::Handle FrameImage = {};
        u32 FrameNumber = 0;
        u32 Width = 0;
        u32 Height = 0;
        f32 Scale = 1.0f;
        bool AppDark = true;
        bool AppAlive = false;
        u64 LastAliveUs = 0;
        SChar AppName[128] = {};

        bool FitToWindow = true;
        f32 EffectiveScale = 1.0f;
        f32 PanX = 0.0f;
        f32 PanY = 0.0f;
        bool PanDragging = false;
        Point32 PanDragAnchor = {};
        f32 PanDragStartX = 0.0f;
        f32 PanDragStartY = 0.0f;
        UI::Input::ActionHandle ActionZoomIn = {};
        UI::Input::ActionHandle ActionZoomOut = {};
        UI::Input::ActionHandle ActionZoomFit = {};
        UI::Input::ActionHandle ActionZoomActual = {};
        ActivityLog Log;
        u64 LogOffset = 0;

        EventQueue::Queue* Queue = nullptr;
        std::thread Watcher;
        std::atomic<bool> Stop{ false };
        std::atomic<bool> FrameDirty{ true };
        std::atomic<bool> LogDirty{ false };
        std::atomic<bool> StateDirty{ false };
        std::atomic<bool> ScanRequested{ false };
    };

    extern ViewerState* g_view;

    void FormatShortScope(const SChar* scope, SChar* out, u32 capacity);
    void AttachSession(ViewerState* state, const ActiveSession& session);
    void DetachSession(ViewerState* state);
    SString BuildSessionNameRow(const SChar* id, const ActiveSession& session, const SChar* scopeSuffix, const ViewerPalette& p);

    void StepZoom(ViewerState* state, i32 dir);
    void ResetPan(ViewerState* state);
    void FitCanvas(ViewerState* state);
    void ApplyZoomAt(ViewerState* state, f32 targetScale, f32 anchorOffsetX = 0.0f, f32 anchorOffsetY = 0.0f);
    void BuildCanvas(const ViewerPalette& p, UI::Padding frame);
}
