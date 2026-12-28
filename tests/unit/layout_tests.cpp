#include "tests/unit/support.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/ui/layout.h"
#include <math.h>
#include <stdlib.h>

namespace UnitTests
{
    static void SetRow(UI::LayoutNode& row, UI::LayoutNode& first, UI::LayoutNode& second)
    {
        row.Layout.Direction = UI::FlexDirection::Row;
        row.Hierarchy = { .First = &first, .Last = &second };
        first.Hierarchy = { .Next = &second, .Parent = &row };
        second.Hierarchy = { .Prev = &first, .Parent = &row };
    }

    static void Arrange(UI::LayoutNode& root, u16 width, u16 height)
    {
        root.Layout.Width = UI::SizePhysical(width);
        root.Layout.Height = UI::SizePhysical(height);
        const auto scratch = SArena_BeginScratch();
        UI::LayoutMeasure(&root, { .MaxWidth = width, .MaxHeight = height, .TightWidth = true, .TightHeight = true }, scratch.Arena);
        UI::LayoutArrange(&root, scratch.Arena, 1.0f);
        SArena_EndScratch(scratch);
    }

    void LayoutScroll_NonFiniteAndHugeJumps_ClampPositionAndTransform()
    {
        UI::LayoutScroll scroll = {};
        const f32 nan = strtof("NAN", nullptr);
        const f32 inf = strtof("INF", nullptr);
        scroll.Jump(0, nan);
        Expect(scroll.PositionX == 0.0f && scroll.TargetX == 0.0f && scroll.Transform.X == 0, "scroll jump maps NaN to 0");
        scroll.Jump(1, inf);
        Expect(scroll.PositionY == 0.0f && scroll.TargetY == 0.0f && scroll.Transform.Y == 0, "scroll jump maps +Inf to 0");
        scroll.Jump(1, -inf);
        Expect(scroll.PositionY == 0.0f && scroll.TargetY == 0.0f && scroll.Transform.Y == 0, "scroll jump maps -Inf to 0");
        scroll.Jump(0, 1e20f);
        Expect(isfinite(scroll.PositionX) && scroll.Transform.X > 0, "scroll jump clamps huge positive float");
        scroll.Jump(1, -1e20f);
        Expect(isfinite(scroll.PositionY) && scroll.Transform.Y == INT32_MIN, "scroll jump clamps huge negative float");
    }

    void LayoutScroll_ReachingTarget_StopsRequestingFrames()
    {
        UI::LayoutNode row = { .Layout = { .Overflow = UI::Overflow::Auto } };
        UI::LayoutNode first = { .Layout = { .Width = UI::SizePhysical(100), .Height = UI::SizePhysical(20), .FlexShrink = 0 } };
        UI::LayoutNode second = first;
        SetRow(row, first, second);
        Arrange(row, 100, 20);

        const auto scratch = SArena_BeginScratch();
        row.Scroll.TargetX = 80.0f;
        const auto moving = UI::LayoutArrange(&row, scratch.Arena, 0.5f);
        Expect(moving.NeedsAnotherFrame && row.Scroll.PositionX == 40.0f, "smooth scrolling schedules the next step");
        const auto reduced = UI::LayoutArrange(&row, scratch.Arena, 1.0f);
        Expect(!reduced.NeedsAnotherFrame && row.Scroll.Transform.X == 80, "reduced motion settles in the current frame");
        row.Scroll.TargetX = 80.015f;
        const auto near = UI::LayoutArrange(&row, scratch.Arena, 0.5f);
        Expect(!near.NeedsAnotherFrame && row.Scroll.PositionX == row.Scroll.TargetX, "the last fractional step settles immediately");
        SArena_EndScratch(scratch);
    }

    void Animation_RoundedStep_SettlesOnlyWhenTimeAdvances()
    {
        f32 position = 400000.0f;
        const f32 target = 400000.03125f;
        Expect(UI::Animation::Approach(position, target, 0.0f) && position == 400000.0f, "zero delta preserves the pending step");
        Expect(!UI::Animation::Approach(position, target, 0.5f) && position == target, "a rounded-away step cannot keep requesting frames");
    }

    void Layout_CombinedWidthsExceedUint32_ShrinksChildrenToFit()
    {
        UI::LayoutNode root = { .Layout = { .Width = UI::SizePhysical(1000), .Height = UI::SizePhysical(100) } };
        UI::LayoutNode first = {
            .Layout = { .Width = UI::SizeFit(), .Height = UI::SizePhysical(20), .FlexShrink = 1, .Overflow = UI::Overflow::Hidden },
            .Measure = [](UI::LayoutNode*, UI::Constraints) { return Physical::Size{ 2147483648u, 20u }; },
        };
        UI::LayoutNode second = first;
        SetRow(root, first, second);

        const SArenaTemp scratch = SArena_BeginScratch();
        UI::Constraints constraints = { 1000, 1000, 100, 100, 1000, 100 };
        UI::LayoutMeasure(&root, constraints, scratch.Arena);
        SArena_EndScratch(scratch);
        Expect(first.Geometry.DesiredSize.Width == 500 && second.Geometry.DesiredSize.Width == 500,
            "flex shrink does not wrap u32 child-size totals");
    }

