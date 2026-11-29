#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Runtime::EventQueue
{
    struct Queue;
}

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
        Runtime::EventQueue::Queue* Events = nullptr;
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
    Size32 GetClientSize();
    f32 GetScaleFactor();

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

    // Any thread. The DropKind mask the element under a drag from another app accepts (0 when
    // refused), as the UI found in its last frame, having read eventsRead of the drop events the
    // window posted: the window shows the OS's drop feedback from it, reads only those kinds on
    // drop, and waits a moment for the answer for where the drag is now.
    void SetDropAccepted(u32 acceptedKinds, u32 eventsRead);
}
