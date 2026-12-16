#pragma once
#include "loopui/platform/windowing/windowing.h"
#include "loopui/platform/event_queue/event_queue_internal.h"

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

    // Intrusive work item. Storage must survive until Run; posted only by the frame thread.
    struct NativeWork
    {
        void (*Run)(void*) = nullptr;
        void* Data = nullptr;
        NativeWork* Next = nullptr;
    };

    bool Post(Handle window, NativeWork* work);

    struct LaunchConfig
    {
        const SChar* AppName = nullptr;
        const SChar* AppIconResource = nullptr;
        const u8* AppIconPng = nullptr;
        u32 AppIconPngSize = 0;
        EventQueue::Queue* Events = nullptr;
        void (*OnShutdownRequested)(void* user) = nullptr;
        // Win32-only: macOS has no ClearType setting-change message.
        void (*OnTextRenderingChanged)(void* user) = nullptr;
        void* User = nullptr;
    };

    void Initialize(SArena* permanentArena);
    int Run(const LaunchConfig& config, void (*renderThreadMain)(void* user), void* user);

    enum class Backdrop : u8 { Solid, Mica, MicaAlt, Acrylic };

    struct Appearance
    {
        bool Dark = true;
        Windowing::Backdrop Backdrop = Windowing::Backdrop::Solid;
    };

    struct BackdropState
    {
        Backdrop Requested = Backdrop::Solid;
        Backdrop Effective = Backdrop::Solid;

        bool operator==(const BackdropState&) const = default;
    };

    struct FrameMetrics
    {
        Size32 ClientSize = {};
        u32 Generation = 0;
        f32 Scale = 1;
        AppBarMetrics AppBar = {};
        BackdropState Backdrop = {};
    };

    Handle GetMainWindow();
    FrameMetrics GetFrameMetrics();
    void NotifyFramePresented(u32 generation);

    void ShowAndFocus(Handle window);
    void Minimize(Handle window);
    void ToggleMaximize(Handle window, bool isCurrentlyMaximized);
    bool IsMaximized(Handle window);
    void Close(Handle window);
    void Destroy(Handle window);

    bool IsSystemThemeDark();
    bool IsReducedMotion();

    // The window thread publishes the result in FrameMetrics after applying native policy.
    void SetAppearance(Appearance appearance);

    void SetAppBarDragAreas(const Rect32* areas, u32 count);

    void SetCursor(Cursor cursor);
    Cursor GetCursor();
    void SetDropAccepted(u32 acceptedKinds, u32 eventsRead);
}
