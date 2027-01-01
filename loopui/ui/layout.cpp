#include "loopui/ui/layout.h"
#include "loopui/ui/animations.h"

#include "loopui/core/compiler.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/utils.h"
#include <math.h>

namespace UI
{
    void LayoutScroll::Jump(u8 axis, f32 value)
    {
        if (!isfinite(value)) value = 0.0f;
        constexpr f32 c_min = -2147483648.0f;
        constexpr f32 c_max = 2147483520.0f;
        if (value < c_min) value = c_min;
        else if (value > c_max) value = c_max;

        (axis == 0 ? PositionX : PositionY) = value;
        (axis == 0 ? TargetX : TargetY) = value;
        (axis == 0 ? Transform.X : Transform.Y) = (i32)roundf(value);
    }

    namespace
    {
        constexpr u8 c_axisX = 1u << 0;
        constexpr u8 c_axisY = 1u << 1;
        constexpr u8 c_bothAxes = c_axisX | c_axisY;
        constexpr u32 c_noCache = UINT32_MAX;
        constexpr u8 c_measureEntries = 4;

        struct AxisOffer
        {
            u32 Max = SizeUnbounded;
            u32 Basis = SizeUnbounded;
            u8 Tight : 1 = 0;
            u8 Indefinite : 1 = 0;

            S_FORCEINLINE bool Definite() const { return Max != SizeUnbounded && !Indefinite; }
            S_FORCEINLINE void SetLoose(u32 maxAvail, bool indef = false) { Max = maxAvail; Tight = 0; Indefinite = indef ? 1 : 0; }
            S_FORCEINLINE void SetTight(u32 exact) { Max = exact; Tight = 1; Indefinite = 0; }
            S_FORCEINLINE bool operator==(const AxisOffer& o) const
            {
                return Max == o.Max && Basis == o.Basis && Tight == o.Tight && Indefinite == o.Indefinite;
            }
        };

        struct Offer
        {
            AxisOffer Axis[2] = {};
            u8 MinContent : 1 = 0;

            S_FORCEINLINE bool operator==(const Offer& o) const
            {
                return Axis[0] == o.Axis[0] && Axis[1] == o.Axis[1] && MinContent == o.MinContent;
            }
        };

        struct MeasureEntry { Offer Key; Physical::Size Size; Physical::Size MaxContentSize; u32 Baseline; };

        struct MeasureCache
        {
            MeasureEntry First;
            MeasureEntry* Extra;
            u8 Count, Next, Live, Last;

            S_FORCEINLINE MeasureEntry& Entry(u8 i) { return i == 0 ? First : Extra[i - 1]; }
            S_FORCEINLINE const MeasureEntry& Entry(u8 i) const { return i == 0 ? First : Extra[i - 1]; }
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
            LayoutNode* First = nullptr;
            u32 ChildCount = 0;
            u32 MainAxisSize = 0;
            u32 CrossAxisSize = 0;
            u32 MaxAscent = 0;
            u32 MaxDescent = 0;
        };

        struct FlexLines { FlexLine* Lines = nullptr; u32 Count = 0; };
        struct LineTotals { u32 Cross; u32 MaxMain; };
        struct AxisSpacing { u32 Start = 0; u32 Between = 0; };
        struct SubtreeFlags { u8 SizeSensitive; u8 Shrinkable; };

        template <typename T, u32 InlineCap> struct InlineBuffer
        {
            T Stack[InlineCap];
            T* Data;

            InlineBuffer(SArena* scratch, u32 count)
            {
                Data = count > InlineCap ? SArena_PushArrayRaw<T>(scratch, count) : Stack;
            }
            S_FORCEINLINE T& operator[](u32 index) { return Data[index]; }
        };

        S_FORCEINLINE u32 AddSat(u32 a, u64 b) { return b >= (u64)SizeUnbounded - a ? SizeUnbounded : a + (u32)b; }
        S_FORCEINLINE u32 SubSat(u32 a, u32 b) { return a > b ? a - b : 0; }
        S_FORCEINLINE u32 InnerAvailable(u32 outer, u16 frame) { return outer == SizeUnbounded ? SizeUnbounded : SubSat(outer, frame); }

        S_FORCEINLINE bool IsMarginAuto(u16 v) { return v == MarginAuto; }
        S_FORCEINLINE u16 EffectiveMargin(u16 v) { return IsMarginAuto(v) ? 0 : v; }
        S_FORCEINLINE u8 MainAxisOf(const LayoutNode* el) { return el->Layout.Direction == FlexDirection::Row ? 0 : 1; }
        S_FORCEINLINE u32& SizeAxis(Physical::Size& s, u8 axis) { return axis == 0 ? s.Width : s.Height; }
        S_FORCEINLINE u32 SizeAxis(const Physical::Size& s, u8 axis) { return axis == 0 ? s.Width : s.Height; }
        S_FORCEINLINE i32& PointAxis(Physical::Point& p, u8 axis) { return axis == 0 ? p.X : p.Y; }
        S_FORCEINLINE u16 EdgeLeading(const Physical::Edges& e, u8 axis) { return axis == 0 ? e.Left : e.Top; }
        S_FORCEINLINE u16 EdgeTrailing(const Physical::Edges& e, u8 axis) { return axis == 0 ? e.Right : e.Bottom; }
        S_FORCEINLINE u16 EdgeSum(const Physical::Edges& e, u8 axis) { return EdgeLeading(e, axis) + EdgeTrailing(e, axis); }
        S_FORCEINLINE u16 MarginSum(const Physical::Edges& m, u8 axis) { return EffectiveMargin(EdgeLeading(m, axis)) + EffectiveMargin(EdgeTrailing(m, axis)); }
        S_FORCEINLINE Physical::Rect DeflateRect(const Physical::Rect& r, const Physical::Edges& e) { return { r.Left + e.Left, r.Top + e.Top, r.Right - e.Right, r.Bottom - e.Bottom }; }
        S_FORCEINLINE u16 FrameLeading(const LayoutNode* el, u8 axis)
        {
            return EffectiveMargin(EdgeLeading(el->Layout.Margin, axis)) + EdgeLeading(el->Layout.Border, axis) + EdgeLeading(el->Layout.Padding, axis);
        }
        S_FORCEINLINE u16 FrameSum(const LayoutNode* el, u8 axis)
        {
            return MarginSum(el->Layout.Margin, axis) + EdgeSum(el->Layout.Border, axis) + EdgeSum(el->Layout.Padding, axis);
        }
        S_FORCEINLINE u32 OuterFromBorderBox(u32 borderBox, const LayoutNode* el, u8 axis)
        {
            return max(borderBox, (u32)(EdgeSum(el->Layout.Border, axis) + EdgeSum(el->Layout.Padding, axis))) + MarginSum(el->Layout.Margin, axis);
        }
        S_FORCEINLINE const Size& SizeSpec(const LayoutNode* el, u8 axis) { return axis == 0 ? el->Layout.Width : el->Layout.Height; }
        S_FORCEINLINE const Size& MinSpec(const LayoutNode* el, u8 axis) { return axis == 0 ? el->Layout.MinWidth : el->Layout.MinHeight; }
        S_FORCEINLINE const Size& MaxSpec(const LayoutNode* el, u8 axis) { return axis == 0 ? el->Layout.MaxWidth : el->Layout.MaxHeight; }

        S_FORCEINLINE bool ResolveSpec(const Size& spec, const LayoutNode* el, u8 axis, u32 avail, u32 basis, bool definite, u32* out)
        {
            switch (spec.Kind)
            {
            case SizeKind::PhysicalPixels: *out = OuterFromBorderBox((u32)spec.Value, el, axis); return true;
            case SizeKind::Percent:
                if (!definite || basis == SizeUnbounded) return false;
                *out = OuterFromBorderBox((u32)((u64)basis * spec.Value / 100), el, axis);
                return true;
            case SizeKind::Fill:    if (!definite) return false; *out = avail; return true;
            case SizeKind::Fit:     return false;
            case SizeKind::Pixels:  S_FAIL(S("Layout sizes are physical; convert them with UI::ToPhysical"));
            }
            return false;
        }

