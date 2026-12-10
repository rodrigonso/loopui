#include "loopui/pch.h"
#include "loopui/platform/renderer/path_internal.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>

namespace Renderer
{
    namespace
    {
        constexpr f32 c_flatness = 0.25f;
        constexpr f32 c_duplicateDistanceSquared = 0.00000001f;
        constexpr f32 c_arcEpsilon = 0.000001f;
        // Keeps left/right stroke boundaries distinct and round caps/joins well-formed
        // when the 1 px AA fringe consumes the full nominal stroke width (<= 1 px).
        constexpr f32 c_minCoreHalfWidth = 0.005f;
        constexpr u32 c_maxArcSegments = 16384;
        constexpr u32 c_maxCurveSegments = 16384;
        constexpr u32 c_maxCurveDepth = 24;

        struct Point
        {
            f32 X;
            f32 Y;
        };

        struct Contour
        {
            SArray<Point> Points;
            bool Closed = false;
        };

        struct ArcToGeometry
        {
            bool IsArc = false;
            Point TangentStart = {};
            Point TangentEnd = {};
            Point Center = {};
            f32 SweepRadians = 0.0f;
        };

        struct Edge
        {
            f64 MinYDouble;
            f64 XAtMinYDouble;
            f64 DxDyDouble;
            f32 DxDy;
            i32 Winding;
            u32 CurrentSpan = UINT32_MAX;
            u8 Active : 1 = false;
        };

        struct EdgeEvent
        {
            f32 Y;
            u32 EdgeIndex;
            bool Starts;
        };

        inline bool IsFinite(f32 value) { return isfinite(value); }

        inline bool AreFinite(f32 a, f32 b) { return IsFinite(a) && IsFinite(b); }

        inline bool AreFinite(f32 a, f32 b, f32 c, f32 d) { return AreFinite(a, b) && AreFinite(c, d); }

        inline bool AreFinite(f32 a, f32 b, f32 c, f32 d, f32 e) { return AreFinite(a, b, c, d) && IsFinite(e); }

        inline bool AreFinite(f32 a, f32 b, f32 c, f32 d, f32 e, f32 f) { return AreFinite(a, b, c, d) && AreFinite(e, f); }

        inline Point Add(Point a, Point b) { return { a.X + b.X, a.Y + b.Y }; }

        inline Point Subtract(Point a, Point b) { return { a.X - b.X, a.Y - b.Y }; }

        inline Point Multiply(Point p, f32 scalar) { return { p.X * scalar, p.Y * scalar }; }

        inline f32 Dot(Point a, Point b) { return a.X * b.X + a.Y * b.Y; }

        inline f32 Cross(Point a, Point b) { return a.X * b.Y - a.Y * b.X; }

        inline f32 LengthSquared(Point p) { return Dot(p, p); }

        inline f32 Clamp(f32 value, f32 minimum, f32 maximum) { return value < minimum ? minimum : (value > maximum ? maximum : value); }

        inline f32 ClampUnit(f32 value) { return Clamp(value, 0.0f, 1.0f); }

        bool CheckedAdd(u32 a, u32 b, u32* out)
        {
            if (a > UINT32_MAX - b) return false;
            *out = a + b;
            return true;
        }

        bool CheckedMultiply(u32 a, u32 b, u32* out)
        {
            if (a != 0 && b > UINT32_MAX / a) return false;
            *out = a * b;
            return true;
        }

        template <typename T> bool EnsureArrayCapacity(SArray<T>* array, u32 required)
        {
            if (!array || !array->Data || required <= array->Capacity) return array != nullptr;
            if ((size_t)required > SIZE_MAX / sizeof(T)) return false;

            u32 capacity = array->Capacity > 0 ? array->Capacity : 16;
            while (capacity < required)
            {
                if (capacity > UINT32_MAX / 2)
                {
                    capacity = required;
                    break;
                }
                capacity *= 2;
            }
            SArray_Reserve(array, capacity);
            return array->Capacity >= required;
        }

        bool Normalize(Point value, Point* out)
        {
            const f32 lengthSquared = LengthSquared(value);
            if (!IsFinite(lengthSquared) || lengthSquared <= c_arcEpsilon * c_arcEpsilon)
            {
                return false;
            }

            const f32 inverseLength = 1.0f / sqrtf(lengthSquared);
            out->X = value.X * inverseLength;
            out->Y = value.Y * inverseLength;
            return AreFinite(out->X, out->Y);
        }

        bool TransformToPhysical(Point source, const Matrix3x2& transform, f32 dpiScale, Point* out)
        {
            const f32 logicalX = source.X * transform.M11 + source.Y * transform.M21 + transform.M31;
            const f32 logicalY = source.X * transform.M12 + source.Y * transform.M22 + transform.M32;
            out->X = logicalX * dpiScale;
            out->Y = logicalY * dpiScale;
            return AreFinite(out->X, out->Y);
        }

        void AppendPoint(Contour* contour, Point point)
        {
            Point* last = SArray_Last(&contour->Points);
            if (last && LengthSquared(Subtract(*last, point)) <= c_duplicateDistanceSquared)
            {
                return;
            }
            SArray_Push(&contour->Points, point);
        }

        void AppendPoint(SArray<Point>* points, Point point)
        {
            Point* last = SArray_Last(points);
            if (last && LengthSquared(Subtract(*last, point)) <= c_duplicateDistanceSquared)
            {
                return;
            }
            SArray_Push(points, point);
        }

        Contour* BeginContour(SArray<Contour>* contours, SArena* arena, Point first, u32 initialPointCapacity)
        {
            Contour contour = {};
            contour.Points = SArray_Make<Point>(arena, initialPointCapacity);
            SArray_Push(&contour.Points, first);
            return SArray_Push(contours, contour);
        }

        f32 DistanceToChordSquared(Point point, Point start, Point end)
        {
            const Point chord = Subtract(end, start);
            const f32 chordLengthSquared = LengthSquared(chord);
            if (chordLengthSquared <= c_arcEpsilon * c_arcEpsilon)
            {
                return LengthSquared(Subtract(point, start));
            }

            const f32 projection = Clamp(Dot(Subtract(point, start), chord) / chordLengthSquared, 0.0f, 1.0f);
            return LengthSquared(Subtract(point, Add(start, Multiply(chord, projection))));
        }

        bool FlattenQuadratic(Contour* contour, Point p0, Point p1, Point p2)
        {
            struct Work
            {
                Point P0;
                Point P1;
                Point P2;
                u32 Depth;
            };

            Work stack[c_maxCurveDepth + 2] = {};
            u32 stackCount = 1;
            u32 emittedSegments = 0;
            stack[0] = { p0, p1, p2, 0 };
            const f32 toleranceSquared = c_flatness * c_flatness;

            while (stackCount > 0)
            {
                const Work current = stack[--stackCount];
                if (current.Depth >= c_maxCurveDepth || DistanceToChordSquared(current.P1, current.P0, current.P2) <= toleranceSquared)
                {
                    if (++emittedSegments > c_maxCurveSegments)
                    {
                        return false;
                    }
                    AppendPoint(contour, current.P2);
                    continue;
                }

                const Point p01 = Multiply(Add(current.P0, current.P1), 0.5f);
                const Point p12 = Multiply(Add(current.P1, current.P2), 0.5f);
                const Point midpoint = Multiply(Add(p01, p12), 0.5f);

                stack[stackCount++] = { midpoint, p12, current.P2, current.Depth + 1 };
                stack[stackCount++] = { current.P0, p01, midpoint, current.Depth + 1 };
            }
            return true;
        }

        bool FlattenCubic(Contour* contour, Point p0, Point p1, Point p2, Point p3)
        {
            struct Work
            {
                Point P0;
                Point P1;
                Point P2;
                Point P3;
                u32 Depth;
            };

            Work stack[c_maxCurveDepth + 2] = {};
            u32 stackCount = 1;
            u32 emittedSegments = 0;
            stack[0] = { p0, p1, p2, p3, 0 };
            const f32 toleranceSquared = c_flatness * c_flatness;

            while (stackCount > 0)
            {
                const Work current = stack[--stackCount];
                if (current.Depth >= c_maxCurveDepth
                    || (DistanceToChordSquared(current.P1, current.P0, current.P3) <= toleranceSquared
                        && DistanceToChordSquared(current.P2, current.P0, current.P3) <= toleranceSquared))
                {
                    if (++emittedSegments > c_maxCurveSegments)
                    {
                        return false;
                    }
                    AppendPoint(contour, current.P3);
                    continue;
                }

                const Point p01 = Multiply(Add(current.P0, current.P1), 0.5f);
                const Point p12 = Multiply(Add(current.P1, current.P2), 0.5f);
                const Point p23 = Multiply(Add(current.P2, current.P3), 0.5f);
                const Point p012 = Multiply(Add(p01, p12), 0.5f);
                const Point p123 = Multiply(Add(p12, p23), 0.5f);
                const Point midpoint = Multiply(Add(p012, p123), 0.5f);

                stack[stackCount++] = { midpoint, p123, p23, current.P3, current.Depth + 1 };
                stack[stackCount++] = { current.P0, p01, p012, midpoint, current.Depth + 1 };
            }
            return true;
        }

        f32 MaximumPhysicalEllipseRadius(f32 radiusX, f32 radiusY, const Matrix3x2& transform, f32 dpiScale)
        {
            const Point axisX = { radiusX * transform.M11 * dpiScale, radiusX * transform.M12 * dpiScale };
            const Point axisY = { radiusY * transform.M21 * dpiScale, radiusY * transform.M22 * dpiScale };
            return sqrtf(LengthSquared(axisX) + LengthSquared(axisY));
        }

        struct ArcStepCache
        {
            f32 Radius = -1.0f;
            f32 MaximumStep = TWO_PI;

            f32 Get(f32 radius)
            {
                if (radius == Radius)
                {
                    return MaximumStep;
                }
                Radius = radius;
                MaximumStep = radius > c_flatness ? 2.0f * acosf(Clamp(1.0f - c_flatness / radius, -1.0f, 1.0f)) : TWO_PI;
                return MaximumStep;
            }
        };

        bool AppendArc(Contour* contour, ArcStepCache* stepCache, Point center, f32 radiusX, f32 radiusY, f32 startCos, f32 startSin,
            f32 sweepRadians, const Matrix3x2& transform, f32 dpiScale)
        {
            const f32 maximumRadius = MaximumPhysicalEllipseRadius(radiusX, radiusY, transform, dpiScale);
            if (!IsFinite(maximumRadius))
            {
                return false;
            }

            const f32 absoluteSweep = fabsf(sweepRadians);
            if (absoluteSweep <= c_arcEpsilon)
            {
                return true;
            }

            const f32 maximumStep = stepCache->Get(maximumRadius);
            if (!IsFinite(maximumStep) || maximumStep <= c_arcEpsilon)
            {
                return false;
            }

            const f32 segmentCountFloat = ceilf(absoluteSweep / maximumStep);
            if (!IsFinite(segmentCountFloat) || segmentCountFloat > (f32)c_maxArcSegments)
            {
                return false;
            }

            const u32 segmentCount = (u32)(segmentCountFloat < 1.0f ? 1.0f : segmentCountFloat);
            const f32 step = sweepRadians / (f32)segmentCount;
            const f32 stepCos = cosf(step);
            const f32 stepSin = sinf(step);
            f32 currentCos = startCos;
            f32 currentSin = startSin;

            for (u32 i = 1; i <= segmentCount; i++)
            {
                const f32 nextCos = currentCos * stepCos - currentSin * stepSin;
                const f32 nextSin = currentSin * stepCos + currentCos * stepSin;
                currentCos = nextCos;
                currentSin = nextSin;
                if ((i & 31u) == 0 && i != segmentCount)
                {
                    const f32 lengthSquared = currentCos * currentCos + currentSin * currentSin;
                    if (!IsFinite(lengthSquared) || lengthSquared <= c_arcEpsilon)
                    {
                        return false;
                    }
                    const f32 inverseLength = 1.0f / sqrtf(lengthSquared);
                    currentCos *= inverseLength;
                    currentSin *= inverseLength;
                }
                const Point source = {
                    center.X + radiusX * currentCos,
                    center.Y + radiusY * currentSin,
                };

                Point physical = {};
                if (!TransformToPhysical(source, transform, dpiScale, &physical))
                {
                    return false;
                }
                AppendPoint(contour, physical);
            }
            return true;
        }

