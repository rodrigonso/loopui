#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Runtime::EventQueue
{
    struct Queue;
}

// The native window a window host draws into. One window per process.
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
        // Where the window posts its input and lifecycle events.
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
    // Creates the window, starts renderThreadMain(user) on a thread of its own, and pumps the
    // window's messages until Destroy.
    int Run(const LaunchConfig& config, void (*renderThreadMain)(void* user), void* user);

    // Invalid when the app runs without a window, under the headless and offscreen hosts.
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
    // The user has asked the platform for less motion.
    bool IsReducedMotion();
    AppBarMetrics GetAppBarMetrics();

    // Matches the window's chrome to the app's theme.
    void RefreshAppearance(bool isDarkTheme);

    // Replaces the regions, in logical pixels, that drag the window by its app bar.
    void SetAppBarDragAreas(const Rect32* areas, u32 count);

    void SetCursor(Cursor cursor);
    Cursor GetCursor();
}
