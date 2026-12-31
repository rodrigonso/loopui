#include "loopui/pch.h"
#include "loopui/ui/components/primitives/image.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/components/internal/component.h"

namespace UI
{
    namespace
    {
        struct ImageAnchor
        {
            const SChar* Name;
            f32 X, Y;
        };

        constexpr ImageAnchor c_anchors[] = {
            { S("topLeft"), 0, 0 }, { S("topCenter"), 0.5f, 0 }, { S("topRight"), 1, 0 },
            { S("middleLeft"), 0, 0.5f }, { S("center"), 0.5f, 0.5f }, { S("middleRight"), 1, 0.5f },
            { S("bottomLeft"), 0, 1 }, { S("bottomCenter"), 0.5f, 1 }, { S("bottomRight"), 1, 1 },
        };

        Physical::RectF AlignedRect(Physical::RectF bounds, f32 width, f32 height, ImageAlignment alignment)
        {
            const auto& anchor = c_anchors[(u8)alignment];
            const f32 left = bounds.Left + (bounds.Right - bounds.Left - width) * anchor.X;
            const f32 top = bounds.Top + (bounds.Bottom - bounds.Top - height) * anchor.Y;
            return { left, top, left + width, top + height };
        }

        Physical::Size MeasureImage(LayoutNode* node, Constraints constraints)
        {
            const Physical::RectF source = *AsElement(node)->DataAs<ImageResult>().Draw.Source;
            const u32 width = ToPhysical((u32)fmaxf(0, source.Right - source.Left));
            const u32 height = ToPhysical((u32)fmaxf(0, source.Bottom - source.Top));
            return { min(width, constraints.MaxWidth), min(height, constraints.MaxHeight) };
        }

        void RenderImage(Element* element)
        {
            const auto* data = &element->DataAs<ImageResult>();
            const Physical::Rect content = element->Geometry.ContentRect;
            const Physical::Corners radius = element->Style.BorderRadius;
            const Physical::RectF bounds = { (f32)content.Left, (f32)content.Top, (f32)content.Right, (f32)content.Bottom };
            const f32 boundsWidth = bounds.Right - bounds.Left;
            const f32 boundsHeight = bounds.Bottom - bounds.Top;
            if (boundsWidth <= 0.0f || boundsHeight <= 0.0f) return;

            if (!data->Ready)
            {
                if (!data->FallbackIcon && !data->FallbackColor.A) return;
                const Color bg = data->FallbackColor.A ? data->FallbackColor : Theme::GetColor(Theme::ColorToken::SurfaceSubtle);
                Renderer::FillRect(content, bg, radius);
                if (data->FallbackIcon)
                {
                    const f32 minDim = ToLogical(fminf(boundsWidth, boundsHeight));
                    const u16 iconSize = (u16)max(12.0f, min(minDim * 0.4f, 48.0f));
                    Renderer::DrawIcon(data->FallbackIcon, content, Theme::GetColor(Theme::ColorToken::TextSecondary), iconSize);
                }
                return;
            }

            Physical::RectF destination = bounds;
            auto draw = data->Draw;
            Physical::RectF& source = *draw.Source;
            const f32 width = source.Right - source.Left;
            const f32 height = source.Bottom - source.Top;
            if (data->Fit == ImageFit::Cover)
            {
                const f32 aspect = boundsWidth / boundsHeight;
                const f32 sourceAspect = width / height;
                if (sourceAspect > aspect) source = AlignedRect(source, height * aspect, height, data->Alignment);
                else if (sourceAspect < aspect) source = AlignedRect(source, width, width / aspect, data->Alignment);
            }
            else if (data->Fit != ImageFit::Fill)
            {
                f32 scale = ToPhysical(1.0f);
                if (data->Fit != ImageFit::None)
                {
                    scale = fminf(boundsWidth / width, boundsHeight / height);
                    if (data->Fit == ImageFit::ScaleDown) scale = fminf(scale, ToPhysical(1.0f));
                }
                destination = AlignedRect(bounds, width * scale, height * scale, data->Alignment);
            }

            if (draw.Shader) draw.Context = Internal::ShaderInputs(draw.Shader, element);
            Renderer::PushClipRect(content, radius);
            Renderer::DrawImage(data->Image, destination, draw);
            Renderer::PopClipRect();
        }
    }

    Json::Value ImageResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 7);
        constexpr const SChar* fits[] = { S("fill"), S("contain"), S("cover"), S("none"), S("scaleDown") };
        Json::ObjectSet(arena, &value, S("fit"), Json::MakeString(arena, fits[(u8)data.Fit]));
        Json::ObjectSet(arena, &value, S("alignment"), Json::MakeString(arena, c_anchors[(u8)data.Alignment].Name));
        const auto& draw = data.Draw;
        Json::ObjectSet(arena, &value, S("sampling"), Json::MakeString(arena, draw.Sampling == ::Image::Sampling::Nearest ? S("nearest") : S("linear")));
        Json::Value source = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &source, S("x"), Json::MakeNumber(draw.Source->Left));
        Json::ObjectSet(arena, &source, S("y"), Json::MakeNumber(draw.Source->Top));
        Json::ObjectSet(arena, &source, S("width"), Json::MakeNumber(draw.Source->Right - draw.Source->Left));
        Json::ObjectSet(arena, &source, S("height"), Json::MakeNumber(draw.Source->Bottom - draw.Source->Top));
        Json::ObjectSet(arena, &value, S("source"), source);
        Json::ObjectSet(arena, &value, S("tint"), CaptureColor(arena, draw.Tint));
        Json::ObjectSet(arena, &value, S("shader"), Json::MakeBool((bool)draw.Shader));
        Json::ObjectSet(arena, &value, S("ready"), Json::MakeBool(data.Ready));
        return value;
    }

    ImageResult Image(const SChar* id, Image::Handle image, const ImageOptions& options)
    {
        const auto info = Image::GetInfo(image);
        auto draw = options._Draw;
        if (!draw.Source) draw.Source = Physical::RectF{ 0, 0, (f32)info.Width, (f32)info.Height };
        const bool ready = info.Status == Image::Status::Ready && draw.Source->Right > draw.Source->Left
            && draw.Source->Bottom > draw.Source->Top;

        ElementOptions elementOptions = options;
        elementOptions.Layout.Width = elementOptions.Layout.Width.Or(SizeFit());
        elementOptions.Layout.Height = elementOptions.Layout.Height.Or(SizeFit());
        elementOptions.Style.RenderBackground = RenderImage;
        elementOptions.Style.MeasureContent = MeasureImage;
        Element& element = MakeElement<ImageResult>(id, elementOptions);
        element.DataAs<ImageResult>() = { image, options._Fit, options._Alignment, draw, options._FallbackIcon, options._FallbackColor, ready };
        return MakeResult<ImageResult>(ResultFromElement(&element));
    }
}
