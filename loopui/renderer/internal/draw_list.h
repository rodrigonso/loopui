#pragma once

#include <type_traits>

#include "loopui/core/perf_internal.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/sarray.h"
#include "loopui/core/utils.h"
#include "loopui/renderer/path_internal.h"
#include "loopui/renderer/internal/glyph_atlas.h"
#include "loopui/renderer/internal/shader_abi.h"
#include "loopui/renderer/types.h"
#include "loopui/renderer/types_internal.h"

namespace Renderer
{
    inline constexpr u8 c_maxClipDepth = LoopUIMaxClipDepth;
    inline constexpr u8 c_maxTransformDepth = 32;
    inline constexpr u8 c_maxOpacityDepth = 16;

    using TextureHandle = void*;

    using DrawInstance = LoopUIDrawInstance;
    using ClipData = LoopUIClip;

    enum class ShadingType : u8
    {
        SolidRect = LoopUIShadingTypeSolidRect,
        StrokedRect = LoopUIShadingTypeStrokedRect,
        GlyphGrayscale = LoopUIShadingTypeGlyphGrayscale,
        Textured = LoopUIShadingTypeTextured,
        Ellipse = LoopUIShadingTypeEllipse,
        StrokedEllipse = LoopUIShadingTypeStrokedEllipse,
        Shadow = LoopUIShadingTypeShadow,
        LinearGradient = LoopUIShadingTypeLinearGradient,
        ColorGlyph = LoopUIShadingTypeColorGlyph,
        GlyphClearType = LoopUIShadingTypeGlyphClearType,
        AsymmetricBorder = LoopUIShadingTypeAsymmetricBorder,
    };

    struct ClipEntry
    {
        Rect32 ScissorRect;
        u32 ClipIndex = 0;
        u32 UnmaskedClipIndex = 0;
    };

    enum class DrawCommandKind : u8
    {
        Quads,
        Paths,
        Shader,
    };

    enum class QuadMode : u8
    {
        Standard,
        Opaque,
        FlatAlpha,
        Ring,
    };

    struct ShaderSurface
    {
        TextureHandle Texture = nullptr;
        void* Attachment = nullptr;
        Size32 Size = {};
        u32 Frame = 0;
        ShaderFormat Format = ShaderFormat::BGRA8;
        bool Busy = false;

        static Size32 FitSize(f32 width, f32 height, u32 limit, ShaderOutput& output);

        bool Matches(Size32 size, ShaderFormat format) const
        {
            return Format == format && Size.Width == size.Width && Size.Height == size.Height;
        }

        u64 PixelCount() const { return (u64)Size.Width * Size.Height; }
        u64 ByteSize() const { return PixelCount() * (Format == ShaderFormat::RGBA16Float ? 8 : 4); }
    };

    struct ShaderPass
    {
        static constexpr u32 c_maxInputs = 4;
        static constexpr u32 c_maxParamSlots = 253;

        const Internal::ShaderProgram* Program = nullptr;
        ShaderSurface* Output = nullptr;
        TextureHandle Inputs[c_maxInputs] = {};
        u32 InputCount = 0;
        u32 UniformSlots = 0;
        u8 ImageInputs = 0;
        bool Backdrop = false;
        bool Feedback = false;
        bool Batchable = false;

        bool Matches(const ShaderPass& other) const
        {
            if (Program->Key != other.Program->Key || UniformSlots != other.UniformSlots || InputCount != other.InputCount) return false;
            for (u32 i = 0; i < InputCount; ++i)
                if (Inputs[i] != other.Inputs[i]) return false;
            return true;
        }
    };

    struct DrawCommand
    {
        DrawCommandKind Kind = DrawCommandKind::Quads;
        QuadMode Mode = QuadMode::Standard;
        bool AdaptiveGlyphs = false;
        u32 Start = 0;
        u32 Count = 0;
        union
        {
            TextureHandle Texture = nullptr;
            const ShaderPass* Pass;
        };
        TextureHandle GlyphTexture = nullptr;
    };

    enum class TextAntialiasing : u8 { Grayscale, ClearType, Adaptive };

