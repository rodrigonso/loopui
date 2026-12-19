#pragma once
#include "loopui/core/compiler.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/core/utils.h"
#include "loopui/platform/windowing/windowing.h"
#include "loopui/platform/input/sink_internal.h"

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
        Input::Sink Events = {};
        void (*OnShutdownRequested)(void* user) = nullptr;
        // Win32-only: macOS has no ClearType setting-change message.
        void (*OnTextRenderingChanged)(void* user) = nullptr;
        void* User = nullptr;
    };

#if S_PLATFORM_MACOS
    bool DisableAppActivation();
#else
    constexpr bool DisableAppActivation() { return true; }
#endif
    void Initialize(SArena* permanentArena);
    int Run(const LaunchConfig& config, void (*renderThreadMain)(void* user), void* user);

    struct Appearance
    {
        bool Dark = true;
        Windowing::Backdrop Backdrop = Windowing::Backdrop::Solid;

        bool operator==(const Appearance&) const = default;
    };

    enum class BackdropTransition : u8 { None, Reveal, Remove };

    struct BackdropState
    {
        Backdrop Requested = Backdrop::Solid;
        Backdrop Native = Backdrop::Solid;
        BackdropTransition Transition = BackdropTransition::None;

        // An opaque frame covers the handoff in either direction.
        Backdrop ForFrame() const { return Transition == BackdropTransition::None ? Native : Backdrop::Solid; }

        // Only a reveal needs the plain theme background instead of the requested tint or fallback.
        Backdrop PresetForFrame() const { return Transition == BackdropTransition::Reveal ? Backdrop::Solid : Requested; }

        bool operator==(const BackdropState&) const = default;
    };

    struct FrameToken
    {
        u32 Resize = 0;
        u32 Backdrop = 0; // Nonzero only for an opaque handoff frame.
    };

    struct FrameMetrics
    {
        Size32 ClientSize = {};
        FrameToken Token = {};
        f32 Scale = 1;
        AppBarMetrics AppBar = {};
        BackdropState Backdrop = {};
    };

    Handle GetMainWindow();
    FrameMetrics GetFrameMetrics();
    void NotifyFrameSubmitted(FrameToken token);

    void ShowAndFocus(Handle window);
    void Minimize(Handle window);
    void ToggleMaximize(Handle window, bool isCurrentlyMaximized);
    bool IsMaximized(Handle window);
    void Close(Handle window);

    bool IsSystemThemeDark();
    bool IsReducedMotion();

    // The window thread publishes the result in FrameMetrics after applying native policy.
    void SetAppearance(Appearance appearance);

    // PlatformControlsInset sentinel for the platform default.
    inline constexpr u32 DefaultControlInset = UINT32_MAX;

    struct AppBarLayout
    {
        static constexpr u32 MaxAreas = 16;

        // Logical pixels. The drag areas are valid until the next frame.
        const Rect32* DragAreas = nullptr;
        u32 DragAreaCount = 0;
        u32 PlatformControlsHeight = 0;
        Opt<u16> PlatformControlsInset = {};
    };

    void SetAppBarLayout(const AppBarLayout& layout);

    void SetCursor(Cursor cursor);
    void SetDropAccepted(u32 acceptedKinds, u32 eventsRead);
}

namespace Windowing::Internal
{
    bool BackdropsAllowed();

    constexpr i32 c_pointerOutside = -32768;

    struct PointerTracker
    {
        Point32 Last = {};
        bool Valid = false;

        void Invalidate() { Valid = false; }

        bool PostMove(Input::Sink events, Point32 point, bool wake = true)
        {
            if (Valid && Last.X == point.X && Last.Y == point.Y) return false;
            Last = point;
            Valid = events.PointerMove(point.X, point.Y, wake);
            return Valid;
        }

        bool PostLeave(Input::Sink events, bool captured)
        {
            return !captured && PostMove(events, { c_pointerOutside, c_pointerOutside });
        }

        void PostButton(Input::Sink events, Point32 point, Input::PointerButton button, bool down, u16 modifiers)
        {
            PostMove(events, point, false);
            events.PointerButton(button, down, modifiers);
        }
    };

    enum class ResizeSync : u8 { None, Stale, Matching };

    struct WindowState
    {
        LaunchConfig Launch = {};
        PointerTracker Pointer = {};
        u32 CurrentCursor = (u32)Cursor::Arrow;
        SLock MetricsLock = {};
        FrameMetrics Metrics = {};
        u32 PresentedGeneration = 0;
        SEvent ResizeReady = {};
        bool WaitingForResize = false;
        bool RenderThreadActive = false;

        bool ChangeCursor(Cursor cursor)
        {
            if (cursor >= Cursor::Count) cursor = Cursor::Arrow;
            return SAtomicExchange(&CurrentCursor, (u32)cursor) != (u32)cursor;
        }

        Cursor GetCursor() const { return (Cursor)SAtomicLoad(&CurrentCursor); }

