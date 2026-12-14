#include "loopui/pch.h"
#include "loopui/platform/icons/icons_internal.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/internal/component.h"

namespace UI
{
    namespace
    {
        void RenderIcon(Element* element)
        {
            DefaultRenderBackground(element);
            auto* d = &element->DataAs<IconResult>();
            Renderer::DrawIcon(d->Icon, element->Geometry.ContentRect, d->IconColor, d->FontSize);
        }

        Size32 MeasureIcon(LayoutNode* node, Constraints constraints)
        {
            auto* d = &AsElement(node)->DataAs<IconResult>();
            const u32 metricsGeneration = Renderer::GetFontMetricsGeneration();
            const u32 fontGeneration = Renderer::GetDefaultFontGeneration();
            const u32 catalogGeneration = Icons::Internal::CatalogGeneration(d->Icon);
            if (!d->MetricsResolved || d->CatalogGeneration != catalogGeneration
                || d->MetricsGeneration != metricsGeneration || d->FontGeneration != fontGeneration)
            {
                d->Metrics = Renderer::MeasureIcon(d->Icon, d->FontSize);
                d->MetricsGeneration = metricsGeneration;
                d->FontGeneration = fontGeneration;
                d->CatalogGeneration = catalogGeneration;
                d->MetricsResolved = true;
            }
            return InlineLayoutSize(node, d->Metrics, constraints);
        }
    }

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
        static const InheritedStyle s_none = {};
        const InheritedStyle& from = IsComponentPart(id) ? s_none : GetInheritedStyle();
        u16 fontSize = options.Text.FontSize.Or(from.Text.FontSize).Or((u16)Theme::FontSize());
        Color iconColor = options.Text.FontColor.Or(from.Text.FontColor).Or(Theme::GetColor(Theme::ColorToken::Text));

        ElementOptions elementOptions = options;
        elementOptions.Layout.Width = elementOptions.Layout.Width.Or(SizeFit());
        elementOptions.Layout.Height = elementOptions.Layout.Height.Or(SizeFit());
        elementOptions.Style.RenderBackground = RenderIcon;
        elementOptions.Style.MeasureContent = MeasureIcon;
        Element& element = MakeElement<IconResult>(id, elementOptions);
        element.ContentMinHeightIsNatural = 1;
        IconResult::Data& data = element.DataAs<IconResult>();
        if (data.Icon != icon || data.FontSize != fontSize || Image::IsValid(icon.Bitmap)) data.MetricsResolved = false;
        data.Icon = icon;
        data.IconColor = iconColor;
        data.FontSize = fontSize;
        return MakeResult<IconResult>(ResultFromElement(&element));
    }
}
