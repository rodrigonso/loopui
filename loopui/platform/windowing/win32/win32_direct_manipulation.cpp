#include "loopui/pch_platform.h"

#include <directmanipulation.h>

#include "loopui/platform/input/input.h"
#include "loopui/platform/input/win32/win32_input_internal.h"
#include "loopui/platform/windowing/windowing.h"
#include "loopui/platform/windowing/win32/win32_windowing_internal.h"
#include "loopui/runtime/event_queue.h"

namespace
{
    enum class GestureMode : u8
    {
        None = 0,
        Panning,
        Inertia,
        Pinching,
    };

    constexpr f32 c_scaleEpsilon = 1e-4f;
    constexpr f32 c_panEpsilon = 0.01f;
    constexpr LONG c_fallbackExtent = 1000;

    RECT NormalizedBounds(u32 width, u32 height)
    {
        return { 0, 0, width > 0 ? (LONG)width : c_fallbackExtent, height > 0 ? (LONG)height : c_fallbackExtent };
    }

    struct DirectManipulationState final : IDirectManipulationViewportEventHandler, IDirectManipulationInteractionEventHandler
    {
        HWND Window = nullptr;
        Runtime::EventQueue::Queue* Events = nullptr;
        IDirectManipulationManager* Manager = nullptr;
        IDirectManipulationUpdateManager* UpdateManager = nullptr;
        IDirectManipulationViewport* Viewport = nullptr;
        DWORD Cookie = 0;

        u32 UpdateMsg = 0;
        uintptr_t TimerId = 0;
        u32 PollingActive = 0;
        u32 UpdateQueued = 0;
        bool TimerRunning = false;
        bool InteractionActive = false;
        bool DuringSynthesizedReset = false;

        RECT Bounds = { 0, 0, c_fallbackExtent, c_fallbackExtent };
        GestureMode Mode = GestureMode::None;
        bool SentStart = false;
        f32 LastScale = 1.0f;
        f32 LastX = 0.0f;
        f32 LastY = 0.0f;
        Point32 LastCursor = { INT32_MIN, INT32_MIN };

        void ResetTransform()
        {
            LastScale = 1.0f;
            LastX = 0.0f;
            LastY = 0.0f;
        }

        void QueueUpdate(HWND targetWindow = nullptr)
        {
            HWND target = targetWindow ? targetWindow : Window;
            if (target && UpdateMsg && SAtomicCompareExchange(&UpdateQueued, 0, 1)) ::PostMessageW(target, UpdateMsg, 0, 0);
        }

        void SetPolling(bool active)
        {
            SAtomicStore(&PollingActive, active ? 1u : 0u);
            if (!Window) return;
            if (active)
            {
                if (!TimerRunning && TimerId)
                {
                    ::SetTimer(Window, TimerId, USER_TIMER_MINIMUM, nullptr);
                    TimerRunning = true;
                }
                QueueUpdate();
            }
            else if (TimerRunning)
            {
                ::KillTimer(Window, TimerId);
                TimerRunning = false;
            }
        }

        void SyncCursorPosition()
        {
            POINT cursor = {};
            if (!Window || !Events || !::GetCursorPos(&cursor)) return;
            ::ScreenToClient(Window, &cursor);
            if (cursor.x != LastCursor.X || cursor.y != LastCursor.Y)
            {
                LastCursor = { (i32)cursor.x, (i32)cursor.y };
                Runtime::EventQueue::PostPointerMove(Events, LastCursor.X, LastCursor.Y);
            }
        }

        void EndCurrentGesture(bool cancelled)
        {
            if (SentStart && Events)
            {
                const Input::GesturePhase phase = cancelled ? Input::GesturePhase::Cancelled : Input::GesturePhase::Ended;
                const u16 modifiers = Input::Internal::QueryNativeModifiers();
                if (Mode == GestureMode::Pinching) Runtime::EventQueue::PostMagnify(Events, { 0.0f, phase }, modifiers);
                else if (Mode != GestureMode::None) Runtime::EventQueue::PostScroll(Events, { 0.0f, 0.0f, Input::ScrollUnit::Pixel, phase }, modifiers);
            }
            Mode = GestureMode::None;
            SentStart = false;
        }

