#include "loopui/pch.h"
#include "loopui/core/perf_internal.h"
#include "loopui/ui/components/primitives/text_internal.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/platform/input/input.h"
namespace UI
{
    namespace
    {
        constexpr f32 c_minWrapWidth = 0.001f;

        bool UsesLineLayout(const TextResult::Data* data) { return data->Wrapping == TextWrap::Wrap || data->HasHardBreak || data->Selectable; }

        void ApplyLineHeightOverride(Renderer::InlineMetrics* metrics, const Renderer::FontSpec& font, UI::LineHeight lineHeight)
        {
            if (!metrics || !lineHeight.IsSet() || metrics->LineBox.Height == 0) return;
            const i32 natural = (i32)metrics->LineBox.Height;
            const i32 target = max(1, (i32)ceilf(lineHeight.Resolve((f32)natural, (f32)font.Size)));
            const i32 delta = target - natural;
            metrics->LineBox.Height = (u16)min(target, (i32)UINT16_MAX);
            metrics->Natural.Height = metrics->LineBox.Height;
            metrics->Baseline = (u16)max(0, min((i32)metrics->Baseline + delta / 2, (i32)metrics->LineBox.Height));
        }

        bool ContainsNewline(SString string)
        {
            if (!string.Data) return false;
            const SChar* base = string.Data->Base;
            for (u32 i = 0; i < string.Data->Length; i++)
            {
                if (base[i] == u'\n') return true;
            }
            return false;
        }

        const Renderer::InlineMetrics& FaceMetrics(TextResult::Data* data, bool shapeLabel = true)
        {
            if (data->MetricsResolved) return data->Metrics;
            data->MetricsResolved = true;

            if (shapeLabel && !data->HasHardBreak && !data->IsRetained && !data->Selectable && data->String.Data && data->String.Data->Length)
            {
                u32 epoch = 0;
                TextCore::LabelMetrics label = {};
                TextCore::Run* run = TextCore::AcquireLabelRun(
                    { data->String.Data->Base, data->String.Data->Length, data->Font, nullptr, 0 },
                    &epoch, &label);
                if (run)
                {
                    data->Metrics = label.Face;
                    if (data->LineHeight.IsSet()) ApplyLineHeightOverride(&data->Metrics, data->Font, data->LineHeight);
                    data->LabelRun = run;
                    data->LabelEpoch = epoch;
                    data->HasBreakOpportunity = label.HasBreakOpportunity;
                    data->HasTrailingSpace = label.HasTrailingSpace;
                    return data->Metrics;
                }
            }

            data->Metrics = Renderer::MeasureInlineFaceMetrics(data->Font);
            if (data->LineHeight.IsSet()) ApplyLineHeightOverride(&data->Metrics, data->Font, data->LineHeight);
            return data->Metrics;
        }

        struct ResolvedTextProps
        {
            Renderer::FontSpec Font = {};
            Color TextColor = {};
            Color DecorationColor = {};
            f32 DecorationThickness = 0.0f;
            UI::LineHeight LineHeight = {};
            u16 MaxLines = 0;
            u8 Decorations = Renderer::TextDecoration_None;
            Renderer::TextAlign Align = Renderer::TextAlign::MiddleLeft;
            Renderer::TextOverflow Overflow = Renderer::TextOverflow::Hidden;
            TextWrap Wrapping = TextWrap::Wrap;
            bool HasDecorationColor = false;
        };

        ResolvedTextProps ResolveTextPropsFrom(const ElementText& src, const ElementText& local)
        {
            const u16 fontSize = src.FontSize.Set ? src.FontSize.Value : Theme::FontSize();
            Renderer::FontSpec font = src.ToFontSpec(fontSize);
            if (font.Family) font.Family = TextCore::InternFontFamily(font.Family);
            return {
                .Font = font,
                .TextColor = src.FontColor.Set ? src.FontColor.Value : Theme::GetColor(Theme::ColorToken::Text),
                .DecorationColor = local.DecorationColor,
                .DecorationThickness = local.ResolvedDecorationThickness(),
                .LineHeight = src.ResolvedLineHeight(),
                .MaxLines = (local.ExtMask & ElementText::Ext_MaxLines) ? (u16)min(local.MaxLines, (u32)UINT16_MAX) : (u16)0,
                .Decorations = (local.ExtMask & ElementText::Ext_Decorations)
                                   ? Renderer::Text::SanitizeDecorations(local.Decorations)
                                   : (u8)Renderer::TextDecoration_None,
                .Align = src.Alignment.Or(Renderer::TextAlign::MiddleLeft),
                .Overflow = src.Overflow.Or(Renderer::TextOverflow::Hidden),
                .Wrapping = src.Wrapping.Or(TextWrap::Wrap),
                .HasDecorationColor = local.HasDecorationColor(),
            };
        }

