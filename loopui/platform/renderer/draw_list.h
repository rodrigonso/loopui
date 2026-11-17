#pragma once

// The recording layer: what a frame of drawing is, before any GPU API sees it.
//
// A frame records into four streams and one ordered command list:
//   Instances       every quad (rects, images, shadows, glyphs, backdrop composites)
//   Clips           the clip table every instance and path vertex indexes; entry 0 is
//                   the viewport. The rect part clips on the vertex stage and a rounded
//                   chain is covered in the pixel shader (see LoopUIClip).
//   PathVertices,
//   PathIndices     tessellated path triangles
//   MaterialPasses  backdrop blurs
// Commands replay those in paint order. Consecutive compatible work coalesces into one
// command as it is recorded, and a command is one draw call; a backend uploads the
// streams as they are and walks the commands. Nothing here knows what a texture is
// beyond an opaque handle.
//
// FrameState is global and portable; each backend keeps its own RendererState with
// its native handles. They are siblings, not nested — a portable header cannot name
// a backend type, and an accessor would put every primitive's clip test behind a
// cross-TU call in Debug.
//
// InitializeFrameState + BeginRecording is a complete recording session with no
// device, window or drawable.

#include <type_traits>

#include "loopui/core/perf.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/sarray.h"
#include "loopui/core/utils.h"
#include "loopui/platform/renderer/path_internal.h"
#include "loopui/platform/renderer/shader_abi.h"
#include "loopui/platform/renderer/types.h"

namespace Renderer
{
    inline constexpr u32 c_initialDrawInstanceCapacity = 1024;
    inline constexpr u32 c_initialClipCapacity = 256;
    inline constexpr u32 c_initialPathVertexCapacity = 2048;
    inline constexpr u32 c_initialPathIndexCapacity = 4096;
    inline constexpr u8 c_maxClipDepth = 32;
    inline constexpr u8 c_maxTransformDepth = 32;
    inline constexpr u8 c_maxOpacityDepth = 16;
    static_assert(c_maxClipDepth == LoopUIMaxClipDepth);

    // Opaque backend texture: ID3D11ShaderResourceView* or a bridged id<MTLTexture>.
    using TextureHandle = void*;

    using DrawInstance = LoopUIDrawInstance;
    using ClipData = LoopUIClip;

    // Values live in shader_abi.h so this and the GPU cannot drift.
    enum class ShadingType : u8
    {
        SolidRect = LoopUIShadingTypeSolidRect,
        StrokedRect = LoopUIShadingTypeStrokedRect,
        GlyphGrayscale = LoopUIShadingTypeGlyphGrayscale,
        Textured = LoopUIShadingTypeTextured,
        Ellipse = LoopUIShadingTypeEllipse,
        StrokedEllipse = LoopUIShadingTypeStrokedEllipse,
        CompositeBackdrop = LoopUIShadingTypeCompositeBackdrop,
        Shadow = LoopUIShadingTypeShadow,
        LinearGradient = LoopUIShadingTypeLinearGradient,
        ColorGlyph = LoopUIShadingTypeColorGlyph,
        GlyphClearType = LoopUIShadingTypeGlyphClearType,
        AsymmetricBorder = LoopUIShadingTypeAsymmetricBorder,
    };

    // A level of the clip stack: the integer rect recording culls against, and the
    // clip-table entry draws made under it reference.
    struct ClipEntry
    {
        Rect32 ScissorRect;
        u32 ClipIndex = 0;
    };

    enum class DrawCommandKind : u8
    {
        // Instances [Start, Start + Count). Texture is the image the textured quads
        // sample and GlyphTexture the atlas page the glyphs sample; null when no quad
        // in the command samples one.
        Quads,
        // PathIndices [Start, Start + Count).
        Paths,
        // MaterialPasses[Start]: blur the backdrop, then draw its composite instance.
        Material,
    };

