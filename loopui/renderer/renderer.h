#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sstring.h"
#include "loopui/renderer/image.h"
#include "loopui/renderer/icons/icons.h"
#include "loopui/renderer/types.h"
#include "loopui/renderer/path.h"

namespace Renderer
{
    bool RegisterFontData(const void* fontData, u32 fontDataSize);

    void SetDefaultFont(Font::Family fontFamily, u16 fontSize);
    u32 GetDefaultFontGeneration();
    u32 GetFontMetricsGeneration();

    void FillRect(Physical::Rect rect, Color color, Physical::Corners radii = {});
    void DrawRect(Physical::Rect rect, Color color, u16 strokeWidth = 1, Physical::Corners radii = {});
    void DrawBorder(Physical::Rect rect, Color fill, Color borderColor, Physical::Edges widths, Physical::Corners radii = {});
    void DrawShadow(Physical::Rect rect, const ShadowStyle& desc, Physical::Corners radii = {}, bool casterFillsCore = false);
    void FillGradient(Physical::Rect rect, const GradientStyle& gradient, Physical::Corners radii = {});
    void FillEllipse(f32 centerX, f32 centerY, f32 radiusX, f32 radiusY, Color color);
    void DrawEllipse(f32 centerX, f32 centerY, f32 radiusX, f32 radiusY, Color color, f32 strokeWidth);
    void DrawRingArc(f32 centerX, f32 centerY, f32 radius, f32 strokeWidth, f32 startRadians, f32 sweepRadians, Color color, Color track);
    void DrawPath(PathView path, const PathStyle& style);
    void DrawString(SString string, Physical::Rect rect, Color color, FontSpec font = {}, TextAlign align = TextAlign::MiddleLeft, TextOverflow overflow = TextOverflow::Visible, u8 decorations = TextDecoration_None, Opt<Color> decorationColor = {}, f32 decorationThickness = 0.0f);
    void DrawString(SString string, Physical::Rect rect, Color defaultColor, const TextSpan* spans, u32 spanCount, FontSpec font = {}, TextAlign align = TextAlign::MiddleLeft, TextOverflow overflow = TextOverflow::Visible, u8 decorations = TextDecoration_None, Opt<Color> decorationColor = {}, f32 decorationThickness = 0.0f);
    void DrawIcon(Icons::Icon icon, Physical::Rect position, Color color, u16 fontSize = 0, TextAlign align = TextAlign::Center);

    FontMetrics MeasureFontMetrics(FontSpec font = {});
    Physical::Size MeasureString(SString string, FontSpec font = {});
    Physical::Size MeasureString(const SChar* chars, u32 length, FontSpec font = {});
    InlineMetrics MeasureInlineText(SString string, FontSpec font = {});
    InlineMetrics MeasureIcon(Icons::Icon icon, u16 fontSize = 0);
    u16 MeasureInlineLineHeight(FontSpec font = {});
    InlineMetrics MeasureInlineFaceMetrics(FontSpec font = {});

    void PushClipRect(Physical::Rect rect, Physical::Corners radii = {});
    void PushFadeClipRect(Physical::Rect rect, u16 fadeLeft, u16 fadeRight);
    void PopClipRect();
    bool RectIntersectsCurrentClip(f32 x, f32 y, f32 w, f32 h);

    void PushOpacity(f32 opacity);
    void PopOpacity();

    void PushMatrix(Matrix3x2 matrix);
    void PopMatrix();

    struct ImageTile
    {
        f32 OriginX, OriginY;
        f32 Width, Height;
    };

    void DrawShader(Shader shader, Physical::Rect rect, const ShaderContext& context = {});
    void DrawBackdropShader(Shader shader, Physical::Rect rect, const ShaderContext& context = {});

    struct ImageDrawOptions
    {
        Opt<Physical::RectF> Source = {};
        Image::Sampling Sampling = Image::Sampling::Linear;
        Color Tint = Color(255, 255, 255);
        Opt<ImageTile> Repeat = {};
        Renderer::Shader Shader = {};
        ShaderContext Context = {};
    };

    void DrawImage(Image::Handle image, Physical::RectF destination, const ImageDrawOptions& options = {});
}