    u32 DrawBufferCapacity(u32 current, u32 required, u32 minimum, bool shrinkPending, u32 peak);

    template <typename T> struct DrawArray : SArray<T>
    {
        DrawArray() = default;
        explicit DrawArray(u32 minimum, const char* name = "draw list") : SArray<T>(SArray_MakeOwned<T>(minimum, name)), Minimum(minimum) {}

        u32 Minimum = 0;
        u32 Peak = 0;
        u32 ShrinkPeak = 0;

        void Clear()
        {
            Peak = LoopUI::Max(Peak, this->Count);
            SArray_Clear(this);
        }

        u32 NextCapacity(u32 current, bool shrink) const
        {
            return DrawBufferCapacity(current, this->Count, Minimum, shrink, ShrinkPeak);
        }
    };

    enum class ShrinkAction : u8 { None, Reset, Trim };

    struct DrawList
    {
        DrawArray<DrawInstance> Instances{ 1024 };
        DrawArray<ClipData> Clips{ 256 };
        DrawArray<LoopUIShaderSlot> ShaderSlots{};
        DrawArray<PathInternal::MeshVertex> PathVertices{ 2048 };
        DrawArray<u32> PathIndices{ 4096 };
        DrawArray<DrawCommand> Commands{ 128 };
        DrawArray<TextureHandle> RetainedTextures{ 128 };

        ClipEntry ClipStack[c_maxClipDepth];
        u8 ClipDepth = 0;
        u32 ClipOverflow = 0;

        TextAntialiasing Antialiasing = TextAntialiasing::Grayscale;
        Internal::OpaqueFillRange OpaqueFill = {};
        Internal::BackdropScope* Backdrop = nullptr;
    };

    struct FrameState
    {
        SArena* PermanentArena = nullptr;
        SArena* FrameArena = nullptr;
        SArena* PathScratchArena = nullptr;

        f32 DpiScale = 1.0f;
        u32 FrameCounter = 0;
        bool Recording = false;
        bool TargetReady = false;
        bool SupportsRGB10A2 = false;
        Size32 CurrentFrameSize = {};
        f32 ClearColor[4] = {};

        Font::Family DefaultFontFamily = Font::SystemUI;
        u16 DefaultFontSize = 0;
        u32 DefaultFontGeneration = 0;

        DrawList DrawList = {};

        Matrix3x2 TransformStack[c_maxTransformDepth] = {};
        u8 TransformDepth = 0;
        Matrix3x2 CurrentTransform = {};

        f32 OpacityStack[c_maxOpacityDepth] = {};
        u8 OpacityDepth = 0;
        f32 CurrentOpacity = 1.0f;

        bool CurrentPixelSnapping = true;

        static constexpr u32 c_shrinkCooldownFrames = 120;
        u32 ShrinkMaxWidth = 0;
        u32 ShrinkMaxHeight = 0;
        u32 ShrinkStableFrames = 0;
        ShrinkAction Shrink = ShrinkAction::None;
    };

    static_assert(std::is_trivially_destructible_v<FrameState>);

    inline FrameState* g_frameState = nullptr;

    inline f32 PhysicalLengthScale() { return g_frameState->DpiScale * fabsf(g_frameState->CurrentTransform.M11); }

    inline bool PhysicalCornerRadii(f32 (&out)[4], Corners radii, f32 width, f32 height)
    {
        const f32 scale = PhysicalLengthScale();
        const f32 limit = fmaxf(0.0f, 0.5f * fminf(width, height));
        out[0] = fminf(radii.TopLeft * scale, limit);
        out[1] = fminf(radii.TopRight * scale, limit);
        out[2] = fminf(radii.BottomRight * scale, limit);
        out[3] = fminf(radii.BottomLeft * scale, limit);
        return out[0] > 0 || out[1] > 0 || out[2] > 0 || out[3] > 0;
    }

