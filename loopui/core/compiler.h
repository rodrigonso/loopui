#pragma once

// Compiler and platform macros. Portable code uses these instead of compiler- or ISA-specific
// intrinsics; backends may use native intrinsics directly.

#if defined(_WIN32)
#define S_PLATFORM_WINDOWS 1
#else
#define S_PLATFORM_WINDOWS 0
#endif

#if defined(__APPLE__)
#define S_PLATFORM_MACOS 1
#else
#define S_PLATFORM_MACOS 0
#endif

#if defined(__clang__) || defined(__GNUC__)
#define S_FORCEINLINE inline __attribute__((always_inline))
#elif defined(_MSC_VER)
#define S_FORCEINLINE __forceinline
#else
#define S_FORCEINLINE inline
#endif

// Prevents inlining cold paths with large stack frames.
#if defined(__clang__) || defined(__GNUC__)
#define S_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define S_NOINLINE __declspec(noinline)
#else
#define S_NOINLINE
#endif

// Prefetch one cache line for reading. _mm_prefetch is x86-only, so clang is tested first and
// clang-cl takes the portable builtin on every architecture.
#if defined(__clang__) || defined(__GNUC__)
#define S_PREFETCH(addr) __builtin_prefetch((const void*)(addr), 0, 3)
#elif defined(_MSC_VER)
#include <intrin.h>
#if defined(_M_X64) || defined(_M_IX86)
#define S_PREFETCH(addr) _mm_prefetch((const char*)(addr), _MM_HINT_T0)
#elif defined(_M_ARM64) || defined(_M_ARM)
#define S_PREFETCH(addr) __prefetch((const void*)(addr))
#else
#define S_PREFETCH(addr) ((void)0)
#endif
#else
#define S_PREFETCH(addr) ((void)0)
#endif

// Wraps trailing zero-length array members, which MSVC warns about under C4200.
#if defined(_MSC_VER) && !defined(__clang__)
#define S_FLEXIBLE_ARRAY_BEGIN __pragma(warning(push)) __pragma(warning(disable : 4200))
#define S_FLEXIBLE_ARRAY_END __pragma(warning(pop))
#else
#define S_FLEXIBLE_ARRAY_BEGIN
#define S_FLEXIBLE_ARRAY_END
#endif
