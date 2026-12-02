#include "loopui/ui/layout.h"

#include "loopui/core/compiler.h"
#include "loopui/core/perf.h"
#include "loopui/core/utils.h"
#include <math.h>

namespace UI
{
    void LayoutScroll::Jump(u8 axis, f32 value)
    {
        if (!isfinite(value)) value = 0.0f;
        constexpr f32 c_min = -2147483648.0f;
        constexpr f32 c_max = 2147483520.0f; // largest f32 <= INT32_MAX
        if (value < c_min) value = c_min;
        else if (value > c_max) value = c_max;

        (axis == 0 ? PositionX : PositionY) = value;
        (axis == 0 ? TargetX : TargetY) = value;
        (axis == 0 ? Transform.TranslateX : Transform.TranslateY) = (i32)roundf(value);
    }

    namespace
    {
        struct MeasureEntry
        {
            Constraints Key;
            Size32 Size;
            Size32 MaxContentSize;
            u32 Baseline;
        };

        constexpr u8 kAxisX = 1u << 0;
        constexpr u8 kAxisY = 1u << 1;
        constexpr u8 kBothAxes = kAxisX | kAxisY;
        constexpr u32 c_noCache = UINT32_MAX;

        constexpr u8 kMeasureEntries = 4;
        struct MeasureCache
        {
            MeasureEntry First;
            MeasureEntry* Extra;
            u8 Count;
            u8 Next;
            u8 Live;
            u8 Last;

            S_FORCEINLINE MeasureEntry& Entry(u8 index) { return index == 0 ? First : Extra[index - 1]; }
            S_FORCEINLINE const MeasureEntry& Entry(u8 index) const { return index == 0 ? First : Extra[index - 1]; }
        };

        struct PassState
        {
            SArena* Scratch = nullptr;
            MeasureCache* Caches = nullptr;
            f32 AnimationRate = 1.0f;
            bool NeedsAnotherFrame = false;
            bool HasUnsettled = false;
            u32 (*PerfPlace)(LayoutNode*) = nullptr;
        };

        struct FlexLine
        {
            LayoutNode* First;
            u32 ChildCount;
            u32 MainAxisSize;
            u32 CrossAxisSize;

            u32 MaxAscent;
            u32 MaxDescent;
        };

        struct FlexLines
        {
            FlexLine* Lines;
            u32 Count;
        };

        S_FORCEINLINE bool IsMarginAuto(u16 value) { return value == MarginAuto; }
        S_FORCEINLINE u16 EffectiveMargin(u16 value) { return IsMarginAuto(value) ? 0 : value; }
        S_FORCEINLINE u8 MainAxisOf(const LayoutNode* element) { return (element->Layout.Direction == FlexDirection::Row) ? 0 : 1; }
        S_FORCEINLINE u32& SizeAxis(Size32& s, u8 axis) { return axis == 0 ? s.Width : s.Height; }
        S_FORCEINLINE u32 SizeAxis(const Size32& s, u8 axis) { return axis == 0 ? s.Width : s.Height; }
        S_FORCEINLINE i32& PointAxis(Point32& p, u8 axis) { return axis == 0 ? p.X : p.Y; }
        S_FORCEINLINE i32 RectMin(const Rect32& r, u8 axis) { return axis == 0 ? r.Left : r.Top; }
        S_FORCEINLINE i32 RectMax(const Rect32& r, u8 axis) { return axis == 0 ? r.Right : r.Bottom; }
        S_FORCEINLINE i32 RectExtent(const Rect32& r, u8 axis) { return max(0, RectMax(r, axis) - RectMin(r, axis)); }
        S_FORCEINLINE u16 EdgeLeading(const Edges& e, u8 axis) { return axis == 0 ? e.Left : e.Top; }
        S_FORCEINLINE u16 EdgeTrailing(const Edges& e, u8 axis) { return axis == 0 ? e.Right : e.Bottom; }
        S_FORCEINLINE u16 EdgeSum(const Edges& e, u8 axis) { return EdgeLeading(e, axis) + EdgeTrailing(e, axis); }
        S_FORCEINLINE u16 MarginSum(const Margin& m, u8 axis)
        {
            return EffectiveMargin(EdgeLeading(m, axis)) + EffectiveMargin(EdgeTrailing(m, axis));
        }
        S_FORCEINLINE Edges EffectiveMargins(const Margin& m)
        {
            Edges e;
            e.Left = EffectiveMargin(m.Left);
            e.Top = EffectiveMargin(m.Top);
            e.Right = EffectiveMargin(m.Right);
            e.Bottom = EffectiveMargin(m.Bottom);
            return e;
        }
        S_FORCEINLINE Rect32 DeflateRect(const Rect32& r, const Edges& e)
        {
            return { r.Left + e.Left, r.Top + e.Top, r.Right - e.Right, r.Bottom - e.Bottom };
        }
        S_FORCEINLINE const Size& SizeSpec(const LayoutNode* el, u8 axis) { return axis == 0 ? el->Layout.Width : el->Layout.Height; }
        S_FORCEINLINE const Size& MinSpec(const LayoutNode* el, u8 axis) { return axis == 0 ? el->Layout.MinWidth : el->Layout.MinHeight; }
        S_FORCEINLINE const Size& MaxSpec(const LayoutNode* el, u8 axis) { return axis == 0 ? el->Layout.MaxWidth : el->Layout.MaxHeight; }
        S_FORCEINLINE u16 FrameLeading(const LayoutNode* el, u8 axis)
        {
            return EffectiveMargin(EdgeLeading(el->Layout.Margin, axis)) + EdgeLeading(el->Layout.Border, axis)
                   + EdgeLeading(el->Layout.Padding, axis);
        }
        S_FORCEINLINE u16 FrameTrailing(const LayoutNode* el, u8 axis)
        {
            return EffectiveMargin(EdgeTrailing(el->Layout.Margin, axis)) + EdgeTrailing(el->Layout.Border, axis)
                   + EdgeTrailing(el->Layout.Padding, axis);
        }
        S_FORCEINLINE u16 FrameSum(const LayoutNode* el, u8 axis) { return FrameLeading(el, axis) + FrameTrailing(el, axis); }
        S_FORCEINLINE u16 BoxFrameSum(const LayoutNode* el, u8 axis)
        {
            return EdgeSum(el->Layout.Border, axis) + EdgeSum(el->Layout.Padding, axis);
        }
        S_FORCEINLINE u32 OuterFromBorderBox(u32 borderBox, const LayoutNode* el, u8 axis)
        {
            return max(borderBox, (u32)BoxFrameSum(el, axis)) + MarginSum(el->Layout.Margin, axis);
        }

        S_FORCEINLINE AlignItems EffectiveAlign(const LayoutNode* parent, const LayoutNode* child)
        {
            AlignItems align;
            switch (child->Layout.AlignSelf)
            {
            case AlignSelf::Start:
                align = AlignItems::Start;
                break;
            case AlignSelf::End:
                align = AlignItems::End;
                break;
            case AlignSelf::Center:
                align = AlignItems::Center;
                break;
            case AlignSelf::Stretch:
                align = AlignItems::Stretch;
                break;
            case AlignSelf::Baseline:
                align = AlignItems::Baseline;
                break;
            default:
                align = parent->Layout.AlignItems;
                break;
            }

            if (align == AlignItems::Baseline)
            {
                const SizeKind crossKind = SizeSpec(child, MainAxisOf(parent) ^ 1).Kind;
                if (parent->Layout.Direction != FlexDirection::Row || crossKind == SizeKind::Fill || crossKind == SizeKind::Percent)
                {
                    align = AlignItems::Start;
                }
            }
            if (align == AlignItems::Stretch && SizeSpec(child, MainAxisOf(parent) ^ 1).Kind != SizeKind::Fit) align = AlignItems::Start;
            return align;
        }

        S_FORCEINLINE AlignItems ResolvedAlign(const LayoutNode* parent, const LayoutNode* child, u8 crossAxis)
        {
            const bool leadingAuto = IsMarginAuto(EdgeLeading(child->Layout.Margin, crossAxis));
            const bool trailingAuto = IsMarginAuto(EdgeTrailing(child->Layout.Margin, crossAxis));
            if (leadingAuto) return trailingAuto ? AlignItems::Center : AlignItems::End;
            if (trailingAuto) return AlignItems::Start;
            return EffectiveAlign(parent, child);
        }

        S_FORCEINLINE u32 ChildAscent(const LayoutNode* child, u8 crossAxis)
        {
            return min(child->Geometry.Baseline, SizeAxis(child->Geometry.DesiredSize, crossAxis));
        }

        S_FORCEINLINE void AccumulateLineCross(FlexLine& line, const LayoutNode* parent, const LayoutNode* child, u8 crossAxis)
        {
            const u32 childCross = SizeAxis(child->Geometry.DesiredSize, crossAxis);
            line.CrossAxisSize = max(line.CrossAxisSize, childCross);

            if (ResolvedAlign(parent, child, crossAxis) != AlignItems::Baseline) return;

            const u32 ascent = ChildAscent(child, crossAxis);
            line.MaxAscent = max(line.MaxAscent, ascent);
            line.MaxDescent = max(line.MaxDescent, childCross - ascent);
            const u64 combined = (u64)line.MaxAscent + line.MaxDescent;
            line.CrossAxisSize = max(line.CrossAxisSize, combined > SizeUnbounded ? SizeUnbounded : (u32)combined);
        }

        S_FORCEINLINE u32 AddSat(u32 a, u64 b) { return b >= (u64)SizeUnbounded - a ? SizeUnbounded : a + (u32)b; }

        template <typename Fn> S_FORCEINLINE void ForEachLineChild(const FlexLine& line, Fn&& fn)
        {
            LayoutNode* child = line.First;
            for (u32 ci = 0; ci < line.ChildCount && child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Hierarchy.Next) S_PREFETCH(child->Hierarchy.Next);
                if (child->Layout.Position == Position::Absolute) continue;
                fn(child, ci);
                ci++;
            }
        }