        bool ComputeArcTo(Point p0, Point p1, Point p2, f32 radius, ArcToGeometry* out)
        {
            *out = {};
            out->TangentStart = p1;
            out->TangentEnd = p1;

            Point backwards = {};
            Point forwards = {};
            if (!Normalize(Subtract(p0, p1), &backwards) || !Normalize(Subtract(p2, p1), &forwards))
            {
                return true;
            }

            const Point incoming = Multiply(backwards, -1.0f);
            const f32 turn = Cross(incoming, forwards);
            const f32 oppositeDot = Clamp(Dot(backwards, forwards), -1.0f, 1.0f);
            if (fabsf(turn) <= c_arcEpsilon || oppositeDot <= -1.0f + c_arcEpsilon)
            {
                return true;
            }

            const f32 tangentDenominator = sqrtf((1.0f - oppositeDot) / (1.0f + oppositeDot));
            const f32 sinHalfAngle = sqrtf((1.0f - oppositeDot) * 0.5f);
            Point bisector = {};
            if (!IsFinite(tangentDenominator) || tangentDenominator <= c_arcEpsilon || sinHalfAngle <= c_arcEpsilon
                || !Normalize(Add(backwards, forwards), &bisector))
            {
                return true;
            }

            const f32 tangentDistance = radius / tangentDenominator;
            out->TangentStart = Add(p1, Multiply(backwards, tangentDistance));
            out->TangentEnd = Add(p1, Multiply(forwards, tangentDistance));
            out->Center = Add(p1, Multiply(bisector, radius / sinHalfAngle));
            if (!AreFinite(out->TangentStart.X, out->TangentStart.Y, out->TangentEnd.X, out->TangentEnd.Y, out->Center.X, out->Center.Y))
            {
                return false;
            }

            out->SweepRadians = atan2f(turn, -oppositeDot);
            out->IsArc = IsFinite(out->SweepRadians);
            return out->IsArc;
        }

        bool ValidateTransform(const Matrix3x2& transform, f32 dpiScale)
        {
            return AreFinite(transform.M11, transform.M12, transform.M21, transform.M22, transform.M31, transform.M32) && IsFinite(dpiScale)
                   && dpiScale > 0.0f;
        }

        bool FlattenPath(SArena* arena, PathView path, const Matrix3x2& transform, f32 dpiScale, SArray<Contour>* contours)
        {
            u32 estimatedContourCount = 0;
            for (u32 i = 0; i < path.CommandCount; i++)
            {
                if (path.Commands[i].Kind == PathCommandKind::MoveTo)
                {
                    estimatedContourCount++;
                }
            }
            if (estimatedContourCount == 0) estimatedContourCount = 1;
            const u32 estimatedPointsPerContour = max(8u, path.CommandCount / estimatedContourCount + 1);
            *contours = SArray_Make<Contour>(arena, estimatedContourCount);

            bool hasCurrent = false;
            Point current = {};
            Point subpathStart = {};
            u32 contourIndex = UINT32_MAX;
            ArcStepCache arcStepCache = {};

            auto startContour = [&](Point source) -> bool
            {
                Point physical = {};
                if (!TransformToPhysical(source, transform, dpiScale, &physical))
                {
                    return false;
                }

                BeginContour(contours, arena, physical, estimatedPointsPerContour);
                contourIndex = contours->Count - 1;
                current = source;
                subpathStart = source;
                hasCurrent = true;
                return true;
            };

            auto ensureOpenContour = [&]() -> bool
            {
                if (!hasCurrent)
                {
                    return false;
                }

                if (contourIndex == UINT32_MAX || contours->Data[contourIndex].Closed)
                {
                    return startContour(current);
                }
                return true;
            };

            auto appendSourcePoint = [&](Point source) -> bool
            {
                Point physical = {};
                if (!TransformToPhysical(source, transform, dpiScale, &physical))
                {
                    return false;
                }

                AppendPoint(&contours->Data[contourIndex], physical);
                return true;
            };

            for (u32 i = 0; i < path.CommandCount; i++)
            {
                const PathCommand& command = path.Commands[i];
                switch (command.Kind)
                {
                case PathCommandKind::MoveTo:
                {
                    if (!AreFinite(command.X1, command.Y1) || !startContour({ command.X1, command.Y1 }))
                    {
                        return false;
                    }
                    break;
                }
                case PathCommandKind::LineTo:
                {
                    if (!AreFinite(command.X1, command.Y1) || !ensureOpenContour() || !appendSourcePoint({ command.X1, command.Y1 }))
                    {
                        return false;
                    }
                    current = { command.X1, command.Y1 };
                    break;
                }
                case PathCommandKind::QuadraticTo:
                {
                    if (!AreFinite(command.X1, command.Y1, command.X2, command.Y2) || !ensureOpenContour())
                    {
                        return false;
                    }
                    Point p0 = {};
                    Point p1 = {};
                    Point p2 = {};
                    if (!TransformToPhysical(current, transform, dpiScale, &p0)
                        || !TransformToPhysical({ command.X1, command.Y1 }, transform, dpiScale, &p1)
                        || !TransformToPhysical({ command.X2, command.Y2 }, transform, dpiScale, &p2))
                    {
                        return false;
                    }

                    if (!FlattenQuadratic(&contours->Data[contourIndex], p0, p1, p2))
                    {
                        return false;
                    }
                    current = { command.X2, command.Y2 };
                    break;
                }
                case PathCommandKind::CubicTo:
                {
                    if (!AreFinite(command.X1, command.Y1, command.X2, command.Y2, command.X3, command.Y3) || !ensureOpenContour())
                    {
                        return false;
                    }
                    Point p0 = {};
                    Point p1 = {};
                    Point p2 = {};
                    Point p3 = {};
                    if (!TransformToPhysical(current, transform, dpiScale, &p0)
                        || !TransformToPhysical({ command.X1, command.Y1 }, transform, dpiScale, &p1)
                        || !TransformToPhysical({ command.X2, command.Y2 }, transform, dpiScale, &p2)
                        || !TransformToPhysical({ command.X3, command.Y3 }, transform, dpiScale, &p3))
                    {
                        return false;
                    }

                    if (!FlattenCubic(&contours->Data[contourIndex], p0, p1, p2, p3))
                    {
                        return false;
                    }
                    current = { command.X3, command.Y3 };
                    break;
                }
                case PathCommandKind::Arc:
                {
                    if (!AreFinite(command.X1, command.Y1, command.X2, command.Y2, command.X3, command.Y3)
                        || !AreFinite(command.X4, command.Y4) || command.X2 <= 0.0f || command.Y2 <= 0.0f)
                    {
                        return false;
                    }

                    const Point center = { command.X1, command.Y1 };
                    const Point arcStart = {
                        center.X + command.X2 * command.X4,
                        center.Y + command.Y2 * command.Y4,
                    };
                    if (!AreFinite(arcStart.X, arcStart.Y))
                    {
                        return false;
                    }
                    if (!hasCurrent)
                    {
                        if (!startContour(arcStart))
                        {
                            return false;
                        }
                    }
                    else if (!ensureOpenContour() || !appendSourcePoint(arcStart))
                    {
                        return false;
                    }

                    if (!AppendArc(&contours->Data[contourIndex], &arcStepCache, center, command.X2, command.Y2, command.X4, command.Y4,
                            command.Y3, transform, dpiScale))
                    {
                        return false;
                    }
                    current = {
                        center.X + command.X2 * cosf(command.X3 + command.Y3),
                        center.Y + command.Y2 * sinf(command.X3 + command.Y3),
                    };

                    if (!AreFinite(current.X, current.Y))
                    {
                        return false;
                    }
                    break;
                }
                case PathCommandKind::ArcTo:
                {
                    if (!AreFinite(command.X1, command.Y1, command.X2, command.Y2, command.X3, command.Y3) || !IsFinite(command.X4)
                        || !ensureOpenContour())
                    {
                        return false;
                    }
                    const Point tangentStart = { command.X1, command.Y1 };
                    const Point center = { command.X2, command.Y2 };
                    const Point tangentEnd = { command.X3, command.Y3 };
                    if (!appendSourcePoint(tangentStart))
                    {
                        return false;
                    }

                    if (fabsf(command.X4) > c_arcEpsilon)
                    {
                        const Point startVector = Subtract(tangentStart, center);
                        const f32 radius = sqrtf(LengthSquared(startVector));
                        if (!IsFinite(radius) || radius <= c_arcEpsilon
                            || !AppendArc(&contours->Data[contourIndex], &arcStepCache, center, radius, radius, startVector.X / radius,
                                startVector.Y / radius, command.X4, transform, dpiScale))
                        {
                            return false;
                        }
                    }

                    current = tangentEnd;
                    break;
                }

                case PathCommandKind::Close:
                {
                    if (!hasCurrent || contourIndex == UINT32_MAX || contours->Data[contourIndex].Closed)
                    {
                        return false;
                    }

                    SArray<Point>& points = contours->Data[contourIndex].Points;
                    if (points.Count > 1
                        && LengthSquared(Subtract(points.Data[0], points.Data[points.Count - 1])) <= c_duplicateDistanceSquared)
                    {
                        points.Count--;
                    }

                    contours->Data[contourIndex].Closed = true;
                    current = subpathStart;
                    contourIndex = UINT32_MAX;
                    break;
                }

                default:
                    return false;
                }
            }
            return true;
        }

        u32 PackPremultipliedColor(Color color, f32 opacity, f32 coverage = 1.0f)
        {
            const f32 alpha = ClampUnit(((f32)color.A / 255.0f) * opacity * coverage);
            const u8 red = (u8)Clamp((f32)color.R * alpha, 0.0f, 255.0f);
            const u8 green = (u8)Clamp((f32)color.G * alpha, 0.0f, 255.0f);
            const u8 blue = (u8)Clamp((f32)color.B * alpha, 0.0f, 255.0f);
            const u8 packedAlpha = (u8)Clamp((f32)color.A * opacity * coverage, 0.0f, 255.0f);
            return ((u32)red << 24) | ((u32)green << 16) | ((u32)blue << 8) | packedAlpha;
        }

        struct MeshCursor
        {
            PathInternal::MeshBlock Block = {};
            u32 VertexCount = 0;
            u32 IndexCount = 0;
        };

        bool CursorAddTriangle(MeshCursor* cursor, Point a, Point b, Point c, u32 color)
        {
            if (!cursor || cursor->Block.VertexCapacity < 3 || cursor->Block.IndexCapacity < 3
                || cursor->VertexCount > cursor->Block.VertexCapacity - 3 || cursor->IndexCount > cursor->Block.IndexCapacity - 3)
            {
                return false;
            }

            const u32 localBase = cursor->VertexCount;
            const u32 absoluteBase = cursor->Block.VertexBase + localBase;
            cursor->Block.Vertices[localBase] = { a.X, a.Y, color, 0 };
            cursor->Block.Vertices[localBase + 1] = { b.X, b.Y, color, 0 };
            cursor->Block.Vertices[localBase + 2] = { c.X, c.Y, color, 0 };
            cursor->Block.Indices[cursor->IndexCount] = absoluteBase;
            cursor->Block.Indices[cursor->IndexCount + 1] = absoluteBase + 1;
            cursor->Block.Indices[cursor->IndexCount + 2] = absoluteBase + 2;
            cursor->VertexCount += 3;
            cursor->IndexCount += 3;
            return true;
        }

