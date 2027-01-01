#pragma once
#include "loopui/core/crash.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/arena.h"

namespace UI
{
    struct LayoutNode;

    enum class SizeKind : u32
    {
        Pixels,
        PhysicalPixels,
        Fit,
        Fill,
        Percent
    };
    struct Size
    {
        u32 Value : 24 = 0;
        SizeKind Kind : 8 = SizeKind::Pixels;
    };
    static_assert(sizeof(Size) == 4);

    constexpr Size MakeSize(SizeKind kind, u32 value = 0)
    {
        Size size;
        size.Value = value < 0xFFFFFFu ? value : 0xFFFFFFu;
        size.Kind = kind;
        return size;
    }
    constexpr Size SizePixels(u32 value) { return MakeSize(SizeKind::Pixels, value); }
    constexpr Size SizePhysical(u32 value) { return MakeSize(SizeKind::PhysicalPixels, value); }
    constexpr Size SizeFill() { return MakeSize(SizeKind::Fill); }
    constexpr Size SizeFit() { return MakeSize(SizeKind::Fit); }
    constexpr Size SizePercent(u16 percent) { return MakeSize(SizeKind::Percent, percent); }

    using Border = Logical::Edges;
    using Margin = Logical::Edges;
    using Padding = Logical::Edges;
    constexpr u16 MarginAuto = EdgeAuto;
    using Inset = Logical::Inset;

    using ::InsetAuto;
    using ::ToLogical;
    using ::ToPhysical;

    inline Size ToPhysical(Size size, f32 scale)
    {
        return size.Kind == SizeKind::Pixels ? SizePhysical(ToPhysical((u32)size.Value, scale)) : size;
    }

    inline f32 ToLogical(Size size, f32 scale)
    {
        S_FAIL_IF(size.Kind != SizeKind::Pixels && size.Kind != SizeKind::PhysicalPixels, LOOPUI_S("Only a size in pixels has a length"));
        return size.Kind == SizeKind::Pixels ? (f32)size.Value : ToLogical((f32)size.Value, scale);
    }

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

    using LayoutMeasureFn = Physical::Size (*)(LayoutNode* node, Constraints constraints);

    struct LayoutHierarchy
    {
        LayoutNode* First = nullptr;
        LayoutNode* Last = nullptr;
        LayoutNode* Next = nullptr;
        LayoutNode* Prev = nullptr;
        LayoutNode* Parent = nullptr;
    };

    struct LayoutSpec
    {
        Physical::Edges Margin = {};
        Physical::Edges Padding = {};
        Physical::Edges Border = {};
        UI::Size Width = SizePhysical(0);
        UI::Size Height = SizePhysical(0);
        UI::Size MaxWidth = SizePhysical(0);
        UI::Size MaxHeight = SizePhysical(0);
        UI::Size MinWidth = SizeFit();
        UI::Size MinHeight = SizeFit();
        u16 Gap = 0;
        u16 CrossGap = 0;
        Physical::Inset Inset = {};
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
        Physical::Size DesiredSize = {};
        Physical::Size ChildrenSize = {};
        Physical::Size OverflowSize = {};
        Physical::Size MaxContentSize = {};
        Physical::Point Origin = {};

        u32 Baseline = 0;

        Physical::Rect ClipRect = {};
        Physical::Rect BorderRect = {};
        Physical::Rect PaddingRect = {};
        Physical::Rect ContentRect = {};
        Physical::Offset CumulativeScrollTransform = {};

        Physical::Transform CumulativeVisualTransform = {};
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
        Physical::Offset Transform = {};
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

        i32 ContentBaseline = 0;
        u32 MeasureIndex = 0;

        Physical::Transform VisualTransform = {};
        LayoutMeasureFn Measure = nullptr;

        Physical::Transform LocalVisualTransform() const
        {
            Physical::Transform transform = VisualTransform;
            if (transform.HasScale())
            {
                const Physical::Rect& rect = Geometry.BorderRect;
                transform.TranslateX += (rect.Left + rect.Right) * 0.5f * (1.0f - transform.ScaleX);
                transform.TranslateY += (rect.Top + rect.Bottom) * 0.5f * (1.0f - transform.ScaleY);
            }
            return transform;
        }
    };
    static_assert(sizeof(LayoutNode) == 312, "LayoutNode layout changed; audit hot-node padding");

    inline Physical::Rect LayoutMarginRect(const LayoutGeometry& geometry)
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

    inline void SetContentMaxSize(LayoutNode* node, Physical::Size size)
    {
        node->Geometry.MaxContentSize = size;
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
