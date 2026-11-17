#pragma once

#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/renderer/types.h"

namespace Icons
{
    struct Icon;
}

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
        f32 TrimBudget = 0.0f; // width left for content once the ellipsis is reserved
    };

    OverflowPlan PlanOverflow(TextOverflow overflow, Rect32 rect, f32 runWidth, f32 lineHeight, f32 ellipsisAdvance);

    void DrawDecorationLine(f32 x, f32 y, f32 width, f32 thickness, Color color);
    void DrawDecorations(f32 originX, f32 baselineY, f32 drawWidth, Color color, const FontMetrics& metrics, u16 styleFlags);

    inline bool HasDecoration(u16 styleFlags)
    {
        return (styleFlags & (TextStyle_Underline | TextStyle_DoubleUnderline | TextStyle_Strikethrough)) != 0;
    }

    InlineMetrics ResolveTextBox(Size16 natural, const FontMetrics& contentFace, const FontMetrics& strutFace);
    InlineMetrics ResolveIconBox(Size16 natural, const FontMetrics& contentFace, const FontMetrics& strutFace);
    FontMetrics StrutMetrics(u16 fontSize);

    bool DrawImageIcon(Icons::Icon icon, Rect32 rect, Color color, u16 fontSize, TextAlign align);
    bool MeasureImageIcon(Icons::Icon icon, u16 fontSize, InlineMetrics* outMetrics);
}
