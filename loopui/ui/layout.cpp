#include "loopui/ui/layout.h"

#include "loopui/core/compiler.h"
#include "loopui/core/perf.h"
#include "loopui/core/utils.h"

namespace UI
{
    namespace
    {
        // What one measure answers about the node itself. Its subtree's geometry belongs to
        // whichever offer the node was last computed for, not to every answer cached here.
        struct MeasureEntry
        {
            Constraints Key;
            Size32 Size;
            Size32 MaxContentSize;
            u32 Baseline;
        };

        // Flex asks a child about several offers before it settles -- loose to find its content
        // size, then the size it settled on -- and a parent offered more than one size asks its
        // children again for each. Remembering only the last answer let that compound with
        // depth, so each node keeps a few, replaced oldest first.
        constexpr u8 kMeasureEntries = 4;
        struct MeasureCache
        {
            u8 Count;
            u8 Next;
            // The entry the node's subtree geometry was last computed for.
            u8 Live;
            // The entry of the most recent query: the offer the parent settled on.
            u8 Last;
            MeasureEntry Entries[kMeasureEntries];
        };

        struct PassState
        {
            SArena* Scratch = nullptr;
            MeasureCache* Caches = nullptr;
            f32 AnimationRate = 1.0f;
            bool NeedsAnotherFrame = false;
            // Names a node's place in the perf counters' table, which count its layout against it. Set only while they count.
            u32 (*PerfPlace)(LayoutNode*) = nullptr;
        };
        PassState g_pass;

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
            // As in CSS, stretch reaches only a child whose cross size is auto: one with a size
            // of its own keeps it and sits at the start, and Fill and Percent take theirs from
            // the line already.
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
            line.CrossAxisSize = max(line.CrossAxisSize, line.MaxAscent + line.MaxDescent);
        }

        template <typename Fn> S_FORCEINLINE void ForEachLineChild(const FlexLine& line, Fn&& fn)
        {
            LayoutNode* child = line.First;
            for (u32 ci = 0; ci < line.ChildCount && child != nullptr; child = child->Hierarchy.Next)
            {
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
            for (u32 i = 0; i < lines.Count; i++)
            {
                totals.Cross += lines.Lines[i].CrossAxisSize;
                totals.MaxMain = max(totals.MaxMain, lines.Lines[i].MainAxisSize);
            }
            if (lines.Count > 1) totals.Cross += (u32)crossGap * (lines.Count - 1);
            return totals;
        }

        S_FORCEINLINE bool StartsNewFlexLine(bool wrap, u32 mainAxisAvailable, u32 lineSize, u32 lineChildCount, u32 childSize, u16 gap)
        {
            return wrap && lineChildCount > 0 && mainAxisAvailable != SizeUnbounded && (u64)lineSize + childSize + gap > mainAxisAvailable;
        }

        void BuildFlexLines(LayoutNode* element, u32 mainAxisAvailable, SArena* scratch, FlexLines& lines)
        {
            const u8 mainAxis = MainAxisOf(element);
            const u8 crossAxis = mainAxis ^ 1;
            const u16 gap = element->Layout.Gap;
            const bool wrap = element->Layout.Wrap;

            // A line always holds at least one child, so the child count bounds the line count.
            // Counting exactly would mean running the wrap rules twice and getting the same
            // answer; the scratch arena is restored as soon as the lines are consumed.
            const u32 lineCount = wrap && mainAxisAvailable != SizeUnbounded ? max(1u, element->Hierarchy.ChildCount) : 1;
            lines.Lines = (FlexLine*)SArena_Alloc(scratch, sizeof(FlexLine) * lineCount, alignof(FlexLine));
            lines.Count = 1;
            FlexLine* line = &lines.Lines[0];
            *line = {};

            for (LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Layout.Position == Position::Absolute) continue;

                const u32 childMainSize = SizeAxis(child->Geometry.DesiredSize, mainAxis);

                if (StartsNewFlexLine(wrap, mainAxisAvailable, line->MainAxisSize, line->ChildCount, childMainSize, gap))
                {
                    line = &lines.Lines[lines.Count++];
                    *line = {};
                }

                if (line->ChildCount == 0) line->First = child;
                line->MainAxisSize += childMainSize + (line->ChildCount > 0 ? gap : 0);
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
                u32 lineMain = 0;
                line.CrossAxisSize = 0;
                line.MaxAscent = 0;
                line.MaxDescent = 0;
                ForEachLineChild(line,
                    [&](LayoutNode* child, u32)
                    {
                        lineMain += SizeAxis(child->Geometry.DesiredSize, mainAxis);
                        AccumulateLineCross(line, element, child, crossAxis);
                    });
                lineMain += (line.ChildCount > 1) ? (u32)(element->Layout.Gap) * (line.ChildCount - 1) : 0;
                line.MainAxisSize = lineMain;
            }
            return GetLineTotals(lines, element->Layout.CrossGap);
        }