        S_FORCEINLINE bool ResolveMinBound(const Size& spec, u32 basis, const LayoutNode* el, u8 axis, u32* out)
        {
            return spec.Kind != SizeKind::Fill && ResolveSpec(spec, el, axis, 0, basis, basis != SizeUnbounded, out);
        }

        S_FORCEINLINE bool ResolveBound(const Size& spec, u32 basis, const LayoutNode* el, u8 axis, u32* out)
        {
            return !(spec.Kind == SizeKind::PhysicalPixels && spec.Value == 0) && ResolveMinBound(spec, basis, el, axis, out);
        }

        S_FORCEINLINE u8 ExplicitMinMask(const LayoutNode* node)
        {
            u8 mask = 0;
            for (u8 axis = 0; axis < 2; ++axis)
            {
                const SizeKind kind = MinSpec(node, axis).Kind;
                if (kind == SizeKind::PhysicalPixels || kind == SizeKind::Percent) mask |= (u8)(1u << axis);
            }
            return mask;
        }

        S_FORCEINLINE u32 ResolveAxisOuter(const LayoutNode* el, u8 axis, const AxisOffer& a, u32* outLo, u32* outHi, bool* outLoose)
        {
            u32 outer = 0;
            bool loose = false;
            if (a.Tight) outer = a.Max;
            else loose = !ResolveSpec(SizeSpec(el, axis), el, axis, a.Max, a.Basis, a.Definite(), &outer);

            u32 lo = 0, hi = SizeUnbounded, bound;
            if (ResolveBound(MaxSpec(el, axis), a.Basis, el, axis, &bound)) hi = bound;
            if (ResolveBound(MinSpec(el, axis), a.Basis, el, axis, &bound)) lo = bound;
            *outLo = lo;
            *outHi = hi;
            *outLoose = loose;
            return outer;
        }

        S_FORCEINLINE u8 DependsOnDefiniteSizeMask(const LayoutNode* node)
        {
            u8 mask = 0;
            for (u8 axis = 0; axis < 2; ++axis)
            {
                const SizeKind kind = SizeSpec(node, axis).Kind;
                if (kind == SizeKind::Fill || kind == SizeKind::Percent
                    || MinSpec(node, axis).Kind == SizeKind::Percent || MaxSpec(node, axis).Kind == SizeKind::Percent)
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
            return (child->Layout.Overflow != Overflow::Visible || kind == SizeKind::Fit) ? child->Layout.FlexShrink : 0;
        }

        S_FORCEINLINE bool CanShrinkMain(const LayoutNode* child, u8 mainAxis)
        {
            if (EffectiveFlexShrink(child, mainAxis) == 0) return false;
            return SizeSpec(child, mainAxis).Kind != SizeKind::Fit || (child->Internal.Shrinkable & (1u << mainAxis)) != 0;
        }

        S_FORCEINLINE void AccumulateChildMaxContent(Physical::Size& children, const LayoutNode* child, u8 mainAxis)
        {
            for (u8 axis = 0; axis < 2; ++axis)
            {
                u32 extent;
                if (!ResolveSpec(SizeSpec(child, axis), child, axis, 0, 0, false, &extent))
                {
                    extent = SizeAxis(child->Geometry.MaxContentSize, axis) + FrameSum(child, axis);
                }
                u32& total = SizeAxis(children, axis);
                total = (axis == mainAxis) ? total + extent : max(total, extent);
            }
        }

        S_FORCEINLINE AlignItems EffectiveAlign(const LayoutNode* parent, const LayoutNode* child)
        {
            AlignItems align = child->Layout.AlignSelf == AlignSelf::Auto
                                   ? parent->Layout.AlignItems
                                   : (AlignItems)((u8)child->Layout.AlignSelf - 1);
            const SizeKind crossKind = SizeSpec(child, MainAxisOf(parent) ^ 1).Kind;
            if (align == AlignItems::Baseline
                && (parent->Layout.Direction != FlexDirection::Row || crossKind == SizeKind::Fill || crossKind == SizeKind::Percent))
            {
                align = AlignItems::Start;
            }
            if (align == AlignItems::Stretch && crossKind != SizeKind::Fit) align = AlignItems::Start;
            return align;
        }

        static_assert((u8)AlignSelf::Start == (u8)AlignItems::Start + 1 && (u8)AlignSelf::Baseline == (u8)AlignItems::Baseline + 1);
        static_assert((u8)AlignContent::Start == (u8)JustifyContent::Start + 1 && (u8)AlignContent::SpaceEvenly == (u8)JustifyContent::SpaceEvenly + 1);

        S_FORCEINLINE AlignItems ResolvedAlign(const LayoutNode* parent, const LayoutNode* child, u8 crossAxis)
        {
            const bool lead = IsMarginAuto(EdgeLeading(child->Layout.Margin, crossAxis));
            const bool trail = IsMarginAuto(EdgeTrailing(child->Layout.Margin, crossAxis));
            if (lead) return trail ? AlignItems::Center : AlignItems::End;
            return trail ? AlignItems::Start : EffectiveAlign(parent, child);
        }

        S_FORCEINLINE u32 ChildAscent(const LayoutNode* child, u8 crossAxis)
        {
            return min(child->Geometry.Baseline, SizeAxis(child->Geometry.DesiredSize, crossAxis));
        }

        S_FORCEINLINE void AccumulateLineCross(FlexLine& line, const LayoutNode* parent, const LayoutNode* child, u8 crossAxis)
        {
            const u32 childCross = SizeAxis(child->Geometry.DesiredSize, crossAxis);
            line.CrossAxisSize = max(line.CrossAxisSize, childCross);
            if (!parent->Internal.HasBaselineChild || ResolvedAlign(parent, child, crossAxis) != AlignItems::Baseline) return;

            const u32 ascent = ChildAscent(child, crossAxis);
            line.MaxAscent = max(line.MaxAscent, ascent);
            line.MaxDescent = max(line.MaxDescent, childCross - ascent);
            const u64 combined = (u64)line.MaxAscent + line.MaxDescent;
            line.CrossAxisSize = max(line.CrossAxisSize, combined > SizeUnbounded ? SizeUnbounded : (u32)combined);
        }

        template <typename Fn> S_FORCEINLINE void ForEachLineChild(const FlexLine& line, Fn&& fn)
        {
            LayoutNode* child = line.First;
            for (u32 ci = 0; ci < line.ChildCount && child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Hierarchy.Next) S_PREFETCH(child->Hierarchy.Next);
                if (child->Layout.Position == Position::Absolute) continue;
                fn(child, ci++);
            }
        }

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

        AxisSpacing DistributeSpace(JustifyContent mode, u32 free, u32 count)
        {
            if (free == 0 || count == 0) return {};
            switch (mode)
            {
            case JustifyContent::Center:       return { free / 2, 0 };
            case JustifyContent::End:          return { free, 0 };
            case JustifyContent::SpaceBetween: return { 0, count > 1 ? free / (count - 1) : 0 };
            case JustifyContent::SpaceAround:  { const u32 b = free / count; return { b / 2, b }; }
            case JustifyContent::SpaceEvenly:  { const u32 b = free / (count + 1); return { b, b }; }
            default:                           return {};
            }
        }