        struct LineTotals
        {
            u32 Cross;
            u32 MaxMain;
        };

        LineTotals GetLineTotals(const FlexLines& lines, u16 crossGap)
        {
            LineTotals totals = {};
            u64 totalCross = 0;
            for (u32 i = 0; i < lines.Count; i++)
            {
                totalCross += lines.Lines[i].CrossAxisSize;
                totals.MaxMain = max(totals.MaxMain, lines.Lines[i].MainAxisSize);
            }
            if (lines.Count > 1) totalCross += (u64)crossGap * (lines.Count - 1);
            totals.Cross = totalCross > SizeUnbounded ? SizeUnbounded : (u32)totalCross;
            return totals;
        }

        S_FORCEINLINE bool StartsNewFlexLine(bool wrap, u32 mainAxisAvailable, u32 lineSize, u32 lineChildCount, u32 childSize, u16 gap)
        {
            return wrap && lineChildCount > 0 && mainAxisAvailable != SizeUnbounded && (u64)lineSize + childSize + gap > mainAxisAvailable;
        }

        void BuildFlexLines(LayoutNode* element, u32 mainAxisAvailable, SArena* scratch, FlexLines& lines, FlexLine* inlineBuf, u32 inlineCapacity)
        {
            const u8 mainAxis = MainAxisOf(element);
            const u8 crossAxis = mainAxis ^ 1;
            const u16 gap = element->Layout.Gap;
            const bool wrap = element->Layout.Wrap;

            u32 capacity = inlineCapacity;
            lines.Lines = inlineBuf;
            lines.Count = 1;
            FlexLine* line = &lines.Lines[0];
            *line = {};

            for (LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Layout.Position == Position::Absolute) continue;

                const u32 childMainSize = SizeAxis(child->Geometry.DesiredSize, mainAxis);

                if (StartsNewFlexLine(wrap, mainAxisAvailable, line->MainAxisSize, line->ChildCount, childMainSize, gap))
                {
                    if (lines.Count == capacity)
                    {
                        const u32 nextCap = max(64u, capacity * 2);
                        auto* grown = (FlexLine*)SArena_Alloc(scratch, sizeof(FlexLine) * nextCap, alignof(FlexLine));
                        memcpy(grown, lines.Lines, sizeof(FlexLine) * lines.Count);
                        lines.Lines = grown;
                        capacity = nextCap;
                    }
                    line = &lines.Lines[lines.Count++];
                    *line = {};
                }

                if (line->ChildCount == 0) line->First = child;
                line->MainAxisSize = AddSat(line->MainAxisSize, (u64)childMainSize + (line->ChildCount > 0 ? gap : 0));
                line->ChildCount++;
                AccumulateLineCross(*line, element, child, crossAxis);
            }
        }

        LineTotals RecomputeLineSizes(FlexLines& lines, LayoutNode* element, u8 mainAxis)
        {
            const u8 crossAxis = mainAxis ^ 1;
            for (u32 li = 0; li < lines.Count; ++li)
            {
                FlexLine& line = lines.Lines[li];
                u64 lineMain = 0;
                line.CrossAxisSize = 0;
                line.MaxAscent = 0;
                line.MaxDescent = 0;
                ForEachLineChild(line,
                    [&](LayoutNode* child, u32)
                    {
                        lineMain += SizeAxis(child->Geometry.DesiredSize, mainAxis);
                        AccumulateLineCross(line, element, child, crossAxis);
                    });
                lineMain += (line.ChildCount > 1) ? (u64)(element->Layout.Gap) * (line.ChildCount - 1) : 0;
                line.MainAxisSize = lineMain > SizeUnbounded ? SizeUnbounded : (u32)lineMain;
            }
            return GetLineTotals(lines, element->Layout.CrossGap);
        }

        S_FORCEINLINE u32 ConstraintMin(const Constraints& c, u8 axis) { return axis == 0 ? c.MinWidth : c.MinHeight; }
        S_FORCEINLINE u32 ConstraintMax(const Constraints& c, u8 axis) { return axis == 0 ? c.MaxWidth : c.MaxHeight; }
        S_FORCEINLINE bool ConstraintTight(const Constraints& c, u8 axis)
        {
            return (axis == 0 ? c.TightWidth : c.TightHeight) != 0;
        }
        S_FORCEINLINE void SetAxisLoose(Constraints& c, u8 axis, u32 maxAvail)
        {
            if (axis == 0)
            {
                c.MinWidth = 0;
                c.MaxWidth = maxAvail;
                c.TightWidth = 0;
            }
            else
            {
                c.MinHeight = 0;
                c.MaxHeight = maxAvail;
                c.TightHeight = 0;
            }
        }
        S_FORCEINLINE void SetAxisTight(Constraints& c, u8 axis, u32 exact)
        {
            if (axis == 0)
            {
                c.MinWidth = exact;
                c.MaxWidth = exact;
                c.TightWidth = 1;
                c.IndefiniteWidth = 0;
            }
            else
            {
                c.MinHeight = exact;
                c.MaxHeight = exact;
                c.TightHeight = 1;
                c.IndefiniteHeight = 0;
            }
        }
        S_FORCEINLINE void SetConstraintIndefinite(Constraints& c, u8 axis, bool indefinite)
        {
            if (axis == 0) c.IndefiniteWidth = indefinite ? 1 : 0;
            else c.IndefiniteHeight = indefinite ? 1 : 0;
        }
        S_FORCEINLINE u32 ConstraintBasis(const Constraints& c, u8 axis) { return axis == 0 ? c.PercentBasisWidth : c.PercentBasisHeight; }
        S_FORCEINLINE void SetConstraintBasis(Constraints& c, u8 axis, u32 basis)
        {
            if (axis == 0) c.PercentBasisWidth = basis;
            else c.PercentBasisHeight = basis;
        }
        S_FORCEINLINE void InheritBasis(Constraints& target, const Constraints& source)
        {
            target.PercentBasisWidth = source.PercentBasisWidth;
            target.PercentBasisHeight = source.PercentBasisHeight;
            target.MinContent = source.MinContent;
        }
        S_FORCEINLINE bool ConstraintDefinite(const Constraints& c, u8 axis)
        {
            const bool indefinite = axis == 0 ? c.IndefiniteWidth : c.IndefiniteHeight;
            return ConstraintMax(c, axis) != SizeUnbounded && !indefinite;
        }
        S_FORCEINLINE u32 SubSat(u32 a, u32 b) { return a > b ? a - b : 0; }
        S_FORCEINLINE u32 InnerAvailable(u32 outer, u16 frame) { return outer == SizeUnbounded ? SizeUnbounded : SubSat(outer, frame); }
        S_FORCEINLINE bool ConstraintsEqual(const Constraints& a, const Constraints& b)
        {
            return a.MinWidth == b.MinWidth && a.MaxWidth == b.MaxWidth && a.MinHeight == b.MinHeight && a.MaxHeight == b.MaxHeight
                   && a.PercentBasisWidth == b.PercentBasisWidth && a.PercentBasisHeight == b.PercentBasisHeight
                   && a.IndefiniteWidth == b.IndefiniteWidth && a.IndefiniteHeight == b.IndefiniteHeight
                   && a.TightWidth == b.TightWidth && a.TightHeight == b.TightHeight && a.MinContent == b.MinContent;
        }
        S_FORCEINLINE bool ResolveSpec(const Size& spec, const LayoutNode* el, u8 axis, u32 avail, u32 basis, bool definite, u32* out)
        {
            switch (spec.Kind)
            {
            case SizeKind::Pixels:
                *out = OuterFromBorderBox((u32)spec.Value, el, axis);
                return true;
            case SizeKind::Percent:
                if (!definite || basis == SizeUnbounded) return false;
                *out = OuterFromBorderBox((u32)((u64)basis * spec.Value / 100), el, axis);
                return true;
            case SizeKind::Fill:
                if (!definite) return false;
                *out = avail;
                return true;
            case SizeKind::Fit:
                return false;
            }
            return false;
        }

        S_FORCEINLINE bool ResolveBound(const Size& spec, u32 basis, const LayoutNode* el, u8 axis, u32* out)
        {
            if (spec.Kind == SizeKind::Fill) return false;
            if (spec.Kind == SizeKind::Pixels && spec.Value == 0) return false;
            return ResolveSpec(spec, el, axis, 0, basis, basis != SizeUnbounded, out);
        }

        Size32 MeasureElement(PassState& pass, LayoutNode* element, Constraints c);

        S_FORCEINLINE u32 ItemCrossOffset(const LayoutNode* parent, const LayoutNode* child, u8 crossAxis, const FlexLine& line)
        {
            const u32 childCross = SizeAxis(child->Geometry.DesiredSize, crossAxis);
            const u32 crossFree = SubSat(line.CrossAxisSize, childCross);

            switch (ResolvedAlign(parent, child, crossAxis))
            {
            case AlignItems::Center:
                return crossFree / 2;
            case AlignItems::End:
                return crossFree;
            case AlignItems::Baseline:
            {
                const u32 group = line.MaxAscent + line.MaxDescent;
                const u32 groupOffset = SubSat(line.CrossAxisSize, group) / 2;
                return min(groupOffset + SubSat(line.MaxAscent, ChildAscent(child, crossAxis)), crossFree);
            }
            default:
                return 0;
            }
        }

        struct CrossDistribution
        {
            u32 LineExtra = 0;
            u32 Start = 0;
            u32 Between = 0;
        };

        CrossDistribution DistributeLines(AlignContent align, u32 crossFree, u32 lineCount)
        {
            CrossDistribution dist = {};
            if (crossFree == 0 || lineCount == 0) return dist;

            switch (align)
            {
            case AlignContent::Stretch:
                dist.LineExtra = crossFree / lineCount;
                break;
            case AlignContent::Start:
                break;
            case AlignContent::Center:
                dist.Start = crossFree / 2;
                break;
            case AlignContent::End:
                dist.Start = crossFree;
                break;
            case AlignContent::SpaceBetween:
                dist.Between = (lineCount > 1) ? crossFree / (lineCount - 1) : 0;
                break;
            case AlignContent::SpaceAround:
                dist.Between = crossFree / lineCount;
                dist.Start = dist.Between / 2;
                break;
            case AlignContent::SpaceEvenly:
                dist.Between = crossFree / (lineCount + 1);
                dist.Start = dist.Between;
                break;
            }
            return dist;
        }

        CrossDistribution FinalizeFlexLines(const LayoutNode* element, FlexLines& lines, u32 crossAvailable)
        {
            CrossDistribution dist = {};
            if (!element->Layout.Wrap)
            {
                if (lines.Count == 1) lines.Lines[0].CrossAxisSize = crossAvailable;
                return dist;
            }

            const u32 totalLineCross = GetLineTotals(lines, element->Layout.CrossGap).Cross;
            dist = DistributeLines(element->Layout.AlignContent, SubSat(crossAvailable, totalLineCross), lines.Count);
            if (dist.LineExtra > 0)
            {
                for (u32 li = 0; li < lines.Count; ++li) lines.Lines[li].CrossAxisSize += dist.LineExtra;
            }
            return dist;
        }

        struct MainDistribution
        {
            u32 AutoMargin = 0;
            u32 Start = 0;
            u32 Between = 0;
            bool Distributed = false;
        };

        MainDistribution DistributeItems(const LayoutNode* element, const FlexLine& line, u8 mainAxis, u32 available)
        {
            u16 autoMarginCount = 0;
            if (element->HasAutoMarginChild)
            {
                ForEachLineChild(line,
                    [&](LayoutNode* child, u32)
                    {
                        if (IsMarginAuto(EdgeLeading(child->Layout.Margin, mainAxis))) autoMarginCount++;
                        if (IsMarginAuto(EdgeTrailing(child->Layout.Margin, mainAxis))) autoMarginCount++;
                    });
            }

            const u32 free = SubSat(available, line.MainAxisSize);
            MainDistribution dist = {};
            if (free == 0 && element->Layout.JustifyContent == JustifyContent::Start) return dist;

            dist.AutoMargin = autoMarginCount > 0 ? free / autoMarginCount : 0;
            const u32 justifyFree = autoMarginCount > 0 ? 0 : free;

            switch (element->Layout.JustifyContent)
            {
            case JustifyContent::Start:
                break;
            case JustifyContent::Center:
                dist.Start = justifyFree / 2;
                break;
            case JustifyContent::End:
                dist.Start = justifyFree;
                break;
            case JustifyContent::SpaceBetween:
                dist.Between = line.ChildCount > 1 ? justifyFree / (line.ChildCount - 1) : 0;
                dist.Distributed = true;
                break;
            case JustifyContent::SpaceAround:
                dist.Between = line.ChildCount > 0 ? justifyFree / line.ChildCount : 0;
                dist.Start = dist.Between / 2;
                dist.Distributed = true;
                break;
            case JustifyContent::SpaceEvenly:
                dist.Between = justifyFree / (line.ChildCount + 1);
                dist.Start = dist.Between;
                dist.Distributed = true;
                break;
            }
            return dist;
        }

        u32 FirstItemMainOffset(const LayoutNode* element, const FlexLine& line, u8 mainAxis, u32 available)
        {
            const LayoutNode* child = line.First;
            const MainDistribution dist = DistributeItems(element, line, mainAxis, available);
            const u32 before = IsMarginAuto(EdgeLeading(child->Layout.Margin, mainAxis)) ? dist.AutoMargin : 0;
            const u32 after = IsMarginAuto(EdgeTrailing(child->Layout.Margin, mainAxis)) ? dist.AutoMargin : 0;
            const u32 childSize = SizeAxis(child->Geometry.DesiredSize, mainAxis);

            if (element->Layout.Reverse)
            {
                return SubSat(SubSat(available, dist.Start + after), childSize);
            }
            return dist.Start + before;
        }

        u32 ContentBaselineAt(const LayoutNode* node, u32 contentCross)
        {
            const i32 offset = node->ContentBaseline;
            i32 baseline;
            switch ((BaselineAnchor)node->ContentBaselineAnchor)
            {
            case BaselineAnchor::Center:
                baseline = (i32)(contentCross / 2) + offset;
                break;
            case BaselineAnchor::Bottom:
                baseline = (i32)contentCross - offset;
                break;
            default:
                baseline = offset;
                break;
            }
            if (baseline < 0) return 0;
            return min((u32)baseline, contentCross);
        }

        u32 ResolveBaseline(PassState& pass, LayoutNode* element, Size32 outer)
        {
            const u32 topFrame = FrameLeading(element, 1);
            const u32 bottomFrame = FrameTrailing(element, 1);
            const u32 contentCross = SubSat(outer.Height, topFrame + bottomFrame);

            if (element->HasContentBaseline) return topFrame + ContentBaselineAt(element, contentCross);
            if (!element->Hierarchy.First) return SubSat(outer.Height, EffectiveMargin(element->Layout.Margin.Bottom));

            const bool horizontal = element->Layout.Direction == FlexDirection::Row;
            const u8 mainAxis = horizontal ? 0 : 1;
            const u8 crossAxis = mainAxis ^ 1;
            const u32 contentMain = SubSat(SizeAxis(outer, mainAxis), FrameSum(element, mainAxis));

            SArena* scratch = pass.Scratch;
            SArenaScope scratchScope(scratch);
            FlexLine stackLines[16];
            FlexLines lines = {};
            BuildFlexLines(element, contentMain, scratch, lines, stackLines, 16);
            if (!lines.Lines[0].First)
            {
                return SubSat(outer.Height, EffectiveMargin(element->Layout.Margin.Bottom));
            }
            if (!horizontal)
            {
                return topFrame + FirstItemMainOffset(element, lines.Lines[0], mainAxis, contentMain) + lines.Lines[0].First->Geometry.Baseline;
            }

            const CrossDistribution dist = FinalizeFlexLines(element, lines, contentCross);
            const FlexLine& line = lines.Lines[0];

            const LayoutNode* onBaseline = nullptr;
            if (element->Internal.HasBaselineChild)
            {
                ForEachLineChild(line,
                    [&](LayoutNode* child, u32)
                    {
                        if (!onBaseline && ResolvedAlign(element, child, crossAxis) == AlignItems::Baseline)
                        {
                            onBaseline = child;
                        }
                    });
            }

            const bool shared = onBaseline != nullptr;
            const LayoutNode* source = shared ? onBaseline : line.First;
            const u32 ascent = shared ? ChildAscent(source, crossAxis) : source->Geometry.Baseline;
            return topFrame + dist.Start + ItemCrossOffset(element, source, crossAxis, line) + ascent;
        }

        void ResolveScrollOverflow(LayoutNode* element, Size32 innerSize)
        {
            u32 overflow[2];
            for (u8 axis = 0; axis < 2; ++axis)
            {
                overflow[axis] = SubSat(SizeAxis(element->Geometry.ChildrenSize, axis), SizeAxis(innerSize, axis));
            }

            const bool hasOverflow = overflow[0] > 0 || overflow[1] > 0;
            const bool needsScroll =
                element->Layout.Overflow == Overflow::Scroll || (element->Layout.Overflow == Overflow::Auto && hasOverflow);

            element->Internal.Scrollable = needsScroll;
            element->Internal.ClipChildren = needsScroll || element->Layout.Overflow == Overflow::Hidden;
            element->Geometry.OverflowSize = needsScroll ? Size32{ overflow[0], overflow[1] } : Size32{};
        }

        void AdvanceScroll(PassState& pass, LayoutNode* element)
        {
            if (!element->Internal.Scrollable)
            {
                element->Scroll = {};
                return;
            }

            constexpr f32 kSnapThreshold = 0.01f;

            for (u8 axis = 0; axis < 2; axis++)
            {
                const u32 overflow = SizeAxis(element->Geometry.OverflowSize, axis);
                f32& current = axis == 0 ? element->Scroll.PositionX : element->Scroll.PositionY;
                f32& target = axis == 0 ? element->Scroll.TargetX : element->Scroll.TargetY;
                target = max(0.0f, min(target, (f32)overflow));

                const f32 diff = target - current;
                if (fabsf(diff) < kSnapThreshold)
                {
                    current = target;
                }
                else
                {
                    current += diff * pass.AnimationRate;
                    pass.NeedsAnotherFrame = true;
                }

                const i32 translated = (i32)roundf(current);
                if (axis == 0) element->Scroll.Transform.TranslateX = translated;
                else element->Scroll.Transform.TranslateY = translated;
            }
        }

        S_FORCEINLINE i32 InsetLeading(const Inset& e, u8 axis) { return axis == 0 ? e.Left : e.Top; }
        S_FORCEINLINE i32 InsetTrailing(const Inset& e, u8 axis) { return axis == 0 ? e.Right : e.Bottom; }

        void MeasureAbsoluteChildren(PassState& pass, LayoutNode* element, Size32 paddingBox)
        {
            if (!element->HasAbsoluteChild) return;
            for (LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Layout.Position != Position::Absolute) continue;

                Constraints c;
                SetAxisLoose(c, 0, paddingBox.Width);
                SetAxisLoose(c, 1, paddingBox.Height);
                c.PercentBasisWidth = paddingBox.Width;
                c.PercentBasisHeight = paddingBox.Height;
                for (u8 axis = 0; axis < 2; ++axis)
                {
                    if (SizeSpec(child, axis).Kind != SizeKind::Fit) continue;
                    const i32 leading = InsetLeading(child->Layout.Inset, axis);
                    const i32 trailing = InsetTrailing(child->Layout.Inset, axis);
                    const i32 room = (i32)SizeAxis(paddingBox, axis) - (leading == InsetAuto ? 0 : leading) - (trailing == InsetAuto ? 0 : trailing);
                    const u32 size = (u32)max(0, room);
                    const bool stretched = leading != InsetAuto && trailing != InsetAuto;
                    if (stretched) SetAxisTight(c, axis, size);
                    else SetAxisLoose(c, axis, size);
                }
                MeasureElement(pass, child, c);
            }
        }

        S_FORCEINLINE u8 DependsOnDefiniteSizeMask(const LayoutNode* node)
        {
            u8 mask = 0;
            for (u8 axis = 0; axis < 2; ++axis)
            {
                const SizeKind kind = SizeSpec(node, axis).Kind;
                if (kind == SizeKind::Fill || kind == SizeKind::Percent
                    || MinSpec(node, axis).Kind == SizeKind::Percent
                    || MaxSpec(node, axis).Kind == SizeKind::Percent)
                {
                    mask |= (u8)(1u << axis);
                }
            }
            return mask;
        }

        S_FORCEINLINE u16 EffectiveFlexGrow(const LayoutNode* child, u8 mainAxis)
        {
            const u16 grow = child->Layout.FlexGrow;
            return grow == 0 && SizeSpec(child, mainAxis).Kind == SizeKind::Fill ? 1 : grow;
        }

        S_FORCEINLINE u8 EffectiveFlexShrink(const LayoutNode* child, u8 mainAxis)
        {
            const SizeKind kind = SizeSpec(child, mainAxis).Kind;
            if (kind == SizeKind::Fill || kind == SizeKind::Percent) return 0;
            if (child->Layout.Overflow != Overflow::Visible || kind == SizeKind::Fit) return child->Layout.FlexShrink;
            return 0;
        }

        S_FORCEINLINE bool CanShrinkMain(const LayoutNode* child, u8 mainAxis)
        {
            if (EffectiveFlexShrink(child, mainAxis) == 0) return false;
            if (SizeSpec(child, mainAxis).Kind != SizeKind::Fit) return true;
            return (child->Internal.Shrinkable & (1u << mainAxis)) != 0;
        }

        S_FORCEINLINE u32 MainFlexBase(const LayoutNode* child, u8 mainAxis, u32 mainAvail, u32 mainResolvable, bool mainDefinite)
        {
            const Size& spec = SizeSpec(child, mainAxis);
            if (spec.Kind == SizeKind::Fill) return MarginSum(child->Layout.Margin, mainAxis);
            u32 base = 0;
            if (ResolveSpec(spec, child, mainAxis, mainAvail, mainResolvable, mainDefinite, &base)) return base;
            return SizeAxis(child->Geometry.DesiredSize, mainAxis);
        }

        S_FORCEINLINE bool HasMainBound(const LayoutNode* child, u8 mainAxis, u32 mainResolvable)
        {
            u32 dummy = 0;
            return ResolveBound(MinSpec(child, mainAxis), mainResolvable, child, mainAxis, &dummy)
                   || ResolveBound(MaxSpec(child, mainAxis), mainResolvable, child, mainAxis, &dummy);
        }

        S_FORCEINLINE void AccumulateChildMaxContent(Size32& children, const LayoutNode* child, u8 mainAxis)
        {
            for (u8 axis = 0; axis < 2; ++axis)
            {
                u32 childExtent;
                if (!ResolveSpec(SizeSpec(child, axis), child, axis, 0, 0, false, &childExtent))
                {
                    childExtent = SizeAxis(child->Geometry.MaxContentSize, axis) + FrameSum(child, axis);
                }
                u32& total = SizeAxis(children, axis);
                total = (axis == mainAxis) ? total + childExtent : max(total, childExtent);
            }
        }

        template <typename T, u32 InlineCap> struct InlineBuffer
        {
            T Stack[InlineCap];
            T* Data;

            InlineBuffer(SArena* scratch, u32 count)
            {
                Data = count > InlineCap ? (T*)SArena_Alloc(scratch, sizeof(T) * count, alignof(T)) : Stack;
            }
            S_FORCEINLINE T& operator[](u32 index) { return Data[index]; }
        };

        S_NOINLINE void ResolveShrinkLine(
            PassState& pass,
            const FlexLine& line,
            u8 mainAxis,
            u8 crossAxis,
            u32 mainResolvable,
            u32 crossAvail,
            bool crossDefinite,
            const Constraints& cc,
            u64 overflowAmount)
        {
            struct ShrinkItem
            {
                u32 Base;
                u32 Floor;
                bool Frozen;
            };

            SArenaScope shrinkScope(pass.Scratch);
            InlineBuffer<ShrinkItem, 16> items(pass.Scratch, line.ChildCount);

            auto MinContentFloor = [&](LayoutNode* child) -> u32
            {
                u32 floor = MarginSum(child->Layout.Margin, mainAxis);
                u32 bound;
                if (ResolveBound(MinSpec(child, mainAxis), mainResolvable, child, mainAxis, &bound)) floor = max(floor, bound);
                if (child->Layout.Overflow == Overflow::Visible && SizeSpec(child, mainAxis).Kind == SizeKind::Fit)
                {
                    const Size32 kept = child->Geometry.DesiredSize;
                    Constraints probe;
                    SetAxisLoose(probe, mainAxis, 1);
                    SetAxisLoose(probe, crossAxis, crossAvail);
                    SetConstraintIndefinite(probe, crossAxis, !crossDefinite);
                    InheritBasis(probe, cc);
                    probe.MinContent = 1;
                    MeasureElement(pass, child, probe);
                    floor = max(floor, SizeAxis(child->Geometry.DesiredSize, mainAxis));
                    child->Geometry.DesiredSize = kept;
                }
                return floor;
            };

            ForEachLineChild(line,
                [&](LayoutNode* child, u32 ci)
                {
                    const bool frozen = !CanShrinkMain(child, mainAxis);
                    items[ci] = { SizeAxis(child->Geometry.DesiredSize, mainAxis), frozen ? 0u : MinContentFloor(child), frozen };
                });

            for (u32 round = 0; round <= line.ChildCount; ++round)
            {
                u64 given = 0;
                u64 scaled = 0;
                ForEachLineChild(line,
                    [&](LayoutNode* child, u32 ci)
                    {
                        if (items[ci].Frozen) given += items[ci].Base - min(items[ci].Base, SizeAxis(child->Geometry.DesiredSize, mainAxis));
                        else scaled += (u64)EffectiveFlexShrink(child, mainAxis) * items[ci].Base;
                    });
                const u64 remaining = given >= overflowAmount ? 0 : overflowAmount - given;
                if (scaled == 0) break;

                bool clamped = false;
                ForEachLineChild(line,
                    [&](LayoutNode* child, u32 ci)
                    {
                        if (items[ci].Frozen) return;
                        const u64 weight = (u64)EffectiveFlexShrink(child, mainAxis) * items[ci].Base;
                        u64 delta = 0;
                        if (weight > 0)
                        {
                            if (remaining <= (UINT64_MAX - (scaled - 1)) / weight)
                                delta = (remaining * weight + scaled - 1) / scaled;
                            else
                                delta = (u64)ceil((f64)remaining * ((f64)weight / (f64)scaled));
                        }
                        u32 next = SubSat(items[ci].Base, delta > UINT32_MAX ? UINT32_MAX : (u32)delta);
                        if (next <= items[ci].Floor)
                        {
                            next = min(items[ci].Base, items[ci].Floor);
                            items[ci].Frozen = true;
                            clamped = true;
                        }
                        SizeAxis(child->Geometry.DesiredSize, mainAxis) = next;
                    });
                if (!clamped) break;
            }
        }

        S_NOINLINE void ResolveGrowLineBounded(
            PassState& pass,
            const FlexLine& line,
            u8 mainAxis,
            u32 mainAvail,
            u32 mainResolvable,
            bool mainDefinite,
            u64 gapsTotal)
        {
            struct GrowItem
            {
                u32 Base;
                u32 Min;
                u32 Max;
                u32 Target;
                i8 Violation;
                bool Frozen;
            };

            SArenaScope growScope(pass.Scratch);
            InlineBuffer<GrowItem, 16> items(pass.Scratch, line.ChildCount);

            ForEachLineChild(line,
                [&](LayoutNode* child, u32 ci)
                {
                    const u32 hyp = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                    const u32 flexBase = MainFlexBase(child, mainAxis, mainAvail, mainResolvable, mainDefinite);
                    u32 lo = MarginSum(child->Layout.Margin, mainAxis);
                    u32 hi = SizeUnbounded;
                    u32 bound = 0;
                    if (ResolveBound(MinSpec(child, mainAxis), mainResolvable, child, mainAxis, &bound)) lo = max(lo, bound);
                    if (ResolveBound(MaxSpec(child, mainAxis), mainResolvable, child, mainAxis, &bound)) hi = bound;
                    if (hi < lo) hi = lo;

                    const u16 grow = EffectiveFlexGrow(child, mainAxis);
                    items[ci] = { flexBase, lo, hi, hyp, 0, (grow == 0) || (flexBase > hyp) };
                });

            for (u32 round = 0; round <= line.ChildCount; ++round)
            {
                u64 used = gapsTotal;
                u32 weightSum = 0;
                ForEachLineChild(line,
                    [&](LayoutNode* child, u32 ci)
                    {
                        if (items[ci].Frozen) used += items[ci].Target;
                        else
                        {
                            used += items[ci].Base;
                            weightSum += EffectiveFlexGrow(child, mainAxis);
                        }
                    });
                if (weightSum == 0) break;

                const u32 remFree = used < mainAvail ? (u32)(mainAvail - used) : 0;
                u64 growAccum = 0;
                i64 totalViolation = 0;
                ForEachLineChild(line,
                    [&](LayoutNode* child, u32 ci)
                    {
                        GrowItem& item = items[ci];
                        if (item.Frozen)
                        {
                            item.Violation = 0;
                            return;
                        }
                        const u16 grow = EffectiveFlexGrow(child, mainAxis);
                        growAccum += (u64)remFree * grow;
                        const u32 growAmt = (u32)(growAccum / weightSum);
                        growAccum -= (u64)growAmt * weightSum;

                        const u32 unclamped = AddSat(item.Base, growAmt);
                        const u32 clamped = min(max(unclamped, item.Min), item.Max);
                        item.Target = clamped;
                        if (clamped > unclamped)
                        {
                            item.Violation = 1;
                            totalViolation += (i64)(clamped - unclamped);
                        }
                        else if (clamped < unclamped)
                        {
                            item.Violation = -1;
                            totalViolation -= (i64)(unclamped - clamped);
                        }
                        else
                        {
                            item.Violation = 0;
                        }
                    });

                if (totalViolation == 0) break;
                const i8 freezeSign = totalViolation > 0 ? 1 : -1;
                bool anyFrozen = false;
                for (u32 ci = 0; ci < line.ChildCount; ++ci)
                {
                    if (!items[ci].Frozen && items[ci].Violation == freezeSign)
                    {
                        items[ci].Frozen = true;
                        anyFrozen = true;
                    }
                }
                if (!anyFrozen) break;
            }

            ForEachLineChild(line,
                [&](LayoutNode* child, u32 ci)
                { SizeAxis(child->Geometry.DesiredSize, mainAxis) = items[ci].Target; });
        }

        Size32 FoldMaxContentSize(const LayoutNode* element, Size32 ownContent)
        {
            const u8 mainAxis = MainAxisOf(element);

            Size32 children = {};
            u32 inFlow = 0;
            for (const LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Layout.Position == Position::Absolute) continue;
                AccumulateChildMaxContent(children, child, mainAxis);
                inFlow++;
            }

            if (inFlow > 1) SizeAxis(children, mainAxis) += (u32)element->Layout.Gap * (inFlow - 1);

            return { max(children.Width, ownContent.Width), max(children.Height, ownContent.Height) };
        }

        Size32 MeasureChildren(PassState& pass, LayoutNode* element, Constraints cc, Size32* outChildrenMaxContent)
        {
            const u8 mainAxis = MainAxisOf(element);
            const u8 crossAxis = mainAxis ^ 1;
            const u32 mainAvail = ConstraintMax(cc, mainAxis);
            const u32 crossAvail = ConstraintMax(cc, crossAxis);
            const bool mainDefinite = ConstraintDefinite(cc, mainAxis);
            const bool crossDefinite = ConstraintDefinite(cc, crossAxis);
            const u32 mainResolvable = ConstraintBasis(cc, mainAxis);
            const bool wrap = element->Layout.Wrap != 0;
            const u16 gap = element->Layout.Gap;

            auto StretchesCross = [&](const LayoutNode* child)
            { return EffectiveAlign(element, child) == AlignItems::Stretch && (!wrap || element->Layout.AlignContent == AlignContent::Stretch); };

            auto WantsCrossSize = [&](const LayoutNode* child)
            {
                const SizeKind kind = SizeSpec(child, crossAxis).Kind;
                if (kind == SizeKind::Fill || StretchesCross(child)) return true;
                return kind == SizeKind::Percent && ConstraintBasis(cc, crossAxis) != SizeUnbounded;
            };

            auto ProbeLoose = [&](LayoutNode* child)
            {
                const bool stretches = crossDefinite && !wrap && StretchesCross(child);
                Constraints probe;
                SetAxisLoose(probe, mainAxis, SizeUnbounded);
                if (stretches) SetAxisTight(probe, crossAxis, crossAvail);
                else
                {
                    SetAxisLoose(probe, crossAxis, crossAvail);
                    SetConstraintIndefinite(probe, crossAxis, !crossDefinite);
                }
                InheritBasis(probe, cc);
                MeasureElement(pass, child, probe);
            };

            FlexLine stackLines[16];
            FlexLines lines = {};
            u64 singleConsumed = 0;
            u32 singleGrowWeight = 0;
            u64 singleShrinkScaled = 0;
            bool singleGrowHasBounds = false;
            bool anyWantsCross = false;

            if (!wrap)
            {
                lines.Lines = stackLines;
                lines.Count = 1;
                stackLines[0] = {};
            }

            const bool checkBaseline = element->Internal.HasBaselineChild != 0;
            for (LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Hierarchy.Next) S_PREFETCH(child->Hierarchy.Next);
                if (child->Layout.Position == Position::Absolute)
                {
                    child->NeedsBaseline = 0;
                    continue;
                }
                child->NeedsBaseline = element->NeedsBaseline || (checkBaseline && ResolvedAlign(element, child, crossAxis) == AlignItems::Baseline);

                const Size& spec = SizeSpec(child, mainAxis);
                u32 base = 0;
                bool resolved;
                if (spec.Kind == SizeKind::Fill)
                {
                    base = MarginSum(child->Layout.Margin, mainAxis);
                    resolved = mainDefinite && !wrap;
                }
                else
                {
                    resolved = ResolveSpec(spec, child, mainAxis, mainAvail, mainResolvable, mainDefinite, &base);
                }

                if (!resolved)
                {
                    ProbeLoose(child);
                    base = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                }
                else
                {
                    u32 bound;
                    if (ResolveBound(MaxSpec(child, mainAxis), mainResolvable, child, mainAxis, &bound)) base = min(base, bound);
                    if (ResolveBound(MinSpec(child, mainAxis), mainResolvable, child, mainAxis, &bound)) base = max(base, bound);
                    SizeAxis(child->Geometry.DesiredSize, mainAxis) = base;
                }

                if (!crossDefinite && !anyWantsCross && WantsCrossSize(child)) anyWantsCross = true;

                if (!wrap)
                {
                    FlexLine& line = stackLines[0];
                    if (line.ChildCount == 0) line.First = child;
                    line.ChildCount++;
                    singleConsumed += base;
                    const u16 grow = EffectiveFlexGrow(child, mainAxis);
                    singleGrowWeight += grow;
                    if (grow > 0 && !singleGrowHasBounds && HasMainBound(child, mainAxis, mainResolvable)) singleGrowHasBounds = true;
                    if (CanShrinkMain(child, mainAxis)) singleShrinkScaled += (u64)EffectiveFlexShrink(child, mainAxis) * base;
                }
            }

            SArena* scratch = pass.Scratch;
            SArenaScope lineScope(scratch);
            if (wrap)
            {
                BuildFlexLines(element, mainAvail, scratch, lines, stackLines, 16);
            }

            Size32 childrenMaxContent = {};
            u32 totalInFlow = 0;

            for (u32 li = 0; li < lines.Count; ++li)
            {
                FlexLine& line = lines.Lines[li];
                const u64 gapsTotal = (line.ChildCount > 1) ? (u64)gap * (line.ChildCount - 1) : 0;

                u64 consumed = 0;
                u32 growWeight = 0;
                u64 shrinkScaled = 0;
                bool growHasBounds = false;

                if (!wrap)
                {
                    consumed = singleConsumed + gapsTotal;
                    growWeight = singleGrowWeight;
                    shrinkScaled = singleShrinkScaled;
                    growHasBounds = singleGrowHasBounds;
                }
                else
                {
                    ForEachLineChild(line,
                        [&](LayoutNode* child, u32)
                        {
                            const u32 base = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                            consumed += base;
                            const u16 grow = EffectiveFlexGrow(child, mainAxis);
                            growWeight += grow;
                            if (grow > 0 && !growHasBounds && HasMainBound(child, mainAxis, mainResolvable)) growHasBounds = true;
                            if (CanShrinkMain(child, mainAxis)) shrinkScaled += (u64)EffectiveFlexShrink(child, mainAxis) * base;
                        });
                    consumed += gapsTotal;
                }

                const u32 freeSpace = (mainDefinite && consumed < mainAvail) ? (u32)(mainAvail - consumed) : 0;
                const u64 overflowAmount = (mainDefinite && consumed > mainAvail) ? (consumed - mainAvail) : 0;

                const bool shrankLine = overflowAmount > 0 && shrinkScaled > 0;
                const bool grewWithBounds = freeSpace > 0 && growWeight > 0 && growHasBounds;
                if (shrankLine)
                {
                    ResolveShrinkLine(pass, line, mainAxis, crossAxis, mainResolvable, crossAvail, crossDefinite, cc, overflowAmount);
                }
                else if (grewWithBounds)
                {
                    ResolveGrowLineBounded(pass, line, mainAxis, mainAvail, mainResolvable, mainDefinite, gapsTotal);
                }

                if (freeSpace == 0 && !wrap && mainDefinite && growWeight > 0)
                {
                    ForEachLineChild(line,
                        [&](LayoutNode* child, u32)
                        {
                            if (SizeSpec(child, mainAxis).Kind == SizeKind::Fill) ProbeLoose(child);
                        });
                }

                u64 growAccum = 0;
                u64 lineMain = 0;
                line.CrossAxisSize = 0;
                line.MaxAscent = 0;
                line.MaxDescent = 0;

                ForEachLineChild(line,
                    [&](LayoutNode* child, u32)
                    {
                        u32 finalMain = SizeAxis(child->Geometry.DesiredSize, mainAxis);

                        const u16 grow = EffectiveFlexGrow(child, mainAxis);
                        const bool grew = freeSpace > 0 && grow > 0 && growWeight > 0;
                        if (grew && !grewWithBounds)
                        {
                            growAccum += (u64)freeSpace * grow;
                            const u32 growAmt = (u32)(growAccum / growWeight);
                            growAccum -= (u64)growAmt * growWeight;
                            finalMain += growAmt;
                        }

                        const bool stretchCross = crossDefinite && lines.Count == 1 && StretchesCross(child);
                        const bool probeStretched = crossDefinite && !wrap && StretchesCross(child);
                        const bool needsSettle = shrankLine || grew || stretchCross != probeStretched
                                                 || SizeSpec(child, mainAxis).Kind != SizeKind::Fit
                                                 || (child->Internal.SizeSensitive & (1u << mainAxis)) != 0;

                        if (needsSettle)
                        {
                            Constraints settled;
                            SetAxisTight(settled, mainAxis, finalMain);
                            if (stretchCross) SetAxisTight(settled, crossAxis, crossAvail);
                            else
                            {
                                SetAxisLoose(settled, crossAxis, crossAvail);
                                SetConstraintIndefinite(settled, crossAxis, !crossDefinite);
                            }
                            InheritBasis(settled, cc);
                            MeasureElement(pass, child, settled);
                        }

                        lineMain += SizeAxis(child->Geometry.DesiredSize, mainAxis);
                        AccumulateLineCross(line, element, child, crossAxis);
                        AccumulateChildMaxContent(childrenMaxContent, child, mainAxis);
                        totalInFlow++;
                    });

                lineMain += gapsTotal;
                line.MainAxisSize = lineMain > SizeUnbounded ? SizeUnbounded : (u32)lineMain;
            }

            LineTotals totals = GetLineTotals(lines, element->Layout.CrossGap);

            bool anyCrossRemeasured = false;
            if (!crossDefinite && anyWantsCross)
            {
                for (u32 li = 0; li < lines.Count; ++li)
                {
                    FlexLine& line = lines.Lines[li];
                    ForEachLineChild(line,
                        [&](LayoutNode* child, u32)
                        {
                            if (!WantsCrossSize(child)) return;

                            const u32 offer = line.CrossAxisSize;
                            if (offer == 0) return;

                            const u8 crossBit = (u8)(1u << crossAxis);
                            if (offer == SizeAxis(child->Geometry.DesiredSize, crossAxis)
                                && (child->Internal.SizeSensitive & crossBit) == 0
                                && (DependsOnDefiniteSizeMask(child) & crossBit) == 0)
                            {
                                return;
                            }

                            const bool stretches = EffectiveAlign(element, child) == AlignItems::Stretch;
                            const u32 finalMain = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                            Constraints resolved;
                            SetAxisTight(resolved, mainAxis, finalMain);
                            if (stretches) SetAxisTight(resolved, crossAxis, offer);
                            else
                            {
                                SetAxisLoose(resolved, crossAxis, offer);
                                SetConstraintIndefinite(resolved, crossAxis, true);
                            }
                            InheritBasis(resolved, cc);
                            MeasureElement(pass, child, resolved);
                            anyCrossRemeasured = true;
                        });
                }
                if (anyCrossRemeasured)
                {
                    totals = RecomputeLineSizes(lines, element, mainAxis);
                    childrenMaxContent = FoldMaxContentSize(element, {});
                }
            }
            if (!anyCrossRemeasured && totalInFlow > 1)
            {
                SizeAxis(childrenMaxContent, mainAxis) += (u32)gap * (totalInFlow - 1);
            }

            if (outChildrenMaxContent) *outChildrenMaxContent = childrenMaxContent;
            Size32 content;
            SizeAxis(content, mainAxis) = totals.MaxMain;
            SizeAxis(content, crossAxis) = totals.Cross;
            return content;
        }

        void MeasureContent(PassState& pass, LayoutNode* element, Constraints inner, Size32* content, Size32* maxContent)
        {
            *content = {};
            Size32 childrenMax = {};
            if (element->Hierarchy.First)
            {
                *content = MeasureChildren(pass, element, inner, &childrenMax);
            }
            Size32 ownMax = {};
            if (element->Measure)
            {
                element->HasContentMaxSize = 0;
                const Size32 own = element->Measure(element, inner);
                content->Width = max(content->Width, own.Width);
                content->Height = max(content->Height, own.Height);
                ownMax = element->HasContentMaxSize ? element->ContentMaxSize : own;
            }
            *maxContent = { max(childrenMax.Width, ownMax.Width), max(childrenMax.Height, ownMax.Height) };
        }

        S_FORCEINLINE Size32 MeasureLeaf(PassState& pass, LayoutNode* element, const Constraints& c)
        {
            Perf::Count(Perf::Counter::LayoutComputed);
            if (pass.PerfPlace) [[unlikely]]
            {
                const u32 prev = Perf::EnterLayout(pass.PerfPlace(element));
                Perf::SetScope(prev);
            }

            u32 outer[2];
            for (u8 axis = 0; axis < 2; ++axis)
            {
                const u32 avail = ConstraintMax(c, axis);
                const u32 basis = ConstraintBasis(c, axis);
                u32 val;
                if (ConstraintTight(c, axis))
                {
                    val = avail;
                }
                else if (!ResolveSpec(SizeSpec(element, axis), element, axis, avail, basis, ConstraintDefinite(c, axis), &val))
                {
                    val = FrameSum(element, axis);
                }

                u32 lo = 0;
                u32 hi = SizeUnbounded;
                u32 bound;
                if (ResolveBound(MaxSpec(element, axis), basis, element, axis, &bound)) hi = bound;
                if (ResolveBound(MinSpec(element, axis), basis, element, axis, &bound)) lo = bound;
                outer[axis] = max(min(val, hi), lo);
            }

            const Size32 result = { outer[0], outer[1] };
            element->Geometry.ChildrenSize = {};
            element->Geometry.MaxContentSize = {};
            element->Geometry.DesiredSize = result;
            element->Geometry.Baseline = element->NeedsBaseline
                                             ? (element->HasContentBaseline
                                                     ? FrameLeading(element, 1) + ContentBaselineAt(element, SubSat(result.Height, FrameSum(element, 1)))
                                                     : SubSat(result.Height, EffectiveMargin(element->Layout.Margin.Bottom)))
                                             : 0;
            return result;
        }

        Constraints CanonicalOffer(const LayoutNode* element, const Constraints& offer)
        {
            Constraints c;
            c.MinContent = offer.MinContent;
            for (u8 axis = 0; axis < 2; ++axis)
            {
                const SizeKind kind = SizeSpec(element, axis).Kind;
                const bool tight = ConstraintTight(offer, axis);
                const bool percentBound = MinSpec(element, axis).Kind == SizeKind::Percent || MaxSpec(element, axis).Kind == SizeKind::Percent;
                const bool percentSize = !tight && kind == SizeKind::Percent;
                if (percentBound || percentSize) SetConstraintBasis(c, axis, ConstraintBasis(offer, axis));

                const u32 avail = ConstraintMax(offer, axis);
                if (tight)
                {
                    SetAxisTight(c, axis, avail);
                }
                else if (kind != SizeKind::Pixels)
                {
                    SetAxisLoose(c, axis, avail);
                    if (kind != SizeKind::Fit) SetConstraintIndefinite(c, axis, !ConstraintDefinite(offer, axis));
                }
            }
            return c;
        }

        Size32 ComputeElement(PassState& pass, LayoutNode* element, Constraints c)
        {
            Perf::Count(Perf::Counter::LayoutComputed);
            const u32 previousScope = pass.PerfPlace ? Perf::EnterLayout(pass.PerfPlace(element)) : Perf::NoElement;
            const u16 frame[2] = { FrameSum(element, 0), FrameSum(element, 1) };

            u32 outer[2] = { 0, 0 };
            bool loose[2] = { false, false };
            u32 lo[2] = { 0, 0 };
            u32 hi[2] = { SizeUnbounded, SizeUnbounded };
            Constraints inner;
            inner.MinContent = c.MinContent;

            for (u8 axis = 0; axis < 2; ++axis)
            {
                const u32 avail = ConstraintMax(c, axis);
                const Size& spec = SizeSpec(element, axis);
                const bool definite = ConstraintDefinite(c, axis);
                const u32 basis = ConstraintBasis(c, axis);

                if (ConstraintTight(c, axis))
                {
                    outer[axis] = avail;
                }
                else
                {
                    loose[axis] = !ResolveSpec(spec, element, axis, avail, basis, definite, &outer[axis]);
                }

                u32 bound;
                if (ResolveBound(MaxSpec(element, axis), basis, element, axis, &bound)) hi[axis] = bound;
                if (ResolveBound(MinSpec(element, axis), basis, element, axis, &bound)) lo[axis] = bound;

                u32 offered = loose[axis] ? avail : outer[axis];
                offered = max(min(offered, hi[axis]), lo[axis]);
                const u32 innerAvail = InnerAvailable(offered, frame[axis]);
                SetAxisLoose(inner, axis, innerAvail);

                SetConstraintBasis(inner, axis, loose[axis] ? SizeUnbounded : innerAvail);
                SetConstraintIndefinite(inner, axis, loose[axis]);
            }

            Size32 content = {};
            Size32 maxContent = {};
            MeasureContent(pass, element, inner, &content, &maxContent);

            u32 fitted[2];
            bool reflow = false;
            for (u8 axis = 0; axis < 2; ++axis)
            {
                fitted[axis] = loose[axis] ? SizeAxis(content, axis) + frame[axis] : outer[axis];
                outer[axis] = max(min(fitted[axis], hi[axis]), lo[axis]);
                if (loose[axis] && outer[axis] != fitted[axis]) reflow = true;
            }

            if (reflow)
            {
                for (u8 axis = 0; axis < 2; ++axis)
                {
                    if (!loose[axis] || outer[axis] == fitted[axis]) continue;

                    const u32 innerAvail = InnerAvailable(outer[axis], frame[axis]);
                    SetAxisLoose(inner, axis, innerAvail);
                    SetConstraintBasis(inner, axis, innerAvail);
                    SetConstraintIndefinite(inner, axis, false);
                }
                MeasureContent(pass, element, inner, &content, &maxContent);
            }

            element->Geometry.ChildrenSize = content;
            element->Geometry.MaxContentSize = maxContent;

            const Size32 result = { outer[0], outer[1] };
            element->Geometry.DesiredSize = result;
            element->Geometry.Baseline = element->NeedsBaseline ? ResolveBaseline(pass, element, result) : 0;

            const u32 boxEdge[2] = { (u32)MarginSum(element->Layout.Margin, 0) + EdgeSum(element->Layout.Border, 0),
                (u32)MarginSum(element->Layout.Margin, 1) + EdgeSum(element->Layout.Border, 1) };
            MeasureAbsoluteChildren(pass, element, { SubSat(result.Width, boxEdge[0]), SubSat(result.Height, boxEdge[1]) });
            if (pass.PerfPlace) Perf::SetScope(previousScope);
            return result;
        }

        S_FORCEINLINE bool ConstraintIndefinite(const Constraints& c, u8 axis) { return axis == 0 ? c.IndefiniteWidth : c.IndefiniteHeight; }

        bool ReusableAt(const LayoutNode* element, const MeasureEntry& entry, const Constraints& c, u8 selfMask, u8 subtreeMask)
        {
            if (entry.Key.MinContent != c.MinContent) return false;
            for (u8 axis = 0; axis < 2; ++axis)
            {
                const u8 bit = (u8)(1u << axis);
                const bool axisSubtreeSensitive = (subtreeMask & bit) != 0;
                const bool axisSelfIndependent = (selfMask & bit) == 0;
                if (ConstraintBasis(entry.Key, axis) != ConstraintBasis(c, axis)) return false;
                if (ConstraintMin(entry.Key, axis) == ConstraintMin(c, axis) && ConstraintMax(entry.Key, axis) == ConstraintMax(c, axis)
                    && ConstraintTight(entry.Key, axis) == ConstraintTight(c, axis)
                    && ((!axisSubtreeSensitive && axisSelfIndependent) || ConstraintIndefinite(entry.Key, axis) == ConstraintIndefinite(c, axis)))
                {
                    continue;
                }
                if (axisSubtreeSensitive) return false;
                const u32 size = SizeAxis(entry.Size, axis);
                if (ConstraintTight(c, axis) && ConstraintMax(c, axis) == size && ConstraintMax(entry.Key, axis) >= size)
                {
                    continue;
                }
                if (!ConstraintTight(c, axis) && axisSelfIndependent && ConstraintMin(c, axis) >= ConstraintMin(entry.Key, axis)
                    && ConstraintMin(c, axis) <= size && size <= ConstraintMax(c, axis))
                {
                    const u32 maxContentOuter = SizeAxis(entry.MaxContentSize, axis) + FrameSum(element, axis);
                    if (ConstraintMax(entry.Key, axis) >= maxContentOuter && ConstraintMax(c, axis) >= maxContentOuter)
                    {
                        continue;
                    }
                }
                return false;
            }
            return true;
        }

        S_FORCEINLINE void UseEntry(PassState& pass, LayoutNode* element, MeasureCache& cache, u8 index)
        {
            const MeasureEntry& entry = cache.Entry(index);
            element->Geometry.DesiredSize = entry.Size;
            element->Geometry.MaxContentSize = entry.MaxContentSize;
            element->Geometry.Baseline = entry.Baseline;
            cache.Last = index;
            if (cache.Live != index) pass.HasUnsettled = true;
            Perf::Count(Perf::Counter::LayoutCached);
        }

        S_NOINLINE bool TryReuseCached(PassState& pass, LayoutNode* element, MeasureCache& cache, const Constraints& c)
        {
            const u8 selfMask = DependsOnDefiniteSizeMask(element);
            for (u8 i = 0; i < cache.Count; ++i)
            {
                if (!ReusableAt(element, cache.Entry(i), c, selfMask, element->Internal.SizeSensitive)) continue;
                UseEntry(pass, element, cache, i);
                return true;
            }
            return false;
        }

        Size32 MeasureElement(PassState& pass, LayoutNode* element, Constraints offer)
        {
            if (element->MeasureIndex == c_noCache)
            {
                return MeasureLeaf(pass, element, offer);
            }

            const Constraints c = CanonicalOffer(element, offer);
            MeasureCache& cache = pass.Caches[element->MeasureIndex];
            if (cache.Count > 0)
            {
                for (u8 i = 0; i < cache.Count; ++i)
                {
                    if (!ConstraintsEqual(cache.Entry(i).Key, c)) continue;
                    UseEntry(pass, element, cache, i);
                    return cache.Entry(i).Size;
                }
                if (element->Internal.SizeSensitive != kBothAxes && TryReuseCached(pass, element, cache, c))
                {
                    return element->Geometry.DesiredSize;
                }
            }

            const Size32 result = ComputeElement(pass, element, c);
            const u8 slot = cache.Next;
            if (slot > 0 && !cache.Extra)
            {
                cache.Extra = (MeasureEntry*)SArena_Alloc(pass.Scratch, sizeof(MeasureEntry) * (kMeasureEntries - 1), alignof(MeasureEntry));
            }
            cache.Entry(slot) = { c, result, element->Geometry.MaxContentSize, element->Geometry.Baseline };
            cache.Next = (u8)((slot + 1) % kMeasureEntries);
            if (cache.Count < kMeasureEntries) cache.Count++;
            cache.Live = cache.Last = slot;
            return result;
        }

        struct SubtreeFlags
        {
            u8 SizeSensitive;
            u8 Shrinkable;
        };

        S_FORCEINLINE SubtreeFlags PrepareLeaf(LayoutNode* node, u32& cachedCount)
        {
            node->HasAbsoluteChild = 0;
            node->HasAutoMarginChild = 0;
            node->Internal.HasBaselineChild = 0;
            node->Internal.SizeSensitive = 0;
            const u8 selfDef = DependsOnDefiniteSizeMask(node);
            u8 shrinkable = (node->Layout.Overflow != Overflow::Visible ? kBothAxes : 0) | selfDef;
            if (node->Measure)
            {
                node->MeasureIndex = cachedCount++;
                shrinkable |= node->ContentMinHeightIsNatural ? kAxisX : kBothAxes;
            }
            else
            {
                node->MeasureIndex = c_noCache;
            }
            node->Internal.Shrinkable = shrinkable;
            return { selfDef, shrinkable };
        }

        SubtreeFlags PrepareSubtree(LayoutNode* node, u32& cachedCount)
        {
            if (!node->Hierarchy.First) return PrepareLeaf(node, cachedCount);

            const u8 mainAxis = MainAxisOf(node);
            const u8 crossAxis = mainAxis ^ 1;
            u8 sensitive = node->Layout.Wrap ? (u8)(1u << mainAxis) : 0;
            u8 shrinkable = sensitive;
            if (node->Layout.Overflow != Overflow::Visible) shrinkable |= kBothAxes;
            if (node->Measure) shrinkable |= node->ContentMinHeightIsNatural ? kAxisX : kBothAxes;

            bool hasAbsolute = false;
            bool hasAutoMargin = false;
            bool hasBaseline = false;

            node->MeasureIndex = cachedCount++;
            for (LayoutNode* child = node->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Hierarchy.Next) S_PREFETCH(child->Hierarchy.Next);
                const SubtreeFlags childFlags =
                    child->Hierarchy.First ? PrepareSubtree(child, cachedCount) : PrepareLeaf(child, cachedCount);

                if (child->Layout.Position == Position::Absolute)
                {
                    hasAbsolute = true;
                }
                else
                {
                    sensitive |= childFlags.SizeSensitive;
                    shrinkable |= childFlags.Shrinkable;
                    if (!hasAutoMargin
                        && (IsMarginAuto(EdgeLeading(child->Layout.Margin, mainAxis))
                            || IsMarginAuto(EdgeTrailing(child->Layout.Margin, mainAxis))))
                    {
                        hasAutoMargin = true;
                    }
                    if (!hasBaseline && ResolvedAlign(node, child, crossAxis) == AlignItems::Baseline)
                    {
                        hasBaseline = true;
                    }
                }
            }

            node->HasAbsoluteChild = hasAbsolute ? 1 : 0;
            node->HasAutoMarginChild = hasAutoMargin ? 1 : 0;
            node->Internal.HasBaselineChild = hasBaseline ? 1 : 0;
            const u8 selfDef = DependsOnDefiniteSizeMask(node);
            shrinkable |= selfDef;
            node->Internal.SizeSensitive = sensitive;
            node->Internal.Shrinkable = shrinkable;
            return { (u8)(sensitive | selfDef), shrinkable };
        }

        void SettleSubtree(PassState& pass, LayoutNode* element)
        {
            if (element->MeasureIndex != c_noCache)
            {
                MeasureCache& cache = pass.Caches[element->MeasureIndex];
                if (cache.Count > 0 && cache.Live != cache.Last)
                {
                    const Size32 desired = element->Geometry.DesiredSize;
                    ComputeElement(pass, element, cache.Entry(cache.Last).Key);
                    element->Geometry.DesiredSize = desired;
                    cache.Live = cache.Last;
                }
            }

            for (LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Hierarchy.First || child->Measure) SettleSubtree(pass, child);
            }
        }

        void ArrangeNode(PassState& pass, LayoutNode* element)
        {
            const LayoutNode* parent = element->Hierarchy.Parent;

            const Rect32 marginRect = LayoutMarginRect(element->Geometry);
            const Rect32 borderRect = DeflateRect(marginRect, EffectiveMargins(element->Layout.Margin));
            const Rect32 paddingRect = DeflateRect(borderRect, element->Layout.Border);
            const Rect32 contentRect = DeflateRect(paddingRect, element->Layout.Padding);

            element->Geometry.BorderRect = borderRect;
            element->Geometry.PaddingRect = paddingRect;
            element->Geometry.ContentRect = contentRect;

            if (element->Layout.Overflow == Overflow::Visible)
            {
                if (element->Internal.Scrollable) element->Scroll = {};
                element->Internal.Scrollable = 0;
                element->Internal.ClipChildren = 0;
                element->Geometry.OverflowSize = {};
            }
            else
            {
                ResolveScrollOverflow(element, { (u32)RectExtent(contentRect, 0), (u32)RectExtent(contentRect, 1) });
                AdvanceScroll(pass, element);
            }

            Rect32 clip = paddingRect;
            Transform32 inheritedVisual = {};
            if (parent)
            {
                const bool clipChildren = parent->Internal.ClipChildren;
                const bool parentScrollable = parent->Internal.Scrollable && !element->Layout.IgnoresParentScroll;
                if (!clipChildren && !parentScrollable)
                {
                    clip = parent->Geometry.ClipRect;
                    element->Geometry.CumulativeScrollTransform = parent->Geometry.CumulativeScrollTransform;
                    inheritedVisual = parent->Geometry.CumulativeVisualTransform;
                }
                else
                {
                    const Transform32 parentVisual = parent->Geometry.CumulativeVisualTransform;
                    Rect32 parentClip = parent->Geometry.ClipRect;
                    if (clipChildren)
                    {
                        parentClip = parentVisual.HasScale()
                                         ? parent->Geometry.PaddingRect
                                         : RectIntersection(TransformRect(parentClip, ScrollOffset{ -parentVisual.TranslateX, -parentVisual.TranslateY }),
                                               parent->Geometry.PaddingRect);
                    }
                    const ScrollOffset parentScroll = parentScrollable ? parent->Scroll.Transform : ScrollOffset{};
                    clip = TransformRect(parentClip, parentScroll);
                    element->Geometry.CumulativeScrollTransform = parent->Geometry.CumulativeScrollTransform + parentScroll;
                    inheritedVisual = clipChildren ? Transform32{} : parentVisual;
                }
            }
            element->Geometry.ClipRect = clip;

            const Transform32 effectiveVisual = inheritedVisual * element->VisualTransform;
            element->Geometry.CumulativeVisualTransform = effectiveVisual;

            const Rect32 visualBounds =
                (effectiveVisual.TranslateX == 0 && effectiveVisual.TranslateY == 0) ? marginRect : TransformRect(marginRect, effectiveVisual);
            element->Internal.Visible =
                clip.Right > clip.Left && clip.Bottom > clip.Top && (effectiveVisual.HasScale() || RectIntersects(visualBounds, clip));

            if (!element->Hierarchy.First) return;

            const u8 mainAxis = MainAxisOf(element);
            const u8 crossAxis = mainAxis ^ 1;
            const u32 contentSize[2] = { (u32)RectExtent(contentRect, 0), (u32)RectExtent(contentRect, 1) };
            const u16 layoutGap = element->Layout.Gap;

            if (element->HasAbsoluteChild)
            {
                for (LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
                {
                    if (child->Hierarchy.Next) S_PREFETCH(child->Hierarchy.Next);
                    if (child->Layout.Position != Position::Absolute) continue;

                    Point32 childOrigin;
                    for (u8 axis = 0; axis < 2; axis++)
                    {
                        const i32 offsetLeading = InsetLeading(child->Layout.Inset, axis);
                        const i32 offsetTrailing = InsetTrailing(child->Layout.Inset, axis);
                        const i32 contentMin = RectMin(paddingRect, axis);
                        const i32 contentMax = RectMax(paddingRect, axis);
                        const i32 childSize = (i32)SizeAxis(child->Geometry.DesiredSize, axis);

                        i32 pos;
                        if (offsetLeading != InsetAuto) pos = contentMin + offsetLeading;
                        else if (offsetTrailing != InsetAuto) pos = contentMax - offsetTrailing - childSize;
                        else if (IsMarginAuto(EdgeLeading(child->Layout.Margin, axis))
                                 && IsMarginAuto(EdgeTrailing(child->Layout.Margin, axis)))
                            pos = (contentMin + contentMax - childSize) / 2;
                        else pos = contentMin;

                        PointAxis(childOrigin, axis) = pos;
                    }
                    child->Geometry.Origin = childOrigin;
                    ArrangeNode(pass, child);
                }
            }

            const u32 mainAxisAvailable = contentSize[mainAxis];
            const u32 crossAxisAvailable = contentSize[crossAxis];

            SArenaScope lineScope(pass.Scratch);
            FlexLine stackLines[16];
            FlexLines lines = {};
            CrossDistribution dist = {};

            if (!element->Layout.Wrap && !element->Measure && !element->Internal.HasBaselineChild && !element->HasAbsoluteChild)
            {
                lines.Lines = stackLines;
                lines.Count = 1;
                stackLines[0] = { element->Hierarchy.First, element->Hierarchy.ChildCount,
                    SizeAxis(element->Geometry.ChildrenSize, mainAxis), crossAxisAvailable, 0, 0 };
            }
            else
            {
                BuildFlexLines(element, mainAxisAvailable, pass.Scratch, lines, stackLines, 16);
                dist = FinalizeFlexLines(element, lines, crossAxisAvailable);
            }

            const bool reverse = element->Layout.Reverse != 0;
            u32 crossOffset = dist.Start;
            for (u32 li = 0; li < lines.Count; ++li)
            {
                const FlexLine& line = lines.Lines[li];
                const MainDistribution lineDist = DistributeItems(element, line, mainAxis, mainAxisAvailable);
                u32 mainOffset = reverse ? (mainAxisAvailable - lineDist.Start) : lineDist.Start;
                ForEachLineChild(line,
                    [&](LayoutNode* child, u32 childIndex)
                    {
                        u32 autoMarginBefore = 0;
                        u32 autoMarginAfter = 0;
                        if (lineDist.AutoMargin > 0)
                        {
                            if (IsMarginAuto(EdgeLeading(child->Layout.Margin, mainAxis))) autoMarginBefore = lineDist.AutoMargin;
                            if (IsMarginAuto(EdgeTrailing(child->Layout.Margin, mainAxis))) autoMarginAfter = lineDist.AutoMargin;
                        }

                        if (!reverse) mainOffset += autoMarginBefore;
                        else mainOffset -= autoMarginAfter;

                        const AlignItems align = ResolvedAlign(element, child, crossAxis);

                        if (align == AlignItems::Stretch)
                        {
                            u32 stretched = line.CrossAxisSize;
                            u32 bound = 0;
                            if (ResolveBound(MaxSpec(child, crossAxis), crossAxisAvailable, child, crossAxis, &bound))
                                stretched = min(stretched, bound);
                            u32& childCrossSize = SizeAxis(child->Geometry.DesiredSize, crossAxis);
                            childCrossSize = max(childCrossSize, stretched);
                        }

                        const u32 itemCrossOffset = ItemCrossOffset(element, child, crossAxis, line);

                        const u32 childMainSize = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                        const u32 mainPos = reverse ? (mainOffset - childMainSize) : mainOffset;

                        Point32 childOrigin;
                        PointAxis(childOrigin, mainAxis) = RectMin(contentRect, mainAxis) + (i32)mainPos;
                        PointAxis(childOrigin, crossAxis) = RectMin(contentRect, crossAxis) + (i32)(crossOffset + itemCrossOffset);
                        child->Geometry.Origin = childOrigin;

                        const u32 advance = childMainSize + (reverse ? autoMarginBefore : autoMarginAfter) + lineDist.Between
                                            + ((!lineDist.Distributed && childIndex < line.ChildCount - 1) ? layoutGap : 0);
                        mainOffset = reverse ? mainOffset - advance : mainOffset + advance;

                        ArrangeNode(pass, child);
                    });

                crossOffset += line.CrossAxisSize + element->Layout.CrossGap + dist.Between;
            }
        }
    }

    void LayoutMeasure(LayoutNode* root, Constraints constraints, SArena* scratch, u32 (*perfPlace)(LayoutNode*))
    {
        if (!root) return;

        SArenaScope scratchScope(scratch);
        u32 cachedCount = 0;
        PrepareSubtree(root, cachedCount);
        MeasureCache* caches =
            cachedCount ? (MeasureCache*)SArena_Alloc(scratch, sizeof(MeasureCache) * cachedCount, alignof(MeasureCache)) : nullptr;
        for (u32 i = 0; i < cachedCount; ++i)
        {
            caches[i].Extra = nullptr;
            caches[i].Count = 0;
            caches[i].Next = 0;
        }

        PassState pass = {};
        pass.Scratch = scratch;
        pass.Caches = caches;
        pass.PerfPlace = perfPlace;

        if (constraints.MaxWidth != SizeUnbounded && !constraints.IndefiniteWidth)
        {
            if (constraints.MinWidth >= constraints.MaxWidth) constraints.TightWidth = 1;
            if (constraints.PercentBasisWidth == SizeUnbounded) constraints.PercentBasisWidth = constraints.MaxWidth;
        }
        if (constraints.MaxHeight != SizeUnbounded && !constraints.IndefiniteHeight)
        {
            if (constraints.MinHeight >= constraints.MaxHeight) constraints.TightHeight = 1;
            if (constraints.PercentBasisHeight == SizeUnbounded) constraints.PercentBasisHeight = constraints.MaxHeight;
        }

        root->NeedsBaseline = 0;
        MeasureElement(pass, root, constraints);
        if (pass.HasUnsettled) SettleSubtree(pass, root);
    }

    LayoutResult LayoutArrange(LayoutNode* root, SArena* scratch, f32 animationRate)
    {
        LayoutResult result;
        if (!root) return result;

        PassState pass = {};
        pass.Scratch = scratch;
        pass.AnimationRate = max(0.0f, min(animationRate, 1.0f));

        SArenaScope scratchScope(scratch);
        ArrangeNode(pass, root);
        result.NeedsAnotherFrame = pass.NeedsAnotherFrame;
        return result;
    }
}