        S_FORCEINLINE u32 ConstraintMin(const Constraints& c, u8 axis) { return axis == 0 ? c.MinWidth : c.MinHeight; }
        S_FORCEINLINE u32 ConstraintMax(const Constraints& c, u8 axis) { return axis == 0 ? c.MaxWidth : c.MaxHeight; }
        S_FORCEINLINE void SetConstraintAxis(Constraints& c, u8 axis, u32 lo, u32 hi)
        {
            if (axis == 0)
            {
                c.MinWidth = lo;
                c.MaxWidth = hi;
            }
            else
            {
                c.MinHeight = lo;
                c.MaxHeight = hi;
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
        S_FORCEINLINE bool ConstraintTight(const Constraints& c, u8 axis)
        {
            const u32 hi = ConstraintMax(c, axis);
            return hi != SizeUnbounded && ConstraintMin(c, axis) >= hi;
        }
        S_FORCEINLINE u32 SubSat(u32 a, u32 b) { return a > b ? a - b : 0; }
        S_FORCEINLINE u32 InnerAvailable(u32 outer, u16 frame) { return outer == SizeUnbounded ? SizeUnbounded : SubSat(outer, frame); }
        S_FORCEINLINE bool ConstraintsEqual(const Constraints& a, const Constraints& b)
        {
            return a.MinWidth == b.MinWidth && a.MaxWidth == b.MaxWidth && a.MinHeight == b.MinHeight && a.MaxHeight == b.MaxHeight
                   && a.PercentBasisWidth == b.PercentBasisWidth && a.PercentBasisHeight == b.PercentBasisHeight
                   && a.IndefiniteWidth == b.IndefiniteWidth && a.IndefiniteHeight == b.IndefiniteHeight && a.MinContent == b.MinContent;
        }
        // False means the axis is loose: it sizes to its content, either because Fit asked
        // to or because Fill/Percent have nothing definite to resolve against yet.
        S_FORCEINLINE bool ResolveSpec(const Size& spec, const LayoutNode* el, u8 axis, u32 avail, u32 basis, bool definite, u32* out)
        {
            switch (spec.Kind)
            {
            case SizeKind::Pixels:
                *out = OuterFromBorderBox((u32)spec.Value, el, axis);
                return true;
            case SizeKind::Percent:
                if (!definite) return false;
                *out = OuterFromBorderBox(basis * spec.Value / 100, el, axis);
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

        // A Min/Max spec is only ever Pixels or Percent, and an unset bound is a zero-valued
        // Pixels spec, so it has to be rejected before it resolves to a bare frame size.
        S_FORCEINLINE bool ResolveBound(const Size& spec, u32 basis, const LayoutNode* el, u8 axis, u32* out)
        {
            if (spec.Kind == SizeKind::Fill) return false;
            if (spec.Kind == SizeKind::Pixels && spec.Value == 0) return false;
            return ResolveSpec(spec, el, axis, 0, basis, basis != SizeUnbounded, out);
        }

        Size32 MeasureElement(LayoutNode* element, Constraints c);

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
            ForEachLineChild(line,
                [&](LayoutNode* child, u32)
                {
                    if (IsMarginAuto(EdgeLeading(child->Layout.Margin, mainAxis))) autoMarginCount++;
                    if (IsMarginAuto(EdgeTrailing(child->Layout.Margin, mainAxis))) autoMarginCount++;
                });

            const u32 free = SubSat(available, line.MainAxisSize);
            MainDistribution dist = {};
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

        u32 ResolveBaseline(LayoutNode* element, Size32 outer)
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

            SArena* scratch = g_pass.Scratch;
            const size_t scratchMark = scratch->Used;
            FlexLines lines = {};
            BuildFlexLines(element, contentMain, scratch, lines);
            FlexLine line = lines.Lines[0];
            u32 result;
            if (!line.First)
            {
                result = SubSat(outer.Height, EffectiveMargin(element->Layout.Margin.Bottom));
            }
            else if (!horizontal)
            {
                result = topFrame + FirstItemMainOffset(element, line, mainAxis, contentMain) + line.First->Geometry.Baseline;
            }
            else
            {
                const u32 totalLineCross = GetLineTotals(lines, element->Layout.CrossGap).Cross;
                const CrossDistribution dist =
                    DistributeLines(element->Layout.AlignContent, SubSat(contentCross, totalLineCross), lines.Count);
                line.CrossAxisSize += dist.LineExtra;

                const LayoutNode* onBaseline = nullptr;
                ForEachLineChild(line,
                    [&](LayoutNode* child, u32)
                    {
                        if (!onBaseline && ResolvedAlign(element, child, crossAxis) == AlignItems::Baseline)
                        {
                            onBaseline = child;
                        }
                    });

                const bool shared = onBaseline != nullptr;
                const LayoutNode* source = shared ? onBaseline : line.First;
                const u32 ascent = shared ? ChildAscent(source, crossAxis) : source->Geometry.Baseline;
                result = topFrame + dist.Start + ItemCrossOffset(element, source, crossAxis, line) + ascent;
            }
            SArena_Restore(scratch, scratchMark);
            return result;
        }

        // Overflow is the content an element cannot show, so it has to be answered against
        // the content box the element finally got, and that box is not settled until here:
        // measurement reaches a node more than once (a Fit axis under a Min or Max bound
        // remeasures, flex re-offers), and arrange then still grows a stretched child's
        // cross size. Answering it from one of those intermediate sizes clamped the scroll
        // target to an overflow the element never ended up with.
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

        // Runs exactly once per element per frame, against the rect arrange just placed
        // it at, which is the only point where clamping the target and stepping towards
        // it is settled rather than a guess.
        void AdvanceScroll(LayoutNode* element)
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
                    current += diff * g_pass.AnimationRate;
                    g_pass.NeedsAnotherFrame = true;
                }

                const i32 translated = (i32)roundf(current);
                if (axis == 0) element->Scroll.Transform.TranslateX = translated;
                else element->Scroll.Transform.TranslateY = translated;
            }
        }