    struct DrawCommand
    {
        DrawCommandKind Kind = DrawCommandKind::Quads;
        u32 Start = 0;
        u32 Count = 0;
        TextureHandle Texture = nullptr;
        TextureHandle GlyphTexture = nullptr;
    };

    struct MaterialPassData
    {
        // The frame region captured and blurred, in physical pixels.
        u32 SrcX, SrcY, SrcW, SrcH;
        Color TintColor;
        f32 TintOpacity;
        f32 LuminosityOpacity;
        f32 BlurSigma;
        f32 SaturationBoost;
        // The CompositeBackdrop instance drawn over the blurred region.
        u32 InstanceIndex;
    };

    struct DrawList
    {
        SArray<DrawInstance> Instances;
        SArray<ClipData> Clips;
        SArray<PathInternal::MeshVertex> PathVertices;
        SArray<u32> PathIndices;
        SArray<MaterialPassData> MaterialPasses;
        SArray<DrawCommand> Commands;
        SArray<TextureHandle> RetainedTextures;

        ClipEntry ClipStack[c_maxClipDepth];
        u8 ClipDepth = 0;
        // Pushes past c_maxClipDepth, which clip nothing but still owe a pop.
        u32 ClipOverflow = 0;
    };

    struct FrameState
    {
        SArena* PermanentArena = nullptr;
        // Scratch for one frame's recording and submission, reset as the next frame begins.
        SArena FrameArena = {};
        SArenaRetentionState FrameArenaRetention = {};
        SArena PathScratchArena = {};
        SArenaRetentionState PathScratchRetention = {};

        f32 DpiScale = 1.0f;
        u32 FrameCounter = 0;
        Size32 CurrentFrameSize = {};

        SChar DefaultFontFamily[MAX_FONT_FAMILY_NAME] = {};
        u16 DefaultFontSize = 0;
        u32 DefaultFontGeneration = 0;

        DrawList DrawList = {};

        Matrix3x2 TransformStack[c_maxTransformDepth] = {};
        u8 TransformDepth = 0;
        Matrix3x2 CurrentTransform = {};

        f32 OpacityStack[c_maxOpacityDepth] = {};
        u8 OpacityDepth = 0;
        f32 CurrentOpacity = 1.0f;

        // Shrink hysteresis. The tracker is shared; the per-resource pending flags it
        // drives are backend-local, because how many there are depends on frames in
        // flight. Both signals last one frame: Triggered means oversized resources
        // may shrink now, Reset means the frame grew and a pending shrink is off.
        static constexpr u32 c_shrinkCooldownFrames = 120; // ~2 seconds at 60fps
        u32 ShrinkMaxWidth = 0;
        u32 ShrinkMaxHeight = 0;
        u32 ShrinkStableFrames = 0;
        u8 ShrinkTriggered : 1 = false;
        u8 ShrinkReset : 1 = false;
    };

    static_assert(std::is_trivially_destructible_v<FrameState>);
    static_assert(sizeof(PathInternal::MeshVertex) == sizeof(LoopUIPathVertex));
    static_assert(offsetof(PathInternal::MeshVertex, X) == offsetof(LoopUIPathVertex, X));
    static_assert(offsetof(PathInternal::MeshVertex, Color) == offsetof(LoopUIPathVertex, Color));
    static_assert(offsetof(PathInternal::MeshVertex, ClipIndex) == offsetof(LoopUIPathVertex, ClipIndex));

    inline FrameState* g_frameState = nullptr;

    // Counts the frame's recorded draws for the perf counters; the backends call it once the
    // recording is done. Each command is one draw call.
    inline void CountFrameDraws()
    {
        if (!Perf::IsEnabled()) return;
        const DrawList& list = g_frameState->DrawList;
        Perf::Count(Perf::Counter::DrawCalls, list.Commands.Count);
        Perf::Count(Perf::Counter::DrawInstances, list.Instances.Count);
        Perf::Count(Perf::Counter::DrawPathTriangles, list.PathIndices.Count / 3);
    }

