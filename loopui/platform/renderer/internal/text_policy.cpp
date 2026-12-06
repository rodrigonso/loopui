#include "loopui/pch.h"
#include "loopui/platform/renderer/internal/text_policy.h"

#include "loopui/core/utils.h"
#include "loopui/platform/renderer/internal/draw_list.h"
#include "loopui/platform/text/text.h"

namespace Renderer::TextPolicy
{
    namespace
    {
        constexpr u16 c_fallbackFontSize = 14;
    }

    const SChar* ResolveFamily(const SChar* fontFamily)
    {
        if (fontFamily && fontFamily[0] != u'\0') return ::Text::Typography::ResolveFamily(fontFamily);

        const SChar* configured = g_frameState->DefaultFontFamily;
        if (configured[0] != u'\0') return ::Text::Typography::ResolveFamily(configured);
        return ::Text::Typography::FamilyName(::Text::Typography::FontRole::UI);
    }

    u16 ResolveSize(u16 fontSize)
    {
        if (fontSize > 0) return fontSize;
        u16 configured = g_frameState->DefaultFontSize;
        return configured > 0 ? configured : c_fallbackFontSize;
    }

    u16 SaturateDimension(f32 value)
    {
        if (value <= 0.0f) return 0;
        return (u16)min(65535u, (u32)ceilf(value));
    }

    f32 ResolveOriginX(Rect32 rect, f32 drawWidth, u8 horizontal)
    {
        const f32 rectWidth = (f32)(rect.Right - rect.Left);
        if (horizontal == 1) return (f32)rect.Left + (rectWidth - drawWidth) / 2.0f;
        if (horizontal == 2) return (f32)rect.Left + rectWidth - drawWidth;
        return (f32)rect.Left;
    }

    f32 ResolveBaselineY(Rect32 rect, const FontMetrics& metrics, u8 vertical)
    {
        const f32 top = (f32)rect.Top;
        const f32 rectHeight = (f32)(rect.Bottom - rect.Top);

        if (vertical == 1)
        {
            const f32 internalLeading = metrics.Ascent - metrics.CapHeight;
            const f32 baselineCorrection = (internalLeading - metrics.Descent) / 2.0f;
            return top + (rectHeight - metrics.LineHeight) / 2.0f + metrics.Ascent - baselineCorrection;
        }
        if (vertical == 2)
        {
            return top + rectHeight - metrics.Descent - metrics.Leading;
        }
        return top + metrics.Ascent;
    }

    f32 ResolveIconBaselineY(Rect32 rect, const FontMetrics& metrics, u8 vertical)
    {
        if (vertical == 1)
        {
            return (f32)rect.Top + ((f32)(rect.Bottom - rect.Top) - metrics.LineHeight) / 2.0f + metrics.Ascent;
        }
        return ResolveBaselineY(rect, metrics, vertical);
    }

    OverflowPlan PlanOverflow(TextOverflow overflow, Rect32 rect, f32 runWidth, f32 lineHeight, f32 ellipsisAdvance)
    {
        const f32 rectWidth = (f32)(rect.Right - rect.Left);
        const f32 rectHeight = (f32)(rect.Bottom - rect.Top);

        OverflowPlan plan = {};
        if (overflow == TextOverflow::Ellipsis)
        {
            plan.Clip = true;
            if (rectWidth <= 0.0f)
            {
                plan.Action = OverflowAction::Skip;
                return plan;
            }
            if (runWidth > rectWidth)
            {
                plan.TrimBudget = rectWidth - ellipsisAdvance;
                if (plan.TrimBudget < 0.0f) plan.Action = OverflowAction::Skip;
                else plan.Action = OverflowAction::Trim;
            }
            return plan;
        }

        plan.Clip = (overflow == TextOverflow::Hidden) && (runWidth > rectWidth || lineHeight > rectHeight);
        return plan;
    }

    namespace
    {
        InlineMetrics ResolveInlineBox(Size16 natural, const FontMetrics& contentFace, u16 lineHeight, bool isIcon)
        {
            InlineMetrics result = {};
            result.Natural = natural;
            result.LineBox = { natural.Width, lineHeight };

            const Rect32 box = { 0, 0, (i32)result.LineBox.Width, (i32)result.LineBox.Height };
            const f32 baseline = isIcon ? ResolveIconBaselineY(box, contentFace, 1) : ResolveBaselineY(box, contentFace, 1);
            result.Baseline = SaturateDimension(baseline);
            return result;
        }
    }

    InlineMetrics ResolveTextBox(Size16 natural, const FontMetrics& contentFace, const FontMetrics& strutFace)
    {
        return ResolveInlineBox(natural, contentFace, max(natural.Height, SaturateDimension(strutFace.LineHeight)), false);
    }

    InlineMetrics ResolveIconBox(Size16 natural, const FontMetrics& contentFace, const FontMetrics& strutFace)
    {
        return ResolveInlineBox(natural, contentFace, SaturateDimension(strutFace.LineHeight), true);
    }
}
