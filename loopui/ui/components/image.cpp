#include "loopui/pch.h"
#include "loopui/ui/components/image.h"
#include "loopui/ui/components/component.h"

namespace UI
{
    namespace
    {
        void AlignmentFactors(ImageAlignment alignment, f32* outX, f32* outY)
        {
            f32 x = 0.5f;
            f32 y = 0.5f;
            switch (alignment)
            {
            case ImageAlignment::TopLeft:
                x = 0.0f;
                y = 0.0f;
                break;
            case ImageAlignment::TopCenter:
                x = 0.5f;
                y = 0.0f;
                break;
            case ImageAlignment::TopRight:
                x = 1.0f;
                y = 0.0f;
                break;
            case ImageAlignment::MiddleLeft:
                x = 0.0f;
                y = 0.5f;
                break;
            case ImageAlignment::Center:
                x = 0.5f;
                y = 0.5f;
                break;
            case ImageAlignment::MiddleRight:
                x = 1.0f;
                y = 0.5f;
                break;
            case ImageAlignment::BottomLeft:
                x = 0.0f;
                y = 1.0f;
                break;
            case ImageAlignment::BottomCenter:
                x = 0.5f;
                y = 1.0f;
                break;
            case ImageAlignment::BottomRight:
                x = 1.0f;
                y = 1.0f;
                break;
            }
            *outX = x;
            *outY = y;
        }

        Rect32f AlignedRect(Rect32f bounds, f32 width, f32 height, f32 alignmentX, f32 alignmentY)
        {
            f32 availableWidth = bounds.Right - bounds.Left - width;
            f32 availableHeight = bounds.Bottom - bounds.Top - height;
            f32 left = bounds.Left + availableWidth * alignmentX;
            f32 top = bounds.Top + availableHeight * alignmentY;
            return { left, top, left + width, top + height };
        }

        Size32 MeasureImage(LayoutNode* node, Constraints constraints)
        {
            auto* d = &AsElement(node)->DataAs<ImageResult>();
            u32 width = d->Source.Right > d->Source.Left ? (u32)(d->Source.Right - d->Source.Left) : 0;
            u32 height = d->Source.Bottom > d->Source.Top ? (u32)(d->Source.Bottom - d->Source.Top) : 0;
            return { min(width, constraints.MaxWidth), min(height, constraints.MaxHeight) };
        }

        void RenderImage(Element* element)
        {
            auto* data = &element->DataAs<ImageResult>();
            Rect32 content = element->Geometry.ContentRect;
            Rect32f bounds = {
                (f32)content.Left,
                (f32)content.Top,
                (f32)content.Right,
                (f32)content.Bottom,
            };
            f32 boundsWidth = bounds.Right - bounds.Left;
            f32 boundsHeight = bounds.Bottom - bounds.Top;
            f32 sourceWidth = data->Source.Right - data->Source.Left;
            f32 sourceHeight = data->Source.Bottom - data->Source.Top;
            if (boundsWidth <= 0.0f || boundsHeight <= 0.0f || sourceWidth <= 0.0f || sourceHeight <= 0.0f)
            {
                return;
            }

            f32 alignmentX = 0.5f;
            f32 alignmentY = 0.5f;
            AlignmentFactors(data->Alignment, &alignmentX, &alignmentY);

            Rect32f destination = bounds;
            Rect32f source = data->Source;
            ImageFit fit = data->Fit;
            if (fit == ImageFit::ScaleDown)
            {
                fit = sourceWidth <= boundsWidth && sourceHeight <= boundsHeight ? ImageFit::None : ImageFit::Contain;
            }

            if (fit == ImageFit::Contain)
            {
                f32 scaleX = boundsWidth / sourceWidth;
                f32 scaleY = boundsHeight / sourceHeight;
                f32 scale = fminf(scaleX, scaleY);
                destination = AlignedRect(bounds, sourceWidth * scale, sourceHeight * scale, alignmentX, alignmentY);
            }
            else if (fit == ImageFit::Cover)
            {
                f32 boundsAspect = boundsWidth / boundsHeight;
                f32 sourceAspect = sourceWidth / sourceHeight;
                if (sourceAspect > boundsAspect)
                {
                    f32 croppedWidth = sourceHeight * boundsAspect;
                    f32 offset = (sourceWidth - croppedWidth) * alignmentX;
                    source.Left += offset;
                    source.Right = source.Left + croppedWidth;
                }
                else if (sourceAspect < boundsAspect)
                {
                    f32 croppedHeight = sourceWidth / boundsAspect;
                    f32 offset = (sourceHeight - croppedHeight) * alignmentY;
                    source.Top += offset;
                    source.Bottom = source.Top + croppedHeight;
                }
            }
            else if (fit == ImageFit::None)
            {
                destination = AlignedRect(bounds, sourceWidth, sourceHeight, alignmentX, alignmentY);
            }

            BorderRadius radius = element->Style.BorderRadius;
            Renderer::PushClipRect(content, radius.TopLeft, radius.TopRight, radius.BottomRight, radius.BottomLeft);
            if (data->Region.Width > 0.0f && data->Region.Height > 0.0f)
                Renderer::DrawImageRegion(data->Image, destination, Renderer::PartOf(data->Region, source), data->Sampling, data->Tint, data->Adjustments);
            else Renderer::DrawImage(data->Image, destination, source, data->Sampling, data->Tint, data->Adjustments);
            Renderer::PopClipRect();
        }
    }

