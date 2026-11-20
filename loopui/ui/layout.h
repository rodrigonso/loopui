#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/arena.h"

// The layout engine: a flexbox measure/arrange pass over a tree of LayoutNodes.
//
// Self-contained on purpose, the way the draw list is. It knows nothing about elements,
// input, themes, fonts or rendering. It reads a spec off each node, walks the tree, and
// writes resolved geometry back.
//
// Everything it needs from the frame arrives as an argument - an arena to keep its
// measure cache and flex lines in - and the one thing it has to tell the frame, that a
// scroll animation has not settled yet, leaves in the result rather than through a call
// back into the runtime.
//
// This keeps the engine usable with no window, device, or UI context. An include of
// anything outside loopui/core here would couple the layout pass back to the app.

namespace UI
{
    struct LayoutNode;

    enum class SizeKind : u8
    {
        Pixels,
        Fit,
        Fill,
        Percent
    };
    struct Size
    {
        u16 Value = 0;
        SizeKind Kind = SizeKind::Pixels;
    };

    // Sizes are border-box, as `box-sizing: border-box` is on the web: the value is the
    // padding and border inclusive size, and only margin sits outside it. An element is
    // never smaller than its own padding and border, so a value below that resolves to
    // it rather than clipping into the frame.
    //
    // Fit is content-driven and Fill takes what it is offered, so neither is affected by
    // that rule; they already resolve to an outer size.
    constexpr Size SizePixels(u16 value) { return { value, SizeKind::Pixels }; }
    constexpr Size SizeFill() { return { 0, SizeKind::Fill }; }
    constexpr Size SizeFit() { return { 0, SizeKind::Fit }; }
    constexpr Size SizePercent(u16 percent) { return { percent, SizeKind::Percent }; }

    using Border = Edges;
    using Margin = Edges;
    constexpr u16 MarginAuto = UINT16_MAX;
    using Padding = Edges;
    // Where an absolutely positioned element sits, as CSS's inset, top, right, bottom and left do:
    // the distance of each of its edges in from its parent's padding box. Negative places it
    // outside. InsetAuto leaves a side to the element's size; set on neither of a pair, the element
    // sits at the start, or centred with auto margins. Set on both of a pair, an auto-sized
    // element is stretched between them, so Inset(0) covers the parent.
    constexpr i16 InsetAuto = INT16_MIN;
    struct Inset
    {
        i16 Left = InsetAuto, Top = InsetAuto, Right = InsetAuto, Bottom = InsetAuto;

        constexpr Inset() = default;
        constexpr Inset(i32 all) : Left((i16)all), Top((i16)all), Right((i16)all), Bottom((i16)all) {}
        constexpr Inset(i32 vertical, i32 horizontal) : Left((i16)horizontal), Top((i16)vertical), Right((i16)horizontal), Bottom((i16)vertical) {}
        constexpr Inset(i32 top, i32 horizontal, i32 bottom) : Left((i16)horizontal), Top((i16)top), Right((i16)horizontal), Bottom((i16)bottom) {}
        constexpr Inset(i32 top, i32 right, i32 bottom, i32 left) : Left((i16)left), Top((i16)top), Right((i16)right), Bottom((i16)bottom) {}
    };

    // As CSS's flex-direction: a column stacks its children, a row sets them side by side.
    enum class FlexDirection : u8
    {
        Column = 0,
        Row
    };
    enum class JustifyContent : u8
    {
        Start = 0,
        End,
        Center,
        SpaceBetween,
        SpaceAround,
        SpaceEvenly
    };

    // Baseline applies to horizontal containers and falls back to Start elsewhere.
    enum class AlignItems : u8
    {
        Start = 0,
        End,
        Center,
        Stretch,
        Baseline
    };
    enum class AlignSelf : u8
    {
        Auto = 0,
        Start,
        End,
        Center,
        Stretch,
        Baseline
    };
    enum class AlignContent : u8
    {
        Stretch = 0,
        Start,
        End,
        Center,
        SpaceBetween,
        SpaceAround,
        SpaceEvenly
    };
    enum class Overflow : u8
    {
        Visible = 0,
        Auto,
        Hidden,
        Scroll
    };
    enum class Position : u8
    {
        Relative = 0,
        Absolute
    };

    enum class BaselineAnchor : u8
    {
        Top = 0,
        Center,
        Bottom
    };