        void PositionFlexLines(LayoutNode* element, FlexLines& lines, u32 mainAvail, u32 crossAvail)
        {
            const u8 mainAxis = MainAxisOf(element);
            const u8 crossAxis = mainAxis ^ 1;
            const u16 gap = element->Layout.Gap;
            const bool reverse = element->Layout.Reverse != 0;
            const JustifyContent justify = element->Layout.JustifyContent;

            AxisSpacing crossDist = {};
            if (!element->Layout.Wrap)
            {
                if (lines.Count == 1) lines.Lines[0].CrossAxisSize = crossAvail;
            }
            else
            {
                const u32 crossFree = SubSat(crossAvail, GetLineTotals(lines, element->Layout.CrossGap).Cross);
                if (element->Layout.AlignContent == AlignContent::Stretch)
                {
                    const u32 extra = lines.Count ? crossFree / lines.Count : 0;
                    for (u32 li = 0; li < lines.Count; ++li) lines.Lines[li].CrossAxisSize += extra;
                }
                else
                {
                    crossDist = DistributeSpace((JustifyContent)((u8)element->Layout.AlignContent - 1), crossFree, lines.Count);
                }
            }

            u32 crossOffset = crossDist.Start;
            for (u32 li = 0; li < lines.Count; ++li)
            {
                const FlexLine& line = lines.Lines[li];
                u16 autoMargins = 0;
                if (element->HasAutoMarginChild)
                {
                    ForEachLineChild(line,
                        [&](LayoutNode* child, u32)
                        {
                            if (IsMarginAuto(EdgeLeading(child->Layout.Margin, mainAxis))) autoMargins++;
                            if (IsMarginAuto(EdgeTrailing(child->Layout.Margin, mainAxis))) autoMargins++;
                        });
                }

                const u32 free = SubSat(mainAvail, line.MainAxisSize);
                const u32 autoMarginAmt = autoMargins > 0 ? free / autoMargins : 0;
                const AxisSpacing mainDist = autoMargins > 0 ? AxisSpacing{} : DistributeSpace(justify, free, line.ChildCount);
                u32 mainOffset = reverse ? (mainAvail - mainDist.Start) : mainDist.Start;

                ForEachLineChild(line,
                    [&](LayoutNode* child, u32 ci)
                    {
                        const u32 autoBefore = autoMarginAmt && IsMarginAuto(EdgeLeading(child->Layout.Margin, mainAxis)) ? autoMarginAmt : 0;
                        const u32 autoAfter = autoMarginAmt && IsMarginAuto(EdgeTrailing(child->Layout.Margin, mainAxis)) ? autoMarginAmt : 0;
                        mainOffset = reverse ? (mainOffset - autoAfter) : (mainOffset + autoBefore);

                        const AlignItems align = ResolvedAlign(element, child, crossAxis);
                        if (align == AlignItems::Stretch)
                        {
                            u32 stretched = line.CrossAxisSize;
                            u32 bound = 0;
                            if (ResolveBound(MaxSpec(child, crossAxis), crossAvail, child, crossAxis, &bound)) stretched = min(stretched, bound);
                            u32& childCross = SizeAxis(child->Geometry.DesiredSize, crossAxis);
                            childCross = max(childCross, stretched);
                        }

                        const u32 childCross = SizeAxis(child->Geometry.DesiredSize, crossAxis);
                        const u32 crossFree = SubSat(line.CrossAxisSize, childCross);
                        u32 itemCross = 0;
                        if (align == AlignItems::Center) itemCross = crossFree / 2;
                        else if (align == AlignItems::End) itemCross = crossFree;
                        else if (align == AlignItems::Baseline)
                        {
                            const u32 groupOffset = SubSat(line.CrossAxisSize, line.MaxAscent + line.MaxDescent) / 2;
                            itemCross = min(groupOffset + SubSat(line.MaxAscent, ChildAscent(child, crossAxis)), crossFree);
                        }

                        const u32 childMain = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                        Physical::Point origin;
                        PointAxis(origin, mainAxis) = (i32)(reverse ? (mainOffset - childMain) : mainOffset);
                        PointAxis(origin, crossAxis) = (i32)(crossOffset + itemCross);
                        child->Geometry.Origin = origin;

                        const u32 advance = childMain + (reverse ? autoBefore : autoAfter) + mainDist.Between
                                            + (ci < line.ChildCount - 1 ? gap : 0);
                        mainOffset = reverse ? (mainOffset - advance) : (mainOffset + advance);
                    });

                crossOffset += line.CrossAxisSize + element->Layout.CrossGap + crossDist.Between;
            }
        }

        u32 ContentBaselineAt(const LayoutNode* node, u32 contentCross)
        {
            const i32 offset = node->ContentBaseline;
            const i32 baseline = (BaselineAnchor)node->ContentBaselineAnchor == BaselineAnchor::Center
                                     ? (i32)(contentCross / 2) + offset
                                     : ((BaselineAnchor)node->ContentBaselineAnchor == BaselineAnchor::Bottom ? (i32)contentCross - offset : offset);
            return baseline < 0 ? 0u : min((u32)baseline, contentCross);
        }

        u32 ResolveBaseline(const LayoutNode* element, Physical::Size outer)
        {
            const u32 topFrame = FrameLeading(element, 1);
            if (element->HasContentBaseline) return topFrame + ContentBaselineAt(element, SubSat(outer.Height, FrameSum(element, 1)));

            const LayoutNode* firstInFlow = nullptr;
            const LayoutNode* onBaseline = nullptr;
            const bool checkBaseline = element->Layout.Direction == FlexDirection::Row && element->Internal.HasBaselineChild != 0;
            i32 firstLineBottom = INT32_MAX;

            for (const LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Layout.Position == Position::Absolute) continue;
                if (!firstInFlow)
                {
                    firstInFlow = child;
                    if (!checkBaseline) break;
                    if (element->Layout.Wrap) firstLineBottom = child->Geometry.Origin.Y + (i32)child->Geometry.DesiredSize.Height;
                }
                else if (element->Layout.Wrap && child->Geometry.Origin.Y >= firstLineBottom) break;

                if (checkBaseline && ResolvedAlign(element, child, 1) == AlignItems::Baseline) { onBaseline = child; break; }
            }

            if (!firstInFlow) return SubSat(outer.Height, EffectiveMargin(element->Layout.Margin.Bottom));
            const LayoutNode* source = onBaseline ? onBaseline : firstInFlow;
            const u32 ascent = onBaseline ? ChildAscent(source, 1) : source->Geometry.Baseline;
            return (u32)max(0, (i32)topFrame + source->Geometry.Origin.Y + (i32)ascent);
        }

        Physical::Size MeasureElement(PassState& pass, LayoutNode* element, Offer offer);

