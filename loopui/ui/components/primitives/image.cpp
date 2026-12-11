#include "loopui/pch.h"
#include "loopui/ui/components/primitives/image.h"
#include "loopui/ui/components/internal/component.h"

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
            if (boundsWidth <= 0.0f || boundsHeight <= 0.0f) return;

            if (!data->Ready)
            {
                if (data->FallbackIcon || data->FallbackColor.A > 0)
                {
                    BorderRadius radius = element->Style.BorderRadius;
                    const Color bg = data->FallbackColor.A > 0 ? data->FallbackColor : Theme::GetColor(Theme::ColorToken::SurfaceSubtle);
                    Renderer::FillRect(content, bg, radius.TopLeft, radius.TopRight, radius.BottomRight, radius.BottomLeft);
                    if (data->FallbackIcon)
                    {
                        const f32 minDim = boundsWidth < boundsHeight ? boundsWidth : boundsHeight;
                        const u16 iconSize = (u16)max(12.0f, min(minDim * 0.4f, 48.0f));
                        Renderer::DrawIcon(data->FallbackIcon, content, Theme::GetColor(Theme::ColorToken::TextSecondary), iconSize);
                    }
                }
                return;
            }

            f32 sourceWidth = data->Source.Right - data->Source.Left;
            f32 sourceHeight = data->Source.Bottom - data->Source.Top;
            if (sourceWidth <= 0.0f || sourceHeight <= 0.0f)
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
            Renderer::DrawImage(data->Image, destination, source, data->Sampling, data->Tint);
            Renderer::PopClipRect();
        }
    }

    Json::Value ImageResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 6);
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
        Json::ObjectSet(arena, &value, S("ready"), Json::MakeBool(data.Ready));
        return value;
    }

    ImageResult Image(const SChar* id, Image::Handle image, const ImageOptions& options)
    {
        Image::Info info = {};
        Rect32f source = {};
        const bool infoOk = Image::GetInfo(image, &info);
        if (infoOk)
        {
            source = { 0.0f, 0.0f, (f32)info.Width, (f32)info.Height };
        }

        if (options._Source) source = *options._Source;
        const bool ready = Image::GetStatus(image) == Image::Status::Ready && source.Right > source.Left && source.Bottom > source.Top;

        ElementOptions elementOptions = options;
        elementOptions.Layout.Width = elementOptions.Layout.Width.Or(SizeFit());
        elementOptions.Layout.Height = elementOptions.Layout.Height.Or(SizeFit());
        elementOptions.Style.RenderBackground = RenderImage;
        elementOptions.Style.MeasureContent = MeasureImage;
        Element& element = MakeElement<ImageResult>(id, elementOptions);
        element.DataAs<ImageResult>() = { image, options._Fit, options._Alignment, options._Sampling, source,
            options._Tint.Or(Color(255, 255, 255, 255)), options._FallbackIcon, options._FallbackColor.Or(Color{}), ready };
        return MakeResult<ImageResult>(ResultFromElement(&element));
    }
}