        ResolvedTextProps ResolveTextProps(const ElementText& text, const InheritedStyle* inherited)
        {
            if (inherited && inherited->HasText)
            {
                const ElementText merged = text.WithDefaults(inherited->Text);
                return ResolveTextPropsFrom(merged, text);
            }
            return ResolveTextPropsFrom(text, text);
        }

        void ApplyTextProps(TextResult::Data* data, const ResolvedTextProps& props)
        {
            data->TextColor = props.TextColor;
            data->Font = props.Font;
            data->Decorations = props.Decorations;
            data->DecorationColor = props.DecorationColor;
            data->HasDecorationColor = props.HasDecorationColor;
            data->DecorationThickness = props.DecorationThickness;
            data->Align = props.Align;
            data->Overflow = props.Overflow;
            data->Wrapping = props.Wrapping;
            data->MaxLines = props.MaxLines;
            data->LineHeight = props.LineHeight;
        }

        void InitData(TextResult::Data* data, SString frameString, const ElementText& text, const InheritedStyle* inherited)
        {
            *data = {};
            data->String = frameString;
            ApplyTextProps(data, ResolveTextProps(text, inherited));
            data->HasHardBreak = ContainsNewline(frameString);
        }

        S_FORCEINLINE void FinishReusedLabel(TextResult::Data* slot, const ResolvedTextProps& props, const TextCore::LabelMetrics& label)
        {
            if (slot->Overflow != props.Overflow) slot->Prepared = nullptr;
            slot->String = {};
            slot->TextColor = props.TextColor;
            slot->Decorations = props.Decorations;
            slot->DecorationColor = props.DecorationColor;
            slot->HasDecorationColor = props.HasDecorationColor;
            slot->DecorationThickness = props.DecorationThickness;
            slot->Align = props.Align;
            slot->Overflow = props.Overflow;
            slot->Wrapping = props.Wrapping;
            slot->MaxLines = props.MaxLines;
            slot->LineHeight = props.LineHeight;
            slot->Metrics = label.Face;
            if (props.LineHeight.IsSet()) ApplyLineHeightOverride(&slot->Metrics, slot->Font, props.LineHeight);
            slot->MetricsResolved = true;
            slot->HasHardBreak = false;
            slot->HasBreakOpportunity = label.HasBreakOpportunity;
            slot->HasTrailingSpace = label.HasTrailingSpace;
            slot->Truncated = false;
        }

        inline bool SameCStr(const SChar* a, const SChar* b)
        {
            if (a == b) return true;
            if (!a || !b) return false;
            while (*a == *b)
            {
                if (*a == 0) return true;
                a++;
                b++;
            }
            return false;
        }

        inline bool IsSimpleTextStyle(const ElementText& text, const InheritedStyle* inherited)
        {
            return (!inherited || !inherited->HasText) && text.FontFeaturesMask == 0
                   && (text.ExtMask & ~ElementText::Ext_FontStyle) == 0;
        }

        inline bool MatchesSimpleFont(const Renderer::FontSpec& font, const ElementText& text)
        {
            const u16 fontSize = text.FontSize.Set ? text.FontSize.Value : Theme::FontSize();
            const u8 style = (text.ExtMask & ElementText::Ext_FontStyle) && (text.FontStyle & Renderer::FontStyle_Italic)
                                 ? (u8)Renderer::FontStyle_Italic
                                 : (u8)Renderer::FontStyle_None;
            const Renderer::FontWeight weight =
                text.FontWeight != Renderer::FontWeight::Default
                    ? Renderer::SanitizeFontWeight(text.FontWeight)
                    : (((text.ExtMask & ElementText::Ext_FontStyle) && (text.FontStyle & Renderer::FontStyle_Bold))
                              ? Renderer::FontWeight::Bold
                              : Renderer::FontWeight::Default);
            if (font.Size != fontSize || font.Weight != weight || font.Style != style || font.Features != 0
                || font.TabSpaces != 0 || font.LetterSpacing != 0.0f)
            {
                return false;
            }

            const SChar* reqFamily = text.FontFamily;
            if (!reqFamily || reqFamily[0] == u'\0') return font.Family == nullptr;
            return SameCStr(font.Family, reqFamily);
        }

        inline ResolvedTextProps ResolveSimpleTextProps(const ElementText& text, const Renderer::FontSpec& font)
        {
            return {
                .Font = font,
                .TextColor = text.FontColor.Set ? text.FontColor.Value : Theme::GetColor(Theme::ColorToken::Text),
                .Align = text.Alignment.Or(Renderer::TextAlign::MiddleLeft),
                .Overflow = text.Overflow.Or(Renderer::TextOverflow::Hidden),
                .Wrapping = text.Wrapping.Or(TextWrap::Wrap),
            };
        }

