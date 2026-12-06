#pragma once

#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/renderer/types.h"

namespace Renderer::TextPolicy
{
    const SChar* ResolveFamily(const SChar* fontFamily);
    u16 ResolveSize(u16 fontSize);

    u16 SaturateDimension(f32 value);
    f32 ResolveOriginX(Rect32 rect, f32 drawWidth, u8 horizontal);
    f32 ResolveBaselineY(Rect32 rect, const FontMetrics& metrics, u8 vertical);
    f32 ResolveIconBaselineY(Rect32 rect, const FontMetrics& metrics, u8 vertical);

    enum class OverflowAction : u8
    {
        Draw,
        Trim,
        Skip
    };

    struct OverflowPlan
    {
        OverflowAction Action = OverflowAction::Draw;
        bool Clip = false;
        f32 TrimBudget = 0.0f;
    };

    OverflowPlan PlanOverflow(TextOverflow overflow, Rect32 rect, f32 runWidth, f32 lineHeight, f32 ellipsisAdvance);

    inline bool HasDecoration(u16 styleFlags)
    {
        return (styleFlags & (TextStyle_Underline | TextStyle_DoubleUnderline | TextStyle_Strikethrough)) != 0;
    }

    InlineMetrics ResolveTextBox(Size16 natural, const FontMetrics& contentFace, const FontMetrics& strutFace);
    InlineMetrics ResolveIconBox(Size16 natural, const FontMetrics& contentFace, const FontMetrics& strutFace);
}
