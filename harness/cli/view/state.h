#pragma once

#include "harness/cli/cli.h"
#include "loopui/automation/live_frame_internal.h"
#include "loopui/platform/event_queue/event_queue.h"
#include "loopui/platform/image/image.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/composites/overlays/dropdown_menu.h"
#include "loopui/ui/theme.h"
#include "loopui/ui/ui.h"
#include <atomic>
#include <mutex>
#include <thread>

namespace Harness::Cli::ViewApp
{
    constexpr u32 c_maxLogEntries = 1000;
    constexpr u32 c_maxSessions = 32;
    constexpr u32 c_sidebarWidth = 420u;
    constexpr f32 c_minZoom = 0.25f;
    constexpr f32 c_maxZoom = 8.0f;

    enum class LogCategory : u8
    {
        Lifecycle,
        Input,
        State,
        Assert,
        Probe,
        Other,
    };

    enum class LogFilter : u8
    {
        All,
        Actions,
        Errors,
    };

    struct LogEntry
    {
        u64 Id = 0;
        SChar Time[16] = {};
        SChar Verb[24] = {};
        SChar Headline[160] = {};
        SChar Subtitle[160] = {};
        SChar RawCommand[200] = {};
        SChar* RawDetail = nullptr;
        LogCategory Category = LogCategory::Other;
        u32 Frame = 0;
        u32 Exit = 0;
        u32 RunIndex = 0;
        u16 ExpandedHeight = 0;
        bool Expanded = false;
    };

    struct RunMeta
    {
        u32 RunIndex = 0;
        bool Expanded = false;
        bool UserToggled = false;
    };

    struct LaunchContext
    {
        SChar SessionName[64] = {};
        SChar LivePrefix[c_maxPath] = {};
        u32 InitialTail = 50;
    };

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

        Image::Handle FrameImage = {};
        u32 FrameNumber = 0;
        u32 Width = 0;
        u32 Height = 0;
        f32 Scale = 1.0f;
        bool AppDark = true;
        u64 AppPid = 0;
        bool AppAlive = false;
        u64 LastAliveUs = 0;
        SChar AppName[128] = {};

        bool FitToWindow = true;
        f32 Zoom = 1.0f;
        f32 EffectiveScale = 1.0f;
        f32 PanX = 0.0f;
        f32 PanY = 0.0f;
        bool PanDragging = false;
        Point32 PanDragAnchor = {};
        f32 PanDragStartX = 0.0f;
        f32 PanDragStartY = 0.0f;
        Size32 LastWindowSize = {};
        Size32 ChromeSize = {};
        UI::Input::ActionHandle ActionZoomIn = {};
        UI::Input::ActionHandle ActionZoomOut = {};
        UI::Input::ActionHandle ActionZoomFit = {};
        UI::Input::ActionHandle ActionZoomActual = {};
        LogFilter Filter = LogFilter::All;

        LogEntry Entries[c_maxLogEntries] = {};
        RunMeta Runs[c_maxLogEntries] = {};
        UI::ListView::State* ActivityList = nullptr;
        u32 EntryHead = 0;
        u32 EntryCount = 0;
        u32 CurrentRun = 1;
        u32 LastLoggedFrame = 0;
        u64 NextEntryId = 1;
        u64 LogOffset = 0;

        EventQueue::Queue* Queue = nullptr;
        std::thread Watcher;
        std::atomic<bool> Stop{ false };
        std::atomic<bool> FrameDirty{ true };
        std::atomic<bool> LogDirty{ false };
        std::atomic<bool> StateDirty{ false };
        std::atomic<bool> ScanRequested{ false };
    };

    struct ViewerPalette
    {
        Color Surface;
        Color SurfaceRaised;
        Color Background;
        Color Border;
        Color BorderStrong;
        Color Accent;
        Color AccentSubtle;
        Color TextMuted;
        Color TextSecondary;
        Color Success;
        Color Danger;
        Color Warning;
        Color Info;
    };

    extern LaunchContext g_launch;
    extern ViewerState* g_view;

    inline SString Label(const SChar* text) { return SString_FromCStr(UI::GetArena(), text); }

    inline u16 SmallButtonHeight() { return (u16)(Renderer::MeasureInlineLineHeight() + 2u + 2u * UI::Sp(UI::Theme::Spacing::XXS)); }

    inline bool IsDefaultSessionName(const SChar* name) { return !name || !name[0] || !SStr_CompareIgnoreCaseAscii(name, S("default")); }

    void FreeAllEntryDetails(ViewerState* state);
    void LoadInitialLog(ViewerState* state);
    void PollLog(ViewerState* state);
    void ClearLog(ViewerState* state, bool resetOffset);
    bool MatchesFilter(const LogEntry& e, LogFilter filter);

    void FormatShortScope(const SChar* scope, SChar* out, u32 capacity);
    void AttachSession(ViewerState* state, const ActiveSession& session);
    void DetachSession(ViewerState* state);
    void BuildSessionNameRow(const SChar* id, const SChar* app, const SChar* session, const SChar* scopeSuffix, const ViewerPalette& p);

    f32 ClampZoom(f32 zoom);
    f32 StepZoom(f32 current, i32 dir);
    void ResetPan(ViewerState* state);
    void FitCanvas(ViewerState* state);
    void ApplyZoomAt(ViewerState* state, f32 targetScale, f32 anchorOffsetX, f32 anchorOffsetY);
    void BuildCanvas(const ViewerPalette& p);

    void BuildActivitySidebar(const ViewerPalette& p);
}