        bool TryReuseLabelData(TextResult::Data* slot, SString string, const ElementText& text, const InheritedStyle* inherited)
        {
            TextCore::Run* run = slot->GetLabelRun();
            if (!run || slot->Selectable || slot->BlockLayout) return false;

            const u32 textLen = string.Data ? string.Data->Length : 0;
            const SChar* textBase = textLen ? string.Data->Base : nullptr;

            if (IsSimpleTextStyle(text, inherited))
            {
                if (!MatchesSimpleFont(slot->Font, text)) return false;

                TextCore::LabelMetrics label = {};
                if (!TextCore::TryReuseLabelRun(run, slot->LabelEpoch, textBase, textLen, &label)) return false;

                FinishReusedLabel(slot, ResolveSimpleTextProps(text, slot->Font), label);
                return true;
            }

            const ResolvedTextProps props = ResolveTextProps(text, inherited);
            if (slot->Font != props.Font) return false;

            TextCore::LabelMetrics label = {};
            if (!TextCore::TryReuseLabelRun(run, slot->LabelEpoch, textBase, textLen, &label)) return false;

            FinishReusedLabel(slot, props, label);
            return true;
        }

        const TextCore::Layout* ResolveLines(TextResult::Data* data, f32 wrapWidth, const TextCore::FlattenedSpans& spans = {})
        {
            if (TextCore::State* retained = data->GetRetainedLines())
            {
                const f32 lineHeightOverride = data->LineHeight.IsSet() ? (f32)FaceMetrics(data, false).LineBox.Height : 0.0f;
                return TextCore::ResolveLayout(retained, GetArena(), wrapWidth, data->Font, spans.Styles, spans.StyleCount,
                    lineHeightOverride);
            }
            if (data->BlockLayout && TextCore::TryReuseLayoutWidth(data->BlockLayout, data->BlockEpoch, wrapWidth))
            {
                return TextCore::LayoutOf(data->BlockLayout);
            }
            const SChar* base = nullptr;
            u32 len = 0;
            Internal::TextSliceOf(data, &base, &len);
            TextCore::LayoutRequest request = {};
            request.Text = base;
            request.Length = len;
            request.Font = data->Font;
            request.WrapWidth = wrapWidth;
            request.Spans = spans.Styles;
            request.SpanCount = spans.StyleCount;
            data->BlockLayout = TextCore::AcquireLayout(request, GetArena(), &data->BlockEpoch);
            return TextCore::LayoutOf(data->BlockLayout);
        }

        f32 WrapWidthFor(const TextResult::Data* data, Constraints constraints)
        {
            if (data->Wrapping == TextWrap::NoWrap || constraints.MaxWidth == SizeUnbounded) return 0.0f;
            return max((f32)constraints.MaxWidth, c_minWrapWidth);
        }

        bool FitsSingleLine(const TextResult::Data* data, const Renderer::InlineMetrics& metrics, u32 maxWidth, bool minContent)
        {
            if (data->HasHardBreak || data->BlockLayout || data->IsRetained || data->Selectable) return false;
            if (data->LabelRun && (data->HasTrailingSpace || (minContent && data->HasBreakOpportunity))) return false;
            return maxWidth == SizeUnbounded || metrics.Natural.Width <= maxWidth;
        }

        u32 LineHeightOf(TextResult::Data* data, const TextCore::Layout* layout, const TextCore::FlattenedSpans& spans)
        {
            const u32 face = FaceMetrics(data, false).LineBox.Height;
            if (data->LineHeight.IsSet()) return face;
            return spans.StyleCount && layout ? max(face, (u32)ceilf(layout->LineHeight)) : face;
        }

        void DrawPreparedLabel(TextResult::Data* data, const Rect32& rect, Renderer::TextOverflow overflow)
        {
            TextCore::Run* run = data->GetLabelRun();
            if (!run || data->Selectable) return;
            if (!data->Prepared) data->Prepared = TextCore::PrepareLabelWhole(run, overflow);
            Rect32 drawRect = rect;
            Renderer::TextAlign drawAlign = data->Align;
            bool clipOuter = false;
            if (data->LineHeight.IsSet())
            {
                const i32 lineHeight = (i32)FaceMetrics(data).LineBox.Height;
                const i32 slack = (rect.Bottom - rect.Top) - lineHeight;
                switch (BaselineAnchorOf(data->Align))
                {
                case BaselineAnchor::Top: drawRect.Bottom = drawRect.Top + lineHeight; break;
                case BaselineAnchor::Center:
                    drawRect.Top += slack / 2;
                    drawRect.Bottom = drawRect.Top + lineHeight;
                    break;
                case BaselineAnchor::Bottom:
                    drawRect.Top += slack;
                    drawRect.Bottom = drawRect.Top + lineHeight;
                    break;
                }
                switch (data->Align)
                {
                case Renderer::TextAlign::TopCenter:
                case Renderer::TextAlign::BottomCenter: drawAlign = Renderer::TextAlign::Center; break;
                case Renderer::TextAlign::TopRight:
                case Renderer::TextAlign::BottomRight: drawAlign = Renderer::TextAlign::MiddleRight; break;
                case Renderer::TextAlign::TopLeft:
                case Renderer::TextAlign::BottomLeft: drawAlign = Renderer::TextAlign::MiddleLeft; break;
                default: break;
                }
                clipOuter = overflow != Renderer::TextOverflow::Visible
                    && (drawRect.Top < rect.Top || drawRect.Bottom > rect.Bottom);
            }
            if (clipOuter) Renderer::PushClipRect(rect);
            TextCore::Draw(data->Prepared, drawRect, data->TextColor, drawAlign, overflow, data->Decorations, data->DecorationColorOpt(),
                data->DecorationThickness);
            if (clipOuter) Renderer::PopClipRect();
        }