        bool CursorAddQuad(MeshCursor* cursor, Point a, Point b, Point c, Point d, u32 color)
        {
            if (!cursor || cursor->Block.VertexCapacity < 4 || cursor->Block.IndexCapacity < 6
                || cursor->VertexCount > cursor->Block.VertexCapacity - 4 || cursor->IndexCount > cursor->Block.IndexCapacity - 6)
            {
                return false;
            }

            const u32 localBase = cursor->VertexCount;
            const u32 absoluteBase = cursor->Block.VertexBase + localBase;
            cursor->Block.Vertices[localBase] = { a.X, a.Y, color, 0 };
            cursor->Block.Vertices[localBase + 1] = { b.X, b.Y, color, 0 };
            cursor->Block.Vertices[localBase + 2] = { c.X, c.Y, color, 0 };
            cursor->Block.Vertices[localBase + 3] = { d.X, d.Y, color, 0 };
            u32* indices = cursor->Block.Indices + cursor->IndexCount;
            indices[0] = absoluteBase;
            indices[1] = absoluteBase + 1;
            indices[2] = absoluteBase + 2;
            indices[3] = absoluteBase;
            indices[4] = absoluteBase + 2;
            indices[5] = absoluteBase + 3;
            cursor->VertexCount += 4;
            cursor->IndexCount += 6;
            return true;
        }

        bool CursorAddFan(MeshCursor* cursor, Point center, const Point* points, u32 pointCount, u32 color)
        {
            if (!cursor || !points || pointCount < 2) return false;
            u32 vertexCount = 0;
            u32 indexCount = 0;
            if (!CheckedAdd(pointCount, 1, &vertexCount) || !CheckedMultiply(pointCount - 1, 3, &indexCount)
                || cursor->Block.VertexCapacity < vertexCount || cursor->Block.IndexCapacity < indexCount
                || cursor->VertexCount > cursor->Block.VertexCapacity - vertexCount
                || cursor->IndexCount > cursor->Block.IndexCapacity - indexCount)
            {
                return false;
            }

            const u32 localBase = cursor->VertexCount;
            const u32 absoluteBase = cursor->Block.VertexBase + localBase;
            cursor->Block.Vertices[localBase] = { center.X, center.Y, color, 0 };
            for (u32 i = 0; i < pointCount; i++)
            {
                cursor->Block.Vertices[localBase + i + 1] = {
                    points[i].X,
                    points[i].Y,
                    color,
                    0,
                };
            }
            for (u32 i = 0; i + 1 < pointCount; i++)
            {
                u32* indices = cursor->Block.Indices + cursor->IndexCount + i * 3;
                indices[0] = absoluteBase;
                indices[1] = absoluteBase + i + 1;
                indices[2] = absoluteBase + i + 2;
            }
            cursor->VertexCount += vertexCount;
            cursor->IndexCount += indexCount;
            return true;
        }

        bool PointIsFilled(const SArray<Contour>& contours, Point point, PathFillRule rule)
        {
            i32 winding = 0;
            bool parity = false;
            for (u32 contourIndex = 0; contourIndex < contours.Count; contourIndex++)
            {
                const SArray<Point>& points = contours.Data[contourIndex].Points;
                if (points.Count < 3)
                {
                    continue;
                }

                for (u32 i = 0; i < points.Count; i++)
                {
                    const Point a = points.Data[i];
                    const Point b = points.Data[(i + 1) % points.Count];
                    if ((a.Y <= point.Y && b.Y > point.Y) || (b.Y <= point.Y && a.Y > point.Y))
                    {
                        const f32 x = a.X + (point.Y - a.Y) * (b.X - a.X) / (b.Y - a.Y);
                        if (x > point.X)
                        {
                            if (rule == PathFillRule::EvenOdd)
                            {
                                parity = !parity;
                            }
                            else
                            {
                                winding += a.Y < b.Y ? 1 : -1;
                            }
                        }
                    }
                }
            }
            return rule == PathFillRule::EvenOdd ? parity : winding != 0;
        }

        bool ContourHasUnfilledBoundaryOnLeft(const SArray<Contour>& contours, u32 contourIndex, PathFillRule rule, bool* outUnfilledOnLeft)
        {
            const SArray<Point>& points = contours.Data[contourIndex].Points;
            for (u32 i = 0; i < points.Count; i++)
            {
                const Point a = points.Data[i];
                const Point b = points.Data[(i + 1) % points.Count];
                Point normal = {};
                if (!Normalize({ a.Y - b.Y, b.X - a.X }, &normal))
                {
                    continue;
                }

                const Point middle = Multiply(Add(a, b), 0.5f);
                const Point left = Add(middle, Multiply(normal, 0.01f));
                const Point right = Subtract(middle, Multiply(normal, 0.01f));
                const bool leftFilled = PointIsFilled(contours, left, rule);
                const bool rightFilled = PointIsFilled(contours, right, rule);
                if (leftFilled == rightFilled)
                {
                    return false;
                }
                *outUnfilledOnLeft = !leftFilled;
                return true;
            }
            return false;
        }

        bool AddFringe(PathInternal::MeshWriter* writer, const SArray<Contour>& contours, PathFillRule rule, u32 opaqueColor)
        {
            u32 boundaryEdgeCount = 0;
            for (u32 contourIndex = 0; contourIndex < contours.Count; contourIndex++)
            {
                const u32 count = contours.Data[contourIndex].Points.Count;
                if (count < 3) continue;
                if (!CheckedAdd(boundaryEdgeCount, count, &boundaryEdgeCount)) return false;
            }
            u32 reserveVertices = 0;
            u32 reserveIndices = 0;
            if (!CheckedMultiply(boundaryEdgeCount, 4, &reserveVertices) || !CheckedMultiply(boundaryEdgeCount, 6, &reserveIndices))
            {
                return false;
            }

            MeshCursor cursor = {};
            if (!writer->Reserve(reserveVertices, reserveIndices, &cursor.Block))
            {
                return false;
            }

            const u32 transparentColor = opaqueColor & 0x00000000u;
            for (u32 contourIndex = 0; contourIndex < contours.Count; contourIndex++)
            {
                const SArray<Point>& points = contours.Data[contourIndex].Points;
                if (points.Count < 3)
                {
                    continue;
                }

                bool unfilledOnLeft = false;
                if (!ContourHasUnfilledBoundaryOnLeft(contours, contourIndex, rule, &unfilledOnLeft))
                {
                    continue;
                }

                for (u32 i = 0; i < points.Count; i++)
                {
                    const Point a = points.Data[i];
                    const Point b = points.Data[(i + 1) % points.Count];
                    Point normal = {};
                    if (!Normalize({ a.Y - b.Y, b.X - a.X }, &normal))
                    {
                        continue;
                    }
                    if (!unfilledOnLeft)
                    {
                        normal = Multiply(normal, -1.0f);
                    }

                    const Point outsideB = Add(b, normal);
                    const Point outsideA = Add(a, normal);
                    if (!CursorAddQuad(&cursor, a, b, outsideB, outsideA, opaqueColor))
                    {
                        return false;
                    }
                    cursor.Block.Vertices[cursor.VertexCount - 2].Color = transparentColor;
                    cursor.Block.Vertices[cursor.VertexCount - 1].Color = transparentColor;
                }
            }
            return writer->Commit(cursor.Block, cursor.VertexCount, cursor.IndexCount);
        }

        f64 EdgeXAtDouble(const Edge& edge, f64 y) { return edge.XAtMinYDouble + (y - edge.MinYDouble) * edge.DxDyDouble; }

        bool EdgeLessAtX(f64 ax, f64 bx, f32 aSlope, f32 bSlope)
        {
            const f64 absoluteAx = fabs(ax);
            const f64 absoluteBx = fabs(bx);
            const f64 tolerance = 1e-10 * (1.0 + (absoluteAx > absoluteBx ? absoluteAx : absoluteBx));
            return fabs(ax - bx) > tolerance ? ax < bx : aSlope < bSlope;
        }

        void SortActiveEdges(SArray<Edge>* edges, SArray<u32>* active, f64 y, f64* activeX)
        {
            for (u32 i = 0; i < active->Count; i++)
            {
                activeX[i] = EdgeXAtDouble(edges->Data[active->Data[i]], y);
            }

            for (u32 i = 1; i < active->Count; i++)
            {
                const u32 edgeIndex = active->Data[i];
                const f64 x = activeX[i];
                const f32 slope = edges->Data[edgeIndex].DxDy;
                u32 j = i;
                while (j > 0 && EdgeLessAtX(x, activeX[j - 1], slope, edges->Data[active->Data[j - 1]].DxDy))
                {
                    active->Data[j] = active->Data[j - 1];
                    activeX[j] = activeX[j - 1];
                    j--;
                }
                if (j != i)
                {
                    active->Data[j] = edgeIndex;
                    activeX[j] = x;
                }
            }
        }

        f64 FindNextEdgeCrossing(const SArray<Edge>& edges, const SArray<u32>& active, const f64* activeX, f64 top, f64 bottom)
        {
            f64 crossing = bottom;
            for (u32 i = 0; i + 1 < active.Count; i++)
            {
                const Edge& left = edges.Data[active.Data[i]];
                const Edge& right = edges.Data[active.Data[i + 1]];
                const f64 slopeDifference = left.DxDyDouble - right.DxDyDouble;
                if (slopeDifference <= (f64)c_arcEpsilon)
                {
                    continue;
                }
                const f64 y = top + (activeX[i + 1] - activeX[i]) / slopeDifference;
                if (y > top + (f64)c_arcEpsilon && y < crossing - (f64)c_arcEpsilon)
                {
                    crossing = y;
                }
            }
            return crossing;
        }

        struct FillSpan
        {
            u32 LeftEdge;
            u32 RightEdge;
            f64 TopY;
        };

        struct TrapezoidEmitter
        {
            PathInternal::MeshWriter* Writer = nullptr;
            MeshCursor Cursor = {};
            u32 Color = 0;
            u32 QuadsPerChunk = 64;
            bool Open = false;
            bool SwapAxes = false;

            bool Flush()
            {
                if (!Open) return true;
                Open = false;
                return Writer->Commit(Cursor.Block, Cursor.VertexCount, Cursor.IndexCount);
            }

            bool EnsureRoom()
            {
                if (Open && Cursor.VertexCount + 4 <= Cursor.Block.VertexCapacity && Cursor.IndexCount + 6 <= Cursor.Block.IndexCapacity)
                {
                    return true;
                }
                if (!Flush()) return false;

                Cursor = {};
                if (!Writer->Reserve(QuadsPerChunk * 4, QuadsPerChunk * 6, &Cursor.Block))
                {
                    return false;
                }
                Open = true;
                return true;
            }

            bool Add(const Edge& left, const Edge& right, f64 top, f64 bottom)
            {
                if (bottom - top <= (f64)c_arcEpsilon) return true;

                const f64 leftTop = EdgeXAtDouble(left, top);
                const f64 rightTop = EdgeXAtDouble(right, top);
                const f64 leftBottom = EdgeXAtDouble(left, bottom);
                const f64 rightBottom = EdgeXAtDouble(right, bottom);
                if (rightTop - leftTop <= (f64)c_arcEpsilon && rightBottom - leftBottom <= (f64)c_arcEpsilon)
                {
                    return true;
                }

                if (!EnsureRoom()) return false;
                if (SwapAxes)
                {
                    return CursorAddQuad(&Cursor, { (f32)top, (f32)leftTop }, { (f32)bottom, (f32)leftBottom },
                        { (f32)bottom, (f32)rightBottom }, { (f32)top, (f32)rightTop }, Color);
                }
                return CursorAddQuad(&Cursor, { (f32)leftTop, (f32)top }, { (f32)rightTop, (f32)top }, { (f32)rightBottom, (f32)bottom },
                    { (f32)leftBottom, (f32)bottom }, Color);
            }
        };

