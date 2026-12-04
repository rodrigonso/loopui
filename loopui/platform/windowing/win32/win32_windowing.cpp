#include "loopui/pch_platform.h"

#include <windowsx.h>
#include <imm.h>
#include <dwmapi.h>
#include <dcomp.h>

// windowsx.h defines IsMaximized/IsMinimized as macros aliasing IsZoomed/IsIconic,
// which collides with Windowing::IsMaximized.
#undef IsMaximized
#undef IsMinimized
#undef IsRestored

#include "loopui/platform/input/input.h"
#include "loopui/platform/input/win32/win32_input_internal.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/runtime/runtime.h"
#include "loopui/platform/windowing/windowing.h"
#include "loopui/platform/windowing/win32/win32_windowing_internal.h"

namespace
{
    constexpr u32 c_maxAppBarDragAreas = 16;
    constexpr u32 c_maxPressedNativeKeys = 64;
    constexpr u32 c_maxTouchContacts = 8;
    constexpr f32 c_minPinchDistance = 16.0f;
    constexpr ULONG_PTR c_touchSignatureMask = 0xFFFFFF00u;
    constexpr ULONG_PTR c_touchSignature = 0xFF515700u;
    constexpr const wchar_t* c_appIconResourceName = L"LOOPUI_APP_ICON";
    constexpr UINT c_msgDestroyWindow = WM_APP;
    constexpr UINT c_msgRefreshAppearance = WM_APP + 1;
    constexpr UINT c_msgShowAndFocus = WM_APP + 2;
    constexpr UINT c_msgPostShowInit = WM_APP + 3;
    constexpr UINT c_msgUpdateDirectManipulation = WM_APP + 4;
    constexpr uintptr_t c_directManipulationTimerId = 1;

    struct RegionRegistry
    {
        SLock Lock = {};
        Rect32 Regions[c_maxAppBarDragAreas] = {};
        u32 Count = 0;
    };

    struct PressedNativeKey
    {
        Input::Internal::NativeKey Native = {};
        Input::Key Logical = {};
        bool Occupied = false;
    };

    struct TouchContact
    {
        u32 Id = 0;
        i32 X = 0;
        i32 Y = 0;
    };

    struct State
    {
        Windowing::Handle MainWindow = {};
        SLock MetricsLock = {};
        Size32 ClientSize = {};
        u32 MetricsGeneration = 0;
        u32 PresentedGeneration = 0;
        u32 WaitingGeneration = 0;
        bool WaitingForResize = false;
        bool WasMinimized = false;
        bool RenderThreadActive = false;
        bool OleInitialized = false;
        bool PostShowInitialized = false;
        HANDLE ResizePresentedEvent = nullptr;
        HMONITOR LastMonitor = nullptr;
        u32 DPI = 96;
        u32 CurrentCursor = 0;
        RegionRegistry AppBarDragAreas = {};
        u32 IsDarkTheme = 1;
        SChar PendingHighSurrogate = 0;
        PressedNativeKey PressedKeys[c_maxPressedNativeKeys] = {};
        bool HasInputFocus = true;
        // Set while this window releases its own mouse capture, so WM_CAPTURECHANGED can tell that
        // from capture being taken away mid-press.
        bool ReleasingCapture = false;
        // Written by the window thread on a settings change, read by the render thread.
        u32 SystemThemeDark = 1;
        u32 ReducedMotion = 0;
        TouchContact TouchContacts[c_maxTouchContacts] = {};
        u32 TouchContactCount = 0;
        bool TouchPinchActive = false;
        bool TouchHadMulti = false;
        bool TouchSentMagnify = false;
        bool TouchSentPan = false;
        f32 TouchPinchLastDist = 0.0f;
        f32 TouchPinchLastMidX = 0.0f;
        f32 TouchPinchLastMidY = 0.0f;
        Windowing::LaunchConfig Launch = {};
        void (*RenderThreadMain)(void* user) = nullptr;
        void* RenderThreadUser = nullptr;
    };

    State* g_state = nullptr;
    // Far enough outside that scaling to logical pixels can't bring it back onto the window.
    constexpr i32 c_pointerOutside = -32768;
    constexpr u32 c_resizeSyncTimeoutMs = 50;
    HWND CreateMainWindow();
    LRESULT CALLBACK MainWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

    HCURSOR g_Cursors[(u8)Windowing::Cursor::Count] = {};

    Runtime::EventQueue::Queue* Events() { return g_state->Launch.Events; }

    void RequestFrame() { Runtime::EventQueue::Wake(Events()); }

    void SetRenderThreadActive(bool active)
    {
        SLockAcquire(&g_state->MetricsLock);
        g_state->RenderThreadActive = active;
        const bool shouldSignal = !active && g_state->WaitingForResize;
        SLockRelease(&g_state->MetricsLock);

        if (shouldSignal && g_state->ResizePresentedEvent) ::SetEvent(g_state->ResizePresentedEvent);
    }

    void WaitForPresentedGeneration(u32 targetGeneration)
    {
        if (!g_state->ResizePresentedEvent) return;

        const u64 deadlineMs = ::GetTickCount64() + c_resizeSyncTimeoutMs;
        for (;;)
        {
            SLockAcquire(&g_state->MetricsLock);
            const u64 nowMs = ::GetTickCount64();
            if (!g_state->RenderThreadActive || g_state->PresentedGeneration == 0
                || (i32)(g_state->PresentedGeneration - targetGeneration) >= 0 || nowMs >= deadlineMs)
            {
                g_state->WaitingForResize = false;
                SLockRelease(&g_state->MetricsLock);
                return;
            }
            g_state->WaitingForResize = true;
            g_state->WaitingGeneration = targetGeneration;
            ::ResetEvent(g_state->ResizePresentedEvent);
            SLockRelease(&g_state->MetricsLock);

            ::WaitForSingleObject(g_state->ResizePresentedEvent, (DWORD)(deadlineMs - nowMs));
        }
    }