    void Flyout_OversizedWindow_ClampsDimensionsAndOffsets()
    {
        UI::Overlay::FlyoutParams params = {};
        params.AnchorRect = { 70000, 70000, 70100, 70030 };
        params.Anchor = UI::Overlay::Anchor::Bottom;
        params.MinWidth = UI::SizePhysical(100);
        const UI::Overlay::Placement below =
            UI::Overlay::ResolvePlacement(params, { 200, 150 }, { 80000, 80000 });
        Expect(below.MaxWidth.Value > UINT16_MAX && below.MaxHeight.Value <= 80000, "flyout sizes follow oversized windows without wrapping");
        Expect(below.PanelOffset.Left == 70000, "flyout left offset keeps the anchor edge");
        Expect((below.PanelOffset.Top == UI::InsetAuto || below.PanelOffset.Top >= 0)
                && (below.PanelOffset.Bottom == UI::InsetAuto || below.PanelOffset.Bottom >= 0),
            "flyout vertical offset does not wrap negative");

        params.Anchor = UI::Overlay::Anchor::Right;
        const UI::Overlay::Placement beside =
            UI::Overlay::ResolvePlacement(params, { 200, 150 }, { 80000, 80000 });
        Expect(beside.MaxHeight.Value > UINT16_MAX && beside.PanelOffset.Top >= 0 && beside.PanelOffset.Left >= 0,
            "beside-anchor flyouts keep size and offsets on oversized windows");
    }

    void Layout_SpaceBetweenWithGap_AlignsTrailingEdge()
    {
        UI::LayoutNode row = { .Layout = { .Gap = 12, .JustifyContent = UI::JustifyContent::SpaceBetween } };
        UI::LayoutNode a = { .Layout = { .Width = UI::SizePhysical(60), .Height = UI::SizePhysical(20) } };
        UI::LayoutNode b = { .Layout = { .Width = UI::SizePhysical(40), .Height = UI::SizePhysical(20) } };
        SetRow(row, a, b);
        Arrange(row, 200, 32);
        Expect(a.Geometry.BorderRect.Left == 0 && b.Geometry.BorderRect.Right == 200,
            "SpaceBetween with Gap aligns trailing child to the container right edge");
    }

    void Transform_FractionalTranslation_PreservesClippingAndRounding()
    {
        const Physical::Transform a = { 1.5f, -2.25f, 2.0f, 0.5f };
        const Physical::Transform b = { 0.75f, 3.5f, 1.5f, 2.0f };
        const Physical::Transform composed = a * b;
        Expect(a.HasTranslation() && !a.IsIdentity(), "fractional Physical::Transform reports translation");
        Expect(fabsf(composed.TranslateX - 3.0f) < 0.001f && fabsf(composed.TranslateY - (-0.5f)) < 0.001f,
            "Physical::Transform composition preserves fractional translations");
        Expect(fabsf(composed.ScaleX - 3.0f) < 0.001f && fabsf(composed.ScaleY - 1.0f) < 0.001f,
            "Physical::Transform composition multiplies scale");

        const Physical::Point pt = TransformPoint({ 10, 20 }, Physical::Transform{ 0.6f, -0.6f });
        Expect(pt.X == 11 && pt.Y == 19, "TransformPoint rounds fractional translations");

        const Physical::Rect r = TransformRect({ 10, 20, 30, 40 }, Physical::Transform{ 0.25f, -0.25f });
        Expect(r.Left == 10 && r.Top == 19 && r.Right == 31 && r.Bottom == 40,
            "TransformRect expands conservatively to cover fractional translations");

        UI::LayoutNode root = { .Layout = { .Overflow = UI::Overflow::Hidden } };
        UI::LayoutNode child = {
            .Hierarchy = { .Parent = &root },
            .Layout = { .Width = UI::SizePhysical(20), .Height = UI::SizePhysical(20) },
            .VisualTransform = { -19.5f, 0.25f, 1.0f, 1.0f },
        };
        root.Hierarchy = { .First = &child, .Last = &child };
        Arrange(root, 100, 100);
        Expect(fabsf(child.Geometry.CumulativeVisualTransform.TranslateX - (-19.5f)) < 0.001f
                   && fabsf(child.Geometry.CumulativeVisualTransform.TranslateY - 0.25f) < 0.001f,
            "LayoutArrange preserves fractional CumulativeVisualTransform");
        Expect(child.Internal.Visible, "child with 0.5px fractional overlap inside clip stays visible");
    }
}
