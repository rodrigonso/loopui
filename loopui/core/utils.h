#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/schar.h"
#include "loopui/core/crash.h"
#include <math.h>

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

inline bool PointInRect(Point32 point, Rect32 rect)
{
    return (point.X >= rect.Left && point.X < rect.Right && point.Y >= rect.Top && point.Y < rect.Bottom);
}

inline Point32 TransformPoint(Point32 point, Transform32 transform)
{
    return { point.X + (i32)roundf(transform.TranslateX), point.Y + (i32)roundf(transform.TranslateY) };
}

inline Point32 TransformPoint(Point32 point, ScrollOffset offset)
{
    return { point.X + offset.TranslateX, point.Y + offset.TranslateY };
}

inline bool RectIntersects(Rect32 a, Rect32 b)
{
    return !(a.Right <= b.Left || a.Left >= b.Right || a.Bottom <= b.Top || a.Top >= b.Bottom);
}

inline Rect32 RectIntersection(Rect32 a, Rect32 b)
{
    Rect32 result = { LoopUI::Max(a.Left, b.Left), LoopUI::Max(a.Top, b.Top), LoopUI::Min(a.Right, b.Right), LoopUI::Min(a.Bottom, b.Bottom) };
    if (result.Left >= result.Right || result.Top >= result.Bottom)
    {
        return { 0, 0, 0, 0 };
    }
    return result;
}

inline Rect32 TransformRect(Rect32 rect, Transform32 transform)
{
    return { rect.Left + (i32)floorf(transform.TranslateX), rect.Top + (i32)floorf(transform.TranslateY),
        rect.Right + (i32)ceilf(transform.TranslateX), rect.Bottom + (i32)ceilf(transform.TranslateY) };
}

inline Rect32 TransformRect(Rect32 rect, ScrollOffset offset)
{
    return { rect.Left + offset.TranslateX, rect.Top + offset.TranslateY, rect.Right + offset.TranslateX,
        rect.Bottom + offset.TranslateY };
}

inline void TransformPoint(f32 inX, f32 inY, const Matrix3x2& m, f32& outX, f32& outY)
{
    outX = inX * m.M11 + inY * m.M21 + m.M31;
    outY = inX * m.M12 + inY * m.M22 + m.M32;
}

inline void TransformRect(f32 left, f32 top, f32 w, f32 h, const Matrix3x2& m, f32& outX, f32& outY, f32& outW, f32& outH)
{
    TransformPoint(left, top, m, outX, outY);
    outW = w * m.M11;
    outH = h * m.M22;
    if (outW < 0)
    {
        outX += outW;
        outW = -outW;
    }
    if (outH < 0)
    {
        outY += outH;
        outH = -outH;
    }
}

inline bool IsTranslationOnly(const Matrix3x2& m) { return m.M11 == 1.0f && m.M12 == 0.0f && m.M21 == 0.0f && m.M22 == 1.0f; }

inline f32 SnapPhysical(f32 physical) { return floorf(physical + 0.5f); }

inline f32 SnapThickness(f32 logicalThickness, f32 scale) { return LoopUI::Max(1.0f, floorf(logicalThickness * scale + 0.5f)); }
