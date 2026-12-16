#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/icons/icons.h"
#include "loopui/platform/renderer/types.h"
#include "loopui/platform/renderer/path.h"
#include "loopui/platform/renderer/shader.h"

namespace Renderer
{
    bool RegisterFontData(const void* fontData, u32 fontDataSize);

    void SetDefaultFont(Font::Family fontFamily, u16 fontSize);
    u32 GetDefaultFontGeneration();
    u32 GetFontMetricsGeneration();

    void FillRect(Rect32 rect, Color color, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0);
    void DrawRect(Rect32 rect, Color color, i16 strokeWidth = 1, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0);
    void DrawBorder(Rect32 rect, Color fill, Color borderColor, i16 bL, i16 bT, i16 bR, i16 bB, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0);
    void DrawMaterial(Rect32 rect, const MaterialStyle& desc, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0);
    void DrawShadow(Rect32 rect, const ShadowStyle& desc, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0, bool casterFillsCore = false);
    void FillGradient(Rect32 rect, const GradientStyle& gradient, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0);
    void FillEllipse(f32 centerX, f32 centerY, f32 radiusX, f32 radiusY, Color color);
    void DrawEllipse(f32 centerX, f32 centerY, f32 radiusX, f32 radiusY, Color color, f32 strokeWidth);
    void DrawRingArc(f32 centerX, f32 centerY, f32 radius, f32 strokeWidth, f32 startRadians, f32 sweepRadians, Color color, Color track);
    void DrawPath(PathView path, const PathStyle& style);
    void DrawString(SString string, Rect32 rect, Color color, FontSpec font = {}, TextAlign align = TextAlign::MiddleLeft, TextOverflow overflow = TextOverflow::Visible, u8 decorations = TextDecoration_None, Opt<Color> decorationColor = {}, f32 decorationThickness = 0.0f);
    void DrawString(SString string, Rect32 rect, Color defaultColor, const TextSpan* spans, u32 spanCount, FontSpec font = {}, TextAlign align = TextAlign::MiddleLeft, TextOverflow overflow = TextOverflow::Visible, u8 decorations = TextDecoration_None, Opt<Color> decorationColor = {}, f32 decorationThickness = 0.0f);
    void DrawIcon(Icons::Icon icon, Rect32 position, Color color, u16 fontSize = 0, TextAlign align = TextAlign::Center);

    FontMetrics MeasureFontMetrics(FontSpec font = {});
    Size16 MeasureString(SString string, FontSpec font = {});
    Size16 MeasureString(const SChar* chars, u32 length, FontSpec font = {});
    InlineMetrics MeasureInlineText(SString string, FontSpec font = {});
    InlineMetrics MeasureIcon(Icons::Icon icon, u16 fontSize = 0);
    u16 MeasureInlineLineHeight(FontSpec font = {});
    InlineMetrics MeasureInlineFaceMetrics(FontSpec font = {});

    void PushClipRect(Rect32 rect, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0);
    void PopClipRect();
    bool LogicalRectIntersectsCurrentClip(f32 x, f32 y, f32 w, f32 h);

    void PushOpacity(f32 opacity);
    void PopOpacity();

    void PushMatrix(Matrix3x2 matrix);
    void PopMatrix();

    struct ImageTile
    {
        f32 OriginX, OriginY;
        f32 Width, Height;
    };

    struct ShaderContext
    {
        f32 PointerX = 0;
        f32 PointerY = 0;
        f32 Time = 0;
        f32 Delta = 0;
        f32 Hover = 0;
    };

    void DrawShader(GPU::Shader shader, Rect32 rect, const ShaderContext& context = {});
    void DrawBackdropShader(GPU::Shader shader, Rect32 rect, const ShaderContext& context = {});

    struct ImageDrawOptions
    {
        Opt<Rect32f> Source = {};
        Image::Sampling Sampling = Image::Sampling::Linear;
        Color Tint = Color(255, 255, 255);
        // Repeats the whole image with point sampling, instead of sampling a source rectangle.
        Opt<ImageTile> Repeat = {};
        GPU::Shader Shader = {};
        ShaderContext Context = {};
    };

    void DrawImage(Image::Handle image, Rect32f destination, const ImageDrawOptions& options = {});
}