        struct FillScratch
        {
            static constexpr u32 c_inlineEdges = 64;

            f64* ActiveX = nullptr;
            FillSpan* OpenSpans = nullptr;
            FillSpan* CurrentSpans = nullptr;
            u32 OpenCount = 0;

            f64 InlineActiveX[c_inlineEdges + 1];
            FillSpan InlineSpans[(c_inlineEdges / 2 + 2) * 2];
        };

        bool AllocateFillScratch(SArena* arena, u32 edgeCount, FillScratch* out)
        {
            const u32 activeCapacity = edgeCount + 1;
            const u32 spanCapacity = edgeCount / 2 + 2;

            if (edgeCount <= FillScratch::c_inlineEdges)
            {
                out->ActiveX = out->InlineActiveX;
                out->OpenSpans = out->InlineSpans;
                out->CurrentSpans = out->InlineSpans + spanCapacity;
                return true;
            }

            size_t bytes = (size_t)activeCapacity * sizeof(f64);
            bytes += (size_t)spanCapacity * 2 * sizeof(FillSpan);

            u8* block = (u8*)SArena_AllocRaw(arena, bytes, alignof(f64));
            if (!block) return false;

            out->ActiveX = (f64*)block;
            block += (size_t)activeCapacity * sizeof(f64);
            out->OpenSpans = (FillSpan*)block;
            block += (size_t)spanCapacity * sizeof(FillSpan);
            out->CurrentSpans = (FillSpan*)block;
            return true;
        }

        bool ReconcileFillSpans(TrapezoidEmitter* emitter, SArray<Edge>* edges, const SArray<u32>& active, PathFillRule rule,
            FillScratch* scratch, f64 y)
        {
            FillSpan* open = scratch->OpenSpans;
            FillSpan* current = scratch->CurrentSpans;
            const u32 openCount = scratch->OpenCount;

            u32 currentCount = 0;
            i32 winding = 0;
            bool parity = false;
            i32 spanStart = -1;
            for (u32 i = 0; i < active.Count; i++)
            {
                const Edge& edge = edges->Data[active.Data[i]];
                const bool wasFilled = rule == PathFillRule::EvenOdd ? parity : winding != 0;
                if (rule == PathFillRule::EvenOdd)
                {
                    parity = !parity;
                }
                else
                {
                    winding += edge.Winding;
                }

                const bool isFilled = rule == PathFillRule::EvenOdd ? parity : winding != 0;
                if (!wasFilled && isFilled)
                {
                    spanStart = (i32)i;
                }
                else if (wasFilled && !isFilled && spanStart >= 0)
                {
                    const u32 leftEdge = active.Data[(u32)spanStart];
                    const u32 rightEdge = active.Data[i];
                    const u32 spanIndex = currentCount++;
                    current[spanIndex] = FillSpan{ leftEdge, rightEdge, y };
                    edges->Data[leftEdge].CurrentSpan = spanIndex;
                    spanStart = -1;
                }
            }

            for (u32 i = 0; i < openCount; i++)
            {
                const u32 match = edges->Data[open[i].LeftEdge].CurrentSpan;
                if (match != UINT32_MAX && current[match].RightEdge == open[i].RightEdge)
                {
                    current[match].TopY = open[i].TopY;
                    continue;
                }
                if (!emitter->Add(edges->Data[open[i].LeftEdge], edges->Data[open[i].RightEdge], open[i].TopY, y))
                {
                    return false;
                }
            }
            for (u32 i = 0; i < currentCount; i++)
            {
                edges->Data[current[i].LeftEdge].CurrentSpan = UINT32_MAX;
            }

            scratch->OpenSpans = current;
            scratch->CurrentSpans = open;
            scratch->OpenCount = currentCount;
            return true;
        }

        bool CloseFillSpans(TrapezoidEmitter* emitter, const SArray<Edge>& edges, FillScratch* scratch, f64 y)
        {
            for (u32 i = 0; i < scratch->OpenCount; i++)
            {
                const FillSpan& span = scratch->OpenSpans[i];
                if (!emitter->Add(edges.Data[span.LeftEdge], edges.Data[span.RightEdge], span.TopY, y))
                {
                    return false;
                }
            }
            scratch->OpenCount = 0;
            return true;
        }

        inline u32 SortableYKey(f32 y)
        {
            u32 bits = 0;
            memcpy(&bits, &y, sizeof(bits));
            return (bits & 0x80000000u) ? ~bits : (bits | 0x80000000u);
        }

        bool SortEvents(SArena* arena, SArray<EdgeEvent>* events)
        {
            const u32 count = events->Count;
            if (count < 2) return true;

            constexpr u32 c_insertionSortLimit = 96;
            if (count <= c_insertionSortLimit)
            {
                for (u32 i = 1; i < count; i++)
                {
                    const EdgeEvent value = events->Data[i];
                    const u32 key = SortableYKey(value.Y);
                    u32 j = i;
                    while (j > 0 && SortableYKey(events->Data[j - 1].Y) > key)
                    {
                        events->Data[j] = events->Data[j - 1];
                        j--;
                    }
                    events->Data[j] = value;
                }
                return true;
            }

            SArray<EdgeEvent> scratch = SArray_Make<EdgeEvent>(arena, count);
            if (scratch.Capacity < count) return false;
            scratch.Count = count;

            constexpr u32 c_passes = 3;
            constexpr u32 c_shifts[c_passes] = { 0, 11, 22 };
            constexpr u32 c_buckets[c_passes] = { 2048, 2048, 1024 };

            EdgeEvent* source = events->Data;
            EdgeEvent* destination = scratch.Data;

            u32 counts[2048];
            for (u32 pass = 0; pass < c_passes; pass++)
            {
                const u32 shift = c_shifts[pass];
                const u32 bucketCount = c_buckets[pass];
                for (u32 i = 0; i < bucketCount; i++) counts[i] = 0;
                for (u32 i = 0; i < count; i++)
                {
                    counts[(SortableYKey(source[i].Y) >> shift) & (bucketCount - 1)]++;
                }

                u32 total = 0;
                for (u32 i = 0; i < bucketCount; i++)
                {
                    const u32 bucket = counts[i];
                    counts[i] = total;
                    total += bucket;
                }
                for (u32 i = 0; i < count; i++)
                {
                    destination[counts[(SortableYKey(source[i].Y) >> shift) & (bucketCount - 1)]++] = source[i];
                }

                EdgeEvent* swap = source;
                source = destination;
                destination = swap;
            }

            if (source != events->Data)
            {
                memcpy(events->Data, source, (size_t)count * sizeof(EdgeEvent));
            }
            return true;
        }

        bool TessellateFill(PathInternal::MeshWriter* writer, SArena* arena, const SArray<Contour>& contours, PathFillRule rule, u32 color,
            bool antialias)
        {
            u32 yEdgeCapacity = 0;
            u32 xEdgeCapacity = 0;
            f64 minX = DBL_MAX;
            f64 maxX = -DBL_MAX;
            f64 minY = DBL_MAX;
            f64 maxY = -DBL_MAX;
            f64 sumAbsDx = 0.0;
            f64 sumAbsDy = 0.0;
            for (u32 contourIndex = 0; contourIndex < contours.Count; contourIndex++)
            {
                const SArray<Point>& points = contours.Data[contourIndex].Points;
                if (points.Count < 3) continue;
                for (u32 i = 0; i < points.Count; i++)
                {
                    const Point a = points.Data[i];
                    const Point b = points.Data[i + 1 == points.Count ? 0 : i + 1];
                    if ((f64)a.X < minX) minX = (f64)a.X;
                    if ((f64)a.X > maxX) maxX = (f64)a.X;
                    if ((f64)a.Y < minY) minY = (f64)a.Y;
                    if ((f64)a.Y > maxY) maxY = (f64)a.Y;

                    const f32 adx = fabsf(a.X - b.X);
                    const f32 ady = fabsf(a.Y - b.Y);
                    sumAbsDx += (f64)adx;
                    sumAbsDy += (f64)ady;
                    if (ady > c_arcEpsilon && !CheckedAdd(yEdgeCapacity, 1, &yEdgeCapacity))
                    {
                        return false;
                    }
                    if (adx > c_arcEpsilon && !CheckedAdd(xEdgeCapacity, 1, &xEdgeCapacity))
                    {
                        return false;
                    }
                }
            }
            const f64 spanX = maxX - minX;
            const f64 spanY = maxY - minY;
            // Sweep along whichever axis has lower expected active-edge density (sum|dAxis| / spanAxis).
            const bool swapAxes = xEdgeCapacity > 0 && spanX > (f64)c_arcEpsilon && spanY > (f64)c_arcEpsilon
                                  && sumAbsDx * spanY < sumAbsDy * spanX;
            const u32 edgeCapacity = swapAxes ? xEdgeCapacity : yEdgeCapacity;
            if (edgeCapacity == 0) return true;

            u32 eventCapacity = 0;
            if (!CheckedMultiply(edgeCapacity, 2, &eventCapacity)) return false;
            SArray<Edge> edges = SArray_Make<Edge>(arena, edgeCapacity);
            SArray<EdgeEvent> events = SArray_Make<EdgeEvent>(arena, eventCapacity);
            for (u32 contourIndex = 0; contourIndex < contours.Count; contourIndex++)
            {
                const SArray<Point>& points = contours.Data[contourIndex].Points;
                if (points.Count < 3) continue;
                for (u32 i = 0; i < points.Count; i++)
                {
                    const Point rawA = points.Data[i];
                    const Point rawB = points.Data[i + 1 == points.Count ? 0 : i + 1];
                    const Point a = swapAxes ? Point{ rawA.Y, rawA.X } : rawA;
                    const Point b = swapAxes ? Point{ rawB.Y, rawB.X } : rawB;
                    if (fabsf(a.Y - b.Y) <= c_arcEpsilon) continue;

                    const bool downward = a.Y < b.Y;
                    const f32 edgeMinY = downward ? a.Y : b.Y;
                    const f32 edgeMaxY = downward ? b.Y : a.Y;
                    const f32 edgeXAtMinY = downward ? a.X : b.X;
                    const f32 dxDy = (b.X - a.X) / (b.Y - a.Y);

                    Edge edge = {};
                    edge.MinYDouble = (f64)edgeMinY;
                    edge.XAtMinYDouble = (f64)edgeXAtMinY;
                    edge.DxDyDouble = (f64)dxDy;
                    edge.DxDy = dxDy;
                    edge.Winding = downward ? 1 : -1;
                    const u32 edgeIndex = edges.Count;
                    SArray_Push(&edges, edge);
                    SArray_Push(&events, { edgeMinY, edgeIndex, true });
                    SArray_Push(&events, { edgeMaxY, edgeIndex, false });
                }
            }

            if (!SortEvents(arena, &events)) return false;

            SArray<u32> active = SArray_Make<u32>(arena, edges.Count);
            FillScratch scratch;
            if (!AllocateFillScratch(arena, edges.Count, &scratch)) return false;

            TrapezoidEmitter emitter = {};
            emitter.Writer = writer;
            emitter.Color = color;
            emitter.QuadsPerChunk = edges.Count < 32 ? 32 : (edges.Count > 256 ? 256 : edges.Count);
            emitter.SwapAxes = swapAxes;

            u32 eventCursor = 0;
            while (eventCursor < events.Count)
            {
                const f64 top = (f64)events.Data[eventCursor].Y;
                u32 groupEnd = eventCursor + 1;
                while (groupEnd < events.Count && (f64)events.Data[groupEnd].Y == top)
                {
                    groupEnd++;
                }

                bool removedAny = false;
                for (u32 i = eventCursor; i < groupEnd; i++)
                {
                    const EdgeEvent& event = events.Data[i];
                    if (event.Starts) continue;
                    Edge& edge = edges.Data[event.EdgeIndex];
                    if (!edge.Active) continue;
                    edge.Active = false;
                    removedAny = true;
                }
                if (removedAny)
                {
                    u32 write = 0;
                    for (u32 read = 0; read < active.Count; read++)
                    {
                        const u32 edgeIndex = active.Data[read];
                        if (!edges.Data[edgeIndex].Active) continue;
                        active.Data[write++] = edgeIndex;
                    }
                    active.Count = write;
                }

                for (u32 i = 0; i < active.Count; i++)
                {
                    scratch.ActiveX[i] = EdgeXAtDouble(edges.Data[active.Data[i]], top);
                }

                bool inverted = false;
                for (u32 i = 1; i < active.Count; i++)
                {
                    if (EdgeLessAtX(scratch.ActiveX[i], scratch.ActiveX[i - 1], edges.Data[active.Data[i]].DxDy,
                            edges.Data[active.Data[i - 1]].DxDy))
                    {
                        inverted = true;
                        break;
                    }
                }
                if (inverted)
                {
                    SortActiveEdges(&edges, &active, top, scratch.ActiveX);
                }

                for (u32 i = eventCursor; i < groupEnd; i++)
                {
                    const EdgeEvent& event = events.Data[i];
                    if (!event.Starts) continue;
                    const u32 edgeIndex = event.EdgeIndex;
                    Edge& edge = edges.Data[edgeIndex];
                    const f64 x = EdgeXAtDouble(edge, top);
                    const f32 slope = edge.DxDy;
                    edge.Active = true;

                    u32 position = active.Count;
                    while (position > 0 && EdgeLessAtX(x, scratch.ActiveX[position - 1], slope, edges.Data[active.Data[position - 1]].DxDy))
                    {
                        position--;
                    }

                    SArray_Push(&active, edgeIndex);
                    for (u32 k = active.Count - 1; k > position; k--)
                    {
                        active.Data[k] = active.Data[k - 1];
                        scratch.ActiveX[k] = scratch.ActiveX[k - 1];
                    }
                    active.Data[position] = edgeIndex;
                    scratch.ActiveX[position] = x;
                }

                eventCursor = groupEnd;

                if (active.Count >= 2)
                {
                    if (!ReconcileFillSpans(&emitter, &edges, active, rule, &scratch, top)) return false;
                }
                else if (!CloseFillSpans(&emitter, edges, &scratch, top))
                {
                    return false;
                }

                if (eventCursor >= events.Count)
                {
                    if (!CloseFillSpans(&emitter, edges, &scratch, top)) return false;
                    break;
                }

                const f64 eventBottom = (f64)events.Data[eventCursor].Y;
                f64 slabTop = top;
                while (active.Count >= 2 && eventBottom - slabTop > (f64)c_arcEpsilon)
                {
                    const f64 slabBottom = FindNextEdgeCrossing(edges, active, scratch.ActiveX, slabTop, eventBottom);
                    if (slabBottom >= eventBottom - (f64)c_arcEpsilon)
                    {
                        break;
                    }

                    slabTop = slabBottom;
                    SortActiveEdges(&edges, &active, slabTop, scratch.ActiveX);
                    if (!ReconcileFillSpans(&emitter, &edges, active, rule, &scratch, slabTop)) return false;
                }
            }

            if (!emitter.Flush()) return false;

            return !antialias || AddFringe(writer, contours, rule, color);
        }