    inline void CountShaderPasses(const DrawList& list, const DrawCommand& command)
    {
        const auto& pass = *command.Pass;
        if (!pass.Program)
        {
            if (pass.Output) Perf::Count(Perf::Counter::ShaderSnapshots);
            return;
        }
        u64 pixels = 0;
        const auto* quads = list.Instances.Data + command.Start;
        for (u32 i = 0; i < command.Count; ++i)
            pixels += pass.Output ? pass.Output->PixelCount() : (u64)ceilf(quads[i].SizeW) * (u64)ceilf(quads[i].SizeH);
        Perf::Count(Perf::Counter::ShaderPasses, command.Count);
        Perf::Count(Perf::Counter::ShaderPixels, pixels);
    }

    template <typename Quads, typename Paths>
    void ReplayDrawList(const DrawList& list, TextureHandle backdrop, const Quads& drawQuads, const Paths& drawPaths)
    {
        const bool count = Perf::IsEnabled();
        if (count)
        {
            Perf::Count(Perf::Counter::DrawCalls, list.Commands.Count);
            Perf::Count(Perf::Counter::DrawInstances, list.Instances.Count);
            Perf::Count(Perf::Counter::DrawPathTriangles, list.PathIndices.Count / 3);
        }
        for (u32 i = 0; i < list.Commands.Count; ++i)
        {
            const auto& command = list.Commands.Data[i];
            switch (command.Kind)
            {
            case DrawCommandKind::Paths: drawPaths(command); break;
            case DrawCommandKind::Quads: drawQuads(command, command.Texture, nullptr); break;
            case DrawCommandKind::Shader:
            {
                if (count) CountShaderPasses(list, command);
                const auto& pass = *command.Pass;
                // Copies use the ordinary quad texture slot. Programs bind their own inputs.
                const auto texture = pass.Program ? nullptr : (pass.Backdrop ? backdrop : pass.Inputs[0]);
                drawQuads(command, texture, &pass);
                break;
            }
            }
        }
    }

    namespace Backend
    {
        TextureHandle RetainTexture(TextureHandle texture);
        void ReleaseTexture(TextureHandle* retained);
    }

    inline TextureHandle DrawListRetainTexture(DrawList& dl, TextureHandle texture)
    {
        SArray_Push(&dl.RetainedTextures, Backend::RetainTexture(texture));
        return texture;
    }

    inline u32 PackColor(Color c) { return ((u32)c.R << 24) | ((u32)c.G << 16) | ((u32)c.B << 8) | c.A; }

    inline u32 PackPremulColor(Color c, f32 opacity)
    {
        f32 a = (f32)c.A / 255.0f * opacity;
        return PackColor({ (u8)(c.R * a), (u8)(c.G * a), (u8)(c.B * a), (u8)(c.A * opacity) });
    }

    inline u32 PackGlyphColor(Color c, f32 opacity) { return PackColor({ c.R, c.G, c.B, (u8)(c.A * opacity) }); }

    struct PreparedPhysicalRect
    {
        f32 X, Y, W, H;
    };

    inline bool PhysicalRectIntersectsClip(const ClipEntry& clip, f32 x, f32 y, f32 w, f32 h)
    {
        f32 left = fminf(x, x + w);
        f32 top = fminf(y, y + h);
        f32 right = fmaxf(x, x + w);
        f32 bottom = fmaxf(y, y + h);
        if (left >= right || top >= bottom) return false;

        return left < (f32)clip.ScissorRect.Right && right > (f32)clip.ScissorRect.Left && top < (f32)clip.ScissorRect.Bottom
               && bottom > (f32)clip.ScissorRect.Top;
    }

    inline bool PhysicalRectIntersectsCurrentClip(f32 x, f32 y, f32 w, f32 h)
    {
        const DrawList& dl = g_frameState->DrawList;
        const ClipEntry& clip = dl.ClipStack[dl.ClipDepth - 1];
        return PhysicalRectIntersectsClip(clip, x, y, w, h);
    }

    inline bool LogicalHorizontalRangeInsideClip(const ClipEntry& clip, f32 logicalA, f32 logicalB)
    {
        if (!IsTranslationOnly(g_frameState->CurrentTransform)) return false;
        f32 physicalA = (logicalA + g_frameState->CurrentTransform.M31) * g_frameState->DpiScale;
        f32 physicalB = (logicalB + g_frameState->CurrentTransform.M31) * g_frameState->DpiScale;
        const f32 left = LoopUI::Min(physicalA, physicalB);
        const f32 right = LoopUI::Max(physicalA, physicalB);
        return left >= (f32)clip.ScissorRect.Left && right <= (f32)clip.ScissorRect.Right;
    }

