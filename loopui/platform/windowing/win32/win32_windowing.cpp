#include "loopui/pch_platform.h"

#include <windowsx.h>
#include <imm.h>
#include <dwmapi.h>
#include <dcomp.h>
#include <shobjidl.h>

// windowsx.h defines IsMaximized/IsMinimized as macros aliasing IsZoomed/IsIconic,
// which collides with Windowing::IsMaximized.
#undef IsMaximized
#undef IsMinimized
#undef IsRestored

#include "loopui/platform/input/input.h"
#include "loopui/platform/input/win32/win32_input_internal.h"
#include "loopui/platform/event_queue/event_queue_internal.h"
#include "loopui/platform/windowing/windowing_internal.h"
#include "loopui/platform/windowing/win32/win32_windowing_internal.h"

namespace
{
    constexpr u32 c_maxAppBarDragAreas = 16;
    constexpr u32 c_maxPressedNativeKeys = 64;
    constexpr u32 c_maxTouchContacts = 8;
    constexpr const wchar_t* c_appIconResourceName = L"LOOPUI_APP_ICON";
    constexpr UINT c_msgDestroyWindow = WM_APP;
    constexpr UINT c_msgSetAppearance = WM_APP + 1;
    constexpr UINT c_msgShowAndFocus = WM_APP + 2;
    constexpr UINT c_msgPostShowInit = WM_APP + 3;
    constexpr UINT c_msgUpdateDirectManipulation = WM_APP + 4;
    constexpr UINT c_msgWork = WM_APP + 5;
    constexpr UINT c_msgBackdropPresented = WM_APP + 6;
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

    struct State : Windowing::Internal::WindowState
    {
        Windowing::Handle MainWindow = {};
        bool WasMinimized = false;
        SLock WorkLock = {};
        Windowing::NativeWork* First = nullptr;
        Windowing::NativeWork* Last = nullptr;
        u32 WorkDepth = 0;
        bool DestroyPending = false;
        bool OleInitialized = false;
        bool PostShowInitialized = false;
        HANDLE ResizePresentedEvent = nullptr;
        HMONITOR LastMonitor = nullptr;
        u32 DPI = 96;
        u32 CurrentCursor = 0;
        RegionRegistry AppBarDragAreas = {};
        SChar PendingHighSurrogate = 0;
        PressedNativeKey PressedKeys[c_maxPressedNativeKeys] = {};
        bool HasInputFocus = true;
        // Set while this window releases its own mouse capture, so WM_CAPTURECHANGED can tell that
        // from capture being taken away mid-press.
        bool ReleasingCapture = false;
        // Written by the window thread on a settings change, read by the render thread.
        u32 SystemThemeDark = 1;
        u32 ReducedMotion = 0;
        u32 ActiveTouchIds[c_maxTouchContacts] = {};
        u32 ActiveTouchCount = 0;
        Windowing::Internal::PointerTracker Pointer = {};
        void (*RenderThreadMain)(void* user) = nullptr;
        void* RenderThreadUser = nullptr;
    };

    State* g_state = nullptr;
    constexpr u32 c_resizeSyncTimeoutMs = 50;
    HWND CreateMainWindow();
    LRESULT CALLBACK MainWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

    HCURSOR g_Cursors[(u8)Windowing::Cursor::Count] = {};

    EventQueue::Queue* Events() { return g_state->Launch.Events; }

    void RequestFrame() { EventQueue::Wake(Events()); }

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

    void RequestShutdown(void*)
    {
        if (g_state->Launch.OnShutdownRequested) g_state->Launch.OnShutdownRequested(g_state->Launch.User);
    }

    void TextRenderingChanged(void*)
    {
        if (g_state->Launch.OnTextRenderingChanged) g_state->Launch.OnTextRenderingChanged(g_state->Launch.User);
    }

    LSTATUS ReadPersonalization(const SChar* name, DWORD* value)
    {
        DWORD size = sizeof(*value);
        return RegGetValueW(HKEY_CURRENT_USER, ToWide(S("Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize")),
            ToWide(name), RRF_RT_REG_DWORD, nullptr, value, &size);
    }