        f32 MaximumPhysicalScale(const Matrix3x2& transform, f32 dpiScale)
        {
            const f32 a = transform.M11 * dpiScale;
            const f32 b = transform.M12 * dpiScale;
            const f32 c = transform.M21 * dpiScale;
            const f32 d = transform.M22 * dpiScale;
            const f32 firstColumn = a * a + b * b;
            const f32 secondColumn = c * c + d * d;
            const f32 crossColumn = a * c + b * d;
            const f32 trace = firstColumn + secondColumn;
            const f32 determinant = firstColumn * secondColumn - crossColumn * crossColumn;
            const f32 eigenvalue = (trace + sqrtf(Clamp(trace * trace - 4.0f * determinant, 0.0f, FLT_MAX))) * 0.5f;
            return sqrtf(eigenvalue);
        }

        bool IntersectOffsetLines(Point previousDirection, Point nextDirection, Point previousOffset, Point nextOffset,
            Point* out)
        {
            const f32 denominator = Cross(previousDirection, nextDirection);
            if (fabsf(denominator) <= c_arcEpsilon)
            {
                return false;
            }
            const f32 t = Cross(Subtract(nextOffset, previousOffset), nextDirection) / denominator;
            *out = Add(previousOffset, Multiply(previousDirection, t));
            return AreFinite(out->X, out->Y);
        }

        bool AppendRoundArc(SArray<Point>* points, ArcStepCache* stepCache, Point center, Point from, Point to, f32 direction)
        {
            const f32 radius = sqrtf(LengthSquared(from));
            if (radius <= c_arcEpsilon)
            {
                AppendPoint(points, Add(center, to));
                return true;
            }

            f32 sweep = atan2f(Cross(from, to), Dot(from, to));
            if (direction > 0.0f)
            {
                while (sweep <= 0.0f) sweep += TWO_PI;
            }
            else
            {
                while (sweep >= 0.0f) sweep -= TWO_PI;
            }

            const f32 maximumStep = stepCache->Get(radius + 1.0f);
            const u32 count = (u32)Clamp(ceilf(fabsf(sweep) / maximumStep), 1.0f, (f32)c_maxArcSegments);
            const f32 step = sweep / (f32)count;
            const f32 stepCos = cosf(step);
            const f32 stepSin = sinf(step);
            Point current = from;
            for (u32 i = 1; i <= count; i++)
            {
                if (i == count)
                {
                    current = to;
                }
                else
                {
                    current = {
                        current.X * stepCos - current.Y * stepSin,
                        current.Y * stepCos + current.X * stepSin,
                    };
                }
                AppendPoint(points, Add(center, current));
            }
            return true;
        }

        struct StrokeSegment
        {
            Point StartLeft;
            Point StartRight;
            Point EndLeft;
            Point EndRight;
        };

        Point OffsetPoint(Point point, Point direction, f32 sideSign, f32 halfWidth)
        {
            return Add(point, Multiply({ -direction.Y, direction.X }, sideSign * halfWidth));
        }

        void SnapContourToPixelGrid(SArray<Point>* points, bool closed, f32 halfWidth)
        {
            const u32 count = points->Count;
            if (count < 2) return;

            const u32 segmentCount = closed ? count : count - 1;
            for (u32 i = 0; i < segmentCount; i++)
            {
                Point& start = points->Data[i];
                Point& end = points->Data[(i + 1) % count];

                Point direction = {};
                if (!Normalize(Subtract(end, start), &direction)) continue;

                if (fabsf(direction.Y) <= c_arcEpsilon)
                {
                    const f32 y = SnapPhysical(start.Y - halfWidth) + halfWidth;
                    start.Y = y;
                    end.Y = y;
                }
                else if (fabsf(direction.X) <= c_arcEpsilon)
                {
                    const f32 x = SnapPhysical(start.X - halfWidth) + halfWidth;
                    start.X = x;
                    end.X = x;
                }
            }
        }

        Point& SegmentStartSide(StrokeSegment* segment, f32 sideSign) { return sideSign > 0.0f ? segment->StartLeft : segment->StartRight; }

        Point& SegmentEndSide(StrokeSegment* segment, f32 sideSign) { return sideSign > 0.0f ? segment->EndLeft : segment->EndRight; }

        enum class CorePatchKind : u8
        {
            Triangle,
            Fan,
        };

        enum class PatchPointSource : u8
        {
            Left,
            Right,
            Perimeter,
        };

        struct CorePatch
        {
            CorePatchKind Kind = CorePatchKind::Triangle;
            PatchPointSource Source = PatchPointSource::Left;
            Point A = {};
            Point B = {};
            Point C = {};
            Point Center = {};
            u32 FirstPoint = 0;
            u32 PointCount = 0;
        };

        struct FringeStation
        {
            Point Core;
            Point Outer;
        };

        bool AppendBoundaryArc(SArray<Point>* boundary, ArcStepCache* stepCache, Point center, Point from, Point to, f32 direction,
            u32* firstPoint, u32* pointCount)
        {
            AppendPoint(boundary, Add(center, from));
            if (boundary->Count == 0) return false;
            *firstPoint = boundary->Count - 1;
            if (!AppendRoundArc(boundary, stepCache, center, from, to, direction)) return false;
            *pointCount = boundary->Count - *firstPoint;
            return true;
        }

        void AddTrianglePatch(SArray<CorePatch>* patches, Point a, Point b, Point c)
        {
            CorePatch patch = {};
            patch.Kind = CorePatchKind::Triangle;
            patch.A = a;
            patch.B = b;
            patch.C = c;
            SArray_Push(patches, patch);
        }

        void AddFanPatch(SArray<CorePatch>* patches, PatchPointSource source, Point center, u32 firstPoint, u32 pointCount)
        {
            CorePatch patch = {};
            patch.Kind = CorePatchKind::Fan;
            patch.Source = source;
            patch.Center = center;
            patch.FirstPoint = firstPoint;
            patch.PointCount = pointCount;
            SArray_Push(patches, patch);
        }

        f32 FringeReach(Point direction, bool snappedToGrid)
        {
            if (!snappedToGrid) return 1.0f;
            // Axis-aligned segments sit on snapped pixel edges and stay sharp with no fringe;
            // angled segments (such as rounded corners) ramp up to the full 1 px AA fringe.
            return min(1.0f, 2.0f * min(fabsf(direction.X), fabsf(direction.Y)));
        }

        f32 CoreHalfWidth(f32 halfWidth, Point direction, bool snappedToGrid)
        {
            const f32 reach = FringeReach(direction, snappedToGrid);
            return max(c_minCoreHalfWidth, halfWidth - reach * 0.5f);
        }