    inline bool LogicalHorizontalRangeIntersectsClip(const ClipEntry& clip, f32 logicalA, f32 logicalB)
    {
        if (!IsTranslationOnly(g_frameState->CurrentTransform)) return true;
        f32 physicalA = (logicalA + g_frameState->CurrentTransform.M31) * g_frameState->DpiScale;
        f32 physicalB = (logicalB + g_frameState->CurrentTransform.M31) * g_frameState->DpiScale;
        const f32 left = LoopUI::Min(physicalA, physicalB);
        const f32 right = LoopUI::Max(physicalA, physicalB);
        return right > (f32)clip.ScissorRect.Left && left < (f32)clip.ScissorRect.Right;
    }

    inline bool LogicalVerticalRangeInsideClip(const ClipEntry& clip, f32 logicalTop, f32 logicalBottom)
    {
        if (!IsTranslationOnly(g_frameState->CurrentTransform)) return false;
        f32 physicalA = (logicalTop + g_frameState->CurrentTransform.M32) * g_frameState->DpiScale;
        f32 physicalB = (logicalBottom + g_frameState->CurrentTransform.M32) * g_frameState->DpiScale;
        const f32 top = LoopUI::Min(physicalA, physicalB);
        const f32 bottom = LoopUI::Max(physicalA, physicalB);
        return top >= (f32)clip.ScissorRect.Top && bottom <= (f32)clip.ScissorRect.Bottom;
    }

    inline bool LogicalVerticalRangeIntersectsClip(const ClipEntry& clip, f32 logicalTop, f32 logicalBottom)
    {
        if (!IsTranslationOnly(g_frameState->CurrentTransform)) return true;
        f32 physicalA = (logicalTop + g_frameState->CurrentTransform.M32) * g_frameState->DpiScale;
        f32 physicalB = (logicalBottom + g_frameState->CurrentTransform.M32) * g_frameState->DpiScale;
        const f32 top = LoopUI::Min(physicalA, physicalB);
        const f32 bottom = LoopUI::Max(physicalA, physicalB);
        return bottom > (f32)clip.ScissorRect.Top && top < (f32)clip.ScissorRect.Bottom;
    }

    inline bool ShouldSnapToPixelGrid()
    {
        return g_frameState->CurrentPixelSnapping && IsTranslationOnly(g_frameState->CurrentTransform);
    }

    inline bool PreparePhysicalRectForDraw(f32 logicalX, f32 logicalY, f32 logicalW, f32 logicalH, PreparedPhysicalRect* out, bool snap,
        f32 cullExpand = 0.0f)
    {
        f32 txX, txY, txW, txH;
        TransformRect(logicalX, logicalY, logicalW, logicalH, g_frameState->CurrentTransform, txX, txY, txW, txH);

        f32 dpi = g_frameState->DpiScale;
        PreparedPhysicalRect prepared = { txX * dpi, txY * dpi, txW * dpi, txH * dpi };
        if (snap)
        {
            f32 left = SnapPhysical(prepared.X);
            f32 top = SnapPhysical(prepared.Y);
            f32 right = SnapPhysical(prepared.X + prepared.W);
            f32 bottom = SnapPhysical(prepared.Y + prepared.H);
            prepared = { left, top, right - left, bottom - top };
        }
        if (cullExpand > 0.0f)
        {
            if (prepared.W <= 0.0f || prepared.H <= 0.0f) return false;
            if (!PhysicalRectIntersectsCurrentClip(prepared.X - cullExpand, prepared.Y - cullExpand, prepared.W + 2.0f * cullExpand,
                    prepared.H + 2.0f * cullExpand))
                return false;
        }
        else if (!PhysicalRectIntersectsCurrentClip(prepared.X, prepared.Y, prepared.W, prepared.H))
        {
            return false;
        }

        *out = prepared;
        return true;
    }