        void RenderText(Element* element)
        {
            DefaultRenderBackground(element);
            auto* d = &element->DataAs<TextResult>();
            const Rect32& content = element->Geometry.ContentRect;
            if (!UsesLineLayout(d)) return Internal::DrawLabel(d, content);

            const Renderer::InlineMetrics& face = FaceMetrics(d);
            if (face.LineBox.Height == 0) return;

            if (FitsSingleLine(d, face, (u32)max(0, content.Right - content.Left), false))
            {
                d->Truncated = d->Overflow != Renderer::TextOverflow::Visible && (i32)face.LineBox.Height > max(0, content.Bottom - content.Top);
                DrawPreparedLabel(d, content, d->Overflow);
                return;
            }
            TextCore::PaintLayers layers = {};
            if (d->Selectable && d->Selection.Cursor != d->Selection.Mark)
            {
                layers.SelectionStart = min(d->Selection.Cursor, d->Selection.Mark);
                layers.SelectionEnd = max(d->Selection.Cursor, d->Selection.Mark);
                layers.SelectionColor = Theme::GetColor(Theme::ColorToken::Selection);
                layers.MarkSelectionNewline = true;
            }
            Internal::DrawTextBlock(d, {}, content, Internal::VisibleClipRect(element), layers);
        }

        Size32 MeasureText(LayoutNode* node, Constraints constraints)
        {
            auto* data = &AsElement(node)->DataAs<TextResult>();
            if (!UsesLineLayout(data)) return Internal::MeasureLabel(node, data, constraints);

            const Renderer::InlineMetrics& metrics = FaceMetrics(data);
            if (FitsSingleLine(data, metrics, constraints.MaxWidth, constraints.MinContent))
            {
                SetContentMaxSize(node, { metrics.Natural.Width, metrics.LineBox.Height });
                SetContentBaseline(node, metrics.Baseline, metrics.LineBox.Height, BaselineAnchorOf(data->Align));
                if (constraints.MinContent) return { (u32)metrics.Natural.Width, (u32)metrics.LineBox.Height };
                return { min((u32)metrics.Natural.Width, constraints.MaxWidth), min((u32)metrics.LineBox.Height, constraints.MaxHeight) };
            }
            return Internal::MeasureTextBlock(node, data, {}, constraints);
        }
    }

    void Internal::TextSliceOf(const TextResult::Data* data, const SChar** outText, u32* outLength)
    {
        *outText = nullptr;
        *outLength = 0;
        if (!data) return;
        if (TextCore::State* retained = data->GetRetainedLines())
        {
            const SString text = TextCore::PeekText(retained);
            if (text.Data)
            {
                *outText = text.Data->Base;
                *outLength = text.Data->Length;
            }
            return;
        }
        if (data->String.Data)
        {
            *outText = data->String.Data->Base;
            *outLength = data->String.Data->Length;
            return;
        }
        if (data->BlockLayout)
        {
            if (const TextCore::Layout* layout = TextCore::LayoutOf(data->BlockLayout))
            {
                *outText = layout->Text;
                *outLength = layout->TextLength;
                return;
            }
        }
        if (TextCore::Run* run = data->GetLabelRun())
        {
            *outText = TextCore::RunText(*run);
            *outLength = TextCore::RunLength(*run);
        }
    }

    Rect32 Internal::VisibleClipRect(const Element* element)
    {
        const Rect32& content = element->Geometry.ContentRect;
        const Transform32& visual = element->Geometry.CumulativeVisualTransform;
        if (visual.HasScale()) return content;
        if (visual.HasTranslation())
        {
            return TransformRect(element->Geometry.ClipRect, Transform32{ -visual.TranslateX, -visual.TranslateY });
        }
        return element->Geometry.ClipRect;
    }

    void Internal::InitText(TextResult::Data* data, SString frameString, const ElementOptionsData& options, const InheritedStyle* inherited)
    {
        InitData(data, frameString, options.Text, inherited);
    }