        void ResetViewportTransform(IDirectManipulationViewport* viewport)
        {
            if (!viewport) return;
            if (fabsf(LastScale - 1.0f) >= c_scaleEpsilon || fabsf(LastX) >= 1e-4f || fabsf(LastY) >= 1e-4f)
            {
                const f32 width = (f32)(Bounds.right > Bounds.left ? Bounds.right - Bounds.left : c_fallbackExtent);
                const f32 height = (f32)(Bounds.bottom > Bounds.top ? Bounds.bottom - Bounds.top : c_fallbackExtent);
                DuringSynthesizedReset = true;
                const HRESULT hr = viewport->ZoomToRect(0.0f, 0.0f, width, height, FALSE);
                DIRECTMANIPULATION_STATUS statusAfter = DIRECTMANIPULATION_READY;
                if (FAILED(hr) || FAILED(viewport->GetStatus(&statusAfter))
                    || statusAfter == DIRECTMANIPULATION_READY || statusAfter == DIRECTMANIPULATION_ENABLED)
                {
                    DuringSynthesizedReset = false;
                }
            }
            ResetTransform();
        }

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override
        {
            if (!object) return E_POINTER;
            if (iid == __uuidof(IUnknown) || iid == __uuidof(IDirectManipulationViewportEventHandler))
            {
                *object = static_cast<IDirectManipulationViewportEventHandler*>(this);
                return S_OK;
            }
            if (iid == __uuidof(IDirectManipulationInteractionEventHandler))
            {
                *object = static_cast<IDirectManipulationInteractionEventHandler*>(this);
                return S_OK;
            }
            *object = nullptr;
            return E_NOINTERFACE;
        }

        ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
        ULONG STDMETHODCALLTYPE Release() override { return 1; }