    void CloseResizeEvent()
    {
        if (!g_state->ResizePresentedEvent) return;
        ::CloseHandle(g_state->ResizePresentedEvent);
        g_state->ResizePresentedEvent = nullptr;
    }

    void RequestShutdown(void*) { Runtime::RequestShutdown(); }

    void TextRenderingChanged(void*)
    {
        Renderer::InvalidateTextRenderingParameters();
        Runtime::RequestNextFrame(Runtime::FrameReason::Window);
    }

    bool ReadSystemThemeDark()
    {
        DWORD value = 0;
        DWORD size = sizeof(value);
        LSTATUS status = RegGetValueW(HKEY_CURRENT_USER, ToWide(S("Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize")),
            ToWide(S("AppsUseLightTheme")), RRF_RT_REG_DWORD, nullptr, &value, &size);
        if (status != ERROR_SUCCESS) return true;
        return value == 0;
    }

    bool ReadReducedMotion()
    {
        BOOL animate = TRUE;
        if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0)) return false;
        return !animate;
    }

    void RegistrySet(RegionRegistry* registry, const Rect32* areas, u32 count)
    {
        const u32 clamped = areas ? min(count, c_maxAppBarDragAreas) : 0;
        SLockAcquire(&registry->Lock);
        for (u32 i = 0; i < clamped; i++) registry->Regions[i] = areas[i];
        registry->Count = clamped;
        SLockRelease(&registry->Lock);
    }

    bool RegistryContains(RegionRegistry* registry, Point32 point)
    {
        SLockAcquire(&registry->Lock);
        const u32 count = registry->Count;
        bool found = false;
        for (u32 i = 0; i < count; i++)
        {
            const Rect32& region = registry->Regions[i];
            if (point.X >= region.Left && point.X < region.Right && point.Y >= region.Top && point.Y < region.Bottom)
            {
                found = true;
                break;
            }
        }
        SLockRelease(&registry->Lock);
        return found;
    }

    bool IsTextRenderingSettingChange(WPARAM action)
    {
        switch (action)
        {
        case SPI_SETFONTSMOOTHING:
        case SPI_SETFONTSMOOTHINGTYPE:
        case SPI_SETFONTSMOOTHINGCONTRAST:
        case SPI_SETFONTSMOOTHINGORIENTATION:
            return true;
        }
        return false;
    }

    bool SameNativeKey(Input::Internal::NativeKey a, Input::Internal::NativeKey b)
    {
        return a.VirtualKey == b.VirtualKey && a.ScanCode == b.ScanCode && a.IsExtended == b.IsExtended;
    }

    Input::Internal::NativeKey MakeNativeKey(WPARAM wParam, LPARAM lParam)
    {
        Input::Internal::NativeKey nativeKey = {};
        nativeKey.VirtualKey = (u16)wParam;
        nativeKey.ScanCode = (u16)(((u32)lParam >> 16) & 0xFFu);
        nativeKey.IsExtended = (((u32)lParam >> 24) & 0x01u) != 0;
        return nativeKey;
    }

    i32 FindPressedKeyIndex(Input::Internal::NativeKey nativeKey)
    {
        for (u32 i = 0; i < c_maxPressedNativeKeys; i++)
        {
            if (g_state->PressedKeys[i].Occupied && SameNativeKey(g_state->PressedKeys[i].Native, nativeKey))
            {
                return (i32)i;
            }
        }
        return -1;
    }

    void ClearPressedKeys()
    {
        for (PressedNativeKey& entry : g_state->PressedKeys) entry = {};
    }

    void RememberPressedKey(Input::Internal::NativeKey nativeKey, Input::Key logicalKey)
    {
        i32 index = FindPressedKeyIndex(nativeKey);
        if (index < 0)
        {
            for (u32 i = 0; i < c_maxPressedNativeKeys; i++)
            {
                if (!g_state->PressedKeys[i].Occupied)
                {
                    index = (i32)i;
                    break;
                }
            }
        }
        if (index < 0) return;

        g_state->PressedKeys[index].Native = nativeKey;
        g_state->PressedKeys[index].Logical = logicalKey;
        g_state->PressedKeys[index].Occupied = true;
    }

    bool LookupPressedKey(Input::Internal::NativeKey nativeKey, Input::Key* outLogicalKey)
    {
        const i32 index = FindPressedKeyIndex(nativeKey);
        if (index < 0) return false;
        if (outLogicalKey) *outLogicalKey = g_state->PressedKeys[index].Logical;
        return true;
    }

    void ForgetPressedKey(Input::Internal::NativeKey nativeKey)
    {
        const i32 index = FindPressedKeyIndex(nativeKey);
        if (index >= 0) g_state->PressedKeys[index] = {};
    }

    void ReleaseOwnCapture(HWND hwnd)
    {
        if (::GetCapture() != hwnd) return;
        g_state->ReleasingCapture = true;
        ::ReleaseCapture();
        g_state->ReleasingCapture = false;
    }

    void ResetTrackedInput(HWND hwnd)
    {
        if (!g_state->HasInputFocus) return;

        g_state->HasInputFocus = false;
        g_state->PendingHighSurrogate = 0;
        g_state->TouchContactCount = 0;
        g_state->TouchPinchActive = false;
        g_state->TouchHadMulti = false;
        g_state->TouchSentMagnify = false;
        g_state->TouchSentPan = false;
        g_state->TouchPinchLastDist = 0.0f;
        ClearPressedKeys();

        ReleaseOwnCapture(hwnd);
        Windowing::Internal::StopDirectManipulation();

        Runtime::EventQueue::PostInputReset(Events());
    }

    bool IsTouchSynthesizedMouseMessage()
    {
        return ((ULONG_PTR)::GetMessageExtraInfo() & c_touchSignatureMask) == c_touchSignature;
    }

    void EndTouchGesture(bool cancelled)
    {
        if (g_state->TouchSentMagnify || g_state->TouchSentPan)
        {
            const Input::GesturePhase phase = cancelled ? Input::GesturePhase::Cancelled : Input::GesturePhase::Ended;
            const u16 modifiers = Input::Internal::QueryNativeModifiers();
            if (g_state->TouchSentMagnify) Runtime::EventQueue::PostMagnify(Events(), { 0.0f, phase }, modifiers);
            if (g_state->TouchSentPan) Runtime::EventQueue::PostScroll(Events(), { 0.0f, 0.0f, Input::ScrollUnit::Pixel, phase }, modifiers);
        }
        g_state->TouchPinchActive = false;
        g_state->TouchSentMagnify = false;
        g_state->TouchSentPan = false;
        g_state->TouchPinchLastDist = 0.0f;
    }

    void TrackTouchPointer(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
    {
        const u32 pointerId = (u32)GET_POINTERID_WPARAM(wParam);
        u32 idx = g_state->TouchContactCount;
        for (u32 i = 0; i < g_state->TouchContactCount; i++)
        {
            if (g_state->TouchContacts[i].Id == pointerId) { idx = i; break; }
        }

        if (idx == g_state->TouchContactCount)
        {
            if (uMsg != WM_POINTERDOWN) return;
            POINTER_INPUT_TYPE pointerType = PT_POINTER;
            if (!::GetPointerType(pointerId, &pointerType) || pointerType != PT_TOUCH) return;
        }

        if (uMsg == WM_POINTERDOWN)
        {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ::ScreenToClient(hwnd, &pt);
            if (idx == g_state->TouchContactCount && g_state->TouchContactCount < c_maxTouchContacts)
                g_state->TouchContacts[g_state->TouchContactCount++] = { pointerId, (i32)pt.x, (i32)pt.y };
            else if (idx < g_state->TouchContactCount)
                g_state->TouchContacts[idx] = { pointerId, (i32)pt.x, (i32)pt.y };

            if (g_state->TouchContactCount >= 2 && !g_state->TouchPinchActive)
            {
                const TouchContact& a = g_state->TouchContacts[0];
                const TouchContact& b = g_state->TouchContacts[1];
                g_state->TouchPinchActive = true;
                g_state->TouchHadMulti = true;
                g_state->TouchSentMagnify = false;
                g_state->TouchSentPan = false;
                g_state->TouchPinchLastDist = hypotf((f32)(b.X - a.X), (f32)(b.Y - a.Y));
                g_state->TouchPinchLastMidX = 0.5f * (f32)(a.X + b.X);
                g_state->TouchPinchLastMidY = 0.5f * (f32)(a.Y + b.Y);
                ReleaseOwnCapture(hwnd);
                Runtime::EventQueue::PostInputReset(Events());
            }
            return;
        }

        if (uMsg == WM_POINTERUPDATE)
        {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ::ScreenToClient(hwnd, &pt);
            g_state->TouchContacts[idx].X = (i32)pt.x;
            g_state->TouchContacts[idx].Y = (i32)pt.y;

            if (!g_state->TouchPinchActive || g_state->TouchContactCount < 2) return;

            const TouchContact& a = g_state->TouchContacts[0];
            const TouchContact& b = g_state->TouchContacts[1];
            const f32 dist = hypotf((f32)(b.X - a.X), (f32)(b.Y - a.Y));
            const f32 midX = 0.5f * (f32)(a.X + b.X);
            const f32 midY = 0.5f * (f32)(a.Y + b.Y);
            const u16 modifiers = Input::Internal::QueryNativeModifiers();

            Runtime::EventQueue::PostPointerMove(Events(), (i32)midX, (i32)midY);

            if (dist >= c_minPinchDistance)
            {
                if (g_state->TouchPinchLastDist < c_minPinchDistance)
                {
                    g_state->TouchPinchLastDist = dist;
                }
                else
                {
                    const f32 magnifyDelta = dist / g_state->TouchPinchLastDist - 1.0f;
                    if (fabsf(magnifyDelta) >= 1e-4f)
                    {
                        const Input::GesturePhase phase = g_state->TouchSentMagnify ? Input::GesturePhase::Changed : Input::GesturePhase::Began;
                        g_state->TouchSentMagnify = true;
                        g_state->TouchPinchLastDist = dist;
                        Runtime::EventQueue::PostMagnify(Events(), { magnifyDelta, phase }, modifiers);
                    }
                }
            }

            const f32 dpiScale = Windowing::GetScaleFactor();
            const f32 invScale = dpiScale > 0.0f ? 1.0f / dpiScale : 1.0f;
            const f32 dx = (g_state->TouchPinchLastMidX - midX) * invScale;
            const f32 dy = (g_state->TouchPinchLastMidY - midY) * invScale;
            if (fabsf(dx) >= 0.01f || fabsf(dy) >= 0.01f)
            {
                const Input::GesturePhase phase = g_state->TouchSentPan ? Input::GesturePhase::Changed : Input::GesturePhase::Began;
                g_state->TouchSentPan = true;
                g_state->TouchPinchLastMidX = midX;
                g_state->TouchPinchLastMidY = midY;
                Runtime::EventQueue::PostScroll(Events(), { dx, dy, Input::ScrollUnit::Pixel, phase }, modifiers);
            }
            return;
        }

        // WM_POINTERUP / WM_POINTERCAPTURECHANGED
        if (idx < g_state->TouchContactCount)
        {
            for (u32 i = idx + 1; i < g_state->TouchContactCount; i++) g_state->TouchContacts[i - 1] = g_state->TouchContacts[i];
            g_state->TouchContactCount--;
        }
        if (g_state->TouchContactCount < 2 && g_state->TouchPinchActive)
            EndTouchGesture(uMsg == WM_POINTERCAPTURECHANGED);
        if (g_state->TouchContactCount == 0) g_state->TouchHadMulti = false;
    }

    bool SuppressLegacyTouchGesture(LPARAM lParam)
    {
        GESTUREINFO gi = {};
        gi.cbSize = sizeof(gi);
        if (!::GetGestureInfo((HGESTUREINFO)lParam, &gi)) return false;
        if (gi.dwID != GID_ZOOM && !g_state->TouchPinchActive && !g_state->TouchHadMulti) return false;
        ::CloseGestureInfoHandle((HGESTUREINFO)lParam);
        return true;
    }

    void InitializeCursors()
    {
        g_Cursors[(u8)Windowing::Cursor::Arrow] = ::LoadCursor(NULL, IDC_ARROW);
        g_Cursors[(u8)Windowing::Cursor::IBeam] = ::LoadCursor(NULL, IDC_IBEAM);
        g_Cursors[(u8)Windowing::Cursor::Hand] = ::LoadCursor(NULL, IDC_HAND);
        g_Cursors[(u8)Windowing::Cursor::SizeNS] = ::LoadCursor(NULL, IDC_SIZENS);
        g_Cursors[(u8)Windowing::Cursor::SizeWE] = ::LoadCursor(NULL, IDC_SIZEWE);
        g_Cursors[(u8)Windowing::Cursor::SizeNWSE] = ::LoadCursor(NULL, IDC_SIZENWSE);
        g_Cursors[(u8)Windowing::Cursor::SizeNESW] = ::LoadCursor(NULL, IDC_SIZENESW);
        g_Cursors[(u8)Windowing::Cursor::SizeAll] = ::LoadCursor(NULL, IDC_SIZEALL);
        g_Cursors[(u8)Windowing::Cursor::Wait] = ::LoadCursor(NULL, IDC_WAIT);
        g_Cursors[(u8)Windowing::Cursor::NotAllowed] = ::LoadCursor(NULL, IDC_NO);
    }

    void EnableCustomFrame(HWND hwnd)
    {
        MARGINS margins = { 0, 0, 1, 0 };
        DwmExtendFrameIntoClientArea(hwnd, &margins);
        SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    void ApplyDarkMode(HWND hwnd, bool isDarkTheme)
    {
        constexpr DWORD DWMWA_USE_IMMERSIVE_DARK_MODE = 20;
        BOOL useDarkMode = isDarkTheme ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDarkMode, sizeof(useDarkMode));
    }

    DWORD WINAPI RenderThreadProc(LPVOID)
    {
        SetRenderThreadActive(true);
        g_state->RenderThreadMain(g_state->RenderThreadUser);
        SetRenderThreadActive(false);
        return 0;
    }

    f32 DpiToScale(u32 dpi) { return (dpi > 0) ? (f32)dpi / 96.0f : 1.0f; }

    Point32 PhysicalToLogical(Point32 physical, f32 scale)
    {
        f32 inverse = 1.0f / scale;
        return { (i32)((f32)physical.X * inverse), (i32)((f32)physical.Y * inverse) };
    }
}

