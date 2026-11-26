#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>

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
        SStr_Format(message, LOOPUI_S("HRESULT 0x%08X"), (u32)hr);
        Crash::Fail(message, expression, file, line);
    }
}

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

        ComObject() = default;
        ComObject(const ComObject&) = delete;
        ComObject& operator=(const ComObject&) = delete;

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

        ComApartment(const ComApartment&) = delete;
        ComApartment& operator=(const ComApartment&) = delete;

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