    inline const ClipEntry& DrawListCurrentClip()
    {
        const DrawList& dl = g_frameState->DrawList;
        return dl.ClipStack[dl.ClipDepth - 1];
    }

    inline Rect32f PhysicalBounds(Rect32 rect)
    {
        return { (f32)rect.Left, (f32)rect.Top, (f32)rect.Right, (f32)rect.Bottom };
    }

    inline void DrawListRecordFill(u32 start)
    {
        auto& dl = g_frameState->DrawList;
        if (dl.Antialiasing != TextAntialiasing::Adaptive || start == dl.Instances.Count) return;
        // Split quads share the packed fill alpha, including inherited opacity.
        if ((dl.Instances.Data[start].Color & 0xffu) != 255) return;
        dl.OpaqueFill.Start = start;
        dl.OpaqueFill.Count = dl.Instances.Count - start;
    }

    u32 DrawListResolveMaskedClip(f32 x, f32 y, f32 w, f32 h);

    inline u32 DrawListResolveClip(f32 x, f32 y, f32 w, f32 h)
    {
        const DrawList& dl = g_frameState->DrawList;
        const u32 clipIndex = dl.ClipStack[dl.ClipDepth - 1].ClipIndex;
        return dl.Clips.Data[clipIndex].Mask == 0 ? clipIndex : DrawListResolveMaskedClip(x, y, w, h);
    }

    inline bool PrepareSurfaceQuad(DrawInstance& quad, Rect32f rect, Color tint, bool snap = false)
    {
        PreparedPhysicalRect bounds;
        if (!PreparePhysicalRectForDraw(rect.Left, rect.Top, rect.Right - rect.Left, rect.Bottom - rect.Top, &bounds, snap))
            return false;
        quad.PosX = bounds.X;
        quad.PosY = bounds.Y;
        quad.SizeW = bounds.W;
        quad.SizeH = bounds.H;
        quad.ClipIndex = DrawListResolveClip(bounds.X, bounds.Y, bounds.W, bounds.H);
        quad.Color = PackPremulColor(tint, g_frameState->CurrentOpacity);
        return true;
    }

    inline DrawCommand* DrawListBatchQuad(DrawList* dl, TextureHandle texture, TextureHandle glyphTexture, QuadMode mode)
    {
        DrawCommand* command = SArray_Last(&dl->Commands);
        const bool joins = command && command->Kind == DrawCommandKind::Quads && command->Mode == mode
                           && command->Start + command->Count == dl->Instances.Count
                           && (!texture || !command->Texture || command->Texture == texture)
                           && (!glyphTexture || !command->GlyphTexture || command->GlyphTexture == glyphTexture);
        if (!joins)
        {
            command = SArray_PushEmpty(&dl->Commands);
            command->Mode = mode;
            command->Start = dl->Instances.Count;
        }
        if (texture && !command->Texture)
            command->Texture = DrawListRetainTexture(*dl, texture);
        if (glyphTexture && !command->GlyphTexture)
            command->GlyphTexture = DrawListRetainTexture(*dl, glyphTexture);
        ++command->Count;
        return command;
    }

    inline DrawInstance* DrawListPushQuad(TextureHandle texture, u32 clipIndex, QuadMode mode = QuadMode::Standard)
    {
        DrawList* dl = &g_frameState->DrawList;
        DrawListBatchQuad(dl, texture, nullptr, mode);
        DrawInstance* inst = SArray_PushEmpty(&dl->Instances);
        inst->ClipIndex = clipIndex;
        return inst;
    }

    inline void DrawListReserveGlyphs(u32 count)
    {
        DrawList& dl = g_frameState->DrawList;
        const u64 required = (u64)dl.Instances.Count + count;
        S_FAIL_IF(required > UINT32_MAX);
        SArray_Reserve(&dl.Instances, (u32)required);
    }

    bool DrawListIsOpaque(Rect32f rect);
    void DrawListEnableClearType();
    TextAntialiasing DrawListTextAntialiasing(bool translationOnly, Rect32 scissor);
    void DrawListResolveRunAntialiasing(u32 start);