void Windowing::Initialize(SArena* permanentArena)
{
    S_FAIL_IF(g_state != nullptr, S("Windowing can only be initialized once"));
    g_state = SArena_PushAndZeroStruct(permanentArena, State);
    SAtomicStore(&g_state->DPI, 96);
    SAtomicStore(&g_state->IsDarkTheme, 1);
    g_state->SystemThemeDark = ReadSystemThemeDark() ? 1 : 0;
    g_state->ReducedMotion = ReadReducedMotion() ? 1 : 0;
}

Windowing::Handle Windowing::GetMainWindow() { return g_state ? g_state->MainWindow : Windowing::Handle{}; }

Size32 Windowing::GetClientSize(u32* outGeneration)
{
    SLockAcquire(&g_state->MetricsLock);
    const Size32 size = g_state->ClientSize;
    if (outGeneration) *outGeneration = g_state->MetricsGeneration;
    SLockRelease(&g_state->MetricsLock);
    return size;
}

f32 Windowing::GetScaleFactor() { return DpiToScale(SAtomicLoad(&g_state->DPI)); }

void Windowing::NotifyFramePresented(u32 generation)
{
    SLockAcquire(&g_state->MetricsLock);
    if ((i32)(generation - g_state->PresentedGeneration) > 0)
    {
        g_state->PresentedGeneration = generation;
    }
    const bool shouldSignal = g_state->WaitingForResize && (i32)(g_state->PresentedGeneration - g_state->WaitingGeneration) >= 0;
    SLockRelease(&g_state->MetricsLock);

    if (shouldSignal && g_state->ResizePresentedEvent) ::SetEvent(g_state->ResizePresentedEvent);
    Windowing::Internal::NotifyDirectManipulationFramePresented(g_state->MainWindow.Value);
}

