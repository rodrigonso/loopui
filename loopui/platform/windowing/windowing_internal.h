#pragma once
#include "loopui/core/types/synchronization.h"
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

namespace Windowing::Internal
{
    bool BackdropsAllowed();

    struct WindowState
    {
        LaunchConfig Launch = {};
        SLock MetricsLock = {};
        FrameMetrics Metrics = {};
        u32 PresentedGeneration = 0;
        u32 WaitingGeneration = 0;
        bool WaitingForResize = false;
        bool RenderThreadActive = false;

        FrameMetrics ReadMetrics()
        {
            SLockAcquire(&MetricsLock);
            const FrameMetrics snapshot = Metrics;
            SLockRelease(&MetricsLock);
            return snapshot;
        }

        bool MarkResizePresented(u32 generation)
        {
            SLockAcquire(&MetricsLock);
            if ((i32)(generation - PresentedGeneration) > 0) PresentedGeneration = generation;
            const bool ready = WaitingForResize && (i32)(PresentedGeneration - WaitingGeneration) >= 0;
            if (ready) WaitingForResize = false;
            SLockRelease(&MetricsLock);
            return ready;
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
            if (retry) EventQueue::Wake(Launch.Events);
        }

    private:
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
            EventQueue::Wake(Launch.Events);
        }
    };
}