        bool BuildFringeStations(SArena* arena, const SArray<Point>& boundary, bool snappedToGrid, SArray<FringeStation>* stations)
        {
            if (boundary.Count < 3) return false;
            u32 capacity = 0;
            if (!CheckedMultiply(boundary.Count, 2, &capacity)) return false;
            *stations = SArray_Make<FringeStation>(arena, capacity);

            const u32 count = boundary.Count;

            Point previousDirection = {};
            if (!Normalize(Subtract(boundary.Data[0], boundary.Data[count - 1]), &previousDirection))
            {
                return false;
            }

            for (u32 i = 0; i < count; i++)
            {
                const u32 nextIndex = i + 1 == count ? 0 : i + 1;
                const Point current = boundary.Data[i];
                Point nextDirection = {};
                if (!Normalize(Subtract(boundary.Data[nextIndex], current), &nextDirection))
                {
                    return false;
                }

                const f32 previousReach = FringeReach(previousDirection, snappedToGrid);
                const f32 nextReach = FringeReach(nextDirection, snappedToGrid);

                const Point previousOuter = OffsetPoint(current, previousDirection, 1.0f, previousReach);
                const Point nextOuter = OffsetPoint(current, nextDirection, 1.0f, nextReach);
                const f32 turn = Cross(previousDirection, nextDirection);
                const f32 directionDot = Dot(previousDirection, nextDirection);

                if (previousReach <= 0.0f && nextReach <= 0.0f)
                {
                    SArray_Push(stations, { current, current });
                    previousDirection = nextDirection;
                    continue;
                }

                if (fabsf(previousReach - nextReach) > c_arcEpsilon)
                {
                    SArray_Push(stations, { current, previousOuter });
                    SArray_Push(stations, { current, nextOuter });
                    previousDirection = nextDirection;
                    continue;
                }

                if (fabsf(turn) <= c_arcEpsilon && directionDot > 0.0f)
                {
                    SArray_Push(stations, { current, nextOuter });
                    previousDirection = nextDirection;
                    continue;
                }

                Point miter = {};
                const bool usableMiter = IntersectOffsetLines(previousDirection, nextDirection, previousOuter, nextOuter, &miter)
                                         && LengthSquared(Subtract(miter, current)) <= 16.0f;
                if (usableMiter)
                {
                    SArray_Push(stations, { current, miter });
                }
                else
                {
                    SArray_Push(stations, { current, previousOuter });
                    SArray_Push(stations, { current, nextOuter });
                }

                previousDirection = nextDirection;
            }
            return stations->Count >= 3;
        }

        bool EmitStrokeFringe(PathInternal::MeshWriter* writer, SArena* arena, const SArray<Point>& boundary, bool snappedToGrid,
            u32 opaqueColor)
        {
            SArray<Point> normalizedBoundary = boundary;
            if (normalizedBoundary.Count > 1
                && LengthSquared(Subtract(normalizedBoundary.Data[0], normalizedBoundary.Data[normalizedBoundary.Count - 1]))
                       <= c_duplicateDistanceSquared)
            {
                normalizedBoundary.Count--;
            }
            SArray<FringeStation> stations = {};
            if (!BuildFringeStations(arena, normalizedBoundary, snappedToGrid, &stations)) return false;

            u32 vertexCount = 0;
            u32 indexCount = 0;
            if (!CheckedMultiply(stations.Count, 2, &vertexCount) || !CheckedMultiply(stations.Count, 6, &indexCount))
            {
                return false;
            }

            PathInternal::MeshBlock block = {};
            if (!writer->Reserve(vertexCount, indexCount, &block)) return false;
            const u32 transparentColor = 0;
            for (u32 i = 0; i < stations.Count; i++)
            {
                block.Vertices[i * 2] = {
                    stations.Data[i].Core.X,
                    stations.Data[i].Core.Y,
                    opaqueColor,
                    0,
                };
                block.Vertices[i * 2 + 1] = {
                    stations.Data[i].Outer.X,
                    stations.Data[i].Outer.Y,
                    transparentColor,
                    0,
                };
            }
            for (u32 i = 0; i < stations.Count; i++)
            {
                const u32 next = (i + 1) % stations.Count;
                const u32 core = block.VertexBase + i * 2;
                const u32 outer = core + 1;
                const u32 nextCore = block.VertexBase + next * 2;
                const u32 nextOuter = nextCore + 1;
                u32* indices = block.Indices + i * 6;
                indices[0] = core;
                indices[1] = nextCore;
                indices[2] = nextOuter;
                indices[3] = core;
                indices[4] = nextOuter;
                indices[5] = outer;
            }
            return writer->Commit(block, vertexCount, indexCount);
        }

        const SArray<Point>* PatchPoints(const CorePatch& patch, const SArray<Point>& left, const SArray<Point>& right,
            const SArray<Point>& perimeter)
        {
            switch (patch.Source)
            {
            case PatchPointSource::Left:
                return &left;
            case PatchPointSource::Right:
                return &right;
            case PatchPointSource::Perimeter:
                return &perimeter;
            default:
                return nullptr;
            }
        }

        bool TessellateStrokeContour(PathInternal::MeshWriter* writer, SArena* arena, const Contour& contour, const PathStrokeStyle& style,
            f32 halfWidth, bool snappedToGrid, u32 color)
        {
            const SArray<Point>& points = contour.Points;
            const u32 segmentCount = contour.Closed ? points.Count : points.Count - 1;
            if ((contour.Closed && points.Count < 3) || (!contour.Closed && points.Count < 2))
            {
                return true;
            }

            SArray<Point> directions = SArray_Make<Point>(arena, segmentCount);
            SArray<f32> coreHalfWidths = SArray_Make<f32>(arena, segmentCount);
            SArray<StrokeSegment> segments = SArray_Make<StrokeSegment>(arena, segmentCount);
            ArcStepCache arcStepCache = {};
            u32 boundaryCapacity = 0;
            if (!CheckedMultiply(points.Count, 4, &boundaryCapacity) || !CheckedAdd(boundaryCapacity, 8, &boundaryCapacity))
            {
                return false;
            }
            u32 patchCapacity = 0;
            if (!CheckedAdd(points.Count, 4, &patchCapacity))
            {
                return false;
            }
            SArray<Point> leftBoundary = SArray_Make<Point>(arena, boundaryCapacity);
            SArray<Point> rightBoundary = SArray_Make<Point>(arena, boundaryCapacity);
            SArray<Point> perimeter = {};
            if (!contour.Closed)
            {
                u32 perimeterCapacity = 0;
                if (!CheckedMultiply(boundaryCapacity, 2, &perimeterCapacity))
                {
                    return false;
                }
                perimeter = SArray_Make<Point>(arena, perimeterCapacity);
            }
            SArray<CorePatch> patches = SArray_Make<CorePatch>(arena, patchCapacity);
            const bool translucentStroke = (color & 0xFFu) < 255u;
            bool requiresCoreFallback = false;
            for (u32 i = 0; i < segmentCount; i++)
            {
                const Point start = points.Data[i];
                const Point end = points.Data[(i + 1) % points.Count];
                Point direction = {};
                if (!Normalize(Subtract(end, start), &direction)) return false;
                SArray_Push(&directions, direction);

                const f32 segmentHalfWidth = CoreHalfWidth(halfWidth, direction, snappedToGrid);
                SArray_Push(&coreHalfWidths, segmentHalfWidth);

                Point adjustedStart = start;
                Point adjustedEnd = end;
                if (!contour.Closed && style.Cap == PathStrokeCap::Square)
                {
                    if (i == 0) adjustedStart = Subtract(start, Multiply(direction, segmentHalfWidth));
                    if (i + 1 == segmentCount) adjustedEnd = Add(end, Multiply(direction, segmentHalfWidth));
                }

                StrokeSegment segment = {};
                segment.StartLeft = OffsetPoint(adjustedStart, direction, 1.0f, segmentHalfWidth);
                segment.StartRight = OffsetPoint(adjustedStart, direction, -1.0f, segmentHalfWidth);
                segment.EndLeft = OffsetPoint(adjustedEnd, direction, 1.0f, segmentHalfWidth);
                segment.EndRight = OffsetPoint(adjustedEnd, direction, -1.0f, segmentHalfWidth);
                SArray_Push(&segments, segment);
            }

            if (!contour.Closed)
            {
                AppendPoint(&leftBoundary, segments.Data[0].StartLeft);
                AppendPoint(&rightBoundary, segments.Data[0].StartRight);
            }

            const f32 miterLimitDistance = style.MiterLimit * halfWidth;
            const f32 miterLimitDistanceSquared = miterLimitDistance * miterLimitDistance;

            const u32 joinStart = contour.Closed ? 0 : 1;
            const u32 joinEnd = contour.Closed ? points.Count : points.Count - 1;
            for (u32 pointIndex = joinStart; pointIndex < joinEnd; pointIndex++)
            {
                const u32 previousSegment = (pointIndex + segmentCount - 1) % segmentCount;
                const u32 nextSegment = pointIndex % segmentCount;
                const Point vertex = points.Data[pointIndex % points.Count];
                const Point previousDirection = directions.Data[previousSegment];
                const Point nextDirection = directions.Data[nextSegment];
                const f32 turn = Cross(previousDirection, nextDirection);
                const f32 directionDot = Dot(previousDirection, nextDirection);
                if (translucentStroke && directionDot < -0.98f)
                {
                    requiresCoreFallback = true;
                }

                if (fabsf(turn) <= c_arcEpsilon)
                {
                    if (directionDot >= 0.0f)
                    {
                        AppendPoint(&leftBoundary, segments.Data[previousSegment].EndLeft);
                        AppendPoint(&rightBoundary, segments.Data[previousSegment].EndRight);
                    }
                    else if (style.Join == PathStrokeJoin::Round)
                    {
                        u32 firstPoint = 0;
                        u32 pointCount = 0;
                        const Point leftFrom = Subtract(segments.Data[previousSegment].EndLeft, vertex);
                        const Point leftTo = Subtract(segments.Data[nextSegment].StartLeft, vertex);
                        if (!AppendBoundaryArc(&leftBoundary, &arcStepCache, vertex, leftFrom, leftTo, 1.0f, &firstPoint, &pointCount))
                        {
                            return false;
                        }

                        if (pointCount >= 2)
                        {
                            AddFanPatch(&patches, PatchPointSource::Left, vertex, firstPoint, pointCount);
                        }

                        const Point rightFrom = Subtract(segments.Data[previousSegment].EndRight, vertex);
                        const Point rightTo = Subtract(segments.Data[nextSegment].StartRight, vertex);
                        if (!AppendBoundaryArc(&rightBoundary, &arcStepCache, vertex, rightFrom, rightTo, 1.0f, &firstPoint, &pointCount))
                        {
                            return false;
                        }

                        if (pointCount >= 2)
                        {
                            AddFanPatch(&patches, PatchPointSource::Right, vertex, firstPoint, pointCount);
                        }
                    }
                    else
                    {
                        AppendPoint(&leftBoundary, segments.Data[previousSegment].EndLeft);
                        AppendPoint(&leftBoundary, segments.Data[nextSegment].StartLeft);
                        AppendPoint(&rightBoundary, segments.Data[previousSegment].EndRight);
                        AppendPoint(&rightBoundary, segments.Data[nextSegment].StartRight);
                    }
                    continue;
                }

                const f32 outerSide = turn < 0.0f ? 1.0f : -1.0f;
                const f32 innerSide = -outerSide;
                const f32 previousHalfWidth = coreHalfWidths.Data[previousSegment];
                const f32 nextHalfWidth = coreHalfWidths.Data[nextSegment];
                const Point previousInner = OffsetPoint(vertex, previousDirection, innerSide, previousHalfWidth);
                const Point nextInner = OffsetPoint(vertex, nextDirection, innerSide, nextHalfWidth);
                Point innerJoin = {};
                const bool hasInnerJoin =
                    IntersectOffsetLines(previousDirection, nextDirection, previousInner, nextInner, &innerJoin);
                const bool innerJoinUsable = hasInnerJoin && LengthSquared(Subtract(innerJoin, vertex)) <= miterLimitDistanceSquared;
                if (innerJoinUsable)
                {
                    SegmentEndSide(&segments.Data[previousSegment], innerSide) = innerJoin;
                    SegmentStartSide(&segments.Data[nextSegment], innerSide) = innerJoin;
                }
                else
                {
                    innerJoin = vertex;
                    SegmentEndSide(&segments.Data[previousSegment], innerSide) = innerJoin;
                    SegmentStartSide(&segments.Data[nextSegment], innerSide) = innerJoin;
                }
                SArray<Point>* innerBoundary = innerSide > 0.0f ? &leftBoundary : &rightBoundary;
                AppendPoint(innerBoundary, innerJoin);

                const Point previousOuter = OffsetPoint(vertex, previousDirection, outerSide, previousHalfWidth);
                const Point nextOuter = OffsetPoint(vertex, nextDirection, outerSide, nextHalfWidth);
                Point outerMiter = {};
                const bool hasOuterMiter =
                    IntersectOffsetLines(previousDirection, nextDirection, previousOuter, nextOuter, &outerMiter);
                const bool outerMiterUsable = hasOuterMiter && LengthSquared(Subtract(outerMiter, vertex)) <= miterLimitDistanceSquared;

                if (style.Join == PathStrokeJoin::Miter && outerMiterUsable)
                {
                    SegmentEndSide(&segments.Data[previousSegment], outerSide) = outerMiter;
                    SegmentStartSide(&segments.Data[nextSegment], outerSide) = outerMiter;
                    AppendPoint(outerSide > 0.0f ? &leftBoundary : &rightBoundary, outerMiter);
                }
                else if (style.Join == PathStrokeJoin::Round)
                {
                    SArray<Point>* outerBoundary = outerSide > 0.0f ? &leftBoundary : &rightBoundary;
                    const PatchPointSource source = outerSide > 0.0f ? PatchPointSource::Left : PatchPointSource::Right;
                    u32 firstPoint = 0;
                    u32 pointCount = 0;
                    if (!AppendBoundaryArc(outerBoundary, &arcStepCache, vertex, Subtract(previousOuter, vertex),
                            Subtract(nextOuter, vertex), turn, &firstPoint, &pointCount))
                    {
                        return false;
                    }

                    if (pointCount >= 2)
                    {
                        AddFanPatch(&patches, source, innerJoin, firstPoint, pointCount);
                    }
                }
                else
                {
                    SArray<Point>* outerBoundary = outerSide > 0.0f ? &leftBoundary : &rightBoundary;
                    AppendPoint(outerBoundary, previousOuter);
                    AppendPoint(outerBoundary, nextOuter);
                    AddTrianglePatch(&patches, innerJoin, previousOuter, nextOuter);
                }
            }

            if (!contour.Closed)
            {
                AppendPoint(&leftBoundary, segments.Data[segmentCount - 1].EndLeft);
                AppendPoint(&rightBoundary, segments.Data[segmentCount - 1].EndRight);
            }

            if (leftBoundary.Count < 2 || rightBoundary.Count < 2)
            {
                return false;
            }

            if (!contour.Closed)
            {
                for (u32 i = 0; i < leftBoundary.Count; i++)
                {
                    AppendPoint(&perimeter, leftBoundary.Data[i]);
                }

                const Point endCenter = points.Data[points.Count - 1];
                if (style.Cap == PathStrokeCap::Round)
                {
                    u32 firstPoint = 0;
                    u32 pointCount = 0;
                    if (!AppendBoundaryArc(&perimeter, &arcStepCache, endCenter,
                            Subtract(leftBoundary.Data[leftBoundary.Count - 1], endCenter),
                            Subtract(rightBoundary.Data[rightBoundary.Count - 1], endCenter), -1.0f, &firstPoint, &pointCount))
                    {
                        return false;
                    }

                    if (pointCount >= 2)
                    {
                        AddFanPatch(&patches, PatchPointSource::Perimeter, endCenter, firstPoint, pointCount);
                    }
                }
                else
                {
                    AppendPoint(&perimeter, rightBoundary.Data[rightBoundary.Count - 1]);
                }

                for (u32 i = rightBoundary.Count; i > 0; i--)
                {
                    AppendPoint(&perimeter, rightBoundary.Data[i - 1]);
                }

                const Point startCenter = points.Data[0];
                if (style.Cap == PathStrokeCap::Round)
                {
                    u32 firstPoint = 0;
                    u32 pointCount = 0;
                    if (!AppendBoundaryArc(&perimeter, &arcStepCache, startCenter, Subtract(rightBoundary.Data[0], startCenter),
                            Subtract(leftBoundary.Data[0], startCenter), -1.0f, &firstPoint, &pointCount))
                    {
                        return false;
                    }
                    if (pointCount >= 2)
                    {
                        AddFanPatch(&patches, PatchPointSource::Perimeter, startCenter, firstPoint, pointCount);
                    }
                }
                else
                {
                    AppendPoint(&perimeter, leftBoundary.Data[0]);
                }
            }

            SArray<Point> reversedRight = {};
            if (contour.Closed)
            {
                reversedRight = SArray_Make<Point>(arena, rightBoundary.Count);
                for (u32 i = rightBoundary.Count; i > 0; i--)
                {
                    AppendPoint(&reversedRight, rightBoundary.Data[i - 1]);
                }
            }

            if (requiresCoreFallback)
            {
                SArray<Contour> coreContours = SArray_Make<Contour>(arena, contour.Closed ? 2 : 1);
                if (contour.Closed)
                {
                    SArray_Push(&coreContours, Contour{ leftBoundary, true });
                    SArray_Push(&coreContours, Contour{ reversedRight, true });
                }
                else
                {
                    SArray_Push(&coreContours, Contour{ perimeter, true });
                }

                if (!TessellateFill(writer, arena, coreContours, PathFillRule::NonZero, color, false))
                {
                    return false;
                }
            }
            else
            {
                u32 coreVertexCount = 0;
                u32 coreIndexCount = 0;
                if (!CheckedMultiply(segmentCount, 4, &coreVertexCount) || !CheckedMultiply(segmentCount, 6, &coreIndexCount))
                {
                    return false;
                }

                for (u32 i = 0; i < patches.Count; i++)
                {
                    const CorePatch& patch = patches.Data[i];
                    u32 patchVertices = 3;
                    u32 patchIndices = 3;
                    if (patch.Kind == CorePatchKind::Fan)
                    {
                        if (patch.PointCount < 2 || !CheckedAdd(patch.PointCount, 1, &patchVertices)
                            || !CheckedMultiply(patch.PointCount - 1, 3, &patchIndices))
                        {
                            return false;
                        }
                    }
                    if (!CheckedAdd(coreVertexCount, patchVertices, &coreVertexCount)
                        || !CheckedAdd(coreIndexCount, patchIndices, &coreIndexCount))
                    {
                        return false;
                    }
                }

                MeshCursor core = {};
                if (!writer->Reserve(coreVertexCount, coreIndexCount, &core.Block))
                {
                    return false;
                }

                for (u32 i = 0; i < segmentCount; i++)
                {
                    const StrokeSegment& segment = segments.Data[i];
                    if (!CursorAddQuad(&core, segment.StartLeft, segment.EndLeft, segment.EndRight, segment.StartRight, color))
                    {
                        return false;
                    }
                }
                for (u32 i = 0; i < patches.Count; i++)
                {
                    const CorePatch& patch = patches.Data[i];
                    if (patch.Kind == CorePatchKind::Triangle)
                    {
                        if (!CursorAddTriangle(&core, patch.A, patch.B, patch.C, color))
                        {
                            return false;
                        }
                        continue;
                    }

                    const SArray<Point>* source = PatchPoints(patch, leftBoundary, rightBoundary, perimeter);
                    if (!source || patch.FirstPoint > source->Count || patch.PointCount > source->Count - patch.FirstPoint
                        || !CursorAddFan(&core, patch.Center, source->Data + patch.FirstPoint, patch.PointCount, color))
                    {
                        return false;
                    }
                }

                if (!writer->Commit(core.Block, core.VertexCount, core.IndexCount))
                {
                    return false;
                }
            }

            if (contour.Closed)
            {
                return EmitStrokeFringe(writer, arena, leftBoundary, snappedToGrid, color)
                       && EmitStrokeFringe(writer, arena, reversedRight, snappedToGrid, color);
            }
            return EmitStrokeFringe(writer, arena, perimeter, snappedToGrid, color);
        }