        S_FORCEINLINE i32 InsetLeading(const Inset& e, u8 axis) { return axis == 0 ? e.Left : e.Top; }
        S_FORCEINLINE i32 InsetTrailing(const Inset& e, u8 axis) { return axis == 0 ? e.Right : e.Bottom; }

        // Absolute children resolve against the finished padding box, outside normal flow, as
        // CSS's containing block is: inside the border, padding included.
        void MeasureAbsoluteChildren(LayoutNode* element, Size32 paddingBox)
        {
            for (LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Layout.Position != Position::Absolute) continue;

                Constraints c;
                c.MaxWidth = paddingBox.Width;
                c.MaxHeight = paddingBox.Height;
                c.PercentBasisWidth = paddingBox.Width;
                c.PercentBasisHeight = paddingBox.Height;
                // Insets on both sides of an auto-sized axis set its size, as left and right do
                // a width: Inset(0) covers the parent.
                bool stretched[2] = { false, false };
                for (u8 axis = 0; axis < 2; ++axis)
                {
                    const i32 leading = InsetLeading(child->Layout.Inset, axis);
                    const i32 trailing = InsetTrailing(child->Layout.Inset, axis);
                    if (leading == InsetAuto || trailing == InsetAuto || SizeSpec(child, axis).Kind != SizeKind::Fit) continue;
                    const u32 size = (u32)max(0, (i32)SizeAxis(paddingBox, axis) - leading - trailing);
                    SetConstraintAxis(c, axis, size, size);
                    stretched[axis] = true;
                }
                MeasureElement(child, c);

                // A child inset from the leading edge starts partway across the box, so what is
                // left of it is all the room the child has before it would spill out of the far
                // edge.
                for (u8 axis = 0; axis < 2; ++axis)
                {
                    const i32 offset = InsetLeading(child->Layout.Inset, axis);
                    const i32 extent = (i32)SizeAxis(paddingBox, axis);
                    if (stretched[axis] || offset == InsetAuto || offset >= extent) continue;

                    u32& desired = SizeAxis(child->Geometry.DesiredSize, axis);
                    desired = min(desired, (u32)(extent - offset) + FrameSum(child, axis));
                }
            }
        }

        S_FORCEINLINE u16 EffectiveFlexGrow(const LayoutNode* child, u8 mainAxis)
        {
            const u16 grow = child->Layout.FlexGrow;
            return grow == 0 && SizeSpec(child, mainAxis).Kind == SizeKind::Fill ? 1 : grow;
        }

        // Fill has no size of its own to give back, and a percentage is already a share of the
        // axis rather than a size competing for it, so neither takes part in shrinking. As in CSS,
        // an auto-sized item shrinks, no further than its min-content size (MinContentFloor), and
        // one whose overflow is not visible shrinks to nothing. One with a size in pixels keeps it
        // unless its overflow is not visible, as though its min-width were that size.
        S_FORCEINLINE u8 EffectiveFlexShrink(const LayoutNode* child, u8 mainAxis)
        {
            const SizeKind kind = SizeSpec(child, mainAxis).Kind;
            if (kind == SizeKind::Fill || kind == SizeKind::Percent) return 0;
            if (child->Layout.Overflow != Overflow::Visible || kind == SizeKind::Fit) return child->Layout.FlexShrink;
            return 0;
        }

        Size32 MeasureChildren(LayoutNode* element, Constraints cc)
        {
            const u8 mainAxis = MainAxisOf(element);
            const u8 crossAxis = mainAxis ^ 1;
            const u32 mainAvail = ConstraintMax(cc, mainAxis);
            const u32 crossAvail = ConstraintMax(cc, crossAxis);
            const bool mainDefinite = ConstraintDefinite(cc, mainAxis);
            const bool crossDefinite = ConstraintDefinite(cc, crossAxis);
            const u32 mainResolvable = ConstraintBasis(cc, mainAxis);

            // Stretch only reaches a child when there is a single line against a known cross
            // axis. Otherwise it waits alongside Fill and Percent for a size to stretch to.
            auto StretchesCross = [&](const LayoutNode* child)
            { return EffectiveAlign(element, child) == AlignItems::Stretch && element->Layout.AlignContent == AlignContent::Stretch; };

            auto WantsCrossSize = [&](const LayoutNode* child)
            {
                const SizeKind kind = SizeSpec(child, crossAxis).Kind;
                return kind == SizeKind::Fill || kind == SizeKind::Percent || StretchesCross(child);
            };

            const bool wrap = element->Layout.Wrap;

            auto ProbeLoose = [&](LayoutNode* child)
            {
                // A child that will stretch across a cross axis of known size is measured at that
                // size, as CSS sizes a stretched item's flex base: a row in a column wraps its text
                // to the column's width, and is as tall as that makes it.
                const bool stretches = crossDefinite && !wrap && StretchesCross(child);
                Constraints probe;
                SetConstraintAxis(probe, mainAxis, 0, SizeUnbounded);
                SetConstraintAxis(probe, crossAxis, stretches ? crossAvail : 0, crossAvail);
                SetConstraintIndefinite(probe, crossAxis, !crossDefinite);
                InheritBasis(probe, cc);
                MeasureElement(child, probe);
            };

            // How far a shrinking child may go: its min size, and for an auto-sized child whose
            // overflow is visible, its min-content size, as CSS's automatic minimum is. That is
            // its size offered no room at all, which a Fit axis does not clamp to the offer: text
            // breaks at every word, so its longest word, and nowrap text stays whole.
            auto MinContentFloor = [&](LayoutNode* child) -> u32
            {
                u32 floor = MarginSum(child->Layout.Margin, mainAxis);
                u32 bound;
                if (ResolveBound(MinSpec(child, mainAxis), mainResolvable, child, mainAxis, &bound)) floor = max(floor, bound);
                if (child->Layout.Overflow == Overflow::Visible && SizeSpec(child, mainAxis).Kind == SizeKind::Fit)
                {
                    const Size32 kept = child->Geometry.DesiredSize;
                    Constraints probe;
                    SetConstraintAxis(probe, mainAxis, 0, 1);
                    SetConstraintAxis(probe, crossAxis, 0, crossAvail);
                    SetConstraintIndefinite(probe, crossAxis, !crossDefinite);
                    InheritBasis(probe, cc);
                    probe.MinContent = 1;
                    MeasureElement(child, probe);
                    floor = max(floor, SizeAxis(child->Geometry.DesiredSize, mainAxis));
                    child->Geometry.DesiredSize = kept;
                }
                return floor;
            };

            // Every in-flow child starts at a flex base: the outer, margin-box size it holds
            // before grow and shrink share out whatever is left over. Fill is the one spec with
            // no size of its own, so its base is just its margin and the rest arrives from
            // grow. Anything that cannot resolve against this offer is measured loose instead
            // and starts at its content size.
            for (LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Layout.Position == Position::Absolute)
                {
                    child->NeedsBaseline = 0;
                    continue;
                }
                child->NeedsBaseline = element->NeedsBaseline || ResolvedAlign(element, child, crossAxis) == AlignItems::Baseline;

                const Size& spec = SizeSpec(child, mainAxis);
                u32 base = 0;
                bool resolved;
                if (spec.Kind == SizeKind::Fill)
                {
                    // Fill needs a definite axis to take its share of, and a wrapped line is
                    // broken on content, so either of those sends it down the loose path.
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
                    continue;
                }

                u32 bound;
                if (ResolveBound(MaxSpec(child, mainAxis), mainResolvable, child, mainAxis, &bound)) base = min(base, bound);
                if (ResolveBound(MinSpec(child, mainAxis), mainResolvable, child, mainAxis, &bound)) base = max(base, bound);
                SizeAxis(child->Geometry.DesiredSize, mainAxis) = base;
            }

            SArena* scratch = g_pass.Scratch;
            const size_t scratchMark = scratch->Used;
            FlexLines* lines = SArena_PushStruct(scratch, FlexLines);
            BuildFlexLines(element, mainAvail, scratch, *lines);

            // Remeasure after flex distribution so cross-dependent content can resolve.
            for (u32 li = 0; li < lines->Count; ++li)
            {
                FlexLine& line = lines->Lines[li];

                u32 consumed = 0;
                u32 growWeight = 0;
                u64 shrinkScaled = 0;

                ForEachLineChild(line,
                    [&](LayoutNode* child, u32)
                    {
                        const u32 base = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                        consumed += base;
                        growWeight += EffectiveFlexGrow(child, mainAxis);
                        shrinkScaled += (u64)EffectiveFlexShrink(child, mainAxis) * base;
                    });

                consumed += (line.ChildCount > 1) ? (u32)(element->Layout.Gap) * (line.ChildCount - 1) : 0;

                const u32 freeSpace = (mainDefinite && consumed < mainAvail) ? (mainAvail - consumed) : 0;
                const u32 overflowAmount = (mainDefinite && consumed > mainAvail) ? (consumed - mainAvail) : 0;

                // Shrinking, as CSS resolves it: each item gives up a share of the overflow in
                // proportion to its shrink factor times its size, no item goes below its floor,
                // and what an item at its floor could not give is shared again among the rest.
                if (overflowAmount > 0 && shrinkScaled > 0)
                {
                    u32* bases = (u32*)SArena_Alloc(scratch, sizeof(u32) * line.ChildCount, alignof(u32));
                    u32* floors = (u32*)SArena_Alloc(scratch, sizeof(u32) * line.ChildCount, alignof(u32));
                    bool* frozen = (bool*)SArena_Alloc(scratch, sizeof(bool) * line.ChildCount, alignof(bool));
                    ForEachLineChild(line,
                        [&](LayoutNode* child, u32 ci)
                        {
                            bases[ci] = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                            frozen[ci] = EffectiveFlexShrink(child, mainAxis) == 0;
                            floors[ci] = frozen[ci] ? 0 : MinContentFloor(child);
                        });
                    for (u32 round = 0; round <= line.ChildCount; ++round)
                    {
                        // Each round shares out the overflow left once the items at their floor
                        // are taken at that size, among the rest in proportion to shrink times
                        // their flex base size.
                        u64 given = 0;
                        u64 scaled = 0;
                        ForEachLineChild(line,
                            [&](LayoutNode* child, u32 ci)
                            {
                                if (frozen[ci]) given += bases[ci] - min(bases[ci], SizeAxis(child->Geometry.DesiredSize, mainAxis));
                                else scaled += (u64)EffectiveFlexShrink(child, mainAxis) * bases[ci];
                            });
                        const u32 remaining = given >= overflowAmount ? 0 : overflowAmount - (u32)given;
                        if (scaled == 0) break;
                        bool clamped = false;
                        ForEachLineChild(line,
                            [&](LayoutNode* child, u32 ci)
                            {
                                if (frozen[ci]) return;
                                // Ceiling division, so rounding leaves no residual overflow.
                                const u64 share = (u64)remaining * EffectiveFlexShrink(child, mainAxis) * bases[ci];
                                u32 next = SubSat(bases[ci], (u32)((share + scaled - 1) / scaled));
                                if (next <= floors[ci])
                                {
                                    next = min(bases[ci], floors[ci]);
                                    frozen[ci] = true;
                                    clamped = true;
                                }
                                SizeAxis(child->Geometry.DesiredSize, mainAxis) = next;
                            });
                        if (!clamped) break;
                    }
                }

                // With nothing left to grow into, a Fill child would collapse onto its margin,
                // so it falls back to the content size it would have taken on a loose axis.
                if (freeSpace == 0 && !wrap && mainDefinite)
                {
                    ForEachLineChild(line,
                        [&](LayoutNode* child, u32)
                        {
                            if (SizeSpec(child, mainAxis).Kind == SizeKind::Fill) ProbeLoose(child);
                        });
                }

                // Carry division remainders so grow distributes every pixel.
                u64 growAccum = 0;
                ForEachLineChild(line,
                    [&](LayoutNode* child, u32)
                    {
                        u32 finalMain = SizeAxis(child->Geometry.DesiredSize, mainAxis);

                        const u16 grow = EffectiveFlexGrow(child, mainAxis);
                        if (freeSpace > 0 && grow > 0 && growWeight > 0)
                        {
                            growAccum += (u64)freeSpace * grow;
                            const u32 growAmt = (u32)(growAccum / growWeight);
                            growAccum -= (u64)growAmt * growWeight;
                            finalMain += growAmt;
                        }

                        // Multi-line stretch settles later, once each line's size is known, and so
                        // does every stretch against a cross axis that has no size yet.
                        //
                        // Constraints are margin-box sized, so stretch offers the whole cross axis
                        // and lets the child subtract its own margin. Offering an already-subtracted
                        // size counts the margin twice and leaves the child short of the line by it.
                        const bool stretchCross = crossDefinite && lines->Count == 1 && StretchesCross(child);

                        Constraints settled;
                        SetConstraintAxis(settled, mainAxis, finalMain, finalMain);
                        SetConstraintAxis(settled, crossAxis, stretchCross ? crossAvail : 0, crossAvail);
                        SetConstraintIndefinite(settled, crossAxis, !stretchCross && !crossDefinite);
                        InheritBasis(settled, cc);
                        MeasureElement(child, settled);
                    });
            }

            LineTotals totals = RecomputeLineSizes(*lines, element, mainAxis);

            // The cross axis had no size to offer while these children were measured, so they
            // fitted their own content. Each line's cross size is what they were waiting for.
            // Only they are re-measured: the rest settled against an offer that has not
            // changed, and their sizes are what the line was measured from, so this cannot
            // feed back into it.
            if (!crossDefinite)
            {
                for (u32 li = 0; li < lines->Count; ++li)
                {
                    FlexLine& line = lines->Lines[li];
                    ForEachLineChild(line,
                        [&](LayoutNode* child, u32)
                        {
                            if (!WantsCrossSize(child)) return;

                            const u32 offer = line.CrossAxisSize;
                            if (offer == 0) return;

                            // Definite this time. Fill takes all of it, Percent takes its share,
                            // and a stretched child is told exactly.
                            const bool stretches = EffectiveAlign(element, child) == AlignItems::Stretch;
                            const u32 finalMain = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                            Constraints resolved;
                            SetConstraintAxis(resolved, mainAxis, finalMain, finalMain);
                            SetConstraintAxis(resolved, crossAxis, stretches ? offer : 0, offer);
                            InheritBasis(resolved, cc);
                            MeasureElement(child, resolved);
                        });
                }
                totals = RecomputeLineSizes(*lines, element, mainAxis);
            }

            SArena_Restore(scratch, scratchMark);

            Size32 content;
            SizeAxis(content, mainAxis) = totals.MaxMain;
            SizeAxis(content, crossAxis) = totals.Cross;
            return content;
        }

        Size32 FoldMaxContentSize(const LayoutNode* element, Size32 ownContent)
        {
            const u8 mainAxis = MainAxisOf(element);

            Size32 children = {};
            u32 inFlow = 0;
            for (const LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Layout.Position == Position::Absolute) continue;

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
                inFlow++;
            }

            if (inFlow > 1) SizeAxis(children, mainAxis) += (u32)element->Layout.Gap * (inFlow - 1);

            return { max(children.Width, ownContent.Width), max(children.Height, ownContent.Height) };
        }

        // One content pass: the children, then this element's own measure callback. Kept apart
        // from MeasureElement because a bound can force it to run a second time.
        void MeasureContent(LayoutNode* element, Constraints inner, Size32* content, Size32* ownMaxContent)
        {
            *content = {};
            if (element->Hierarchy.First)
            {
                *content = MeasureChildren(element, inner);
            }
            *ownMaxContent = {};
            if (element->Measure)
            {
                element->HasContentMaxSize = 0;
                const Size32 own = element->Measure(element, inner);
                content->Width = max(content->Width, own.Width);
                content->Height = max(content->Height, own.Height);
                *ownMaxContent = element->HasContentMaxSize ? element->ContentMaxSize : own;
            }
        }

        // Reduces an offer to the parts of it this node's measure reads, which is all it may
        // depend on. A settled axis is only its size. Otherwise a Pixels axis is its own size
        // whatever it is offered, and Min is read only to tell whether the axis is settled;
        // the containing block matters only to a percentage. Offers that differ elsewhere --
        // a parent asked about several sizes passes most of them straight through -- then
        // share one answer, where each would otherwise remeasure the whole subtree.
        //
        // The node is measured against the reduced offer itself, not just cached under it,
        // so reading a field this drops would show up as a wrong size, never as a stale one.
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
                    SetConstraintAxis(c, axis, avail, avail);
                }
                else if (kind != SizeKind::Pixels)
                {
                    SetConstraintAxis(c, axis, 0, avail);
                    // Fit sizes to its content whether or not the axis is definite.
                    if (kind != SizeKind::Fit) SetConstraintIndefinite(c, axis, !ConstraintDefinite(offer, axis));
                }
            }
            return c;
        }

        // Sizes the node against one offer and leaves its subtree laid out for it. Every call
        // runs the children again, so it is reached through MeasureElement, which answers a
        // repeated offer from the cache.
        Size32 ComputeElement(LayoutNode* element, Constraints c)
        {
            Perf::Count(Perf::Counter::LayoutComputed);
            const u32 previousScope = g_pass.PerfPlace ? Perf::EnterLayout(g_pass.PerfPlace(element)) : Perf::NoElement;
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

                // Min and Max bound the space the children are offered, not just this
                // element's own size. A Fit axis measures children against everything it
                // was offered, so clamping only afterwards leaves a Fill child sized to
                // the whole offer while the element shrinks to the bound — the child then
                // draws straight out of its parent.
                u32 bound;
                if (ResolveBound(MaxSpec(element, axis), basis, element, axis, &bound)) hi[axis] = bound;
                if (ResolveBound(MinSpec(element, axis), basis, element, axis, &bound)) lo[axis] = bound;

                u32 offered = loose[axis] ? avail : outer[axis];
                offered = max(min(offered, hi[axis]), lo[axis]);
                const u32 innerAvail = InnerAvailable(offered, frame[axis]);
                SetConstraintAxis(inner, axis, 0, innerAvail);

                // This element's content box is the containing block its children take their
                // percentages of. A loose axis has no size settled yet, so there is nothing
                // for a percentage to be of until it does: children fit, then settle once
                // this element knows its own size.
                SetConstraintBasis(inner, axis, loose[axis] ? SizeUnbounded : innerAvail);
                SetConstraintIndefinite(inner, axis, loose[axis]);
            }

            Size32 content = {};
            Size32 ownMaxContent = {};
            MeasureContent(element, inner, &content, &ownMaxContent);

            // A loose axis measures its children against everything it was offered and settles
            // on their size afterwards, so a Min or Max bound that moves it off that size
            // invalidates the offer they answered: the constraint they saw was indefinite, so a
            // Fill child fitted its content and never learned about the floor the bound has now
            // raised this element to.
            //
            // CSS settles this the same way -- shrink to fit, clamp, then lay the contents out
            // again now that the used size is definite. Only an axis the bound actually moved is
            // redone, so a Fit axis that stayed at its content size keeps offering content
            // sizing and the children it already measured are left alone.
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

                    // Definite this time, and a containing block for percentages at last.
                    const u32 innerAvail = InnerAvailable(outer[axis], frame[axis]);
                    SetConstraintAxis(inner, axis, 0, innerAvail);
                    SetConstraintBasis(inner, axis, innerAvail);
                    SetConstraintIndefinite(inner, axis, false);
                }
                MeasureContent(element, inner, &content, &ownMaxContent);
            }

            element->Geometry.ChildrenSize = content;
            element->Geometry.MaxContentSize = FoldMaxContentSize(element, ownMaxContent);

            const Size32 result = { outer[0], outer[1] };
            element->Geometry.DesiredSize = result;
            // Resolving a container's baseline rebuilds its flex lines, so it is only done when
            // something reads it.
            element->Geometry.Baseline = element->NeedsBaseline ? ResolveBaseline(element, result) : 0;

            // The padding box: the border box less its border, which is the whole frame less margin.
            const u32 boxEdge[2] = { (u32)MarginSum(element->Layout.Margin, 0) + EdgeSum(element->Layout.Border, 0), (u32)MarginSum(element->Layout.Margin, 1) + EdgeSum(element->Layout.Border, 1) };
            MeasureAbsoluteChildren(element, { SubSat(result.Width, boxEdge[0]), SubSat(result.Height, boxEdge[1]) });
            if (g_pass.PerfPlace) Perf::SetScope(previousScope);
            return result;
        }

        Size32 MeasureElement(LayoutNode* element, Constraints offer)
        {
            const Constraints c = CanonicalOffer(element, offer);
            MeasureCache& cache = g_pass.Caches[element->MeasureIndex];
            for (u8 i = 0; i < cache.Count; ++i)
            {
                const MeasureEntry& entry = cache.Entries[i];
                if (!ConstraintsEqual(entry.Key, c)) continue;

                element->Geometry.DesiredSize = entry.Size;
                element->Geometry.MaxContentSize = entry.MaxContentSize;
                element->Geometry.Baseline = entry.Baseline;
                cache.Last = i;
                Perf::Count(Perf::Counter::LayoutCached);
                return entry.Size;
            }

            const Size32 result = ComputeElement(element, c);
            const u8 slot = cache.Next;
            cache.Entries[slot] = { c, result, element->Geometry.MaxContentSize, element->Geometry.Baseline };
            cache.Next = (u8)((slot + 1) % kMeasureEntries);
            if (cache.Count < kMeasureEntries) cache.Count++;
            cache.Live = cache.Last = slot;
            return result;
        }

        // A cached answer restores the node's own size, but its children still hold what the
        // offer it was last computed for left them, and arrange places them from that. So a
        // node whose final offer came from the cache is computed once more for it, top-down,
        // before arrange reads the tree. Its children are mostly cache hits by then.
        void SettleSubtree(LayoutNode* element)
        {
            MeasureCache& cache = g_pass.Caches[element->MeasureIndex];
            if (cache.Count > 0 && cache.Live != cache.Last)
            {
                // The parent may have adjusted the size it read -- an absolute child is clamped to
                // the room it has left -- and that is the size arrange has to see.
                const Size32 desired = element->Geometry.DesiredSize;
                ComputeElement(element, cache.Entries[cache.Last].Key);
                element->Geometry.DesiredSize = desired;
                cache.Live = cache.Last;
            }

            for (LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                SettleSubtree(child);
            }
        }

    } // namespace

    void LayoutMeasure(LayoutNode* root, Constraints constraints, SArena* scratch, u32 (*perfPlace)(LayoutNode*))
    {
        if (!root) return;

        const size_t scratchMark = scratch->Used;
        u32 nodeCount = 0;
        TraversePreOrder(root,
            [&nodeCount](LayoutNode* node, u16)
            {
                node->MeasureIndex = nodeCount++;
                return true;
            });
        MeasureCache* caches = (MeasureCache*)SArena_Alloc(scratch, sizeof(MeasureCache) * nodeCount, alignof(MeasureCache));
        for (u32 i = 0; i < nodeCount; ++i)
        {
            caches[i].Count = 0;
            caches[i].Next = 0;
        }

        g_pass = {};
        g_pass.Scratch = scratch;
        g_pass.Caches = caches;
        g_pass.PerfPlace = perfPlace;

        // The root's containing block is the viewport it was handed, so a caller that
        // passes bare Constraints still gets percentages resolved against something.
        if (constraints.PercentBasisWidth == SizeUnbounded) constraints.PercentBasisWidth = constraints.MaxWidth;
        if (constraints.PercentBasisHeight == SizeUnbounded) constraints.PercentBasisHeight = constraints.MaxHeight;

        root->NeedsBaseline = 0;
        MeasureElement(root, constraints);
        SettleSubtree(root);

        SArena_Restore(scratch, scratchMark);
        g_pass = {};
    }

    LayoutResult LayoutArrange(LayoutNode* root, SArena* scratch, f32 animationRate)
    {
        LayoutResult result;
        if (!root) return result;

        g_pass = {};
        g_pass.Scratch = scratch;
        g_pass.AnimationRate = max(0.0f, min(animationRate, 1.0f));

        const size_t scratchMark = scratch->Used;
        TraversePreOrder(root,
            [scratch](LayoutNode* element, u16)
            {
                const u8 mainAxis = MainAxisOf(element);
                const u8 crossAxis = mainAxis ^ 1;
                LayoutNode* parent = element->Hierarchy.Parent;

                const Rect32 marginRect = LayoutMarginRect(element->Geometry);
                const Rect32 borderRect = DeflateRect(marginRect, EffectiveMargins(element->Layout.Margin));
                const Rect32 paddingRect = DeflateRect(borderRect, element->Layout.Border);
                const Rect32 contentRect = DeflateRect(paddingRect, element->Layout.Padding);

                element->Geometry.BorderRect = borderRect;
                element->Geometry.PaddingRect = paddingRect;
                element->Geometry.ContentRect = contentRect;
                element->Geometry.ClipRect = paddingRect;

                // The element's own box is final here, so what it can and cannot show is
                // settled, and the scroll animation can step against it. Both have to run
                // before the visibility test below, which reads ClipChildren.
                ResolveScrollOverflow(element, { (u32)RectExtent(contentRect, 0), (u32)RectExtent(contentRect, 1) });
                AdvanceScroll(element);

                Transform32 inheritedVisual = {};
                if (parent)
                {
                    const bool clipChildren = parent->Internal.ClipChildren;
                    const Rect32 parentClip = clipChildren ? RectIntersection(parent->Geometry.ClipRect, parent->Geometry.PaddingRect)
                                                           : parent->Geometry.ClipRect;
                    const Transform32 parentScroll =
                        (parent->Internal.Scrollable && !element->Layout.IgnoresParentScroll) ? parent->Scroll.Transform : Transform32{};

                    element->Geometry.ClipRect = TransformRect(parentClip, parentScroll);
                    element->Geometry.CumulativeScrollTransform = parent->Geometry.CumulativeScrollTransform * parentScroll;

                    // A clipping parent bakes its own visual transform into the
                    // scissor it pushes, so the accumulation restarts there.
                    inheritedVisual = clipChildren ? Transform32{} : parent->Geometry.CumulativeVisualTransform;
                }
                element->Geometry.CumulativeVisualTransform = inheritedVisual * element->VisualTransform;

                // A scale is left to the renderer to cull: this test is translation-only, and
                // a scaled node's painted bounds are not the rect it was placed at.
                const Transform32 effectiveVisual = element->Geometry.CumulativeVisualTransform;
                element->Internal.Visible =
                    effectiveVisual.HasScale() || RectIntersects(TransformRect(marginRect, effectiveVisual), element->Geometry.ClipRect);
                if (!element->Internal.Visible && element->Internal.ClipChildren) return false;
                if (!element->Hierarchy.First) return true;

                u32 contentSize[2];
                for (u8 axis = 0; axis < 2; axis++)
                {
                    contentSize[axis] = (u32)RectExtent(contentRect, axis);
                }

                const u16 layoutGap = element->Layout.Gap;

                for (LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
                {
                    if (child->Layout.Position != Position::Absolute) continue;

                    Point32 childOrigin;
                    for (u8 axis = 0; axis < 2; axis++)
                    {
                        const i32 offsetLeading = InsetLeading(child->Layout.Inset, axis);
                        const i32 offsetTrailing = InsetTrailing(child->Layout.Inset, axis);
                        // The padding box, as CSS positions against.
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

                        // A negative inset places the child outside its parent, as in CSS.
                        PointAxis(childOrigin, axis) = pos;
                    }
                    child->Geometry.Origin = childOrigin;
                }

                const u32 mainAxisAvailable = contentSize[mainAxis];
                const size_t lineMark = scratch->Used;
                FlexLines lines = {};
                BuildFlexLines(element, mainAxisAvailable, scratch, lines);
                const u32 totalLineCross = GetLineTotals(lines, element->Layout.CrossGap).Cross;
                const u32 crossAxisAvailable = contentSize[crossAxis];

                const CrossDistribution dist =
                    DistributeLines(element->Layout.AlignContent, SubSat(crossAxisAvailable, totalLineCross), lines.Count);
                if (dist.LineExtra > 0)
                {
                    for (u32 li = 0; li < lines.Count; ++li) lines.Lines[li].CrossAxisSize += dist.LineExtra;
                }

                const bool reverse = element->Layout.Reverse;
                u32 crossOffset = dist.Start;
                for (u32 li = 0; li < lines.Count; ++li)
                {
                    FlexLine& line = lines.Lines[li];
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

                            // Auto cross-axis margins override alignment.
                            const AlignItems align = ResolvedAlign(element, child, crossAxis);

                            if (align == AlignItems::Stretch)
                            {
                                // Up to the child's max size, which stretch respects as in CSS.
                                u32 stretched = line.CrossAxisSize;
                                u32 bound = 0;
                                if (ResolveBound(MaxSpec(child, crossAxis), (u32)RectExtent(contentRect, crossAxis), child, crossAxis, &bound))
                                    stretched = min(stretched, bound);
                                u32& childCrossSize = SizeAxis(child->Geometry.DesiredSize, crossAxis);
                                childCrossSize = max(childCrossSize, stretched);
                            }

                            const u32 itemCrossOffset = ItemCrossOffset(element, child, crossAxis, line);

                            const u32 childMainSize = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                            const u32 mainPos = reverse ? (mainOffset - childMainSize) : mainOffset;

                            Point32 childOrigin;
                            PointAxis(childOrigin, mainAxis) = RectMin(contentRect, mainAxis) + mainPos;
                            PointAxis(childOrigin, crossAxis) = RectMin(contentRect, crossAxis) + crossOffset + itemCrossOffset;
                            child->Geometry.Origin = childOrigin;

                            const u32 advance = childMainSize + (reverse ? autoMarginBefore : autoMarginAfter) + lineDist.Between
                                                + ((!lineDist.Distributed && childIndex < line.ChildCount - 1) ? layoutGap : 0);
                            mainOffset = reverse ? mainOffset - advance : mainOffset + advance;
                        });

                    crossOffset += line.CrossAxisSize + element->Layout.CrossGap + dist.Between;
                }

                SArena_Restore(scratch, lineMark);
                return true;
            });
        SArena_Restore(scratch, scratchMark);

        result.NeedsAnotherFrame = g_pass.NeedsAnotherFrame;
        g_pass = {};
        return result;
    }
}