bool Windowing::IsSystemThemeDark() { return SAtomicLoad(&g_state->SystemThemeDark) != 0; }

bool Windowing::IsReducedMotion() { return SAtomicLoad(&g_state->ReducedMotion) != 0; }

Windowing::AppBarMetrics Windowing::GetAppBarMetrics() { return {}; }

void Windowing::RefreshAppearance(bool isDarkTheme)
{
    SAtomicStore(&g_state->IsDarkTheme, isDarkTheme ? 1u : 0u);

    HWND hwnd = (HWND)g_state->MainWindow.Value;
    if (hwnd) ::PostMessageW(hwnd, c_msgRefreshAppearance, 0, 0);
}

void Windowing::Minimize(Handle window)
{
    if (!window.IsValid()) return;
    ::PostMessageW((HWND)window.Value, WM_SYSCOMMAND, SC_MINIMIZE, 0);
}

void Windowing::ToggleMaximize(Handle window, bool isCurrentlyMaximized)
{
    if (!window.IsValid()) return;
    ::PostMessageW((HWND)window.Value, WM_SYSCOMMAND, isCurrentlyMaximized ? SC_RESTORE : SC_MAXIMIZE, 0);
}

void Windowing::Close(Handle window)
{
    if (!window.IsValid()) return;
    ::PostMessageW((HWND)window.Value, WM_SYSCOMMAND, SC_CLOSE, 0);
}

