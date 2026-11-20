#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/icons/icons.h"
#include "loopui/platform/windowing/windowing.h"
#include "loopui/platform/renderer/types.h"
#include "loopui/platform/renderer/path.h"

namespace Renderer
{
    namespace Text
    {
        struct ShapedText;
    }

    struct FramePixels
    {
        u32 Width = 0;
        u32 Height = 0;
        u32 Stride = 0;
        byte* Pixels = nullptr;
    };

    struct Target;

    void Initialize(SArena* permanentArena);
    void Shutdown();
    bool RegisterFontData(const void* fontData, u32 fontDataSize);

    Target* CreateWindowTarget(Windowing::Handle window);
    Target* CreateTextureTarget();
    void DestroyTarget(Target* target);

    void BeginFrame(Target* target, Size32 size, f32 scale, Color clearColor);
    void EndFrame();
    void CancelFrame();

    FramePixels ReadTarget(Target* target, Rect32 region, SArena* arena);

    struct FrameTimings
    {
        f32 GpuMs = 0.0f;
        f32 WaitMs = 0.0f;
    };
    FrameTimings GetFrameTimings();

    void InvalidateTextRenderingParameters();
    void SetDefaultFont(const SChar* fontFamily, u16 fontSize);
    u32 GetDefaultFontGeneration();

    void FillRect(Rect32 rect, Color color, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0);
    void DrawRect(Rect32 rect, Color color, i16 strokeWidth = 1, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0);
    void DrawBorder(Rect32 rect, Color fill, Color borderColor, i16 bL, i16 bT, i16 bR, i16 bB, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0);
    void DrawMaterial(Rect32 rect, const MaterialStyle& desc, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0);
    void DrawShadow(Rect32 rect, const ShadowStyle& desc, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0, bool casterFillsCore = false);
    void FillGradient(Rect32 rect, const GradientStyle& gradient, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0);
    void FillEllipse(f32 centerX, f32 centerY, f32 radiusX, f32 radiusY, Color color);
    void DrawEllipse(f32 centerX, f32 centerY, f32 radiusX, f32 radiusY, Color color, f32 strokeWidth);
    void DrawPath(PathView path, const PathStyle& style);
    void DrawString(SString string, Rect32 rect, Color color, const SChar* fontFamily = nullptr, u16 fontSize = 0, TextAlign align = TextAlign::MiddleLeft, TextOverflow overflow = TextOverflow::Visible, u16 styleFlags = TextStyle_None);
    void DrawString(SString string, Rect32 rect, Color defaultColor, const TextColorRange* colorRanges, u32 rangeCount, const SChar* fontFamily = nullptr, u16 fontSize = 0, u16 styleFlags = TextStyle_None);
    void DrawString(SString string, Rect32 rect, Color defaultColor, const TextStyleRange* styleRanges, u32 rangeCount, const SChar* fontFamily = nullptr, u16 fontSize = 0);
    void DrawTextDecorations(Rect32 rect, Color color, const SChar* fontFamily = nullptr, u16 fontSize = 0, u16 styleFlags = TextStyle_None);
    void DrawIcon(Icons::Icon icon, Rect32 position, Color color, u16 fontSize = 0, TextAlign align = TextAlign::Center);

    FontMetrics MeasureFontMetrics(const SChar* fontFamily = nullptr, u16 fontSize = 0, u16 styleFlags = TextStyle_None);
    Size16 MeasureString(SString string, const SChar* fontFamily = nullptr, u16 fontSize = 0, u16 styleFlags = TextStyle_None);
    Size16 MeasureString(const SChar* chars, u32 length, const SChar* fontFamily = nullptr, u16 fontSize = 0, u16 styleFlags = TextStyle_None);
    InlineMetrics MeasureInlineText(SString string, const SChar* fontFamily = nullptr, u16 fontSize = 0, u16 styleFlags = TextStyle_None);
    InlineMetrics MeasureIcon(Icons::Icon icon, u16 fontSize = 0);
    u16 MeasureInlineLineHeight(const SChar* fontFamily = nullptr, u16 fontSize = 0, u16 styleFlags = TextStyle_None);
    InlineMetrics MeasureInlineFaceMetrics(const SChar* fontFamily = nullptr, u16 fontSize = 0, u16 styleFlags = TextStyle_None);

    u32 HitTestString(SString string, f32 relativeX, const SChar* fontFamily = nullptr, u16 fontSize = 0, u16 styleFlags = TextStyle_None);
    u32 HitTestString(const SChar* chars, u32 length, f32 relativeX, const SChar* fontFamily = nullptr, u16 fontSize = 0, u16 styleFlags = TextStyle_None);
    void MeasureCaretOffsets(SString string, const u32* positions, u32 positionCount, f32* outWidths, const SChar* fontFamily = nullptr, u16 fontSize = 0, u16 styleFlags = TextStyle_None);
    void MeasureCaretOffsets(const SChar* chars, u32 length, const u32* positions, u32 positionCount, f32* outWidths, const SChar* fontFamily = nullptr, u16 fontSize = 0, u16 styleFlags = TextStyle_None);

    void PushClipRect(Rect32 rect, u16 crTL = 0, u16 crTR = 0, u16 crBR = 0, u16 crBL = 0);
    void PopClipRect();
    bool LogicalRectIntersectsCurrentClip(f32 x, f32 y, f32 w, f32 h);

    void PushOpacity(f32 opacity);
    void PopOpacity();

    void PushMatrix(Matrix3x2 matrix);
    void PopMatrix();

    void DrawImage(Image::Handle image, Rect32f destination, Image::Sampling sampling = Image::Sampling::Linear, Color tint = Color(255, 255, 255, 255));
    void DrawImage(Image::Handle image, Rect32f destination, Rect32f source, Image::Sampling sampling = Image::Sampling::Linear, Color tint = Color(255, 255, 255, 255));
}
