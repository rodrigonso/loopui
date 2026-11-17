#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sarray.h"

namespace Renderer
{
    enum class PathCommandKind : u8
    {
        MoveTo,
        LineTo,
        QuadraticTo,
        CubicTo,
        Arc,
        ArcTo,
        Close,
    };

    struct PathCommand
    {
        PathCommandKind Kind = PathCommandKind::MoveTo;
        f32 X1 = 0.0f;
        f32 Y1 = 0.0f;
        f32 X2 = 0.0f;
        f32 Y2 = 0.0f;
        f32 X3 = 0.0f;
        f32 Y3 = 0.0f;
        f32 X4 = 0.0f;
        f32 Y4 = 0.0f;
    };

    enum class PathFillRule : u8
    {
        NonZero,
        EvenOdd,
    };

    enum class PathStrokeJoin : u8
    {
        Miter,
        Bevel,
        Round,
    };

    enum class PathStrokeCap : u8
    {
        Butt,
        Square,
        Round,
    };

    struct PathStrokeStyle
    {
        Color StrokeColor = {};
        f32 Width = 1.0f;
        f32 MiterLimit = 4.0f;
        PathStrokeJoin Join = PathStrokeJoin::Miter;
        PathStrokeCap Cap = PathStrokeCap::Butt;

        // Applies only when the transform contains translation without rotation or scale.
        u8 AlignToPixelGrid : 1 = false;
    };

    struct PathStyle
    {
        Opt<Color> FillColor = {};
        Opt<PathStrokeStyle> StrokeStyle = {};
        PathFillRule FillRule = PathFillRule::NonZero;

        PathStyle& Fill(Color color);
        PathStyle& Stroke(Color color, f32 width = 1.0f);
        PathStyle& AlignStrokeToPixelGrid(bool align = true);
        PathStyle& Join(PathStrokeJoin join);
        PathStyle& Cap(PathStrokeCap cap);
        PathStyle& MiterLimit(f32 limit);
        PathStyle& Rule(PathFillRule rule);
    };

    struct PathView
    {
        const PathCommand* Commands = nullptr;
        u32 CommandCount = 0;
    };

    struct PathBuilder
    {
        explicit PathBuilder(SArena* arena, u32 initialCapacity = 16);

        PathBuilder& MoveTo(f32 x, f32 y);
        PathBuilder& LineTo(f32 x, f32 y);
        PathBuilder& QuadraticTo(f32 controlX, f32 controlY, f32 x, f32 y);
        PathBuilder& CubicTo(f32 control1X, f32 control1Y, f32 control2X, f32 control2Y, f32 x, f32 y);
        PathBuilder& Arc(f32 centerX, f32 centerY, f32 radiusX, f32 radiusY, f32 startRadians, f32 sweepRadians);
        PathBuilder& ArcTo(f32 x1, f32 y1, f32 x2, f32 y2, f32 radius);
        PathBuilder& Close();
        PathView View() const;

      private:
        SArray<PathCommand> Commands;
        f32 CurrentX = 0.0f;
        f32 CurrentY = 0.0f;
        f32 SubpathStartX = 0.0f;
        f32 SubpathStartY = 0.0f;
        bool HasCurrent = false;
        bool HasOpenSubpath = false;
    };
}