void Windowing::Destroy(Handle window)
{
    if (!window.IsValid()) return;
    SetRenderThreadActive(false);
    // Posted rather than sent because the caller is the render thread, not the UI thread.
    ::PostMessageW((HWND)window.Value, c_msgDestroyWindow, 0, 0);
}

bool Windowing::IsMaximized(Handle window)
{
    if (!window.IsValid()) return false;
    return ::IsZoomed((HWND)window.Value) != 0;
}

void Windowing::ShowAndFocus(Handle window)
{
    if (!window.IsValid()) return;
    ::PostMessageW((HWND)window.Value, c_msgShowAndFocus, 0, 0);
}

void Windowing::SetAppBarDragAreas(const Rect32* areas, u32 count) { RegistrySet(&g_state->AppBarDragAreas, areas, count); }

void Windowing::SetCursor(Cursor cursor) { SAtomicStore(&g_state->CurrentCursor, (u32)cursor); }

Windowing::Cursor Windowing::GetCursor() { return (Cursor)SAtomicLoad(&g_state->CurrentCursor); }

int Windowing::Run(const LaunchConfig& config, void (*renderThreadMain)(void* user), void* user)
{
    S_FAIL_IF(!config.Events, S("A window needs an event queue"));
    g_state->Launch = config;
    g_state->RenderThreadMain = renderThreadMain;
    g_state->RenderThreadUser = user;

    InitializeCursors();

    g_state->ResizePresentedEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);

    HWND mainWindow = CreateMainWindow();
    HANDLE renderThread = mainWindow ? ::CreateThread(0, 0, &RenderThreadProc, 0, 0, 0) : nullptr;
    if (!renderThread)
    {
        if (mainWindow) ::DestroyWindow(mainWindow);
        CloseResizeEvent();
        return 1;
    }

    SChar threadDesc[128];
    SStr_Format(threadDesc, S("%s Render Thread"), config.AppName);
    ::SetThreadDescription(renderThread, ToWide(threadDesc));

    MSG msg = {};
    while (::GetMessageW(&msg, 0, 0, 0) > 0)
    {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

    ::WaitForSingleObject(renderThread, 5000);
    ::CloseHandle(renderThread);
    CloseResizeEvent();
    if (g_state->OleInitialized)
    {
        ::OleUninitialize();
        g_state->OleInitialized = false;
    }

    return 0;
}

namespace
{
    HWND CreateMainWindow()
    {
        const SChar* appName = g_state->Launch.AppName;
        SChar className[128];
        SStr_Format(className, S("%sWindowClass"), appName);

        int largeCx = ::GetSystemMetrics(SM_CXICON);
        int largeCy = ::GetSystemMetrics(SM_CYICON);
        int smallCx = ::GetSystemMetrics(SM_CXSMICON);
        int smallCy = ::GetSystemMetrics(SM_CYSMICON);
        HINSTANCE instance = ::GetModuleHandleW(nullptr);
        HICON hIconLarge = (HICON)::LoadImageW(instance, c_appIconResourceName, IMAGE_ICON, largeCx, largeCy, LR_DEFAULTCOLOR);
        HICON hIconSmall = (HICON)::LoadImageW(instance, c_appIconResourceName, IMAGE_ICON, smallCx, smallCy, LR_DEFAULTCOLOR);

        if (!hIconLarge) hIconLarge = ::LoadIconW(NULL, IDI_APPLICATION);
        if (!hIconSmall) hIconSmall = ::LoadIconW(NULL, IDI_APPLICATION);

        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = MainWndProc;
        wc.hInstance = ::GetModuleHandleW(nullptr);
        wc.lpszClassName = ToWide(className);
        wc.hbrBackground = NULL;
        wc.hCursor = NULL;
        wc.style = CS_DBLCLKS;
        wc.hIcon = hIconLarge;
        wc.hIconSm = hIconSmall;

        ::RegisterClassExW(&wc);

        HWND hwnd = ::CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, ToWide(className), ToWide(appName), WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, NULL, NULL, ::GetModuleHandleW(nullptr), NULL);

        if (!hwnd) return nullptr;

        RECT clientRect = {};
        ::GetClientRect(hwnd, &clientRect);
        g_state->MainWindow = { hwnd };
        g_state->LastMonitor = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        g_state->ClientSize = { (u32)(clientRect.right - clientRect.left), (u32)(clientRect.bottom - clientRect.top) };
        SAtomicStore(&g_state->DPI, ::GetDpiForWindow(hwnd));

