#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>

using u64 = uint64_t;
using u32 = uint32_t;
using u16 = uint16_t;
using i32 = int32_t;
using u8 = uint8_t;
using f32 = float;
using f64 = double;
using i64 = int64_t;
using i16 = int16_t;
using i8 = int8_t;
using SChar = char16_t;

#define LOOPUI_S(str) u##str

namespace LoopUI
{
    template <typename T, size_t N> constexpr size_t ArrayCount(const T (&)[N]) { return N; }

    inline constexpr f32 PI = 3.14159265f;
    inline constexpr f32 TWO_PI = 6.28318530f;
    inline constexpr f32 HALF_PI = 1.57079632f;
}

#ifndef LOOPUI_NO_SHORT_NAMES
#ifndef S
#define S(str) LOOPUI_S(str)
#endif
using byte = uint8_t;
inline constexpr f32 PI = LoopUI::PI;
inline constexpr f32 TWO_PI = LoopUI::TWO_PI;
inline constexpr f32 HALF_PI = LoopUI::HALF_PI;
#endif

struct Color
{
    u8 R;
    u8 G;
    u8 B;
    u8 A;

    constexpr Color() = default;
    constexpr Color(u8 r, u8 g, u8 b, u8 a = 255) : R(r), G(g), B(b), A(a) {}
    static constexpr Color Rgb(u32 rrggbb) { return Color((u8)(rrggbb >> 16), (u8)(rrggbb >> 8), (u8)rrggbb, 255); }
    static constexpr Color Rgba(u32 rrggbbaa) { return Color((u8)(rrggbbaa >> 24), (u8)(rrggbbaa >> 16), (u8)(rrggbbaa >> 8), (u8)rrggbbaa); }
    consteval Color(u32 rrggbb) : R((u8)(rrggbb >> 16)), G((u8)(rrggbb >> 8)), B((u8)rrggbb), A(255)
    {
        if (rrggbb > 0xFFFFFF) Color_HexTakesSixDigits_UseColorRgbaForAlpha();
    }

private:
    static void Color_HexTakesSixDigits_UseColorRgbaForAlpha() {}

public:

    constexpr bool operator==(Color other) const { return R == other.R && G == other.G && B == other.B && A == other.A; }

    constexpr bool operator!=(Color other) const { return !(*this == other); }

    constexpr Color WithOpacity(f32 opacity) const
    {
        u8 newAlpha = (u8)(255.0f * (opacity < 0.0f ? 0.0f : (opacity > 1.0f ? 1.0f : opacity)));
        return Color(R, G, B, newAlpha);
    }

    constexpr Color ScaleAlpha(f32 scale) const
    {
        f32 s = scale < 0.0f ? 0.0f : (scale > 1.0f ? 1.0f : scale);
        return Color(R, G, B, (u8)(A * s));
    }

    constexpr Color Brighten(i32 amount) const
    {
        return Color((u8)(R + amount > 255 ? 255 : (R + amount < 0 ? 0 : R + amount)),
            (u8)(G + amount > 255 ? 255 : (G + amount < 0 ? 0 : G + amount)),
            (u8)(B + amount > 255 ? 255 : (B + amount < 0 ? 0 : B + amount)), A);
    }

    constexpr Color Darken(f32 factor) const { return Color((u8)(R * factor), (u8)(G * factor), (u8)(B * factor), A); }

    static constexpr Color Lerp(Color a, Color b, f32 t)
    {
        if (t <= 0.0f) return a;
        if (t >= 1.0f) return b;
        return Color((u8)(a.R + (i32)((i32)b.R - (i32)a.R) * t), (u8)(a.G + (i32)((i32)b.G - (i32)a.G) * t),
            (u8)(a.B + (i32)((i32)b.B - (i32)a.B) * t), (u8)(a.A + (i32)((i32)b.A - (i32)a.A) * t));
    }

    constexpr i32 Luminance() const { return (299 * (i32)R + 587 * (i32)G + 114 * (i32)B) / 1000; }
};

struct Matrix3x2
{
    f32 M11 = 1.0f;
    f32 M12 = 0.0f;
    f32 M21 = 0.0f;
    f32 M22 = 1.0f;
    f32 M31 = 0.0f;
    f32 M32 = 0.0f;

    Matrix3x2 operator*(const Matrix3x2& b) const
    {
        return {
            M11 * b.M11 + M12 * b.M21,
            M11 * b.M12 + M12 * b.M22,
            M21 * b.M11 + M22 * b.M21,
            M21 * b.M12 + M22 * b.M22,
            M31 * b.M11 + M32 * b.M21 + b.M31,
            M31 * b.M12 + M32 * b.M22 + b.M32,
        };
    }

    static Matrix3x2 Translation(f32 x, f32 y) { return { 1.0f, 0.0f, 0.0f, 1.0f, x, y }; }

    static Matrix3x2 Scale(f32 sx, f32 sy) { return { sx, 0.0f, 0.0f, sy, 0.0f, 0.0f }; }
};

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

constexpr u16 EdgeAuto = UINT16_MAX;
constexpr i32 InsetAuto = INT32_MIN;