        bool TessellateStroke(PathInternal::MeshWriter* writer, SArena* arena, const SArray<Contour>& contours,
            const PathStrokeStyle& style, f32 halfWidth, bool snapToGrid, u32 color)
        {
            for (u32 i = 0; i < contours.Count; i++)
            {
                const Contour* contour = &contours.Data[i];

                Contour snapped = {};
                if (snapToGrid)
                {
                    snapped.Closed = contour->Points.Count ? contour->Closed : false;
                    snapped.Points = SArray_Make<Point>(arena, max(1u, contour->Points.Count));
                    for (u32 j = 0; j < contour->Points.Count; j++)
                    {
                        SArray_Push(&snapped.Points, contour->Points.Data[j]);
                    }
                    SnapContourToPixelGrid(&snapped.Points, snapped.Closed, halfWidth);
                    contour = &snapped;
                }

                if (!TessellateStrokeContour(writer, arena, *contour, style, halfWidth, snapToGrid, color))
                {
                    return false;
                }
            }
            return true;
        }

        bool ValidateStrokeStyle(const PathStrokeStyle& style)
        {
            return IsFinite(style.Width) && style.Width > 0.0f && IsFinite(style.MiterLimit) && style.MiterLimit >= 1.0f
                   && (style.Join == PathStrokeJoin::Miter || style.Join == PathStrokeJoin::Bevel || style.Join == PathStrokeJoin::Round)
                   && (style.Cap == PathStrokeCap::Butt || style.Cap == PathStrokeCap::Square || style.Cap == PathStrokeCap::Round);
        }

        PathStrokeStyle& EnsureStrokeStyle(PathStyle* style)
        {
            if (!style->StrokeStyle.Set)
            {
                style->StrokeStyle = PathStrokeStyle{};
            }
            return style->StrokeStyle.Value;
        }

        bool IntersectsClip(f32 minimumX, f32 minimumY, f32 maximumX, f32 maximumY, Rect32 clip)
        {
            return !(maximumX < (f32)clip.Left || minimumX > (f32)clip.Right || maximumY < (f32)clip.Top || minimumY > (f32)clip.Bottom);
        }
    }

    PathInternal::MeshWriter::MeshWriter(SArray<MeshVertex>* vertices, SArray<u32>* indices)
        : Vertices(vertices), Indices(indices), VertexStart(vertices ? vertices->Count : 0), IndexStart(indices ? indices->Count : 0)
    {
        Failed = vertices == nullptr || indices == nullptr;
    }

    bool PathInternal::MeshWriter::EnsureAdditional(u32 vertexCount, u32 indexCount)
    {
        if (Failed || !Vertices || !Indices) return false;

        u32 requiredVertices = 0;
        u32 requiredIndices = 0;
        if (!CheckedAdd(Vertices->Count, vertexCount, &requiredVertices) || !CheckedAdd(Indices->Count, indexCount, &requiredIndices)
            || !EnsureArrayCapacity(Vertices, requiredVertices) || !EnsureArrayCapacity(Indices, requiredIndices))
        {
            Failed = true;
            return false;
        }
        return true;
    }

    bool PathInternal::MeshWriter::Allocate(u32 vertexCount, u32 indexCount, MeshBlock* block)
    {
        return Reserve(vertexCount, indexCount, block) && Commit(*block, vertexCount, indexCount);
    }

    bool PathInternal::MeshWriter::Reserve(u32 vertexCapacity, u32 indexCapacity, MeshBlock* block)
    {
        if (!block || !EnsureAdditional(vertexCapacity, indexCapacity))
        {
            Failed = true;
            return false;
        }

        block->VertexBase = Vertices->Count;
        block->IndexBase = Indices->Count;
        block->VertexCapacity = vertexCapacity;
        block->IndexCapacity = indexCapacity;
        block->Vertices = vertexCapacity > 0 ? Vertices->Data + Vertices->Count : nullptr;
        block->Indices = indexCapacity > 0 ? Indices->Data + Indices->Count : nullptr;
        return true;
    }

