#include "loopui/pch_platform.h"
#include "loopui/core/perf.h"
#include "loopui/platform/icons/icons_internal.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/renderer/text_cache_internal.h"
#include "loopui/platform/renderer/glyph_atlas.h"
#include "loopui/platform/renderer/text_shaper.h"
#include "loopui/platform/renderer/d3d11/d3d11_renderer.h"
#include "loopui/platform/text/text.h"
#include "loopui/platform/renderer/text_policy.h"
#include <new>

namespace Renderer
{
    namespace
    {
        constexpr u32 c_maxShapedTextLength = 4096;

        struct DWriteFontHandle
        {
            IDWriteFontFace* Face;
            SChar FamilyName[MAX_FONT_FAMILY_NAME];
            DWRITE_FONT_WEIGHT Weight;
            DWRITE_FONT_STYLE Style;
            DWRITE_FONT_STRETCH Stretch;
        };

        FontMetrics FaceMetricsOf(IDWriteFontFace* face, f32 emSize)
        {
            FontMetrics result = {};
            if (!face || emSize <= 0.0f) return result;

            DWRITE_FONT_METRICS metrics = {};
            face->GetMetrics(&metrics);
            if (metrics.designUnitsPerEm == 0) return result;

            const f32 scale = emSize / (f32)metrics.designUnitsPerEm;
            result.Ascent = (f32)metrics.ascent * scale;
            result.Descent = (f32)metrics.descent * scale;
            result.Leading = (f32)metrics.lineGap * scale;
            result.LineHeight = result.Ascent + result.Descent + result.Leading;
            result.CapHeight = (f32)metrics.capHeight * scale;
            result.UnderlineOffset = -(f32)metrics.underlinePosition * scale;
            result.UnderlineThickness = max(1.0f, (f32)metrics.underlineThickness * scale);
            result.StrikethroughOffset = -(f32)metrics.strikethroughPosition * scale;
            result.StrikethroughThickness = max(1.0f, (f32)metrics.strikethroughThickness * scale);

            UINT32 codepoint = u'M';
            UINT16 glyphIndex = 0;
            if (SUCCEEDED(face->GetGlyphIndices(&codepoint, 1, &glyphIndex)))
            {
                DWRITE_GLYPH_METRICS glyphMetrics = {};
                if (SUCCEEDED(face->GetDesignGlyphMetrics(&glyphIndex, 1, &glyphMetrics, FALSE)))
                {
                    result.CharWidth = (f32)glyphMetrics.advanceWidth * scale;
                }
            }
            return result;
        }

        class TextDrawingEffect final : public IUnknown
        {
          public:
            static constexpr u32 c_magic = 0x53545845;

            TextDrawingEffect(Color color, u16 styleFlags) : RefCount(1), Magic(c_magic), TextColor(color), StyleFlags(styleFlags) {}

            HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) noexcept override
            {
                if (!object) return E_POINTER;
                *object = nullptr;
                if (iid == __uuidof(IUnknown))
                {
                    *object = static_cast<IUnknown*>(this);
                    AddRef();
                    return S_OK;
                }
                return E_NOINTERFACE;
            }

            ULONG STDMETHODCALLTYPE AddRef() noexcept override { return (ULONG)InterlockedIncrement(&RefCount); }

            ULONG STDMETHODCALLTYPE Release() noexcept override
            {
                ULONG remaining = (ULONG)InterlockedDecrement(&RefCount);
                if (remaining == 0) delete this;
                return remaining;
            }

            volatile LONG RefCount;
            u32 Magic;
            Color TextColor;
            u16 StyleFlags;
        };

        struct NativeFontHandle
        {
            DWriteFontHandle Backend;
            NativeFontHandle* Next;
            u64 FontId;
        };

        struct ShapedTextOwner
        {
            volatile LONG RefCount;
            NativeFontHandle* Fonts;
        };

        void RetainShapedTextOwner(ShapedTextOwner* owner)
        {
            if (owner) InterlockedIncrement(&owner->RefCount);
        }

        void ReleaseShapedTextOwner(ShapedTextOwner* owner)
        {
            if (!owner || InterlockedDecrement(&owner->RefCount) != 0) return;
            NativeFontHandle* font = owner->Fonts;
            while (font)
            {
                NativeFontHandle* next = font->Next;
                if (font->Backend.Face) font->Backend.Face->Release();
                HeapFree(GetProcessHeap(), 0, font);
                font = next;
            }
            HeapFree(GetProcessHeap(), 0, owner);
        }

