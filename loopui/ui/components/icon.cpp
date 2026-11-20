#include "loopui/pch.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/component.h"
#include "loopui/platform/renderer/glyph_atlas.h"

namespace UI
{
    namespace
    {
        void RenderIcon(Element* element)
        {
            // The glyph is drawn over the element's own surface, as any element's content is.
            DefaultRenderBackground(element);
            auto* d = &element->DataAs<IconResult>();
            Renderer::DrawIcon(d->Icon, element->Geometry.ContentRect, d->IconColor, d->FontSize);
        }

        Size32 MeasureIcon(LayoutNode* node, Constraints constraints)
        {
            auto* d = &AsElement(node)->DataAs<IconResult>();
            const u32 metricsGeneration = Renderer::GlyphAtlas::GetMetricsGeneration();
            const u32 fontGeneration = Renderer::GetDefaultFontGeneration();
            if (!d->MetricsResolved || d->MetricsGeneration != metricsGeneration || d->FontGeneration != fontGeneration)
            {
                d->Metrics = Renderer::MeasureIcon(d->Icon, d->FontSize);
                d->MetricsGeneration = metricsGeneration;
                d->FontGeneration = fontGeneration;
                d->MetricsResolved = true;
            }
            return InlineLayoutSize(node, d->Metrics, constraints);
        }
    } // namespace

    Json::Value IconResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("icon"), CaptureIcon(arena, data.Icon));
        Json::ObjectSet(arena, &value, S("fontSize"), Json::MakeNumber(data.FontSize));
        Json::ObjectSet(arena, &value, S("color"), CaptureColor(arena, data.IconColor));
        return value;
    }

    IconResult Icon(const SChar* id, Icons::Icon icon, const IconOptions& options)
    {
        // A glyph takes the colour and size of the text around it, as an icon font does, unless it
        // is a component's own.
        static const InheritedStyle s_none = {};
        const InheritedStyle& from = IsComponentPart(id) ? s_none : GetInheritedStyle();
        u16 fontSize = options.Text.FontSize.Or(from.FontSize).Or((u16)Theme::FontSize());
        Color iconColor = options.Text.FontColor.Or(from.FontColor).Or(Theme::GetColor(Theme::ColorToken::Text));

        ElementOptions elementOptions = options;
        elementOptions.Layout.Width = elementOptions.Layout.Width.Or(SizeFit());
        elementOptions.Layout.Height = elementOptions.Layout.Height.Or(SizeFit());
        elementOptions.Style.RenderBackground = RenderIcon;
        elementOptions.Style.MeasureContent = MeasureIcon;
        Element& element = MakeElement<IconResult>(id, elementOptions);
        IconResult::Data& data = element.DataAs<IconResult>();
        // An image icon is measured again every frame: its width follows the image's, which is
        // only known once the image loads.
        if (data.Icon != icon || data.FontSize != fontSize || Image::IsValid(icon.Bitmap)) data.MetricsResolved = false;
        data.Icon = icon;
        data.IconColor = iconColor;
        data.FontSize = fontSize;
        return MakeResult<IconResult>(ResultFromElement(&element));
    }
}
