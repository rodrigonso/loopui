#include "loopui/pch.h"
#include "loopui/platform/renderer/renderer.h"

#include "loopui/platform/renderer/internal/image_cache.h"

namespace Renderer
{
    namespace
    {
        bool PrepareImageUV(DrawInstance& quad, Rect32f destination, const Image::Info& info, const ImageDrawOptions& options)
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

            const Rect32f& source = *options.Source;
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

        bool PrepareImageGeometry(DrawInstance& quad, Rect32f destination)
        {
            // Images retain fractional physical coordinates regardless of UI pixel snapping.
            PreparedPhysicalRect bounds;
            if (!PreparePhysicalRectForDraw(destination.Left, destination.Top, destination.Right - destination.Left,
                    destination.Bottom - destination.Top, &bounds, false))
                return false;

            quad.PosX = bounds.X;
            quad.PosY = bounds.Y;
            quad.SizeW = bounds.W;
            quad.SizeH = bounds.H;
            quad.ClipIndex = DrawListResolveClip(bounds.X, bounds.Y, bounds.W, bounds.H);
            return true;
        }
    }

    void DrawImage(Image::Handle image, Rect32f destination, const ImageDrawOptions& options)
    {
        S_FAIL_IF(options.Source && options.Repeat, S("An image cannot specify both Source and Repeat"));
        const Image::Info info = Image::GetInfo(image);
        if (info.Status == Image::Status::Invalid) return;

        DrawInstance quad = {};
        quad.Flags = (u32)ShadingType::Textured;
        if (!PrepareImageUV(quad, destination, info, options) || !PrepareImageGeometry(quad, destination)) return;

        TextureHandle texture = GetImageTexture(image, info.Revision);
        if (!texture) return;
        quad.Color = PackPremulColor(options.Tint, g_frameState->CurrentOpacity);
        *DrawListPushQuad(texture, quad.ClipIndex) = quad;
    }
}
