#include "loopui/pch.h"
#include "loopui/platform/renderer/text_policy.h"

#include "loopui/core/utils.h"
#include "loopui/platform/icons/icons.h"
#include "loopui/platform/renderer/draw_list.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/text/text.h"

namespace Renderer::TextPolicy
{
    namespace
    {
        // Unreachable in the frame loop, which pushes SetDefaultFont before drawing.
        constexpr u16 c_fallbackFontSize = 14;
    }

    const SChar* ResolveFamily(const SChar* fontFamily)
    {
        // Both the caller's family and the configured default go through
        // Typography::ResolveFamily so a role token resolves to a real face.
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
            // Optical, not metric, centring: a face's box is asymmetric (the space
            // above the cap height usually exceeds the descent), so centring the box
            // leaves text sitting visibly low.
            const f32 internalLeading = metrics.Ascent - metrics.CapHeight;
            const f32 baselineCorrection = (internalLeading - metrics.Descent) / 2.0f;
            return top + (rectHeight - metrics.LineHeight) / 2.0f + metrics.Ascent - baselineCorrection;
        }
        if (vertical == 2)
        {
            // Leading belongs below the last line, so bottom alignment puts the
            // descender on the edge and pushes the leading out of view.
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
            // A trimmed run can still land a fraction of the ellipsis advance past
            // the edge, so ellipsized text always clips.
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

    void DrawDecorationLine(f32 x, f32 y, f32 width, f32 thickness, Color color)
    {
        if (width <= 0.0f || thickness <= 0.0f) return;

        i32 left = (i32)floorf(x);
        i32 right = (i32)ceilf(x + width);
        i32 top = (i32)floorf(y);
        i32 bottom = (i32)ceilf(y + thickness);
        if (right <= left) return;
        // A sub-pixel thickness must still produce a visible row.
        if (bottom <= top) bottom = top + 1;

        FillRect({ left, top, right, bottom }, color);
    }

    void DrawDecorations(f32 originX, f32 baselineY, f32 drawWidth, Color color, const FontMetrics& metrics, u16 styleFlags)
    {
        if (!HasDecoration(styleFlags) || drawWidth <= 0.0f) return;

        if (styleFlags & TextStyle_DoubleUnderline)
        {
            const f32 thickness = metrics.UnderlineThickness;
            DrawDecorationLine(originX, baselineY + metrics.UnderlineOffset, drawWidth, thickness, color);
            DrawDecorationLine(originX, baselineY + metrics.UnderlineOffset + thickness * 2.0f, drawWidth, thickness, color);
        }
        else if (styleFlags & TextStyle_Underline)
        {
            DrawDecorationLine(originX, baselineY + metrics.UnderlineOffset, drawWidth, metrics.UnderlineThickness, color);
        }

        if (styleFlags & TextStyle_Strikethrough)
        {
            DrawDecorationLine(originX, baselineY + metrics.StrikethroughOffset, drawWidth, metrics.StrikethroughThickness, color);
        }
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

    FontMetrics StrutMetrics(u16 fontSize) { return MeasureFontMetrics(nullptr, fontSize, TextStyle_None); }

    namespace
    {
        struct ImageIconBox
        {
            FontMetrics Strut = {};
            Size16 Natural = {};
        };

        bool ResolveImageIcon(Icons::Icon icon, u16 fontSize, ImageIconBox* out)
        {
            if (!Image::IsValid(icon.Bitmap)) return false;

            const u16 em = ResolveSize(fontSize);
            out->Strut = StrutMetrics(em);

            Image::Info info = {};
            const bool measured = Image::GetInfo(icon.Bitmap, &info) && info.Width > 0 && info.Height > 0;
            const f32 aspect = measured ? (f32)info.Width / (f32)info.Height : 1.0f;

            out->Natural = { SaturateDimension((f32)em * aspect), em };
            return true;
        }
    }

    bool MeasureImageIcon(Icons::Icon icon, u16 fontSize, InlineMetrics* outMetrics)
    {
        ImageIconBox box = {};
        if (!outMetrics || !ResolveImageIcon(icon, fontSize, &box)) return false;

        *outMetrics = ResolveIconBox(box.Natural, box.Strut, box.Strut);
        return true;
    }

    bool DrawImageIcon(Icons::Icon icon, Rect32 rect, Color color, u16 fontSize, TextAlign align)
    {
        ImageIconBox box = {};
        if (!ResolveImageIcon(icon, fontSize, &box)) return false;
        if (color.A == 0) return true;

        u8 hAlign, vAlign;
        DecomposeTextAlign(align, hAlign, vAlign);

        const f32 width = (f32)box.Natural.Width;
        const f32 height = (f32)box.Natural.Height;
        const f32 lineTop = ResolveIconBaselineY(rect, box.Strut, vAlign) - box.Strut.Ascent;
        const f32 top = lineTop + (box.Strut.LineHeight - height) / 2.0f;
        const f32 left = ResolveOriginX(rect, width, hAlign);

        DrawImage(icon.Bitmap, { left, top, left + width, top + height }, Image::Sampling::Linear, Color(255, 255, 255, color.A));
        return true;
    }
}

namespace Renderer
{
    namespace
    {
        struct InlineFaces
        {
            FontMetrics Content;
            FontMetrics Strut;
            u16 Size;
        };

        InlineFaces ResolveInlineFaces(const SChar* fontFamily, u16 fontSize, u16 styleFlags)
        {
            InlineFaces faces = {};
            faces.Size = TextPolicy::ResolveSize(fontSize);
            faces.Content = MeasureFontMetrics(fontFamily, faces.Size, styleFlags);

            const bool isStrutFace = (fontFamily == nullptr || fontFamily[0] == u'\0') && styleFlags == TextStyle_None;
            faces.Strut = isStrutFace ? faces.Content : TextPolicy::StrutMetrics(faces.Size);
            return faces;
        }

        InlineMetrics InlineTextBox(Size16 natural, const InlineFaces& faces)
        {
            return TextPolicy::ResolveTextBox(natural, faces.Content, faces.Strut);
        }
    }

    InlineMetrics MeasureInlineText(SString string, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        const InlineFaces faces = ResolveInlineFaces(fontFamily, fontSize, styleFlags);
        const Size16 natural = string.Data ? MeasureString(string.Data->Base, string.Data->Length, fontFamily, faces.Size, styleFlags) : Size16{};
        return InlineTextBox(natural, faces);
    }

    u16 MeasureInlineLineHeight(const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        return MeasureInlineFaceMetrics(fontFamily, fontSize, styleFlags).LineBox.Height;
    }

    InlineMetrics MeasureInlineFaceMetrics(const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        const InlineFaces faces = ResolveInlineFaces(fontFamily, fontSize, styleFlags);
        return InlineTextBox({ 0, TextPolicy::SaturateDimension(faces.Content.LineHeight) }, faces);
    }
}