        S_NOINLINE void ResolveFlexLine(
            PassState& pass, const FlexLine& line, u8 mainAxis, u8 crossAxis, const Offer& cc, u64 gapsTotal, bool growing)
        {
            struct FlexItem
            {
                u32 Base, Min, Max, Target;
                u64 Factor;
                i8 Violation;
                bool Frozen;
            };

            const AxisOffer& mainOffer = cc.Axis[mainAxis];
            const AxisOffer& crossOffer = cc.Axis[crossAxis];
            InlineBuffer<FlexItem, 16> items(pass.Scratch, line.ChildCount);

            auto MinContentFloor = [&](LayoutNode* child) -> u32
            {
                u32 bound;
                if (ResolveMinBound(MinSpec(child, mainAxis), mainOffer.Basis, child, mainAxis, &bound)) return bound;
                u32 floor = MarginSum(child->Layout.Margin, mainAxis);
                if (child->Layout.Overflow == Overflow::Visible && SizeSpec(child, mainAxis).Kind == SizeKind::Fit)
                {
                    const Physical::Size kept = child->Geometry.DesiredSize;
                    Offer probe;
                    probe.Axis[mainAxis].SetLoose(1);
                    probe.Axis[crossAxis].SetLoose(crossOffer.Max, !crossOffer.Definite());
                    probe.Axis[0].Basis = cc.Axis[0].Basis;
                    probe.Axis[1].Basis = cc.Axis[1].Basis;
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
                    const u32 hyp = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                    if (growing)
                    {
                        const Size& spec = SizeSpec(child, mainAxis);
                        u32 flexBase = hyp;
                        if (spec.Kind == SizeKind::Fill) flexBase = MarginSum(child->Layout.Margin, mainAxis);
                        else ResolveSpec(spec, child, mainAxis, mainOffer.Max, mainOffer.Basis, mainOffer.Definite(), &flexBase);

                        u32 lo = MarginSum(child->Layout.Margin, mainAxis), hi = SizeUnbounded, bound;
                        if (ResolveBound(MinSpec(child, mainAxis), mainOffer.Basis, child, mainAxis, &bound)) lo = max(lo, bound);
                        if (ResolveBound(MaxSpec(child, mainAxis), mainOffer.Basis, child, mainAxis, &bound)) hi = bound;
                        if (hi < lo) hi = lo;
                        const u64 factor = EffectiveFlexGrow(child, mainAxis);
                        items[ci] = { flexBase, lo, hi, hyp, factor, 0, factor == 0 || flexBase > hyp };
                    }
                    else
                    {
                        const bool frozen = !CanShrinkMain(child, mainAxis);
                        const u64 factor = frozen ? 0 : (u64)EffectiveFlexShrink(child, mainAxis) * hyp;
                        items[ci] = { hyp, frozen ? 0u : MinContentFloor(child), hyp, hyp, factor, 0, frozen };
                    }
                });

            for (u32 round = 0; round <= line.ChildCount; ++round)
            {
                u64 used = gapsTotal;
                u64 totalFactor = 0;
                for (u32 ci = 0; ci < line.ChildCount; ++ci)
                {
                    if (items[ci].Frozen) used += items[ci].Target;
                    else { used += items[ci].Base; totalFactor += items[ci].Factor; }
                }
                if (totalFactor == 0) break;

                const u64 rem = growing ? (used < mainOffer.Max ? (mainOffer.Max - used) : 0) : (used > mainOffer.Max ? (used - mainOffer.Max) : 0);
                u64 accum = 0;
                i64 totalViolation = 0;

                for (u32 ci = 0; ci < line.ChildCount; ++ci)
                {
                    FlexItem& item = items[ci];
                    if (item.Frozen) { item.Violation = 0; continue; }

                    u32 unclamped;
                    if (growing)
                    {
                        accum += rem * item.Factor;
                        const u32 growAmt = (u32)(accum / totalFactor);
                        accum -= (u64)growAmt * totalFactor;
                        unclamped = AddSat(item.Base, growAmt);
                    }
                    else
                    {
                        u64 delta = 0;
                        if (item.Factor > 0)
                        {
                            delta = (rem <= (UINT64_MAX - (totalFactor - 1)) / item.Factor)
                                        ? (rem * item.Factor + totalFactor - 1) / totalFactor
                                        : (u64)ceil((f64)rem * ((f64)item.Factor / (f64)totalFactor));
                        }
                        unclamped = SubSat(item.Base, delta > UINT32_MAX ? UINT32_MAX : (u32)delta);
                    }

                    const u32 clamped = min(max(unclamped, item.Min), item.Max);
                    item.Target = clamped;
                    if (clamped > unclamped) { item.Violation = 1; totalViolation += (i64)(clamped - unclamped); }
                    else if (clamped < unclamped) { item.Violation = -1; totalViolation -= (i64)(unclamped - clamped); }
                    else { item.Violation = 0; }
                }

                if (totalViolation == 0) break;
                const i8 freezeSign = totalViolation > 0 ? 1 : -1;
                bool anyFrozen = false;
                for (u32 ci = 0; ci < line.ChildCount; ++ci)
                {
                    if (!items[ci].Frozen && items[ci].Violation == freezeSign) { items[ci].Frozen = true; anyFrozen = true; }
                }
                if (!anyFrozen) break;
            }

            ForEachLineChild(line, [&](LayoutNode* child, u32 ci) { SizeAxis(child->Geometry.DesiredSize, mainAxis) = items[ci].Target; });
        }

        Physical::Size MeasureChildren(PassState& pass, LayoutNode* element, const Offer& cc, Physical::Size* outChildrenMaxContent)
        {
            const u8 mainAxis = MainAxisOf(element);
            const u8 crossAxis = mainAxis ^ 1;
            const AxisOffer& mainOffer = cc.Axis[mainAxis];
            const AxisOffer& crossOffer = cc.Axis[crossAxis];
            const bool mainDefinite = mainOffer.Definite();
            const bool crossDefinite = crossOffer.Definite();
            const bool wrap = element->Layout.Wrap != 0;
            const u16 gap = element->Layout.Gap;

            auto StretchesCross = [&](const LayoutNode* child)
            { return EffectiveAlign(element, child) == AlignItems::Stretch && (!wrap || element->Layout.AlignContent == AlignContent::Stretch); };

            auto WantsCrossSize = [&](const LayoutNode* child)
            {
                const SizeKind kind = SizeSpec(child, crossAxis).Kind;
                return kind == SizeKind::Fill || StretchesCross(child) || (kind == SizeKind::Percent && crossOffer.Basis != SizeUnbounded);
            };

            auto ProbeLoose = [&](LayoutNode* child)
            {
                const bool stretches = crossDefinite && !wrap && StretchesCross(child);
                Offer probe;
                probe.Axis[mainAxis].SetLoose(SizeUnbounded);
                if (stretches) probe.Axis[crossAxis].SetTight(crossOffer.Max);
                else probe.Axis[crossAxis].SetLoose(crossOffer.Max, !crossDefinite);
                probe.Axis[0].Basis = cc.Axis[0].Basis;
                probe.Axis[1].Basis = cc.Axis[1].Basis;
                probe.MinContent = cc.MinContent;
                MeasureElement(pass, child, probe);
            };

            struct LineMetrics
            {
                u64 Consumed = 0;
                u32 GrowWeight = 0;
                u64 ShrinkScaled = 0;
                bool GrowHasBounds = false;
            };

            auto AccumulateMetrics = [&](LineMetrics& m, const LayoutNode* child, u32 base)
            {
                m.Consumed += base;
                const u16 grow = EffectiveFlexGrow(child, mainAxis);
                m.GrowWeight += grow;
                if (grow > 0 && !m.GrowHasBounds)
                {
                    u32 dummy;
                    if (ResolveBound(MinSpec(child, mainAxis), mainOffer.Basis, child, mainAxis, &dummy)
                        || ResolveBound(MaxSpec(child, mainAxis), mainOffer.Basis, child, mainAxis, &dummy))
                    {
                        m.GrowHasBounds = true;
                    }
                }
                if (CanShrinkMain(child, mainAxis)) m.ShrinkScaled += (u64)EffectiveFlexShrink(child, mainAxis) * base;
            };

            FlexLine stackLines[16];
            FlexLines lines = { stackLines, 1 };
            u32 lineCap = 16;
            stackLines[0] = {};
            LineMetrics singleMetrics = {};
            bool anyWantsCross = false;
            bool simplePosition = !wrap && !element->Layout.Reverse && element->Layout.JustifyContent == JustifyContent::Start
                                  && !element->HasAutoMarginChild && !element->Internal.HasBaselineChild
                                  && (element->Layout.AlignItems == AlignItems::Start || element->Layout.AlignItems == AlignItems::Stretch);

            for (LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Hierarchy.Next) S_PREFETCH(child->Hierarchy.Next);
                if (child->Layout.Position == Position::Absolute) { child->NeedsBaseline = 0; continue; }

                child->NeedsBaseline =
                    element->NeedsBaseline || (element->Internal.HasBaselineChild && ResolvedAlign(element, child, crossAxis) == AlignItems::Baseline);

                if (simplePosition
                    && (child->Layout.AlignSelf != AlignSelf::Auto
                        || IsMarginAuto(EdgeLeading(child->Layout.Margin, crossAxis))
                        || IsMarginAuto(EdgeTrailing(child->Layout.Margin, crossAxis))))
                {
                    simplePosition = false;
                }

                const Size& spec = SizeSpec(child, mainAxis);
                u32 base = 0;
                bool resolved = false;
                if (spec.Kind == SizeKind::Fill)
                {
                    base = MarginSum(child->Layout.Margin, mainAxis);
                    resolved = mainDefinite && !wrap;
                }
                else
                {
                    resolved = ResolveSpec(spec, child, mainAxis, mainOffer.Max, mainOffer.Basis, mainDefinite, &base);
                }
                if (!resolved)
                {
                    ProbeLoose(child);
                    base = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                }
                else
                {
                    u32 bound;
                    if (ResolveBound(MaxSpec(child, mainAxis), mainOffer.Basis, child, mainAxis, &bound)) base = min(base, bound);
                    if (ResolveBound(MinSpec(child, mainAxis), mainOffer.Basis, child, mainAxis, &bound)) base = max(base, bound);
                    SizeAxis(child->Geometry.DesiredSize, mainAxis) = base;
                }

                if (!crossDefinite && !anyWantsCross && WantsCrossSize(child)) anyWantsCross = true;

                FlexLine* line = &lines.Lines[lines.Count - 1];
                if (wrap && line->ChildCount > 0 && mainOffer.Max != SizeUnbounded && (u64)line->MainAxisSize + base + gap > mainOffer.Max)
                {
                    if (lines.Count == lineCap)
                    {
                        const u32 nextCap = max(64u, lineCap * 2);
                        auto* grown = SArena_PushArrayRaw<FlexLine>(pass.Scratch, nextCap);
                        memcpy(grown, lines.Lines, sizeof(FlexLine) * lines.Count);
                        lines.Lines = grown;
                        lineCap = nextCap;
                    }
                    line = &lines.Lines[lines.Count++];
                    *line = {};
                }
                if (line->ChildCount == 0) line->First = child;
                if (wrap) line->MainAxisSize = AddSat(line->MainAxisSize, (u64)base + (line->ChildCount > 0 ? gap : 0));
                else AccumulateMetrics(singleMetrics, child, base);
                line->ChildCount++;
            }