    // Defined once per backend, resolved at link time. The draw list retains each texture
    // the first time a command names it; the backend calls ReleaseRetainedTextures once the
    // frame no longer needs them.
    namespace Backend
    {
        TextureHandle RetainTexture(TextureHandle texture);
        void ReleaseTexture(TextureHandle* retained);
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
        const f32 left = min(physicalA, physicalB);
        const f32 right = max(physicalA, physicalB);
        return left >= (f32)clip.ScissorRect.Left && right <= (f32)clip.ScissorRect.Right;
    }

    inline bool ShouldSnapToPixelGrid() { return IsTranslationOnly(g_frameState->CurrentTransform); }

    inline bool PreparePhysicalRectForDraw(f32 logicalX, f32 logicalY, f32 logicalW, f32 logicalH, PreparedPhysicalRect* out)
    {
        f32 txX, txY, txW, txH;
        TransformRect(logicalX, logicalY, logicalW, logicalH, g_frameState->CurrentTransform, txX, txY, txW, txH);

        f32 dpi = g_frameState->DpiScale;
        PreparedPhysicalRect prepared = { txX * dpi, txY * dpi, txW * dpi, txH * dpi };
        if (ShouldSnapToPixelGrid())
        {
            f32 left = SnapPhysical(prepared.X);
            f32 top = SnapPhysical(prepared.Y);
            f32 right = SnapPhysical(prepared.X + prepared.W);
            f32 bottom = SnapPhysical(prepared.Y + prepared.H);
            prepared = { left, top, right - left, bottom - top };
        }
        if (!PhysicalRectIntersectsCurrentClip(prepared.X, prepared.Y, prepared.W, prepared.H)) return false;

        *out = prepared;
        return true;
    }

    inline const ClipEntry& DrawListCurrentClip()
    {
        const DrawList& dl = g_frameState->DrawList;
        return dl.ClipStack[dl.ClipDepth - 1];
    }

    // Makes the last command a quad command that `count` more instances, starting at
    // Instances.Count, can join, and returns it. A null texture samples nothing, so it
    // fits any command; two different textures of one kind cannot share a draw.
    inline DrawCommand* DrawListAddQuads(DrawList* dl, u32 count, TextureHandle texture, TextureHandle glyphTexture)
    {
        DrawCommand* command = SArray_Last(&dl->Commands);
        const bool joins = command && command->Kind == DrawCommandKind::Quads && command->Start + command->Count == dl->Instances.Count
                           && (!texture || !command->Texture || command->Texture == texture)
                           && (!glyphTexture || !command->GlyphTexture || command->GlyphTexture == glyphTexture);
        if (!joins)
        {
            command = SArray_PushEmpty(&dl->Commands);
            *command = { DrawCommandKind::Quads, dl->Instances.Count, 0, nullptr, nullptr };
        }
        if (texture && !command->Texture)
        {
            command->Texture = texture;
            *SArray_PushEmpty(&dl->RetainedTextures) = Backend::RetainTexture(texture);
        }
        if (glyphTexture && !command->GlyphTexture)
        {
            command->GlyphTexture = glyphTexture;
            *SArray_PushEmpty(&dl->RetainedTextures) = Backend::RetainTexture(glyphTexture);
        }
        command->Count += count;
        return command;
    }

    // One quad under the current clip. The caller fills everything but ClipIndex.
    inline DrawInstance* DrawListPushQuad(TextureHandle texture = nullptr)
    {
        DrawList* dl = &g_frameState->DrawList;
        DrawListAddQuads(dl, 1, texture, nullptr);
        DrawInstance* inst = SArray_PushEmpty(&dl->Instances);
        inst->ClipIndex = dl->ClipStack[dl->ClipDepth - 1].ClipIndex;
        return inst;
    }