        void SetDragAreas(const AppBarLayout& layout)
        {
            SLockAcquire(&DragLock);
            DragCount = LoopUI::Min(layout.DragAreaCount, AppBarLayout::MaxAreas);
            for (u32 i = 0; i < DragCount; ++i) DragAreas[i] = layout.DragAreas[i];
            SLockRelease(&DragLock);
        }

        bool IsDragPoint(Point32 point)
        {
            SLockAcquire(&DragLock);
            bool found = false;
            for (u32 i = 0; i < DragCount && !found; ++i) found = PointInRect(point, DragAreas[i]);
            SLockRelease(&DragLock);
            return found;
        }

        FrameMetrics ReadMetrics()
        {
            SLockAcquire(&MetricsLock);
            const FrameMetrics snapshot = Metrics;
            SLockRelease(&MetricsLock);
            return snapshot;
        }

        // Arm under MetricsLock while publishing the new size, before waking the renderer.
        bool BeginResizeWaitLocked()
        {
            if (!RenderThreadActive || (i32)(PresentedGeneration - Metrics.Token.Resize) >= 0) return false;
            ResizeReady = {};
            WaitingForResize = true;
            return true;
        }

        ResizeSync CheckResizeLocked(FrameToken token, Size32 size) const
        {
            if (!WaitingForResize) return ResizeSync::None;
            return token.Resize == Metrics.Token.Resize && size.Width == Metrics.ClientSize.Width && size.Height == Metrics.ClientSize.Height
                ? ResizeSync::Matching : ResizeSync::Stale;
        }

        void WaitForResize()
        {
            constexpr u32 c_timeoutMs = 50;
            if (SEventWaitFor(&ResizeReady, c_timeoutMs)) return;
            SLockAcquire(&MetricsLock);
            WaitingForResize = false;
            SLockRelease(&MetricsLock);
        }

        void SignalResizeLocked()
        {
            if (!WaitingForResize) return;
            WaitingForResize = false;
            SEventSignal(&ResizeReady);
        }

        void SetRenderThreadActive(bool active)
        {
            SLockAcquire(&MetricsLock);
            RenderThreadActive = active;
            if (!active) SignalResizeLocked();
            SLockRelease(&MetricsLock);
        }

        void MarkResizePresented(u32 generation)
        {
            SLockAcquire(&MetricsLock);
            if ((i32)(generation - PresentedGeneration) > 0) PresentedGeneration = generation;
            if ((i32)(PresentedGeneration - Metrics.Token.Resize) >= 0) SignalResizeLocked();
            SLockRelease(&MetricsLock);
        }

        // Only the window thread changes native materials. Never hold MetricsLock across native calls.
        void RequestBackdrop(Backdrop requested, auto apply, bool restore = false)
        {
            const bool allowed = requested == Backdrop::Solid || BackdropsAllowed();
            UpdateBackdrop(requested, allowed, apply, restore);
        }

        void UpdateBackdrop(Backdrop requested, bool allowed, auto apply, bool restore = false)
        {
            const auto current = Metrics.Backdrop;
            BackdropState next = { requested, current.Native };
            bool useMaterial = allowed && requested != Backdrop::Solid;
            if (useMaterial && (restore || requested != current.Native)) useMaterial = apply(requested);
            if (useMaterial)
            {
                next.Native = requested;
                if (restore || current.ForFrame() == Backdrop::Solid) next.Transition = BackdropTransition::Reveal;
            }
            else if (current.Native != Backdrop::Solid)
            {
                next.Transition = BackdropTransition::Remove;
            }
            if (next != current || (restore && Metrics.Token.Backdrop)) PublishBackdrop(next);
        }

        void CompleteBackdrop(u32 token, auto apply)
        {
            if (!token || token != Metrics.Token.Backdrop) return;
            auto next = Metrics.Backdrop;
            if (next.Transition == BackdropTransition::Remove)
            {
                if (!apply(Backdrop::Solid)) return RetryBackdrop(token);
                next.Native = Backdrop::Solid;
            }
            next.Transition = BackdropTransition::None;
            PublishBackdrop(next);
        }

        // A dropped frame gets one automatic retry. Persistent failures must not keep an idle window rendering.
        void RetryBackdrop(u32 token)
        {
            SLockAcquire(&MetricsLock);
            const bool retry = token && token == Metrics.Token.Backdrop && !RetriedBackdrop;
            if (retry) RetriedBackdrop = true;
            SLockRelease(&MetricsLock);
            if (retry) Launch.Events.Target.Wake();
        }

    private:
        SLock DragLock = {};
        Rect32 DragAreas[AppBarLayout::MaxAreas] = {};
        u32 DragCount = 0;
        u32 NextBackdropToken = 1;
        bool RetriedBackdrop = false;

        void PublishBackdrop(BackdropState next)
        {
            SLockAcquire(&MetricsLock);
            Metrics.Backdrop = next;
            Metrics.Token.Backdrop = next.Transition == BackdropTransition::None ? 0 : NextBackdropToken++;
            if (!NextBackdropToken) NextBackdropToken = 1;
            RetriedBackdrop = false;
            SLockRelease(&MetricsLock);
            Launch.Events.Target.Wake();
        }
    };
}