            const bool inlinePosition = simplePosition && (crossDefinite || !anyWantsCross);
            Physical::Size childrenMaxContent = {};
            u32 totalInFlow = 0;

            for (u32 li = 0; li < lines.Count; ++li)
            {
                FlexLine& line = lines.Lines[li];
                const u64 gapsTotal = line.ChildCount > 1 ? (u64)gap * (line.ChildCount - 1) : 0;

                LineMetrics m = singleMetrics;
                if (wrap)
                {
                    m = {};
                    ForEachLineChild(line, [&](LayoutNode* child, u32) { AccumulateMetrics(m, child, SizeAxis(child->Geometry.DesiredSize, mainAxis)); });
                }
                m.Consumed += gapsTotal;

                const u32 freeSpace = (mainDefinite && m.Consumed < mainOffer.Max) ? (u32)(mainOffer.Max - m.Consumed) : 0;
                const bool shrankLine = mainDefinite && m.Consumed > mainOffer.Max && m.ShrinkScaled > 0;
                const bool grewWithBounds = freeSpace > 0 && m.GrowWeight > 0 && m.GrowHasBounds;

                if (shrankLine) ResolveFlexLine(pass, line, mainAxis, crossAxis, cc, gapsTotal, false);
                else if (grewWithBounds) ResolveFlexLine(pass, line, mainAxis, crossAxis, cc, gapsTotal, true);

                if (freeSpace == 0 && !wrap && mainDefinite && m.GrowWeight > 0)
                {
                    ForEachLineChild(line, [&](LayoutNode* child, u32) { if (SizeSpec(child, mainAxis).Kind == SizeKind::Fill) ProbeLoose(child); });
                }

                u64 growAccum = 0, lineMain = 0;
                u32 mainPos = 0;
                line.CrossAxisSize = line.MaxAscent = line.MaxDescent = 0;

                ForEachLineChild(line,
                    [&](LayoutNode* child, u32)
                    {
                        u32 finalMain = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                        const u16 grow = EffectiveFlexGrow(child, mainAxis);
                        const bool grew = freeSpace > 0 && grow > 0 && m.GrowWeight > 0;
                        if (grew && !grewWithBounds)
                        {
                            growAccum += (u64)freeSpace * grow;
                            const u32 growAmt = (u32)(growAccum / m.GrowWeight);
                            growAccum -= (u64)growAmt * m.GrowWeight;
                            finalMain += growAmt;
                        }

                        const bool stretchCross = crossDefinite && lines.Count == 1 && StretchesCross(child);
                        const bool probeStretched = crossDefinite && !wrap && StretchesCross(child);
                        if (shrankLine || grew || stretchCross != probeStretched
                            || SizeSpec(child, mainAxis).Kind != SizeKind::Fit
                            || (child->Internal.SizeSensitive & (1u << mainAxis)) != 0)
                        {
                            Offer settled;
                            settled.Axis[mainAxis].SetTight(finalMain);
                            if (stretchCross) settled.Axis[crossAxis].SetTight(crossOffer.Max);
                            else settled.Axis[crossAxis].SetLoose(crossOffer.Max, !crossDefinite);
                            settled.Axis[0].Basis = cc.Axis[0].Basis;
                            settled.Axis[1].Basis = cc.Axis[1].Basis;
                            settled.MinContent = cc.MinContent;
                            MeasureElement(pass, child, settled);
                        }

                        const u32 childMain = SizeAxis(child->Geometry.DesiredSize, mainAxis);
                        if (inlinePosition)
                        {
                            Physical::Point origin = {};
                            PointAxis(origin, mainAxis) = (i32)mainPos;
                            child->Geometry.Origin = origin;
                            mainPos += childMain + gap;
                        }

                        lineMain += childMain;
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
                            const u32 offer = line.CrossAxisSize;
                            if (!WantsCrossSize(child) || offer == 0) return;

                            const u8 crossBit = (u8)(1u << crossAxis);
                            if (offer == SizeAxis(child->Geometry.DesiredSize, crossAxis)
                                && (child->Internal.SizeSensitive & crossBit) == 0
                                && (DependsOnDefiniteSizeMask(child) & crossBit) == 0)
                            {
                                return;
                            }

                            Offer resolved;
                            resolved.Axis[mainAxis].SetTight(SizeAxis(child->Geometry.DesiredSize, mainAxis));
                            if (EffectiveAlign(element, child) == AlignItems::Stretch) resolved.Axis[crossAxis].SetTight(offer);
                            else resolved.Axis[crossAxis].SetLoose(offer, SizeSpec(child, crossAxis).Kind != SizeKind::Fill);
                            resolved.Axis[0].Basis = cc.Axis[0].Basis;
                            resolved.Axis[1].Basis = cc.Axis[1].Basis;
                            resolved.MinContent = cc.MinContent;
                            MeasureElement(pass, child, resolved);
                            anyCrossRemeasured = true;
                        });
                }
                if (anyCrossRemeasured)
                {
                    childrenMaxContent = {};
                    for (u32 li = 0; li < lines.Count; ++li)
                    {
                        FlexLine& line = lines.Lines[li];
                        u64 lineMain = 0;
                        line.CrossAxisSize = line.MaxAscent = line.MaxDescent = 0;
                        ForEachLineChild(line,
                            [&](LayoutNode* child, u32)
                            {
                                lineMain += SizeAxis(child->Geometry.DesiredSize, mainAxis);
                                AccumulateLineCross(line, element, child, crossAxis);
                                AccumulateChildMaxContent(childrenMaxContent, child, mainAxis);
                            });
                        if (line.ChildCount > 1) lineMain += (u64)gap * (line.ChildCount - 1);
                        line.MainAxisSize = lineMain > SizeUnbounded ? SizeUnbounded : (u32)lineMain;
                    }
                    totals = GetLineTotals(lines, element->Layout.CrossGap);
                }
            }

            if (totalInFlow > 1) SizeAxis(childrenMaxContent, mainAxis) += (u32)gap * (totalInFlow - 1);

            if (!inlinePosition)
            {
                PositionFlexLines(element, lines, mainDefinite ? mainOffer.Max : totals.MaxMain, crossDefinite ? crossOffer.Max : totals.Cross);
            }

            *outChildrenMaxContent = childrenMaxContent;
            Physical::Size content;
            SizeAxis(content, mainAxis) = totals.MaxMain;
            SizeAxis(content, crossAxis) = totals.Cross;
            return content;
        }

        void MeasureAbsoluteChildren(PassState& pass, LayoutNode* element, Physical::Size paddingBox)
        {
            if (!element->HasAbsoluteChild) return;
            for (LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Hierarchy.Next) S_PREFETCH(child->Hierarchy.Next);
                if (child->Layout.Position != Position::Absolute) continue;

                Offer c;
                c.Axis[0] = { paddingBox.Width, paddingBox.Width, 0, 0 };
                c.Axis[1] = { paddingBox.Height, paddingBox.Height, 0, 0 };
                const i32 leads[2] = { child->Layout.Inset.Left, child->Layout.Inset.Top };
                const i32 trails[2] = { child->Layout.Inset.Right, child->Layout.Inset.Bottom };

                for (u8 axis = 0; axis < 2; ++axis)
                {
                    if (SizeSpec(child, axis).Kind != SizeKind::Fit) continue;
                    const i32 room = (i32)SizeAxis(paddingBox, axis) - (leads[axis] == InsetAuto ? 0 : leads[axis])
                                     - (trails[axis] == InsetAuto ? 0 : trails[axis]);
                    const u32 size = (u32)max(0, room);
                    if (leads[axis] != InsetAuto && trails[axis] != InsetAuto) c.Axis[axis].SetTight(size);
                    else c.Axis[axis].SetLoose(size);
                }
                MeasureElement(pass, child, c);

                Physical::Point origin;
                for (u8 axis = 0; axis < 2; ++axis)
                {
                    const i32 parentExtent = (i32)SizeAxis(paddingBox, axis);
                    const i32 childSize = (i32)SizeAxis(child->Geometry.DesiredSize, axis);
                    i32 pos = 0;
                    if (leads[axis] != InsetAuto) pos = leads[axis];
                    else if (trails[axis] != InsetAuto) pos = parentExtent - trails[axis] - childSize;
                    else if (IsMarginAuto(EdgeLeading(child->Layout.Margin, axis))
                             && IsMarginAuto(EdgeTrailing(child->Layout.Margin, axis)))
                        pos = (parentExtent - childSize) / 2;
                    PointAxis(origin, axis) = pos;
                }
                child->Geometry.Origin = origin;
            }
        }

        void MeasureContent(PassState& pass, LayoutNode* element, const Offer& inner, Physical::Size* content, Physical::Size* maxContent)
        {
            *content = {};
            Physical::Size childrenMax = {};
            if (element->Hierarchy.First) *content = MeasureChildren(pass, element, inner, &childrenMax);

            Physical::Size ownMax = {};
            if (element->Measure)
            {
                Constraints pub;
                pub.MinWidth = inner.Axis[0].Tight ? inner.Axis[0].Max : 0;
                pub.MaxWidth = inner.Axis[0].Max;
                pub.MinHeight = inner.Axis[1].Tight ? inner.Axis[1].Max : 0;
                pub.MaxHeight = inner.Axis[1].Max;
                pub.PercentBasisWidth = inner.Axis[0].Basis;
                pub.PercentBasisHeight = inner.Axis[1].Basis;
                pub.IndefiniteWidth = inner.Axis[0].Indefinite;
                pub.IndefiniteHeight = inner.Axis[1].Indefinite;
                pub.TightWidth = inner.Axis[0].Tight;
                pub.TightHeight = inner.Axis[1].Tight;
                pub.MinContent = inner.MinContent;

                element->HasContentMaxSize = 0;
                const Physical::Size own = element->Measure(element, pub);
                content->Width = max(content->Width, own.Width);
                content->Height = max(content->Height, own.Height);
                ownMax = element->HasContentMaxSize ? element->Geometry.MaxContentSize : own;
            }
            *maxContent = { max(childrenMax.Width, ownMax.Width), max(childrenMax.Height, ownMax.Height) };
        }

        S_FORCEINLINE Physical::Size MeasureLeaf(PassState& pass, LayoutNode* element, const Offer& c)
        {
            Perf::Count(Perf::Counter::LayoutComputed);
            if (pass.PerfPlace) [[unlikely]] { Perf::SetScope(Perf::EnterLayout(pass.PerfPlace(element))); }

            u32 outer[2];
            for (u8 axis = 0; axis < 2; ++axis)
            {
                u32 lo, hi;
                bool loose;
                const u32 val = ResolveAxisOuter(element, axis, c.Axis[axis], &lo, &hi, &loose);
                outer[axis] = max(min(loose ? (u32)FrameSum(element, axis) : val, hi), lo);
            }

            const Physical::Size result = { outer[0], outer[1] };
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

        Offer CanonicalOffer(const LayoutNode* element, const Offer& offer)
        {
            Offer c;
            c.MinContent = offer.MinContent;
            for (u8 axis = 0; axis < 2; ++axis)
            {
                const AxisOffer& a = offer.Axis[axis];
                const SizeKind kind = SizeSpec(element, axis).Kind;
                const bool percentBound = MinSpec(element, axis).Kind == SizeKind::Percent || MaxSpec(element, axis).Kind == SizeKind::Percent;
                if (percentBound || (!a.Tight && kind == SizeKind::Percent)) c.Axis[axis].Basis = a.Basis;

                if (a.Tight) c.Axis[axis].SetTight(a.Max);
                else if (kind != SizeKind::PhysicalPixels) c.Axis[axis].SetLoose(a.Max, kind != SizeKind::Fit && !a.Definite());
            }
            return c;
        }

        Physical::Size ComputeElement(PassState& pass, LayoutNode* element, const Offer& c)
        {
            Perf::Count(Perf::Counter::LayoutComputed);
            const u32 previousScope = pass.PerfPlace ? Perf::EnterLayout(pass.PerfPlace(element)) : Perf::NoElement;
            const u16 frame[2] = { FrameSum(element, 0), FrameSum(element, 1) };

            u32 outer[2], lo[2], hi[2];
            bool loose[2];
            Offer inner;
            inner.MinContent = c.MinContent;

            for (u8 axis = 0; axis < 2; ++axis)
            {
                outer[axis] = ResolveAxisOuter(element, axis, c.Axis[axis], &lo[axis], &hi[axis], &loose[axis]);
                const u32 offered = max(min(loose[axis] ? c.Axis[axis].Max : outer[axis], hi[axis]), lo[axis]);
                const u32 innerAvail = InnerAvailable(offered, frame[axis]);
                inner.Axis[axis].SetLoose(innerAvail, loose[axis]);
                inner.Axis[axis].Basis = loose[axis] ? SizeUnbounded : innerAvail;
            }

            Physical::Size content = {}, maxContent = {};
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
                    inner.Axis[axis].SetLoose(innerAvail, false);
                    inner.Axis[axis].Basis = innerAvail;
                }
                MeasureContent(pass, element, inner, &content, &maxContent);
            }

            element->Geometry.ChildrenSize = content;
            element->Geometry.MaxContentSize = maxContent;

            const Physical::Size result = { outer[0], outer[1] };
            element->Geometry.DesiredSize = result;
            element->Geometry.Baseline = element->NeedsBaseline ? ResolveBaseline(element, result) : 0;

            const u32 boxEdge[2] = { (u32)MarginSum(element->Layout.Margin, 0) + EdgeSum(element->Layout.Border, 0),
                (u32)MarginSum(element->Layout.Margin, 1) + EdgeSum(element->Layout.Border, 1) };
            MeasureAbsoluteChildren(pass, element, { SubSat(result.Width, boxEdge[0]), SubSat(result.Height, boxEdge[1]) });
            if (pass.PerfPlace) Perf::SetScope(previousScope);
            return result;
        }

        bool ReusableAt(const LayoutNode* element, const MeasureEntry& entry, const Offer& c, u8 selfMask, u8 subtreeMask)
        {
            if (entry.Key.MinContent != c.MinContent) return false;
            for (u8 axis = 0; axis < 2; ++axis)
            {
                const AxisOffer& ka = entry.Key.Axis[axis];
                const AxisOffer& ca = c.Axis[axis];
                const u8 bit = (u8)(1u << axis);
                const bool axisSubtreeSensitive = (subtreeMask & bit) != 0;
                const bool axisSelfIndependent = (selfMask & bit) == 0;
                if (ka.Basis != ca.Basis) return false;
                if (ka.Max == ca.Max && ka.Tight == ca.Tight
                    && ((!axisSubtreeSensitive && axisSelfIndependent) || ka.Indefinite == ca.Indefinite))
                {
                    continue;
                }
                if (axisSubtreeSensitive) return false;
                const u32 size = SizeAxis(entry.Size, axis);
                if (ca.Tight && ca.Max == size && ka.Max >= size) continue;
                if (!ca.Tight && axisSelfIndependent && size <= ca.Max)
                {
                    const u32 maxContentOuter = SizeAxis(entry.MaxContentSize, axis) + FrameSum(element, axis);
                    if (ka.Max >= maxContentOuter && ca.Max >= maxContentOuter) continue;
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

        S_NOINLINE bool TryReuseCached(PassState& pass, LayoutNode* element, MeasureCache& cache, const Offer& c)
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

        Physical::Size MeasureElement(PassState& pass, LayoutNode* element, Offer offer)
        {
            if (element->MeasureIndex == c_noCache) return MeasureLeaf(pass, element, offer);

            const Offer c = CanonicalOffer(element, offer);
            MeasureCache& cache = pass.Caches[element->MeasureIndex];
            if (cache.Count > 0)
            {
                for (u8 i = 0; i < cache.Count; ++i)
                {
                    if (!(cache.Entry(i).Key == c)) continue;
                    UseEntry(pass, element, cache, i);
                    return cache.Entry(i).Size;
                }
                if (element->Internal.SizeSensitive != c_bothAxes && TryReuseCached(pass, element, cache, c))
                {
                    return element->Geometry.DesiredSize;
                }
            }

            const Physical::Size result = ComputeElement(pass, element, c);
            const u8 slot = cache.Next;
            if (slot > 0 && !cache.Extra)
            {
                cache.Extra = SArena_PushArrayRaw<MeasureEntry>(pass.Scratch, c_measureEntries - 1);
            }
            cache.Entry(slot) = { c, result, element->Geometry.MaxContentSize, element->Geometry.Baseline };
            cache.Next = (u8)((slot + 1) % c_measureEntries);
            if (cache.Count < c_measureEntries) cache.Count++;
            cache.Live = cache.Last = slot;
            return result;
        }

        S_FORCEINLINE u8 NonPixelMask(const LayoutNode* node)
        {
            u8 mask = 0;
            if (node->Layout.Width.Kind != SizeKind::PhysicalPixels) mask |= c_axisX;
            if (node->Layout.Height.Kind != SizeKind::PhysicalPixels) mask |= c_axisY;
            return mask;
        }

        S_FORCEINLINE SubtreeFlags PrepareLeaf(LayoutNode* node, u32& cachedCount)
        {
            node->HasAbsoluteChild = node->HasAutoMarginChild = 0;
            node->Internal.HasBaselineChild = node->Internal.SizeSensitive = 0;
            const u8 selfDef = DependsOnDefiniteSizeMask(node);
            u8 contentShrink = 0;
            if (node->Measure)
            {
                node->MeasureIndex = cachedCount++;
                contentShrink = (node->ContentMinHeightIsNatural ? c_axisX : c_bothAxes) & NonPixelMask(node);
            }
            else node->MeasureIndex = c_noCache;
            u8 shrinkable = contentShrink | selfDef | (node->Layout.Overflow != Overflow::Visible ? c_bothAxes : 0);
            if (shrinkable != c_bothAxes) shrinkable |= ExplicitMinMask(node);
            node->Internal.Shrinkable = shrinkable;
            return { selfDef, contentShrink };
        }

        SubtreeFlags PrepareSubtree(LayoutNode* node, u32& cachedCount)
        {
            if (!node->Hierarchy.First) return PrepareLeaf(node, cachedCount);

            const u8 mainAxis = MainAxisOf(node);
            const u8 crossAxis = mainAxis ^ 1;
            const u8 mainBit = (u8)(1u << mainAxis);
            const u8 crossBit = (u8)(1u << crossAxis);
            u8 sensitive = node->Layout.Wrap ? mainBit : 0;
            u8 contentShrink = sensitive | (node->Measure ? (node->ContentMinHeightIsNatural ? c_axisX : c_bothAxes) : 0);

            bool hasAbsolute = false, hasAutoMargin = false, hasBaseline = false;
            node->MeasureIndex = cachedCount++;

            for (LayoutNode* child = node->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Hierarchy.Next) S_PREFETCH(child->Hierarchy.Next);
                const SubtreeFlags cf = child->Hierarchy.First ? PrepareSubtree(child, cachedCount) : PrepareLeaf(child, cachedCount);
                if (child->Layout.Position == Position::Absolute) hasAbsolute = true;
                else
                {
                    sensitive |= cf.SizeSensitive;
                    contentShrink |= (cf.Shrinkable & crossBit);
                    if (mainAxis == 0) contentShrink |= (cf.Shrinkable & c_axisX);
                    if (!hasAutoMargin
                        && (IsMarginAuto(EdgeLeading(child->Layout.Margin, mainAxis))
                            || IsMarginAuto(EdgeTrailing(child->Layout.Margin, mainAxis))))
                    {
                        hasAutoMargin = true;
                    }
                    if (!hasBaseline && ResolvedAlign(node, child, crossAxis) == AlignItems::Baseline) hasBaseline = true;
                }
            }

            node->HasAbsoluteChild = hasAbsolute ? 1 : 0;
            node->HasAutoMarginChild = hasAutoMargin ? 1 : 0;
            node->Internal.HasBaselineChild = hasBaseline ? 1 : 0;
            const u8 selfDef = DependsOnDefiniteSizeMask(node);
            if (contentShrink) contentShrink &= NonPixelMask(node);
            node->Internal.SizeSensitive = sensitive;
            u8 shrinkable = contentShrink | selfDef | (node->Layout.Overflow != Overflow::Visible ? c_bothAxes : 0);
            if (shrinkable != c_bothAxes) shrinkable |= ExplicitMinMask(node);
            node->Internal.Shrinkable = shrinkable;
            return { (u8)(sensitive | selfDef), contentShrink };
        }

        void SettleSubtree(PassState& pass, LayoutNode* element)
        {
            if (element->MeasureIndex != c_noCache)
            {
                MeasureCache& cache = pass.Caches[element->MeasureIndex];
                if (cache.Count > 0 && cache.Live != cache.Last)
                {
                    const Physical::Size desired = element->Geometry.DesiredSize;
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

        void UpdateScroll(PassState& pass, LayoutNode* element, Physical::Size innerSize)
        {
            const u32 overflow[2] = { SubSat(element->Geometry.ChildrenSize.Width, innerSize.Width),
                SubSat(element->Geometry.ChildrenSize.Height, innerSize.Height) };
            const bool needsScroll = element->Layout.Overflow == Overflow::Scroll
                                     || (element->Layout.Overflow == Overflow::Auto && (overflow[0] > 0 || overflow[1] > 0));

            element->Internal.Scrollable = needsScroll;
            element->Geometry.OverflowSize = needsScroll ? Physical::Size{ overflow[0], overflow[1] } : Physical::Size{};
            if (!needsScroll) { element->Scroll = {}; return; }

            for (u8 axis = 0; axis < 2; ++axis)
            {
                f32& current = axis == 0 ? element->Scroll.PositionX : element->Scroll.PositionY;
                f32& target = axis == 0 ? element->Scroll.TargetX : element->Scroll.TargetY;
                target = max(0.0f, min(target, (f32)overflow[axis]));
                if (Animation::Approach(current, target, pass.AnimationRate)) pass.NeedsAnotherFrame = true;
                (axis == 0 ? element->Scroll.Transform.X : element->Scroll.Transform.Y) = (i32)roundf(current);
            }
        }

        void ArrangeNode(PassState& pass, LayoutNode* element)
        {
            const LayoutNode* parent = element->Hierarchy.Parent;
            if (parent)
            {
                const Physical::Rect& ref = element->Layout.Position == Position::Absolute ? parent->Geometry.PaddingRect : parent->Geometry.ContentRect;
                element->Geometry.Origin.X += ref.Left;
                element->Geometry.Origin.Y += ref.Top;
            }

            const Physical::Edges& m = element->Layout.Margin;
            const Physical::Rect marginRect = LayoutMarginRect(element->Geometry);
            const Physical::Rect borderRect = DeflateRect(marginRect, { EffectiveMargin(m.Top), EffectiveMargin(m.Right), EffectiveMargin(m.Bottom), EffectiveMargin(m.Left) });
            const Physical::Rect paddingRect = DeflateRect(borderRect, element->Layout.Border);
            const Physical::Rect contentRect = DeflateRect(paddingRect, element->Layout.Padding);

            element->Geometry.BorderRect = borderRect;
            element->Geometry.PaddingRect = paddingRect;
            element->Geometry.ContentRect = contentRect;

            if (element->Layout.Overflow == Overflow::Visible)
            {
                if (element->Internal.Scrollable) element->Scroll = {};
                element->Internal.Scrollable = 0;
                element->Geometry.OverflowSize = {};
            }
            else
            {
                UpdateScroll(pass, element, { (u32)max(0, contentRect.Right - contentRect.Left), (u32)max(0, contentRect.Bottom - contentRect.Top) });
            }
            element->Internal.ClipChildren = element->Layout.ClipChildren || element->Internal.Scrollable || element->Layout.Overflow == Overflow::Hidden;

            Physical::Rect clip = paddingRect;
            Physical::Transform inheritedVisual = {};
            element->HasTransformedClip = false;
            if (parent)
            {
                const bool clipChildren = parent->Internal.ClipChildren;
                element->HasTransformedClip = parent->HasTransformedClip || (clipChildren && !parent->Geometry.CumulativeVisualTransform.IsIdentity());
                const bool parentScrollable = parent->Internal.Scrollable && !element->Layout.IgnoresParentScroll;
                if (!clipChildren && !parentScrollable)
                {
                    clip = parent->Geometry.ClipRect;
                    element->Geometry.CumulativeScrollTransform = parent->Geometry.CumulativeScrollTransform;
                    inheritedVisual = parent->Geometry.CumulativeVisualTransform;
                }
                else
                {
                    const Physical::Transform parentVisual = parent->Geometry.CumulativeVisualTransform;
                    Physical::Rect parentClip = parent->Geometry.ClipRect;
                    if (clipChildren)
                    {
                        parentClip = parentVisual.HasScale()
                                         ? parent->Geometry.PaddingRect
                                         : RectIntersection(
                                               TransformRect(parentClip, Physical::Transform{ -parentVisual.TranslateX, -parentVisual.TranslateY }),
                                               parent->Geometry.PaddingRect);
                    }
                    const Physical::Offset parentScroll = parentScrollable ? parent->Scroll.Transform : Physical::Offset{};
                    clip = TransformRect(parentClip, parentScroll);
                    element->Geometry.CumulativeScrollTransform = parent->Geometry.CumulativeScrollTransform + parentScroll;
                    inheritedVisual = clipChildren ? Physical::Transform{} : parentVisual;
                }
            }
            element->Geometry.ClipRect = clip;

            const Physical::Transform effectiveVisual = inheritedVisual * element->LocalVisualTransform();
            element->Geometry.CumulativeVisualTransform = effectiveVisual;

            const Physical::Rect visualBounds = !effectiveVisual.HasTranslation() ? marginRect : TransformRect(marginRect, effectiveVisual);
            element->Internal.Visible =
                clip.Right > clip.Left && clip.Bottom > clip.Top && (effectiveVisual.HasScale() || RectIntersects(visualBounds, clip));

            for (LayoutNode* child = element->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
            {
                if (child->Hierarchy.Next) S_PREFETCH(child->Hierarchy.Next);
                ArrangeNode(pass, child);
            }
        }

        AxisOffer MakeRootAxis(u32 minV, u32 maxV, u32 basis, bool indefinite, bool tightFlag)
        {
            AxisOffer a;
            if (tightFlag || (maxV != SizeUnbounded && !indefinite && minV >= maxV)) a.SetTight(maxV);
            else a.SetLoose(maxV, indefinite);
            a.Basis = (basis == SizeUnbounded && !indefinite && maxV != SizeUnbounded) ? maxV : basis;
            return a;
        }
    }

    void LayoutMeasure(LayoutNode* root, Constraints constraints, SArena* scratch, u32 (*perfPlace)(LayoutNode*))
    {
        if (!root) return;

        const SArenaTemp scratchTemp = SArena_BeginTemp(scratch);
        u32 cachedCount = 0;
        PrepareSubtree(root, cachedCount);
        MeasureCache* caches = cachedCount ? SArena_PushArrayRaw<MeasureCache>(scratch, cachedCount) : nullptr;
        for (u32 i = 0; i < cachedCount; ++i)
        {
            caches[i].Extra = nullptr;
            caches[i].Count = caches[i].Next = 0;
        }

        PassState pass = { scratch, caches, 1.0f, false, false, perfPlace };
        Offer rootOffer;
        rootOffer.Axis[0] = MakeRootAxis(constraints.MinWidth, constraints.MaxWidth, constraints.PercentBasisWidth, constraints.IndefiniteWidth, constraints.TightWidth);
        rootOffer.Axis[1] = MakeRootAxis(constraints.MinHeight, constraints.MaxHeight, constraints.PercentBasisHeight, constraints.IndefiniteHeight, constraints.TightHeight);
        rootOffer.MinContent = constraints.MinContent;

        root->NeedsBaseline = 0;
        MeasureElement(pass, root, rootOffer);
        if (pass.HasUnsettled) SettleSubtree(pass, root);
        SArena_EndTemp(scratchTemp);
    }

    LayoutResult LayoutArrange(LayoutNode* root, SArena* scratch, f32 animationRate)
    {
        LayoutResult result;
        if (!root) return result;

        PassState pass = { scratch, nullptr, max(0.0f, min(animationRate, 1.0f)), false, false, nullptr };
        ArrangeNode(pass, root);
        result.NeedsAnotherFrame = pass.NeedsAnotherFrame;
        return result;
    }
}