    bool PathInternal::MeshWriter::Commit(const MeshBlock& block, u32 vertexCount, u32 indexCount)
    {
        if (Failed || !Vertices || !Indices || block.VertexBase != Vertices->Count || block.IndexBase != Indices->Count
            || vertexCount > block.VertexCapacity || indexCount > block.IndexCapacity)
        {
            Failed = true;
            return false;
        }

        Vertices->Count += vertexCount;
        Indices->Count += indexCount;
        return true;
    }

    void PathInternal::MeshWriter::Rollback()
    {
        if (Vertices && VertexStart <= Vertices->Count) Vertices->Count = VertexStart;
        if (Indices && IndexStart <= Indices->Count) Indices->Count = IndexStart;
        Failed = false;
    }

    u32 PathInternal::MeshWriter::WrittenVertexCount() const
    {
        return Vertices && Vertices->Count >= VertexStart ? Vertices->Count - VertexStart : 0;
    }

    u32 PathInternal::MeshWriter::WrittenIndexCount() const
    {
        return Indices && Indices->Count >= IndexStart ? Indices->Count - IndexStart : 0;
    }

    PathStyle& PathStyle::Fill(Color color)
    {
        FillColor = color;
        return *this;
    }

    PathStyle& PathStyle::Stroke(Color color, f32 width)
    {
        S_FAIL_IF(!IsFinite(width) || width <= 0.0f);
        PathStrokeStyle& stroke = EnsureStrokeStyle(this);
        stroke.StrokeColor = color;
        stroke.Width = width;
        return *this;
    }

    PathStyle& PathStyle::AlignStrokeToPixelGrid(bool align)
    {
        EnsureStrokeStyle(this).AlignToPixelGrid = align;
        return *this;
    }

    PathStyle& PathStyle::Join(PathStrokeJoin join)
    {
        S_FAIL_IF(join != PathStrokeJoin::Miter && join != PathStrokeJoin::Bevel && join != PathStrokeJoin::Round);
        EnsureStrokeStyle(this).Join = join;
        return *this;
    }

    PathStyle& PathStyle::Cap(PathStrokeCap cap)
    {
        S_FAIL_IF(cap != PathStrokeCap::Butt && cap != PathStrokeCap::Square && cap != PathStrokeCap::Round);
        EnsureStrokeStyle(this).Cap = cap;
        return *this;
    }

    PathStyle& PathStyle::MiterLimit(f32 limit)
    {
        S_FAIL_IF(!IsFinite(limit) || limit < 1.0f);
        EnsureStrokeStyle(this).MiterLimit = limit;
        return *this;
    }

    PathStyle& PathStyle::Rule(PathFillRule rule)
    {
        S_FAIL_IF(rule != PathFillRule::NonZero && rule != PathFillRule::EvenOdd);
        FillRule = rule;
        return *this;
    }

    PathBuilder::PathBuilder(SArena* arena, u32 initialCapacity)
    {
        S_FAIL_IF(arena == nullptr || initialCapacity == 0);
        Commands = SArray_Make<PathCommand>(arena, initialCapacity);
    }

    PathBuilder& PathBuilder::MoveTo(f32 x, f32 y)
    {
        S_FAIL_IF(!AreFinite(x, y));
        SArray_Push(&Commands, { PathCommandKind::MoveTo, x, y });
        CurrentX = SubpathStartX = x;
        CurrentY = SubpathStartY = y;
        HasCurrent = true;
        HasOpenSubpath = true;
        return *this;
    }

    PathBuilder& PathBuilder::LineTo(f32 x, f32 y)
    {
        S_FAIL_IF(!AreFinite(x, y) || !HasCurrent);
        SArray_Push(&Commands, { PathCommandKind::LineTo, x, y });
        if (!HasOpenSubpath)
        {
            SubpathStartX = CurrentX;
            SubpathStartY = CurrentY;
            HasOpenSubpath = true;
        }
        CurrentX = x;
        CurrentY = y;
        return *this;
    }

    PathBuilder& PathBuilder::QuadraticTo(f32 controlX, f32 controlY, f32 x, f32 y)
    {
        S_FAIL_IF(!AreFinite(controlX, controlY, x, y) || !HasCurrent);
        SArray_Push(&Commands, { PathCommandKind::QuadraticTo, controlX, controlY, x, y });
        if (!HasOpenSubpath)
        {
            SubpathStartX = CurrentX;
            SubpathStartY = CurrentY;
            HasOpenSubpath = true;
        }
        CurrentX = x;
        CurrentY = y;
        return *this;
    }

    PathBuilder& PathBuilder::CubicTo(f32 control1X, f32 control1Y, f32 control2X, f32 control2Y, f32 x, f32 y)
    {
        S_FAIL_IF(!AreFinite(control1X, control1Y, control2X, control2Y, x, y) || !HasCurrent);
        SArray_Push(&Commands, {
                                   PathCommandKind::CubicTo,
                                   control1X,
                                   control1Y,
                                   control2X,
                                   control2Y,
                                   x,
                                   y,
                               });
        if (!HasOpenSubpath)
        {
            SubpathStartX = CurrentX;
            SubpathStartY = CurrentY;
            HasOpenSubpath = true;
        }
        CurrentX = x;
        CurrentY = y;
        return *this;
    }

    PathBuilder& PathBuilder::Arc(f32 centerX, f32 centerY, f32 radiusX, f32 radiusY, f32 startRadians, f32 sweepRadians)
    {
        S_FAIL_IF(!AreFinite(centerX, centerY, radiusX, radiusY, startRadians, sweepRadians) || radiusX <= 0.0f || radiusY <= 0.0f);
        const f32 startCos = cosf(startRadians);
        const f32 startSin = sinf(startRadians);
        const Point start = {
            centerX + radiusX * startCos,
            centerY + radiusY * startSin,
        };
        const Point end = {
            centerX + radiusX * cosf(startRadians + sweepRadians),
            centerY + radiusY * sinf(startRadians + sweepRadians),
        };
        S_FAIL_IF(!AreFinite(start.X, start.Y, end.X, end.Y));
        SArray_Push(&Commands, {
                                   PathCommandKind::Arc,
                                   centerX,
                                   centerY,
                                   radiusX,
                                   radiusY,
                                   startRadians,
                                   sweepRadians,
                                   startCos,
                                   startSin,
                               });
        if (!HasCurrent)
        {
            SubpathStartX = start.X;
            SubpathStartY = start.Y;
            HasCurrent = true;
            HasOpenSubpath = true;
        }
        else if (!HasOpenSubpath)
        {
            SubpathStartX = CurrentX;
            SubpathStartY = CurrentY;
            HasOpenSubpath = true;
        }
        CurrentX = end.X;
        CurrentY = end.Y;
        return *this;
    }

    PathBuilder& PathBuilder::ArcTo(f32 x1, f32 y1, f32 x2, f32 y2, f32 radius)
    {
        S_FAIL_IF(!AreFinite(x1, y1, x2, y2, radius) || radius <= 0.0f || !HasCurrent);
        ArcToGeometry geometry = {};
        S_FAIL_IF(!ComputeArcTo({ CurrentX, CurrentY }, { x1, y1 }, { x2, y2 }, radius, &geometry));
        SArray_Push(&Commands, {
                                   PathCommandKind::ArcTo,
                                   geometry.TangentStart.X,
                                   geometry.TangentStart.Y,
                                   geometry.Center.X,
                                   geometry.Center.Y,
                                   geometry.TangentEnd.X,
                                   geometry.TangentEnd.Y,
                                   geometry.SweepRadians,
                               });

        if (!HasOpenSubpath)
        {
            SubpathStartX = CurrentX;
            SubpathStartY = CurrentY;
            HasOpenSubpath = true;
        }
        CurrentX = geometry.TangentEnd.X;
        CurrentY = geometry.TangentEnd.Y;
        return *this;
    }

    PathBuilder& PathBuilder::Close()
    {
        S_FAIL_IF(!HasCurrent || !HasOpenSubpath);
        SArray_Push(&Commands, { PathCommandKind::Close });
        CurrentX = SubpathStartX;
        CurrentY = SubpathStartY;
        HasOpenSubpath = false;
        return *this;
    }

    PathView PathBuilder::View() const { return { Commands.Data, Commands.Count }; }

    bool PathInternal::Tessellate(SArena* arena, PathView path, const PathStyle& style, const Matrix3x2& transform, f32 dpiScale,
        f32 opacity, Rect32 physicalClip, PathInternal::MeshWriter* writer, bool allowPixelSnapping)
    {
        if (!arena || !writer || writer->Failed || !path.Commands || path.CommandCount == 0 || !ValidateTransform(transform, dpiScale)
            || !IsFinite(opacity) || physicalClip.Left >= physicalClip.Right || physicalClip.Top >= physicalClip.Bottom)
        {
            return false;
        }

        opacity = ClampUnit(opacity);
        const PathStrokeStyle* stroke = style.StrokeStyle.Set ? &style.StrokeStyle.Value : nullptr;
        if (opacity <= 0.0f || (style.FillRule != PathFillRule::NonZero && style.FillRule != PathFillRule::EvenOdd)
            || (!style.FillColor.Set && !stroke) || (stroke && !ValidateStrokeStyle(*stroke)))
        {
            return false;
        }

        SArray<Contour> contours = {};
        if (!FlattenPath(arena, path, transform, dpiScale, &contours))
        {
            return false;
        }

        f32 minimumX = FLT_MAX;
        f32 minimumY = FLT_MAX;
        f32 maximumX = -FLT_MAX;
        f32 maximumY = -FLT_MAX;
        bool hasPoints = false;
        for (u32 i = 0; i < contours.Count; i++)
        {
            const SArray<Point>& points = contours.Data[i].Points;
            for (u32 j = 0; j < points.Count; j++)
            {
                minimumX = min(minimumX, points.Data[j].X);
                minimumY = min(minimumY, points.Data[j].Y);
                maximumX = max(maximumX, points.Data[j].X);
                maximumY = max(maximumY, points.Data[j].Y);
                hasPoints = true;
            }
        }
        if (!hasPoints)
        {
            return false;
        }

        f32 cullExpansion = 1.0f;
        f32 strokeHalfWidth = 0.0f;
        bool snapStroke = false;
        if (stroke)
        {
            const f32 scale = MaximumPhysicalScale(transform, dpiScale);
            snapStroke = allowPixelSnapping && stroke->AlignToPixelGrid && IsTranslationOnly(transform);
            strokeHalfWidth = (snapStroke ? SnapThickness(stroke->Width, dpiScale) : stroke->Width * scale) * 0.5f;
            if (!IsFinite(strokeHalfWidth))
            {
                return false;
            }
            cullExpansion += strokeHalfWidth * max(1.0f, stroke->MiterLimit);
        }
        if (!IntersectsClip(minimumX - cullExpansion, minimumY - cullExpansion, maximumX + cullExpansion, maximumY + cullExpansion,
                physicalClip))
        {
            return false;
        }

        if (style.FillColor.Set && style.FillColor.Value.A != 0)
        {
            if (!TessellateFill(writer, arena, contours, style.FillRule, PackPremultipliedColor(style.FillColor.Value, opacity), true))
            {
                return false;
            }
        }

        if (stroke && stroke->StrokeColor.A != 0)
        {
            // For sub-1 px unsnapped strokes, keep the 1 px AA footprint and scale peak alpha
            // by physical width so total integrated coverage matches the requested width.
            const f32 strokeCoverage = snapStroke ? 1.0f : ClampUnit(strokeHalfWidth * 2.0f);
            if (!TessellateStroke(writer, arena, contours, *stroke, strokeHalfWidth, snapStroke,
                    PackPremultipliedColor(stroke->StrokeColor, opacity, strokeCoverage)))
            {
                return false;
            }
        }

        return !writer->Failed && writer->WrittenVertexCount() > 0 && writer->WrittenIndexCount() > 0;
    }
}
