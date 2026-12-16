#pragma once
#include <math.h>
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
    inline constexpr f32 PI = 3.14159265f;
    inline constexpr f32 TWO_PI = 6.28318530f;
    inline constexpr f32 HALF_PI = 1.57079632f;
}

// Consumers embedding LoopUI alongside `using namespace std;` or custom `S`/`PI`/`min`/`max`
// identifiers can define LOOPUI_NO_SHORT_NAMES before including LoopUI headers.
#ifndef LOOPUI_NO_SHORT_NAMES
#ifndef S
#define S(str) LOOPUI_S(str)
#endif
using byte = uint8_t;
inline constexpr f32 PI = LoopUI::PI;
inline constexpr f32 TWO_PI = LoopUI::TWO_PI;
inline constexpr f32 HALF_PI = LoopUI::HALF_PI;
#endif

struct Rect32
{
    i32 Left;
    i32 Top;
    i32 Right;
    i32 Bottom;
};

struct Rect32f
{
    f32 Left;
    f32 Top;
    f32 Right;
    f32 Bottom;
};

struct Size16
{
    u16 Width;
    u16 Height;
};

struct Size32
{
    u32 Width;
    u32 Height;
};

struct Point32
{
    i32 X;
    i32 Y;
};

struct Edges
{
    u16 Left = 0, Top = 0, Right = 0, Bottom = 0;

    constexpr Edges() = default;
    constexpr Edges(u16 all) : Left(all), Top(all), Right(all), Bottom(all) {}
    constexpr Edges(u16 vertical, u16 horizontal) : Left(horizontal), Top(vertical), Right(horizontal), Bottom(vertical) {}
    constexpr Edges(u16 top, u16 horizontal, u16 bottom) : Left(horizontal), Top(top), Right(horizontal), Bottom(bottom) {}
    constexpr Edges(u16 top, u16 right, u16 bottom, u16 left) : Left(left), Top(top), Right(right), Bottom(bottom) {}
};

struct Corners
{
    u16 TopLeft = 0, TopRight = 0, BottomRight = 0, BottomLeft = 0;

    constexpr Corners() = default;
    constexpr Corners(u16 all) : TopLeft(all), TopRight(all), BottomRight(all), BottomLeft(all) {}
    constexpr Corners(u16 tl, u16 tr, u16 br, u16 bl) : TopLeft(tl), TopRight(tr), BottomRight(br), BottomLeft(bl) {}
};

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
    // Color(0xRRGGBB): six hex digits, opaque. More than six don't compile, since an integer can't
    // say whether 0xFF000080 is red at half alpha or alpha first; that is Color::Rgba.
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

struct Transform32
{
    f32 TranslateX = 0.0f;
    f32 TranslateY = 0.0f;
    f32 ScaleX = 1.0f;
    f32 ScaleY = 1.0f;

    Transform32 operator*(const Transform32& other) const
    {
        return { ScaleX * other.TranslateX + TranslateX, ScaleY * other.TranslateY + TranslateY, ScaleX * other.ScaleX,
            ScaleY * other.ScaleY };
    }

    bool HasScale() const { return ScaleX != 1.0f || ScaleY != 1.0f; }
    bool HasTranslation() const { return TranslateX != 0.0f || TranslateY != 0.0f; }
    bool IsIdentity() const { return !HasScale() && !HasTranslation(); }
};

struct ScrollOffset
{
    i32 TranslateX = 0;
    i32 TranslateY = 0;

    constexpr ScrollOffset operator+(ScrollOffset other) const { return { TranslateX + other.TranslateX, TranslateY + other.TranslateY }; }
};

struct Matrix3x2
{
    f32 M11 = 1.0f;
    f32 M12 = 0.0f;
    f32 M21 = 0.0f;
    f32 M22 = 1.0f;
    f32 M31 = 0.0f;
    f32 M32 = 0.0f;

    constexpr bool operator==(const Matrix3x2&) const = default;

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

    static Matrix3x2 Rotation(f32 radians)
    {
        const f32 c = cosf(radians);
        const f32 s = sinf(radians);
        return { c, s, -s, c, 0, 0 };
    }
};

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