enum class PixelSpace : u8
{
    Logical,
    Physical,
};

template <PixelSpace> struct EdgesIn
{
    u16 Left = 0, Top = 0, Right = 0, Bottom = 0;

    constexpr EdgesIn() = default;
    constexpr EdgesIn(u16 all) : Left(all), Top(all), Right(all), Bottom(all) {}
    constexpr EdgesIn(u16 vertical, u16 horizontal) : Left(horizontal), Top(vertical), Right(horizontal), Bottom(vertical) {}
    constexpr EdgesIn(u16 top, u16 horizontal, u16 bottom) : Left(horizontal), Top(top), Right(horizontal), Bottom(bottom) {}
    constexpr EdgesIn(u16 top, u16 right, u16 bottom, u16 left) : Left(left), Top(top), Right(right), Bottom(bottom) {}

    constexpr bool Any() const { return (Left | Top | Right | Bottom) != 0; }
};

template <PixelSpace> struct CornersIn
{
    u16 TopLeft = 0, TopRight = 0, BottomRight = 0, BottomLeft = 0;

    constexpr CornersIn() = default;
    constexpr CornersIn(u16 all) : TopLeft(all), TopRight(all), BottomRight(all), BottomLeft(all) {}
    constexpr CornersIn(u16 tl, u16 tr, u16 br, u16 bl) : TopLeft(tl), TopRight(tr), BottomRight(br), BottomLeft(bl) {}

    constexpr bool Any() const { return (TopLeft | TopRight | BottomRight | BottomLeft) != 0; }
};

template <PixelSpace> struct InsetIn
{
    i32 Left = InsetAuto, Top = InsetAuto, Right = InsetAuto, Bottom = InsetAuto;

    constexpr InsetIn() = default;
    constexpr InsetIn(i32 all) : Left(all), Top(all), Right(all), Bottom(all) {}
    constexpr InsetIn(i32 vertical, i32 horizontal) : Left(horizontal), Top(vertical), Right(horizontal), Bottom(vertical) {}
    constexpr InsetIn(i32 top, i32 horizontal, i32 bottom) : Left(horizontal), Top(top), Right(horizontal), Bottom(bottom) {}
    constexpr InsetIn(i32 top, i32 right, i32 bottom, i32 left) : Left(left), Top(top), Right(right), Bottom(bottom) {}
};

namespace Logical
{
    struct Point
    {
        f32 X;
        f32 Y;
    };

    struct Size
    {
        u32 Width;
        u32 Height;
    };

    struct Rect
    {
        f32 Left;
        f32 Top;
        f32 Right;
        f32 Bottom;
    };

    using Edges = EdgesIn<PixelSpace::Logical>;
    using Corners = CornersIn<PixelSpace::Logical>;
    using Inset = InsetIn<PixelSpace::Logical>;
}

namespace Physical
{
    struct Point
    {
        i32 X;
        i32 Y;
    };

    struct Size
    {
        u32 Width;
        u32 Height;
    };

    struct Rect
    {
        i32 Left;
        i32 Top;
        i32 Right;
        i32 Bottom;
    };

    struct RectF
    {
        f32 Left;
        f32 Top;
        f32 Right;
        f32 Bottom;
    };

    struct Offset
    {
        i32 X = 0;
        i32 Y = 0;

        constexpr Offset operator+(Offset other) const { return { X + other.X, Y + other.Y }; }
        constexpr Offset operator-() const { return { -X, -Y }; }
    };

    struct Transform
    {
        f32 TranslateX = 0.0f;
        f32 TranslateY = 0.0f;
        f32 ScaleX = 1.0f;
        f32 ScaleY = 1.0f;

        Transform operator*(const Transform& other) const
        {
            return { ScaleX * other.TranslateX + TranslateX, ScaleY * other.TranslateY + TranslateY, ScaleX * other.ScaleX,
                ScaleY * other.ScaleY };
        }

        bool HasScale() const { return ScaleX != 1.0f || ScaleY != 1.0f; }
        bool HasTranslation() const { return TranslateX != 0.0f || TranslateY != 0.0f; }
        bool IsIdentity() const { return !HasScale() && !HasTranslation(); }
    };

    using Edges = EdgesIn<PixelSpace::Physical>;
    using Corners = CornersIn<PixelSpace::Physical>;
    using Inset = InsetIn<PixelSpace::Physical>;
}

inline f32 RoundToPixel(f32 physical) { return floorf(physical + 0.5f); }

inline f32 ToPhysical(f32 logical, f32 scale) { return logical * scale; }

inline i32 ToPhysical(i32 logical, f32 scale)
{
    if (logical == 0 || scale == 1.0f) return logical;
    const f64 magnitude = floor(fabs((f64)logical * scale) + 0.5);
    const i32 pixels = magnitude < 1.0 ? 1 : (magnitude > INT32_MAX ? INT32_MAX : (i32)magnitude);
    return logical < 0 ? -pixels : pixels;
}

