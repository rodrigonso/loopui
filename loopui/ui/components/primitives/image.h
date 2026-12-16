#pragma once
#include "loopui/platform/image/image.h"
#include "loopui/platform/icons/icons.h"
#include "loopui/platform/renderer/renderer.h"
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

    struct ImageOptions : OptionsBase<ImageOptions, OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Interaction>
    {
        ImageFit _Fit = ImageFit::Contain;
        ImageAlignment _Alignment = ImageAlignment::Center;
        Renderer::ImageDrawOptions _Draw = {};
        Icons::Icon _FallbackIcon = {};
        Color _FallbackColor = {};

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
            _Draw.Sampling = sampling;
            return *this;
        }
        ImageOptions& Source(Rect32f source)
        {
            _Draw.Source = source;
            return *this;
        }
        ImageOptions& Tint(Color tint)
        {
            _Draw.Tint = tint;
            return *this;
        }
        ImageOptions& Transform(Matrix3x2 transform)
        {
            _Draw.Transform = transform;
            return *this;
        }
        ImageOptions& Shader(Renderer::ImageShader shader, Renderer::ImageShaderParams params = {})
        {
            _Draw.Effect = { shader, params };
            return *this;
        }
        ImageOptions& FallbackIcon(Icons::Icon icon)
        {
            _FallbackIcon = icon;
            return *this;
        }
        ImageOptions& FallbackColor(Color color)
        {
            _FallbackColor = color;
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
            Renderer::ImageDrawOptions Draw = {};
            Icons::Icon FallbackIcon = {};
            Color FallbackColor = {};
            bool Ready = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    ImageResult Image(const SChar* id, Image::Handle image, const ImageOptions& options = {});
}
