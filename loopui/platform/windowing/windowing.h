#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/event_queue/event_queue.h"

struct SArena;

namespace Windowing
{
    struct Handle
    {
        void* Value = nullptr;

        bool IsValid() const { return Value != nullptr; }
        bool operator==(const Handle& other) const { return Value == other.Value; }
        bool operator!=(const Handle& other) const { return Value != other.Value; }
    };

    enum class Cursor : u8
    {
        Arrow = 0,
        IBeam,
        Hand,
        SizeNS,
        SizeWE,
        SizeNWSE,
        SizeNESW,
        SizeAll,
        Wait,
        NotAllowed,
        Count,
    };

    struct LaunchConfig
    {
        const SChar* AppName = nullptr;
        EventQueue::Queue* Events = nullptr;
        void (*OnShutdownRequested)(void* user) = nullptr;
        void (*OnRedrawRequested)(void* user) = nullptr;
        void (*OnTextRenderingChanged)(void* user) = nullptr;
        void* User = nullptr;
    };

    struct AppBarMetrics
    {
        u16 LeadingControlInset = 0;
        u16 TrailingControlInset = 0;
        u16 MinimumHeight = 0;
        bool ControlsAreNative = false;
    };

    void Initialize(SArena* permanentArena);
    int Run(const LaunchConfig& config, void (*renderThreadMain)(void* user), void* user);

    Handle GetMainWindow();
    Size32 GetClientSize(u32* outGeneration = nullptr);
    f32 GetScaleFactor();
    void NotifyFramePresented(u32 generation);

    void ShowAndFocus(Handle window);
    void Minimize(Handle window);
    void ToggleMaximize(Handle window, bool isCurrentlyMaximized);
    bool IsMaximized(Handle window);
    void Close(Handle window);
    void Destroy(Handle window);

    bool IsSystemThemeDark();
    bool IsReducedMotion();
    AppBarMetrics GetAppBarMetrics();

    void RefreshAppearance(bool isDarkTheme);

    void SetAppBarDragAreas(const Rect32* areas, u32 count);

    void SetCursor(Cursor cursor);
    Cursor GetCursor();
    void SetDropAccepted(u32 acceptedKinds, u32 eventsRead);
}
