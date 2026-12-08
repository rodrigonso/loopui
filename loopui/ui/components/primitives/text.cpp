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

        const Renderer::InlineMetrics& FaceMetrics(TextResult::Data* data, bool shapeLabel = true)
        {
            if (data->MetricsResolved) return data->Metrics;
            data->MetricsResolved = true;

            if (shapeLabel && !data->HasHardBreak && data->String.Data && data->String.Data->Length)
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

        const TextCore::Layout* ResolveLines(TextResult::Data* data, f32 wrapWidth, const Internal::TextSpans& spans = {})
        {
            if (!data->Lines)
            {
                EnsureTextCleanup();
                data->Lines = TextCore::MakeFrameLabelState();
                const SChar* base = data->String.Data ? data->String.Data->Base : (data->LabelRun ? TextCore::RunText(*data->LabelRun) : nullptr);
                const u32 len = data->String.Data ? data->String.Data->Length : (data->LabelRun ? TextCore::RunLength(*data->LabelRun) : 0);
                TextCore::SetText(data->Lines, base, len);
            }
            return TextCore::ResolveLayout(data->Lines, GetArena(), wrapWidth, data->FontFamily, data->FontSize, data->StyleFlags,
                spans.Styles, spans.StyleCount);
        }

        f32 WrapWidthFor(const TextResult::Data* data, Constraints constraints)
        {
            if (data->Wrapping == TextWrap::NoWrap || constraints.MaxWidth == SizeUnbounded) return 0.0f;
            return max((f32)constraints.MaxWidth, c_minWrapWidth);
        }

        bool FitsSingleLine(const TextResult::Data* data, const Renderer::InlineMetrics& metrics, u32 maxWidth, bool minContent)
        {
            if (data->HasHardBreak || data->Lines) return false;
            if (data->LabelRun && (data->HasTrailingSpace || (minContent && data->HasBreakOpportunity))) return false;
            return maxWidth == SizeUnbounded || metrics.Natural.Width <= maxWidth;
        }

        u32 LineHeightOf(TextResult::Data* data, const TextCore::Layout* layout, const Internal::TextSpans& spans)
        {
            const u32 face = FaceMetrics(data, false).LineBox.Height;
            return spans.StyleCount && layout ? max(face, (u32)ceilf(layout->LineHeight)) : face;
        }

        Renderer::TextOverflow LineOverflowOf(const TextResult::Data* data)
        {
            return data->Wrapping == TextWrap::Wrap && data->Overflow == Renderer::TextOverflow::Ellipsis
                ? Renderer::TextOverflow::Hidden : data->Overflow;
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
                const auto overflow = LineOverflowOf(d);
                d->Truncated = d->Overflow != Renderer::TextOverflow::Visible && (i32)face.LineBox.Height > max(0, content.Bottom - content.Top);
                if (d->LabelRun)
                {
                    if (!d->Prepared) d->Prepared = TextCore::PrepareLabelWhole(d->LabelRun, overflow);
                    TextCore::Draw(d->Prepared, content, d->TextColor, d->Align, overflow, d->StyleFlags);
                }
                return;
            }
            Internal::DrawTextBlock(d, {}, content, nullptr, nullptr);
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

    void Internal::InitText(TextResult::Data* data, SString frameString, const ElementOptionsData& options, const InheritedStyle* inherited)
    {
        InitData(data, frameString, options, inherited);
    }

    TextCore::Block Internal::PlaceTextBlock(TextResult::Data* data, const TextSpans& spans, const Rect32& content)
    {
        const i32 contentWidth = max(0, content.Right - content.Left);
        const f32 wrapWidth = data->Wrapping == TextWrap::Wrap ? max((f32)contentWidth, c_minWrapWidth) : 0.0f;
        const TextCore::Layout* layout = ResolveLines(data, wrapWidth, spans);
        if (!layout) return {};
        return TextCore::PlaceBlock(layout, content, (f32)LineHeightOf(data, layout, spans), data->Align);
    }

    Size32 Internal::MeasureTextBlock(LayoutNode* node, TextResult::Data* data, const TextSpans& spans, Constraints constraints)
    {
        const Renderer::InlineMetrics& metrics = FaceMetrics(data, false);
        const TextCore::Layout* layout = ResolveLines(data, WrapWidthFor(data, constraints), spans);
        const u32 lineHeight = LineHeightOf(data, layout, spans);
        const u32 baseline = metrics.Baseline + (lineHeight - metrics.LineBox.Height) / 2;
        return TextCore::MeasureBlock(node, layout, lineHeight, baseline, data->Align, constraints);
    }

    u32 Internal::DrawTextBlock(TextResult::Data* data, const TextSpans& spans, const Rect32& content, TextCore::LineUnderlay underlay,
        const void* context)
    {
        const TextCore::Block block = PlaceTextBlock(data, spans, content);
        const TextCore::Layout* layout = block.Layout;
        if (!layout || layout->LineCount == 0 || block.LineHeight <= 0.0f) return 0;

        const auto overflow = LineOverflowOf(data);
        const bool clip = data->Overflow != Renderer::TextOverflow::Visible;
        data->Truncated = clip
            && ((i32)((f32)layout->LineCount * block.LineHeight) > content.Bottom - content.Top
                || (data->Wrapping == TextWrap::NoWrap && TextCore::UnwrappedContentWidth(layout) > (f32)max(0, content.Right - content.Left)));

        u32 firstLine = 0;
        u32 lastLine = layout->LineCount;
        if (clip)
        {
            Renderer::PushClipRect(content);
            TextCore::VisibleLines(block, &firstLine, &lastLine);
        }
        SArenaScope scratch = SArena_Scratch();
        TextCore::PreparedLines prepared = {};
        TextCore::PrepareLines(layout, firstLine, lastLine, &prepared, scratch, overflow);
        TextCore::DrawLines(block, prepared, data->TextColor, overflow, spans.Paints, spans.PaintCount, underlay, context);
        TextCore::ReleasePreparedLines(&prepared);
        if (clip) Renderer::PopClipRect();
        return layout->LineCount;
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
        TextCore::Draw(data->Prepared, rect, data->TextColor, data->Align, data->Overflow, data->StyleFlags);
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