    inline u32 AlternateGlyphColor(const Internal::BackdropScope& backdrop, u32 color)
    {
        for (const auto& ink : backdrop.Colors)
            if ((color >> 8) == (PackColor(ink.Normal) >> 8)) return PackColor(ink.Alternate);
        return 0;
    }

    inline void DrawListPushGlyph(const GlyphAtlas::Entry& glyph, f32 x, f32 y, u32 color, TextAntialiasing antialiasing, bool cull)
    {
        const f32 width = (f32)glyph.Width, height = (f32)glyph.Height;
        if (width == 0 || height == 0) return;
        if (cull && !PhysicalRectIntersectsCurrentClip(x, y, width, height)) return;

        // Adaptive runs start with ClearType and fall back as a unit.
        const ShadingType monochrome = antialiasing == TextAntialiasing::Grayscale ? ShadingType::GlyphGrayscale : ShadingType::GlyphClearType;
        DrawList* dl = &g_frameState->DrawList;
        const u32 clipIndex = DrawListResolveClip(x, y, width, height);
        const auto* backdrop = dl->Backdrop;
        const u32 alternate = backdrop && !glyph.IsColor ? AlternateGlyphColor(*backdrop, color) : 0;
        auto* batch = DrawListBatchQuad(dl, alternate ? backdrop->Source->Texture : nullptr, glyph.PageHandle, QuadMode::Standard);
        if (alternate) batch->AdaptiveGlyphs = true;
        constexpr f32 c_atlasScale = 1.0f / (f32)GlyphAtlas::c_pageDimension;
        SArray_Push(&dl->Instances, DrawInstance{
                                        .PosX = x,
                                        .PosY = y,
                                        .SizeW = width,
                                        .SizeH = height,
                                        .TexX = (f32)glyph.X * c_atlasScale,
                                        .TexY = (f32)glyph.Y * c_atlasScale,
                                        .TexW = width * c_atlasScale,
                                        .TexH = height * c_atlasScale,
                                        .Color = color,
                                        .Color2 = alternate,
                                        .CornerRadii = { alternate ? backdrop->Threshold : 0.0f, alternate && backdrop->Invert ? 1.0f : 0.0f },
                                        .BorderThickness = 0.0f,
                                        .Flags = (u32)(glyph.IsColor ? ShadingType::ColorGlyph : monochrome),
                                        .ClipIndex = clipIndex,
                                    });
    }

    inline void DecomposeTextAlign(TextAlign align, u8& hAlign, u8& vAlign)
    {
        hAlign = 0;
        vAlign = 0;
        switch (align)
        {
        case TextAlign::TopLeft:
            hAlign = 0;
            vAlign = 0;
            break;
        case TextAlign::TopCenter:
            hAlign = 1;
            vAlign = 0;
            break;
        case TextAlign::TopRight:
            hAlign = 2;
            vAlign = 0;
            break;
        case TextAlign::MiddleLeft:
            hAlign = 0;
            vAlign = 1;
            break;
        case TextAlign::Center:
            hAlign = 1;
            vAlign = 1;
            break;
        case TextAlign::MiddleRight:
            hAlign = 2;
            vAlign = 1;
            break;
        case TextAlign::BottomLeft:
            hAlign = 0;
            vAlign = 2;
            break;
        case TextAlign::BottomCenter:
            hAlign = 1;
            vAlign = 2;
            break;
        case TextAlign::BottomRight:
            hAlign = 2;
            vAlign = 2;
            break;
        }
    }

    void DrawListPushClip(Rect32f rect, Corners radii, u16 fadeLeft = 0, u16 fadeRight = 0);
    void DrawListPopClip();
    u32 DrawListNarrowClip(Rect32f rect);
    bool DrawListTryBatchShader(const ShaderPass& pass, const DrawInstance& quad);
    void DrawListAppendPath(u32 firstVertex, u32 indexCount);

    namespace Internal
    {
        void InitializeFrameState(SArena* permanentArena);
        void ShutdownFrameState();
        const DrawList& CurrentDrawList();
        void BeginRecording(Size32 viewportSize, f32 scale, FrameBackground background);
        void EndRecording();
    }
}