    void Internal::InitRetainedText(TextResult::Data* data, TextCore::State* retained, const ElementOptionsData& options,
        const InheritedStyle* inherited)
    {
        const Renderer::InlineMetrics prevMetrics = data->Metrics;
        const bool prevMetricsResolved = data->MetricsResolved;
        const Renderer::FontSpec prevFont = data->Font;
        const UI::LineHeight prevLineHeight = data->LineHeight;
        InitData(data, {}, options.Text, inherited);
        data->RetainedLines = retained;
        data->IsRetained = retained != nullptr;
        TextCore::MarkFrameUsed(retained);
        data->HasHardBreak = true;
        if (prevMetricsResolved && prevFont == data->Font && prevLineHeight == data->LineHeight && TextCore::GetLayout(retained))
        {
            data->Metrics = prevMetrics;
            data->MetricsResolved = true;
        }
    }

    bool Internal::TryReuseTextBlockInPlace(TextResult::Data* slot, SString string, const ElementOptionsData& options,
        const InheritedStyle* inherited, const TextCore::FlattenedSpans& spans)
    {
        if (!slot->BlockLayout) return false;
        const bool simple = IsSimpleTextStyle(options.Text, inherited) && MatchesSimpleFont(slot->Font, options.Text);
        const ResolvedTextProps props = simple ? ResolveSimpleTextProps(options.Text, slot->Font)
                                               : ResolveTextProps(options.Text, inherited);
        const u32 textLen = string.Data ? string.Data->Length : 0;
        const SChar* textBase = textLen ? string.Data->Base : nullptr;

        TextCore::LayoutRequest req = {};
        req.Text = textBase;
        req.Length = textLen;
        req.Font = props.Font;
        req.Spans = spans.Styles;
        req.SpanCount = spans.StyleCount;
        if (!TextCore::TryReuseLayoutContent(slot->BlockLayout, slot->BlockEpoch, req)) return false;

        const TextCore::Layout* layout = TextCore::LayoutOf(slot->BlockLayout);
        const bool hasHardBreak = layout && layout->ParagraphCount > 1;
        if (spans.StyleCount == 0 && props.Wrapping == TextWrap::NoWrap && !hasHardBreak && !slot->Selectable) return false;

        const bool sameFace = slot->MetricsResolved && (simple || slot->Font == props.Font) && slot->LineHeight == props.LineHeight;
        slot->String = {};
        ApplyTextProps(slot, props);
        slot->LabelRun = nullptr;
        slot->IsRetained = false;
        if (!slot->Selectable) slot->Prepared = nullptr;
        slot->LabelEpoch = 0;
        slot->MetricsResolved = sameFace;
        slot->HasHardBreak = hasHardBreak;
        slot->HasBreakOpportunity = false;
        slot->HasTrailingSpace = false;
        slot->Truncated = false;
        return true;
    }

    namespace
    {
        u32 EffectiveMaxLinesOf(const TextResult::Data* data, const Rect32& content, u32 lineHeight)
        {
            u32 maxLines = data->MaxLines;
            if (data->Wrapping == TextWrap::Wrap && data->Overflow == Renderer::TextOverflow::Ellipsis && lineHeight > 0)
            {
                const u32 fitting = (u32)max(0, content.Bottom - content.Top) / lineHeight;
                if (fitting > 0 && (maxLines == 0 || fitting < maxLines)) maxLines = fitting;
            }
            return maxLines;
        }
    }

    TextCore::Block Internal::PlaceTextBlock(TextResult::Data* data, const TextCore::FlattenedSpans& spans, const Rect32& content,
        const Rect32* viewport)
    {
        const i32 contentWidth = max(0, content.Right - content.Left);
        const f32 wrapWidth = data->Wrapping == TextWrap::Wrap ? max((f32)contentWidth, c_minWrapWidth) : 0.0f;
        const TextCore::Layout* layout = ResolveLines(data, wrapWidth, spans);
        if (!layout) return {};
        const u32 lineHeight = LineHeightOf(data, layout, spans);
        const u32 maxLines = EffectiveMaxLinesOf(data, content, lineHeight);
        TextCore::Block block = TextCore::PlaceBlock(layout, content, (f32)lineHeight, data->Align, viewport, maxLines);
        block.Overflow = data->Overflow;
        if (block.LineCount < layout->LineCount && data->Overflow == Renderer::TextOverflow::Ellipsis && block.LineCount > 0)
            block.EllipsizedLine = block.LineCount - 1;
        return block;
    }

    Size32 Internal::MeasureTextBlock(LayoutNode* node, TextResult::Data* data, const TextCore::FlattenedSpans& spans,
        Constraints constraints)
    {
        const Renderer::InlineMetrics& metrics = FaceMetrics(data, false);
        const TextCore::Layout* layout = ResolveLines(data, WrapWidthFor(data, constraints), spans);
        const u32 lineHeight = LineHeightOf(data, layout, spans);
        const u32 baseline = (u32)max(0, (i32)metrics.Baseline + ((i32)lineHeight - (i32)metrics.LineBox.Height) / 2);
        return TextCore::MeasureBlock(node, layout, lineHeight, baseline, data->Align, constraints, data->MaxLines);
    }