    constexpr u32 SizeUnbounded = UINT32_MAX;

    // Min == Max settles an axis and overrides the node's size spec.
    struct Constraints
    {
        u32 MinWidth = 0;
        u32 MaxWidth = SizeUnbounded;
        u32 MinHeight = 0;
        u32 MaxHeight = SizeUnbounded;
        // The containing block's content box, which percentages resolve against. It is
        // carried down separately from Min/Max because a child re-measured at a settled
        // size is still a percentage of its parent, never of itself.
        u32 PercentBasisWidth = SizeUnbounded;
        u32 PercentBasisHeight = SizeUnbounded;
        u8 IndefiniteWidth : 1 = 0;
        u8 IndefiniteHeight : 1 = 0;
        // The offer that asks for a node's min-content size, and holds for its whole subtree:
        // content it would otherwise clamp to the offer, as a single line of text or an icon,
        // reports its whole size, as it cannot be made narrower by anything but clipping.
        u8 MinContent : 1 = 0;
    };

    // Measures content the engine cannot see, in content-box units. May run several
    // times per frame, so it must be a pure function of the node and the constraints.
    using LayoutMeasureFn = Size32 (*)(LayoutNode* node, Constraints constraints);

    struct LayoutHierarchy
    {
        LayoutNode* First = nullptr;
        LayoutNode* Last = nullptr;
        LayoutNode* Next = nullptr;
        LayoutNode* Prev = nullptr;
        LayoutNode* Parent = nullptr;
        u32 ChildCount = 0;
    };

    struct LayoutSpec
    {
        UI::Margin Margin = {};
        UI::Padding Padding = {};
        UI::Border Border = {};
        UI::Size Width = {};
        UI::Size Height = {};
        UI::Size MaxWidth = {};
        UI::Size MaxHeight = {};
        UI::Size MinWidth = {};
        UI::Size MinHeight = {};
        u16 Gap = 0;
        u16 CrossGap = 0;
        UI::Inset Inset = {};
        u16 FlexGrow = 0;
        u8 FlexShrink = 1;
        UI::FlexDirection Direction = UI::FlexDirection::Column;
        UI::JustifyContent JustifyContent = UI::JustifyContent::Start;
        UI::AlignItems AlignItems = UI::AlignItems::Start;
        UI::AlignSelf AlignSelf = UI::AlignSelf::Auto;
        UI::AlignContent AlignContent = UI::AlignContent::Stretch;
        UI::Overflow Overflow = UI::Overflow::Visible;
        UI::Position Position = UI::Position::Relative;
        u8 Wrap = 0;
        u8 Reverse = 0;
        u8 IgnoresParentScroll = 0;
    };

    struct LayoutGeometry
    {
        Size32 DesiredSize = {};
        Size32 ChildrenSize = {};
        Size32 OverflowSize = {};
        Size32 MaxContentSize = {};
        Point32 Origin = {};

        // Distance from the margin-box top to the first baseline.
        u32 Baseline = 0;

        // The margin box is Origin and DesiredSize; see LayoutMarginRect.
        Rect32 ClipRect = {};
        Rect32 BorderRect = {};
        Rect32 PaddingRect = {};
        Rect32 ContentRect = {};
        Transform32 CumulativeScrollTransform = {};

        // The visual transforms of every unclipped ancestor, folded together. Visibility
        // is decided against this rather than the node's own transform, because a parent
        // that is merely displaced carries its whole subtree with it.
        Transform32 CumulativeVisualTransform = {};
    };

    // Written by the engine, read by whoever renders or hit-tests the tree.
    struct LayoutFlags
    {
        u8 Visible : 1 = false;
        u8 Scrollable : 1 = false;
        u8 ClipChildren : 1 = false;
    };

    // The engine clamps the target to the overflow it just computed and steps the
    // current position towards it, so scrolling settles against real geometry.
    struct LayoutScroll
    {
        Transform32 Transform = {};
        f32 PositionX = 0;
        f32 PositionY = 0;
        f32 TargetX = 0;
        f32 TargetY = 0;
    };

    struct LayoutNode
    {
        LayoutHierarchy Hierarchy = {};
        LayoutSpec Layout = {};
        LayoutFlags Internal = {};