        HRESULT STDMETHODCALLTYPE OnViewportStatusChanged(
            IDirectManipulationViewport* viewport, DIRECTMANIPULATION_STATUS current, DIRECTMANIPULATION_STATUS previous) override
        {
            if (DuringSynthesizedReset)
            {
                if (current == DIRECTMANIPULATION_READY || current == DIRECTMANIPULATION_ENABLED) DuringSynthesizedReset = false;
                return S_OK;
            }
            if (current == previous) return S_OK;

            if (current == DIRECTMANIPULATION_INERTIA)
            {
                SetPolling(true);
                if (previous == DIRECTMANIPULATION_RUNNING && Mode == GestureMode::Panning) Mode = GestureMode::Inertia;
            }
            else if (current == DIRECTMANIPULATION_RUNNING)
            {
                SetPolling(true);
                if (previous == DIRECTMANIPULATION_INERTIA) EndCurrentGesture(false);
            }
            else if (current == DIRECTMANIPULATION_READY || current == DIRECTMANIPULATION_ENABLED
                     || current == DIRECTMANIPULATION_SUSPENDED || current == DIRECTMANIPULATION_DISABLED)
            {
                EndCurrentGesture(current == DIRECTMANIPULATION_SUSPENDED || current == DIRECTMANIPULATION_DISABLED);
                ResetViewportTransform(viewport);
                if (!InteractionActive) SetPolling(false);
            }
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE OnViewportUpdated(IDirectManipulationViewport*) override { return S_OK; }

        HRESULT STDMETHODCALLTYPE OnContentUpdated(IDirectManipulationViewport*, IDirectManipulationContent* content) override
        {
            float transform[6] = {};
            if (!Window || !Events || !content || DuringSynthesizedReset || FAILED(content->GetContentTransform(transform, 6))) return S_OK;

            const f32 scale = transform[0], x = transform[4], y = transform[5];
            if (fabsf(scale - LastScale) < 1e-5f && fabsf(x - LastX) < 1e-4f && fabsf(y - LastY) < 1e-4f) return S_OK;

            if (fabsf(scale - 1.0f) < c_scaleEpsilon)
            {
                if (Mode == GestureMode::None) Mode = GestureMode::Panning;
            }
            else if (Mode != GestureMode::Pinching)
            {
                // A pinch gesture may begin with minor pan jitter before scale moves away from 1.0.
                EndCurrentGesture(false);
                Mode = GestureMode::Pinching;
            }

            if (Mode == GestureMode::Pinching)
            {
                const f32 baseScale = LastScale > c_scaleEpsilon ? LastScale : 1.0f;
                const f32 magnifyDelta = scale / baseScale - 1.0f;
                if (fabsf(magnifyDelta) < c_scaleEpsilon) return S_OK;

                SyncCursorPosition();
                const Input::GesturePhase phase = SentStart ? Input::GesturePhase::Changed : Input::GesturePhase::Began;
                SentStart = true;
                Runtime::EventQueue::PostMagnify(Events, { magnifyDelta, phase }, Input::Internal::QueryNativeModifiers());
            }
            else
            {
                const f32 dpiScale = Windowing::GetScaleFactor();
                const f32 invScale = dpiScale > 0.0f ? 1.0f / dpiScale : 1.0f;
                const f32 dx = (LastX - x) * invScale, dy = (LastY - y) * invScale;
                if (fabsf(dx) < c_panEpsilon && fabsf(dy) < c_panEpsilon) return S_OK;

                SyncCursorPosition();
                const Input::GesturePhase phase = Mode == GestureMode::Inertia ? Input::GesturePhase::Momentum
                                                : !SentStart                   ? Input::GesturePhase::Began
                                                                               : Input::GesturePhase::Changed;
                if (Mode != GestureMode::Inertia) SentStart = true;
                Runtime::EventQueue::PostScroll(Events, { dx, dy, Input::ScrollUnit::Pixel, phase }, Input::Internal::QueryNativeModifiers());
            }

            LastScale = scale;
            LastX = x;
            LastY = y;
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE OnInteraction(IDirectManipulationViewport2*, DIRECTMANIPULATION_INTERACTION_TYPE interaction) override
        {
            if (interaction == DIRECTMANIPULATION_INTERACTION_BEGIN)
            {
                InteractionActive = true;
                SetPolling(true);
            }
            else if (interaction == DIRECTMANIPULATION_INTERACTION_END)
            {
                InteractionActive = false;
                if (Mode == GestureMode::None) SetPolling(false);
            }
            return S_OK;
        }
    };

    DirectManipulationState g_dm = {};
}

bool Windowing::Internal::InitializeDirectManipulation(
    void* window, Runtime::EventQueue::Queue* events, u32 updateMsg, uintptr_t timerId)
{
    HWND hwnd = (HWND)window;
    if (!hwnd || !events) return false;
    if (g_dm.Viewport) return true;

    g_dm.Window = hwnd;
    g_dm.Events = events;
    g_dm.UpdateMsg = updateMsg;
    g_dm.TimerId = timerId;
    g_dm.LastCursor = { INT32_MIN, INT32_MIN };

    RECT client = {};
    ::GetClientRect(hwnd, &client);
    g_dm.Bounds = NormalizedBounds((u32)(client.right - client.left), (u32)(client.bottom - client.top));

    // Explicitly omit RAILS_X / RAILS_Y so Windows Precision Touchpads pan freely in 2D.
    constexpr DIRECTMANIPULATION_CONFIGURATION c_config = DIRECTMANIPULATION_CONFIGURATION_INTERACTION
                                                        | DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_X
                                                        | DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_Y
                                                        | DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_INERTIA
                                                        | DIRECTMANIPULATION_CONFIGURATION_SCALING;

    HRESULT hr = ::CoCreateInstance(CLSID_DirectManipulationManager, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_dm.Manager));
    if (SUCCEEDED(hr) && g_dm.Manager) hr = g_dm.Manager->GetUpdateManager(IID_PPV_ARGS(&g_dm.UpdateManager));
    if (SUCCEEDED(hr) && g_dm.UpdateManager) hr = g_dm.Manager->CreateViewport(nullptr, hwnd, IID_PPV_ARGS(&g_dm.Viewport));
    if (SUCCEEDED(hr) && g_dm.Viewport) hr = g_dm.Viewport->ActivateConfiguration(c_config);
    if (SUCCEEDED(hr)) hr = g_dm.Viewport->SetViewportOptions(DIRECTMANIPULATION_VIEWPORT_OPTIONS_MANUALUPDATE);
    if (SUCCEEDED(hr)) hr = g_dm.Viewport->AddEventHandler(hwnd, static_cast<IDirectManipulationViewportEventHandler*>(&g_dm), &g_dm.Cookie);
    if (SUCCEEDED(hr)) hr = g_dm.Viewport->SetViewportRect(&g_dm.Bounds);
    if (SUCCEEDED(hr)) hr = g_dm.Manager->Activate(hwnd);
    if (SUCCEEDED(hr)) hr = g_dm.Viewport->Enable();
    if (SUCCEEDED(hr)) hr = g_dm.UpdateManager->Update(nullptr);