    // Glyphs are quads that sample an atlas page. Reserve is a capacity hint for a
    // run; pushes past it still grow. cull skips glyphs outside the current clip;
    // pass false when the caller has already proven the run inside it.
    inline void DrawListReserveGlyphs(u32 count)
    {
        DrawList& dl = g_frameState->DrawList;
        const u64 required = (u64)dl.Instances.Count + count;
        S_FAIL_IF(required > UINT32_MAX);
        SArray_Reserve(&dl.Instances, (u32)required);
    }

    inline void DrawListPushGlyph(TextureHandle page, f32 x, f32 y, u16 atlasX, u16 atlasY, u16 width, u16 height, u32 color, u32 flags,
        bool cull)
    {
        if (width == 0 || height == 0) return;
        if (cull && !PhysicalRectIntersectsCurrentClip(x, y, (f32)width, (f32)height)) return;

        DrawList* dl = &g_frameState->DrawList;
        DrawListAddQuads(dl, 1, nullptr, page);
        // The atlas dimension is a power of two, so these texture coordinates are exact.
        constexpr f32 c_atlasScale = 1.0f / (f32)LoopUIGlyphAtlasDimension;
        SArray_Push(&dl->Instances, DrawInstance{
                                        .PosX = x,
                                        .PosY = y,
                                        .SizeW = (f32)width,
                                        .SizeH = (f32)height,
                                        .TexX = (f32)atlasX * c_atlasScale,
                                        .TexY = (f32)atlasY * c_atlasScale,
                                        .TexW = (f32)width * c_atlasScale,
                                        .TexH = (f32)height * c_atlasScale,
                                        .Color = color,
                                        .Flags = flags,
                                        .ClipIndex = dl->ClipStack[dl->ClipDepth - 1].ClipIndex,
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

    // shrinkPending is passed in rather than read from the tracker: a backend with
    // several frames in flight decides per slot.
    enum class ResizeAction
    {
        None,
        Grow,
        Shrink
    };

    inline ResizeAction ShouldResize1D(u32 currentCapacity, u32 requiredCapacity, bool hasResource, bool shrinkPending)
    {
        if (!hasResource || currentCapacity < requiredCapacity)
        {
            return ResizeAction::Grow;
        }

        if (shrinkPending && currentCapacity > requiredCapacity * 3)
        {
            return ResizeAction::Shrink;
        }
        return ResizeAction::None;
    }

    inline ResizeAction ShouldResize2D(u32 currentW, u32 currentH, u32 requiredW, u32 requiredH, bool hasResource, bool shrinkPending)
    {
        if (!hasResource || currentW < requiredW || currentH < requiredH)
        {
            return ResizeAction::Grow;
        }

        if (shrinkPending && (currentW > requiredW * 3 / 2 || currentH > requiredH * 3 / 2))
        {
            return ResizeAction::Shrink;
        }
        return ResizeAction::None;
    }

    inline u32 ShrinkCapacity(u32 required, u32 minCapacity) { return max(required * 2, minCapacity); }

    u32 GrowBufferCapacity(u32 currentCapacity, u32 initialCapacity, u32 requiredCapacity);

    // Clips to rect, rounded by radii (TL, TR, BR, BL; null or all zero for none), all in
    // physical pixels, inside whatever clip is current.
    void DrawListPushClip(Rect32 rect, const f32 radii[4]);
    void DrawListPopClip();
    // A clip-table entry for a single draw: the current clip narrowed to an
    // already-intersected physical rect, keeping its rounded mask.
    u32 DrawListNarrowClip(f32 left, f32 top, f32 right, f32 bottom);
    // Records the path triangles just written, vertices from firstVertex and the last
    // indexCount indices, as drawn under the current clip.
    void DrawListAppendPath(u32 firstVertex, u32 indexCount);
    // Records a backdrop blur and returns the composite instance drawn over it, for
    // the caller to fill; InstanceIndex is set here.
    DrawInstance* DrawListPushMaterial(const MaterialPassData& pass);
    void ReleaseRetainedTextures();

    namespace Internal
    {
        void InitializeFrameState(SArena* permanentArena);
        void ShutdownFrameState();
        void BeginRecording(Size32 viewportSize);
    }
}
