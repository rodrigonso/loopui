#include "loopui/pch.h"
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

        constexpr u32 c_maxInternedFontFamilies = 32;
        SArena* g_fontFamilyArena = nullptr;
        const SChar* g_fontFamilies[c_maxInternedFontFamilies] = {};
        u32 g_fontFamilyCount = 0;
        const SChar* g_lastFontFamilyIn = nullptr;
        const SChar* g_lastFontFamilyOut = nullptr;
        bool g_textCleanupRegistered = false;

        void ReleaseTextFrameResources()
        {
            TextCore::EndLabelFrame();
        }

        void ShutdownText()
        {
            TextCore::ShutdownLabels();
            SArena_Release(g_fontFamilyArena);
            g_fontFamilyArena = nullptr;
            g_fontFamilyCount = 0;
            g_lastFontFamilyIn = nullptr;
            g_lastFontFamilyOut = nullptr;
            g_textCleanupRegistered = false;
        }

        void EnsureTextCleanup()
        {
            if (g_textCleanupRegistered) return;
            Internal::RegisterTextCleanup(ReleaseTextFrameResources, ShutdownText);
            g_textCleanupRegistered = true;
        }

        const SChar* InternFontFamily(const SChar* family)
        {
            if (!family || !family[0]) return nullptr;
            if (family == g_lastFontFamilyIn || family == g_lastFontFamilyOut) return g_lastFontFamilyOut;
            for (u32 i = 0; i < g_fontFamilyCount; ++i)
            {
                if (g_fontFamilies[i] == family || SStr_Compare(g_fontFamilies[i], family) == 0)
                {
                    g_lastFontFamilyIn = family;
                    g_lastFontFamilyOut = g_fontFamilies[i];
                    return g_lastFontFamilyOut;
                }
            }
            if (g_fontFamilyCount >= c_maxInternedFontFamilies) return CopyFrameText(family);
            if (!g_fontFamilyArena)
            {
                EnsureTextCleanup();
                g_fontFamilyArena = SArena_Create({ .Name = "font families", .Reserve = 64u * 1024u });
            }
            const u32 length = SStr_Length(family);
            SChar* copy = (SChar*)SArena_Alloc(g_fontFamilyArena, ((size_t)length + 1) * sizeof(SChar), alignof(SChar));
            memcpy(copy, family, ((size_t)length + 1) * sizeof(SChar));
            g_fontFamilies[g_fontFamilyCount++] = copy;
            g_lastFontFamilyIn = family;
            g_lastFontFamilyOut = copy;
            return copy;
        }

        bool UsesLineLayout(const TextResult::Data* data) { return data->Wrapping == TextWrap::Wrap || data->HasHardBreak; }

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

        const Renderer::InlineMetrics& FaceMetrics(TextResult::Data* data)
        {
            if (data->MetricsResolved) return data->Metrics;
            data->MetricsResolved = true;

            if (!data->HasHardBreak && data->String.Data && data->String.Data->Length)
            {
                EnsureTextCleanup();
                u32 epoch = 0;
                TextCore::LabelMetrics label = {};
                TextCore::Run* run = TextCore::AcquireLabelRun(
                    { data->String.Data->Base, data->String.Data->Length, data->FontFamily, data->FontSize, data->StyleFlags, nullptr, 0 },
                    &epoch, &label);
                if (run)
                {
                    data->Metrics = label.Face;
                    data->LabelRun = run;
                    data->LabelEpoch = epoch;
                    data->HasBreakOpportunity = label.HasBreakOpportunity;
                    data->HasTrailingSpace = label.HasTrailingSpace;
                    return data->Metrics;
                }
            }

            data->Metrics = Renderer::MeasureInlineFaceMetrics(data->FontFamily, data->FontSize, data->StyleFlags);
            return data->Metrics;
        }

        void InitData(TextResult::Data* data, SString frameString, const ElementOptionsData& options, const InheritedStyle* inherited)
        {
            static const InheritedStyle s_none = {};
            const InheritedStyle& from = inherited ? *inherited : s_none;
            const SChar* fontFamily = options.Text.FontFamily ? options.Text.FontFamily : from.FontFamily;
            *data = {};
            data->String = frameString;
            data->TextColor = options.Text.FontColor.Or(from.FontColor).Or(Theme::GetColor(Theme::ColorToken::Text));
            data->FontFamily = InternFontFamily(fontFamily);
            data->FontSize = options.Text.FontSize.Or(from.FontSize).Or(Theme::FontSize());
            data->StyleFlags = options.Text.StyleFlags.Or(from.StyleFlags).Or(Renderer::TextStyle_None);
            data->Align = options.Text.Alignment.Or(from.TextAlign).Or(Renderer::TextAlign::MiddleLeft);
            data->Overflow = options.Text.Overflow.Or(from.Overflow).Or(Renderer::TextOverflow::Hidden);
            data->Wrapping = options.Text.Wrapping.Or(from.Wrapping).Or(TextWrap::Wrap);
            data->HasHardBreak = ContainsNewline(frameString);
        }

        const TextCore::Layout* ResolveLines(TextResult::Data* data, f32 wrapWidth)
        {
            if (!data->Lines)
            {
                EnsureTextCleanup();
                data->Lines = TextCore::MakeFrameLabelState();
                const SChar* base = data->String.Data ? data->String.Data->Base : (data->LabelRun ? TextCore::RunText(*data->LabelRun) : nullptr);
                const u32 len = data->String.Data ? data->String.Data->Length : (data->LabelRun ? TextCore::RunLength(*data->LabelRun) : 0);
                TextCore::SetText(data->Lines, base, len);
            }
            return TextCore::ResolveLayout(data->Lines, GetArena(), wrapWidth, data->FontFamily, data->FontSize, data->StyleFlags);
        }

        f32 WrapWidthFor(const TextResult::Data* data, Constraints constraints)
        {
            if (data->Wrapping == TextWrap::NoWrap || constraints.MaxWidth == SizeUnbounded) return 0.0f;
            return max((f32)constraints.MaxWidth, c_minWrapWidth);
        }

        Renderer::TextAlign LineAlignOf(Renderer::TextAlign align)
        {
            switch (align)
            {
            case Renderer::TextAlign::TopCenter:
            case Renderer::TextAlign::Center:
            case Renderer::TextAlign::BottomCenter: return Renderer::TextAlign::Center;
            case Renderer::TextAlign::TopRight:
            case Renderer::TextAlign::MiddleRight:
            case Renderer::TextAlign::BottomRight:  return Renderer::TextAlign::MiddleRight;
            default:                                return Renderer::TextAlign::MiddleLeft;
            }
        }

        bool FitsSingleLine(const TextResult::Data* data, const Renderer::InlineMetrics& metrics, u32 maxWidth, bool minContent)
        {
            if (data->HasHardBreak || data->Lines) return false;
            if (data->LabelRun && (data->HasTrailingSpace || (minContent && data->HasBreakOpportunity))) return false;
            return maxWidth == SizeUnbounded || metrics.Natural.Width <= maxWidth;
        }

        void RenderText(Element* element)
        {
            DefaultRenderBackground(element);
            auto* d = &element->DataAs<TextResult>();
            const Rect32& content = element->Geometry.ContentRect;
            if (!UsesLineLayout(d)) return Internal::DrawLabel(d, content);

            const Renderer::InlineMetrics& face = FaceMetrics(d);
            const u32 lineHeight = face.LineBox.Height;
            if (lineHeight == 0) return;

            const i32 contentWidth = max(0, content.Right - content.Left);
            if (FitsSingleLine(d, face, (u32)contentWidth, false))
            {
                const auto overflow = d->Wrapping == TextWrap::Wrap && d->Overflow == Renderer::TextOverflow::Ellipsis
                    ? Renderer::TextOverflow::Hidden : d->Overflow;
                d->Truncated = d->Overflow != Renderer::TextOverflow::Visible && (i32)lineHeight > max(0, content.Bottom - content.Top);
                if (d->LabelRun)
                {
                    if (!d->Prepared) d->Prepared = TextCore::PrepareLabelWhole(d->LabelRun, overflow);
                    TextCore::Draw(d->Prepared, content, d->TextColor, d->Align, overflow);
                }
                return;
            }

            const f32 wrapWidth = d->Wrapping == TextWrap::Wrap ? max((f32)contentWidth, c_minWrapWidth) : 0.0f;
            const TextCore::Layout* layout = ResolveLines(d, wrapWidth);
            if (!layout || layout->LineCount == 0) return;
            const i32 blockHeight = (i32)(layout->LineCount * lineHeight);
            const i32 slack = (content.Bottom - content.Top) - blockHeight;
            i32 top = content.Top;
            switch (BaselineAnchorOf(d->Align))
            {
            case BaselineAnchor::Center: top += slack / 2; break;
            case BaselineAnchor::Bottom: top += slack; break;
            case BaselineAnchor::Top: break;
            }

            const Renderer::TextAlign lineAlign = LineAlignOf(d->Align);
            const auto overflow = d->Wrapping == TextWrap::Wrap && d->Overflow == Renderer::TextOverflow::Ellipsis
                ? Renderer::TextOverflow::Hidden : d->Overflow;

            const bool clip = d->Overflow != Renderer::TextOverflow::Visible;
            d->Truncated = clip
                && (blockHeight > content.Bottom - content.Top
                    || (d->Wrapping == TextWrap::NoWrap && TextCore::UnwrappedContentWidth(layout) > (f32)contentWidth));
            if (clip) Renderer::PushClipRect(content);

            u32 firstLine = 0;
            u32 lastLine = layout->LineCount;
            if (clip)
            {
                const f32 first = ((f32)content.Top - (f32)top) / (f32)lineHeight;
                const f32 last = ((f32)content.Bottom - (f32)top) / (f32)lineHeight;
                firstLine = (u32)max(0, min((i32)floorf(first), (i32)layout->LineCount));
                lastLine = (u32)max((i32)firstLine, min((i32)ceilf(last), (i32)layout->LineCount));
            }

            SArenaScope scratch = SArena_Scratch();
            TextCore::PreparedLines prepared = {};
            TextCore::PrepareLines(layout, firstLine, lastLine, &prepared, scratch, overflow);

            for (u32 i = firstLine; i < lastLine; i++)
            {
                const TextCore::Line& line = layout->Lines[i];
                if (line.Length == 0) continue;

                Rect32 lineRect = content;
                lineRect.Top = top + (i32)(i * lineHeight);
                lineRect.Bottom = lineRect.Top + (i32)lineHeight;

                TextCore::ShapedRange range = {};
                if (TextCore::GetShapedRange(layout, i, &prepared, &range))
                {
                    TextCore::Draw(range, lineRect, d->TextColor, lineAlign, overflow);
                }
            }

            TextCore::ReleasePreparedLines(&prepared);
            if (clip) Renderer::PopClipRect();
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

            const f32 wrapWidth = WrapWidthFor(data, constraints);
            const TextCore::Layout* layout = ResolveLines(data, wrapWidth);
            SetContentMaxSize(node, { (u32)ceilf(TextCore::UnwrappedContentWidth(layout)), layout->ParagraphCount * metrics.LineBox.Height });
            SetContentBaseline(node, metrics.Baseline, layout->LineCount * metrics.LineBox.Height, BaselineAnchorOf(data->Align));

            const u32 width = (u32)ceilf(layout->ContentWidth);
            const u32 height = layout->LineCount * metrics.LineBox.Height;
            const Size32 result = { constraints.MinContent ? width : min(width, constraints.MaxWidth),
                constraints.MinContent ? height : min(height, constraints.MaxHeight) };
            return result;
        }
    }

    bool Internal::PrepareLabel(TextResult::Data* data, SString string, const ElementOptionsData& options)
    {
        InitData(data, string, options, nullptr);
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
        if (data->LabelRun && !data->Prepared)
        {
            data->Prepared = TextCore::PrepareLabelWhole(data->LabelRun, data->Overflow);
        }
        TextCore::Draw(data->Prepared, rect, data->TextColor, data->Align, data->Overflow);
    }

    Json::Value TextResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 9);
        const Json::Value textVal = data.String.Data ? CaptureString(arena, data.String)
                                                     : (data.LabelRun ? Json::MakeString(arena, TextCore::RunText(*data.LabelRun))
                                                                      : Json::MakeString(arena, S("")));
        Json::ObjectSet(arena, &value, S("text"), textVal);
        Json::ObjectSet(arena, &value, S("fontFamily"), data.FontFamily ? Json::MakeString(arena, data.FontFamily) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("fontSize"), Json::MakeNumber(data.FontSize));
        Json::ObjectSet(arena, &value, S("color"), CaptureColor(arena, data.TextColor));
        constexpr const SChar* styles[] = { S("bold"), S("italic"), S("underline"), S("doubleUnderline"), S("strikethrough") };
        Json::Value style = Json::MakeArray(arena, 5);
        for (u32 i = 0; i < 5; ++i)
        {
            if (data.StyleFlags & (1u << i)) Json::ArrayPush(arena, &style, Json::MakeString(arena, styles[i]));
        }
        Json::ObjectSet(arena, &value, S("style"), style);
        constexpr const SChar* alignments[] = { S("middleLeft"), S("topLeft"), S("topCenter"), S("topRight"), S("center"),
            S("middleRight"), S("bottomLeft"), S("bottomCenter"), S("bottomRight") };
        Json::ObjectSet(arena, &value, S("alignment"), Json::MakeString(arena, alignments[(u8)data.Align]));
        constexpr const SChar* overflows[] = { S("hidden"), S("visible"), S("ellipsis") };
        Json::ObjectSet(arena, &value, S("overflow"), Json::MakeString(arena, overflows[(u8)data.Overflow]));
        Json::ObjectSet(arena, &value, S("wrap"), Json::MakeBool(data.Wrapping == TextWrap::Wrap));
        Json::ObjectSet(arena, &value, S("truncated"), Json::MakeBool(data.Truncated));
        return value;
    }

    namespace
    {
        bool TryReuseLabelInPlace(TextResult::Data* slot, SString string, const ElementOptionsData& options, const InheritedStyle* inherited)
        {
            if (!slot->LabelRun) return false;
            static const InheritedStyle s_none = {};
            const InheritedStyle& from = inherited ? *inherited : s_none;
            const SChar* fontFamily = InternFontFamily(options.Text.FontFamily ? options.Text.FontFamily : from.FontFamily);
            const u16 fontSize = options.Text.FontSize.Or(from.FontSize).Or(Theme::FontSize());
            const u16 styleFlags = options.Text.StyleFlags.Or(from.StyleFlags).Or(Renderer::TextStyle_None);
            if (slot->FontFamily != fontFamily || slot->FontSize != fontSize || slot->StyleFlags != styleFlags) return false;

            const u32 textLen = string.Data ? string.Data->Length : 0;
            const SChar* textBase = textLen ? string.Data->Base : nullptr;
            TextCore::LabelMetrics label = {};
            if (!TextCore::TryReuseLabelRun(slot->LabelRun, slot->LabelEpoch,
                    { textBase, textLen, fontFamily, fontSize, styleFlags, nullptr, 0 }, &label))
            {
                return false;
            }

            const Renderer::TextOverflow overflow = options.Text.Overflow.Or(from.Overflow).Or(Renderer::TextOverflow::Hidden);
            if (slot->Overflow != overflow) slot->Prepared = nullptr;
            slot->String = {};
            slot->TextColor = options.Text.FontColor.Or(from.FontColor).Or(Theme::GetColor(Theme::ColorToken::Text));
            slot->Align = options.Text.Alignment.Or(from.TextAlign).Or(Renderer::TextAlign::MiddleLeft);
            slot->Overflow = overflow;
            slot->Wrapping = options.Text.Wrapping.Or(from.Wrapping).Or(TextWrap::Wrap);
            slot->Metrics = label.Face;
            slot->MetricsResolved = true;
            slot->Lines = nullptr;
            slot->HasHardBreak = false;
            slot->HasBreakOpportunity = label.HasBreakOpportunity;
            slot->HasTrailingSpace = label.HasTrailingSpace;
            slot->Truncated = false;
            return true;
        }
    }

    TextResult Text(const SChar* id, SString string, const TextOptions& options)
    {
        const InheritedStyle* inherited = IsComponentPart(id) ? nullptr : &GetInheritedStyle();

        Element& element = MakeElement<TextResult>(id, options);
        element.Style.RenderBackground = RenderText;
        element.Measure = MeasureText;
        element.ContentMinHeightIsNatural = 1;

        TextResult::Data& slot = element.DataAs<TextResult>();
        if (!TryReuseLabelInPlace(&slot, string, options, inherited))
        {
            InitData(&slot, CopyFrameString(string), options, inherited);
        }

        const bool wraps = slot.Wrapping == TextWrap::Wrap;
        const bool shrinkWidth = slot.Overflow == Renderer::TextOverflow::Ellipsis;
        const bool floorWidth = element.Layout.Width.Kind == SizeKind::Fill && !options.Layout.MinWidth && !shrinkWidth && !wraps;
        const bool floorHeight = element.Layout.Height.Kind == SizeKind::Fill && !options.Layout.MinHeight && !wraps;

        if (floorWidth || floorHeight)
        {
            const Edges pad = element.Layout.Padding;
            const Edges bd = element.Layout.Border;
            Size16 textSize = FaceMetrics(&slot).LineBox;
            if (UsesLineLayout(&slot))
            {
                const TextCore::Layout* hard = ResolveLines(&slot, 0.0f);
                textSize.Width = (u16)min((u32)ceilf(hard->ContentWidth), (u32)UINT16_MAX);
                textSize.Height = (u16)min(hard->LineCount * textSize.Height, (u32)UINT16_MAX);
            }
            if (floorWidth) element.Layout.MinWidth = SizePixels((u16)(textSize.Width + pad.Left + pad.Right + bd.Left + bd.Right));
            if (floorHeight) element.Layout.MinHeight = SizePixels((u16)(textSize.Height + pad.Top + pad.Bottom + bd.Top + bd.Bottom));
        }

        if (shrinkWidth)
        {
            if (!options.Layout.MinWidth) element.Layout.MinWidth = SizePixels(0);
            if (!options.Layout.Overflow) element.Layout.Overflow = Overflow::Hidden;
        }

        return MakeResult<TextResult>(ResultFromElement(&element));
    }
}