    if (FAILED(hr) || !g_dm.Viewport)
    {
        ShutdownDirectManipulation(window);
        return false;
    }
    return true;
}

void Windowing::Internal::ShutdownDirectManipulation(void* window)
{
    HWND hwnd = (HWND)window;
    g_dm.SetPolling(false);
    g_dm.InteractionActive = false;
    g_dm.DuringSynthesizedReset = false;
    g_dm.Mode = GestureMode::None;
    g_dm.SentStart = false;
    g_dm.ResetTransform();

    if (g_dm.Viewport)
    {
        g_dm.Viewport->Stop();
        g_dm.Viewport->Disable();
        if (g_dm.Cookie)
        {
            g_dm.Viewport->RemoveEventHandler(g_dm.Cookie);
            g_dm.Cookie = 0;
        }
        g_dm.Viewport->Abandon();
        S_RELEASE_AND_NULL(g_dm.Viewport);
    }
    if (g_dm.Manager && hwnd) g_dm.Manager->Deactivate(hwnd);
    S_RELEASE_AND_NULL(g_dm.Manager);
    S_RELEASE_AND_NULL(g_dm.UpdateManager);

    g_dm.Window = nullptr;
    g_dm.Events = nullptr;
    SAtomicStore(&g_dm.UpdateQueued, 0);
}

void Windowing::Internal::ResizeDirectManipulation(u32 width, u32 height)
{
    g_dm.Bounds = NormalizedBounds(width, height);
    if (g_dm.Viewport) g_dm.Viewport->SetViewportRect(&g_dm.Bounds);
}

bool Windowing::Internal::HandleDirectManipulationHitTest(void* window, u32 pointerId)
{
    POINTER_INPUT_TYPE pointerType = PT_POINTER;
    if (!g_dm.Viewport || !window || !::GetPointerType(pointerId, &pointerType) || pointerType != PT_TOUCHPAD) return false;

    g_dm.LastCursor = { INT32_MIN, INT32_MIN };
    g_dm.SyncCursorPosition();
    if (FAILED(g_dm.Viewport->SetContact(pointerId))) return false;
    g_dm.SetPolling(true);
    return true;
}

void Windowing::Internal::UpdateDirectManipulation()
{
    SAtomicStore(&g_dm.UpdateQueued, 0);
    if (g_dm.UpdateManager) g_dm.UpdateManager->Update(nullptr);
}

void Windowing::Internal::StopDirectManipulation()
{
    if (!g_dm.Viewport) return;
    g_dm.Viewport->Stop();
    g_dm.EndCurrentGesture(true);
    g_dm.InteractionActive = false;
    g_dm.SetPolling(false);
}

void Windowing::Internal::NotifyDirectManipulationFramePresented(void* window)
{
    if (window && SAtomicLoad(&g_dm.PollingActive) != 0) g_dm.QueueUpdate((HWND)window);
}
