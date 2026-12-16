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

        bool PrepareImageGeometry(DrawInstance& quad, Rect32f destination, Matrix3x2 transform)
        {
            const f32 width = destination.Right - destination.Left;
            const f32 height = destination.Bottom - destination.Top;
            if (width <= 0 || height <= 0) return false;
            if (!IsTranslationOnly(transform))
            {
                const f32 cx = destination.Left + width * 0.5f;
                const f32 cy = destination.Top + height * 0.5f;
                transform = Matrix3x2::Translation(-cx, -cy) * transform * Matrix3x2::Translation(cx, cy);
            }
            const Matrix3x2& parent = g_frameState->CurrentTransform;
            const Matrix3x2 m = transform == Matrix3x2{} ? parent : transform * parent;
            if (m.M11 * m.M22 == m.M12 * m.M21) return false;

            const f32 dpi = g_frameState->DpiScale;
            TransformPoint(destination.Left, destination.Top, m, quad.PosX, quad.PosY);
            quad.PosX *= dpi;
            quad.PosY *= dpi;
            quad.SizeW = width * m.M11 * dpi;
            quad.SizeH = height * m.M22 * dpi;
            const f32 skewX = height * m.M21 * dpi;
            const f32 skewY = width * m.M12 * dpi;
            quad.CornerRadii[0] = skewX;
            quad.CornerRadii[1] = skewY;

            const f32 x = quad.PosX + fminf(0, quad.SizeW) + fminf(0, skewX);
            const f32 y = quad.PosY + fminf(0, quad.SizeH) + fminf(0, skewY);
            const f32 w = fabsf(quad.SizeW) + fabsf(skewX);
            const f32 h = fabsf(quad.SizeH) + fabsf(skewY);
            if (!isfinite(x) || !isfinite(y) || !isfinite(w) || !isfinite(h)) return false;
            if (!PhysicalRectIntersectsCurrentClip(x, y, w, h)) return false;
            quad.ClipIndex = DrawListResolveClip(x, y, w, h);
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
        if (!PrepareImageUV(quad, destination, info, options) || !PrepareImageGeometry(quad, destination, options.Transform)) return;

        TextureHandle texture = GetImageTexture(image, info.Revision);
        if (!texture) return;
        quad.Color = PackPremulColor(options.Tint, g_frameState->CurrentOpacity);
        DrawList& dl = g_frameState->DrawList;
        const ImageEffect* effect = options.Effect.Shader.Data ? &options.Effect : nullptr;
        DrawListBatchQuad(&dl, texture, nullptr, effect ? QuadMode::ImageEffect : QuadMode::Standard, effect);
        SArray_Push(&dl.Instances, quad);
    }
}