        // Content baseline offset from the selected anchor in content-box units.
        u8 ContentBaselineAnchor : 2 = (u8)BaselineAnchor::Top;
        u8 HasContentBaseline : 1 = 0;
        u8 HasContentMaxSize : 1 = 0;
        // Set by the parent before measuring: something will read this node's Geometry.Baseline
        // (the parent aligns it by baseline, or needs a baseline of its own). Otherwise measurement
        // skips resolving it.
        u8 NeedsBaseline : 1 = 0;

        LayoutGeometry Geometry = {};
        LayoutScroll Scroll = {};

        // Optional unconstrained size reported by Measure.
        Size32 ContentMaxSize = {};
        i32 ContentBaseline = 0;
        // The engine's own: where this node's answers live during a measure pass.
        u32 MeasureIndex = 0;

        // Purely visual displacement: it never moves the node for layout purposes, only
        // for painting. Layout still has to know about it, because it decides visibility
        // and prunes clipped subtrees, and a node dragged into or out of its parent's
        // clip has to be culled on where it is painted, not where it was placed.
        Transform32 VisualTransform = {};
        LayoutMeasureFn Measure = nullptr;
    };
    static_assert(sizeof(LayoutNode) == 336, "LayoutNode layout changed; audit hot-node padding");

    inline Rect32 LayoutMarginRect(const LayoutGeometry& geometry)
    {
        return { geometry.Origin.X, geometry.Origin.Y, geometry.Origin.X + (i32)geometry.DesiredSize.Width,
            geometry.Origin.Y + (i32)geometry.DesiredSize.Height };
    }

    struct LayoutResult
    {
        // A scroll animation is mid-flight: the caller owes the tree another frame.
        bool NeedsAnotherFrame = false;
    };

    inline void SetContentBaseline(LayoutNode* node, u32 baseline, u32 boxHeight, BaselineAnchor anchor)
    {
        i32 offset;
        switch (anchor)
        {
        case BaselineAnchor::Center:
            offset = (i32)baseline - (i32)(boxHeight / 2);
            break;
        case BaselineAnchor::Bottom:
            offset = (i32)boxHeight - (i32)baseline;
            break;
        default:
            offset = (i32)baseline;
            break;
        }

        node->ContentBaseline = offset;
        node->ContentBaselineAnchor = (u8)anchor;
        node->HasContentBaseline = 1;
    }

    inline void SetContentMaxSize(LayoutNode* node, Size32 size)
    {
        node->ContentMaxSize = size;
        node->HasContentMaxSize = 1;
    }

    // Sizes every node bottom-up, honouring constraints from above, and leaves each node's
    // subtree measured for the offer its parent settled on. `scratch` holds the pass's
    // measure cache and is restored to its incoming mark before this returns, so nothing
    // is remembered between passes.
    //
    // Sizing only, and free of anything that has to outlive the pass: a node is reached
    // more than once here -- a Fit axis under a Min or Max bound remeasures its children,
    // and flex offers a child several sizes before settling -- so no single call's result
    // is the answer for that node. State that has to be written exactly once a frame,
    // against geometry nothing will revise, belongs to arrange, which visits each node
    // one time.
    //
    // `perfPlace`, given while the perf counters count, names each node's place in their table, so
    // that they count its layout against it.
    void LayoutMeasure(LayoutNode* root, Constraints constraints, SArena* scratch, u32 (*perfPlace)(LayoutNode*) = nullptr);

    // Places every node top-down from the sizes LayoutMeasure settled, and settles the
    // scroll animation against the rects it just assigned. `animationRate` is the
    // per-frame blend factor; 1 settles immediately. `scratch` is restored to its
    // incoming mark before this returns.
    LayoutResult LayoutArrange(LayoutNode* root, SArena* scratch, f32 animationRate);

    // Pre-order walk of a layout tree; the visitor returns false to prune the subtree
    // below a node. Templated on the node type so callers that store more per node than
    // layout does - UI::Element, or the test's own node - walk their own type without
    // casting at every use. Every node in one tree must be the same type.
    template <typename NodeT, typename Func> void TraversePreOrder(NodeT* root, Func&& visitor, u16 depth = 0)
    {
        if (root == nullptr) return;
        if (!visitor(root, depth)) return;

        for (LayoutNode* child = root->Hierarchy.First; child != nullptr; child = child->Hierarchy.Next)
        {
            TraversePreOrder(static_cast<NodeT*>(child), visitor, (u16)(depth + 1));
        }
    }
}
