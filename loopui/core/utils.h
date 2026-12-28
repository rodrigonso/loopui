#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/core/crash.h"

namespace LoopUI
{
    inline u32 Max(u32 a, u32 b) { return a > b ? a : b; }
    inline u32 Min(u32 a, u32 b) { return a < b ? a : b; }
    inline u16 Max(u16 a, u16 b) { return a > b ? a : b; }
    inline u16 Min(u16 a, u16 b) { return a < b ? a : b; }
    inline f32 Max(f32 a, f32 b) { return a > b ? a : b; }
    inline f32 Min(f32 a, f32 b) { return a < b ? a : b; }
    inline i32 Max(i32 a, i32 b) { return a > b ? a : b; }
    inline i32 Min(i32 a, i32 b) { return a < b ? a : b; }
    inline i64 Max(i64 a, i64 b) { return a > b ? a : b; }
    inline i64 Min(i64 a, i64 b) { return a < b ? a : b; }
    inline i32 Clamp(i32 value, i32 minVal, i32 maxVal) { return Min(Max(value, minVal), maxVal); }
}

#ifndef LOOPUI_NO_SHORT_NAMES
inline u32 max(u32 a, u32 b) { return LoopUI::Max(a, b); }
inline u32 min(u32 a, u32 b) { return LoopUI::Min(a, b); }
inline u16 max(u16 a, u16 b) { return LoopUI::Max(a, b); }
inline u16 min(u16 a, u16 b) { return LoopUI::Min(a, b); }
inline f32 max(f32 a, f32 b) { return LoopUI::Max(a, b); }
inline f32 min(f32 a, f32 b) { return LoopUI::Min(a, b); }
inline i32 max(i32 a, i32 b) { return LoopUI::Max(a, b); }
inline i32 min(i32 a, i32 b) { return LoopUI::Min(a, b); }
inline i64 max(i64 a, i64 b) { return LoopUI::Max(a, b); }
inline i64 min(i64 a, i64 b) { return LoopUI::Min(a, b); }
inline i32 clamp(i32 value, i32 minVal, i32 maxVal) { return LoopUI::Clamp(value, minVal, maxVal); }
#endif

inline constexpr u64 c_hash64Offset = 1469598103934665603ull;

inline u64 Hash64Bytes(const void* bytes, u32 byteCount, u64 seed = c_hash64Offset)
{
    const u8* cursor = (const u8*)bytes;
    u64 hash = seed;
    for (u32 i = 0; i < byteCount; i++)
    {
        hash ^= (u64)cursor[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

inline u64 Hash64Chars(const SChar* chars, u32 length, u64 seed = c_hash64Offset)
{
    u64 hash = seed;
    for (u32 i = 0; i < length; i++)
    {
        hash ^= (u64)(u16)chars[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

inline u64 Hash64Value(u64 value, u64 seed = c_hash64Offset)
{
    u64 hash = value ^ (seed * 0x9E3779B97F4A7C15ull);
    hash ^= hash >> 30;
    hash *= 0xBF58476D1CE4E5B9ull;
    hash ^= hash >> 27;
    hash *= 0x94D049BB133111EBull;
    hash ^= hash >> 31;
    return hash;
}