        return hwnd;
    }

    void PushPointerButtonEvent(HWND hwnd, Input::PointerButton button, bool isDown, WPARAM buttonState)
    {
        if (isDown)
        {
            ::SetCapture(hwnd);
        }
        else
        {
            constexpr WPARAM supportedButtons = MK_LBUTTON | MK_MBUTTON | MK_RBUTTON | MK_XBUTTON1 | MK_XBUTTON2;
            if ((buttonState & supportedButtons) == 0) ReleaseOwnCapture(hwnd);
        }

        Runtime::EventQueue::PostPointerButton(Events(), button, isDown, Input::Internal::QueryNativeModifiers());
    }

    LRESULT CALLBACK MainWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
    {
        switch (uMsg)
        {
        case WM_CREATE:
        {
            EnableCustomFrame(hwnd);
            ApplyDarkMode(hwnd, SAtomicLoad(&g_state->IsDarkTheme) != 0);
            Input::Internal::SetActiveKeyboardLayout((void*)::GetKeyboardLayout(0));
            break;
        }
        case WM_ACTIVATE:
        {
            if (LOWORD(wParam) == WA_INACTIVE)
            {
                ResetTrackedInput(hwnd);
            }
            else
            {
                g_state->HasInputFocus = true;
            }
            return 0;
        }
        case WM_SETFOCUS:
        {
            g_state->HasInputFocus = true;
            return 0;
        }
        case WM_KILLFOCUS:
        {
            ResetTrackedInput(hwnd);
            return 0;
        }
        case WM_CAPTURECHANGED:
        {
            // Capture taken away while a button is held (a system dialog, another window) means no
            // button-up will come: reset, so no press or drag is left stuck.
            if (!g_state->ReleasingCapture && (HWND)lParam != hwnd) Runtime::EventQueue::PostInputReset(Events());
            return 0;
        }
        case WM_NCCALCSIZE:
        {
            if (wParam == TRUE)
            {
                if (IsZoomed(hwnd))
                {
                    NCCALCSIZE_PARAMS* params = (NCCALCSIZE_PARAMS*)lParam;
                    UINT dpi = GetDpiForWindow(hwnd);
                    int frame_x = GetSystemMetricsForDpi(SM_CXFRAME, dpi);
                    int frame_y = GetSystemMetricsForDpi(SM_CYFRAME, dpi);
                    int padding = GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                    params->rgrc[0].top += frame_y + padding;
                    params->rgrc[0].left += frame_x + padding;
                    params->rgrc[0].right -= frame_x + padding;
                    params->rgrc[0].bottom -= frame_y + padding;
                }
                return 0;
            }
            break;
        }
        case WM_NCHITTEST:
        {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hwnd, &pt);

            RECT clientRect;
            GetClientRect(hwnd, &clientRect);

            if (!IsZoomed(hwnd))
            {
                UINT dpi = GetDpiForWindow(hwnd);
                int frameSize = GetSystemMetricsForDpi(SM_CXFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                int borderSize = GetSystemMetricsForDpi(SM_CXFRAME, dpi);

                if (pt.y < frameSize)
                {
                    if (pt.x < frameSize) return HTTOPLEFT;
                    if (pt.x >= clientRect.right - frameSize) return HTTOPRIGHT;
                    return HTTOP;
                }

                if (pt.y >= clientRect.bottom - borderSize)
                {
                    if (pt.x < frameSize) return HTBOTTOMLEFT;
                    if (pt.x >= clientRect.right - frameSize) return HTBOTTOMRIGHT;
                    return HTBOTTOM;
                }

                if (pt.x < borderSize) return HTLEFT;
                if (pt.x >= clientRect.right - borderSize) return HTRIGHT;
            }

            Point32 logicalPoint = PhysicalToLogical({ pt.x, pt.y }, Windowing::GetScaleFactor());
            if (RegistryContains(&g_state->AppBarDragAreas, logicalPoint))
            {
                return HTCAPTION;
            }

            return HTCLIENT;
        }
        case WM_SETCURSOR:
        {
            if (LOWORD(lParam) == HTCLIENT)
            {
                u8 cursorIndex = (u8)Windowing::GetCursor();
                if (cursorIndex < (u8)Windowing::Cursor::Count)
                {
                    ::SetCursor(g_Cursors[cursorIndex]);
                }
                else
                {
                    ::SetCursor(g_Cursors[0]);
                }
                return TRUE;
            }
            break;
        }
        case WM_NCMOUSEMOVE:
        {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hwnd, &pt);
            Runtime::EventQueue::PostPointerMove(Events(), (i32)pt.x, (i32)pt.y);

            TRACKMOUSEEVENT tme = {};
            tme.cbSize = sizeof(TRACKMOUSEEVENT);
            tme.dwFlags = TME_LEAVE | TME_NONCLIENT;
            tme.hwndTrack = hwnd;
            ::TrackMouseEvent(&tme);
            return 0;
        }
        case WM_NCMOUSELEAVE:
        case WM_MOUSELEAVE:
        {
            // The pointer left the window (or moved between its client and frame, when the next move
            // puts it back). Report it far outside, so nothing stays hovered, unless a held button
            // keeps it captured for a drag.
            if (::GetCapture() != hwnd) Runtime::EventQueue::PostPointerMove(Events(), c_pointerOutside, c_pointerOutside);
            RequestFrame();
            return 0;
        }
        case WM_CLOSE:
        {
            Runtime::EventQueue::Call(Events(), RequestShutdown, nullptr);
            return 0;
        }
        case c_msgDestroyWindow:
        {
            ::DestroyWindow(hwnd);
            return 0;
        }
        case c_msgRefreshAppearance:
        {
            ApplyDarkMode(hwnd, SAtomicLoad(&g_state->IsDarkTheme) != 0);
            return 0;
        }
        case c_msgShowAndFocus:
        {
            ::ShowWindow(hwnd, SW_SHOW);
            ::SetForegroundWindow(hwnd);
            if (!g_state->PostShowInitialized)
            {
                g_state->PostShowInitialized = true;
                ::PostMessageW(hwnd, c_msgPostShowInit, 0, 0);
            }
            return 0;
        }
        case c_msgPostShowInit:
        {
            ::ImmDisableIME(-1);
            const HRESULT ole = ::OleInitialize(nullptr);
            if (SUCCEEDED(ole))
            {
                g_state->OleInitialized = true;
                Windowing::Internal::RegisterDropTarget(hwnd, Events());
                Windowing::Internal::InitializeDirectManipulation(
                    hwnd, Events(), c_msgUpdateDirectManipulation, c_directManipulationTimerId);
            }
            else
            {
                Log::Warn(S("Windowing: the window takes no drops from other apps (OleInitialize failed, 0x%08X)"), (u32)ole);
            }
            ::SetProcessWorkingSetSize(::GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
            return 0;
        }
        case c_msgUpdateDirectManipulation:
        {
            Windowing::Internal::UpdateDirectManipulation();
            return 0;
        }
        case WM_TIMER:
        {
            if (wParam == c_directManipulationTimerId)
            {
                Windowing::Internal::UpdateDirectManipulation();
                return 0;
            }
            break;
        }
        case DM_POINTERHITTEST:
        {
            if (Windowing::Internal::HandleDirectManipulationHitTest(hwnd, (u32)GET_POINTERID_WPARAM(wParam)))
            {
                return 0;
            }
            break;
        }
        case WM_DESTROY:
        {
            Windowing::Internal::ShutdownDirectManipulation(hwnd);
            if (g_state->OleInitialized) Windowing::Internal::RevokeDropTarget(hwnd);
            ::PostQuitMessage(0);
            return 0;
        }
        case WM_SIZING:
        {
            const RECT* proposed = (const RECT*)lParam;
            RECT current = {};
            ::GetWindowRect(hwnd, &current);
            if (proposed && !::EqualRect(proposed, &current))
            {
                ::DCompositionWaitForCompositorClock(0, nullptr, 20);
            }
            return TRUE;
        }
        case WM_SIZE:
        {
            if (wParam == SIZE_MINIMIZED)
            {
                g_state->WasMinimized = true;
                return 0;
            }

            const bool restoredFromMinimized = g_state->WasMinimized;
            g_state->WasMinimized = false;

            RECT clientRect = {};
            ::GetClientRect(hwnd, &clientRect);
            const u32 w = (u32)(clientRect.right - clientRect.left);
            const u32 h = (u32)(clientRect.bottom - clientRect.top);
            Windowing::Internal::ResizeDirectManipulation(w, h);
            const Size32 newSize = { w, h };

            u32 generation = 0;
            bool shouldPresent = false;
            SLockAcquire(&g_state->MetricsLock);
            const bool sizeChanged = g_state->ClientSize.Width != newSize.Width || g_state->ClientSize.Height != newSize.Height;
            g_state->ClientSize = newSize;
            if (sizeChanged || restoredFromMinimized)
            {
                generation = ++g_state->MetricsGeneration;
                shouldPresent = true;
            }
            SLockRelease(&g_state->MetricsLock);

            if (!shouldPresent) return 0;

            RequestFrame();
            if (w > 0 && h > 0 && ::IsWindowVisible(hwnd)) WaitForPresentedGeneration(generation);
            return 0;
        }
        case WM_MOVE:
        {
            HMONITOR monitor = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            if (monitor != g_state->LastMonitor)
            {
                g_state->LastMonitor = monitor;
                RequestFrame();
            }
            return 0;
        }
        case WM_MOUSEMOVE:
        {
            if ((g_state->TouchPinchActive || g_state->TouchHadMulti) && IsTouchSynthesizedMouseMessage()) return 0;

            TRACKMOUSEEVENT tme = {};
            tme.cbSize = sizeof(TRACKMOUSEEVENT);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            ::TrackMouseEvent(&tme);

            i32 x = GET_X_LPARAM(lParam);
            i32 y = GET_Y_LPARAM(lParam);

            Runtime::EventQueue::PostPointerMove(Events(), x, y);
            return 0;
        }
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        {
            if ((g_state->TouchPinchActive || g_state->TouchHadMulti) && IsTouchSynthesizedMouseMessage()) return 0;
            PushPointerButtonEvent(hwnd, Input::PointerButton::Left, true, wParam);
            return 0;
        }
        case WM_LBUTTONUP:
        {
            if ((g_state->TouchPinchActive || g_state->TouchHadMulti) && IsTouchSynthesizedMouseMessage()) return 0;
            PushPointerButtonEvent(hwnd, Input::PointerButton::Left, false, wParam);
            return 0;
        }
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
        {
            PushPointerButtonEvent(hwnd, Input::PointerButton::Right, true, wParam);
            return 0;
        }
        case WM_RBUTTONUP:
        {
            PushPointerButtonEvent(hwnd, Input::PointerButton::Right, false, wParam);
            return 0;
        }
        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
        {
            PushPointerButtonEvent(hwnd, Input::PointerButton::Middle, true, wParam);
            return 0;
        }
        case WM_MBUTTONUP:
        {
            PushPointerButtonEvent(hwnd, Input::PointerButton::Middle, false, wParam);
            return 0;
        }
        case WM_XBUTTONDOWN:
        case WM_XBUTTONDBLCLK:
        {
            const WORD nativeButton = GET_XBUTTON_WPARAM(wParam);
            const Input::PointerButton button = nativeButton == XBUTTON1 ? Input::PointerButton::Back : Input::PointerButton::Forward;
            PushPointerButtonEvent(hwnd, button, true, wParam);
            return TRUE;
        }
        case WM_XBUTTONUP:
        {
            const WORD nativeButton = GET_XBUTTON_WPARAM(wParam);
            const Input::PointerButton button = nativeButton == XBUTTON1 ? Input::PointerButton::Back : Input::PointerButton::Forward;
            PushPointerButtonEvent(hwnd, button, false, wParam);
            return TRUE;
        }
        case WM_MOUSEWHEEL:
        {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ::ScreenToClient(hwnd, &pt);
            Runtime::EventQueue::PostPointerMove(Events(), (i32)pt.x, (i32)pt.y);
            Input::ScrollDelta delta = Input::Internal::TranslateWheelDelta(GET_WHEEL_DELTA_WPARAM(wParam), false);
            Runtime::EventQueue::PostScroll(Events(), delta, Input::Internal::QueryNativeModifiers());
            return 0;
        }
        case WM_MOUSEHWHEEL:
        {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ::ScreenToClient(hwnd, &pt);
            Runtime::EventQueue::PostPointerMove(Events(), (i32)pt.x, (i32)pt.y);
            Input::ScrollDelta delta = Input::Internal::TranslateWheelDelta(GET_WHEEL_DELTA_WPARAM(wParam), true);
            Runtime::EventQueue::PostScroll(Events(), delta, Input::Internal::QueryNativeModifiers());
            return 0;
        }
        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
        case WM_POINTERCAPTURECHANGED:
        {
            TrackTouchPointer(hwnd, uMsg, wParam, lParam);
            break;
        }
        case WM_GESTURE:
        {
            if (SuppressLegacyTouchGesture(lParam)) return 0;
            break;
        }
        case WM_SYSCOMMAND:
        {
            if ((wParam & 0xFFF0) == SC_KEYMENU && lParam == 0) return 0;
            break;
        }
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        {
            const Input::Internal::NativeKey nativeKey = MakeNativeKey(wParam, lParam);
            const u16 modifiers = Input::Internal::QueryNativeModifiers();
            const bool wasKeyDown = (lParam & (1ll << 30)) != 0;

            Input::Key key = {};
            if (!wasKeyDown || !LookupPressedKey(nativeKey, &key))
            {
                key = Input::Internal::TranslateKeyDown(nativeKey);
                if (!Input::IsValidKey(key)) break;
                RememberPressedKey(nativeKey, key);
            }

            Runtime::EventQueue::PostKey(Events(), key, wasKeyDown ? Input::KeyPhase::Repeat : Input::KeyPhase::Press, modifiers);
            if (uMsg == WM_SYSKEYDOWN) break;
            return 0;
        }
        case WM_KEYUP:
        case WM_SYSKEYUP:
        {
            const Input::Internal::NativeKey nativeKey = MakeNativeKey(wParam, lParam);
            const u16 modifiers = Input::Internal::QueryNativeModifiers();

            Input::Key key = {};
            if (!LookupPressedKey(nativeKey, &key)) key = Input::Internal::TranslateKeyCode(nativeKey);
            ForgetPressedKey(nativeKey);
            if (!Input::IsValidKey(key)) break;

            Runtime::EventQueue::PostKey(Events(), key, Input::KeyPhase::Release, modifiers);
            if (uMsg == WM_SYSKEYUP) break;
            return 0;
        }
        case WM_CHAR:
        {
            SChar unit = (SChar)wParam;

            if (SChar_IsHighSurrogate(unit))
            {
                g_state->PendingHighSurrogate = unit;
                return 0;
            }

            if (g_state->PendingHighSurrogate != 0)
            {
                SChar lead = g_state->PendingHighSurrogate;
                g_state->PendingHighSurrogate = 0;

                if (SChar_IsLowSurrogate(unit))
                {
                    Runtime::EventQueue::PostText(Events(), SChar_DecodeSurrogatePair(lead, unit));
                    return 0;
                }
            }

            Runtime::EventQueue::PostText(Events(), (u32)unit);
            return 0;
        }
        case WM_INPUTLANGCHANGE:
        {
            Input::Internal::SetActiveKeyboardLayout((void*)lParam);
            RequestFrame();
            return TRUE;
        }
        case WM_DPICHANGED:
        {
            u32 dpi = HIWORD(wParam);
            SAtomicStore(&g_state->DPI, dpi > 0 ? dpi : 96);
            if (const RECT* suggested = (const RECT*)lParam)
            {
                ::SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                    suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            }
            RequestFrame();
            return 0;
        }
        case WM_DISPLAYCHANGE:
        {
            Runtime::EventQueue::Call(Events(), TextRenderingChanged, nullptr);
            break;
        }
        case WM_SETTINGCHANGE:
        {
            if (lParam && SStr_Compare((const SChar*)lParam, S("ImmersiveColorSet")) == 0)
            {
                SAtomicStore(&g_state->SystemThemeDark, ReadSystemThemeDark() ? 1 : 0);
                RequestFrame();
            }
            if (wParam == SPI_SETCLIENTAREAANIMATION)
            {
                SAtomicStore(&g_state->ReducedMotion, ReadReducedMotion() ? 1 : 0);
                RequestFrame();
            }
            if (IsTextRenderingSettingChange(wParam))
            {
                Runtime::EventQueue::Call(Events(), TextRenderingChanged, nullptr);
            }
            break;
        }
        }

        return DefWindowProc(hwnd, uMsg, wParam, lParam);
    }
}