    u32 Internal::DrawTextBlock(TextResult::Data* data, const TextCore::FlattenedSpans& spans, const Rect32& content,
        const Rect32& viewport, const TextCore::PaintLayers& layers)
    {
        const bool clip = data->Overflow != Renderer::TextOverflow::Visible;
        const Rect32 activeViewport = clip ? RectIntersection(content, viewport) : viewport;
        const TextCore::Block block = PlaceTextBlock(data, spans, content, &activeViewport);
        const TextCore::Layout* layout = block.Layout;
        if (!layout || layout->LineCount == 0 || block.LineHeight <= 0.0f) return 0;

        const bool clampedLines = block.LineCount < layout->LineCount;
        data->Truncated = clampedLines
            || (clip
                && ((i32)((f32)layout->LineCount * block.LineHeight) > max(0, content.Bottom - content.Top)
                    || TextCore::VisibleContentWidth(layout, block.LineCount) > (f32)max(0, content.Right - content.Left) + 0.01f));

        u32 firstLine = 0;
        u32 lastLine = block.LineCount;
        TextCore::VisibleLines(block, &firstLine, &lastLine);
        if (firstLine >= lastLine) return block.LineCount;

        if (clip) Renderer::PushClipRect(content);
        const SArenaTemp scratch = SArena_BeginScratch();
        TextCore::PreparedLines prepared = {};
        TextCore::PrepareLines(layout, firstLine, lastLine, &prepared, scratch.Arena, block.Overflow, block.EllipsizedLine);
        TextCore::PaintLayers effectiveLayers = layers;
        if (!effectiveLayers.DecorationColor) effectiveLayers.DecorationColor = data->DecorationColorOpt();
        if (effectiveLayers.DecorationThickness <= 0.0f) effectiveLayers.DecorationThickness = data->DecorationThickness;
        TextCore::DrawLines(block, prepared, data->TextColor, block.Overflow, effectiveLayers, data->Decorations);
        TextCore::ReleasePreparedLines(&prepared);
        SArena_EndScratch(scratch);
        if (clip) Renderer::PopClipRect();
        return block.LineCount;
    }

    bool Internal::PrepareLabel(TextResult::Data* data, SString string, const ElementText& text)
    {
        if (!TryReuseLabelData(data, string, text, nullptr)) InitData(data, string, text, nullptr);
        return !UsesLineLayout(data);
    }

    Size32 Internal::MeasureLabel(LayoutNode* node, TextResult::Data* data, Constraints constraints)
    {
        const Renderer::InlineMetrics& metrics = FaceMetrics(data);
        SetContentMaxSize(node, Size32{ metrics.Natural.Width, metrics.Natural.Height });
        return InlineLayoutSize(node, metrics, constraints, BaselineAnchorOf(data->Align));
    }

    void Internal::DrawLabel(TextResult::Data* data, const Rect32& rect)
    {
        const Renderer::InlineMetrics& metrics = FaceMetrics(data);
        data->Truncated = data->Overflow != Renderer::TextOverflow::Visible && (i32)metrics.Natural.Width > max(0, rect.Right - rect.Left);
        DrawPreparedLabel(data, rect, data->Overflow);
    }

