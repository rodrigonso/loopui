#pragma once

// The shared Win32 prelude: windows.h with LoopUI's required macro settings, the
// SChar/wchar_t bridge, and HRESULT diagnostics.
//
// CMake names this as one of LoopUIWin32's precompiled headers, so every backend translation
// unit gets it without restating the include. Backend *headers* include it explicitly anyway,
// since a header must compile on its own terms rather than depending on a PCH.
//
// Backend code only.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>

// Legacy convenience macros that collide with ordinary function names. windowsx.h redefines
// IsMaximized/IsMinimized, so files including it must repeat these undefs (win32_windowing.cpp
// does).
#undef IsMaximized
#undef IsMinimized
#undef IsRestored

#include "loopui/core/types/schar.h"
#include "loopui/platform/logging/logger.h"
#include "loopui/core/utils.h"

namespace Win32
{
    [[noreturn]] inline void FailHresult(HRESULT hr, const char* expression, const char* file, int line)
    {
        SChar message[32];
        SStr_Format(message, S("HRESULT 0x%08X"), (u32)hr);
        Crash::Fail(message, expression, file, line);
    }
}

// Fails unless the call returned S_OK. The report carries the call's text and its HRESULT.
#define S_FAIL_IF_FAILED(hr)                                                                                                               \
    do                                                                                                                                     \
    {                                                                                                                                      \
        const HRESULT s_hr = (hr);                                                                                                         \
        if (s_hr != S_OK) [[unlikely]] ::Win32::FailHresult(s_hr, #hr, __FILE_NAME__, __LINE__);                                           \
    } while (0)

// SChar/wchar_t are layout-compatible on MSVC, so these casts are free. Kept explicit so the
// portable/native boundary stays visible, and so a 32-bit-wchar_t target fails loudly here.
static_assert(sizeof(wchar_t) == sizeof(SChar), "Win32 backend requires 16-bit wchar_t");

inline const wchar_t* ToWide(const SChar* s) { return (const wchar_t*)s; }
inline wchar_t* ToWide(SChar* s) { return (wchar_t*)s; }

namespace Win32
{
    template <typename T> struct ComObject
    {
        T* Ptr = nullptr;

        ~ComObject()
        {
            if (Ptr) Ptr->Release();
        }

        T* Get() const { return Ptr; }
        T* operator->() const { return Ptr; }

        T** Out()
        {
            if (Ptr)
            {
                Ptr->Release();
                Ptr = nullptr;
            }
            return &Ptr;
        }
    };

    struct ComApartment
    {
        HRESULT Result = E_FAIL;
        bool MustUninitialize = false;
        bool Ready = false;

        ComApartment()
        {
            Result = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (SUCCEEDED(Result))
            {
                MustUninitialize = true;
                Ready = true;
            }
            else if (Result == RPC_E_CHANGED_MODE)
            {
                Ready = true;
            }
        }

        ~ComApartment()
        {
            if (MustUninitialize) ::CoUninitialize();
        }
    };
}

#define S_RELEASE_AND_NULL(ptr)                                                                                                            \
    do                                                                                                                                     \
    {                                                                                                                                      \
        if (ptr)                                                                                                                           \
        {                                                                                                                                  \
            ptr->Release();                                                                                                                \
            ptr = nullptr;                                                                                                                 \
        }                                                                                                                                  \
    } while (0)