inline u32 ToPhysical(u32 logical, f32 scale)
{
    if (logical == 0 || scale == 1.0f) return logical;
    const f64 pixels = floor((f64)logical * scale + 0.5);
    return pixels < 1.0 ? 1u : (pixels >= UINT32_MAX ? UINT32_MAX : (u32)pixels);
}

inline u16 ToPhysical(u16 logical, f32 scale)
{
    if (logical == EdgeAuto) return EdgeAuto;
    const u32 pixels = ToPhysical((u32)logical, scale);
    return pixels >= EdgeAuto ? (u16)(EdgeAuto - 1) : (u16)pixels;
}

inline Physical::Edges ToPhysical(Logical::Edges edges, f32 scale)
{
    return { ToPhysical(edges.Top, scale), ToPhysical(edges.Right, scale), ToPhysical(edges.Bottom, scale), ToPhysical(edges.Left, scale) };
}

inline Physical::Corners ToPhysical(Logical::Corners corners, f32 scale)
{
    return { ToPhysical(corners.TopLeft, scale), ToPhysical(corners.TopRight, scale), ToPhysical(corners.BottomRight, scale),
        ToPhysical(corners.BottomLeft, scale) };
}

inline Physical::Inset ToPhysical(Logical::Inset inset, f32 scale)
{
    const auto side = [scale](i32 value) { return value == InsetAuto ? InsetAuto : ToPhysical(value, scale); };
    return { side(inset.Top), side(inset.Right), side(inset.Bottom), side(inset.Left) };
}

inline Physical::Size ToPhysical(Logical::Size size, f32 scale) { return { ToPhysical(size.Width, scale), ToPhysical(size.Height, scale) }; }

inline Physical::Point ToPhysical(Logical::Point point, f32 scale)
{
    return { (i32)RoundToPixel(point.X * scale), (i32)RoundToPixel(point.Y * scale) };
}

inline Physical::Rect ToPhysical(Logical::Rect rect, f32 scale)
{
    return { (i32)RoundToPixel(rect.Left * scale), (i32)RoundToPixel(rect.Top * scale), (i32)RoundToPixel(rect.Right * scale),
        (i32)RoundToPixel(rect.Bottom * scale) };
}

inline f32 ToLogical(f32 physical, f32 scale) { return physical / scale; }

inline Logical::Point ToLogical(Physical::Point point, f32 scale) { return { (f32)point.X / scale, (f32)point.Y / scale }; }

inline Logical::Rect ToLogical(Physical::Rect rect, f32 scale)
{
    return { (f32)rect.Left / scale, (f32)rect.Top / scale, (f32)rect.Right / scale, (f32)rect.Bottom / scale };
}

inline bool PointInRect(Physical::Point point, Physical::Rect rect)
{
    return point.X >= rect.Left && point.X < rect.Right && point.Y >= rect.Top && point.Y < rect.Bottom;
}

inline Physical::Point TransformPoint(Physical::Point point, Physical::Transform transform)
{
    return { point.X + (i32)roundf(transform.TranslateX), point.Y + (i32)roundf(transform.TranslateY) };
}

inline Physical::Point TransformPoint(Physical::Point point, Physical::Offset offset) { return { point.X + offset.X, point.Y + offset.Y }; }

inline bool RectIntersects(Physical::Rect a, Physical::Rect b)
{
    return !(a.Right <= b.Left || a.Left >= b.Right || a.Bottom <= b.Top || a.Top >= b.Bottom);
}

inline Physical::Rect RectIntersection(Physical::Rect a, Physical::Rect b)
{
    const Physical::Rect result = { a.Left > b.Left ? a.Left : b.Left, a.Top > b.Top ? a.Top : b.Top,
        a.Right < b.Right ? a.Right : b.Right, a.Bottom < b.Bottom ? a.Bottom : b.Bottom };
    return result.Left < result.Right && result.Top < result.Bottom ? result : Physical::Rect{};
}

inline Physical::Rect TransformRect(Physical::Rect rect, Physical::Transform transform)
{
    return { rect.Left + (i32)floorf(transform.TranslateX), rect.Top + (i32)floorf(transform.TranslateY),
        rect.Right + (i32)ceilf(transform.TranslateX), rect.Bottom + (i32)ceilf(transform.TranslateY) };
}

inline Physical::Rect TransformRect(Physical::Rect rect, Physical::Offset offset)
{
    return { rect.Left + offset.X, rect.Top + offset.Y, rect.Right + offset.X, rect.Bottom + offset.Y };
}

template <typename T> struct Opt
{
    T Value;
    u8 Set;

    constexpr Opt() : Value(), Set(0) {}
    constexpr Opt(const T& v) : Value(v), Set(1) {}

    constexpr explicit operator bool() const { return Set; }
    constexpr bool operator==(const Opt& other) const { return Set == other.Set && (!Set || Value == other.Value); }
    constexpr const T* operator->() const { return &Value; }
    constexpr T* operator->() { return &Value; }
    constexpr const T& operator*() const { return Value; }
    constexpr T& operator*() { return Value; }
    constexpr const T& Or(const T& fallback) const { return Set ? Value : fallback; }
    constexpr Opt Or(const Opt& fallback) const { return Set ? *this : fallback; }
};
