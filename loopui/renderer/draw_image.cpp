#include "loopui/pch_platform.h"
#include "loopui/renderer/renderer.h"

#include "loopui/renderer/internal/image_cache.h"
#include "loopui/renderer/internal/shader.h"

namespace Renderer
{
    namespace
    {
        bool PrepareImageUV(DrawInstance& quad, Physical::RectF destination, const Image::Info& info, const ImageDrawOptions& options)
        {
            if (options.Repeat)
            {
                const ImageTile& tile = *options.Repeat;
                const f32 width = destination.Right - destination.Left;
                const f32 height = destination.Bottom - destination.Top;
                if (width <= 0 || height <= 0 || tile.Width <= 0 || tile.Height <= 0) return false;

                quad.TexX = (destination.Left - tile.OriginX) / tile.Width;
                quad.TexY = (destination.Top - tile.OriginY) / tile.Height;
                quad.TexW = width / tile.Width;
                quad.TexH = height / tile.Height;
                quad.Flags |= LoopUIDrawFlagImageRepeat;
                return true;
            }

            if (options.Sampling == Image::Sampling::Linear) quad.Flags |= LoopUIDrawFlagImageLinear;
            if (!options.Source)
            {
                quad.TexW = quad.TexH = 1.0f;
                return true;
            }

            const Physical::RectF& source = *options.Source;
            const f32 left = fmaxf(0.0f, source.Left);
            const f32 top = fmaxf(0.0f, source.Top);
            const f32 right = fminf(source.Right, (f32)info.Width);
            const f32 bottom = fminf(source.Bottom, (f32)info.Height);
            if (right <= left || bottom <= top) return false;

            quad.TexX = left / info.Width;
            quad.TexY = top / info.Height;
            quad.TexW = (right - left) / info.Width;
            quad.TexH = (bottom - top) / info.Height;
            return true;
        }
    }

    void DrawImage(Image::Handle image, Physical::RectF destination, const ImageDrawOptions& options)
    {
        S_FAIL_IF(options.Source && options.Repeat, S("An image cannot specify both Source and Repeat"));
        const Image::Info info = Image::GetInfo(image);
        if (info.Status == Image::Status::Invalid) return;

        DrawInstance quad = {};
        quad.Flags = (u32)ShadingType::Textured;
        if (!PrepareImageUV(quad, destination, info, options) || !PrepareSurfaceQuad(quad, destination, options.Tint)) return;

        TextureHandle texture = GetImageTexture(image);
        if (!texture) return;
        if (options.Shader)
        {
            RecordShader(options.Shader, quad, options.Context, texture, false);
            return;
        }
        *DrawListPushQuad(texture, quad.ClipIndex) = quad;
    }
}