    bool ReadSystemThemeDark()
    {
        DWORD value = 0;
        return ReadPersonalization(S("AppsUseLightTheme"), &value) != ERROR_SUCCESS || value == 0;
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
        g_state->ActiveTouchCount = 0;
        ClearPressedKeys();

        ReleaseOwnCapture(hwnd);
        Windowing::Internal::StopDirectManipulation();

        EventQueue::PostInputReset(Events());
    }

    bool ForwardTouchPointer(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
    {
        const u32 pointerId = (u32)GET_POINTERID_WPARAM(wParam);
        u32 idx = g_state->ActiveTouchCount;
        for (u32 i = 0; i < g_state->ActiveTouchCount; i++)
            if (g_state->ActiveTouchIds[i] == pointerId) { idx = i; break; }

        if (idx == g_state->ActiveTouchCount)
        {
            if (uMsg != WM_POINTERDOWN) return false;
            POINTER_INPUT_TYPE pointerType = PT_POINTER;
            if (!::GetPointerType(pointerId, &pointerType) || pointerType != PT_TOUCH) return false;
            if (g_state->ActiveTouchCount < c_maxTouchContacts) g_state->ActiveTouchIds[g_state->ActiveTouchCount++] = pointerId;
        }
        else if (uMsg == WM_POINTERUP || uMsg == WM_POINTERCAPTURECHANGED)
        {
            g_state->ActiveTouchIds[idx] = g_state->ActiveTouchIds[--g_state->ActiveTouchCount];
        }

        POINT pt = { 0, 0 };
        if (uMsg != WM_POINTERCAPTURECHANGED)
        {
            pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ::ScreenToClient(hwnd, &pt);
        }
        const Input::EventKind kind = uMsg == WM_POINTERDOWN   ? Input::EventKind::TouchDown
                                    : uMsg == WM_POINTERUPDATE ? Input::EventKind::TouchMove
                                    : uMsg == WM_POINTERUP     ? Input::EventKind::TouchUp
                                                               : Input::EventKind::TouchCancel;
        // Touch suppresses hover and overwrites UI's pointer position, so the next mouse move
        // must be delivered even if it lands on the pre-touch coordinate.
        g_state->Pointer.Invalidate();
        EventQueue::PostTouch(Events(), kind, pointerId, (i32)pt.x, (i32)pt.y, Input::Internal::QueryNativeModifiers());
        return true;
    }

    void EnsureLeaveTracking(HWND hwnd, bool isNonClient, i32 x = 0, i32 y = 0)
    {
        bool& tracking = isNonClient ? g_state->Pointer.TrackingNonClientLeave : g_state->Pointer.TrackingClientLeave;
        if (tracking) return;

        if (!isNonClient && ::GetCapture() == hwnd)
        {
            RECT clientRect = {};
            ::GetClientRect(hwnd, &clientRect);
            const POINT pt = { x, y };
            if (!::PtInRect(&clientRect, pt)) return;
        }

        TRACKMOUSEEVENT tme = {};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = isNonClient ? (TME_LEAVE | TME_NONCLIENT) : TME_LEAVE;
        tme.hwndTrack = hwnd;
        if (::TrackMouseEvent(&tme)) tracking = true;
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

    void ExtendFrame(HWND hwnd)
    {
        // A full frame extension makes DWM draw a second set of caption buttons.
        const MARGINS margins = { 0, 0, 1, 0 };
        const HRESULT hr = DwmExtendFrameIntoClientArea(hwnd, &margins);
        if (FAILED(hr)) Log::Warn(S("Windowing: could not extend the custom frame (0x%08X)"), (u32)hr);
    }

    DWM_SYSTEMBACKDROP_TYPE SystemBackdrop(Windowing::Backdrop backdrop)
    {
        using Windowing::Backdrop;
        switch (backdrop)
        {
        case Backdrop::Solid: return DWMSBT_NONE;
        case Backdrop::Subtle: return DWMSBT_MAINWINDOW;
        case Backdrop::Layered: return DWMSBT_TABBEDWINDOW;
        case Backdrop::Frosted: return DWMSBT_TRANSIENTWINDOW;
        case Backdrop::Count: break;
        }
        S_FAIL(S("Invalid window backdrop"));
    }

    bool SetSystemBackdrop(Windowing::Backdrop backdrop)
    {
        const auto material = SystemBackdrop(backdrop);
        const HRESULT hr = DwmSetWindowAttribute((HWND)g_state->MainWindow.Value, DWMWA_SYSTEMBACKDROP_TYPE, &material, sizeof(material));
        if (FAILED(hr)) Log::Warn(S("Windowing: could not set system backdrop (0x%08X); using solid"), (u32)hr);
        return SUCCEEDED(hr);
    }

    DWORD WINAPI RenderThreadProc(LPVOID)
    {
        SetRenderThreadActive(true);
        g_state->RenderThreadMain(g_state->RenderThreadUser);
        SetRenderThreadActive(false);
        return 0;
    }

    void UpdateDpi(u32 dpi)
    {
        if (!dpi) dpi = 96;
        SLockAcquire(&g_state->MetricsLock);
        SAtomicStore(&g_state->DPI, dpi);
        g_state->Metrics.Scale = Windowing::Internal::GetScaleFactor();
        SLockRelease(&g_state->MetricsLock);
    }

    Point32 PhysicalToLogical(Point32 physical, f32 scale)
    {
        f32 inverse = 1.0f / scale;
        return { (i32)((f32)physical.X * inverse), (i32)((f32)physical.Y * inverse) };
    }
}

bool Windowing::Internal::PointerTracker::PostMove(EventQueue::Queue* events, i32 x, i32 y)
{
    if (!events) return false;
    if (HasLastPosition && LastPosition.X == x && LastPosition.Y == y) return false;
    LastPosition = { x, y };
    HasLastPosition = true;
    EventQueue::PostPointerMove(events, x, y);
    return true;
}

bool Windowing::Internal::PointerTracker::PostLeave(EventQueue::Queue* events, bool isNonClient, bool hasCapture)
{
    if (isNonClient) TrackingNonClientLeave = false;
    else TrackingClientLeave = false;
    if (hasCapture) return false;
    return PostMove(events, c_pointerOutside, c_pointerOutside);
}

void Windowing::Internal::PointerTracker::Invalidate() { HasLastPosition = false; }

bool Windowing::Internal::PostPointerMove(EventQueue::Queue* events, i32 x, i32 y)
{
    if (g_state) return g_state->Pointer.PostMove(events, x, y);
    if (!events) return false;
    EventQueue::PostPointerMove(events, x, y);
    return true;
}

void Windowing::Initialize(SArena* permanentArena)
{
    S_FAIL_IF(g_state != nullptr, S("Windowing can only be initialized once"));
    g_state = SArena_Push<State>(permanentArena);
    g_state->SystemThemeDark = ReadSystemThemeDark() ? 1 : 0;
    g_state->ReducedMotion = ReadReducedMotion() ? 1 : 0;
}

Windowing::Handle Windowing::GetMainWindow() { return g_state ? g_state->MainWindow : Windowing::Handle{}; }

Windowing::FrameMetrics Windowing::GetFrameMetrics() { return g_state->ReadMetrics(); }

f32 Windowing::Internal::GetScaleFactor() { return (f32)SAtomicLoad(&g_state->DPI) / 96.0f; }

void Windowing::NotifyFrameSubmitted(FrameToken token)
{
    if (g_state->MarkResizePresented(token.Resize) && g_state->ResizePresentedEvent) ::SetEvent(g_state->ResizePresentedEvent);
    Windowing::Internal::NotifyDirectManipulationFramePresented(g_state->MainWindow.Value);
    if (!token.Backdrop) return;

    // Wait for the opaque present on the frame thread, never in the window procedure.
    const HRESULT hr = DwmFlush();
    if (FAILED(hr))
    {
        Log::Warn(S("Windowing: could not synchronize the window backdrop (0x%08X); keeping solid"), (u32)hr);
        return g_state->RetryBackdrop(token.Backdrop);
    }
    if (!::PostMessageW((HWND)g_state->MainWindow.Value, c_msgBackdropPresented, token.Backdrop, 0))
    {
        Log::Warn(S("Windowing: could not post backdrop presentation (error %u)"), (u32)::GetLastError());
        g_state->RetryBackdrop(token.Backdrop);
    }
}

bool Windowing::IsSystemThemeDark() { return SAtomicLoad(&g_state->SystemThemeDark) != 0; }

bool Windowing::IsReducedMotion() { return SAtomicLoad(&g_state->ReducedMotion) != 0; }

bool Windowing::Internal::BackdropsAllowed()
{
    HIGHCONTRASTW contrast = {};
    contrast.cbSize = sizeof(contrast);
    if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0))
    {
        Log::Warn(S("Windowing: could not read high contrast (error %u)"), (u32)GetLastError());
        return false;
    }
    if (contrast.dwFlags & HCF_HIGHCONTRASTON) return false;