    Json::Value ImageResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 8);
        constexpr const SChar* fits[] = { S("fill"), S("contain"), S("cover"), S("none"), S("scaleDown") };
        constexpr const SChar* alignments[] = { S("topLeft"), S("topCenter"), S("topRight"), S("middleLeft"), S("center"),
            S("middleRight"), S("bottomLeft"), S("bottomCenter"), S("bottomRight") };
        Json::ObjectSet(arena, &value, S("fit"), Json::MakeString(arena, fits[(u8)data.Fit]));
        Json::ObjectSet(arena, &value, S("alignment"), Json::MakeString(arena, alignments[(u8)data.Alignment]));
        Json::ObjectSet(arena, &value, S("sampling"), Json::MakeString(arena, data.Sampling == ::Image::Sampling::Nearest ? S("nearest") : S("linear")));
        Json::Value source = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &source, S("x"), Json::MakeNumber(data.Source.Left));
        Json::ObjectSet(arena, &source, S("y"), Json::MakeNumber(data.Source.Top));
        Json::ObjectSet(arena, &source, S("width"), Json::MakeNumber(data.Source.Right - data.Source.Left));
        Json::ObjectSet(arena, &source, S("height"), Json::MakeNumber(data.Source.Bottom - data.Source.Top));
        Json::ObjectSet(arena, &value, S("source"), source);
        Json::ObjectSet(arena, &value, S("tint"), CaptureColor(arena, data.Tint));
        const ::Image::Adjustments& a = data.Adjustments;
        Json::Value adjustments = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &adjustments, S("black"), Json::MakeNumber(a.Black));
        Json::ObjectSet(arena, &adjustments, S("white"), Json::MakeNumber(a.White));
        Json::ObjectSet(arena, &adjustments, S("midtones"), Json::MakeNumber(a.Midtones));
        Json::ObjectSet(arena, &adjustments, S("contrast"), Json::MakeNumber(a.Contrast));
        Json::ObjectSet(arena, &adjustments, S("saturation"), Json::MakeNumber(a.Saturation));
        Json::ObjectSet(arena, &value, S("adjustments"), adjustments);
        Json::Value region = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &region, S("centerX"), Json::MakeNumber(data.Region.CenterX));
        Json::ObjectSet(arena, &region, S("centerY"), Json::MakeNumber(data.Region.CenterY));
        Json::ObjectSet(arena, &region, S("width"), Json::MakeNumber(data.Region.Width));
        Json::ObjectSet(arena, &region, S("height"), Json::MakeNumber(data.Region.Height));
        Json::ObjectSet(arena, &region, S("angle"), Json::MakeNumber(data.Region.Angle));
        Json::ObjectSet(arena, &region, S("flipX"), Json::MakeBool(data.Region.FlipX));
        Json::ObjectSet(arena, &value, S("region"), region);
        return value;
    }

    ImageResult Image(const SChar* id, Image::Handle image, const ImageOptions& options)
    {
        Image::Info info = {};
        Rect32f source = {};
        if (Image::GetInfo(image, &info))
        {
            source = { 0.0f, 0.0f, (f32)info.Width, (f32)info.Height };
        }

        if (options._Source) source = *options._Source;

        Renderer::ImageRegion region = {};
        if (options._Region && options._Region->Width > 0.0f && options._Region->Height > 0.0f)
        {
            region = *options._Region;
            source = { 0.0f, 0.0f, region.Width, region.Height };
        }

        ElementOptions elementOptions = static_cast<const ElementOptions&>(options);
        elementOptions.Layout.Width = elementOptions.Layout.Width.Or(SizeFit());
        elementOptions.Layout.Height = elementOptions.Layout.Height.Or(SizeFit());
        elementOptions.Style.RenderBackground = RenderImage;
        elementOptions.Style.MeasureContent = MeasureImage;
        Element& element = MakeElement<ImageResult>(id, elementOptions);
        element.DataAs<ImageResult>() = { image, options._Fit, options._Alignment, options._Sampling, source,
            options._Tint.Or(Color(255, 255, 255, 255)), options._Adjustments, region };
        return MakeResult<ImageResult>(ResultFromElement(&element));
    }
}
