#pragma once
#include "loopui/platform/image/image.h"
#include "loopui/ui/ui.h"

namespace UI
{
    enum class ImageFit : u8
    {
        Fill,
        Contain,
        Cover,
        None,
        ScaleDown,
    };

    enum class ImageAlignment : u8
    {
        TopLeft,
        TopCenter,
        TopRight,
        MiddleLeft,
        Center,
        MiddleRight,
        BottomLeft,
        BottomCenter,
        BottomRight,
    };

    struct ImageOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(ImageOptions)
        S_UI_PLACE_BUILDERS(ImageOptions)
        S_UI_SURFACE_BUILDERS(ImageOptions)
        S_UI_INTERACTION_BUILDERS(ImageOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        S_UI_NO_SIZE_BUILDERS

        ImageFit _Fit = ImageFit::Contain;
        ImageAlignment _Alignment = ImageAlignment::Center;
        Image::Sampling _Sampling = Image::Sampling::Linear;
        Opt<Rect32f> _Source = {};
        Opt<Color> _Tint = {};

        ImageOptions& Fit(ImageFit fit)
        {
            _Fit = fit;
            return *this;
        }
        ImageOptions& Alignment(ImageAlignment alignment)
        {
            _Alignment = alignment;
            return *this;
        }
        ImageOptions& Sampling(Image::Sampling sampling)
        {
            _Sampling = sampling;
            return *this;
        }
        ImageOptions& Source(Rect32f source)
        {
            _Source = source;
            return *this;
        }
        ImageOptions& Tint(Color tint)
        {
            _Tint = tint;
            return *this;
        }
    };

    struct ImageResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("image");
        struct Data
        {
            ::Image::Handle Image = {};
            ImageFit Fit = ImageFit::Contain;
            ImageAlignment Alignment = ImageAlignment::Center;
            ::Image::Sampling Sampling = ::Image::Sampling::Linear;
            Rect32f Source = {};
            Color Tint = Color(255, 255, 255, 255);
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    ImageResult Image(const SChar* id, Image::Handle image, const ImageOptions& options = {});
}