        u64 FontIdOf(IDWriteFontFace* face)
        {
            if (!face) return 0;

            u64 hash = Hash64Value((u64)face->GetType());
            hash = Hash64Value((u64)face->GetIndex(), hash);
            hash = Hash64Value((u64)face->GetSimulations(), hash);

            IDWriteFontFace5* face5 = nullptr;
            if (SUCCEEDED(face->QueryInterface(IID_PPV_ARGS(&face5))) && face5)
            {
                const UINT32 axisCount = face5->GetFontAxisValueCount();
                DWRITE_FONT_AXIS_VALUE stackAxes[8] = {};
                DWRITE_FONT_AXIS_VALUE* axes = stackAxes;
                if (axisCount > ARRAYSIZE(stackAxes))
                {
                    axes = (DWRITE_FONT_AXIS_VALUE*)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)axisCount * sizeof(DWRITE_FONT_AXIS_VALUE));
                }
                if (axes && axisCount > 0 && SUCCEEDED(face5->GetFontAxisValues(axes, axisCount)))
                {
                    hash = Hash64Bytes(axes, axisCount * sizeof(DWRITE_FONT_AXIS_VALUE), hash);
                }
                if (axes != stackAxes) HeapFree(GetProcessHeap(), 0, axes);
                face5->Release();
            }

            UINT32 fileCount = 0;
            HRESULT hr = face->GetFiles(&fileCount, nullptr);
            if (SUCCEEDED(hr) && fileCount > 0)
            {
                IDWriteFontFile* stackFiles[4] = {};
                IDWriteFontFile** files = stackFiles;
                if (fileCount > ARRAYSIZE(stackFiles))
                {
                    files = (IDWriteFontFile**)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)fileCount * sizeof(IDWriteFontFile*));
                }

                if (files)
                {
                    UINT32 returnedCount = fileCount;
                    if (SUCCEEDED(face->GetFiles(&returnedCount, files)))
                    {
                        for (UINT32 i = 0; i < returnedCount; i++)
                        {
                            const void* key = nullptr;
                            UINT32 keySize = 0;
                            IDWriteFontFileLoader* loader = nullptr;
                            if (files[i] && SUCCEEDED(files[i]->GetLoader(&loader)) && loader
                                && SUCCEEDED(files[i]->GetReferenceKey(&key, &keySize)) && key && keySize > 0)
                            {
                                hash = Hash64Bytes(key, keySize, hash);
                            }
                            if (loader) loader->Release();
                            if (files[i]) files[i]->Release();
                        }
                    }
                    if (files != stackFiles) HeapFree(GetProcessHeap(), 0, files);
                }
            }

            if (hash == 0) hash = Hash64Value((u64)(uintptr_t)face);
            return hash ? hash : 1;
        }

        void PopulateFontHandle(IDWriteFontFace* face, DWriteFontHandle* handle)
        {
            if (!handle) return;
            memset(handle, 0, sizeof(*handle));
            handle->Face = face;
            handle->Weight = DWRITE_FONT_WEIGHT_NORMAL;
            handle->Style = DWRITE_FONT_STYLE_NORMAL;
            handle->Stretch = DWRITE_FONT_STRETCH_NORMAL;

            IDWriteFontFace3* face3 = nullptr;
            if (!face || FAILED(face->QueryInterface(IID_PPV_ARGS(&face3))) || !face3) return;
            handle->Weight = face3->GetWeight();
            handle->Style = face3->GetStyle();
            handle->Stretch = face3->GetStretch();

            IDWriteLocalizedStrings* names = nullptr;
            if (SUCCEEDED(face3->GetFamilyNames(&names)) && names)
            {
                UINT32 index = 0;
                BOOL exists = FALSE;
                names->FindLocaleName(ToWide(S("en-us")), &index, &exists);
                if (!exists) index = 0;
                UINT32 length = 0;
                if (SUCCEEDED(names->GetStringLength(index, &length)))
                {
                    length = min(length, (UINT32)MAX_FONT_FAMILY_NAME - 1);
                    if (SUCCEEDED(names->GetString(index, (WCHAR*)handle->FamilyName, length + 1)))
                    {
                        handle->FamilyName[length] = 0;
                    }
                }
                names->Release();
            }
            face3->Release();
        }

        NativeFontHandle* RetainFontHandle(ShapedTextOwner* owner, IDWriteFontFace* face)
        {
            if (!owner || !face) return nullptr;
            for (NativeFontHandle* font = owner->Fonts; font; font = font->Next)
            {
                if (font->Backend.Face == face) return font;
            }

            NativeFontHandle* font = (NativeFontHandle*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(NativeFontHandle));
            if (!font) return nullptr;

            face->AddRef();
            PopulateFontHandle(face, &font->Backend);
            font->FontId = FontIdOf(face);
            font->Next = owner->Fonts;
            owner->Fonts = font;
            return font;
        }

        bool GlyphRangeHasColor(const DWRITE_GLYPH_RUN* glyphRun, u32 glyphStart, u32 glyphCount, DWRITE_MEASURING_MODE measuringMode)
        {
            if (!glyphRun || glyphStart >= glyphRun->glyphCount || glyphCount == 0 || glyphCount > glyphRun->glyphCount - glyphStart)
            {
                return false;
            }

            DWRITE_GLYPH_RUN range = *glyphRun;
            range.glyphCount = glyphCount;
            range.glyphIndices = glyphRun->glyphIndices + glyphStart;
            range.glyphAdvances = glyphRun->glyphAdvances ? glyphRun->glyphAdvances + glyphStart : nullptr;
            range.glyphOffsets = glyphRun->glyphOffsets ? glyphRun->glyphOffsets + glyphStart : nullptr;

            ProcessResources* resources = &g_rendererState->ProcessResources;
            if (resources->DWriteFactory5)
            {
                IDWriteColorGlyphRunEnumerator1* enumerator = nullptr;
                const DWRITE_GLYPH_IMAGE_FORMATS formats =
                    (DWRITE_GLYPH_IMAGE_FORMATS)(DWRITE_GLYPH_IMAGE_FORMATS_COLR | DWRITE_GLYPH_IMAGE_FORMATS_SVG
                                                 | DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_JPEG
                                                 | DWRITE_GLYPH_IMAGE_FORMATS_TIFF | DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8);
                HRESULT hr = resources->DWriteFactory5->TranslateColorGlyphRun(D2D1::Point2F(0.0f, 0.0f), &range, nullptr, formats,
                    measuringMode, nullptr, 0, &enumerator);
                if (enumerator) enumerator->Release();
                if (SUCCEEDED(hr)) return true;
            }

            if (!resources->DWriteFactory) return false;
            IDWriteColorGlyphRunEnumerator* enumerator = nullptr;
            HRESULT hr =
                resources->DWriteFactory->TranslateColorGlyphRun(0.0f, 0.0f, &range, nullptr, measuringMode, nullptr, 0, &enumerator);
            if (enumerator) enumerator->Release();
            return SUCCEEDED(hr);
        }

        class TextRendererBase : public IDWriteTextRenderer
        {
          public:
            HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) noexcept override
            {
                if (!object) return E_POINTER;
                *object = nullptr;
                if (iid == __uuidof(IUnknown) || iid == __uuidof(IDWriteTextRenderer))
                {
                    *object = static_cast<IDWriteTextRenderer*>(this);
                    AddRef();
                    return S_OK;
                }
                if (iid == __uuidof(IDWritePixelSnapping))
                {
                    *object = static_cast<IDWritePixelSnapping*>(this);
                    AddRef();
                    return S_OK;
                }
                return E_NOINTERFACE;
            }

            ULONG STDMETHODCALLTYPE AddRef() noexcept override { return 1; }
            ULONG STDMETHODCALLTYPE Release() noexcept override { return 1; }

            HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* disabled) noexcept override
            {
                if (!disabled) return E_POINTER;
                *disabled = TRUE;
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* transform) noexcept override
            {
                if (!transform) return E_POINTER;
                *transform = { 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* pixelsPerDip) noexcept override
            {
                if (!pixelsPerDip) return E_POINTER;
                *pixelsPerDip = 1.0f;
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*, IUnknown*) noexcept override
            {
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*, IUnknown*) noexcept override
            {
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL, IUnknown*) noexcept override
            {
                return S_OK;
            }
        };

        u32 CountRunClusters(const DWRITE_GLYPH_RUN* glyphRun, const DWRITE_GLYPH_RUN_DESCRIPTION* description)
        {
            if (!glyphRun || glyphRun->glyphCount == 0) return 0;
            if (!description || !description->clusterMap || description->stringLength == 0)
            {
                return glyphRun->glyphCount;
            }

            u32 count = 0;
            UINT16 previous = UINT16_MAX;
            for (UINT32 i = 0; i < description->stringLength; i++)
            {
                UINT16 current = description->clusterMap[i];
                if (i == 0 || current != previous) count++;
                previous = current;
            }
            return count;
        }

        class CountingTextRenderer final : public TextRendererBase
        {
          public:
            HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*, FLOAT, FLOAT, DWRITE_MEASURING_MODE, const DWRITE_GLYPH_RUN* glyphRun,
                const DWRITE_GLYPH_RUN_DESCRIPTION* description, IUnknown*) noexcept override
            {
                if (!glyphRun) return E_INVALIDARG;
                GlyphCount += glyphRun->glyphCount;
                ClusterCount += CountRunClusters(glyphRun, description);
                RunCount++;
                return S_OK;
            }

            u32 GlyphCount = 0;
            u32 ClusterCount = 0;
            u32 RunCount = 0;
        };

        class CollectingTextRenderer final : public TextRendererBase
        {
          public:
            CollectingTextRenderer(Text::ShapedText* shaped, ShapedTextOwner* owner, u32 glyphCapacity, u32 clusterCapacity,
                u32 runCapacity, Color defaultColor, u16 defaultStyle)
                : Shaped(shaped), Owner(owner), GlyphCapacity(glyphCapacity), ClusterCapacity(clusterCapacity), RunCapacity(runCapacity),
                  DefaultColor(defaultColor), DefaultStyle(defaultStyle)
            {
            }

            HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*, FLOAT baselineOriginX, FLOAT baselineOriginY, DWRITE_MEASURING_MODE measuringMode,
                const DWRITE_GLYPH_RUN* glyphRun, const DWRITE_GLYPH_RUN_DESCRIPTION* description,
                IUnknown* drawingEffect) noexcept override
            {
                if (!glyphRun || !glyphRun->fontFace) return E_INVALIDARG;
                if (glyphRun->glyphCount > UINT16_MAX) return E_FAIL;
                if (Shaped->RunCount >= RunCapacity || Shaped->GlyphCount + glyphRun->glyphCount > GlyphCapacity)
                {
                    return E_FAIL;
                }

                TextDrawingEffect* effect = nullptr;
                if (drawingEffect)
                {
                    TextDrawingEffect* candidate = (TextDrawingEffect*)drawingEffect;
                    if (candidate->Magic == TextDrawingEffect::c_magic) effect = candidate;
                }

                NativeFontHandle* font = RetainFontHandle(Owner, glyphRun->fontFace);
                if (!font) return E_OUTOFMEMORY;

                const u16 runIndex = (u16)Shaped->RunCount;
                Text::ShapedRun& run = Shaped->Runs[Shaped->RunCount++];
                run = {};
                run.FontHandle = &font->Backend;
                run.FontId = font->FontId;
                run.Metrics = FaceMetricsOf(glyphRun->fontFace, glyphRun->fontEmSize);
                run.TextColor = effect ? effect->TextColor : DefaultColor;
                run.GlyphStart = Shaped->GlyphCount;
                run.GlyphCount = glyphRun->glyphCount;
                run.FontSize = glyphRun->fontEmSize;
                run.StyleFlags = effect ? effect->StyleFlags : DefaultStyle;
                run.BidiLevel = (u8)glyphRun->bidiLevel;

                const f32 direction = (glyphRun->bidiLevel & 1) ? -1.0f : 1.0f;
                f32 penX = baselineOriginX;
                for (UINT32 i = 0; i < glyphRun->glyphCount; i++)
                {
                    const DWRITE_GLYPH_OFFSET offset = glyphRun->glyphOffsets ? glyphRun->glyphOffsets[i] : DWRITE_GLYPH_OFFSET{};
                    Text::ShapedGlyph& glyph = Shaped->Glyphs[Shaped->GlyphCount++];
                    glyph.X = penX + direction * offset.advanceOffset;
                    glyph.Y = baselineOriginY - offset.ascenderOffset;
                    glyph.RecordId = GlyphAtlas::InvalidGlyphRecord;
                    glyph.GlyphIndex = glyphRun->glyphIndices[i];
                    glyph.RunIndex = runIndex;
                    if (glyphRun->glyphAdvances) penX += direction * glyphRun->glyphAdvances[i];
                }

                if (!description || !description->clusterMap || description->stringLength == 0)
                {
                    for (UINT32 i = 0; i < glyphRun->glyphCount; i++)
                    {
                        if (Shaped->ClusterCount >= ClusterCapacity) return E_FAIL;
                        Text::ShapedCluster& cluster = Shaped->Clusters[Shaped->ClusterCount++];
                        cluster = {};
                        cluster.TextStart = description ? description->textPosition + i : i;
                        cluster.GlyphStart = run.GlyphStart + i;
                        cluster.TextLength = 1;
                        cluster.GlyphCount = 1;
                        cluster.RunIndex = runIndex;
                        cluster.BidiLevel = run.BidiLevel;
                        cluster.IsColor = GlyphRangeHasColor(glyphRun, i, 1, measuringMode);
                    }
                    return S_OK;
                }

                for (UINT32 textOffset = 0; textOffset < description->stringLength;)
                {
                    if (Shaped->ClusterCount >= ClusterCapacity) return E_FAIL;
                    const UINT16 glyphStart = (UINT16)min((u32)description->clusterMap[textOffset], glyphRun->glyphCount);
                    UINT32 textEnd = textOffset + 1;
                    while (textEnd < description->stringLength && description->clusterMap[textEnd] == description->clusterMap[textOffset])
                    {
                        textEnd++;
                    }

                    UINT16 glyphEnd = (UINT16)glyphRun->glyphCount;
                    if ((glyphRun->bidiLevel & 1) == 0)
                    {
                        if (textEnd < description->stringLength)
                        {
                            glyphEnd = description->clusterMap[textEnd];
                        }
                    }
                    else if (textOffset > 0)
                    {
                        glyphEnd = description->clusterMap[textOffset - 1];
                    }
                    glyphEnd = (UINT16)min((u32)glyphEnd, glyphRun->glyphCount);
                    if (glyphEnd < glyphStart) glyphEnd = glyphStart;

                    Text::ShapedCluster& cluster = Shaped->Clusters[Shaped->ClusterCount++];
                    cluster = {};
                    cluster.TextStart = description->textPosition + textOffset;
                    cluster.GlyphStart = run.GlyphStart + glyphStart;
                    cluster.TextLength = (u16)(textEnd - textOffset);
                    cluster.GlyphCount = glyphEnd - glyphStart;
                    cluster.RunIndex = runIndex;
                    cluster.BidiLevel = run.BidiLevel;
                    cluster.IsColor = GlyphRangeHasColor(glyphRun, glyphStart, cluster.GlyphCount, measuringMode);
                    textOffset = textEnd;
                }
                return S_OK;
            }

          private:
            Text::ShapedText* Shaped;
            ShapedTextOwner* Owner;
            u32 GlyphCapacity;
            u32 ClusterCapacity;
            u32 RunCapacity;
            Color DefaultColor;
            u16 DefaultStyle;
        };

        ShadingType ResolveMonochromeGlyphShading(bool translationOnly)
        {
            const Target* target = g_rendererState->CurrentTarget;
            if (!target) return ShadingType::GlyphGrayscale;

            // Texture targets always take grayscale, so their pixels do not depend on the display
            // they would have gone to.
            const TextRenderingState& textRendering = target->TextRendering;
            if (!target->NativeWindow || textRendering.PixelGeometry == DWRITE_PIXEL_GEOMETRY_FLAT || textRendering.ClearTypeLevel <= 0.0f)
            {
                return ShadingType::GlyphGrayscale;
            }

            return translationOnly ? ShadingType::GlyphClearType : ShadingType::GlyphGrayscale;
        }

        static_assert(GlyphAtlas::c_pageDimension == LoopUIGlyphAtlasDimension);

        void RecordGlyphQuad(const GlyphAtlas::Entry* entry, i32 physicalBaselineX, i32 physicalBaselineY, u32 packedColor,
            ShadingType shading, bool cpuCull)
        {
            DrawListPushGlyph(entry->PageHandle, (f32)(physicalBaselineX + entry->OffsetX), (f32)(physicalBaselineY + entry->OffsetY), entry->X,
                entry->Y, entry->Width, entry->Height, packedColor, (u32)shading, cpuCull);
        }

        u16 FontFaceStyleFlags(u16 styleFlags) { return styleFlags & (TextStyle_Bold | TextStyle_Italic); }

        // The atlas key and DirectWrite face must use the same ceiled physical em size.
        u16 PhysicalSize64ForDraw(f32 logicalSize)
        {
            f32 physical = ceilf(logicalSize * g_frameState->DpiScale);
            if (physical < 1.0f) physical = 1.0f;
            if (physical > 1023.0f) physical = 1023.0f;
            return (u16)((u32)physical * 64u);
        }

        struct GlyphPlacementResolver
        {
            bool TranslationOnly = false;
            bool CachedYValid = false;
            f32 Dpi = 1.0f;
            f32 TranslateX = 0.0f;
            f32 TranslateY = 0.0f;
            f32 CachedLogicalY = 0.0f;
            GlyphAtlas::Placement CachedY = {};

            GlyphAtlas::Placement Resolve(f32 logicalX, f32 logicalY)
            {
                if (!TranslationOnly)
                {
                    f32 transformedX = 0.0f;
                    f32 transformedY = 0.0f;
                    TransformPoint(logicalX, logicalY, g_frameState->CurrentTransform, transformedX, transformedY);
                    return GlyphAtlas::ResolvePlacement(transformedX * Dpi, transformedY * Dpi);
                }

                if (!CachedYValid || CachedLogicalY != logicalY)
                {
                    CachedY = {};
                    GlyphAtlas::ResolvePlacementY((logicalY + TranslateY) * Dpi, &CachedY);
                    CachedLogicalY = logicalY;
                    CachedYValid = true;
                }

                GlyphAtlas::Placement placement = CachedY;
                GlyphAtlas::ResolvePlacementX((logicalX + TranslateX) * Dpi, &placement);
                return placement;
            }
        };

        void DrawColorClusterAtLogicalBaseline(u64 fontId, const void* fontHandle, const SChar* text, u32 units, f32 logicalX, f32 logicalY, u16 physicalSize64, u32 packedColor, bool cpuCull, GlyphPlacementResolver* placementResolver)
        {
            GlyphAtlas::Placement placement = placementResolver->Resolve(logicalX, logicalY);
            const GlyphAtlas::Entry* entry = GlyphAtlas::AcquireCluster(fontId, fontHandle, text, units, physicalSize64, placement);

            if (!entry || !entry->IsColor) return;
            RecordGlyphQuad(entry, placement.BaselineX, placement.BaselineY, packedColor, ShadingType::ColorGlyph, cpuCull);
        }

        u32 CurrentFrameStamp() { return g_frameState ? g_frameState->FrameCounter : 0; }

        FontMetrics CreateCachedFontMetrics(const SChar* requestedFamily, u16 size, u16 fontStyleFlags)
        {
            DeviceResources* dr = &g_rendererState->DeviceResources;
            u32 slot = dr->FontMetricsCount;
            if (slot >= DeviceResources::c_maxCachedFontMetrics)
            {
                u32 oldest = UINT32_MAX;
                for (u32 i = 0; i < DeviceResources::c_maxCachedFontMetrics; i++)
                {
                    if (dr->FontMetricsCache[i].LastUsedFrame > oldest) continue;
                    oldest = dr->FontMetricsCache[i].LastUsedFrame;
                    slot = i;
                }
            }
            else
            {
                dr->FontMetricsCount++;
            }

            ProcessResources* processResources = &g_rendererState->ProcessResources;
            const SChar* family = ::Text::Typography::ResolveFamily(requestedFamily);
            IDWriteFontCollection* fontCollection = nullptr;

            UINT32 familyIndex = 0;
            BOOL exists = FALSE;
            if (processResources->AppFontCollection)
            {
                S_FAIL_IF_FAILED(processResources->AppFontCollection->FindFamilyName(ToWide(family), &familyIndex, &exists));
                if (exists)
                {
                    fontCollection = processResources->AppFontCollection;
                }
            }

            if (!fontCollection)
            {
                fontCollection = processResources->SystemFontCollection;
                S_FAIL_IF_FAILED(fontCollection->FindFamilyName(ToWide(family), &familyIndex, &exists));
            }

            if (!exists)
            {
                Log::Info(S("Font '%s' not found, falling back to system-ui"), family);
                family = ::Text::Typography::FamilyName(::Text::Typography::FontRole::UI);
                fontCollection = processResources->SystemFontCollection;
                S_FAIL_IF_FAILED(fontCollection->FindFamilyName(ToWide(family), &familyIndex, &exists));
            }

            if (!exists)
            {
                familyIndex = 0;
            }

            IDWriteFontFamily* fontFamilyObj = nullptr;
            S_FAIL_IF_FAILED(fontCollection->GetFontFamily(familyIndex, &fontFamilyObj));

            IDWriteFont* font = nullptr;
            DWRITE_FONT_WEIGHT dwriteWeight = (fontStyleFlags & TextStyle_Bold) ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
            DWRITE_FONT_STYLE dwriteStyle = (fontStyleFlags & TextStyle_Italic) ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
            S_FAIL_IF_FAILED(fontFamilyObj->GetFirstMatchingFont(dwriteWeight, DWRITE_FONT_STRETCH_NORMAL, dwriteStyle, &font));
            fontFamilyObj->Release();

            IDWriteFontFace* baseFontFace = nullptr;
            S_FAIL_IF_FAILED(font->CreateFontFace(&baseFontFace));
            font->Release();

            FontMetrics metrics = FaceMetricsOf(baseFontFace, (f32)size);
            baseFontFace->Release();

            DeviceResources::CachedFontMetrics& entry = dr->FontMetricsCache[slot];
            memset(&entry, 0, sizeof(entry));
            entry.LastUsedFrame = CurrentFrameStamp();
            SStr_Copy(entry.FontFamily, requestedFamily);
            entry.FontSize = size;
            entry.StyleFlags = fontStyleFlags;
            entry.Metrics = metrics;
            return metrics;
        }

        FontMetrics GetCachedFontMetrics(const SChar* fontFamily, u16 fontSize, u16 styleFlags = TextStyle_None)
        {
            const SChar* requestedFamily = TextPolicy::ResolveFamily(fontFamily);
            u16 size = TextPolicy::ResolveSize(fontSize);
            u16 fontStyleFlags = FontFaceStyleFlags(styleFlags);

            DeviceResources* dr = &g_rendererState->DeviceResources;

            for (u32 i = 0; i < dr->FontMetricsCount; i++)
            {
                DeviceResources::CachedFontMetrics& cached = dr->FontMetricsCache[i];
                if (cached.FontSize == size && cached.StyleFlags == fontStyleFlags && SStr_Compare(cached.FontFamily, requestedFamily) == 0)
                {
                    cached.LastUsedFrame = CurrentFrameStamp();
                    return cached.Metrics;
                }
            }

            return CreateCachedFontMetrics(requestedFamily, size, fontStyleFlags);
        }

        IDWriteFontCollection* ResolveLayoutCollection(const SChar** family)
        {
            ProcessResources* resources = &g_rendererState->ProcessResources;
            UINT32 familyIndex = 0;
            BOOL exists = FALSE;
            if (resources->AppFontCollection
                && SUCCEEDED(resources->AppFontCollection->FindFamilyName(ToWide(*family), &familyIndex, &exists)) && exists)
            {
                return resources->AppFontCollection;
            }

            if (resources->SystemFontCollection
                && SUCCEEDED(resources->SystemFontCollection->FindFamilyName(ToWide(*family), &familyIndex, &exists)) && exists)
            {
                return resources->SystemFontCollection;
            }

            *family = ::Text::Typography::FamilyName(::Text::Typography::FontRole::UI);
            return resources->SystemFontCollection;
        }

        bool ApplyLayoutStyle(IDWriteTextLayout* layout, DWRITE_TEXT_RANGE range, Color color, u16 styleFlags)
        {
            if (range.length == 0) return true;
            const DWRITE_FONT_WEIGHT weight = (styleFlags & TextStyle_Bold) ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
            const DWRITE_FONT_STYLE style = (styleFlags & TextStyle_Italic) ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
            if (FAILED(layout->SetFontWeight(weight, range)) || FAILED(layout->SetFontStyle(style, range)))
            {
                return false;
            }

            TextDrawingEffect* effect = new (std::nothrow) TextDrawingEffect(color, styleFlags);
            if (!effect) return false;
            HRESULT hr = layout->SetDrawingEffect(effect, range);
            effect->Release();
            return SUCCEEDED(hr);
        }

        bool IsRtlParagraph(const SChar* text, u32 length)
        {
            constexpr u32 chunkCapacity = 256;
            WORD types[chunkCapacity];
            u32 offset = 0;
            while (offset < length)
            {
                u32 count = min(chunkCapacity, length - offset);
                if (offset + count < length && count > 0 && SChar_IsHighSurrogate(text[offset + count - 1]))
                {
                    count--;
                }
                if (count == 0) count = min(2u, length - offset);
                if (!GetStringTypeW(CT_CTYPE2, ToWide(text + offset), (int)count, types))
                {
                    return false;
                }
                for (u32 i = 0; i < count; i++)
                {
                    if (types[i] == C2_RIGHTTOLEFT) return true;
                    if (types[i] == C2_LEFTTORIGHT) return false;
                }
                offset += count;
            }
            return false;
        }

        IDWriteTextLayout* CreateShapingLayout(const Text::ShapeRequest& request)
        {
            ProcessResources* resources = &g_rendererState->ProcessResources;
            if (!resources->DWriteFactory) return nullptr;

            const SChar* family = TextPolicy::ResolveFamily(request.FontFamily);
            IDWriteFontCollection* collection = ResolveLayoutCollection(&family);
            const u16 size = TextPolicy::ResolveSize(request.FontSize);
            const DWRITE_FONT_WEIGHT weight = (request.StyleFlags & TextStyle_Bold) ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
            const DWRITE_FONT_STYLE style = (request.StyleFlags & TextStyle_Italic) ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;

            IDWriteTextFormat* format = nullptr;
            HRESULT hr = resources->DWriteFactory->CreateTextFormat(ToWide(family), collection, weight, style, DWRITE_FONT_STRETCH_NORMAL,
                (f32)size, ToWide(S("en-us")), &format);
            if (FAILED(hr) || !format) return nullptr;
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            if (IsRtlParagraph(request.Text, request.Length))
            {
                format->SetReadingDirection(DWRITE_READING_DIRECTION_RIGHT_TO_LEFT);
            }

            IDWriteTextLayout* layout = nullptr;
            hr = resources->DWriteFactory->CreateTextLayout(ToWide(request.Text), request.Length, format, 1048576.0f, 65536.0f, &layout);
            format->Release();
            if (FAILED(hr) || !layout) return nullptr;

            IDWriteTextLayout2* layout2 = nullptr;
            IDWriteFontFallback* fallback = nullptr;
            if (SUCCEEDED(layout->QueryInterface(IID_PPV_ARGS(&layout2))) && layout2)
            {
                if (SUCCEEDED(resources->DWriteFactory->GetSystemFontFallback(&fallback)) && fallback)
                {
                    layout2->SetFontFallback(fallback);
                    fallback->Release();
                }
                layout2->Release();
            }

            IDWriteTypography* typography = nullptr;
            if (SUCCEEDED(resources->DWriteFactory->CreateTypography(&typography)) && typography)
            {
                const DWRITE_FONT_FEATURE features[] = {
                    { DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES, 1 },
                    { DWRITE_FONT_FEATURE_TAG_CONTEXTUAL_LIGATURES, 1 },
                    { DWRITE_FONT_FEATURE_TAG_KERNING, 1 },
                };
                for (u32 i = 0; i < ARRAYSIZE(features); i++) typography->AddFontFeature(features[i]);
                layout->SetTypography(typography, { 0, request.Length });
                typography->Release();
            }

            if (!ApplyLayoutStyle(layout, { 0, request.Length }, request.TextColor, request.StyleFlags))
            {
                layout->Release();
                return nullptr;
            }

            for (u32 i = 0; request.Spans && i < request.SpanCount; i++)
            {
                const Text::StyleSpan& span = request.Spans[i];
                if (span.Start >= request.Length || span.Length == 0) continue;
                const u64 rawEnd = (u64)span.Start + span.Length;
                const u32 end = rawEnd > request.Length ? request.Length : (u32)rawEnd;
                if (!ApplyLayoutStyle(layout, { span.Start, end - span.Start }, span.TextColor, span.StyleFlags))
                {
                    layout->Release();
                    return nullptr;
                }
            }

            DWRITE_TEXT_METRICS metrics = {};
            if (SUCCEEDED(layout->GetMetrics(&metrics)))
            {
                const f32 width = max(1.0f, metrics.widthIncludingTrailingWhitespace);
                layout->SetMaxWidth(width);
            }
            return layout;
        }

        void AllocateShapeStorage(SArena* arena, u32 glyphCount, u32 clusterCount, u32 runCount, u32 textLength, bool allocateCaretOffsets,
            Text::ShapedText* shaped)
        {
            shaped->Glyphs = glyphCount ? (Text::ShapedGlyph*)SArena_Alloc(arena, (size_t)glyphCount * sizeof(Text::ShapedGlyph),
                                              alignof(Text::ShapedGlyph))
                                        : nullptr;
            shaped->Clusters = clusterCount ? (Text::ShapedCluster*)SArena_Alloc(arena, (size_t)clusterCount * sizeof(Text::ShapedCluster),
                                                  alignof(Text::ShapedCluster))
                                            : nullptr;
            shaped->LogicalClusters = clusterCount ? (u32*)SArena_Alloc(arena, (size_t)clusterCount * sizeof(u32), alignof(u32)) : nullptr;
            shaped->Runs = runCount
                               ? (Text::ShapedRun*)SArena_Alloc(arena, (size_t)runCount * sizeof(Text::ShapedRun), alignof(Text::ShapedRun))
                               : nullptr;
            shaped->CaretOffsets =
                allocateCaretOffsets ? (f32*)SArena_Alloc(arena, ((size_t)textLength + 1) * sizeof(f32), alignof(f32)) : nullptr;
        }

        bool ShapeDirectWrite(const Text::ShapeRequest& request, SArena* arena, Text::ShapedText* outText)
        {
            Perf::CountText(Perf::Counter::TextShaped);
            if (!g_rendererState || !arena || !outText) return false;
            const size_t arenaPosition = arena->Used;
            Text::ShapedText shaped = {};

            IDWriteTextLayout* layout = CreateShapingLayout(request);
            if (!layout) return false;

            shaped.PrimaryMetrics = GetCachedFontMetrics(request.FontFamily, request.FontSize, request.StyleFlags);

            DWRITE_LINE_METRICS lineMetrics = {};
            UINT32 actualLineCount = 0;
            if (SUCCEEDED(layout->GetLineMetrics(&lineMetrics, 1, &actualLineCount)) && actualLineCount > 0)
            {
                shaped.PrimaryMetrics.Ascent = lineMetrics.baseline;
                shaped.PrimaryMetrics.Descent = max(0.0f, lineMetrics.height - lineMetrics.baseline);
                shaped.PrimaryMetrics.Leading = 0.0f;
                shaped.PrimaryMetrics.LineHeight = lineMetrics.height;
            }

            CountingTextRenderer counter;
            if (FAILED(layout->Draw(nullptr, &counter, 0.0f, 0.0f)))
            {
                layout->Release();
                SArena_Restore(arena, arenaPosition);
                return false;
            }
            if (counter.RunCount > UINT16_MAX)
            {
                layout->Release();
                SArena_Restore(arena, arenaPosition);
                return false;
            }

            AllocateShapeStorage(arena, counter.GlyphCount, counter.ClusterCount, counter.RunCount, request.Length, true, &shaped);

            ShapedTextOwner* owner = (ShapedTextOwner*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ShapedTextOwner));
            if (!owner)
            {
                layout->Release();
                SArena_Restore(arena, arenaPosition);
                return false;
            }
            owner->RefCount = 1;

            CollectingTextRenderer collector(&shaped, owner, counter.GlyphCount, counter.ClusterCount, counter.RunCount, request.TextColor,
                request.StyleFlags);
            if (FAILED(layout->Draw(nullptr, &collector, 0.0f, 0.0f)))
            {
                layout->Release();
                ReleaseShapedTextOwner(owner);
                SArena_Restore(arena, arenaPosition);
                return false;
            }

            for (u32 position = 0; position <= request.Length; position++)
            {
                FLOAT x = 0.0f;
                FLOAT y = 0.0f;
                DWRITE_HIT_TEST_METRICS hit = {};
                HRESULT hr = position < request.Length ? layout->HitTestTextPosition(position, FALSE, &x, &y, &hit)
                                                       : layout->HitTestTextPosition(request.Length - 1, TRUE, &x, &y, &hit);
                shaped.CaretOffsets[position] = SUCCEEDED(hr) ? x : (position > 0 ? shaped.CaretOffsets[position - 1] : 0.0f);
            }

            for (u32 i = 0; i < shaped.ClusterCount; i++)
            {
                Text::ShapedCluster& cluster = shaped.Clusters[i];
                const u32 textEnd = min(cluster.TextStart + cluster.TextLength, request.Length);
                const f32 a = shaped.CaretOffsets[min(cluster.TextStart, request.Length)];
                const f32 b = shaped.CaretOffsets[textEnd];
                cluster.X = min(a, b);
                cluster.Advance = fabsf(b - a);
            }

            if (shaped.ClusterCount > 1)
            {
                std::stable_sort(shaped.Clusters, shaped.Clusters + shaped.ClusterCount,
                    [](const Text::ShapedCluster& left, const Text::ShapedCluster& right)
                    {
                        if (left.X != right.X) return left.X < right.X;
                        return left.TextStart < right.TextStart;
                    });
            }

            for (u32 i = 0; i < shaped.ClusterCount; i++) shaped.LogicalClusters[i] = i;
            if (shaped.ClusterCount > 1)
            {
                std::sort(shaped.LogicalClusters, shaped.LogicalClusters + shaped.ClusterCount,
                    [&shaped](u32 a, u32 b)
                    {
                        const Text::ShapedCluster& left = shaped.Clusters[a];
                        const Text::ShapedCluster& right = shaped.Clusters[b];
                        return left.TextStart < right.TextStart
                               || (left.TextStart == right.TextStart && left.TextLength < right.TextLength);
                    });
            }

            DWRITE_TEXT_METRICS metrics = {};
            if (SUCCEEDED(layout->GetMetrics(&metrics)))
            {
                shaped.Width = metrics.widthIncludingTrailingWhitespace;
            }
            shaped.TextLength = request.Length;
            shaped.RasterGeneration = 0;
            shaped.BackendOwner = owner;
            shaped.OwnsBackendOwner = true;
            layout->Release();
            *outText = shaped;
            return true;
        }

        void BindShapeGlyphRecords(Text::ShapedText* shaped)
        {
            const u32 generation = GlyphAtlas::GetGlyphRecordGeneration();
            if (!shaped || shaped->RasterGeneration == generation) return;

            for (u32 glyphIndex = 0; glyphIndex < shaped->GlyphCount; glyphIndex++)
            {
                Text::ShapedGlyph& glyph = shaped->Glyphs[glyphIndex];
                if (glyph.RunIndex >= shaped->RunCount)
                {
                    glyph.RecordId = GlyphAtlas::InvalidGlyphRecord;
                    continue;
                }
                const Text::ShapedRun& run = shaped->Runs[glyph.RunIndex];
                glyph.RecordId = GlyphAtlas::ResolveGlyphRecord(run.FontId, glyph.GlyphIndex, PhysicalSize64ForDraw(run.FontSize));
            }
            shaped->RasterGeneration = generation;
        }

        void DrawShapedText(Text::ShapedText* shaped, const SChar* text, u32 textLength, f32 originX, f32 originTop, u32 rangeStart = 0,
            u32 rangeLength = UINT32_MAX, const Color* overrideColor = nullptr, const u32* visualClusters = nullptr,
            u32 visualClusterCount = 0)
        {
            if (!shaped || !g_frameState) return;
            BindShapeGlyphRecords(shaped);
            rangeStart = min(rangeStart, shaped->TextLength);
            const u32 rangeEnd = min(shaped->TextLength, rangeStart + min(rangeLength, shaped->TextLength - rangeStart));
            const bool prepared = visualClusters != nullptr;
            const u32 drawClusterCount = prepared ? visualClusterCount : shaped->ClusterCount;

            const bool translationOnly = IsTranslationOnly(g_frameState->CurrentTransform);
            const ShadingType shading = ResolveMonochromeGlyphShading(translationOnly);
            DrawListReserveGlyphs(shaped->GlyphCount);
            const ClipEntry clip = DrawListCurrentClip();
            const u32 overridePackedColor = overrideColor ? PackGlyphColor(*overrideColor, g_frameState->CurrentOpacity) : 0;
            const f32 primaryBaselineY = originTop + shaped->PrimaryMetrics.Ascent;
            GlyphPlacementResolver placementResolver = {
                translationOnly,
                false,
                g_frameState->DpiScale,
                g_frameState->CurrentTransform.M31,
                g_frameState->CurrentTransform.M32,
            };
            u32 cachedRunIndex = UINT32_MAX;
            const Text::ShapedRun* cachedRun = nullptr;
            u32 cachedRunColor = 0;
            u16 cachedPhysicalSize64 = 0;

            for (u32 drawIndex = 0; drawIndex < drawClusterCount; drawIndex++)
            {
                const u32 clusterIndex = prepared ? visualClusters[drawIndex] : drawIndex;
                if (clusterIndex >= shaped->ClusterCount) continue;
                const Text::ShapedCluster& cluster = shaped->Clusters[clusterIndex];
                const u32 clusterEnd = min(shaped->TextLength, cluster.TextStart + cluster.TextLength);
                if (!prepared && (clusterEnd <= rangeStart || cluster.TextStart >= rangeEnd))
                {
                    continue;
                }
                if (cluster.RunIndex >= shaped->RunCount) continue;
                if (cachedRunIndex != cluster.RunIndex)
                {
                    cachedRunIndex = cluster.RunIndex;
                    cachedRun = &shaped->Runs[cluster.RunIndex];
                    cachedPhysicalSize64 = PhysicalSize64ForDraw(cachedRun->FontSize);
                    if (!overrideColor)
                    {
                        cachedRunColor = PackGlyphColor(cachedRun->TextColor, g_frameState->CurrentOpacity);
                    }
                }
                const Text::ShapedRun& run = *cachedRun;
                const u32 packedColor = overrideColor ? overridePackedColor : cachedRunColor;
                const bool cpuCull = !LogicalHorizontalRangeInsideClip(clip, originX + cluster.X, originX + cluster.X + cluster.Advance);

                f32 baselineY = primaryBaselineY;
                if (cluster.GlyphCount > 0 && cluster.GlyphStart < shaped->GlyphCount)
                {
                    baselineY = originTop + shaped->Glyphs[cluster.GlyphStart].Y;
                }

                const bool colorCluster = cluster.IsColor;
                if (colorCluster && text && cluster.TextStart < textLength && cluster.TextLength <= textLength - cluster.TextStart)
                {
                    DrawColorClusterAtLogicalBaseline(run.FontId, run.FontHandle, text + cluster.TextStart, cluster.TextLength,
                        originX + cluster.X, baselineY, cachedPhysicalSize64, packedColor, cpuCull, &placementResolver);
                    continue;
                }

                for (u32 glyphOffset = 0; glyphOffset < cluster.GlyphCount; glyphOffset++)
                {
                    const u32 glyphIndex = cluster.GlyphStart + glyphOffset;
                    if (glyphIndex >= shaped->GlyphCount) break;
                    Text::ShapedGlyph& glyph = shaped->Glyphs[glyphIndex];

                    GlyphAtlas::Placement placement = placementResolver.Resolve(originX + glyph.X, originTop + glyph.Y);
                    const GlyphAtlas::Entry* entry = glyph.RecordId != GlyphAtlas::InvalidGlyphRecord ? GlyphAtlas::AcquireGlyph(glyph.RecordId, run.FontHandle, placement) : nullptr;
                    if (!entry && glyph.RecordId == GlyphAtlas::InvalidGlyphRecord)
                    {
                        entry = GlyphAtlas::AcquireGlyph(run.FontId, run.FontHandle, glyph.GlyphIndex, cachedPhysicalSize64, placement);
                    }
                    if (entry)
                    {
                        RecordGlyphQuad(entry, placement.BaselineX, placement.BaselineY, packedColor, shading, cpuCull);
                    }
                }
            }

            bool hasDecoratedRun = false;
            for (u32 runIndex = 0; runIndex < shaped->RunCount; runIndex++)
            {
                if (TextPolicy::HasDecoration(shaped->Runs[runIndex].StyleFlags))
                {
                    hasDecoratedRun = true;
                    break;
                }
            }
            if (!hasDecoratedRun) return;

            for (u32 drawIndex = 0; drawIndex < drawClusterCount;)
            {
                const u32 clusterIndex = prepared ? visualClusters[drawIndex] : drawIndex;
                if (clusterIndex >= shaped->ClusterCount)
                {
                    drawIndex++;
                    continue;
                }
                const Text::ShapedCluster& first = shaped->Clusters[clusterIndex];
                const u32 firstEnd = min(shaped->TextLength, first.TextStart + first.TextLength);
                if (!prepared && (firstEnd <= rangeStart || first.TextStart >= rangeEnd))
                {
                    drawIndex++;
                    continue;
                }
                if (first.RunIndex >= shaped->RunCount)
                {
                    drawIndex++;
                    continue;
                }

                const Text::ShapedRun& run = shaped->Runs[first.RunIndex];
                if (!TextPolicy::HasDecoration(run.StyleFlags))
                {
                    drawIndex++;
                    continue;
                }

                f32 start = first.X;
                f32 end = first.X + first.Advance;
                u32 next = drawIndex + 1;
                while (next < drawClusterCount)
                {
                    const u32 nextClusterIndex = prepared ? visualClusters[next] : next;
                    if (nextClusterIndex >= shaped->ClusterCount)
                    {
                        next++;
                        continue;
                    }
                    const Text::ShapedCluster& cluster = shaped->Clusters[nextClusterIndex];
                    const u32 clusterTextEnd = min(shaped->TextLength, cluster.TextStart + cluster.TextLength);
                    if (!prepared && (clusterTextEnd <= rangeStart || cluster.TextStart >= rangeEnd))
                    {
                        next++;
                        continue;
                    }
                    const f32 clusterEnd = cluster.X + cluster.Advance;
                    if (cluster.RunIndex != first.RunIndex || cluster.X > end + 0.5f || clusterEnd < start - 0.5f)
                    {
                        break;
                    }
                    start = min(start, cluster.X);
                    end = max(end, cluster.X + cluster.Advance);
                    next++;
                }

                f32 baselineY = originTop + shaped->PrimaryMetrics.Ascent;
                if (first.GlyphCount > 0 && first.GlyphStart < shaped->GlyphCount)
                {
                    baselineY = originTop + shaped->Glyphs[first.GlyphStart].Y;
                }
                TextPolicy::DrawDecorations(originX + start, baselineY, end - start, overrideColor ? *overrideColor : run.TextColor,
                    run.Metrics, run.StyleFlags);
                drawIndex = next;
            }
        }

        u32 FitShapedPrefix(const Text::ShapedText& shaped, f32 budget)
        {
            u32 textPosition = 0;
            f32 width = 0.0f;
            for (u32 logicalIndex = 0; logicalIndex < shaped.ClusterCount && textPosition < shaped.TextLength; logicalIndex++)
            {
                const u32 clusterIndex = shaped.LogicalClusters ? shaped.LogicalClusters[logicalIndex] : logicalIndex;
                if (clusterIndex >= shaped.ClusterCount) continue;
                const Text::ShapedCluster& cluster = shaped.Clusters[clusterIndex];
                if (cluster.TextStart < textPosition) continue;
                if (cluster.TextStart != textPosition || width + cluster.Advance > budget) break;
                width += cluster.Advance;
                textPosition += cluster.TextLength;
            }
            return textPosition;
        }

        void DrawStringImpl(const SChar* chars, u32 length, Rect32 rect, Color color, const SChar* fontFamily, u16 fontSize,
            TextAlign align, TextOverflow overflow, u16 styleFlags)
        {
            if (!chars || length == 0 || !g_frameState) return;
            const u32 len = min(length, c_maxShapedTextLength);
            SArena* arena = &g_frameState->FrameArena;
            const size_t arenaPosition = arena->Used;

            Text::ShapeRequest request = {
                chars,
                len,
                TextPolicy::ResolveFamily(fontFamily),
                TextPolicy::ResolveSize(fontSize),
                styleFlags,
                {},
                nullptr,
                0,
            };
            Text::ShapedText shaped = {};
            if (!Text::Shape(request, arena, &shaped))
            {
                SArena_Restore(arena, arenaPosition);
                return;
            }

            Text::ShapedText ellipsis = {};
            f32 ellipsisWidth = 0.0f;
            const SChar ellipsisCharacter = u'\u2026';
            if (overflow == TextOverflow::Ellipsis)
            {
                Text::ShapeRequest ellipsisRequest = request;
                ellipsisRequest.Text = &ellipsisCharacter;
                ellipsisRequest.Length = 1;
                if (!Text::Shape(ellipsisRequest, arena, &ellipsis))
                {
                    Text::Release(&shaped);
                    SArena_Restore(arena, arenaPosition);
                    return;
                }
                ellipsisWidth = ellipsis.Width;
            }

            const TextPolicy::OverflowPlan plan =
                TextPolicy::PlanOverflow(overflow, rect, shaped.Width, shaped.PrimaryMetrics.LineHeight, ellipsisWidth);
            if (plan.Action == TextPolicy::OverflowAction::Skip)
            {
                Text::Release(&ellipsis);
                Text::Release(&shaped);
                SArena_Restore(arena, arenaPosition);
                return;
            }

            Text::ShapedText trimmed = {};
            Text::ShapedText* drawText = &shaped;
            const SChar* drawCharacters = chars;
            u32 drawLength = len;
            if (plan.Action == TextPolicy::OverflowAction::Trim)
            {
                const u32 prefixLength = FitShapedPrefix(shaped, plan.TrimBudget);
                SChar* trimmedCharacters = (SChar*)SArena_Alloc(arena, (size_t)(prefixLength + 1) * sizeof(SChar), alignof(SChar));
                if (prefixLength > 0)
                {
                    memcpy(trimmedCharacters, chars, (size_t)prefixLength * sizeof(SChar));
                }
                trimmedCharacters[prefixLength] = ellipsisCharacter;

                Text::ShapeRequest trimmedRequest = request;
                trimmedRequest.Text = trimmedCharacters;
                trimmedRequest.Length = prefixLength + 1;
                if (!Text::Shape(trimmedRequest, arena, &trimmed))
                {
                    Text::Release(&ellipsis);
                    Text::Release(&shaped);
                    SArena_Restore(arena, arenaPosition);
                    return;
                }
                drawText = &trimmed;
                drawCharacters = trimmedCharacters;
                drawLength = prefixLength + 1;
            }

            u8 horizontal = 0;
            u8 vertical = 0;
            DecomposeTextAlign(align, horizontal, vertical);
            const f32 originX = TextPolicy::ResolveOriginX(rect, drawText->Width, horizontal);
            const f32 baselineY = TextPolicy::ResolveBaselineY(rect, drawText->PrimaryMetrics, vertical);
            const f32 originTop = baselineY - drawText->PrimaryMetrics.Ascent;

            if (plan.Clip) PushClipRect(rect);
            DrawShapedText(drawText, drawCharacters, drawLength, originX, originTop, 0, UINT32_MAX, &color);
            if (plan.Clip) PopClipRect();

            Text::Release(&trimmed);
            Text::Release(&ellipsis);
            Text::Release(&shaped);
            SArena_Restore(arena, arenaPosition);
        }

        void DrawStyledString(const SChar* chars, u32 length, Rect32 position, Color defaultColor, const Text::StyleSpan* spans,
            u32 spanCount, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
        {
            if (!chars || length == 0 || !g_frameState) return;
            const u32 len = min(length, c_maxShapedTextLength);
            SArena* arena = &g_frameState->FrameArena;
            const size_t arenaPosition = arena->Used;
            Text::ShapeRequest request = {
                chars,
                len,
                TextPolicy::ResolveFamily(fontFamily),
                TextPolicy::ResolveSize(fontSize),
                styleFlags,
                defaultColor,
                spans,
                spanCount,
            };
            Text::ShapedText shaped = {};
            if (Text::Shape(request, arena, &shaped))
            {
                DrawShapedText(&shaped, chars, len, (f32)position.Left, (f32)position.Top);
                Text::Release(&shaped);
            }
            SArena_Restore(arena, arenaPosition);
        }

        constexpr size_t c_shapeCacheBudget = 4u * 1024u * 1024u;
        constexpr u32 c_shapeCacheCapacity = 1024;
        constexpr u32 c_shapeCacheIndexCapacity = c_shapeCacheCapacity * 2;

        struct CachedShape
        {
            Text::Internal::ShapeCacheKey Key;
            Text::ShapedText Shaped;
        };

        struct ShapeCache
        {
            SArena Arena;
            CachedShape Entries[c_shapeCacheCapacity];
            Text::Internal::FixedHashIndex<c_shapeCacheIndexCapacity> Index;
            u32 Count;
        };

        ShapeCache g_shapeCache = {};

        Color ShapeColorAt(const Text::ShapeRequest& request, u32 position)
        {
            for (u32 i = 0; i < request.SpanCount; i++)
            {
                const Text::StyleSpan& span = request.Spans[i];
                if (position >= span.Start && position < span.Start + span.Length)
                {
                    return span.TextColor;
                }
            }
            return request.TextColor;
        }

        void CloneShape(const Text::ShapedText& source, const Text::ShapeRequest& request, SArena* arena, Text::ShapedText* outText)
        {
            *outText = source;
            AllocateShapeStorage(arena, source.GlyphCount, source.ClusterCount, source.RunCount, source.TextLength,
                source.CaretOffsets != nullptr, outText);

            if (source.GlyphCount) memcpy(outText->Glyphs, source.Glyphs, (size_t)source.GlyphCount * sizeof(Text::ShapedGlyph));
            if (source.ClusterCount) memcpy(outText->Clusters, source.Clusters, (size_t)source.ClusterCount * sizeof(Text::ShapedCluster));
            if (source.ClusterCount)
            {
                if (source.LogicalClusters)
                {
                    memcpy(outText->LogicalClusters, source.LogicalClusters, (size_t)source.ClusterCount * sizeof(u32));
                }
                else
                {
                    for (u32 i = 0; i < source.ClusterCount; i++) outText->LogicalClusters[i] = i;
                }
            }
            if (source.RunCount) memcpy(outText->Runs, source.Runs, (size_t)source.RunCount * sizeof(Text::ShapedRun));
            if (source.CaretOffsets) memcpy(outText->CaretOffsets, source.CaretOffsets, ((size_t)source.TextLength + 1) * sizeof(f32));
            for (u32 runIndex = 0; runIndex < outText->RunCount; runIndex++)
            {
                u32 textPosition = 0;
                for (u32 clusterIndex = 0; clusterIndex < outText->ClusterCount; clusterIndex++)
                {
                    if (outText->Clusters[clusterIndex].RunIndex == runIndex)
                    {
                        textPosition = outText->Clusters[clusterIndex].TextStart;
                        break;
                    }
                }
                outText->Runs[runIndex].TextColor = ShapeColorAt(request, textPosition);
            }
            RetainShapedTextOwner((ShapedTextOwner*)source.BackendOwner);
            outText->OwnsBackendOwner = true;
        }

        void ClearShapeCache()
        {
            for (u32 i = 0; i < g_shapeCache.Count; i++)
            {
                ReleaseShapedTextOwner((ShapedTextOwner*)g_shapeCache.Entries[i].Shaped.BackendOwner);
            }
            g_shapeCache.Index.Clear();
            g_shapeCache.Count = 0;
            if (g_shapeCache.Arena.Base) SArena_ResetAndDecommit(&g_shapeCache.Arena);
        }

        bool ShapeCached(const Text::ShapeRequest& request, SArena* arena, Text::ShapedText* outText)
        {
            Text::ShapeRequest normalized = request;
            normalized.FontFamily = TextPolicy::ResolveFamily(request.FontFamily);
            normalized.FontSize = TextPolicy::ResolveSize(request.FontSize);
            const SChar* family = normalized.FontFamily;
            const u64 hash = Text::Internal::ShapeRequestHash(normalized, family);
            const u32 cachedIndex = g_shapeCache.Index.Find(hash, [&](u32 entryIndex)
            {
                return Text::Internal::ShapeRequestMatches(g_shapeCache.Entries[entryIndex].Key, normalized, family, hash);
            });
            if (cachedIndex != UINT32_MAX)
            {
                BindShapeGlyphRecords(&g_shapeCache.Entries[cachedIndex].Shaped);
                CloneShape(g_shapeCache.Entries[cachedIndex].Shaped, normalized, arena, outText);
                return true;
            }

            const size_t estimatedBytes =
                (size_t)normalized.Length
                    * (sizeof(Text::ShapedGlyph) + sizeof(Text::ShapedCluster) + sizeof(u32) + sizeof(Text::ShapedRun) + sizeof(f32))
                + 4096;
            if (estimatedBytes > c_shapeCacheBudget)
            {
                return ShapeDirectWrite(normalized, arena, outText);
            }

            if (!g_shapeCache.Arena.Base) g_shapeCache.Arena = SArena_MakeSmall();
            if (g_shapeCache.Count == c_shapeCacheCapacity || g_shapeCache.Arena.Used + estimatedBytes > c_shapeCacheBudget)
            {
                Perf::Count(Perf::Counter::TextCacheResets);
                ClearShapeCache();
            }

            const size_t cacheMark = g_shapeCache.Arena.Used;
            Text::ShapedText shaped = {};
            if (!ShapeDirectWrite(normalized, &g_shapeCache.Arena, &shaped))
            {
                SArena_Restore(&g_shapeCache.Arena, cacheMark);
                return false;
            }

            const u32 entryIndex = g_shapeCache.Count;
            CachedShape& cached = g_shapeCache.Entries[entryIndex];
            if (!Text::Internal::StoreShapeCacheKey(&g_shapeCache.Arena, c_shapeCacheBudget, normalized, family, hash, &cached.Key))
            {
                CloneShape(shaped, normalized, arena, outText);
                ReleaseShapedTextOwner((ShapedTextOwner*)shaped.BackendOwner);
                SArena_Restore(&g_shapeCache.Arena, cacheMark);
                return true;
            }

            g_shapeCache.Count++;
            cached.Shaped = shaped;
            S_FAIL_IF(!g_shapeCache.Index.Insert(hash, entryIndex));
            BindShapeGlyphRecords(&cached.Shaped);
            CloneShape(cached.Shaped, normalized, arena, outText);
            return true;
        }
    }

    namespace Text::Backend
    {
        bool Shape(const ShapeRequest& request, SArena* arena, ShapedText* outText)
        {
            if (!outText) return false;
            *outText = {};
            if (!request.Text || request.Length == 0) return true;
            return ShapeCached(request, arena, outText);
        }

        void Release(ShapedText* text)
        {
            if (!text) return;
            if (text->OwnsBackendOwner) ReleaseShapedTextOwner((ShapedTextOwner*)text->BackendOwner);
            text->BackendOwner = nullptr;
            text->OwnsBackendOwner = false;
        }

        void ClearCache() { ClearShapeCache(); }
    }

    template <typename Range, typename StyleOf>
    static Text::StyleSpan* CreateStyleSpans(SArena* arena, const Range* ranges, u32 rangeCount, u32 textLength, StyleOf styleOf,
        u32* outSpanCount)
    {
        *outSpanCount = 0;
        if (!ranges || rangeCount == 0) return nullptr;

        Text::StyleSpan* spans =
            (Text::StyleSpan*)SArena_Alloc(arena, (size_t)rangeCount * sizeof(Text::StyleSpan), alignof(Text::StyleSpan));
        u32 cursor = 0;
        for (u32 i = 0; i < rangeCount; i++)
        {
            const u32 start = max(cursor, ranges[i].StartPosition);
            if (start >= textLength) break;
            const u64 rawEnd = (u64)ranges[i].StartPosition + ranges[i].Length;
            const u32 end = rawEnd > textLength ? textLength : (u32)rawEnd;
            if (start >= end) continue;
            spans[(*outSpanCount)++] = {
                start,
                end - start,
                ranges[i].TextColor,
                styleOf(ranges[i]),
            };
            cursor = end;
        }
        return spans;
    }

    void DrawString(SString text, Rect32 rect, Color color, const SChar* fontFamily, u16 fontSize, TextAlign align, TextOverflow overflow,
        u16 styleFlags)
    {
        if (!text.Data || text.Data->Length == 0) return;
        DrawStringImpl(text.Data->Base, text.Data->Length, rect, color, fontFamily, fontSize, align, overflow, styleFlags);
    }

    void DrawShapedRange(Text::ShapedText* shaped, const SChar* characters, u32 start, u32 length, Rect32 rect, Color color, TextAlign align, TextOverflow overflow, const SChar* fontFamily, u16 fontSize, u16 styleFlags, const u32* visualClusters, u32 visualClusterCount)
    {
        if (!shaped || !characters || length == 0 || color.A == 0 || !g_frameState) return;

        f32 left = 0.0f;
        f32 right = shaped->Width;
        if (start != 0 || length != shaped->TextLength)
        {
            Text::RangeBounds(*shaped, start, length, &left, &right);
        }
        const f32 width = right - left;
        if (overflow == TextOverflow::Ellipsis && width > (f32)(rect.Right - rect.Left))
        {
            DrawStringImpl(characters + start, length, rect, color, fontFamily, fontSize, align, overflow, styleFlags);
            return;
        }
        u8 horizontal = 0;
        u8 vertical = 0;
        DecomposeTextAlign(align, horizontal, vertical);

        f32 originX = (f32)rect.Left - left;
        const f32 availableWidth = (f32)(rect.Right - rect.Left);
        if (horizontal == 1)
        {
            originX = (f32)rect.Left + (availableWidth - width) * 0.5f - left;
        }
        else if (horizontal == 2)
        {
            originX = (f32)rect.Right - width - left;
        }

        const f32 baselineY = TextPolicy::ResolveBaselineY(rect, shaped->PrimaryMetrics, vertical);
        const bool clip = overflow != TextOverflow::Visible && (width > availableWidth || shaped->PrimaryMetrics.LineHeight > (f32)(rect.Bottom - rect.Top));
        if (clip) PushClipRect(rect);
        DrawShapedText(shaped, characters, shaped->TextLength, originX, baselineY - shaped->PrimaryMetrics.Ascent, start, length, &color, visualClusters, visualClusterCount);
        if (clip) PopClipRect();
    }

    void DrawString(SString text, Rect32 position, Color defaultColor, const TextColorRange* colorRanges, u32 rangeCount,
        const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!text.Data || text.Data->Length == 0) return;
        const u32 length = min(text.Data->Length, c_maxShapedTextLength);

        SArena* arena = &g_frameState->FrameArena;
        const size_t arenaPosition = arena->Used;
        u32 spanCount = 0;
        Text::StyleSpan* spans = CreateStyleSpans(arena, colorRanges, rangeCount, length, [styleFlags](const TextColorRange&) { return styleFlags; }, &spanCount);
        DrawStyledString(text.Data->Base, length, position, defaultColor, spans, spanCount, fontFamily, fontSize, styleFlags);
        SArena_Restore(arena, arenaPosition);
    }

    void DrawString(SString text, Rect32 position, Color defaultColor, const TextStyleRange* styleRanges, u32 rangeCount,
        const SChar* fontFamily, u16 fontSize)
    {
        if (!text.Data || text.Data->Length == 0) return;
        const u32 length = min(text.Data->Length, c_maxShapedTextLength);

        SArena* arena = &g_frameState->FrameArena;
        const size_t arenaPosition = arena->Used;
        u32 spanCount = 0;
        Text::StyleSpan* spans = CreateStyleSpans(arena, styleRanges, rangeCount, length, [](const TextStyleRange& range) { return range.StyleFlags; }, &spanCount);
        DrawStyledString(text.Data->Base, length, position, defaultColor, spans, spanCount, fontFamily, fontSize, TextStyle_None);
        SArena_Restore(arena, arenaPosition);
    }

    void DrawTextDecorations(Rect32 rect, Color color, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!TextPolicy::HasDecoration(styleFlags) || color.A == 0 || rect.Right <= rect.Left || rect.Bottom <= rect.Top) return;

        const FontMetrics metrics = GetCachedFontMetrics(fontFamily, fontSize, styleFlags);
        PushClipRect(rect);
        TextPolicy::DrawDecorations((f32)rect.Left, (f32)rect.Top + metrics.Ascent, (f32)(rect.Right - rect.Left), color, metrics, styleFlags);
        PopClipRect();
    }

    static bool ShapePlainText(const SChar* characters, u32 length, const SChar* fontFamily, u16 fontSize, u16 styleFlags, Color color, SArena* arena, Text::ShapedText* shaped)
    {
        const Text::ShapeRequest request = {
            characters,
            min(length, c_maxShapedTextLength),
            TextPolicy::ResolveFamily(fontFamily),
            TextPolicy::ResolveSize(fontSize),
            styleFlags,
            color,
            nullptr,
            0,
        };
        return Text::Shape(request, arena, shaped);
    }

    static bool EncodeIconGlyph(Icons::Icon icon, Icons::FontGlyph* outGlyph, SChar characters[2], u32* outLength)
    {
        const Icons::Symbol symbol = Icons::Resolve(icon);
        if (symbol.Kind == Icons::SymbolKind::None) return false;

        if (symbol.Kind != Icons::SymbolKind::GlyphInFamily)
        {
            static const bool loggedUnsupportedSymbol = []()
            {
                Log::Error("Renderer: D3D11 backend cannot draw named system symbols");
                return true;
            }();
            (void)loggedUnsupportedSymbol;
            return false;
        }

        if (!symbol.Glyph.Family || symbol.Glyph.Codepoint == 0 || symbol.Glyph.Codepoint > 0x10FFFF)
        {
            return false;
        }
        *outGlyph = symbol.Glyph;
        *outLength = SChar_EncodeUtf16(symbol.Glyph.Codepoint, characters);
        return true;
    }

    static bool ShapeIcon(Icons::Icon icon, u16 fontSize, Color color, SArena* arena, SChar characters[2], u32* characterCount, Text::ShapedText* shaped)
    {
        Icons::FontGlyph glyph = {};
        if (!EncodeIconGlyph(icon, &glyph, characters, characterCount))
        {
            return false;
        }
        return ShapePlainText(characters, *characterCount, glyph.Family, fontSize, TextStyle_None, color, arena, shaped);
    }

    static bool ShapeInkBounds(const Text::ShapedText& shaped, f32* outLeft, f32* outRight)
    {
        bool found = false;
        f32 left = 0.0f;
        f32 right = 0.0f;
        for (u32 i = 0; i < shaped.GlyphCount; i++)
        {
            const Text::ShapedGlyph& glyph = shaped.Glyphs[i];
            if (glyph.RunIndex >= shaped.RunCount) continue;
            const Text::ShapedRun& run = shaped.Runs[glyph.RunIndex];
            const DWriteFontHandle* font = (const DWriteFontHandle*)run.FontHandle;
            if (!font || !font->Face) continue;

            DWRITE_FONT_METRICS fontMetrics = {};
            font->Face->GetMetrics(&fontMetrics);
            if (fontMetrics.designUnitsPerEm == 0) continue;

            DWRITE_GLYPH_METRICS glyphMetrics = {};
            if (FAILED(font->Face->GetDesignGlyphMetrics(&glyph.GlyphIndex, 1, &glyphMetrics, FALSE)))
            {
                continue;
            }

            const f32 scale = (f32)run.FontSize / (f32)fontMetrics.designUnitsPerEm;
            const f32 glyphLeft = glyph.X + (f32)glyphMetrics.leftSideBearing * scale;
            const f32 glyphRight = glyph.X + ((f32)glyphMetrics.advanceWidth - (f32)glyphMetrics.rightSideBearing) * scale;
            left = found ? min(left, glyphLeft) : glyphLeft;
            right = found ? max(right, glyphRight) : glyphRight;
            found = true;
        }
        if (found)
        {
            *outLeft = left;
            *outRight = right;
        }
        return found;
    }

    void DrawIcon(Icons::Icon icon, Rect32 position, Color color, u16 fontSize, TextAlign align)
    {
        if (TextPolicy::DrawImageIcon(icon, position, color, fontSize, align)) return;

        SArena* arena = &g_frameState->FrameArena;
        const size_t arenaPosition = arena->Used;
        SChar characters[2] = {};
        u32 characterCount = 0;
        Text::ShapedText shaped = {};
        if (!ShapeIcon(icon, fontSize, color, arena, characters, &characterCount, &shaped))
        {
            SArena_Restore(arena, arenaPosition);
            return;
        }

        u8 hAlign, vAlign;
        DecomposeTextAlign(align, hAlign, vAlign);

        f32 originX = (f32)position.Left;
        const f32 baselineY = TextPolicy::ResolveIconBaselineY(position, shaped.PrimaryMetrics, vAlign);

        if (hAlign != 0)
        {
            f32 inkLeft = 0.0f;
            f32 inkRight = shaped.Width;
            ShapeInkBounds(shaped, &inkLeft, &inkRight);
            if (hAlign == 1)
            {
                originX = ((f32)position.Left + (f32)position.Right) * 0.5f - (inkLeft + inkRight) * 0.5f;
            }
            else if (hAlign == 2)
            {
                originX = (f32)position.Right - inkRight;
            }
        }

        DrawShapedText(&shaped, characters, characterCount, originX, baselineY - shaped.PrimaryMetrics.Ascent, 0, UINT32_MAX, &color);
        Text::Release(&shaped);
        SArena_Restore(arena, arenaPosition);
    }

    InlineMetrics MeasureIcon(Icons::Icon icon, u16 fontSize)
    {
        InlineMetrics imageMetrics = {};
        if (TextPolicy::MeasureImageIcon(icon, fontSize, &imageMetrics)) return imageMetrics;

        SArena* arena = &g_frameState->FrameArena;
        const size_t arenaPosition = arena->Used;
        SChar characters[2] = {};
        u32 characterCount = 0;
        Text::ShapedText shaped = {};
        if (!ShapeIcon(icon, fontSize, {}, arena, characters, &characterCount, &shaped))
        {
            SArena_Restore(arena, arenaPosition);
            return {};
        }

        const Size16 natural = { TextPolicy::SaturateDimension(shaped.Width),
            TextPolicy::SaturateDimension(shaped.PrimaryMetrics.LineHeight) };

        const InlineMetrics result =
            TextPolicy::ResolveIconBox(natural, shaped.PrimaryMetrics, TextPolicy::StrutMetrics(TextPolicy::ResolveSize(fontSize)));
        Text::Release(&shaped);
        SArena_Restore(arena, arenaPosition);
        return result;
    }

    Size16 MeasureString(const SChar* chars, u32 length, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!chars || length == 0) return { 0, 0 };
        SArena* arena = &g_frameState->FrameArena;
        const size_t arenaPosition = arena->Used;
        Text::ShapedText shaped = {};
        Size16 result = {};
        if (ShapePlainText(chars, length, fontFamily, fontSize, styleFlags, {}, arena, &shaped))
        {
            result = {
                TextPolicy::SaturateDimension(shaped.Width),
                TextPolicy::SaturateDimension(shaped.PrimaryMetrics.LineHeight),
            };
            Text::Release(&shaped);
        }
        SArena_Restore(arena, arenaPosition);
        return result;
    }

    Size16 MeasureString(SString text, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!text.Data || text.Data->Length == 0) return { 0, 0 };
        return MeasureString(text.Data->Base, text.Data->Length, fontFamily, fontSize, styleFlags);
    }

    u32 HitTestString(const SChar* chars, u32 length, f32 relativeX, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!chars || length == 0) return 0;
        SArena* arena = &g_frameState->FrameArena;
        const size_t arenaPosition = arena->Used;
        Text::ShapedText shaped = {};
        u32 result = 0;
        if (ShapePlainText(chars, length, fontFamily, fontSize, styleFlags, {}, arena, &shaped))
        {
            result = Text::HitTest(shaped, relativeX);
            Text::Release(&shaped);
        }
        SArena_Restore(arena, arenaPosition);
        return result;
    }

    u32 HitTestString(SString text, f32 relativeX, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!text.Data) return 0;
        return HitTestString(text.Data->Base, text.Data->Length, relativeX, fontFamily, fontSize, styleFlags);
    }

    void MeasureCaretOffsets(const SChar* chars, u32 length, const u32* positions, u32 positionCount, f32* outWidths,
        const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!outWidths || positionCount == 0) return;
        if (!chars || !positions || length == 0)
        {
            for (u32 i = 0; i < positionCount; i++) outWidths[i] = 0.0f;
            return;
        }
        SArena* arena = &g_frameState->FrameArena;
        const size_t arenaPosition = arena->Used;
        Text::ShapedText shaped = {};
        if (ShapePlainText(chars, length, fontFamily, fontSize, styleFlags, {}, arena, &shaped))
        {
            Text::MeasureCaretOffsets(shaped, positions, positionCount, outWidths);
            Text::Release(&shaped);
        }
        else
        {
            for (u32 i = 0; i < positionCount; i++) outWidths[i] = 0.0f;
        }
        SArena_Restore(arena, arenaPosition);
    }

    void MeasureCaretOffsets(SString text, const u32* positions, u32 positionCount, f32* outWidths, const SChar* fontFamily, u16 fontSize,
        u16 styleFlags)
    {
        MeasureCaretOffsets(text.Data ? text.Data->Base : nullptr, text.Data ? text.Data->Length : 0, positions, positionCount, outWidths,
            fontFamily, fontSize, styleFlags);
    }

    FontMetrics MeasureFontMetrics(const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        return GetCachedFontMetrics(fontFamily, fontSize, styleFlags);
    }

    void InitializeGlyphAtlas(SArena* permanentArena) { GlyphAtlas::Initialize(permanentArena); }

    void OnGlyphAtlasDeviceLoss()
    {
        ReleaseColorGlyphResources();
        GlyphAtlas::OnDeviceLost();
    }

    void OnGlyphAtlasRenderingParamsChange() { GlyphAtlas::OnRasterizationParamsChanged(); }

    namespace
    {
        struct GlyphRaster
        {
            u16 Width = 0;
            u16 Height = 0;
            i16 PhysicalOffsetX = 0;
            i16 PhysicalOffsetY = 0;
            u8* PixelsBGRA = nullptr;
        };

        bool CreateGlyphAnalysis(IDWriteFontFace* face, f32 emSize, u16 glyphIndex, DWRITE_RENDERING_MODE1 renderingMode,
            DWRITE_GRID_FIT_MODE gridFitMode, DWRITE_TEXT_ANTIALIAS_MODE antialiasMode, f32 phaseOffsetX, f32 phaseOffsetY,
            IDWriteGlyphRunAnalysis** out)
        {
            ProcessResources* processResources = &g_rendererState->ProcessResources;
            if (!processResources->DWriteFactory || !face || emSize <= 0.0f) return false;

            f32 advance = 0;
            DWRITE_GLYPH_OFFSET offset = { 0, 0 };
            DWRITE_GLYPH_RUN glyphRun = {};
            glyphRun.fontFace = face;
            glyphRun.fontEmSize = emSize;
            glyphRun.glyphCount = 1;
            glyphRun.glyphIndices = &glyphIndex;
            glyphRun.glyphAdvances = &advance;
            glyphRun.glyphOffsets = &offset;

            HRESULT hr = processResources->DWriteFactory->CreateGlyphRunAnalysis(&glyphRun, nullptr, renderingMode,
                DWRITE_MEASURING_MODE_NATURAL, gridFitMode, antialiasMode, phaseOffsetX, phaseOffsetY, out);
            return SUCCEEDED(hr) && *out;
        }

        bool RasterizeGlyphMasks(IDWriteFontFace* face, f32 emSize, u16 glyphIndex, f32 phaseOffsetX, f32 phaseOffsetY, SArena* arena,
            GlyphRaster* out)
        {
            const Target* target = g_rendererState->CurrentTarget;
            if (!face || !target || !target->TextRendering.RenderingParams) return false;

            DWRITE_RENDERING_MODE1 renderingMode = DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC;
            DWRITE_GRID_FIT_MODE gridFitMode = DWRITE_GRID_FIT_MODE_ENABLED;
            IDWriteFontFace3* face3 = nullptr;
            if (FAILED(face->QueryInterface(IID_PPV_ARGS(&face3))) || !face3) return false;
            HRESULT hr = face3->GetRecommendedRenderingMode(emSize, 96.0f, 96.0f, nullptr, FALSE, DWRITE_OUTLINE_THRESHOLD_ANTIALIASED,
                DWRITE_MEASURING_MODE_NATURAL, target->TextRendering.RenderingParams, &renderingMode, &gridFitMode);
            face3->Release();
            if (FAILED(hr)) return false;

            if (renderingMode == DWRITE_RENDERING_MODE1_DEFAULT || renderingMode == DWRITE_RENDERING_MODE1_OUTLINE)
            {
                renderingMode = DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC;
            }

            if (gridFitMode == DWRITE_GRID_FIT_MODE_DEFAULT)
            {
                gridFitMode = DWRITE_GRID_FIT_MODE_ENABLED;
            }

            IDWriteGlyphRunAnalysis* clearTypeAnalysis = nullptr;
            if (!CreateGlyphAnalysis(face, emSize, glyphIndex, renderingMode, gridFitMode, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE,
                    phaseOffsetX, phaseOffsetY, &clearTypeAnalysis))
            {
                return false;
            }

            IDWriteGlyphRunAnalysis* grayscaleAnalysis = nullptr;
            if (!CreateGlyphAnalysis(face, emSize, glyphIndex, renderingMode, gridFitMode, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                    phaseOffsetX, phaseOffsetY, &grayscaleAnalysis))
            {
                clearTypeAnalysis->Release();
                return false;
            }

            RECT clearTypeBounds = {};
            RECT grayscaleBounds = {};
            HRESULT clearTypeBoundsHr = clearTypeAnalysis->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &clearTypeBounds);
            // A grayscale analysis exposes its antialiased one-byte mask through the 1x1 texture type.
            HRESULT grayscaleBoundsHr = grayscaleAnalysis->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &grayscaleBounds);
            if (FAILED(clearTypeBoundsHr) || FAILED(grayscaleBoundsHr))
            {
                grayscaleAnalysis->Release();
                clearTypeAnalysis->Release();
                return false;
            }

            bool clearTypeEmpty = clearTypeBounds.right <= clearTypeBounds.left || clearTypeBounds.bottom <= clearTypeBounds.top;
            bool grayscaleEmpty = grayscaleBounds.right <= grayscaleBounds.left || grayscaleBounds.bottom <= grayscaleBounds.top;
            if (clearTypeEmpty && grayscaleEmpty)
            {
                grayscaleAnalysis->Release();
                clearTypeAnalysis->Release();
                *out = {};
                return true;
            }

            RECT unionBounds = clearTypeEmpty ? grayscaleBounds : clearTypeBounds;
            if (!grayscaleEmpty)
            {
                unionBounds.left = unionBounds.left < grayscaleBounds.left ? unionBounds.left : grayscaleBounds.left;
                unionBounds.top = unionBounds.top < grayscaleBounds.top ? unionBounds.top : grayscaleBounds.top;
                unionBounds.right = unionBounds.right > grayscaleBounds.right ? unionBounds.right : grayscaleBounds.right;
                unionBounds.bottom = unionBounds.bottom > grayscaleBounds.bottom ? unionBounds.bottom : grayscaleBounds.bottom;
            }

            u32 rasterW = (u32)(unionBounds.right - unionBounds.left);
            u32 rasterH = (u32)(unionBounds.bottom - unionBounds.top);
            if (rasterW > 0xFFFF || rasterH > 0xFFFF || unionBounds.left < INT16_MIN || unionBounds.left > INT16_MAX
                || unionBounds.top < INT16_MIN || unionBounds.top > INT16_MAX)
            {
                grayscaleAnalysis->Release();
                clearTypeAnalysis->Release();
                return false;
            }

            u32 bgraSize = rasterW * rasterH * 4;
            u8* bgra = (u8*)SArena_Alloc(arena, bgraSize, 16);
            memset(bgra, 0, bgraSize);

            if (!clearTypeEmpty)
            {
                u32 width = (u32)(clearTypeBounds.right - clearTypeBounds.left);
                u32 height = (u32)(clearTypeBounds.bottom - clearTypeBounds.top);
                u32 size = width * height * 3;
                u8* coverage = (u8*)SArena_Alloc(arena, size, 16);
                hr = clearTypeAnalysis->CreateAlphaTexture(DWRITE_TEXTURE_CLEARTYPE_3x1, &clearTypeBounds, coverage, size);
                if (FAILED(hr))
                {
                    grayscaleAnalysis->Release();
                    clearTypeAnalysis->Release();
                    return false;
                }

                u32 offsetX = (u32)(clearTypeBounds.left - unionBounds.left);
                u32 offsetY = (u32)(clearTypeBounds.top - unionBounds.top);
                for (u32 y = 0; y < height; y++)
                {
                    for (u32 x = 0; x < width; x++)
                    {
                        u32 src = (y * width + x) * 3;
                        u32 dst = ((y + offsetY) * rasterW + x + offsetX) * 4;
                        bgra[dst + 0] = coverage[src + 2];
                        bgra[dst + 1] = coverage[src + 1];
                        bgra[dst + 2] = coverage[src + 0];
                    }
                }
            }

            if (!grayscaleEmpty)
            {
                u32 width = (u32)(grayscaleBounds.right - grayscaleBounds.left);
                u32 height = (u32)(grayscaleBounds.bottom - grayscaleBounds.top);
                u32 size = width * height;
                u8* coverage = (u8*)SArena_Alloc(arena, size, 16);
                hr = grayscaleAnalysis->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &grayscaleBounds, coverage, size);
                if (FAILED(hr))
                {
                    grayscaleAnalysis->Release();
                    clearTypeAnalysis->Release();
                    return false;
                }

                u32 offsetX = (u32)(grayscaleBounds.left - unionBounds.left);
                u32 offsetY = (u32)(grayscaleBounds.top - unionBounds.top);
                for (u32 y = 0; y < height; y++)
                {
                    for (u32 x = 0; x < width; x++)
                    {
                        u32 src = y * width + x;
                        u32 dst = ((y + offsetY) * rasterW + x + offsetX) * 4;
                        bgra[dst + 3] = coverage[src];
                    }
                }
            }

            grayscaleAnalysis->Release();
            clearTypeAnalysis->Release();
            out->Width = (u16)rasterW;
            out->Height = (u16)rasterH;
            out->PhysicalOffsetX = (i16)unionBounds.left;
            out->PhysicalOffsetY = (i16)unionBounds.top;
            out->PixelsBGRA = bgra;
            return true;
        }
    }

    void ReleaseColorGlyphResources()
    {
        if (!g_rendererState) return;
        ColorGlyphResources* cg = &g_rendererState->ColorGlyph;
        S_RELEASE_AND_NULL(cg->ScratchTarget);
        S_RELEASE_AND_NULL(cg->ScratchTexture);
        S_RELEASE_AND_NULL(cg->StagingTexture);
        S_RELEASE_AND_NULL(cg->Brush);
        S_RELEASE_AND_NULL(cg->Context);
        S_RELEASE_AND_NULL(cg->Device);
        S_RELEASE_AND_NULL(cg->Factory);
        cg->ScratchWidth = 0;
        cg->ScratchHeight = 0;
        cg->StagingWidth = 0;
        cg->StagingHeight = 0;
    }

    namespace
    {
        bool EnsureColorGlyphResources()
        {
            ColorGlyphResources* cg = &g_rendererState->ColorGlyph;
            if (cg->Context && cg->Brush) return true;

            ID3D11Device* d3dDevice = g_rendererState->DeviceResources.Device;
            if (!d3dDevice) return false;

            if (!cg->Factory)
            {
                D2D1_FACTORY_OPTIONS opts = {};
                if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &opts, (void**)&cg->Factory)))
                {
                    return false;
                }
            }

            if (!cg->Device)
            {
                IDXGIDevice* dxgiDevice = nullptr;
                if (FAILED(d3dDevice->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgiDevice)) || !dxgiDevice) return false;
                HRESULT hr = cg->Factory->CreateDevice(dxgiDevice, &cg->Device);
                dxgiDevice->Release();
                if (FAILED(hr) || !cg->Device) return false;
            }

            if (!cg->Context)
            {
                ID2D1DeviceContext* baseCtx = nullptr;
                if (FAILED(cg->Device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &baseCtx)) || !baseCtx) return false;
                HRESULT hr = baseCtx->QueryInterface(__uuidof(ID2D1DeviceContext4), (void**)&cg->Context);
                baseCtx->Release();
                if (FAILED(hr) || !cg->Context) return false;
                cg->Context->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            }

            if (!cg->Brush)
            {
                if (FAILED(cg->Context->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &cg->Brush)))
                {
                    return false;
                }
            }
            return true;
        }

        bool EnsureColorGlyphScratch(u32 w, u32 h)
        {
            ColorGlyphResources* cg = &g_rendererState->ColorGlyph;
            if (cg->ScratchTarget && cg->ScratchWidth >= w && cg->ScratchHeight >= h) return true;

            u32 newW = cg->ScratchWidth > w ? cg->ScratchWidth : w;
            u32 newH = cg->ScratchHeight > h ? cg->ScratchHeight : h;
            u32 rW = 64;
            while (rW < newW) rW *= 2;
            u32 rH = 64;
            while (rH < newH) rH *= 2;
            if (rW > 2048) rW = 2048;
            if (rH > 2048) rH = 2048;

            S_RELEASE_AND_NULL(cg->ScratchTarget);
            S_RELEASE_AND_NULL(cg->ScratchTexture);

            ID3D11Device* d3dDevice = g_rendererState->DeviceResources.Device;
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = rW;
            td.Height = rH;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(d3dDevice->CreateTexture2D(&td, nullptr, &cg->ScratchTexture))) return false;

            IDXGISurface* surface = nullptr;
            if (FAILED(cg->ScratchTexture->QueryInterface(__uuidof(IDXGISurface), (void**)&surface)) || !surface) return false;

            D2D1_BITMAP_PROPERTIES1 props = {};
            props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
            props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
            props.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET;
            props.dpiX = 96.0f;
            props.dpiY = 96.0f;
            HRESULT hr = cg->Context->CreateBitmapFromDxgiSurface(surface, &props, &cg->ScratchTarget);
            surface->Release();
            if (FAILED(hr) || !cg->ScratchTarget) return false;

            cg->ScratchWidth = rW;
            cg->ScratchHeight = rH;
            return true;
        }

    }

    void ProcessPendingRasterizations() { GlyphAtlas::BeginFrame(&g_frameState->FrameArena, g_frameState->DpiScale); }

    namespace GlyphAtlas::Backend
    {
        namespace
        {
            // A page is handed out as its SRV, because that is what the batch group binds.
            // Uploading needs the texture, so the pair is kept here and matched by SRV; with
            // at most a dozen pages a linear scan is cheaper than any indirection.
            struct AtlasPage
            {
                ID3D11Texture2D* Texture;
                ID3D11ShaderResourceView* SRV;
            };

            constexpr u32 c_maxBackendPages = 16;
            AtlasPage g_pages[c_maxBackendPages];
            u32 g_pageCount = 0;

            ID3D11Texture2D* FindPageTexture(void* handle)
            {
                for (u32 i = 0; i < g_pageCount; i++)
                {
                    if (g_pages[i].SRV == (ID3D11ShaderResourceView*)handle) return g_pages[i].Texture;
                }
                return nullptr;
            }

            bool EnsureClusterStaging(u32 width, u32 height)
            {
                ColorGlyphResources* cg = &g_rendererState->ColorGlyph;
                if (cg->StagingTexture && cg->StagingWidth >= width && cg->StagingHeight >= height) return true;

                u32 newWidth = cg->StagingWidth > width ? cg->StagingWidth : width;
                u32 newHeight = cg->StagingHeight > height ? cg->StagingHeight : height;

                S_RELEASE_AND_NULL(cg->StagingTexture);

                D3D11_TEXTURE2D_DESC desc = {};
                desc.Width = newWidth;
                desc.Height = newHeight;
                desc.MipLevels = 1;
                desc.ArraySize = 1;
                desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                desc.SampleDesc.Count = 1;
                desc.Usage = D3D11_USAGE_STAGING;
                desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

                if (FAILED(g_rendererState->DeviceResources.Device->CreateTexture2D(&desc, nullptr, &cg->StagingTexture)))
                {
                    cg->StagingWidth = 0;
                    cg->StagingHeight = 0;
                    return false;
                }

                cg->StagingWidth = newWidth;
                cg->StagingHeight = newHeight;
                return true;
            }
        }

        // BGRA8, not R8: a monochrome glyph carries ClearType's three coverage channels in
        // BGR and grayscale coverage in A of the same texel, and the shader picks between
        // them per quad (see ResolveMonochromeGlyphShading).
        TexelFormat MonochromePageFormat() { return TexelFormat::BGRA8; }

        void* CreatePage(TexelFormat format, u16 dimension)
        {
            if (g_pageCount >= c_maxBackendPages) return nullptr;

            ID3D11Device* device = g_rendererState->DeviceResources.Device;
            if (!device) return nullptr;

            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = dimension;
            desc.Height = dimension;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = format == TexelFormat::BGRA8 ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            AtlasPage page = {};
            if (FAILED(device->CreateTexture2D(&desc, nullptr, &page.Texture))) return nullptr;
            if (FAILED(device->CreateShaderResourceView(page.Texture, nullptr, &page.SRV)))
            {
                S_RELEASE_AND_NULL(page.Texture);
                return nullptr;
            }

            g_pages[g_pageCount++] = page;
            return page.SRV;
        }

        void DestroyPage(void** page)
        {
            if (!page || !*page) return;

            for (u32 i = 0; i < g_pageCount; i++)
            {
                if (g_pages[i].SRV != (ID3D11ShaderResourceView*)*page) continue;

                S_RELEASE_AND_NULL(g_pages[i].SRV);
                S_RELEASE_AND_NULL(g_pages[i].Texture);
                g_pages[i] = g_pages[--g_pageCount];
                break;
            }
            *page = nullptr;
        }

        // The immediate context needs no upload scope: UpdateSubresource can be issued at any
        // point, and the atlas only ever writes regions no recorded quad is sampling.
        bool BeginUploads() { return true; }
        void EndUploads() {}

        bool UploadPage(void* page, u16 x, u16 y, u16 width, u16 height, const u8* pixels, u32 bytesPerRow)
        {
            ID3D11Texture2D* texture = FindPageTexture(page);
            if (!texture || !pixels) return false;

            D3D11_BOX destination = { x, y, 0, (UINT)(x + width), (UINT)(y + height), 1 };
            g_rendererState->DeviceResources.Context->UpdateSubresource(texture, 0, &destination, pixels, bytesPerRow, 0);
            return true;
        }

        bool RasterizeGlyph(const GlyphRequest& request, SArena* arena, Raster* outRaster)
        {
            const DWriteFontHandle* font = (const DWriteFontHandle*)request.FontHandle;
            if (!font || !font->Face || !arena || !outRaster) return false;

            f32 phaseOffsetX = (f32)request.PhaseX / (f32)c_subpixelPhaseCountX;
            f32 phaseOffsetY = (f32)request.PhaseY / (f32)c_subpixelPhaseCountY;
            const f32 physicalSize = (f32)request.PhysicalSize64 / 64.0f;

            GlyphRaster glyphRaster = {};
            if (!RasterizeGlyphMasks(font->Face, physicalSize, request.GlyphIndex, phaseOffsetX, phaseOffsetY, arena, &glyphRaster))
            {
                return false;
            }

            *outRaster = {};
            outRaster->Pixels = glyphRaster.PixelsBGRA;
            outRaster->Width = glyphRaster.Width;
            outRaster->Height = glyphRaster.Height;
            outRaster->OffsetX = glyphRaster.PhysicalOffsetX;
            outRaster->OffsetY = glyphRaster.PhysicalOffsetY;
            return true;
        }

        bool RasterizeCluster(const ClusterRequest& request, SArena* arena, Raster* outRaster)
        {
            if (!request.Units || request.UnitCount == 0 || !arena || !outRaster) return false;
            if (!EnsureColorGlyphResources()) return false;

            ProcessResources* processResources = &g_rendererState->ProcessResources;
            ColorGlyphResources* cg = &g_rendererState->ColorGlyph;
            ID3D11DeviceContext* context = g_rendererState->DeviceResources.Context;

            f32 physicalSize = (f32)request.PhysicalSize64 / 64.0f;
            if (physicalSize < 1.0f) physicalSize = 1.0f;

            const DWriteFontHandle* font = (const DWriteFontHandle*)request.FontHandle;
            const SChar* family =
                font && font->FamilyName[0] ? font->FamilyName : ::Text::Typography::FamilyName(::Text::Typography::FontRole::Emoji);
            IDWriteFontCollection* collection = ResolveLayoutCollection(&family);
            const DWRITE_FONT_WEIGHT weight = font ? font->Weight : DWRITE_FONT_WEIGHT_NORMAL;
            const DWRITE_FONT_STYLE style = font ? font->Style : DWRITE_FONT_STYLE_NORMAL;
            const DWRITE_FONT_STRETCH stretch = font ? font->Stretch : DWRITE_FONT_STRETCH_NORMAL;

            IDWriteTextFormat* format = nullptr;
            if (FAILED(processResources->DWriteFactory->CreateTextFormat(ToWide(family), collection, weight, style, stretch, physicalSize,
                    ToWide(S("en-us")), &format))
                || !format)
            {
                return false;
            }
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

            f32 maxBox = physicalSize * 8.0f + 8.0f;
            IDWriteTextLayout* layout = nullptr;
            HRESULT hr = processResources->DWriteFactory->CreateTextLayout(ToWide(request.Units), request.UnitCount, format, maxBox, maxBox,
                &layout);
            format->Release();
            if (FAILED(hr) || !layout) return false;

            DWRITE_TEXT_METRICS textMetrics = {};
            layout->GetMetrics(&textMetrics);
            DWRITE_LINE_METRICS lineMetrics = {};
            UINT32 lineCount = 0;
            layout->GetLineMetrics(&lineMetrics, 1, &lineCount);
            f32 baseline = lineCount > 0 ? lineMetrics.baseline : physicalSize;

            DWRITE_OVERHANG_METRICS overhang = {};
            layout->GetOverhangMetrics(&overhang);
            f32 phaseX = (f32)request.PhaseX / (f32)c_subpixelPhaseCountX;
            f32 baselineFloor = floorf(baseline);
            f32 phaseY = (f32)request.PhaseY / (f32)c_subpixelPhaseCountY - (baseline - baselineFloor);

            i32 left = (i32)floorf(-overhang.left + phaseX);
            i32 top = (i32)floorf(-overhang.top + phaseY);
            i32 width = (i32)ceilf(maxBox + overhang.right + phaseX) - left;
            i32 height = (i32)ceilf(maxBox + overhang.bottom + phaseY) - top;
            i32 offsetY = top - (i32)baselineFloor;

            if (width <= 0 || height <= 0 || width > 2048 || height > 2048 || left < INT16_MIN || left > INT16_MAX || offsetY < INT16_MIN
                || offsetY > INT16_MAX)
            {
                layout->Release();
                return false;
            }

            if (!EnsureColorGlyphScratch((u32)width, (u32)height) || !EnsureClusterStaging((u32)width, (u32)height))
            {
                layout->Release();
                return false;
            }

            cg->Context->SetTarget(cg->ScratchTarget);
            cg->Context->BeginDraw();
            cg->Context->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
            D2D1_POINT_2F origin = { phaseX - (f32)left, phaseY - (f32)top };
            cg->Context->DrawTextLayout(origin, layout, cg->Brush, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
            HRESULT endHr = cg->Context->EndDraw();
            cg->Context->SetTarget(nullptr);
            layout->Release();
            if (FAILED(endHr)) return false;

            // D2D drew on the GPU; the atlas uploads from CPU pixels, so read the result back
            // once here rather than teaching the shared module about texture-to-texture copies.
            D3D11_BOX source = { 0, 0, 0, (UINT)width, (UINT)height, 1 };
            context->CopySubresourceRegion(cg->StagingTexture, 0, 0, 0, 0, cg->ScratchTexture, 0, &source);

            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (FAILED(context->Map(cg->StagingTexture, 0, D3D11_MAP_READ, 0, &mapped))) return false;

            u32 destinationStride = (u32)width * 4;
            u8* pixels = (u8*)SArena_Alloc(arena, destinationStride * (u32)height, 16);
            for (i32 row = 0; row < height; row++)
            {
                memcpy(pixels + (u32)row * destinationStride, (const u8*)mapped.pData + (size_t)row * mapped.RowPitch, destinationStride);
            }
            context->Unmap(cg->StagingTexture, 0);

            *outRaster = {};
            outRaster->Pixels = pixels;
            outRaster->Width = (u16)width;
            outRaster->Height = (u16)height;
            outRaster->OffsetX = (i16)left;
            outRaster->OffsetY = (i16)offsetY;
            outRaster->IsColor = true;
            return true;
        }

        bool RasterizeSymbol(const SymbolRequest&, SArena*, Raster*) { return false; }
    }

}
