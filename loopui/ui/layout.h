#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/arena.h"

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

    constexpr Size SizePixels(u16 value) { return { value, SizeKind::Pixels }; }
    constexpr Size SizeFill() { return { 0, SizeKind::Fill }; }
    constexpr Size SizeFit() { return { 0, SizeKind::Fit }; }
    constexpr Size SizePercent(u16 percent) { return { percent, SizeKind::Percent }; }

    using Border = Edges;
    using Margin = Edges;
    constexpr u16 MarginAuto = UINT16_MAX;
    using Padding = Edges;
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

    struct Constraints
    {
        u32 MinWidth = 0;
        u32 MaxWidth = SizeUnbounded;
        u32 MinHeight = 0;
        u32 MaxHeight = SizeUnbounded;
        u32 PercentBasisWidth = SizeUnbounded;
        u32 PercentBasisHeight = SizeUnbounded;
        u8 IndefiniteWidth : 1 = 0;
        u8 IndefiniteHeight : 1 = 0;
        u8 TightWidth : 1 = 0;
        u8 TightHeight : 1 = 0;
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
        UI::Size MinWidth = SizeFit();
        UI::Size MinHeight = SizeFit();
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
        u8 Wrap : 1 = false;
        u8 Reverse : 1 = false;
        u8 IgnoresParentScroll : 1 = false;
        u8 ClipChildren : 1 = false;
    };

    struct LayoutGeometry
    {
        Size32 DesiredSize = {};
        Size32 ChildrenSize = {};
        Size32 OverflowSize = {};
        Size32 MaxContentSize = {};
        Point32 Origin = {};

        u32 Baseline = 0;

        Rect32 ClipRect = {};
        Rect32 BorderRect = {};
        Rect32 PaddingRect = {};
        Rect32 ContentRect = {};
        ScrollOffset CumulativeScrollTransform = {};

        Transform32 CumulativeVisualTransform = {};
    };

    struct LayoutFlags
    {
        u8 Visible : 1 = false;
        u8 Scrollable : 1 = false;
        u8 ClipChildren : 1 = false;
        u8 HasBaselineChild : 1 = 0;
        u8 SizeSensitive : 2 = 0;
        u8 Shrinkable : 2 = 0;
    };

    struct LayoutScroll
    {
        ScrollOffset Transform = {};
        f32 PositionX = 0;
        f32 PositionY = 0;
        f32 TargetX = 0;
        f32 TargetY = 0;

        void Jump(u8 axis, f32 value);
    };

    struct LayoutNode
    {
        LayoutHierarchy Hierarchy = {};
        LayoutSpec Layout = {};
        LayoutFlags Internal = {};

        u8 ContentBaselineAnchor : 2 = (u8)BaselineAnchor::Top;
        u8 HasContentBaseline : 1 = 0;
        u8 HasContentMaxSize : 1 = 0;
        u8 NeedsBaseline : 1 = 0;
        u8 ContentMinHeightIsNatural : 1 = 0;
        u8 HasAbsoluteChild : 1 = 0;
        u8 HasAutoMarginChild : 1 = 0;
        u8 HasTransformedClip : 1 = 0;

        LayoutGeometry Geometry = {};
        LayoutScroll Scroll = {};

        Size32 ContentMaxSize = {};
        i32 ContentBaseline = 0;
        u32 MeasureIndex = 0;

        Transform32 VisualTransform = {};
        LayoutMeasureFn Measure = nullptr;

        Transform32 LocalVisualTransform() const
        {
            Transform32 transform = VisualTransform;
            if (transform.HasScale())
            {
                // Resolve each scale about its own border box before composing with ancestors.
                const Rect32& rect = Geometry.BorderRect;
                transform.TranslateX += (rect.Left + rect.Right) * 0.5f * (1.0f - transform.ScaleX);
                transform.TranslateY += (rect.Top + rect.Bottom) * 0.5f * (1.0f - transform.ScaleY);
            }
            return transform;
        }
    };
    static_assert(sizeof(LayoutNode) == 320, "LayoutNode layout changed; audit hot-node padding");

    inline Rect32 LayoutMarginRect(const LayoutGeometry& geometry)
    {
        return { geometry.Origin.X, geometry.Origin.Y, geometry.Origin.X + (i32)geometry.DesiredSize.Width,
            geometry.Origin.Y + (i32)geometry.DesiredSize.Height };
    }

    struct LayoutResult
    {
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

    void LayoutMeasure(LayoutNode* root, Constraints constraints, SArena* scratch, u32 (*perfPlace)(LayoutNode*) = nullptr);

    LayoutResult LayoutArrange(LayoutNode* root, SArena* scratch, f32 animationRate);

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
