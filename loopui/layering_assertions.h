#pragma once

// Platform-leakage assertions, shared by every layering test translation unit.
//
// Each macro below is a platform header's own include guard. If one is defined by the time
// this header is reached, that platform header was pulled in — directly or transitively —
// by whatever was included before it.
//
// Include this *after* the code under test, never before. Include it from nothing else:
// it is a test instrument, not part of the framework.

#if defined(_WINDOWS_)
#error "LAYERING VIOLATION: <windows.h> reached the portable layer. Move native code into its subsystem backend."
#endif

#if defined(_INC_WINDOWSX)
#error "LAYERING VIOLATION: <windowsx.h> reached the portable layer."
#endif

#if defined(_WINHTTPX_)
#error                                                                                                                                     \
    "LAYERING VIOLATION: <winhttp.h> reached the portable layer. The HTTP interface (loopui/platform/http/http.h) must stay backend-agnostic; WinHTTP belongs in http/winhttp/."
#endif

#if defined(DWRITE_H_INCLUDED)
#error "LAYERING VIOLATION: <dwrite.h> reached the portable layer. DirectWrite belongs in text/win32/ or renderer/d3d11/."
#endif

#if defined(_D2D1_H_)
#error "LAYERING VIOLATION: <d2d1.h> reached the portable layer. Graphics backends belong in renderer/d3d11/."
#endif

#if defined(__CORETEXT__)
#error "LAYERING VIOLATION: <CoreText/CoreText.h> reached the portable layer. CoreText belongs in text/macos/ or renderer/metal/."
#endif

#if defined(__COREGRAPHICS__)
#error "LAYERING VIOLATION: <CoreGraphics/CoreGraphics.h> reached the portable layer."
#endif

#if defined(__METAL_METAL__)
#error "LAYERING VIOLATION: <Metal/Metal.h> reached the portable layer. Graphics backends belong in renderer/metal/."
#endif