    DWORD enabled = 0;
    const LSTATUS status = ReadPersonalization(S("EnableTransparency"), &enabled);
    if (status == ERROR_FILE_NOT_FOUND) return true;
    if (status != ERROR_SUCCESS)
    {
        Log::Warn(S("Windowing: could not read transparency preference (error %u)"), (u32)status);
        return false;
    }
    return enabled != 0;
}

void Windowing::SetAppearance(Appearance appearance)
{
    S_FAIL_IF(appearance.Backdrop >= Backdrop::Count, S("Invalid window backdrop"));
    HWND hwnd = (HWND)g_state->MainWindow.Value;
    if (hwnd && !::PostMessageW(hwnd, c_msgSetAppearance, (WPARAM)appearance.Backdrop, appearance.Dark))
        Log::Warn(S("Windowing: could not post appearance change (error %u)"), (u32)::GetLastError());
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

// The frame thread never waits for the window thread. If its posted-message queue
// is full, a cross-thread notification still reaches the owner's modal message loop.
static bool NotifyOwner(HWND window, UINT message)
{
    return ::PostMessageW(window, message, 0, 0) || ::SendNotifyMessageW(window, message, 0, 0);
}

void Windowing::Destroy(Handle window)
{
    if (!window.IsValid()) return;
    SetRenderThreadActive(false);
    NotifyOwner((HWND)window.Value, c_msgDestroyWindow);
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

bool Windowing::Post(Handle window, NativeWork* work)
{
    // Only a wake signal crosses the message boundary, never an executable pointer.
    SLockAcquire(&g_state->WorkLock);
    const bool posted = NotifyOwner((HWND)window.Value, c_msgWork);
    if (posted)
    {
        if (g_state->Last) g_state->Last->Next = work;
        else g_state->First = work;
        g_state->Last = work;
    }
    SLockRelease(&g_state->WorkLock);
    return posted;
}

int Windowing::Run(const LaunchConfig& config, void (*renderThreadMain)(void* user), void* user)
{
    S_FAIL_IF(!config.Events, S("A window needs an event queue"));
    g_state->Launch = config;
    g_state->RenderThreadMain = renderThreadMain;
    g_state->RenderThreadUser = user;

    InitializeCursors();

    g_state->ResizePresentedEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);

    HWND mainWindow = CreateMainWindow();
    g_state->OleInitialized = SUCCEEDED(::OleInitialize(nullptr));
    HANDLE renderThread = mainWindow ? ::CreateThread(0, 0, &RenderThreadProc, 0, 0, 0) : nullptr;
    if (!renderThread)
    {
        if (mainWindow) ::DestroyWindow(mainWindow);
        if (g_state->OleInitialized) ::OleUninitialize();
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
        const SChar* customIcon = g_state->Launch.AppIconResource;
        const bool hasCustomIcon = customIcon && customIcon[0];
        if (hasCustomIcon)
        {
            SChar appId[160];
            SStr_Format(appId, S("dev.loopui.%s"), appName);
            ::SetCurrentProcessExplicitAppUserModelID(ToWide(appId));
        }

        SChar className[128];
        SStr_Format(className, S("%sWindowClass"), appName);

        int largeCx = ::GetSystemMetrics(SM_CXICON);
        int largeCy = ::GetSystemMetrics(SM_CYICON);
        int smallCx = ::GetSystemMetrics(SM_CXSMICON);
        int smallCy = ::GetSystemMetrics(SM_CYSMICON);
        HINSTANCE instance = ::GetModuleHandleW(nullptr);
        const wchar_t* iconResource = hasCustomIcon ? ToWide(customIcon) : c_appIconResourceName;
        HICON hIconLarge = (HICON)::LoadImageW(instance, iconResource, IMAGE_ICON, largeCx, largeCy, LR_DEFAULTCOLOR);
        HICON hIconSmall = (HICON)::LoadImageW(instance, iconResource, IMAGE_ICON, smallCx, smallCy, LR_DEFAULTCOLOR);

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
        g_state->Metrics.ClientSize = { (u32)(clientRect.right - clientRect.left), (u32)(clientRect.bottom - clientRect.top) };
        UpdateDpi(::GetDpiForWindow(hwnd));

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

        EventQueue::PostPointerButton(Events(), button, isDown, Input::Internal::QueryNativeModifiers());
    }

    void FinishDestroy(HWND hwnd)
    {
        // A modal loop may still be running, or a notification may have overtaken
        // posted work. Drain the frame thread's final requests before dropping the HWND.
        if (g_state->WorkDepth) return;
        SLockAcquire(&g_state->WorkLock);
        const bool empty = !g_state->First;
        SLockRelease(&g_state->WorkLock);
        if (empty) ::DestroyWindow(hwnd);
    }

    LRESULT CALLBACK MainWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
    {
        switch (uMsg)
        {
        case WM_CREATE:
        {
            ExtendFrame(hwnd);
            SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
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
            if (!g_state->ReleasingCapture && (HWND)lParam != hwnd) EventQueue::PostInputReset(Events());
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

            Point32 logicalPoint = PhysicalToLogical({ pt.x, pt.y }, Windowing::Internal::GetScaleFactor());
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
            EnsureLeaveTracking(hwnd, true);
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ::ScreenToClient(hwnd, &pt);
            g_state->Pointer.PostMove(Events(), (i32)pt.x, (i32)pt.y);
            return 0;
        }
        case WM_NCMOUSELEAVE:
        case WM_MOUSELEAVE:
        {
            // The pointer left the window (or moved between its client and frame, when the next move
            // puts it back). Report it far outside, so nothing stays hovered, unless a held button
            // keeps it captured for a drag.
            g_state->Pointer.PostLeave(Events(), uMsg == WM_NCMOUSELEAVE, ::GetCapture() == hwnd);
            return 0;
        }
        case WM_CLOSE:
        {
            EventQueue::Call(Events(), RequestShutdown, nullptr);
            return 0;
        }
        case c_msgWork:
        {
            SLockAcquire(&g_state->WorkLock);
            auto* work = g_state->First;
            if (work && !(g_state->First = work->Next)) g_state->Last = nullptr;
            SLockRelease(&g_state->WorkLock);
            if (!work) return 0;
            ++g_state->WorkDepth;
            work->Run(work->Data);
            --g_state->WorkDepth;
            if (g_state->DestroyPending) FinishDestroy(hwnd);
            return 0;
        }
        case c_msgDestroyWindow:
        {
            g_state->DestroyPending = true;
            FinishDestroy(hwnd);
            return 0;
        }
        case c_msgBackdropPresented:
            g_state->CompleteBackdrop((u32)wParam, SetSystemBackdrop);
            return 0;
        case c_msgSetAppearance:
        {
            if (wParam >= (WPARAM)Windowing::Backdrop::Count) return 0;
            const BOOL dark = lParam != 0;
            const HRESULT hr = DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
            if (FAILED(hr)) Log::Warn(S("Windowing: could not set dark mode (0x%08X)"), (u32)hr);
            g_state->RequestBackdrop((Windowing::Backdrop)wParam, SetSystemBackdrop);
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
            if (g_state->OleInitialized)
            {
                Windowing::Internal::RegisterDropTarget(hwnd, Events());
                Windowing::Internal::InitializeDirectManipulation(
                    hwnd, Events(), c_msgUpdateDirectManipulation, c_directManipulationTimerId);
            }
            else
            {
                Log::Warn(S("Windowing: the window takes no drops from other apps (OleInitialize failed)"));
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
            const Size32 size = { (u32)(clientRect.right - clientRect.left), (u32)(clientRect.bottom - clientRect.top) };
            Windowing::Internal::ResizeDirectManipulation(size.Width, size.Height);

            auto& metrics = g_state->Metrics;
            if (!restoredFromMinimized && metrics.ClientSize.Width == size.Width && metrics.ClientSize.Height == size.Height) return 0;
            SLockAcquire(&g_state->MetricsLock);
            metrics.ClientSize = size;
            const u32 generation = ++metrics.Token.Resize;
            SLockRelease(&g_state->MetricsLock);

            RequestFrame();
            if (size.Width && size.Height && ::IsWindowVisible(hwnd)) WaitForPresentedGeneration(generation);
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
            const i32 x = GET_X_LPARAM(lParam);
            const i32 y = GET_Y_LPARAM(lParam);
            EnsureLeaveTracking(hwnd, false, x, y);
            g_state->Pointer.PostMove(Events(), x, y);
            return 0;
        }
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        {
            PushPointerButtonEvent(hwnd, Input::PointerButton::Left, true, wParam);
            return 0;
        }
        case WM_LBUTTONUP:
        {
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
        case WM_MOUSEHWHEEL:
        {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ::ScreenToClient(hwnd, &pt);
            g_state->Pointer.PostMove(Events(), (i32)pt.x, (i32)pt.y);
            Input::ScrollDelta delta = Input::Internal::TranslateWheelDelta(GET_WHEEL_DELTA_WPARAM(wParam), uMsg == WM_MOUSEHWHEEL);
            EventQueue::PostScroll(Events(), delta, Input::Internal::QueryNativeModifiers());
            return 0;
        }
        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
        case WM_POINTERCAPTURECHANGED:
        {
            if (ForwardTouchPointer(hwnd, uMsg, wParam, lParam)) return 0;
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

            EventQueue::PostKey(Events(), key, wasKeyDown ? Input::KeyPhase::Repeat : Input::KeyPhase::Press, modifiers);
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

            EventQueue::PostKey(Events(), key, Input::KeyPhase::Release, modifiers);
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
                    EventQueue::PostText(Events(), SChar_DecodeSurrogatePair(lead, unit));
                    return 0;
                }
            }

            if (unit == u' ' && (Input::Internal::QueryNativeModifiers() & (Input::Modifier::Control | Input::Modifier::Alt)) == Input::Modifier::Control)
                return 0;
            EventQueue::PostText(Events(), (u32)unit);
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
            UpdateDpi(HIWORD(wParam));
            g_state->Pointer.Invalidate();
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
            EventQueue::Call(Events(), TextRenderingChanged, nullptr);
            break;
        }
        case WM_DWMCOMPOSITIONCHANGED:
        case WM_THEMECHANGED:
        case WM_SETTINGCHANGE:
        {
            const bool restore = uMsg == WM_DWMCOMPOSITIONCHANGED;
            if (restore) ExtendFrame(hwnd);
            g_state->RequestBackdrop(g_state->Metrics.Backdrop.Requested, SetSystemBackdrop, restore);
            if (uMsg != WM_SETTINGCHANGE) break;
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
                EventQueue::Call(Events(), TextRenderingChanged, nullptr);
            }
            break;
        }
        }

        return DefWindowProc(hwnd, uMsg, wParam, lParam);
    }
}