    Json::Value TextResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 14);
        const SChar* textBase = nullptr;
        u32 textLen = 0;
        Internal::TextSliceOf(&data, &textBase, &textLen);
        const Json::Value textVal = textBase ? Json::MakeString(arena, textBase) : Json::MakeString(arena, S(""));
        Json::ObjectSet(arena, &value, S("text"), textVal);
        Json::ObjectSet(arena, &value, S("fontFamily"), data.Font.Family ? Json::MakeString(arena, data.Font.Family) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("fontSize"), Json::MakeNumber(data.Font.Size));
        Json::ObjectSet(arena, &value, S("fontWeight"), Json::MakeNumber(data.Font.ResolvedWeight()));
        Json::ObjectSet(arena, &value, S("color"), CaptureColor(arena, data.TextColor));
        Json::Value style = Json::MakeArray(arena, 7);
        if (data.Font.IsBold()) Json::ArrayPush(arena, &style, Json::MakeString(arena, S("bold")));
        if (data.Font.IsItalic()) Json::ArrayPush(arena, &style, Json::MakeString(arena, S("italic")));
        if (data.Decorations & Renderer::TextDecoration_Underline) Json::ArrayPush(arena, &style, Json::MakeString(arena, S("underline")));
        if (data.Decorations & Renderer::TextDecoration_DoubleUnderline) Json::ArrayPush(arena, &style, Json::MakeString(arena, S("doubleUnderline")));
        if (data.Decorations & Renderer::TextDecoration_WavyUnderline) Json::ArrayPush(arena, &style, Json::MakeString(arena, S("wavyUnderline")));
        if (data.Decorations & Renderer::TextDecoration_DashedUnderline) Json::ArrayPush(arena, &style, Json::MakeString(arena, S("dashedUnderline")));
        if (data.Decorations & Renderer::TextDecoration_Strikethrough) Json::ArrayPush(arena, &style, Json::MakeString(arena, S("strikethrough")));
        Json::ObjectSet(arena, &value, S("style"), style);
        constexpr const SChar* alignments[] = { S("middleLeft"), S("topLeft"), S("topCenter"), S("topRight"), S("center"),
            S("middleRight"), S("bottomLeft"), S("bottomCenter"), S("bottomRight") };
        Json::ObjectSet(arena, &value, S("alignment"), Json::MakeString(arena, alignments[(u8)data.Align]));
        constexpr const SChar* overflows[] = { S("hidden"), S("visible"), S("ellipsis") };
        Json::ObjectSet(arena, &value, S("overflow"), Json::MakeString(arena, overflows[(u8)data.Overflow]));
        Json::ObjectSet(arena, &value, S("wrap"), Json::MakeBool(data.Wrapping == TextWrap::Wrap));
        Json::ObjectSet(arena, &value, S("maxLines"), Json::MakeNumber(data.MaxLines));
        Json::ObjectSet(arena, &value, S("truncated"), Json::MakeBool(data.Truncated));
        const bool hasSelection = data.Selectable && data.Selection.Cursor != data.Selection.Mark;
        Json::ObjectSet(arena, &value, S("selectable"), Json::MakeBool(data.Selectable));
        Json::ObjectSet(arena, &value, S("selectionStart"), hasSelection ? Json::MakeNumber(min(data.Selection.Cursor, data.Selection.Mark)) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("selectionEnd"), hasSelection ? Json::MakeNumber(max(data.Selection.Cursor, data.Selection.Mark)) : Json::MakeNull());
        return value;
    }

    namespace
    {
        Element& MakeSelectableTextElement(const SChar* id, const TextOptions& options, bool disabled)
        {
            TextOptions resolved(options);
            Internal::ApplyTextInteractionBehavior(&resolved.Behavior, !disabled, true);
            if (!disabled && !resolved.Style.Cursor) resolved.Style.Cursor = Cursor::IBeam;
            return MakeElement<TextResult>(id, resolved);
        }

        void UpdateSelectableText(Element& element, TextResult::Data& slot, bool disabled, TextResult& result)
        {
            const SChar* base = nullptr;
            u32 len = 0;
            Internal::TextSliceOf(&slot, &base, &len);
            TextCore::Selection sel = { slot.Selection.Cursor, slot.Selection.Mark };
            TextCore::Select(&sel, sel.Cursor, sel.Mark, len);

            if (!disabled)
            {
                if (result.Flags & (LeftPressed | LeftDragging | LeftDoubleClicked | LeftTripleClicked))
                {
                    const Rect32 content = element.Geometry.ContentRect;
                    if (content.Right > content.Left && content.Bottom > content.Top)
                    {
                        const TextCore::Block block = Internal::PlaceTextBlock(&slot, {}, content);
                        if (block.Layout && block.Layout->LineCount > 0)
                        {
                            Internal::ApplySelectableTextPointer(element, &sel, result, &slot, block,
                                GetMousePositionInScrollSpace(&element));
                        }
                    }
                }
                Internal::HandleSelectableTextKeys(&sel, result, &slot, len);
            }

            slot.Selection.Cursor = sel.Cursor;
            slot.Selection.Mark = sel.Mark;
            result.SelectionStart = sel.Low();
            result.SelectionEnd = sel.High();
        }
    }

    void Internal::ApplyTextInteractionBehavior(ElementBehaviorOptions* behavior, bool interactive, bool selectable)
    {
        if (!interactive) return;
        behavior->Hoverable = behavior->Hoverable.Or(true);
        behavior->MouseClickable = behavior->MouseClickable.Or(true);
        behavior->SuppressHoverOverlay = true;
        behavior->SuppressPressedOverlay = true;
        if (selectable)
        {
            behavior->KeyboardFocusable = behavior->KeyboardFocusable.Or(true);
            behavior->KeyboardActivatable = behavior->KeyboardActivatable.Or(true);
        }
    }

    void Internal::ApplySelectableTextPointer(Element& element, TextCore::Selection* selection, const ElementResult& result,
        const TextResult::Data* data, const TextCore::Block& block, Point32 mouse)
    {
        const auto flags = result.Flags;
        if (!(flags & (LeftPressed | LeftDragging | LeftDoubleClicked | LeftTripleClicked))) return;
        if (flags & (LeftPressed | LeftDoubleClicked | LeftTripleClicked))
            SetKeyboardFocus(element.ID, KeyboardFocusState::Active);
        const SChar* base = nullptr;
        u32 len = 0;
        TextSliceOf(data, &base, &len);
        TextCore::ApplyPointer(selection, result, { base, len, block.Layout, 0.0f, true, false },
            TextCore::IndexAt(block, mouse), true);
    }

    void Internal::HandleSelectableTextKeys(TextCore::Selection* selection, const ElementResult& result,
        const TextResult::Data* data, u32 textLength)
    {
        for (const KeyboardOp& op : TakeKeyboardInput(result.Box))
        {
            if (op.Kind == KeyboardOpKind::Cancel)
            {
                selection->Mark = selection->Cursor;
            }
            else if (result.IsKeyboardActive() && op.Kind == KeyboardOpKind::Edit)
            {
                if (op.Edit.Op == Input::EditOp::SelectAll)
                {
                    TextCore::Select(selection, textLength, 0, textLength);
                }
                else if (op.Edit.Op == Input::EditOp::Copy)
                {
                    const SChar* base = nullptr;
                    u32 len = 0;
                    TextSliceOf(data, &base, &len);
                    TextCore::CopySelection(*selection, { base, len, nullptr, 0.0f, true, false });
                }
            }
        }
    }

    TextResult Text(const SChar* id, SString string)
    {
        static const TextOptions s_defaultOptions = {};
        return Text(id, string, s_defaultOptions);
    }

    TextResult Text(const SChar* id, SString string, const TextOptions& options)
    {
        const InheritedStyle* inherited = IsComponentPart(id) ? nullptr : &GetInheritedStyle();
        const bool selectable = options._Selectable;
        const bool disabled = options.Behavior.Disabled.Or(false);

        Element& element = selectable ? MakeSelectableTextElement(id, options, disabled) : MakeElement<TextResult>(id, options);
        element.Style.RenderBackground = RenderText;
        element.Measure = MeasureText;
        element.ContentMinHeightIsNatural = 1;

        TextResult::Data& slot = element.DataAs<TextResult>();
        const bool wasSelectable = slot.Selectable;
        const u32 prevCursor = (selectable && wasSelectable) ? slot.Selection.Cursor : 0;
        const u32 prevMark = (selectable && wasSelectable) ? slot.Selection.Mark : 0;
        if (wasSelectable != selectable)
        {
            slot.Prepared = nullptr;
            slot.Selectable = selectable;
        }
        const bool reused = slot.BlockLayout
                                ? Internal::TryReuseTextBlockInPlace(&slot, string, options, inherited, {})
                                : (!selectable && TryReuseLabelData(&slot, string, options.Text, inherited));
        if (!reused)
        {
            InitData(&slot, CopyFrameString(string), options.Text, inherited);
            slot.Selectable = selectable;
            if (selectable)
            {
                slot.Selection.Cursor = prevCursor;
                slot.Selection.Mark = prevMark;
            }
        }

        const bool wraps = slot.Wrapping == TextWrap::Wrap;
        const bool shrinkWidth = slot.Overflow == Renderer::TextOverflow::Ellipsis;
        const bool floorWidth = element.Layout.Width.Kind == SizeKind::Fill && !options.Layout.MinWidth && !shrinkWidth && !wraps;
        const bool floorHeight = element.Layout.Height.Kind == SizeKind::Fill && !options.Layout.MinHeight && !wraps;

        if (floorWidth || floorHeight)
        {
            const u32 prevScope = Perf::SetScope(element.PerfPlace);
            const Edges pad = element.Layout.Padding;
            const Edges bd = element.Layout.Border;
            Size16 textSize = FaceMetrics(&slot).LineBox;
            if (UsesLineLayout(&slot))
            {
                const TextCore::Layout* hard = ResolveLines(&slot, 0.0f);
                const u32 hardLines = slot.MaxLines > 0 ? min(hard->LineCount, (u32)slot.MaxLines) : hard->LineCount;
                textSize.Width = (u16)min((u32)ceilf(TextCore::VisibleContentWidth(hard, slot.MaxLines)), (u32)UINT16_MAX);
                textSize.Height = (u16)min(hardLines * textSize.Height, (u32)UINT16_MAX);
            }
            if (floorWidth) element.Layout.MinWidth = SizePixels((u16)(textSize.Width + pad.Left + pad.Right + bd.Left + bd.Right));
            if (floorHeight) element.Layout.MinHeight = SizePixels((u16)(textSize.Height + pad.Top + pad.Bottom + bd.Top + bd.Bottom));
            Perf::SetScope(prevScope);
        }

        if (shrinkWidth)
        {
            if (!options.Layout.MinWidth) element.Layout.MinWidth = SizePixels(0);
            if (!options.Layout.Overflow) element.Layout.Overflow = Overflow::Hidden;
        }

        TextResult result = MakeResult<TextResult>(ResultFromElement(&element));
        if (selectable) UpdateSelectableText(element, slot, disabled, result);
        return result;
    }
}
